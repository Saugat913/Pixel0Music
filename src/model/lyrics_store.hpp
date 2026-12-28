#pragma once

#include "audio_model.hpp"

#include <functional>
#include <string>
#include <vector>

namespace aeri {

// Real-time Synced Karaoke Lyrics Store backed by LRCLIB (https://lrclib.net — free, zero API key!)
// Parses standard [mm:ss.xx] LRC lines on a background worker thread and caches results in memory.
class LyricsStore {
public:
    static void fetch_synced_async(const std::string& artist,
                                   const std::string& title,
                                   std::function<void(std::vector<LyricLine>)> on_done);

    static std::vector<LyricLine> parse_lrc(const std::string& lrc_text);
};

} // namespace aeri
