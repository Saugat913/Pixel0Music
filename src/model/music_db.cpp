#include "music_db.hpp"

#include <nlohmann/json.hpp>
#include <sqlite3.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <random>
#include <stdexcept>
#include <cstdint>
#include <unordered_map>

namespace aeri {

namespace {

// All writes in a restore share one connection and one transaction. Never
// continue after a failed prepare, bind or step, including constraint errors.
int bind_value(sqlite3_stmt* st, int i, const std::string& value) {
    return sqlite3_bind_text(st, i, value.data(), static_cast<int>(value.size()), SQLITE_TRANSIENT);
}
int bind_value(sqlite3_stmt* st, int i, int64_t value) { return sqlite3_bind_int64(st, i, value); }
int bind_value(sqlite3_stmt* st, int i, double value) { return sqlite3_bind_double(st, i, value); }

template<class... Args>
bool execute(sqlite3* db, const char* sql, const Args&... args) {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) return false;
    [[maybe_unused]] int i = 1;
    bool ok = ((bind_value(st, i++, args) == SQLITE_OK) && ...) && sqlite3_step(st) == SQLITE_DONE;
    return sqlite3_finalize(st) == SQLITE_OK && ok;
}

class Transaction {
public:
    explicit Transaction(sqlite3* db) : db_(db), active_(db && execute(db, "BEGIN IMMEDIATE")) {}
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    ~Transaction() { if (active_) sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr); }
    explicit operator bool() const { return active_; }
    bool commit() {
        if (!active_ || !execute(db_, "COMMIT")) return false;
        active_ = false;
        return true;
    }
private:
    sqlite3* db_;
    bool active_;
};

// Copy a consistent snapshot (including committed WAL pages) before opening
// the new library. Never delete the original or replace an existing database.
bool migrate_library(const std::string& old_path, const std::string& path) {
    namespace fs = std::filesystem;
    if (old_path.empty() || path == old_path || path == ":memory:") return true;
    std::error_code ec;
    if (fs::exists(path, ec)) return true;
    if (ec || !fs::exists(old_path, ec)) return !ec;
    // Isolate the staging database and its WAL files, even after an interrupted copy.
    const auto staging = path + ".migrating-" + std::to_string(std::random_device{}());
    if (!fs::create_directory(staging, ec)) return false;
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ignored; fs::remove_all(dir, ignored); }
    } cleanup{staging};
    const auto tmp = (cleanup.dir / "snapshot.db").string();
    using Db = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
    sqlite3* raw = nullptr;
    int rc = sqlite3_open_v2(old_path.c_str(), &raw, SQLITE_OPEN_READONLY, nullptr);
    Db source(raw, sqlite3_close);
    if (rc != SQLITE_OK) return false;
    {
        rc = sqlite3_open(tmp.c_str(), &raw);
        Db target(raw, sqlite3_close);
        if (rc != SQLITE_OK) return false;
        auto* backup = sqlite3_backup_init(target.get(), "main", source.get(), "main");
        if (!backup) return false;
        rc = sqlite3_backup_step(backup, -1);
        if (sqlite3_backup_finish(backup) != SQLITE_OK || rc != SQLITE_DONE) return false;
    }
    rc = sqlite3_open_v2(tmp.c_str(), &raw, SQLITE_OPEN_READONLY, nullptr);
    Db check(raw, sqlite3_close);
    if (rc != SQLITE_OK) return false;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(raw, "PRAGMA quick_check", -1, &st, nullptr) != SQLITE_OK) return false;
    bool valid = sqlite3_step(st) == SQLITE_ROW && sqlite3_column_text(st, 0) &&
                 std::string(reinterpret_cast<const char*>(sqlite3_column_text(st, 0))) == "ok";
    sqlite3_finalize(st);
    check.reset();
    if (!valid) return false;
    fs::create_hard_link(tmp, path, ec);
    if (ec) return false;
    return true;
}

int64_t now_epoch() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

uint32_t pack_color(pixelzero::Color c) noexcept {
    return (static_cast<uint32_t>(c.r) << 16) |
           (static_cast<uint32_t>(c.g) << 8) |
           static_cast<uint32_t>(c.b);
}

pixelzero::Color unpack_color(int64_t v) noexcept {
    return pixelzero::Color::from_rgb(static_cast<uint32_t>(v & 0xFFFFFF));
}

std::string col_text(sqlite3_stmt* st, int idx) {
    const unsigned char* p = sqlite3_column_text(st, idx);
    return p ? std::string(reinterpret_cast<const char*>(p)) : std::string{};
}

Track row_to_track(sqlite3_stmt* st, int base = 0) {
    Track t{};
    t.id           = col_text(st, base + 0);
    t.title        = col_text(st, base + 1);
    t.artist       = col_text(st, base + 2);
    t.album        = col_text(st, base + 3);
    t.artwork_url  = col_text(st, base + 4);
    t.duration_sec = static_cast<float>(sqlite3_column_double(st, base + 5));
    t.accent_a     = unpack_color(sqlite3_column_int64(st, base + 6));
    t.accent_b     = unpack_color(sqlite3_column_int64(st, base + 7));
    t.plays        = "YouTube Music";
    if (t.duration_sec <= 1.0f) t.duration_sec = 210.0f;
    return t;
}

} // namespace

MusicDb& MusicDb::instance() noexcept {
    static MusicDb inst{};
    return inst;
}

MusicDb::~MusicDb() {
    close();
}

bool MusicDb::open(const std::string& db_path, const std::string& legacy_path) {
    std::lock_guard<std::mutex> lk(mu_);
    if (db_) return true;
    if (!migrate_library(legacy_path, db_path)) return false;
    if (sqlite3_open(db_path.c_str(), &db_) != SQLITE_OK) {
        if (db_) { sqlite3_close(db_); db_ = nullptr; }
        return false;
    }

    static constexpr const char* kSchemaSql = R"SQL(
        PRAGMA journal_mode = WAL;
        PRAGMA foreign_keys = ON;

        CREATE TABLE IF NOT EXISTS audios (
            id           TEXT PRIMARY KEY,
            title        TEXT NOT NULL,
            artist       TEXT NOT NULL,
            album        TEXT NOT NULL DEFAULT '',
            artwork_url  TEXT NOT NULL DEFAULT '',
            duration_sec REAL NOT NULL DEFAULT 210.0,
            accent_a     INTEGER NOT NULL DEFAULT 2763314,
            accent_b     INTEGER NOT NULL DEFAULT 1184276,
            updated_at   INTEGER NOT NULL DEFAULT 0
        );

        CREATE TABLE IF NOT EXISTS user_liked (
            audio_id TEXT PRIMARY KEY REFERENCES audios(id) ON DELETE CASCADE,
            liked_at INTEGER NOT NULL
        );

        CREATE TABLE IF NOT EXISTS user_playlists (
            id         TEXT PRIMARY KEY,
            name       TEXT NOT NULL,
            created_at INTEGER NOT NULL,
            updated_at INTEGER NOT NULL
        );

        CREATE TABLE IF NOT EXISTS user_playlist_audios (
            playlist_id TEXT NOT NULL REFERENCES user_playlists(id) ON DELETE CASCADE,
            audio_id    TEXT NOT NULL REFERENCES audios(id) ON DELETE CASCADE,
            position    INTEGER NOT NULL,
            PRIMARY KEY (playlist_id, audio_id)
        );

        CREATE TABLE IF NOT EXISTS user_followed_artists (
            artist_name TEXT PRIMARY KEY,
            avatar_url  TEXT NOT NULL DEFAULT '',
            followed_at INTEGER NOT NULL
        );

        CREATE TABLE IF NOT EXISTS user_queue (
            position INTEGER PRIMARY KEY,
            audio_id TEXT NOT NULL REFERENCES audios(id) ON DELETE CASCADE
        );

        CREATE TABLE IF NOT EXISTS user_playback_state (
            id               INTEGER PRIMARY KEY CHECK (id = 1),
            current_audio_id TEXT NOT NULL DEFAULT '',
            queue_index      INTEGER NOT NULL DEFAULT 0,
            position_sec     REAL NOT NULL DEFAULT 0.0,
            shuffle          INTEGER NOT NULL DEFAULT 0,
            repeat_mode      INTEGER NOT NULL DEFAULT 0
        );

        CREATE TABLE IF NOT EXISTS user_search_history (
            query       TEXT PRIMARY KEY,
            searched_at INTEGER NOT NULL
        );
    )SQL";

    char* err = nullptr;
    if (sqlite3_exec(db_, kSchemaSql, nullptr, nullptr, &err) != SQLITE_OK) {
        if (err) sqlite3_free(err);
        sqlite3_close(db_);
        db_ = nullptr;
        return false;
    }
    return true;
}

void MusicDb::close() {
    std::lock_guard<std::mutex> lk(mu_);
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool MusicDb::upsert_audio_locked(const Track& track) {
    if (!db_ || track.id.empty()) return false;
    static constexpr const char* kSql =
        "INSERT INTO audios (id, title, artist, album, artwork_url, duration_sec, accent_a, accent_b, updated_at) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9) "
        "ON CONFLICT(id) DO UPDATE SET "
        "title=excluded.title, artist=excluded.artist, album=excluded.album, "
        "artwork_url=CASE WHEN excluded.artwork_url != '' THEN excluded.artwork_url ELSE audios.artwork_url END, "
        "duration_sec=CASE WHEN excluded.duration_sec > 1.0 THEN excluded.duration_sec ELSE audios.duration_sec END, "
        "accent_a=excluded.accent_a, accent_b=excluded.accent_b, updated_at=excluded.updated_at;";
    return execute(db_, kSql, track.id, track.title, track.artist, track.album, track.artwork_url,
                   double(track.duration_sec), int64_t(pack_color(track.accent_a)),
                   int64_t(pack_color(track.accent_b)), now_epoch());
}

void MusicDb::upsert_audio(const Track& track) {
    std::lock_guard<std::mutex> lk(mu_);
    upsert_audio_locked(track);
}

void MusicDb::upsert_audios(const std::vector<Track>& tracks) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!db_ || tracks.empty()) return;
    sqlite3_exec(db_, "BEGIN IMMEDIATE;", nullptr, nullptr, nullptr);
    for (const auto& t : tracks) upsert_audio_locked(t);
    sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, nullptr);
}

std::vector<Track> MusicDb::load_liked_tracks() {
    std::lock_guard<std::mutex> lk(mu_);
    std::vector<Track> out;
    if (!db_) return out;
    static constexpr const char* kSql =
        "SELECT a.id, a.title, a.artist, a.album, a.artwork_url, a.duration_sec, a.accent_a, a.accent_b "
        "FROM user_liked l JOIN audios a ON a.id = l.audio_id ORDER BY l.liked_at DESC;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, kSql, -1, &st, nullptr) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            out.push_back(row_to_track(st));
        }
        sqlite3_finalize(st);
    }
    return out;
}

void MusicDb::set_liked(const Track& track, bool liked) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!db_ || track.id.empty()) return;
    if (liked) {
        upsert_audio_locked(track);
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db_, "INSERT OR REPLACE INTO user_liked (audio_id, liked_at) VALUES (?1, ?2);", -1, &st, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(st, 1, track.id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(st, 2, now_epoch());
            sqlite3_step(st);
            sqlite3_finalize(st);
        }
    } else {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db_, "DELETE FROM user_liked WHERE audio_id = ?1;", -1, &st, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(st, 1, track.id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(st);
            sqlite3_finalize(st);
        }
    }
}

std::vector<UserPlaylist> MusicDb::load_playlists() {
    std::lock_guard<std::mutex> lk(mu_);
    std::vector<UserPlaylist> out;
    if (!db_) return out;

    std::unordered_map<std::string, size_t> idx_by_id;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT id, name FROM user_playlists ORDER BY updated_at DESC;", -1, &st, nullptr) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            UserPlaylist pl{};
            pl.id = col_text(st, 0);
            pl.name = col_text(st, 1);
            if (!pl.id.empty()) {
                idx_by_id[pl.id] = out.size();
                out.push_back(std::move(pl));
            }
        }
        sqlite3_finalize(st);
    }

    static constexpr const char* kTracksSql =
        "SELECT pa.playlist_id, a.id, a.title, a.artist, a.album, a.artwork_url, a.duration_sec, a.accent_a, a.accent_b "
        "FROM user_playlist_audios pa JOIN audios a ON a.id = pa.audio_id "
        "ORDER BY pa.playlist_id, pa.position ASC;";
    if (sqlite3_prepare_v2(db_, kTracksSql, -1, &st, nullptr) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            std::string pid = col_text(st, 0);
            auto it = idx_by_id.find(pid);
            if (it != idx_by_id.end()) {
                out[it->second].tracks.push_back(row_to_track(st, 1));
            }
        }
        sqlite3_finalize(st);
    }
    return out;
}

bool MusicDb::write_playlist_locked(const UserPlaylist& pl, int64_t timestamp) {
    if (pl.id.empty() || pl.name.empty() ||
        !execute(db_, "INSERT INTO user_playlists(id,name,created_at,updated_at) VALUES(?,?,?,?)",
                 pl.id, pl.name, timestamp, timestamp)) return false;
    // The join table stores one row per audio ID. Keep its first occurrence.
    std::unordered_set<std::string> seen;
    for (size_t i = 0; i < pl.tracks.size(); ++i) {
        const auto& track = pl.tracks[i];
        if (!seen.insert(track.id).second) continue;
        if (!upsert_audio_locked(track) ||
            !execute(db_, "INSERT INTO user_playlist_audios(playlist_id,audio_id,position) VALUES(?,?,?)",
                     pl.id, track.id, int64_t(i))) return false;
    }
    return true;
}

bool MusicDb::save_playlists(const std::vector<UserPlaylist>& playlists) {
    std::lock_guard<std::mutex> lk(mu_);
    Transaction tx(db_);
    if (!tx || !execute(db_, "DELETE FROM user_playlists")) return false;
    auto ts = now_epoch();
    for (const auto& pl : playlists) {
        if (!write_playlist_locked(pl, ts--)) return false;
    }
    return tx.commit();
}

std::vector<FollowedArtist> MusicDb::load_followed_artists() {
    std::lock_guard<std::mutex> lk(mu_);
    std::vector<FollowedArtist> out;
    if (!db_) return out;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT artist_name, avatar_url FROM user_followed_artists ORDER BY followed_at DESC;", -1, &st, nullptr) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            FollowedArtist fa{col_text(st, 0), col_text(st, 1)};
            if (!fa.name.empty()) out.push_back(std::move(fa));
        }
        sqlite3_finalize(st);
    }
    return out;
}

void MusicDb::set_artist_followed(const std::string& artist_name, const std::string& avatar_url, bool followed) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!db_ || artist_name.empty()) return;
    if (followed) {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db_, "INSERT OR REPLACE INTO user_followed_artists (artist_name, avatar_url, followed_at) VALUES (?1, ?2, ?3);", -1, &st, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(st, 1, artist_name.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(st, 2, avatar_url.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(st, 3, now_epoch());
            sqlite3_step(st);
            sqlite3_finalize(st);
        }
    } else {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db_, "DELETE FROM user_followed_artists WHERE artist_name = ?1;", -1, &st, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(st, 1, artist_name.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(st);
            sqlite3_finalize(st);
        }
    }
}

std::vector<Track> MusicDb::load_queue() {
    std::lock_guard<std::mutex> lk(mu_);
    std::vector<Track> out;
    if (!db_) return out;
    static constexpr const char* kSql =
        "SELECT a.id, a.title, a.artist, a.album, a.artwork_url, a.duration_sec, a.accent_a, a.accent_b "
        "FROM user_queue q JOIN audios a ON a.id = q.audio_id ORDER BY q.position ASC;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, kSql, -1, &st, nullptr) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            out.push_back(row_to_track(st));
        }
        sqlite3_finalize(st);
    }
    return out;
}

PersistedPlaybackState MusicDb::load_playback_state() {
    std::lock_guard<std::mutex> lk(mu_);
    PersistedPlaybackState st_out{};
    if (!db_) return st_out;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT current_audio_id, queue_index, position_sec, shuffle, repeat_mode FROM user_playback_state WHERE id = 1;", -1, &st, nullptr) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) {
            st_out.current_audio_id = col_text(st, 0);
            st_out.queue_index      = static_cast<size_t>(std::max<int64_t>(0, sqlite3_column_int64(st, 1)));
            st_out.position_sec     = static_cast<float>(sqlite3_column_double(st, 2));
            st_out.shuffle          = sqlite3_column_int(st, 3) != 0;
            st_out.repeat_mode      = sqlite3_column_int(st, 4);
            st_out.valid            = !st_out.current_audio_id.empty();
        }
        sqlite3_finalize(st);
    }
    return st_out;
}

bool MusicDb::write_queue_locked(const std::vector<Track>& queue, const PersistedPlaybackState& ps) {
    if (!execute(db_, "DELETE FROM user_queue")) return false;
    for (size_t i = 0; i < queue.size(); ++i) {
        if (!upsert_audio_locked(queue[i]) ||
            !execute(db_, "INSERT INTO user_queue(position,audio_id) VALUES(?,?)",
                     int64_t(i), queue[i].id)) return false;
    }
    return execute(db_, "INSERT OR REPLACE INTO user_playback_state "
                        "(id,current_audio_id,queue_index,position_sec,shuffle,repeat_mode) VALUES(1,?,?,?,?,?)",
                   ps.current_audio_id, int64_t(ps.queue_index), double(ps.position_sec),
                   int64_t(ps.shuffle), int64_t(ps.repeat_mode));
}

bool MusicDb::update_position(const std::string& id, float seconds) {
    std::lock_guard<std::mutex> lk(mu_);
    return db_ && execute(db_, "UPDATE user_playback_state SET position_sec=? WHERE id=1 AND current_audio_id=?",
                          double(seconds), id) && sqlite3_changes(db_) == 1;
}

bool MusicDb::save_queue_and_state(const std::vector<Track>& queue,
                                   const std::string& current_audio_id,
                                   size_t queue_index, float position_sec, bool shuffle, int repeat_mode) {
    std::lock_guard<std::mutex> lk(mu_);
    Transaction tx(db_);
    return tx && write_queue_locked(queue, {current_audio_id, queue_index, position_sec, shuffle, repeat_mode})
              && tx.commit();
}

std::vector<std::string> MusicDb::load_search_history() {
    std::lock_guard<std::mutex> lk(mu_);
    std::vector<std::string> out;
    if (!db_) return out;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT query FROM user_search_history ORDER BY searched_at DESC LIMIT 12;", -1, &st, nullptr) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            std::string q = col_text(st, 0);
            if (!q.empty()) out.push_back(std::move(q));
        }
        sqlite3_finalize(st);
    }
    return out;
}

void MusicDb::record_search(const std::string& query) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!db_ || query.empty()) return;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "INSERT OR REPLACE INTO user_search_history (query, searched_at) VALUES (?1, ?2);", -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, query.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 2, now_epoch());
        sqlite3_step(st);
        sqlite3_finalize(st);
    }
}

void MusicDb::clear_search_history() {
    std::lock_guard<std::mutex> lk(mu_);
    if (!db_) return;
    sqlite3_exec(db_, "DELETE FROM user_search_history;", nullptr, nullptr, nullptr);
}

std::string MusicDb::export_user_backup_json() {
    if (!is_open()) return {};
    auto liked = load_liked_tracks();
    auto playlists = load_playlists();
    auto followed = load_followed_artists();
    auto queue = load_queue();
    auto pstate = load_playback_state();
    auto searches = load_search_history();

    auto track_to_json = [](const Track& t) {
        return nlohmann::json{
            {"id", t.id},
            {"title", t.title},
            {"artist", t.artist},
            {"album", t.album},
            {"artwork_url", t.artwork_url},
            {"duration_sec", t.duration_sec},
            {"accent_a", pack_color(t.accent_a)},
            {"accent_b", pack_color(t.accent_b)}
        };
    };

    nlohmann::json j_liked = nlohmann::json::array();
    for (const auto& t : liked) j_liked.push_back(track_to_json(t));

    nlohmann::json j_playlists = nlohmann::json::array();
    for (const auto& pl : playlists) {
        nlohmann::json j_tracks = nlohmann::json::array();
        for (const auto& t : pl.tracks) j_tracks.push_back(track_to_json(t));
        j_playlists.push_back({{"id", pl.id}, {"name", pl.name}, {"tracks", std::move(j_tracks)}});
    }

    nlohmann::json j_followed = nlohmann::json::array();
    for (const auto& fa : followed) {
        j_followed.push_back({{"name", fa.name}, {"avatar_url", fa.avatar_url}});
    }

    nlohmann::json j_queue = nlohmann::json::array();
    for (const auto& t : queue) j_queue.push_back(track_to_json(t));

    nlohmann::json root = {
        {"app", "Pixel0Music"},
        {"schema_version", 1},
        {"exported_at", now_epoch()},
        {"user_liked", std::move(j_liked)},
        {"user_playlists", std::move(j_playlists)},
        {"user_followed_artists", std::move(j_followed)},
        {"user_queue", std::move(j_queue)},
        {"user_playback_state", {
            {"current_audio_id", pstate.current_audio_id},
            {"queue_index", pstate.queue_index},
            {"position_sec", pstate.position_sec},
            {"shuffle", pstate.shuffle},
            {"repeat_mode", pstate.repeat_mode}
        }},
        {"user_search_history", searches}
    };
    return root.dump(2);
}

bool MusicDb::import_user_backup_json(const std::string& json_str, std::string& summary_out, bool* queue_replaced) {
    if (queue_replaced) *queue_replaced = false;
    auto j = nlohmann::json::parse(json_str, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        summary_out = "Invalid JSON backup format";
        return false;
    }

    summary_out = "Invalid or unsupported Pixel0Music backup";
    if (j.value("app", nlohmann::json{}) != "Pixel0Music" ||
        !j.contains("schema_version") || !j["schema_version"].is_number_integer() ||
        j["schema_version"] != 1) return false;
    bool has_data = false;
    for (const char* key : {"user_liked", "user_playlists", "user_followed_artists",
                            "user_queue", "user_search_history"}) {
        if (j.contains(key)) {
            if (!j[key].is_array()) return false;
            has_data = true;
        }
    }
    if (!has_data || (j.contains("user_playback_state") &&
        (!j.contains("user_queue") || !j["user_playback_state"].is_object()))) return false;

    std::vector<Track> liked, queue;
    std::vector<UserPlaylist> playlists;
    std::vector<FollowedArtist> artists;
    std::vector<std::string> searches;
    PersistedPlaybackState state;
    try {
        auto required = [](const nlohmann::json& item, const char* key) {
            auto value = item.at(key).get<std::string>();
            if (value.empty() || value.find('\0') != std::string::npos)
                throw std::invalid_argument("Empty or invalid field");
            return value;
        };
        auto track = [&](const nlohmann::json& item) {
            Track t{};
            t.id = required(item, "id");
            if (t.id.find_first_of("/\\") != std::string::npos) throw std::invalid_argument("Invalid ID");
            t.title = item.value("title", std::string{});
            t.artist = item.value("artist", std::string{});
            t.album = item.value("album", std::string{});
            t.artwork_url = item.value("artwork_url", std::string{});
            t.duration_sec = item.value("duration_sec", 210.0f);
            if (!std::isfinite(t.duration_sec) || t.duration_sec < 0) throw std::invalid_argument("Invalid duration");
            t.accent_a = unpack_color(item.value("accent_a", int64_t(0x2A2A32)));
            t.accent_b = unpack_color(item.value("accent_b", int64_t(0x121216)));
            return t;
        };
        std::unordered_set<std::string> ids;
        for (const auto& item : j["user_liked"]) liked.push_back(track(item));
        for (const auto& item : j["user_playlists"]) {
            UserPlaylist pl{required(item, "id"), required(item, "name"), {}};
            if (!ids.insert(pl.id).second || !item.at("tracks").is_array()) return false;
            for (const auto& entry : item["tracks"]) pl.tracks.push_back(track(entry));
            playlists.push_back(std::move(pl));
        }
        for (const auto& item : j["user_followed_artists"])
            artists.push_back({required(item, "name"), item.value("avatar_url", std::string{})});
        for (const auto& item : j["user_search_history"]) searches.push_back(item.get<std::string>());
        for (const auto& item : j["user_queue"]) queue.push_back(track(item));
        if (!queue.empty()) state.current_audio_id = queue.front().id;
        if (j.contains("user_playback_state")) {
            const auto& ps = j.at("user_playback_state");
            if ((ps.contains("queue_index") && !ps["queue_index"].is_number_unsigned()) ||
                (ps.contains("repeat_mode") && (!ps["repeat_mode"].is_number_unsigned() || ps["repeat_mode"] > 2))) return false;
            state.queue_index = ps.value("queue_index", size_t{0});
            if (state.queue_index >= std::max(size_t{1}, queue.size())) return false;
            if (!queue.empty()) state.current_audio_id = queue[state.queue_index].id;
            const auto saved_id = ps.value("current_audio_id", std::string{});
            if (!saved_id.empty() && saved_id != state.current_audio_id) return false;
            state.position_sec = ps.value("position_sec", 0.0f);
            if (!std::isfinite(state.position_sec) || state.position_sec < 0.0f) return false;
            state.shuffle = ps.value("shuffle", false);
            state.repeat_mode = ps.value("repeat_mode", 0);
        }
    } catch (const nlohmann::json::exception&) {
        return false;
    } catch (const std::invalid_argument&) {
        return false;
    }

    // Merge named collections. Replace only matching playlist IDs and a supplied,
    // non-empty queue. Locks are acquired once, after parsing the entire input.
    std::lock_guard<std::mutex> lk(mu_);
    summary_out = "Library unavailable or restore failed";
    Transaction tx(db_);
    if (!tx) return false;
    int64_t ts = now_epoch();
    for (const auto& t : liked) {
        if (!upsert_audio_locked(t) ||
            !execute(db_, "INSERT OR REPLACE INTO user_liked(audio_id,liked_at) VALUES(?,?)", t.id, ts--)) return false;
    }
    ts = now_epoch();
    for (const auto& pl : playlists) {
        if (!execute(db_, "DELETE FROM user_playlists WHERE id=?", pl.id) ||
            !write_playlist_locked(pl, ts--)) return false;
    }
    ts = now_epoch();
    for (const auto& a : artists) {
        if (!execute(db_, "INSERT OR REPLACE INTO user_followed_artists(artist_name,avatar_url,followed_at) VALUES(?,?,?)",
                     a.name, a.avatar_url, ts--)) return false;
    }
    ts = now_epoch();
    for (const auto& query : searches) {
        if (query.empty() || !execute(db_, "INSERT OR REPLACE INTO user_search_history(query,searched_at) VALUES(?,?)",
                                     query, ts--)) return false;
    }
    if (!queue.empty() && !write_queue_locked(queue, state)) return false;
    if (!tx.commit()) return false;
    if (queue_replaced) *queue_replaced = !queue.empty();
    summary_out = std::to_string(playlists.size()) + " playlists, " + std::to_string(liked.size()) +
                  " liked, " + std::to_string(artists.size()) + " artists, " + std::to_string(queue.size()) + " queued";
    return true;
}

} // namespace aeri
