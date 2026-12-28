#include "lyrics_store.hpp"

#include <pixelzero/base.hpp>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <unordered_map>

namespace aeri {

namespace {
std::string url_enc(const std::string& s) {
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out.push_back(static_cast<char>(c));
        else if (c == ' ') out.push_back('+');
        else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

std::string extract_lrc_field(const std::string& json) {
    size_t pos = json.find("\"syncedLyrics\":");
    if (pos == std::string::npos) return {};
    pos += 15;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    if (pos >= json.size() || json[pos] != '"') return {};
    ++pos;
    std::string out;
    while (pos < json.size() && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1 < json.size()) {
            char n = json[++pos];
            if (n == 'n') out.push_back('\n');
            else if (n == 'r') {}
            else out.push_back(n);
        } else {
            out.push_back(json[pos]);
        }
        ++pos;
    }
    return out;
}

std::string lyrics_disk_path(const std::string& key) {
    std::string cdir = pixelzero::CacheManager::instance().cache_dir();
    if (cdir.empty()) return {};
    std::error_code ec;
    std::filesystem::create_directories(cdir + "/lyrics", ec);
    return cdir + "/lyrics/lrc_" + std::to_string(std::hash<std::string>{}(key)) + ".lrc";
}

std::mutex g_lrc_mu;
std::unordered_map<std::string, std::vector<LyricLine>> g_lrc_cache;
} // namespace

std::vector<LyricLine> LyricsStore::parse_lrc(const std::string& lrc_text) {
    std::vector<LyricLine> out;
    size_t pos = 0;
    while (pos < lrc_text.size()) {
        size_t eol = lrc_text.find('\n', pos);
        std::string line = (eol == std::string::npos) ? lrc_text.substr(pos) : lrc_text.substr(pos, eol - pos);
        pos = (eol == std::string::npos) ? lrc_text.size() : (eol + 1);

        if (line.size() < 9 || line[0] != '[') continue;
        size_t close = line.find(']');
        if (close == std::string::npos || close < 6) continue;
        int mins = 0;
        float secs = 0.0f;
        if (std::sscanf(line.c_str() + 1, "%d:%f", &mins, &secs) == 2) {
            std::string txt = line.substr(close + 1);
            while (!txt.empty() && txt.front() == ' ') txt.erase(txt.begin());
            if (!txt.empty()) {
                out.push_back(LyricLine{static_cast<float>(mins) * 60.0f + secs, std::move(txt)});
            }
        }
    }
    return out;
}

void LyricsStore::fetch_synced_async(const std::string& artist,
                                     const std::string& title,
                                     std::function<void(std::vector<LyricLine>)> on_done) {
    std::string key = artist + "|" + title;
    {
        std::lock_guard<std::mutex> lk(g_lrc_mu);
        if (auto it = g_lrc_cache.find(key); it != g_lrc_cache.end()) {
            if (on_done) on_done(it->second);
            return;
        }
    }

    // Offline-first check: load cached .lrc straight from disk if available!
    std::string disk_path = lyrics_disk_path(key);
    if (!disk_path.empty() && std::filesystem::exists(disk_path)) {
        std::ifstream ifs(disk_path);
        if (ifs) {
            std::ostringstream ss;
            ss << ifs.rdbuf();
            auto lines = parse_lrc(ss.str());
            if (!lines.empty()) {
                {
                    std::lock_guard<std::mutex> lk(g_lrc_mu);
                    g_lrc_cache[key] = lines;
                }
                if (on_done) on_done(std::move(lines));
                return;
            }
        }
    }

    std::string url = "https://lrclib.net/api/get?artist_name=" + url_enc(artist) + "&track_name=" + url_enc(title);
    pixelzero::CacheManager::instance().fetch_text_async(url, [key, disk_path, cb = std::move(on_done)](std::string body) {
        std::string lrc = extract_lrc_field(body);
        auto lines = parse_lrc(lrc);
        if (!lines.empty()) {
            if (!disk_path.empty()) {
                std::ofstream ofs(disk_path, std::ios::trunc);
                if (ofs) ofs << lrc;
            }
            std::lock_guard<std::mutex> lk(g_lrc_mu);
            g_lrc_cache[key] = lines;
        }
        if (cb) cb(std::move(lines));
    });
}

} // namespace aeri
