#pragma once

#include "../model/audio_model.hpp"
#include "../model/taste.hpp"
#include "../model/lyrics_store.hpp"
#include "../model/music_db.hpp"
#include "../model/ytm_api.hpp"

#include <pixelzero/base.hpp>

#include <atomic>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

namespace aeri {

// App-wide ChangeNotifier Provider for Playback, Queue, Custom Playlists,
// Offline Catalog/Downloads, Synced Lyrics & Persisted Search History
class PlayerProvider final : public pixelzero::ChangeNotifier {
public:
    PlayerProvider();

    void bootstrap_live_catalog();
    void search_live_api(const std::string& query);
    void clear_search_history();

    // Playback & Queue controls
    void play_track(const Track& track);
    void play_queue(const std::vector<Track>& tracks, size_t start_index = 0);
    void play_queue_shared(const std::shared_ptr<const std::vector<Track>>& tracks, size_t start_index = 0);
    void play_queue_ids(const std::shared_ptr<const std::vector<std::string>>& ids, size_t start_index = 0);
    void play_queue_index(size_t index); // Play item inside existing queue WITHOUT rebuilding queue!
    void play_next(const Track& track);
    void add_to_queue(const Track& track);
    void move_queue_item(size_t from_index, size_t to_index);
    void clear_upcoming_queue();
    void toggle_play_pause();
    void next_track(bool automatic = false);
    Taste taste() const;
    void edit_taste(std::function<void(Taste&)> edit);
    std::vector<Track> recommendations() const;
    void prev_track();
    void seek_normalized(float norm);
    void toggle_like(const Track& track);
    void toggle_like(const std::string& track_id);
    void toggle_shuffle();
    void toggle_repeat();
    void set_active_tab(size_t tab);

    // Custom Playlists (persisted offline in playlists.json + synced to YTM when signed in)
    void create_playlist(const std::string& name);
    std::string create_playlist_with_tracks(const std::string& name, const std::vector<Track>& tracks);
    void rename_playlist(const std::string& playlist_id, const std::string& new_name);
    void duplicate_playlist(const std::string& playlist_id);
    void delete_playlist(const std::string& playlist_id);
    void add_track_to_playlist(const std::string& playlist_id, const Track& track);
    void add_tracks_to_playlist(const std::string& playlist_id, const std::vector<Track>& tracks);
    void remove_track_from_playlist(const std::string& playlist_id, const std::string& track_id);
    void remove_tracks_from_playlist(const std::string& playlist_id, const std::unordered_set<std::string>& track_ids);
    void move_tracks_to_playlist(const std::string& from_playlist_id, const std::string& to_playlist_id, const std::unordered_set<std::string>& track_ids);
    void reorder_playlist_track(const std::string& playlist_id, size_t from_idx, size_t to_idx);
    void sort_playlist(const std::string& playlist_id, int mode); // 0=Title A-Z, 1=Artist A-Z, 2=Reverse
    [[nodiscard]] bool playlist_contains_track(const std::string& playlist_id, const std::string& track_id) const;

    // Follow Artist (persisted in SQLite `user_followed_artists` & feeds recommendations!)
    void toggle_follow_artist(const std::string& artist_name, const std::string& avatar_url = "");
    [[nodiscard]] bool is_artist_followed(const std::string& artist_name) const;
    [[nodiscard]] std::vector<FollowedArtist> followed_artists() const;

    // Personalized Onboarding & Taste Preferences (persisted in user_prefs.json)
    void toggle_favorite_genre(const std::string& genre);
    void toggle_favorite_artist(const std::string& artist);
    void complete_onboarding();
    void refresh_personalized_feed();

    bool tick(float dt_sec);

    [[nodiscard]] bool onboarding_completed() const;
    [[nodiscard]] UserPreferences preferences() const;

    [[nodiscard]] Track current_track() const;
    [[nodiscard]] bool is_playing() const noexcept { return pixelzero::AudioPlayer::instance().state().is_playing; }
    [[nodiscard]] bool is_buffering() const noexcept { return pixelzero::AudioPlayer::instance().state().is_buffering; }
    [[nodiscard]] bool is_loading_home() const noexcept { return home_loading_ && live_tracks_.empty(); }
    [[nodiscard]] bool is_refreshing_home() const noexcept { return home_loading_; }
    [[nodiscard]] UserProfile user_profile() const;
    void reload_google_session();
    void sign_out(bool clear_feed);
    void set_liquid_glass_pref(bool enabled);
    void set_audio_quality(const std::string& quality);
    void set_gapless_playback(bool on);
    void set_normalize_volume(bool on);
    void set_auto_queue_recs(bool on);
    void set_offline_mode(bool on);
    void set_lyrics_autoscroll(bool on);
    void set_volume(float vol);
    void set_region_code(const std::string& code);
    void clear_audio_cache();
    void clear_image_cache();
    std::string backup_user_data_json();
    bool restore_user_data_json(const std::string& optional_raw_json = "");
    [[nodiscard]] std::string backup_file_path() const;
    [[nodiscard]] float position_sec() const noexcept {
        const float pending = pending_seek_.load();
        return pending >= 0.0f ? pending : pixelzero::AudioPlayer::instance().state().position_sec;
    }
    [[nodiscard]] float duration_sec() const noexcept;
    [[nodiscard]] float progress() const noexcept { return std::clamp(position_sec() / duration_sec(), 0.0f, 1.0f); }
    [[nodiscard]] bool is_liked(const std::string& id) const;
    [[nodiscard]] bool is_downloaded(const std::string& id) const;
    [[nodiscard]] bool shuffle_enabled() const noexcept { return shuffle_; }
    [[nodiscard]] bool repeat_enabled() const noexcept { return repeat_mode_ > 0; }
    [[nodiscard]] int repeat_mode() const noexcept { return repeat_mode_; } // 0=Off, 1=All, 2=One
    void set_sleep_timer_minutes(int minutes);
    [[nodiscard]] float sleep_timer_remaining_sec() const noexcept { return sleep_timer_sec_; }
    [[nodiscard]] uint32_t total_plays() const noexcept { return total_plays_; }
    [[nodiscard]] float total_listen_minutes() const noexcept { return total_listen_sec_ / 60.0f; }
    [[nodiscard]] std::string top_artist_name() const;
    [[nodiscard]] size_t active_tab() const noexcept { return active_tab_; }
    void remove_from_queue(const std::string& track_id, size_t index = SIZE_MAX);
    void refresh_radio_queue();
    [[nodiscard]] std::vector<Track> queue() const;
    [[nodiscard]] std::vector<std::pair<size_t, Track>> upcoming_queue() const;
    [[nodiscard]] std::vector<std::pair<size_t, Track>> history_queue() const;
    [[nodiscard]] std::vector<Track> recently_played() const;
    void clear_play_history();
    [[nodiscard]] size_t current_queue_index() const noexcept;
    [[nodiscard]] std::vector<Track> live_tracks() const;
    [[nodiscard]] std::vector<Track> liked_tracks() const;
    [[nodiscard]] std::vector<Track> downloaded_tracks() const;
    [[nodiscard]] uint64_t downloaded_bytes() const;
    [[nodiscard]] std::vector<UserPlaylist> playlists() const;
    [[nodiscard]] std::vector<AlbumItem> home_cards() const;
    [[nodiscard]] std::vector<Track> search_results() const;
    [[nodiscard]] uint64_t search_pool_version() const noexcept { return search_pool_version_.load(std::memory_order_acquire); }
    [[nodiscard]] std::vector<std::string> recent_searches() const;
    void invalidate_download_cache();
    [[nodiscard]] size_t active_lyric_index() const noexcept;

    static std::string format_time(float sec);
    static std::string format_bytes(uint64_t bytes);

private:
    Taste taste_;
    ListeningClock clock_;
    void rebuild_history_locked();
    void start_playback_for_track(const Track& track, float resume = 0.0f);
    void append_radio_if_low(const Track& seed);
    void fetch_lyrics_for_current();
    void load_search_history_locked();
    void save_search_history_locked() const;
    void record_search_query(const std::string& query);
    void load_playlists_locked();
    void save_playlists_locked() const;
    void load_liked_tracks_locked();
    void save_liked_tracks_locked() const;
    void load_prefs_locked();
    void save_prefs_locked() const;
    void save_queue_db_locked() const;
    void sync_account_profile_async();
    void load_profile_locked();
    void refresh_download_cache_locked() const;

    mutable std::mutex data_mu_;
    mutable std::unordered_set<std::string> downloaded_ids_cache_{};
    mutable uint64_t downloaded_bytes_cache_ = 0;
    mutable bool download_cache_valid_ = false;
    mutable std::chrono::steady_clock::time_point download_cache_ts_{};
    bool was_buffering_ = false;
    std::atomic<uint64_t> search_pool_version_{1};
    Track current_{};
    UserProfile profile_{};
    std::vector<Track> queue_{};
    std::vector<Track> play_history_{};
    std::vector<Track> live_tracks_{};
    std::vector<Track> liked_tracks_{};
    std::vector<UserPlaylist> playlists_{};
    std::vector<FollowedArtist> followed_artists_{};
    std::unordered_set<std::string> followed_artist_names_{};
    UserPreferences prefs_{};
    std::vector<AlbumItem> home_cards_{};
    std::vector<Track> search_results_{};
    std::vector<std::string> recent_searches_{};
    std::string history_file_{};
    std::string playlists_file_{};
    std::string liked_file_{};
    std::string prefs_file_{};
    std::string profile_file_{};
    float tick_accum_ = 0.0f;
    size_t last_notified_lyric_ = 0;
    size_t queue_index_ = 0;
    std::unordered_set<std::string> liked_ids_{};
    bool shuffle_ = false;
    bool repeat_ = false;
    int repeat_mode_ = 0; // 0=Off, 1=Repeat All, 2=Repeat One
    float sleep_timer_sec_ = 0.0f;
    uint32_t total_plays_ = 0;
    float total_listen_sec_ = 0.0f;
    std::unordered_map<std::string, uint32_t> artist_play_counts_{};
    bool bootstrapped_ = false;
    bool home_loading_ = false;
    uint32_t refresh_round_ = 0;
    std::atomic<float> pending_seek_{-1.0f};
    std::atomic<uint64_t> search_generation_{0};
    uint64_t radio_generation_ = 0;
    std::atomic<uint64_t> play_gen_{0};
    size_t active_tab_ = 0;
};

} // namespace aeri
