#pragma once

#include <pixelzero/base.hpp>

#include <string>
#include <vector>

namespace aeri {

struct LyricLine {
    float start_sec = 0.0f;
    std::string text{};
};

struct Track {
    std::string id{};
    std::string title{};
    std::string artist{};
    std::string artist_id{};
    std::string album{};
    std::string plays{};
    std::string artwork_url{};
    std::string stream_url{};
    float duration_sec = 193.0f;
    bool explicit_badge = false;
    pixelzero::Color accent_a = pixelzero::Color::from_rgb(0xFF375F);
    pixelzero::Color accent_b = pixelzero::Color::from_rgb(0x5E5CE6);
    std::vector<LyricLine> lyrics{};
};

struct AlbumItem {
    std::string id{};
    std::string title{};
    std::string subtitle{};
    std::string year{};
    std::string artwork_url{};
    std::string badge{};
    pixelzero::Color accent_a = pixelzero::Color::from_rgb(0x0A84FF);
    pixelzero::Color accent_b = pixelzero::Color::from_rgb(0x5E5CE6);
};

struct ArtistProfile {
    std::string id{};
    std::string name{};
    std::string stats{}; // e.g. "3.5M subscribers • 366M monthly listeners"
    std::string banner_url{};
    pixelzero::Color accent_a = pixelzero::Color::from_rgb(0x1C3B47);
    pixelzero::Color accent_b = pixelzero::Color::from_rgb(0x0B151B);
    std::vector<Track> top_songs{};
    std::vector<AlbumItem> albums{};
};

struct MoodCategory {
    std::string label{};
    pixelzero::Color stripe{};
};

struct UserPlaylist {
    std::string id{};
    std::string name{};
    std::vector<Track> tracks{};
};

struct UserProfile {
    std::string name{};
    std::string email{};
    std::string avatar_url{};
};

struct UserPreferences {
    bool onboarding_completed = false;
    bool glass_pref_initialized = false;
    bool liquid_glass_enabled = true;
    std::string region_code = "AUTO"; // "AUTO", "NP", "IN", "US", "GB", "JP", "KR"
    std::string detected_country{};
    std::string audio_quality = "High"; // "High", "Balanced", "Data Saver"
    bool gapless_playback = true;
    bool normalize_volume = true;
    bool auto_queue_recs = true;
    bool offline_mode = false;
    bool lyrics_autoscroll = true;
    float volume = 0.85f;
    std::vector<std::string> favorite_genres{};
    std::vector<std::string> favorite_artists{};
};

} // namespace aeri
