// ytmcpp - the data models, mirroring ytm-rs's `model.rs` in miniature.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace ytmcpp {

struct Track {
    std::string video_id;   ///< YouTube video id ("aBhrEv5Z7uc").
    std::string title;
    /// (name, channel/browse id); a podcast show stands where an artist does.
    std::vector<std::pair<std::string, std::optional<std::string>>> artists;
    std::optional<std::string> album_id;     ///< browse id ("MPREb_...").
    std::string album_title;
    std::optional<uint64_t> duration_ms;
    bool explicit_ = false;
    bool music_video = false;  ///< A music video rather than the album's song.
    std::string thumbnail_url; ///< Square album art URL from musicThumbnailRenderer
};

/// One page of a filtered search: its tracks and the next page's token.
struct SearchPage {
    std::vector<Track> tracks;
    std::optional<std::string> continuation;
};

/// A grid card (album / playlist / artist) as the shelves carry them.
struct Card {
    std::string id;    ///< browse id or playlist id, by what it points at.
    std::string title;
    std::string subtitle;
    std::string kind;  ///< "album" | "playlist" | "artist" | "song" | "video"
    std::string thumbnail_url;  ///< best available cover thumbnail from shelf
    std::optional<std::string> playlist_id;  ///< set for playlists ("RDAMVM..." too)
};

struct Album {
    std::string browse_id;
    std::string title;
    /// The album's artists, from the page header (rows may leave them out).
    std::vector<std::pair<std::string, std::optional<std::string>>> artists;
    std::vector<Track> tracks;
    std::optional<std::string> continuation;
};

/// A playable audio stream picked from a /player response.
struct Stream {
    std::string url;             ///< The progressive file URL (unciphered via visionOS).
    uint64_t size = 0;           ///< Bytes, when the player says (contentLength).
    uint64_t duration_ms = 0;
    std::optional<float> loudness_db;  ///< Relative to YouTube's -14 LUFS target.
    bool opus = false;           ///< Opus in WebM; otherwise AAC in MP4.
    uint32_t itag = 0;
    std::optional<uint64_t> bitrate_bps;
    std::optional<std::string> hls_manifest_url;  ///< For the HLS fallback path.
    std::string user_agent;  ///< Exact client User-Agent required by YouTube CDN
};

}  // namespace ytmcpp
