#include "player_provider.hpp"
#include "../features/player/now_playing_sheet.hpp"

#include "../assets/app_logo_embedded.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <cmath>
#include <cstdlib>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#include <unordered_map>
#include <vector>

namespace aeri {

namespace {
// A playlist name and the current number of playlists can both repeat.
std::string new_playlist_id(const std::vector<UserPlaylist>& playlists) {
    std::random_device random;
    std::string id;
    do {
        id = "pl_";
        for (int i = 0; i < 4; ++i) id += std::to_string(random()) + "_";
        id.pop_back();
    } while (std::any_of(playlists.begin(), playlists.end(), [&](const auto& pl) { return pl.id == id; }));
    return id;
}

std::string library_root(const std::string& cache) {
#if defined(__APPLE__) && !TARGET_OS_IPHONE
    if (const auto* home = std::getenv("HOME"); home && *home)
        return std::string(home) + "/Library/Application Support/com.pixelzero.pixel0music";
#endif
    return cache;
}

// Only advertise supported MP4 containers. A size threshold alone accepts
// interrupted or empty preallocated downloads.
bool cached_container(const std::filesystem::path& path) {
    std::error_code ec;
    if ((path.extension() != ".m4a" && path.extension() != ".mp4") ||
        !std::filesystem::is_regular_file(path, ec)) return false;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size < 16384) return false;
    std::ifstream file(path, std::ios::binary);
    bool format = false, index = false, media = false;
    for (uint64_t pos = 0; pos < size; ) {
        unsigned char header[8]{};
        file.seekg(static_cast<std::streamoff>(pos));
        if (!file.read(reinterpret_cast<char*>(header), 8)) return false;
        uint64_t length = 0;
        for (int i = 0; i < 4; ++i) length = (length << 8) | header[i];
        const std::string type(reinterpret_cast<char*>(header + 4), 4);
        if (length == 0) length = size - pos;
        if (length == 1) {
            if (!file.read(reinterpret_cast<char*>(header), 8)) return false;
            length = 0;
            for (auto byte : header) length = (length << 8) | byte;
            if (length < 16) return false;
        }
        if (length < 8 || length > size - pos) return false;
        format |= type == "ftyp";
        index |= type == "moov" && length > 8;
        media |= type == "mdat" && length > 8;
        pos += length;
    }
    return format && index && media;
}

nlohmann::json track_to_json(const Track& t) {
    return {
        {"id", t.id}, {"title", t.title}, {"artist", t.artist},
        {"artist_id", t.artist_id}, {"album", t.album},
        {"artwork_url", t.artwork_url}, {"duration_sec", t.duration_sec}
    };
}

Track track_from_json(const nlohmann::json& j) {
    std::string title = j.value("title", "");
    std::string artist = j.value("artist", "YouTube Music");
    return Track{
        .id = j.value("id", ""),
        .title = title,
        .artist = artist,
        .artist_id = j.value("artist_id", ""),
        .album = j.value("album", artist),
        .plays = "Library",
        .artwork_url = j.value("artwork_url", ""),
        .duration_sec = j.value("duration_sec", 210.0f)
    };
}
} // namespace

PlayerProvider::PlayerProvider() {
    // First launch: start with null current track & empty queue (NO phantom/default MiniPlayer!)
    // Any persisted queue/playback state is restored cleanly from SQLite (`pixel0music.db`) in bootstrap_live_catalog().
    pixelzero::AudioPlayer::instance().set_on_state_changed([this]() { notify_listeners(); });
    pixelzero::AudioPlayer::instance().set_on_track_complete([this]() {
        if (repeat_mode_ == 2) {
            seek_normalized(0.0f);
            if (!is_playing()) toggle_play_pause();
        } else {
            next_track(true);
        }
    });
    pixelzero::AudioPlayer::instance().set_remote_transport_handlers(
        [this]() { toggle_play_pause(); },
        [this]() { next_track(); },
        [this]() { prev_track(); },
        [this](float sec) {
            float dur = duration_sec();
            if (dur > 0.5f) seek_normalized(sec / dur);
        }
    );
}

void PlayerProvider::load_search_history_locked() {
    if (history_file_.empty()) return;
    std::ifstream ifs(history_file_);
    if (!ifs) return;
    recent_searches_.clear();
    std::string line;
    while (std::getline(ifs, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) line.pop_back();
        if (!line.empty() && recent_searches_.size() < 10) recent_searches_.push_back(line);
    }
}

void PlayerProvider::save_search_history_locked() const {
    if (history_file_.empty()) return;
    std::ofstream ofs(history_file_, std::ios::trunc);
    if (!ofs) return;
    for (const auto& q : recent_searches_) ofs << q << '\n';
}

void PlayerProvider::load_playlists_locked() {
    if (playlists_file_.empty()) return;
    std::ifstream ifs(playlists_file_);
    bool migrated = false;
    if (ifs) {
        try {
            nlohmann::json arr = nlohmann::json::parse(ifs);
            if (arr.is_array()) {
                playlists_.clear();
                for (const auto& pj : arr) {
                    UserPlaylist pl;
                    pl.id = pj.value("id", "");
                    pl.name = pj.value("name", "Untitled Playlist");
                    if (pj.contains("tracks") && pj["tracks"].is_array()) {
                        for (const auto& tj : pj["tracks"]) pl.tracks.push_back(track_from_json(tj));
                    }
                    // Strip legacy empty default playlists ("Late Night Vibes" / "Workout Hits")
                    if ((pl.id == "pl_favorites" || pl.id == "pl_gym") && pl.tracks.empty()) {
                        migrated = true;
                        continue;
                    }
                    if (pl.id.empty() || std::any_of(playlists_.begin(), playlists_.end(),
                        [&](const auto& other) { return other.id == pl.id; })) {
                        pl.id = new_playlist_id(playlists_);
                    }
                    playlists_.push_back(std::move(pl));
                }
            }
        } catch (...) {}
    }
    if (migrated) save_playlists_locked();
}

void PlayerProvider::save_playlists_locked() const {
    if (!MusicDb::instance().save_playlists(playlists_)) {
        pixelzero::showToast("Playlist changes could not be saved", pixelzero::Icons.info);
        return;
    }
    if (playlists_file_.empty()) return;
    try {
        nlohmann::json arr = nlohmann::json::array();
        for (const auto& pl : playlists_) {
            nlohmann::json tr = nlohmann::json::array();
            for (const auto& t : pl.tracks) tr.push_back(track_to_json(t));
            arr.push_back({{"id", pl.id}, {"name", pl.name}, {"tracks", std::move(tr)}});
        }
        std::ofstream ofs(playlists_file_, std::ios::trunc);
        if (ofs) ofs << arr.dump();
    } catch (...) {}
}

void PlayerProvider::load_liked_tracks_locked() {
    if (liked_file_.empty()) return;
    std::ifstream ifs(liked_file_);
    if (!ifs) return;
    try {
        nlohmann::json arr = nlohmann::json::parse(ifs);
        if (!arr.is_array()) return;
        liked_tracks_.clear();
        liked_ids_.clear();
        for (const auto& tj : arr) {
            Track t = track_from_json(tj);
            if (!t.id.empty()) {
                liked_ids_.insert(t.id);
                liked_tracks_.push_back(std::move(t));
            }
        }
    } catch (...) {}
}

void PlayerProvider::save_liked_tracks_locked() const {
    if (liked_file_.empty()) return;
    try {
        nlohmann::json arr = nlohmann::json::array();
        for (const auto& t : liked_tracks_) arr.push_back(track_to_json(t));
        std::ofstream ofs(liked_file_, std::ios::trunc);
        if (ofs) ofs << arr.dump();
    } catch (...) {}
}

void PlayerProvider::load_prefs_locked() {
    if (prefs_file_.empty()) return;
    std::ifstream ifs(prefs_file_);
    if (!ifs) {
        prefs_.onboarding_completed = false;
        prefs_.glass_pref_initialized = false;
        prefs_.liquid_glass_enabled = pixelzero::GlassSystemConfig::enabled();
        prefs_.favorite_genres = {"Pop", "Bollywood", "R&B & Soul"};
        prefs_.favorite_artists = {"Arijit Singh", "The Weeknd", "PinkPantheress"};
        return;
    }
    try {
        nlohmann::json j = nlohmann::json::parse(ifs);
        prefs_.onboarding_completed = j.value("completed", false);
        prefs_.glass_pref_initialized = j.value("glass_init", false);
        prefs_.liquid_glass_enabled = j.value("liquid_glass", pixelzero::GlassSystemConfig::enabled());
        prefs_.region_code = j.value("region_code", std::string("AUTO"));
        prefs_.detected_country = j.value("detected_country", std::string(""));
        prefs_.audio_quality = j.value("audio_quality", std::string("High"));
        prefs_.gapless_playback = j.value("gapless", true);
        prefs_.normalize_volume = j.value("normalize", true);
        prefs_.auto_queue_recs = j.value("auto_queue", true);
        prefs_.offline_mode = j.value("offline_mode", false);
        prefs_.lyrics_autoscroll = j.value("lyrics_autoscroll", true);
        prefs_.volume = std::clamp(j.value("volume", 0.85f), 0.0f, 1.0f);
        pixelzero::AudioPlayer::instance().set_volume(prefs_.volume);
        if (j.contains("genres") && j["genres"].is_array()) {
            prefs_.favorite_genres = j["genres"].get<std::vector<std::string>>();
        }
        if (j.contains("artists") && j["artists"].is_array()) {
            prefs_.favorite_artists = j["artists"].get<std::vector<std::string>>();
        }
    } catch (...) {}
}

void PlayerProvider::save_prefs_locked() const {
    if (prefs_file_.empty()) return;
    try {
        nlohmann::json j = {
            {"completed", prefs_.onboarding_completed},
            {"glass_init", prefs_.glass_pref_initialized},
            {"liquid_glass", prefs_.liquid_glass_enabled},
            {"region_code", prefs_.region_code},
            {"detected_country", prefs_.detected_country},
            {"audio_quality", prefs_.audio_quality},
            {"gapless", prefs_.gapless_playback},
            {"normalize", prefs_.normalize_volume},
            {"auto_queue", prefs_.auto_queue_recs},
            {"offline_mode", prefs_.offline_mode},
            {"lyrics_autoscroll", prefs_.lyrics_autoscroll},
            {"volume", prefs_.volume},
            {"genres", prefs_.favorite_genres},
            {"artists", prefs_.favorite_artists}
        };
        std::ofstream ofs(prefs_file_, std::ios::trunc);
        if (ofs) ofs << j.dump();
    } catch (...) {}
}

void PlayerProvider::save_queue_db_locked() const {
    MusicDb::instance().save_queue_and_state(
        queue_, current_.id, queue_index_,
        position_sec(),
        shuffle_, repeat_mode_);
}

void PlayerProvider::sync_account_profile_async() {
    YtmApi::fetch_account_profile_async([this](UserProfile prof) {
        if (prof.name.empty() && prof.avatar_url.empty() && prof.email.empty()) return;
        {
            std::lock_guard<std::mutex> lk(data_mu_);
            if (!prof.name.empty()) profile_.name = prof.name;
            if (!prof.email.empty()) profile_.email = prof.email;
            if (!prof.avatar_url.empty()) profile_.avatar_url = prof.avatar_url;
            if (!profile_file_.empty()) {
                try {
                    nlohmann::json j = {
                        {"name", profile_.name},
                        {"email", profile_.email},
                        {"avatar_url", profile_.avatar_url}
                    };
                    std::ofstream ofs(profile_file_, std::ios::trunc);
                    if (ofs) ofs << j.dump();
                } catch (...) {}
            }
        }
        notify_listeners();
    });
}

void PlayerProvider::toggle_follow_artist(const std::string& artist_name, const std::string& avatar_url) {
    if (artist_name.empty()) return;
    bool now_followed = false;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        if (followed_artist_names_.count(artist_name)) {
            followed_artist_names_.erase(artist_name);
            followed_artists_.erase(
                std::remove_if(followed_artists_.begin(), followed_artists_.end(),
                               [&](const FollowedArtist& a) { return a.name == artist_name; }),
                followed_artists_.end());
        } else {
            followed_artist_names_.insert(artist_name);
            followed_artists_.insert(followed_artists_.begin(), FollowedArtist{artist_name, avatar_url});
            now_followed = true;
        }
    }
    MusicDb::instance().set_artist_followed(artist_name, avatar_url, now_followed);
    pixelzero::showToast(now_followed ? ("Following " + artist_name) : ("Unfollowed " + artist_name),
                         now_followed ? pixelzero::Icons.check_circle : pixelzero::Icons.user,
                         now_followed ? pixelzero::Color::from_rgb(0x1ED760) : pixelzero::Color::from_rgb(0xAEAEB2));
    notify_listeners();
}

bool PlayerProvider::is_artist_followed(const std::string& artist_name) const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return followed_artist_names_.count(artist_name) > 0;
}

std::vector<FollowedArtist> PlayerProvider::followed_artists() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return followed_artists_;
}

void PlayerProvider::load_profile_locked() {
    profile_ = UserProfile{};
    if (profile_file_.empty()) return;
    std::ifstream ifs(profile_file_);
    if (!ifs) return;
    try {
        nlohmann::json j = nlohmann::json::parse(ifs);
        profile_.name = j.value("name", std::string(""));
        profile_.email = j.value("email", std::string(""));
        std::string av = j.value("avatar_url", std::string(""));
        if (av.empty()) av = j.value("avatar", std::string(""));
        profile_.avatar_url = std::move(av);
    } catch (...) {}
}

void PlayerProvider::record_search_query(const std::string& query) {
    std::string clean = query;
    while (!clean.empty() && clean.front() == ' ') clean.erase(clean.begin());
    while (!clean.empty() && clean.back() == ' ') clean.pop_back();
    if (clean.size() < 2) return;

    MusicDb::instance().record_search(clean);
    std::lock_guard<std::mutex> lk(data_mu_);
    recent_searches_.erase(
        std::remove(recent_searches_.begin(), recent_searches_.end(), clean),
        recent_searches_.end());
    recent_searches_.insert(recent_searches_.begin(), clean);
    if (recent_searches_.size() > 10) recent_searches_.resize(10);
    save_search_history_locked();
}

void PlayerProvider::clear_search_history() {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        recent_searches_.clear();
        MusicDb::instance().clear_search_history();
        if (!history_file_.empty()) {
            std::error_code ec;
            std::filesystem::remove(history_file_, ec);
        }
    }
    notify_listeners();
}

void PlayerProvider::bootstrap_live_catalog() {
    if (bootstrapped_) return;
    bootstrapped_ = true;

    std::string cdir = pixelzero::CacheManager::instance().cache_dir();
    if (!cdir.empty()) {
        // 1) Extract the embedded 128x128 Aeri Music logo PNG into cache dir.
        //    Compare against the cached copy so an app update that ships a new
        //    logo replaces the old cached image instead of showing stale art.
        std::string logo_path = cdir + "/app_logo.png";
        bool logo_needs_write = true;
        {
            std::ifstream existing(logo_path, std::ios::binary | std::ios::ate);
            if (existing && existing.tellg() == static_cast<std::streamoff>(kAppLogoPngSize)) {
                existing.seekg(0, std::ios::beg);
                std::vector<char> cached(kAppLogoPngSize);
                if (existing.read(cached.data(), static_cast<std::streamsize>(cached.size())) &&
                    std::memcmp(cached.data(), kAppLogoPng, kAppLogoPngSize) == 0) {
                    logo_needs_write = false;
                }
            }
        }
        if (logo_needs_write) {
            std::ofstream ofs(logo_path, std::ios::binary | std::ios::trunc);
            if (ofs) {
                ofs.write(reinterpret_cast<const char*>(kAppLogoPng),
                          static_cast<std::streamsize>(kAppLogoPngSize));
            }
        }

        // 2) Open relational SQLite3 DB (`pixel0music.db`) & restore persisted queue, playback state, likes, playlists, followed artists & search history!
        const auto root = library_root(cdir);
        std::error_code storage_error;
        std::filesystem::create_directories(root, storage_error);
        if (storage_error || !MusicDb::instance().open(root + "/pixel0music.db", cdir + "/pixel0music.db")) {
            bootstrapped_ = false;
            pixelzero::showToast("Could not open your music library", pixelzero::Icons.info);
            return;
        }
        if (root != cdir) {
            std::filesystem::copy_file(cdir + "/user_prefs.json", root + "/user_prefs.json",
                                       std::filesystem::copy_options::skip_existing, storage_error);
        }
        {
            std::lock_guard<std::mutex> lk(data_mu_);
            history_file_ = cdir + "/search_history.txt";
            playlists_file_ = cdir + "/playlists.json";
            liked_file_ = cdir + "/liked_tracks.json";
            prefs_file_ = root + "/user_prefs.json";
            profile_file_ = cdir + "/user_profile.json";
            taste_.load(root + "/listening_v1.json");
            rebuild_history_locked();
            load_prefs_locked();
            load_profile_locked();

            // Load from relational SQLite DB (one-time migration of legacy files, then remove legacy files so cleared data stays cleared!)
            std::error_code mig_ec;
            auto db_hist = MusicDb::instance().load_search_history();
            if (!db_hist.empty()) {
                recent_searches_ = std::move(db_hist);
            } else if (std::filesystem::exists(history_file_, mig_ec)) {
                load_search_history_locked();
                for (const auto& q : recent_searches_) MusicDb::instance().record_search(q);
                if (MusicDb::instance().load_search_history().size() == recent_searches_.size() && !recent_searches_.empty())
                    std::filesystem::remove(history_file_, mig_ec);
            }

            auto db_pls = MusicDb::instance().load_playlists();
            if (!db_pls.empty()) {
                playlists_ = std::move(db_pls);
            } else if (std::filesystem::exists(playlists_file_, mig_ec)) {
                load_playlists_locked();
                if (!playlists_.empty()) MusicDb::instance().save_playlists(playlists_);
                if (MusicDb::instance().load_playlists().size() == playlists_.size() && !playlists_.empty())
                    std::filesystem::remove(playlists_file_, mig_ec);
            }

            auto db_liked = MusicDb::instance().load_liked_tracks();
            if (!db_liked.empty()) {
                liked_tracks_ = std::move(db_liked);
                liked_ids_.clear();
                for (const auto& t : liked_tracks_) liked_ids_.insert(t.id);
            } else if (std::filesystem::exists(liked_file_, mig_ec)) {
                load_liked_tracks_locked();
                for (const auto& t : liked_tracks_) MusicDb::instance().set_liked(t, true);
                if (MusicDb::instance().load_liked_tracks().size() == liked_tracks_.size() && !liked_tracks_.empty())
                    std::filesystem::remove(liked_file_, mig_ec);
            }

            followed_artists_ = MusicDb::instance().load_followed_artists();
            followed_artist_names_.clear();
            for (const auto& fa : followed_artists_) followed_artist_names_.insert(fa.name);

            // Restore exact persisted Queue & Playback Resume State (if user previously played something!)
            auto db_q = MusicDb::instance().load_queue();
            auto db_ps = MusicDb::instance().load_playback_state();
            if (!db_q.empty() && db_ps.valid) {
                queue_ = std::move(db_q);
                queue_index_ = std::min(db_ps.queue_index, queue_.size() - 1);
                current_ = queue_[queue_index_];
                shuffle_ = db_ps.shuffle;
                repeat_mode_ = db_ps.repeat_mode;
                pending_seek_ = db_ps.current_audio_id == current_.id
                    ? std::clamp(db_ps.position_sec, 0.0f, current_.duration_sec) : 0.0f;
            }

            // First launch: lock in whatever device-power auto-detection picked; thereafter honor user toggle!
            if (!prefs_.glass_pref_initialized) {
                prefs_.glass_pref_initialized = true;
                prefs_.liquid_glass_enabled = pixelzero::GlassSystemConfig::enabled();
                save_prefs_locked();
            } else {
                pixelzero::GlassSystemConfig::set_auto_adaptive(false);
                pixelzero::GlassSystemConfig::set_enabled(prefs_.liquid_glass_enabled);
            }

            std::vector<Track> cached_tracks;
            std::vector<AlbumItem> cached_cards;
            if (YtmApi::load_cached_home(cdir, cached_tracks, cached_cards)) {
                live_tracks_ = cached_tracks;
                search_results_ = cached_tracks;
                home_cards_ = cached_cards;
                MusicDb::instance().upsert_audios(cached_tracks);
            }
        }

        // 3) Load persisted YouTube Music session + fetch real Google Account Name/Avatar/Email!
        if (YtmApi::init_session(cdir)) {
            sync_account_profile_async();
        }

        // 4) Auto-complete onboarding & sync account IMMEDIATELY the instant Google Sign-In closes (no restart needed!)
        pixelzero::CacheManager::instance().set_on_app_resumed([this, cdir]() {
            std::string flag = cdir + "/auth_completed.flag";
            std::string cpath = cdir + "/session_cookie.txt";
            std::error_code ec;
            bool has_flag = std::filesystem::exists(flag, ec);
            bool newly_authed = has_flag || (!YtmApi::is_signed_in() && std::filesystem::exists(cpath, ec));
            if (newly_authed) {
                if (has_flag) std::filesystem::remove(flag, ec);
                if (YtmApi::init_session(cdir)) {
                    {
                        std::lock_guard<std::mutex> lk(data_mu_);
                        load_profile_locked();
                        prefs_.onboarding_completed = true;
                        save_prefs_locked();
                    }
                    notify_listeners();
                    pixelzero::showToast("Connected! Personalizing your feed...",
                                         pixelzero::Icons.check_circle,
                                         pixelzero::Color::from_rgb(0x30D158));
                    // If signed in to YouTube Music, automatically import user's existing YTM playlists into Library!
    if (YtmApi::is_signed_in()) {
        YtmApi::fetch_user_ytm_playlists_async([this](std::vector<UserPlaylist> ytm_pls) {
            if (ytm_pls.empty()) return;
            bool changed = false;
            {
                std::lock_guard<std::mutex> lk(data_mu_);
                std::unordered_set<std::string> existing_ids;
                for (const auto& p : playlists_) existing_ids.insert(p.id);
                for (auto& yp : ytm_pls) {
                    if (existing_ids.insert(yp.id).second) {
                        playlists_.push_back(std::move(yp));
                        changed = true;
                    }
                }
                if (changed) save_playlists_locked();
            }
            if (changed) notify_listeners();
        });
    }

    refresh_personalized_feed();
                }
            }
        });
    }

    // 4) If offline catalog already has >= 16 rich tracks, pre-warm covers & skip redundant boot burst
    //    (prevents YouTube rate-limiting on rapid restarts; onboarding/Taste Tuner triggers fresh fetch!)
    bool has_cached_catalog = false;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        has_cached_catalog = (live_tracks_.size() >= 16 && prefs_.onboarding_completed);
    }
    if (has_cached_catalog) {
        auto trs = live_tracks();
        for (size_t i = 0; i < std::min<size_t>(12, trs.size()); ++i) {
            if (!trs[i].artwork_url.empty()) pixelzero::CacheManager::instance().get_or_fetch(trs[i].artwork_url);
        }
        fetch_lyrics_for_current();
    } else {
        // If signed in to YouTube Music, automatically import user's existing YTM playlists into Library!
    if (YtmApi::is_signed_in()) {
        YtmApi::fetch_user_ytm_playlists_async([this](std::vector<UserPlaylist> ytm_pls) {
            if (ytm_pls.empty()) return;
            bool changed = false;
            {
                std::lock_guard<std::mutex> lk(data_mu_);
                std::unordered_set<std::string> existing_ids;
                for (const auto& p : playlists_) existing_ids.insert(p.id);
                for (auto& yp : ytm_pls) {
                    if (existing_ids.insert(yp.id).second) {
                        playlists_.push_back(std::move(yp));
                        changed = true;
                    }
                }
                if (changed) save_playlists_locked();
            }
            if (changed) notify_listeners();
        });
    }

    refresh_personalized_feed();
    }
}

void PlayerProvider::refresh_personalized_feed() {
    if (home_loading_) return;
    home_loading_ = true;
    const uint32_t round = ++refresh_round_;
    notify_listeners();

    UserPreferences p = preferences();
    std::vector<std::string> signals;
    std::unordered_set<std::string> seen_sig;
    auto add_sig = [&](const std::string& s) {
        if (!s.empty() && signals.size() < 8 && seen_sig.insert(s).second) {
            signals.push_back(s);
        }
    };

    Track radio_seed{};
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        if (!taste_.languages.empty()) {
            auto choice = taste_.languages.begin();
            std::advance(choice, (round-1) % taste_.languages.size());
            add_sig(*choice + " songs");
        }
        if (!taste_.genres.empty()) {
            auto choice = taste_.genres.begin();
            std::advance(choice, (round-1) % taste_.genres.size());
            add_sig(*choice + " music");
        }
        for (auto it = taste_.events.rbegin(); it != taste_.events.rend() && signals.size()<3; ++it)
            if (it->points >= 3 && taste_.allows(it->track)) add_sig(it->track.artist);
        // 1. Followed artists (highest affinity — rotate order on each pull!)
        if (!followed_artists_.empty()) {
            for (size_t i = 0; i < followed_artists_.size() && signals.size() < 3; ++i) {
                add_sig(followed_artists_[(i + round) % followed_artists_.size()].name);
            }
        }
        // 2. Top played artists from listening history
        if (!artist_play_counts_.empty()) {
            std::vector<std::pair<uint32_t, std::string>> ranked;
            for (const auto& [name, cnt] : artist_play_counts_) ranked.emplace_back(cnt, name);
            std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            for (size_t i = 0; i < ranked.size() && signals.size() < 5; ++i) {
                add_sig(ranked[(i + round) % ranked.size()].second);
            }
        }
        // 3. Recent search queries
        for (const auto& q : recent_searches_) add_sig(q);

        // 4. Pick a rotating Radio Seed from Last Played / Queue / Liked Songs!
        std::vector<Track> seed_pool;
        if (!current_.id.empty()) seed_pool.push_back(current_);
        for (const auto& t : play_history_) {
            if (seed_pool.size() >= 4) break;
            seed_pool.push_back(t);
        }
        for (const auto& t : liked_tracks_) {
            if (!t.id.empty()) seed_pool.push_back(t);
            if (seed_pool.size() >= 8) break;
        }
        for (const auto& t : queue_) {
            if (!t.id.empty()) seed_pool.push_back(t);
            if (seed_pool.size() >= 14) break;
        }
        std::erase_if(seed_pool, [&](const Track& t){return !taste_.allows(t);});
        if (!seed_pool.empty()) {
            radio_seed = seed_pool[round % seed_pool.size()];
            add_sig(radio_seed.artist);
        }
    }

    struct RefreshGather {
        std::mutex mu;
        std::vector<Track> home_tracks;
        std::vector<Track> radio_tracks;
        std::vector<AlbumItem> cards;
        std::string country;
        int remaining = 1;
    };
    auto gather = std::make_shared<RefreshGather>();
    if (!radio_seed.id.empty()) gather->remaining = 2;

    auto finish_if_ready = [this, gather, round]() {
        std::vector<Track> merged;
        std::vector<AlbumItem> cards;
        std::string detected_cc;
        {
            std::lock_guard<std::mutex> lk(gather->mu);
            if (--gather->remaining > 0) return;
            detected_cc = gather->country;
            cards = std::move(gather->cards);

            // Interleave personalized Radio recommendations + Home tracks (fresh tracks first!)
            std::unordered_set<std::string> seen_ids;
            size_t ir = 0, ih = 0;
            // Rotate home starting offset slightly on subsequent refreshes so fresh tracks surface at top
            if (!gather->home_tracks.empty() && round > 1) {
                size_t shift = (round * 3) % gather->home_tracks.size();
                std::rotate(gather->home_tracks.begin(), gather->home_tracks.begin() + static_cast<std::ptrdiff_t>(shift), gather->home_tracks.end());
            }
            while ((ir < gather->radio_tracks.size() || ih < gather->home_tracks.size()) && merged.size() < 32) {
                if (ir < gather->radio_tracks.size()) {
                    const auto& t = gather->radio_tracks[ir++];
                    if (!t.id.empty() && seen_ids.insert(t.id).second) merged.push_back(t);
                }
                if (ih < gather->home_tracks.size()) {
                    const auto& t = gather->home_tracks[ih++];
                    if (!t.id.empty() && seen_ids.insert(t.id).second) merged.push_back(t);
                }
            }
        }

        home_loading_ = false;
        if (!detected_cc.empty()) {
            std::lock_guard<std::mutex> lk(data_mu_);
            if (prefs_.detected_country != detected_cc) {
                prefs_.detected_country = detected_cc;
                save_prefs_locked();
            }
        }
        if (!merged.empty()) {
            MusicDb::instance().upsert_audios(merged);
            {
                std::lock_guard<std::mutex> lk(data_mu_);
                live_tracks_ = merged;
                if (search_results_.size() <= 6) search_results_ = merged;
                if (!cards.empty()) home_cards_ = cards;
            }
            for (size_t i = 0; i < std::min<size_t>(14, merged.size()); ++i) {
                if (!merged[i].artwork_url.empty()) {
                    pixelzero::CacheManager::instance().get_or_fetch(merged[i].artwork_url);
                }
            }
            for (size_t i = 0; i < std::min<size_t>(8, cards.size()); ++i) {
                if (!cards[i].artwork_url.empty()) {
                    pixelzero::CacheManager::instance().get_or_fetch(cards[i].artwork_url);
                }
            }
        }
        fetch_lyrics_for_current();
        notify_listeners();
    };

    if (!radio_seed.id.empty()) {
        YtmApi::fetch_radio_async(radio_seed.id, radio_seed.title, radio_seed.artist,
            [gather, finish_if_ready](std::vector<Track> recs) {
                {
                    std::lock_guard<std::mutex> lk(gather->mu);
                    gather->radio_tracks = std::move(recs);
                }
                finish_if_ready();
            });
    }

    YtmApi::fetch_home_async([gather, finish_if_ready](std::vector<Track> tracks, std::vector<AlbumItem> cards, std::string detected_cc) {
        {
            std::lock_guard<std::mutex> lk(gather->mu);
            gather->home_tracks = std::move(tracks);
            gather->cards = std::move(cards);
            gather->country = std::move(detected_cc);
        }
        finish_if_ready();
    }, p.region_code, std::move(signals));
}

void PlayerProvider::reload_google_session() {
    std::string cdir = pixelzero::CacheManager::instance().cache_dir();
    if (!cdir.empty() && YtmApi::init_session(cdir)) {
        {
            std::lock_guard<std::mutex> lk(data_mu_);
            load_profile_locked();
        }
        sync_account_profile_async();
        pixelzero::showToast("YouTube Music account synced!", pixelzero::Icons.check_circle, pixelzero::Color::from_rgb(0x30D158));
        // If signed in to YouTube Music, automatically import user's existing YTM playlists into Library!
    if (YtmApi::is_signed_in()) {
        YtmApi::fetch_user_ytm_playlists_async([this](std::vector<UserPlaylist> ytm_pls) {
            if (ytm_pls.empty()) return;
            bool changed = false;
            {
                std::lock_guard<std::mutex> lk(data_mu_);
                std::unordered_set<std::string> existing_ids;
                for (const auto& p : playlists_) existing_ids.insert(p.id);
                for (auto& yp : ytm_pls) {
                    if (existing_ids.insert(yp.id).second) {
                        playlists_.push_back(std::move(yp));
                        changed = true;
                    }
                }
                if (changed) save_playlists_locked();
            }
            if (changed) notify_listeners();
        });
    }

    refresh_personalized_feed();
    } else {
        pixelzero::showToast("Sign in via Google to sync account", pixelzero::Icons.info, pixelzero::Color::from_rgb(0xFA2D48));
    }
}

UserProfile PlayerProvider::user_profile() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return profile_;
}

void PlayerProvider::sign_out(bool clear_feed) {
    YtmApi::clear_session();
    std::string cdir = pixelzero::CacheManager::instance().cache_dir();
    std::error_code ec;
    if (!cdir.empty()) {
        std::filesystem::remove(cdir + "/user_profile.json", ec);
        if (clear_feed) {
            std::filesystem::remove(cdir + "/home_catalog.json", ec);
        }
    }
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        profile_ = UserProfile{};
        if (clear_feed) {
            taste_ = Taste{.path=taste_.path};
            taste_.save();
            rebuild_history_locked();
            live_tracks_.clear();
            home_cards_.clear();
            search_results_.clear();
            prefs_.onboarding_completed = false;
            save_prefs_locked();
        }
    }
    if (clear_feed) {
        pixelzero::Navigator::push_and_remove_until("/", [](const std::string&) { return false; });
        pixelzero::showToast("Signed out & feed cleared", pixelzero::Icons.info, pixelzero::Color::from_rgb(0xFA2D48));
    } else {
        pixelzero::showToast("Signed out (feed preserved)", pixelzero::Icons.check_circle, pixelzero::Color::from_rgb(0x30D158));
    }
    notify_listeners();
}

void PlayerProvider::set_liquid_glass_pref(bool enabled) {
    pixelzero::GlassSystemConfig::set_auto_adaptive(false);
    pixelzero::GlassSystemConfig::set_enabled(enabled);
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        prefs_.glass_pref_initialized = true;
        prefs_.liquid_glass_enabled = enabled;
        save_prefs_locked();
    }
    notify_listeners();
}

void PlayerProvider::set_audio_quality(const std::string& quality) {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        prefs_.audio_quality = quality;
        save_prefs_locked();
    }
    pixelzero::showToast("Audio quality set to " + quality, pixelzero::Icons.music, pixelzero::Color::from_rgb(0xFA2D48));
    notify_listeners();
}

void PlayerProvider::set_gapless_playback(bool on) {
    { std::lock_guard<std::mutex> lk(data_mu_); prefs_.gapless_playback = on; save_prefs_locked(); }
    notify_listeners();
}

void PlayerProvider::set_normalize_volume(bool on) {
    { std::lock_guard<std::mutex> lk(data_mu_); prefs_.normalize_volume = on; save_prefs_locked(); }
    notify_listeners();
}

void PlayerProvider::set_auto_queue_recs(bool on) {
    { std::lock_guard<std::mutex> lk(data_mu_); prefs_.auto_queue_recs = on; save_prefs_locked(); }
    notify_listeners();
}

void PlayerProvider::set_offline_mode(bool on) {
    { std::lock_guard<std::mutex> lk(data_mu_); prefs_.offline_mode = on; save_prefs_locked(); }
    pixelzero::showToast(on ? "Offline Mode enabled" : "Online streaming enabled", pixelzero::Icons.wifi, pixelzero::Color::from_rgb(0x0A84FF));
    notify_listeners();
}

void PlayerProvider::set_lyrics_autoscroll(bool on) {
    { std::lock_guard<std::mutex> lk(data_mu_); prefs_.lyrics_autoscroll = on; save_prefs_locked(); }
    notify_listeners();
}

void PlayerProvider::set_volume(float vol) {
    float clamped = std::clamp(vol, 0.0f, 1.0f);
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        prefs_.volume = clamped;
        save_prefs_locked();
    }
    pixelzero::AudioPlayer::instance().set_volume(clamped);
}

void PlayerProvider::set_region_code(const std::string& code) {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        prefs_.region_code = code;
        save_prefs_locked();
    }
    pixelzero::showToast("Updating music feed for region...", pixelzero::Icons.globe, pixelzero::Color::from_rgb(0x0A84FF));
    // If signed in to YouTube Music, automatically import user's existing YTM playlists into Library!
    if (YtmApi::is_signed_in()) {
        YtmApi::fetch_user_ytm_playlists_async([this](std::vector<UserPlaylist> ytm_pls) {
            if (ytm_pls.empty()) return;
            bool changed = false;
            {
                std::lock_guard<std::mutex> lk(data_mu_);
                std::unordered_set<std::string> existing_ids;
                for (const auto& p : playlists_) existing_ids.insert(p.id);
                for (auto& yp : ytm_pls) {
                    if (existing_ids.insert(yp.id).second) {
                        playlists_.push_back(std::move(yp));
                        changed = true;
                    }
                }
                if (changed) save_playlists_locked();
            }
            if (changed) notify_listeners();
        });
    }

    refresh_personalized_feed();
}

void PlayerProvider::clear_audio_cache() {
    std::string cdir = pixelzero::CacheManager::instance().cache_dir();
    if (!cdir.empty()) {
        std::error_code ec;
        for (const auto& ent : std::filesystem::directory_iterator(cdir + "/audio", ec)) {
            if (ent.is_regular_file(ec)) std::filesystem::remove(ent.path(), ec);
        }
    }
    invalidate_download_cache();
    pixelzero::showToast("Downloaded audio cache cleared", pixelzero::Icons.trash, pixelzero::Color::from_rgb(0xFF453A));
    notify_listeners();
}

void PlayerProvider::clear_image_cache() {
    pixelzero::CacheManager::instance().clear_all();
    pixelzero::showToast("Image & API cache cleared", pixelzero::Icons.trash, pixelzero::Color::from_rgb(0x30D158));
    notify_listeners();
}

void PlayerProvider::toggle_favorite_genre(const std::string& genre) {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        auto& v = prefs_.favorite_genres;
        auto it = std::find(v.begin(), v.end(), genre);
        if (it != v.end()) v.erase(it);
        else v.push_back(genre);
        save_prefs_locked();
    }
    notify_listeners();
}

void PlayerProvider::toggle_favorite_artist(const std::string& artist) {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        auto& v = prefs_.favorite_artists;
        auto it = std::find(v.begin(), v.end(), artist);
        if (it != v.end()) v.erase(it);
        else v.push_back(artist);
        save_prefs_locked();
    }
    notify_listeners();
}

void PlayerProvider::complete_onboarding() {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        prefs_.onboarding_completed = true;
        save_prefs_locked();
    }
    pixelzero::Navigator::trigger_tab_transition();
    // If signed in to YouTube Music, automatically import user's existing YTM playlists into Library!
    if (YtmApi::is_signed_in()) {
        YtmApi::fetch_user_ytm_playlists_async([this](std::vector<UserPlaylist> ytm_pls) {
            if (ytm_pls.empty()) return;
            bool changed = false;
            {
                std::lock_guard<std::mutex> lk(data_mu_);
                std::unordered_set<std::string> existing_ids;
                for (const auto& p : playlists_) existing_ids.insert(p.id);
                for (auto& yp : ytm_pls) {
                    if (existing_ids.insert(yp.id).second) {
                        playlists_.push_back(std::move(yp));
                        changed = true;
                    }
                }
                if (changed) save_playlists_locked();
            }
            if (changed) notify_listeners();
        });
    }

    refresh_personalized_feed();
    notify_listeners();
}

bool PlayerProvider::onboarding_completed() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return prefs_.onboarding_completed;
}

UserPreferences PlayerProvider::preferences() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return prefs_;
}

void PlayerProvider::fetch_lyrics_for_current() {
    Track snap = current_track();
    if (snap.artist.empty() || snap.title.empty()) return;
    std::string tid = snap.id;
    LyricsStore::fetch_synced_async(snap.artist, snap.title, [this, tid](std::vector<LyricLine> lines) {
        if (lines.empty()) return;
        {
            std::lock_guard<std::mutex> lk(data_mu_);
            if (current_.id == tid) current_.lyrics = std::move(lines);
        }
        notify_listeners();
    });
}

void PlayerProvider::search_live_api(const std::string& query) {
    const auto generation = ++search_generation_;
    record_search_query(query);
    notify_listeners();
    YtmApi::search_async(query, [this, generation](std::vector<Track> tracks) {
        {
            std::lock_guard<std::mutex> lk(data_mu_);
            if (generation != search_generation_) return;
            search_results_ = tracks;
            ++search_pool_version_;
        }
        for (size_t i = 0; i < std::min<size_t>(8, tracks.size()); ++i) {
            if (!tracks[i].artwork_url.empty())
                pixelzero::CacheManager::instance().get_or_fetch(tracks[i].artwork_url);
        }
        notify_listeners();
    });
}

Track PlayerProvider::current_track() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return current_;
}

float PlayerProvider::duration_sec() const noexcept {
    std::lock_guard<std::mutex> lk(data_mu_);
    return std::max(1.0f, current_.duration_sec);
}

bool PlayerProvider::is_liked(const std::string& id) const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return liked_ids_.count(id) > 0;
}

void PlayerProvider::invalidate_download_cache() {
    std::lock_guard<std::mutex> lk(data_mu_);
    download_cache_valid_ = false;
}

void PlayerProvider::refresh_download_cache_locked() const {
    if (download_cache_valid_) return;
    downloaded_ids_cache_.clear();
    downloaded_bytes_cache_ = 0;
    std::string cdir = pixelzero::CacheManager::instance().cache_dir();
    if (!cdir.empty()) {
        std::string audio_dir = cdir + "/audio";
        std::error_code ec;
        if (std::filesystem::exists(audio_dir, ec)) {
            for (const auto& ent : std::filesystem::directory_iterator(audio_dir, ec)) {
                if (!ent.is_regular_file(ec)) continue;
                auto p = ent.path();
                if (!cached_container(p)) continue;
                uint64_t fsz = ent.file_size(ec);
                if (!ec && fsz >= 16384) {
                    downloaded_ids_cache_.insert(p.stem().string());
                    downloaded_bytes_cache_ += fsz;
                }
            }
        }
    }
    download_cache_valid_ = true;
    download_cache_ts_ = std::chrono::steady_clock::now();
}

bool PlayerProvider::is_downloaded(const std::string& id) const {
    if (id.empty()) return false;
    std::lock_guard<std::mutex> lk(data_mu_);
    refresh_download_cache_locked();
    return downloaded_ids_cache_.count(id) > 0;
}

std::vector<Track> PlayerProvider::queue() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return queue_;
}

std::vector<std::pair<size_t, Track>> PlayerProvider::upcoming_queue() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    std::vector<std::pair<size_t, Track>> out;
    if (queue_index_ + 1 < queue_.size()) {
        for (size_t i = queue_index_ + 1; i < queue_.size(); ++i) {
            out.emplace_back(i, queue_[i]);
        }
    }
    return out;
}

std::vector<std::pair<size_t, Track>> PlayerProvider::history_queue() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    std::vector<std::pair<size_t, Track>> out;
    for (size_t i = queue_index_; i > 0; --i) {
        out.emplace_back(i - 1, queue_[i - 1]);
    }
    return out;
}

std::vector<Track> PlayerProvider::recently_played() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return play_history_;
}

void PlayerProvider::rebuild_history_locked() {
    artist_play_counts_.clear();
    play_history_.clear();
    total_plays_ = 0;
    std::unordered_set<std::string> ids;
    for (auto it=taste_.events.rbegin(); it!=taste_.events.rend(); ++it) {
        if (it->points <= 0) continue;
        ++total_plays_;
        if (!it->track.artist.empty()) ++artist_play_counts_[it->track.artist];
        if (play_history_.size()<100 && ids.insert(it->track.id).second)
            play_history_.push_back(it->track);
    }
}

Taste PlayerProvider::taste() const {
    std::lock_guard lk(data_mu_);
    return taste_;
}

void PlayerProvider::edit_taste(std::function<void(Taste&)> edit) {
    bool saved;
    {
        std::lock_guard lk(data_mu_);
        edit(taste_);
        rebuild_history_locked();
        saved = taste_.save();
    }
    if (!saved) pixelzero::showToast("Preferences only applied for this session",pixelzero::Icons.info);
    notify_listeners();
}

std::vector<Track> PlayerProvider::recommendations() const {
    std::lock_guard lk(data_mu_);
    return taste_.rank(live_tracks_.empty() ? queue_ : live_tracks_, liked_tracks_,
                       followed_artists_, playlists_, std::time(nullptr));
}

void PlayerProvider::clear_play_history() {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        taste_.events.clear();
        taste_.save();
        rebuild_history_locked();
    }
    pixelzero::showToast("Listening history cleared", pixelzero::Icons.trash, pixelzero::Color::from_rgb(0xAEAEB2));
    notify_listeners();
}

size_t PlayerProvider::current_queue_index() const noexcept {
    std::lock_guard<std::mutex> lk(data_mu_);
    return queue_index_;
}

std::vector<Track> PlayerProvider::live_tracks() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return live_tracks_.empty() ? queue_ : live_tracks_;
}

std::vector<Track> PlayerProvider::liked_tracks() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return liked_tracks_;
}

std::vector<Track> PlayerProvider::downloaded_tracks() const {
    std::vector<Track> out;
    std::lock_guard<std::mutex> lk(data_mu_);
    refresh_download_cache_locked();
    if (downloaded_ids_cache_.empty()) return out;

    // Build lookup of known track metadata across home, queue, likes, playlists & search!
    std::unordered_map<std::string, const Track*> known;
    auto add_k = [&](const Track& t) { if (!t.id.empty() && !known.count(t.id)) known[t.id] = &t; };
    add_k(current_);
    for (const auto& t : live_tracks_) add_k(t);
    for (const auto& t : queue_) add_k(t);
    for (const auto& t : liked_tracks_) add_k(t);
    for (const auto& t : search_results_) add_k(t);
    for (const auto& pl : playlists_) for (const auto& t : pl.tracks) add_k(t);

    out.reserve(downloaded_ids_cache_.size());
    for (const auto& id : downloaded_ids_cache_) {
        if (auto it = known.find(id); it != known.end()) {
            out.push_back(*it->second);
        } else {
            out.push_back(Track{
                .id = id,
                .title = "Cached Track (" + id + ")",
                .artist = "Offline Audio",
                .album = "Downloaded",
                .artwork_url = "https://i.ytimg.com/vi/" + id + "/hqdefault.jpg"
            });
        }
    }
    return out;
}

uint64_t PlayerProvider::downloaded_bytes() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    refresh_download_cache_locked();
    return downloaded_bytes_cache_;
}

std::vector<UserPlaylist> PlayerProvider::playlists() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return playlists_;
}

std::vector<AlbumItem> PlayerProvider::home_cards() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return home_cards_;
}

std::vector<Track> PlayerProvider::search_results() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return search_results_.empty() ? queue_ : search_results_;
}

std::vector<std::string> PlayerProvider::recent_searches() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return recent_searches_;
}

void PlayerProvider::remove_from_queue(const std::string& track_id, size_t index) {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        if (index == SIZE_MAX) {
            for (size_t i = 0; i < queue_.size(); ++i) {
                if (i != queue_index_ && queue_[i].id == track_id) { index = i; break; }
            }
        }
        if (index >= queue_.size() || index == queue_index_ || queue_[index].id != track_id) return;
        queue_.erase(queue_.begin() + static_cast<std::ptrdiff_t>(index));
        if (index < queue_index_) --queue_index_;
        ++radio_generation_;
        save_queue_db_locked();
    }
    notify_listeners();
}

void PlayerProvider::refresh_radio_queue() {
    Track cur;
    uint64_t generation;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        cur = current_;
        queue_.clear();
        if (!cur.id.empty()) queue_.push_back(cur);
        queue_index_ = 0;
        generation = ++radio_generation_;
        save_queue_db_locked();
    }
    notify_listeners();
    if (cur.id.empty()) return;
    YtmApi::fetch_radio_async(cur.id, cur.title, cur.artist, [this, generation, seed_id = cur.id](std::vector<Track> recs) {
        if (recs.empty()) return;
        {
            std::lock_guard<std::mutex> lk(data_mu_);
            if (generation != radio_generation_ || current_.id != seed_id) return;
            std::vector<Track> next_q;
            next_q.push_back(current_);
            std::unordered_set<std::string> seen;
            seen.insert(current_.id);
            for (const auto& r : taste_.rank(recs, liked_tracks_, followed_artists_, playlists_,
                                              std::time(nullptr), &current_)) {
                if (!r.id.empty() && !seen.count(r.id)) {
                    next_q.push_back(r);
                    seen.insert(r.id);
                }
            }
            queue_ = std::move(next_q);
            queue_index_ = 0;
            save_queue_db_locked();
        }
        notify_listeners();
    });
}

void PlayerProvider::start_playback_for_track(const Track& track, float resume) {
    const uint64_t my_play_gen = ++play_gen_;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        current_ = track;
        ++radio_generation_;
        pending_seek_ = resume;
        clock_ = {};
        save_queue_db_locked();
    }

    if (resume <= 0.0f) pending_seek_ = -1.0f;
    pixelzero::MediaMetadata meta{
        .id = track.id,
        .title = track.title,
        .artist = track.artist,
        .album = track.album,
        .artwork_url = track.artwork_url,
        .duration_sec = track.duration_sec
    };

    std::string cdir = pixelzero::CacheManager::instance().cache_dir();
    std::string local_audio{};
    bool already_cached = false;
    if (!cdir.empty() && !track.id.empty()) {
        for (const char* ext : {".m4a", ".mp4"}) {
            std::string cand = cdir + "/audio/" + track.id + ext;
            if (cached_container(cand)) {
                local_audio = cand;
                already_cached = true;
                break;
            }
        }
    }

    if (already_cached) {
        pixelzero::AudioPlayer::instance().load_and_play(local_audio, meta);
    } else if (!track.stream_url.empty()) {
        pixelzero::showToast("Buffering…", pixelzero::Icons.music, pixelzero::Color::from_rgb(0x1ED760), true, 2.2f);
        pixelzero::AudioPlayer::instance().load_and_play(track.stream_url, meta);
    } else if (!track.id.empty()) {
        pixelzero::showToast("Buffering…", pixelzero::Icons.music, pixelzero::Color::from_rgb(0x1ED760), true, 2.2f);
        pixelzero::AudioPlayer::instance().prepare_buffering(meta);
        std::string vid = track.id;
        YtmApi::resolve_stream_url_async(
            vid, track.title, track.artist,
            [this, my_play_gen]() { return play_gen_.load(std::memory_order_acquire) != my_play_gen; },
            [this, vid, meta, my_play_gen](std::string url, std::string ua, float dur) {
                if (play_gen_.load(std::memory_order_acquire) != my_play_gen) return;
                if (url.empty()) {
                    pixelzero::AudioPlayer::instance().set_buffering(false);
                    pixelzero::showToast("Could not stream track — try another", pixelzero::Icons.info, pixelzero::Color::from_rgb(0xFF453A), true, 2.2f);
                    return;
                }
                {
                    std::lock_guard<std::mutex> lk(data_mu_);
                    if (current_.id != vid) return;
                    current_.stream_url = url;
                    if (dur > 1.0f) current_.duration_sec = dur;
                }
                pixelzero::MediaMetadata m = meta;
                m.user_agent = std::move(ua);
                if (dur > 1.0f) m.duration_sec = dur;
                pixelzero::AudioPlayer::instance().load_and_play(url, m);
                notify_listeners();
            });
    }

    fetch_lyrics_for_current();
    notify_listeners();
}

void PlayerProvider::append_radio_if_low(const Track& seed) {
    uint64_t generation;
    bool should_fetch = false;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        generation = radio_generation_;
        if (prefs_.auto_queue_recs && (queue_.empty() || queue_index_ + 3 >= queue_.size())) {
            should_fetch = true;
        }
    }
    if (!should_fetch || (seed.id.empty() && seed.artist.empty())) return;

    std::string seed_id = seed.id;
    YtmApi::fetch_radio_async(seed_id, seed.title, seed.artist, [this, seed_id, generation](std::vector<Track> recs) {
        if (recs.empty()) return;
        {
            std::lock_guard<std::mutex> lk(data_mu_);
            if (!prefs_.auto_queue_recs || generation != radio_generation_ || current_.id != seed_id) return;
            std::unordered_set<std::string> existing;
            for (const auto& q : queue_) existing.insert(q.id);
            existing.insert(current_.id);
            for (const auto& r : taste_.rank(recs, liked_tracks_, followed_artists_, playlists_,
                                              std::time(nullptr), &current_)) {
                if (!r.id.empty() && existing.insert(r.id).second) {
                    queue_.push_back(r);
                }
            }
            save_queue_db_locked();
        }
        notify_listeners();
    });
}

void PlayerProvider::play_track(const Track& track) {
    // Playing from Home/Search/Artist starts a fresh queue around this track and seeds deduplicated Radio!
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        queue_.clear();
        queue_.push_back(track);
        queue_index_ = 0;
        std::unordered_set<std::string> seen;
        seen.insert(track.id);
        for (const auto& t : live_tracks_) {
            if (taste_.allows(t) && !seen.count(t.id) && !track.artist.empty() && t.artist == track.artist) {
                queue_.push_back(t);
                seen.insert(t.id);
            }
        }
    }
    start_playback_for_track(track);
    append_radio_if_low(track);
    if (!pixelzero::Navigator::has_modal()) {
        open_now_playing_sheet();
    }
}

void PlayerProvider::play_queue_shared(const std::shared_ptr<const std::vector<Track>>& tracks, size_t start_index) {
    if (!tracks || tracks->empty()) return;
    play_queue(*tracks, start_index);
}

void PlayerProvider::play_queue_ids(const std::shared_ptr<const std::vector<std::string>>& ids, size_t start_index) {
    if (!ids || ids->empty()) return;
    std::vector<Track> resolved;
    resolved.reserve(ids->size());
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        std::unordered_map<std::string, const Track*> index;
        auto add_k = [&](const Track& t) { if (!t.id.empty() && !index.count(t.id)) index[t.id] = &t; };
        add_k(current_);
        for (const auto& t : live_tracks_) add_k(t);
        for (const auto& t : queue_) add_k(t);
        for (const auto& t : liked_tracks_) add_k(t);
        for (const auto& t : search_results_) add_k(t);
        for (const auto& pl : playlists_) for (const auto& t : pl.tracks) add_k(t);
        for (const auto& id : *ids) {
            if (auto it = index.find(id); it != index.end()) {
                resolved.push_back(*it->second);
            }
        }
    }
    if (!resolved.empty()) {
        play_queue(resolved, std::min(start_index, resolved.size() - 1));
    }
}

void PlayerProvider::play_queue(const std::vector<Track>& tracks, size_t start_index) {
    if (tracks.empty()) return;
    Track chosen{};
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        queue_.clear();
        std::unordered_set<std::string> seen;
        size_t mapped_start = 0;
        for (size_t i = 0; i < tracks.size(); ++i) {
            if (tracks[i].id.empty() || !seen.insert(tracks[i].id).second) continue;
            if (i == start_index) mapped_start = queue_.size();
            queue_.push_back(tracks[i]);
        }
        if (queue_.empty()) return;
        queue_index_ = std::min(mapped_start, queue_.size() - 1);
        chosen = queue_[queue_index_];
    }
    // Keep the exact playlist/album queue intact — DO NOT clear or replace it!
    start_playback_for_track(chosen);
    append_radio_if_low(chosen);
    if (!pixelzero::Navigator::has_modal()) {
        open_now_playing_sheet();
    }
}

void PlayerProvider::play_queue_index(size_t index) {
    Track chosen{};
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        if (index >= queue_.size()) return;
        queue_index_ = index;
        chosen = queue_[queue_index_];
    }
    // Keeps existing queue 100% intact; only appends more radio tracks if near the end!
    start_playback_for_track(chosen);
    append_radio_if_low(chosen);
}

void PlayerProvider::play_next(const Track& track) {
    if (track.id.empty()) return;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        // Remove any duplicate in the upcoming section so it never repeats!
        if (queue_index_ + 1 < queue_.size()) {
            queue_.erase(
                std::remove_if(queue_.begin() + static_cast<std::ptrdiff_t>(queue_index_ + 1), queue_.end(),
                               [&](const Track& t) { return t.id == track.id; }),
                queue_.end());
        }
        size_t pos = std::min(queue_.size(), queue_index_ + 1);
        queue_.insert(queue_.begin() + static_cast<std::ptrdiff_t>(pos), track);
        save_queue_db_locked();
    }
    pixelzero::showToast("Playing Next: " + track.title, pixelzero::Icons.list_music, pixelzero::Color::from_rgb(0x1ED760));
    notify_listeners();
}

void PlayerProvider::add_to_queue(const Track& track) {
    if (track.id.empty()) return;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        // Deduplicate in upcoming section
        if (queue_index_ + 1 < queue_.size()) {
            queue_.erase(
                std::remove_if(queue_.begin() + static_cast<std::ptrdiff_t>(queue_index_ + 1), queue_.end(),
                               [&](const Track& t) { return t.id == track.id; }),
                queue_.end());
        }
        queue_.push_back(track);
        save_queue_db_locked();
    }
    pixelzero::showToast("Added to Queue", pixelzero::Icons.list_music, pixelzero::Color::from_rgb(0x1ED760));
    notify_listeners();
}

void PlayerProvider::move_queue_item(size_t from_index, size_t to_index) {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        if (from_index <= queue_index_ || to_index <= queue_index_) return;
        if (from_index >= queue_.size() || to_index >= queue_.size() || from_index == to_index) return;
        Track moved = std::move(queue_[from_index]);
        queue_.erase(queue_.begin() + static_cast<std::ptrdiff_t>(from_index));
        queue_.insert(queue_.begin() + static_cast<std::ptrdiff_t>(to_index), std::move(moved));
        save_queue_db_locked();
    }
    notify_listeners();
}

void PlayerProvider::clear_upcoming_queue() {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        if (queue_index_ + 1 < queue_.size()) {
            queue_.erase(queue_.begin() + static_cast<std::ptrdiff_t>(queue_index_ + 1), queue_.end());
        }
        ++radio_generation_;
        save_queue_db_locked();
    }
    pixelzero::showToast("Up Next cleared", pixelzero::Icons.trash, pixelzero::Color::from_rgb(0xAEAEB2));
    notify_listeners();
}

void PlayerProvider::toggle_play_pause() {
    auto cur = current_track();
    auto& ap = pixelzero::AudioPlayer::instance();
    if (cur.id.empty() && cur.title.empty()) return;
    // Always re-load & hook native audio stream if track differs OR if native MediaPlayer
    // was torn down on previous app close / cold restore!
    if (ap.metadata().id != cur.id || !ap.is_native_loaded()) {
        start_playback_for_track(cur, position_sec());
        return;
    }
    ap.toggle_play_pause();
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        save_queue_db_locked();
    }
    notify_listeners();
}

void PlayerProvider::next_track(bool automatic) {
    size_t target_idx = 0;
    bool has_next = false;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        if (queue_.empty()) return;
        if (repeat_mode_ == 2) {
            target_idx = queue_index_;
            has_next = true;
        } else if (shuffle_ && queue_.size() > 1) {
            // Pick a track strictly after current_index if available, else any != queue_index_
            size_t span = queue_.size() - 1;
            size_t pick = (static_cast<size_t>(std::rand()) % span);
            target_idx = (pick >= queue_index_) ? (pick + 1) : pick;
            has_next = true;
        } else if (queue_index_ + 1 < queue_.size()) {
            target_idx = queue_index_ + 1;
            has_next = true;
        } else if (repeat_mode_ == 1) {
            target_idx = 0;
            has_next = true;
        }
    }
    if (has_next) {
        if (!automatic) {
            std::lock_guard lk(data_mu_);
            if (target_idx != queue_index_ && clock_.skipped() && taste_.learn &&
                pixelzero::AudioPlayer::instance().state().is_playing &&
                !pixelzero::AudioPlayer::instance().state().is_buffering) {
                taste_.record(current_, -3, std::time(nullptr));
                taste_.save();
            }
        }
        play_queue_index(target_idx);
    }
}

void PlayerProvider::prev_track() {
    if (position_sec() > 4.0f) {
        pixelzero::AudioPlayer::instance().seek(0.0f);
        notify_listeners();
        return;
    }
    size_t target_idx = 0;
    bool has_prev = false;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        if (queue_.empty()) return;
        if (queue_index_ > 0) {
            target_idx = queue_index_ - 1;
            has_prev = true;
        } else if (repeat_mode_ == 1) {
            target_idx = queue_.size() - 1;
            has_prev = true;
        }
    }
    if (has_prev) {
        play_queue_index(target_idx);
    } else {
        pixelzero::AudioPlayer::instance().seek(0.0f);
        notify_listeners();
    }
}

void PlayerProvider::seek_normalized(float norm) {
    auto& audio = pixelzero::AudioPlayer::instance();
    const float target = std::clamp(norm, 0.0f, 1.0f) * duration_sec();
    if (!audio.is_native_loaded() || is_buffering()) pending_seek_ = target;
    else {
        pending_seek_ = -1.0f;
        audio.seek(target);
    }
    MusicDb::instance().update_position(current_track().id, target);
    notify_listeners();
}

void PlayerProvider::toggle_like(const Track& track) {
    bool now_liked = false;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        if (liked_ids_.count(track.id)) {
            liked_ids_.erase(track.id);
            liked_tracks_.erase(
                std::remove_if(liked_tracks_.begin(), liked_tracks_.end(),
                               [&](const Track& t) { return t.id == track.id; }),
                liked_tracks_.end());
        } else {
            liked_ids_.insert(track.id);
            liked_tracks_.insert(liked_tracks_.begin(), track);
            now_liked = true;
        }
        save_liked_tracks_locked();
    }
    MusicDb::instance().set_liked(track, now_liked);
    YtmApi::set_like_async(track.id, now_liked);
    pixelzero::showToast(now_liked ? "Added to Liked Songs" : "Removed from Liked Songs",
                         pixelzero::Icons.heart,
                         now_liked ? pixelzero::Color::from_rgb(0x1ED760) : pixelzero::Color::from_rgb(0xAEAEB2));
    notify_listeners();
}

void PlayerProvider::toggle_like(const std::string& track_id) {
    Track found{};
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        if (current_.id == track_id) found = current_;
        else {
            for (const auto& t : live_tracks_) if (t.id == track_id) { found = t; break; }
            if (found.id.empty()) {
                for (const auto& t : queue_) if (t.id == track_id) { found = t; break; }
            }
            if (found.id.empty()) {
                for (const auto& t : liked_tracks_) if (t.id == track_id) { found = t; break; }
            }
        }
    }
    if (found.id.empty()) found.id = track_id;
    toggle_like(found);
}

void PlayerProvider::create_playlist(const std::string& name) {
    std::string clean = name;
    while (!clean.empty() && clean.front() == ' ') clean.erase(clean.begin());
    while (!clean.empty() && clean.back() == ' ') clean.pop_back();
    if (clean.empty()) return;

    {
        std::lock_guard<std::mutex> lk(data_mu_);
        std::string pid = new_playlist_id(playlists_);
        playlists_.insert(playlists_.begin(), UserPlaylist{.id = std::move(pid), .name = clean, .tracks = {}});
        save_playlists_locked();
    }
    YtmApi::create_playlist_async(clean);
    pixelzero::showToast("Created playlist \"" + clean + "\"", pixelzero::Icons.check_circle, pixelzero::Color::from_rgb(0x30D158));
    notify_listeners();
}

void PlayerProvider::delete_playlist(const std::string& playlist_id) {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        playlists_.erase(
            std::remove_if(playlists_.begin(), playlists_.end(),
                           [&](const UserPlaylist& p) { return p.id == playlist_id; }),
            playlists_.end());
        save_playlists_locked();
    }
    pixelzero::showToast("Playlist deleted", pixelzero::Icons.trash, pixelzero::Color::from_rgb(0xFF453A));
    notify_listeners();
}

void PlayerProvider::add_track_to_playlist(const std::string& playlist_id, const Track& track) {
    std::string pl_name;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        for (auto& pl : playlists_) {
            if (pl.id == playlist_id) {
                pl_name = pl.name;
                bool dup = false;
                for (const auto& t : pl.tracks) if (t.id == track.id) { dup = true; break; }
                if (!dup) pl.tracks.push_back(track);
                save_playlists_locked();
                break;
            }
        }
    }
    if (!pl_name.empty()) {
        pixelzero::showToast("Added to " + pl_name, pixelzero::Icons.check_circle, pixelzero::Color::from_rgb(0x30D158));
    }
    notify_listeners();
}

void PlayerProvider::remove_track_from_playlist(const std::string& playlist_id, const std::string& track_id) {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        for (auto& pl : playlists_) {
            if (pl.id == playlist_id) {
                pl.tracks.erase(
                    std::remove_if(pl.tracks.begin(), pl.tracks.end(),
                                   [&](const Track& t) { return t.id == track_id; }),
                    pl.tracks.end());
                save_playlists_locked();
                break;
            }
        }
    }
    notify_listeners();
}

std::string PlayerProvider::create_playlist_with_tracks(const std::string& name, const std::vector<Track>& tracks) {
    std::string clean = name;
    while (!clean.empty() && clean.front() == ' ') clean.erase(clean.begin());
    while (!clean.empty() && clean.back() == ' ') clean.pop_back();
    if (clean.empty()) return "";

    std::string pid;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        pid = new_playlist_id(playlists_);
        std::vector<Track> dedup;
        std::unordered_set<std::string> seen;
        for (const auto& t : tracks) {
            if (!t.id.empty() && seen.insert(t.id).second) dedup.push_back(t);
        }
        playlists_.insert(playlists_.begin(), UserPlaylist{.id = pid, .name = clean, .tracks = std::move(dedup)});
        save_playlists_locked();
    }
    YtmApi::create_playlist_async(clean);
    pixelzero::showToast("Created \"" + clean + "\" (" + std::to_string(tracks.size()) + " songs)",
                         pixelzero::Icons.check_circle, pixelzero::Color::from_rgb(0x1ED760));
    notify_listeners();
    return pid;
}

void PlayerProvider::rename_playlist(const std::string& playlist_id, const std::string& new_name) {
    std::string clean = new_name;
    while (!clean.empty() && clean.front() == ' ') clean.erase(clean.begin());
    while (!clean.empty() && clean.back() == ' ') clean.pop_back();
    if (clean.empty()) return;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        for (auto& pl : playlists_) {
            if (pl.id == playlist_id) {
                pl.name = clean;
                save_playlists_locked();
                break;
            }
        }
    }
    pixelzero::showToast("Renamed to \"" + clean + "\"", pixelzero::Icons.check_circle, pixelzero::Color::from_rgb(0x1ED760));
    notify_listeners();
}

void PlayerProvider::duplicate_playlist(const std::string& playlist_id) {
    std::string copy_name;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        for (const auto& pl : playlists_) {
            if (pl.id == playlist_id) {
                copy_name = pl.name + " (Copy)";
                std::string pid = new_playlist_id(playlists_);
                playlists_.insert(playlists_.begin(), UserPlaylist{.id = std::move(pid), .name = copy_name, .tracks = pl.tracks});
                save_playlists_locked();
                break;
            }
        }
    }
    if (!copy_name.empty()) {
        pixelzero::showToast("Duplicated as \"" + copy_name + "\"", pixelzero::Icons.list_music, pixelzero::Color::from_rgb(0x1ED760));
        notify_listeners();
    }
}

void PlayerProvider::add_tracks_to_playlist(const std::string& playlist_id, const std::vector<Track>& tracks) {
    size_t added = 0;
    std::string pl_name;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        for (auto& pl : playlists_) {
            if (pl.id == playlist_id) {
                pl_name = pl.name;
                std::unordered_set<std::string> existing;
                for (const auto& t : pl.tracks) existing.insert(t.id);
                for (const auto& t : tracks) {
                    if (!t.id.empty() && existing.insert(t.id).second) {
                        pl.tracks.push_back(t);
                        ++added;
                    }
                }
                if (added > 0) save_playlists_locked();
                break;
            }
        }
    }
    if (!pl_name.empty()) {
        pixelzero::showToast("Added " + std::to_string(added) + (added == 1 ? " song to " : " songs to ") + pl_name,
                             pixelzero::Icons.check_circle, pixelzero::Color::from_rgb(0x1ED760));
        notify_listeners();
    }
}

void PlayerProvider::remove_tracks_from_playlist(const std::string& playlist_id, const std::unordered_set<std::string>& track_ids) {
    if (track_ids.empty()) return;
    size_t removed = 0;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        for (auto& pl : playlists_) {
            if (pl.id == playlist_id) {
                size_t before = pl.tracks.size();
                pl.tracks.erase(
                    std::remove_if(pl.tracks.begin(), pl.tracks.end(),
                                   [&](const Track& t) { return track_ids.count(t.id) > 0; }),
                    pl.tracks.end());
                removed = before - pl.tracks.size();
                save_playlists_locked();
                break;
            }
        }
    }
    if (removed > 0) {
        pixelzero::showToast("Removed " + std::to_string(removed) + (removed == 1 ? " song" : " songs"),
                             pixelzero::Icons.trash, pixelzero::Color::from_rgb(0xFF453A));
        notify_listeners();
    }
}

void PlayerProvider::move_tracks_to_playlist(const std::string& from_playlist_id, const std::string& to_playlist_id, const std::unordered_set<std::string>& track_ids) {
    if (track_ids.empty() || from_playlist_id == to_playlist_id) return;
    std::vector<Track> moving;
    std::string target_name;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        for (auto& pl : playlists_) {
            if (pl.id == from_playlist_id) {
                for (const auto& t : pl.tracks) {
                    if (track_ids.count(t.id) > 0) moving.push_back(t);
                }
                pl.tracks.erase(
                    std::remove_if(pl.tracks.begin(), pl.tracks.end(),
                                   [&](const Track& t) { return track_ids.count(t.id) > 0; }),
                    pl.tracks.end());
                break;
            }
        }
        for (auto& pl : playlists_) {
            if (pl.id == to_playlist_id) {
                target_name = pl.name;
                std::unordered_set<std::string> existing;
                for (const auto& t : pl.tracks) existing.insert(t.id);
                for (const auto& t : moving) {
                    if (existing.insert(t.id).second) pl.tracks.push_back(t);
                }
                break;
            }
        }
        save_playlists_locked();
    }
    if (!moving.empty() && !target_name.empty()) {
        pixelzero::showToast("Moved " + std::to_string(moving.size()) + " to \"" + target_name + "\"",
                             pixelzero::Icons.check_circle, pixelzero::Color::from_rgb(0x1ED760));
        notify_listeners();
    }
}

void PlayerProvider::reorder_playlist_track(const std::string& playlist_id, size_t from_idx, size_t to_idx) {
    if (from_idx == to_idx) return;
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        for (auto& pl : playlists_) {
            if (pl.id == playlist_id && from_idx < pl.tracks.size() && to_idx < pl.tracks.size()) {
                Track moved = std::move(pl.tracks[from_idx]);
                pl.tracks.erase(pl.tracks.begin() + static_cast<ptrdiff_t>(from_idx));
                pl.tracks.insert(pl.tracks.begin() + static_cast<ptrdiff_t>(to_idx), std::move(moved));
                save_playlists_locked();
                break;
            }
        }
    }
    notify_listeners();
}

void PlayerProvider::sort_playlist(const std::string& playlist_id, int mode) {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        for (auto& pl : playlists_) {
            if (pl.id == playlist_id) {
                auto lower = [](std::string s) {
                    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    return s;
                };
                if (mode == 0) {
                    std::sort(pl.tracks.begin(), pl.tracks.end(), [&](const Track& a, const Track& b) {
                        return lower(a.title) < lower(b.title);
                    });
                } else if (mode == 1) {
                    std::sort(pl.tracks.begin(), pl.tracks.end(), [&](const Track& a, const Track& b) {
                        return lower(a.artist) < lower(b.artist);
                    });
                } else {
                    std::reverse(pl.tracks.begin(), pl.tracks.end());
                }
                save_playlists_locked();
                break;
            }
        }
    }
    notify_listeners();
}

bool PlayerProvider::playlist_contains_track(const std::string& playlist_id, const std::string& track_id) const {
    std::lock_guard<std::mutex> lk(data_mu_);
    for (const auto& pl : playlists_) {
        if (pl.id == playlist_id) {
            for (const auto& t : pl.tracks) {
                if (t.id == track_id) return true;
            }
            return false;
        }
    }
    return false;
}

void PlayerProvider::toggle_shuffle() {
    { std::lock_guard<std::mutex> lk(data_mu_); shuffle_ = !shuffle_; save_queue_db_locked(); }
    notify_listeners();
}

void PlayerProvider::toggle_repeat() {
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        repeat_mode_ = (repeat_mode_ + 1) % 3;
        repeat_ = (repeat_mode_ > 0);
        save_queue_db_locked();
    }
    const char* msg = (repeat_mode_ == 0) ? "Repeat Off" : (repeat_mode_ == 1 ? "Repeat All" : "Repeat One");
    pixelzero::showToast(msg, pixelzero::Icons.repeat, repeat_ ? pixelzero::Color::from_rgb(0xFA2D48) : pixelzero::Color::from_rgb(0x8E8E93));
    notify_listeners();
}

void PlayerProvider::set_sleep_timer_minutes(int minutes) {
    sleep_timer_sec_ = (minutes > 0) ? static_cast<float>(minutes * 60) : 0.0f;
    if (minutes > 0) {
        pixelzero::showToast("Sleep timer: " + std::to_string(minutes) + " min", pixelzero::Icons.clock, pixelzero::Color::from_rgb(0x5E5CE6));
    } else {
        pixelzero::showToast("Sleep timer turned off", pixelzero::Icons.clock, pixelzero::Color::from_rgb(0x8E8E93));
    }
    notify_listeners();
}

std::string PlayerProvider::top_artist_name() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    std::string best;
    uint32_t best_c = 0;
    for (const auto& [k, v] : artist_play_counts_) {
        if (v > best_c) { best_c = v; best = k; }
    }
    return best;
}

void PlayerProvider::set_active_tab(size_t tab) {
    if (active_tab_ == tab) return;
    active_tab_ = tab;
    pixelzero::Navigator::trigger_tab_transition();
    notify_listeners();
}

bool PlayerProvider::tick(float dt_sec) {
    bool cur_buf = pixelzero::AudioPlayer::instance().state().is_buffering;
    if (was_buffering_ && !cur_buf) {
        // Audio download/cache just finished -> refresh cached download badges once!
        invalidate_download_cache();
    }
    was_buffering_ = cur_buf;

    auto& audio = pixelzero::AudioPlayer::instance();
    // Consume the saved offset once the matching stream reports playback.
    if (pending_seek_ >= 0.0f && audio.is_native_loaded() && audio.state().is_playing &&
        !cur_buf && audio.metadata().id == current_track().id) {
        const float target = pending_seek_.exchange(-1.0f);
        if (target > 0.0f) audio.seek(target);
    }
    bool playing = audio.tick(dt_sec);
    if (!playing) {
        tick_accum_ = 0.0f;
        return false;
    }
    if (audio.is_native_loaded() && !cur_buf && audio.state().is_playing) {
        std::lock_guard lk(data_mu_);
        if (taste_.learn && !current_.id.empty() && audio.metadata().id == current_.id) {
            const int previous = clock_.stage;
            const int stage = clock_.advance(dt_sec, audio.state().duration_sec, true);
            if (stage) {
                if (previous && !taste_.events.empty() && taste_.events.back().track.id == current_.id)
                    taste_.events.back().points = stage;
                else taste_.record(current_, stage, std::time(nullptr));
                taste_.save();
                if (!previous) rebuild_history_locked();
            }
        }
    }
    total_listen_sec_ += dt_sec;
    if (sleep_timer_sec_ > 0.0f) {
        sleep_timer_sec_ = std::max(0.0f, sleep_timer_sec_ - dt_sec);
        if (sleep_timer_sec_ <= 0.01f) {
            toggle_play_pause();
            pixelzero::showToast("Sleep timer paused playback", pixelzero::Icons.moon, pixelzero::Color::from_rgb(0x5E5CE6));
        }
    }
    tick_accum_ += dt_sec;
    const size_t line = active_lyric_index();
    if (tick_accum_ >= 0.125f || line != last_notified_lyric_) {
        last_notified_lyric_ = line;
        tick_accum_ = std::fmod(tick_accum_, 0.125f);
        return true;
    }
    return false;
}

size_t PlayerProvider::active_lyric_index() const noexcept {
    std::lock_guard<std::mutex> lk(data_mu_);
    if (current_.lyrics.empty()) return 0;
    float pos = position_sec();
    // O(log N) binary search over sorted LyricLine timestamps
    auto it = std::upper_bound(
        current_.lyrics.begin(), current_.lyrics.end(), pos,
        [](float t, const LyricLine& ln) { return t < ln.start_sec; });
    if (it == current_.lyrics.begin()) return 0;
    return static_cast<size_t>(std::distance(current_.lyrics.begin(), std::prev(it)));
}

std::string PlayerProvider::format_time(float sec) {
    int s = std::max(0, static_cast<int>(sec));
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d:%02d", s / 60, s % 60);
    return std::string(buf);
}

std::string PlayerProvider::format_bytes(uint64_t bytes) {
    char buf[32];
    if (bytes >= 1024 * 1024) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024) {
        std::snprintf(buf, sizeof(buf), "%.0f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return std::string(buf);
}

std::string PlayerProvider::backup_file_path() const {
    return library_root(pixelzero::CacheManager::instance().cache_dir()) + "/pixel0music_backup.json";
}

std::string PlayerProvider::backup_user_data_json() {
    std::string json_str = MusicDb::instance().export_user_backup_json();
    if (json_str.empty()) {
        pixelzero::showToast("Backup unavailable", pixelzero::Icons.info);
        return {};
    }
    // Always launch the native OS File Picker (Android SAF Save-As / iOS Files) so the user chooses where to save!
    if (pixelzero::CacheManager::instance().launch_backup_export(json_str, [](bool ok) {
        if (ok) {
            pixelzero::showToast("Backup exported to selected file", pixelzero::Icons.check, pixelzero::Color::from_rgb(0x1ED760));
        } else {
            pixelzero::showToast("Backup export cancelled", pixelzero::Icons.info, pixelzero::Color::from_rgb(0xAEAEB2));
        }
    })) {
        return "picker";
    }
    const std::string primary = backup_file_path();
    const std::string tmp = primary + ".tmp";
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out << json_str;
    out.close();
    std::error_code ec;
    if (out) std::filesystem::rename(tmp, primary, ec);
    if (!out || ec) {
        pixelzero::showToast("Backup could not be saved", pixelzero::Icons.info);
        return {};
    }
    pixelzero::showToast("Backup saved (" + std::to_string(json_str.size() / 1024 + 1) + " KB)", pixelzero::Icons.check, pixelzero::Color::from_rgb(0x1ED760));
    return primary;
}

bool PlayerProvider::restore_user_data_json(const std::string& optional_raw_json) {
    std::string payload = optional_raw_json;
    if (payload.empty()) {
        // Try shared Downloads backup first, then app backup file
        std::string candidates[2] = {"/sdcard/Download/pixel0music_backup.json", backup_file_path()};
        for (const auto& p : candidates) {
            std::ifstream in(p, std::ios::binary);
            if (in) {
                payload.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                if (!payload.empty()) break;
            }
        }
    }
    if (payload.empty()) {
        pixelzero::showToast("No backup file found to restore", pixelzero::Icons.info, pixelzero::Color::from_rgb(0xFF9F0A));
        return false;
    }
    std::string summary;
    bool replace_queue = false;
    if (!MusicDb::instance().import_user_backup_json(payload, summary, &replace_queue)) {
        pixelzero::showToast(summary, pixelzero::Icons.info, pixelzero::Color::from_rgb(0xFF453A));
        return false;
    }
    // Only a non-empty imported queue replaces the current playback session.
    if (replace_queue) {
        ++play_gen_;
        pixelzero::AudioPlayer::instance().stop_and_clear_session();
    }
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        liked_tracks_ = MusicDb::instance().load_liked_tracks();
        liked_ids_.clear();
        for (const auto& t : liked_tracks_) liked_ids_.insert(t.id);
        playlists_ = MusicDb::instance().load_playlists();
        followed_artists_ = MusicDb::instance().load_followed_artists();
        followed_artist_names_.clear();
        for (const auto& fa : followed_artists_) followed_artist_names_.insert(fa.name);
        auto q = MusicDb::instance().load_queue();
        if (replace_queue && !q.empty()) {
            ++radio_generation_;
            queue_ = std::move(q);
            auto ps = MusicDb::instance().load_playback_state();
            queue_index_ = std::min(ps.queue_index, queue_.size() - 1);
            current_ = queue_[queue_index_];
            pending_seek_ = std::clamp(ps.position_sec, 0.0f, current_.duration_sec);
            shuffle_ = ps.shuffle;
            repeat_mode_ = ps.repeat_mode;
            repeat_ = (repeat_mode_ > 0);
        }
        recent_searches_ = MusicDb::instance().load_search_history();
    }
    notify_listeners();
    pixelzero::showToast("Restored: " + summary, pixelzero::Icons.check, pixelzero::Color::from_rgb(0x1ED760));
    return true;
}

} // namespace aeri
