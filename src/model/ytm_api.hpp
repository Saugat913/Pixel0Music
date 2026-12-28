#pragma once

#include "audio_model.hpp"

#include <functional>
#include <string>
#include <vector>

namespace aeri {

struct YtmPublicPlaylist {
    std::string playlist_id{};
    std::string title{};
    std::string author{};
    std::string artwork_url{};
};

struct YtmChannelResult {
    std::string channel_id{};
    std::string name{};
    std::string subtitle{};
    std::string avatar_url{};
};

struct SearchResult {
    Track top_result{};
    bool has_top = false;
    std::vector<Track> songs{};
    std::vector<ArtistProfile> artists{};
    std::vector<AlbumItem> albums{};
    std::vector<YtmPublicPlaylist> playlists{};
    std::vector<YtmChannelResult> channels{};
};

// Real YouTube Music InnerTube Web Client API backed by `ytmcpp` + persistent rotating cookie session!
class YtmApi {
public:
    // Loads persisted rotated session OR imports cookie.json (from cache_dir or /data/local/tmp/cookie.json)
    static bool init_session(const std::string& cache_dir);
    static void clear_session();
    static bool is_signed_in() noexcept;

    // Offline API catalog cache (instant 0ms boot + full offline mode!)
    static bool load_cached_home(const std::string& cache_dir,
                                 std::vector<Track>& out_tracks,
                                 std::vector<AlbumItem>& out_cards);

    // Fetch real personalized YouTube Music home shelves & regional catalog shaped by location + searches!
    static void fetch_home_async(
        std::function<void(std::vector<Track>, std::vector<AlbumItem>, std::string detected_country)> on_done,
        std::string region_code = "AUTO",
        std::vector<std::string> recent_searches = {});

    // Real YouTube Music song search
    static void search_async(const std::string& query, std::function<void(std::vector<Track>)> on_done);

    // Search YouTube Music for Community Playlists & User/Artist Channels!
    static void search_playlists_and_channels_async(
        const std::string& query,
        std::function<void(std::vector<YtmPublicPlaylist>, std::vector<YtmChannelResult>)> on_done);

    // Fetch all tracks inside any YouTube Music public/community playlist by ID (for preview & 1-tap Import!)
    static void fetch_ytm_playlist_async(
        const std::string& playlist_id,
        std::function<void(std::vector<Track>)> on_done);

    // Import signed-in user's existing YouTube Music playlists (seamless migration from YTM!)
    static void fetch_user_ytm_playlists_async(
        std::function<void(std::vector<UserPlaylist>)> on_done);

    // Fetch real Google Account Name, Email/Handle, and Avatar URL from YTM account_menu!
    static void fetch_account_profile_async(
        std::function<void(UserProfile)> on_done);

    // Real YouTube Music song radio recommendations (genre/language/artist matched!) for Playing Next!
    static void fetch_radio_async(const std::string& video_id,
                                  const std::string& title,
                                  const std::string& artist,
                                  std::function<void(std::vector<Track>)> on_done);

    // Resolve real un-ciphered playable AAC (.m4a/.mp4) stream URL + required User-Agent!
    // 100% non-blocking: uses isolated per-request client + atomic cancellation check so rapid track switches never stall!
    static void resolve_stream_url_async(
        const std::string& video_id,
        const std::string& title,
        const std::string& artist,
        std::function<bool()> is_cancelled,
        std::function<void(std::string stream_url, std::string user_agent, float duration_sec)> on_done);

    // Like / unlike & create playlist on signed-in YouTube Music account
    static void set_like_async(const std::string& video_id, bool liked);
    static void create_playlist_async(const std::string& title, const std::vector<std::string>& video_ids = {});

    static std::vector<Track> sample_tracks();
    static std::vector<MoodCategory> moods_and_moments();
    static std::vector<MoodCategory> genres();

    static ArtistProfile fetch_artist(const std::string& artist_name, const std::vector<Track>& pool = {});
    static SearchResult filter_local(const std::string& query, const std::vector<Track>& pool);
};

} // namespace aeri
