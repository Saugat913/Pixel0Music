#pragma once

#include "audio_model.hpp"

#include <cstddef>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

struct sqlite3;

namespace aeri {

struct PersistedPlaybackState {
    std::string current_audio_id{};
    size_t queue_index = 0;
    float position_sec = 0.0f;
    bool shuffle = false;
    int repeat_mode = 0;
    bool valid = false;
};

struct FollowedArtist {
    std::string name{};
    std::string avatar_url{};
};

// Relational SQLite3 persistence engine for Pixel0Music:
// Normalized `audios` table + `user_liked`, `user_playlists`, `user_playlist_audios`,
// `user_followed_artists`, `user_queue`, `user_playback_state`, `user_search_history`.
class MusicDb {
public:
    static MusicDb& instance() noexcept;

    bool open(const std::string& db_path, const std::string& legacy_path = {});
    void close();
    [[nodiscard]] bool is_open() const noexcept { return db_ != nullptr; }

    // Normalized audio catalog
    void upsert_audio(const Track& track);
    void upsert_audios(const std::vector<Track>& tracks);

    // User Liked Songs
    std::vector<Track> load_liked_tracks();
    void set_liked(const Track& track, bool liked);

    // User Playlists & Playlist-Audio Join Table
    std::vector<UserPlaylist> load_playlists();
    bool save_playlists(const std::vector<UserPlaylist>& playlists);

    // Followed Artists
    std::vector<FollowedArtist> load_followed_artists();
    void set_artist_followed(const std::string& artist_name, const std::string& avatar_url, bool followed);

    // Persistent Queue & Playback Resume State
    std::vector<Track> load_queue();
    PersistedPlaybackState load_playback_state();
    bool update_position(const std::string& id, float seconds);
    bool save_queue_and_state(const std::vector<Track>& queue,
                              const std::string& current_audio_id,
                              size_t queue_index,
                              float position_sec,
                              bool shuffle,
                              int repeat_mode);

    // Search History
    std::vector<std::string> load_search_history();
    void record_search(const std::string& query);
    void clear_search_history();

    // Portable JSON Backup & Restore for all user_* tables (+ referenced audios)
    std::string export_user_backup_json();
    bool import_user_backup_json(const std::string& json_str, std::string& summary_out,
                                 bool* queue_replaced = nullptr);

private:
    MusicDb() = default;
    ~MusicDb();
    bool upsert_audio_locked(const Track& track);
    bool write_playlist_locked(const UserPlaylist& playlist, int64_t timestamp);
    bool write_queue_locked(const std::vector<Track>& queue, const PersistedPlaybackState& state);

    mutable std::mutex mu_;
    sqlite3* db_ = nullptr;
};

} // namespace aeri
