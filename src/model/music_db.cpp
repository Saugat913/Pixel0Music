#include "music_db.hpp"

#include <nlohmann/json.hpp>
#include <sqlite3.h>

#include <chrono>
#include <cstdint>
#include <unordered_map>

namespace aeri {

namespace {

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

bool MusicDb::open(const std::string& db_path) {
    std::lock_guard<std::mutex> lk(mu_);
    if (db_) return true;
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

void MusicDb::upsert_audio_locked(const Track& track) {
    if (!db_ || track.id.empty()) return;
    static constexpr const char* kSql =
        "INSERT INTO audios (id, title, artist, album, artwork_url, duration_sec, accent_a, accent_b, updated_at) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9) "
        "ON CONFLICT(id) DO UPDATE SET "
        "title=excluded.title, artist=excluded.artist, album=excluded.album, "
        "artwork_url=CASE WHEN excluded.artwork_url != '' THEN excluded.artwork_url ELSE audios.artwork_url END, "
        "duration_sec=CASE WHEN excluded.duration_sec > 1.0 THEN excluded.duration_sec ELSE audios.duration_sec END, "
        "accent_a=excluded.accent_a, accent_b=excluded.accent_b, updated_at=excluded.updated_at;";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, kSql, -1, &st, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, track.id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, track.title.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 3, track.artist.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 4, track.album.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 5, track.artwork_url.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_double(st, 6, track.duration_sec);
        sqlite3_bind_int64(st, 7, static_cast<int64_t>(pack_color(track.accent_a)));
        sqlite3_bind_int64(st, 8, static_cast<int64_t>(pack_color(track.accent_b)));
        sqlite3_bind_int64(st, 9, now_epoch());
        sqlite3_step(st);
        sqlite3_finalize(st);
    }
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

void MusicDb::save_playlists(const std::vector<UserPlaylist>& playlists) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!db_) return;
    sqlite3_exec(db_, "BEGIN IMMEDIATE;", nullptr, nullptr, nullptr);
    sqlite3_exec(db_, "DELETE FROM user_playlist_audios;", nullptr, nullptr, nullptr);
    sqlite3_exec(db_, "DELETE FROM user_playlists;", nullptr, nullptr, nullptr);

    int64_t ts = now_epoch();
    sqlite3_stmt* pl_st = nullptr;
    sqlite3_stmt* pa_st = nullptr;
    sqlite3_prepare_v2(db_, "INSERT INTO user_playlists (id, name, created_at, updated_at) VALUES (?1, ?2, ?3, ?4);", -1, &pl_st, nullptr);
    sqlite3_prepare_v2(db_, "INSERT OR IGNORE INTO user_playlist_audios (playlist_id, audio_id, position) VALUES (?1, ?2, ?3);", -1, &pa_st, nullptr);

    for (size_t pi = 0; pi < playlists.size(); ++pi) {
        const auto& pl = playlists[pi];
        if (pl.id.empty()) continue;
        if (pl_st) {
            sqlite3_reset(pl_st);
            sqlite3_bind_text(pl_st, 1, pl.id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(pl_st, 2, pl.name.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(pl_st, 3, ts - static_cast<int64_t>(pi));
            sqlite3_bind_int64(pl_st, 4, ts - static_cast<int64_t>(pi));
            sqlite3_step(pl_st);
        }
        for (size_t ti = 0; ti < pl.tracks.size(); ++ti) {
            const auto& t = pl.tracks[ti];
            if (t.id.empty()) continue;
            upsert_audio_locked(t);
            if (pa_st) {
                sqlite3_reset(pa_st);
                sqlite3_bind_text(pa_st, 1, pl.id.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(pa_st, 2, t.id.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_int64(pa_st, 3, static_cast<int64_t>(ti));
                sqlite3_step(pa_st);
            }
        }
    }
    if (pl_st) sqlite3_finalize(pl_st);
    if (pa_st) sqlite3_finalize(pa_st);
    sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, nullptr);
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

void MusicDb::save_queue_and_state(const std::vector<Track>& queue,
                                   const std::string& current_audio_id,
                                   size_t queue_index,
                                   float position_sec,
                                   bool shuffle,
                                   int repeat_mode) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!db_) return;
    sqlite3_exec(db_, "BEGIN IMMEDIATE;", nullptr, nullptr, nullptr);
    sqlite3_exec(db_, "DELETE FROM user_queue;", nullptr, nullptr, nullptr);

    sqlite3_stmt* q_st = nullptr;
    sqlite3_prepare_v2(db_, "INSERT INTO user_queue (position, audio_id) VALUES (?1, ?2);", -1, &q_st, nullptr);
    for (size_t i = 0; i < queue.size(); ++i) {
        if (queue[i].id.empty()) continue;
        upsert_audio_locked(queue[i]);
        if (q_st) {
            sqlite3_reset(q_st);
            sqlite3_bind_int64(q_st, 1, static_cast<int64_t>(i));
            sqlite3_bind_text(q_st, 2, queue[i].id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(q_st);
        }
    }
    if (q_st) sqlite3_finalize(q_st);

    sqlite3_stmt* p_st = nullptr;
    if (sqlite3_prepare_v2(db_,
        "INSERT OR REPLACE INTO user_playback_state (id, current_audio_id, queue_index, position_sec, shuffle, repeat_mode) "
        "VALUES (1, ?1, ?2, ?3, ?4, ?5);", -1, &p_st, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(p_st, 1, current_audio_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(p_st, 2, static_cast<int64_t>(queue_index));
        sqlite3_bind_double(p_st, 3, position_sec);
        sqlite3_bind_int(p_st, 4, shuffle ? 1 : 0);
        sqlite3_bind_int(p_st, 5, repeat_mode);
        sqlite3_step(p_st);
        sqlite3_finalize(p_st);
    }
    sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, nullptr);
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

bool MusicDb::import_user_backup_json(const std::string& json_str, std::string& summary_out) {
    auto j = nlohmann::json::parse(json_str, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        summary_out = "Invalid JSON backup format";
        return false;
    }

    auto json_to_track = [](const nlohmann::json& o) -> Track {
        Track t{};
        t.id           = o.value("id", std::string{});
        t.title        = o.value("title", std::string{});
        t.artist       = o.value("artist", std::string{});
        t.album        = o.value("album", std::string{});
        t.artwork_url  = o.value("artwork_url", std::string{});
        t.duration_sec = o.value("duration_sec", 210.0f);
        t.accent_a     = unpack_color(o.value("accent_a", static_cast<int64_t>(0x2A2A32)));
        t.accent_b     = unpack_color(o.value("accent_b", static_cast<int64_t>(0x121216)));
        t.plays        = "YouTube Music";
        return t;
    };

    size_t n_liked = 0, n_pl = 0, n_art = 0, n_q = 0;

    if (j.contains("user_liked") && j["user_liked"].is_array()) {
        for (const auto& item : j["user_liked"]) {
            if (!item.is_object()) continue;
            Track t = json_to_track(item);
            if (!t.id.empty()) {
                set_liked(t, true);
                ++n_liked;
            }
        }
    }

    if (j.contains("user_playlists") && j["user_playlists"].is_array()) {
        std::vector<UserPlaylist> restored = load_playlists();
        std::unordered_map<std::string, size_t> by_id;
        for (size_t i = 0; i < restored.size(); ++i) by_id[restored[i].id] = i;
        for (const auto& plo : j["user_playlists"]) {
            if (!plo.is_object()) continue;
            UserPlaylist pl{};
            pl.id   = plo.value("id", std::string{});
            pl.name = plo.value("name", std::string{});
            if (pl.id.empty() || pl.name.empty()) continue;
            if (plo.contains("tracks") && plo["tracks"].is_array()) {
                for (const auto& to : plo["tracks"]) {
                    if (!to.is_object()) continue;
                    Track t = json_to_track(to);
                    if (!t.id.empty()) pl.tracks.push_back(std::move(t));
                }
            }
            if (auto it = by_id.find(pl.id); it != by_id.end()) {
                restored[it->second] = std::move(pl);
            } else {
                by_id[pl.id] = restored.size();
                restored.push_back(std::move(pl));
            }
            ++n_pl;
        }
        save_playlists(restored);
    }

    if (j.contains("user_followed_artists") && j["user_followed_artists"].is_array()) {
        for (const auto& fa : j["user_followed_artists"]) {
            if (!fa.is_object()) continue;
            std::string name = fa.value("name", std::string{});
            std::string av   = fa.value("avatar_url", std::string{});
            if (!name.empty()) {
                set_artist_followed(name, av, true);
                ++n_art;
            }
        }
    }

    if (j.contains("user_queue") && j["user_queue"].is_array()) {
        std::vector<Track> q;
        for (const auto& to : j["user_queue"]) {
            if (!to.is_object()) continue;
            Track t = json_to_track(to);
            if (!t.id.empty()) q.push_back(std::move(t));
        }
        n_q = q.size();
        if (!q.empty()) {
            std::string cid = q[0].id;
            size_t qidx = 0;
            float pos = 0.0f;
            bool shuf = false;
            int rep = 0;
            if (j.contains("user_playback_state") && j["user_playback_state"].is_object()) {
                const auto& ps = j["user_playback_state"];
                cid  = ps.value("current_audio_id", cid);
                qidx = ps.value("queue_index", static_cast<size_t>(0));
                pos  = ps.value("position_sec", 0.0f);
                shuf = ps.value("shuffle", false);
                rep  = ps.value("repeat_mode", 0);
            }
            save_queue_and_state(q, cid, qidx, pos, shuf, rep);
        }
    }

    if (j.contains("user_search_history") && j["user_search_history"].is_array()) {
        for (const auto& sq : j["user_search_history"]) {
            if (sq.is_string() && !sq.get<std::string>().empty()) {
                record_search(sq.get<std::string>());
            }
        }
    }

    summary_out = std::to_string(n_pl) + " playlists, " + std::to_string(n_liked) +
                  " liked, " + std::to_string(n_art) + " artists, " + std::to_string(n_q) + " queued";
    return true;
}

} // namespace aeri
