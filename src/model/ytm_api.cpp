#include "ytm_api.hpp"

#include <nlohmann/json.hpp>
#include <pixelzero/base.hpp>
#include <ytmcpp/ytmusic.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <unordered_set>

#if defined(__ANDROID__)
#include <android/log.h>
#define YTM_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "AeriAudio", __VA_ARGS__)
#define YTM_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "AeriAudio", __VA_ARGS__)
#else
#define YTM_LOGI(...) ((void)0)
#define YTM_LOGE(...) ((void)0)
#endif

namespace aeri {

using pixelzero::CacheManager;
using pixelzero::Color;
using pixelzero::Compute;

namespace {

std::mutex g_ytm_mu;
std::unique_ptr<ytmcpp::YtMusic> g_ytm;
std::atomic<bool> g_signed_in{false};
std::string g_session_file{};
std::string g_last_saved_cookie{};

constexpr Color kAccents[][2] = {
    {Color::from_rgb(0x9A3412), Color::from_rgb(0x1C1412)},
    {Color::from_rgb(0x1E4E56), Color::from_rgb(0x0D1F22)},
    {Color::from_rgb(0x9D174D), Color::from_rgb(0x1F0D18)},
    {Color::from_rgb(0x1D4ED8), Color::from_rgb(0x0F172A)},
    {Color::from_rgb(0x6D28D9), Color::from_rgb(0x1E1033)},
    {Color::from_rgb(0x047857), Color::from_rgb(0x06281E)}
};

std::string to_lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<LyricLine> default_lyrics(const std::string& title, const std::string& artist) {
    return {
        {0.0f,  "Now playing " + title},
        {4.5f,  "Performed by " + artist},
        {9.0f,  "Fetching synchronized lyrics from LRCLIB..."},
        {14.0f, "Streaming live from YouTube Music"}
    };
}

ytmcpp::YtMusic& get_ytm_locked() {
    if (!g_ytm) {
        std::string cdir = CacheManager::instance().cache_dir();
        g_ytm = std::make_unique<ytmcpp::YtMusic>(cdir);
    }
    return *g_ytm;
}

void persist_session_locked(const ytmcpp::YtMusic& ytm) {
    if (!g_signed_in || g_session_file.empty() || !ytm.session().has_value()) return;
    const std::string& cur = ytm.session()->cookie;
    if (cur.empty() || cur == g_last_saved_cookie) return;
    std::ofstream ofs(g_session_file, std::ios::trunc);
    if (ofs) {
        ofs << cur;
        g_last_saved_cookie = cur;
        YTM_LOGI("Persisted rotated YouTube Music session (%zu bytes) -> %s",
                 cur.size(), g_session_file.c_str());
    }
}

std::string parse_cookie_from_file(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs) return {};
    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::string raw = ss.str();
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.front()))) raw.erase(raw.begin());
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back()))) raw.pop_back();
    if (raw.empty()) return {};

    // Support browser-exported JSON cookie array format (`cookie.json`)
    if (raw.front() == '[') {
        try {
            nlohmann::json arr = nlohmann::json::parse(raw);
            if (!arr.is_array()) return {};
            std::string hdr;
            for (const auto& item : arr) {
                if (!item.is_object() || !item.contains("name") || !item.contains("value")) continue;
                if (!hdr.empty()) hdr += "; ";
                hdr += item["name"].get<std::string>() + "=" + item["value"].get<std::string>();
            }
            return hdr;
        } catch (...) {
            return {};
        }
    }
    // Support raw `Cookie:` header text format (`session_cookie.txt`)
    if (raw.find('=') != std::string::npos) {
        return raw;
    }
    return {};
}

Track convert_ytm_track(const ytmcpp::Track& yt, size_t idx) {
    std::string artist = yt.artists.empty() ? "YouTube Music" : yt.artists[0].first;
    std::string art_id = (!yt.artists.empty() && yt.artists[0].second.has_value()) ? *yt.artists[0].second : "";
    float dur = yt.duration_ms.has_value() ? (static_cast<float>(*yt.duration_ms) / 1000.0f) : 210.0f;
    std::string thumb = !yt.thumbnail_url.empty()
        ? yt.thumbnail_url
        : (yt.video_id.empty() ? "" : ("https://i.ytimg.com/vi/" + yt.video_id + "/hqdefault.jpg"));
    size_t ci = idx % 6;
    return Track{
        .id = yt.video_id,
        .title = yt.title,
        .artist = artist,
        .artist_id = art_id,
        .album = yt.album_title.empty() ? artist : yt.album_title,
        .plays = "YouTube Music",
        .artwork_url = thumb,
        .stream_url = "",
        .duration_sec = std::max(30.0f, dur),
        .explicit_badge = yt.explicit_,
        .accent_a = kAccents[ci][0],
        .accent_b = kAccents[ci][1],
        .lyrics = default_lyrics(yt.title, artist)
    };
}

void save_cached_home_locked(const std::string& cache_dir,
                             const std::vector<Track>& tracks,
                             const std::vector<AlbumItem>& cards) {
    if (cache_dir.empty() || tracks.empty()) return;
    try {
        nlohmann::json root;
        nlohmann::json jt = nlohmann::json::array();
        for (const auto& t : tracks) {
            jt.push_back({
                {"id", t.id}, {"title", t.title}, {"artist", t.artist},
                {"artist_id", t.artist_id}, {"album", t.album},
                {"artwork_url", t.artwork_url}, {"duration_sec", t.duration_sec}
            });
        }
        nlohmann::json jc = nlohmann::json::array();
        for (const auto& c : cards) {
            jc.push_back({
                {"id", c.id}, {"title", c.title}, {"subtitle", c.subtitle},
                {"artwork_url", c.artwork_url}
            });
        }
        root["tracks"] = std::move(jt);
        root["cards"] = std::move(jc);
        std::ofstream ofs(cache_dir + "/home_catalog.json", std::ios::trunc);
        if (ofs) ofs << root.dump();
    } catch (...) {}
}

} // namespace

bool YtmApi::load_cached_home(const std::string& cache_dir,
                              std::vector<Track>& out_tracks,
                              std::vector<AlbumItem>& out_cards) {
    if (cache_dir.empty()) return false;
    std::ifstream ifs(cache_dir + "/home_catalog.json");
    if (!ifs) return false;
    try {
        nlohmann::json root = nlohmann::json::parse(ifs);
        if (root.contains("tracks") && root["tracks"].is_array()) {
            size_t i = 0;
            for (const auto& j : root["tracks"]) {
                size_t ci = (i++) % 6;
                std::string title = j.value("title", "");
                std::string artist = j.value("artist", "YouTube Music");
                out_tracks.push_back(Track{
                    .id = j.value("id", ""),
                    .title = title,
                    .artist = artist,
                    .artist_id = j.value("artist_id", ""),
                    .album = j.value("album", artist),
                    .plays = "Offline Ready",
                    .artwork_url = j.value("artwork_url", ""),
                    .duration_sec = j.value("duration_sec", 210.0f),
                    .accent_a = kAccents[ci][0],
                    .accent_b = kAccents[ci][1],
                    .lyrics = default_lyrics(title, artist)
                });
            }
        }
        if (root.contains("cards") && root["cards"].is_array()) {
            size_t i = 0;
            for (const auto& j : root["cards"]) {
                size_t ci = (i++) % 6;
                out_cards.push_back(AlbumItem{
                    .id = j.value("id", ""),
                    .title = j.value("title", ""),
                    .subtitle = j.value("subtitle", ""),
                    .artwork_url = j.value("artwork_url", ""),
                    .accent_a = kAccents[ci][0],
                    .accent_b = kAccents[ci][1]
                });
            }
        }
        return !out_tracks.empty();
    } catch (...) {
        return false;
    }
}

bool YtmApi::init_session(const std::string& cache_dir) {
    std::lock_guard<std::mutex> lk(g_ytm_mu);
    g_session_file = cache_dir.empty() ? "" : (cache_dir + "/session_cookie.txt");

    // Only a session created by the app may restore a signed-in session.
    std::vector<std::string> candidates;
    if (!cache_dir.empty()) {
        candidates.push_back(cache_dir + "/session_cookie.txt");
    }

    for (const auto& path : candidates) {
        std::string hdr = parse_cookie_from_file(path);
        if (hdr.empty()) continue;
        ytmcpp::Session sess{};
        sess.cookie = std::move(hdr);
        if (sess.has_auth_cookie()) {
            get_ytm_locked().sign_in(sess);
            g_signed_in = true;
            g_last_saved_cookie.clear();
            persist_session_locked(get_ytm_locked());
            YTM_LOGI("YTM session authenticated from %s (cookie_len=%zu)", path.c_str(), sess.cookie.size());
            return true;
        }
    }
    YTM_LOGI("YTM running unauthenticated");
    return false;
}

void YtmApi::clear_session() {
    std::lock_guard<std::mutex> lk(g_ytm_mu);
    get_ytm_locked().sign_out();
    g_signed_in = false;
    g_last_saved_cookie.clear();
    if (!g_session_file.empty()) {
        std::error_code ec;
        std::filesystem::remove(g_session_file, ec);
    }
    YTM_LOGI("YTM session signed out and cleared");
}

bool YtmApi::is_signed_in() noexcept {
    return g_signed_in.load(std::memory_order_acquire);
}

void YtmApi::fetch_home_async(
    std::function<void(std::vector<Track>, std::vector<AlbumItem>, std::string detected_country)> on_done,
    std::string region_code,
    std::vector<std::string> recent_searches) {
    Compute::run([cb = std::move(on_done),
                  req_region = std::move(region_code),
                  searches = std::move(recent_searches)]() {
        std::vector<Track> tracks;
        std::vector<AlbumItem> cards;
        std::unordered_set<std::string> seen_ids;
        std::string country = (req_region.empty() || req_region == "AUTO") ? "" : req_region;

        // Auto-detect user's country by IP when Region is AUTO (shapes initial music feed naturally!)
        if (country.empty()) {
            try {
                auto gr = CacheManager::instance().http_request(
                    "https://ipwho.is/?fields=country_code",
                    {"User-Agent: Pixel0Music/1.0"}, nullptr, 4);
                if (gr.status == 200 && !gr.body.empty()) {
                    nlohmann::json gj = nlohmann::json::parse(gr.body);
                    std::string cc = gj.value("country_code", "");
                    if (cc.size() == 2) country = cc;
                }
            } catch (...) {}
            if (country.empty()) country = "US";
            YTM_LOGI("Detected user music region: %s", country.c_str());
        }

        auto add_track_unique = [&](Track t) {
            if (t.id.empty() || t.title.empty() || seen_ids.count(t.id)) return;
            if (t.duration_sec > 720.0f) return;
            seen_ids.insert(t.id);
            tracks.push_back(std::move(t));
        };

        try {
            std::lock_guard<std::mutex> lk(g_ytm_mu);
            auto& ytm = get_ytm_locked();
            ytm.set_locale("en", country);

            // 1) Fetch real YouTube Music Home shelves localized to user's region / signed-in account!
            const bool signed_now = g_signed_in.load(std::memory_order_acquire);
            auto home_cards = ytm.home(signed_now);
            persist_session_locked(ytm);
            YTM_LOGI("YTM home(auth=%d, gl=%s) returned %zu shelf cards",
                     signed_now ? 1 : 0, country.c_str(), home_cards.size());

            std::string radio_seed;
            for (size_t i = 0; i < home_cards.size(); ++i) {
                const auto& c = home_cards[i];
                size_t ci = i % 6;
                std::string thumb = !c.thumbnail_url.empty()
                    ? c.thumbnail_url
                    : ((c.kind == "song" || c.kind == "video") && !c.id.empty()
                        ? ("https://i.ytimg.com/vi/" + c.id + "/hqdefault.jpg")
                        : "");

                if (cards.size() < 16 && !c.title.empty()) {
                    cards.push_back(AlbumItem{
                        .id = c.id,
                        .title = c.title,
                        .subtitle = c.subtitle.empty() ? c.kind : c.subtitle,
                        .year = "",
                        .artwork_url = thumb,
                        .badge = "",
                        .accent_a = kAccents[ci][0],
                        .accent_b = kAccents[ci][1]
                    });
                }

                if ((c.kind == "song" || c.kind == "video") && !c.id.empty()) {
                    if (radio_seed.empty()) radio_seed = c.id;
                    add_track_unique(Track{
                        .id = c.id,
                        .title = c.title,
                        .artist = c.subtitle.empty() ? "YouTube Music" : c.subtitle,
                        .album = "Quick Picks",
                        .plays = "For You",
                        .artwork_url = thumb,
                        .duration_sec = 210.0f,
                        .accent_a = kAccents[ci][0],
                        .accent_b = kAccents[ci][1],
                        .lyrics = default_lyrics(c.title, c.subtitle)
                    });
                }
            }

            // 2) Organic personalization from user's own searches + regional top music!
            std::vector<std::string> queries;
            for (size_t i = 0; i < std::min<size_t>(5, searches.size()); ++i) {
                queries.push_back(searches[i]);
            }
            if (country == "NP") {
                queries.push_back("nepali top songs");
                queries.push_back("nepali indie romantic songs");
                queries.push_back("bollywood top hits");
                queries.push_back("hindi acoustic chill songs");
            } else if (country == "IN") {
                queries.push_back("bollywood top songs");
                queries.push_back("punjabi hit songs");
                queries.push_back("hindi indie pop songs");
                queries.push_back("indian chill romantic hits");
            } else if (country == "KR") {
                queries.push_back("kpop top hits");
                queries.push_back("korean r&b chill songs");
                queries.push_back("global pop hits");
            } else if (country == "JP") {
                queries.push_back("jpop top hits");
                queries.push_back("japanese city pop chill");
                queries.push_back("global pop hits");
            } else {
                queries.push_back("us top pop hits");
                queries.push_back("hip hop r&b top tracks");
                queries.push_back("indie pop chill favorites");
                queries.push_back("global top songs");
            }
            if (queries.size() > 5) queries.resize(5);

            std::vector<std::vector<Track>> vbuckets;
            for (const auto& q : queries) {
                try {
                    auto page = ytm.search_songs(q, false);
                    std::vector<Track> b;
                    for (size_t k = 0; k < page.tracks.size() && b.size() < 6; ++k) {
                        Track tr = convert_ytm_track(page.tracks[k], vbuckets.size() * 6 + k);
                        if (tr.duration_sec <= 720.0f) b.push_back(std::move(tr));
                    }
                    if (!b.empty()) vbuckets.push_back(std::move(b));
                } catch (...) {}
            }
            // Keep room for personalized searches even when Home fills the pool.
            // Refill from the displaced shelf if searches fail or overlap.
            std::vector<Track> overflow;
            if (!searches.empty() && tracks.size() > 18) {
                for (size_t i=18; i<tracks.size(); ++i) {
                    seen_ids.erase(tracks[i].id);
                    overflow.push_back(std::move(tracks[i]));
                }
                tracks.resize(18);
            }
            for (size_t round = 0; round < 6 && tracks.size() < 32; ++round) {
                for (const auto& b : vbuckets) {
                    if (round < b.size() && tracks.size() < 32) add_track_unique(b[round]);
                }
            }

            for (auto& track : overflow) {
                if (tracks.size() >= 32) break;
                add_track_unique(std::move(track));
            }

            // 3) Expand YouTube Music Radio on first Quick Pick for true personalized discovery!
            if (!radio_seed.empty() && tracks.size() < 36) {
                try {
                    auto rad = ytm.radio(radio_seed, 10, signed_now);
                    for (size_t k = 0; k < rad.size() && tracks.size() < 36; ++k) {
                        add_track_unique(convert_ytm_track(rad[k], tracks.size()));
                    }
                } catch (...) {}
            }

            YTM_LOGI("YTM final home catalog ready: %zu varied tracks, %zu cards", tracks.size(), cards.size());
            if (!tracks.empty()) {
                save_cached_home_locked(CacheManager::instance().cache_dir(), tracks, cards);
            }
        } catch (const std::exception& e) {
            YTM_LOGE("YTM home fetch failed: %s", e.what());
        } catch (...) {
            YTM_LOGE("YTM home fetch failed with unknown exception");
        }
        if (tracks.empty()) {
            load_cached_home(CacheManager::instance().cache_dir(), tracks, cards);
        }
        if (tracks.empty()) tracks = sample_tracks();
        if (cb) cb(std::move(tracks), std::move(cards), std::move(country));
    });
}

void YtmApi::search_async(const std::string& query, std::function<void(std::vector<Track>)> on_done) {
    if (query.size() < 2) {
        if (on_done) on_done(sample_tracks());
        return;
    }
    Compute::run([query, cb = std::move(on_done)]() {
        std::vector<Track> out;
        try {
            std::lock_guard<std::mutex> lk(g_ytm_mu);
            auto& ytm = get_ytm_locked();
            auto page = ytm.search_songs(query, g_signed_in);
            persist_session_locked(ytm);
            YTM_LOGI("YTM search('%s', auth=%d) -> %zu tracks", query.c_str(), g_signed_in ? 1 : 0, page.tracks.size());
            for (size_t i = 0; i < page.tracks.size() && out.size() < 18; ++i) {
                out.push_back(convert_ytm_track(page.tracks[i], i));
            }
        } catch (const std::exception& e) {
            YTM_LOGE("YTM search('%s') failed: %s", query.c_str(), e.what());
        } catch (...) {}
        if (cb) cb(std::move(out));
    });
}

void YtmApi::search_playlists_and_channels_async(
    const std::string& query,
    std::function<void(std::vector<YtmPublicPlaylist>, std::vector<YtmChannelResult>)> on_done) {
    if (query.size() < 2) {
        if (on_done) on_done({}, {});
        return;
    }
    Compute::run([query, cb = std::move(on_done)]() {
        std::vector<YtmPublicPlaylist> pls;
        std::vector<YtmChannelResult> chans;
        try {
            auto run_innertube = [&](const std::string& params) -> nlohmann::json {
                nlohmann::json body = {
                    {"context", {{"client", {{"clientName", "WEB_REMIX"}, {"clientVersion", "1.20250101.01.00"}, {"hl", "en"}, {"gl", "US"}}}}},
                    {"query", query},
                    {"params", params}
                };
                std::string payload = body.dump();
                std::vector<std::string> hdrs = {
                    "Content-Type: application/json",
                    "Origin: https://music.youtube.com",
                    "Referer: https://music.youtube.com/",
                    "User-Agent: Mozilla/5.0 (Linux; Android 14) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Mobile Safari/537.36"
                };
                auto r = CacheManager::instance().http_request("https://music.youtube.com/youtubei/v1/search?prettyPrint=false", hdrs, &payload, 10);
                if (r.status == 200 && !r.body.empty()) {
                    return nlohmann::json::parse(r.body, nullptr, false);
                }
                return nlohmann::json{};
            };

            auto extract_text = [](const nlohmann::json& j) -> std::string {
                if (!j.is_object() || !j.contains("runs") || !j["runs"].is_array()) return "";
                std::string s;
                for (const auto& r : j["runs"]) {
                    if (r.is_object() && r.contains("text") && r["text"].is_string()) s += r["text"].get<std::string>();
                }
                return s;
            };
            auto extract_thumb = [](const nlohmann::json& item) -> std::string {
                try {
                    const auto& thumbs = item["thumbnail"]["musicThumbnailRenderer"]["thumbnail"]["thumbnails"];
                    if (thumbs.is_array() && !thumbs.empty()) return thumbs.back()["url"].get<std::string>();
                } catch (...) {}
                return "";
            };

            // 1) Community & Official Playlists
            auto j_pl = run_innertube("EgeKAQQoAEABagoQAxAEEAkQChAF");
            std::function<void(const nlohmann::json&)> walk_pl = [&](const nlohmann::json& node) {
                if (pls.size() >= 12) return;
                if (node.is_object()) {
                    if (node.contains("musicResponsiveListItemRenderer")) {
                        const auto& it = node["musicResponsiveListItemRenderer"];
                        std::string bid;
                        try { bid = it["navigationEndpoint"]["browseEndpoint"]["browseId"].get<std::string>(); } catch (...) {}
                        if (!bid.empty() && (bid.rfind("VL", 0) == 0 || bid.rfind("PL", 0) == 0 || bid.rfind("RD", 0) == 0)) {
                            std::string pid = (bid.rfind("VL", 0) == 0) ? bid.substr(2) : bid;
                            std::string title, author;
                            if (it.contains("flexColumns") && it["flexColumns"].is_array()) {
                                if (it["flexColumns"].size() > 0)
                                    title = extract_text(it["flexColumns"][0]["musicResponsiveListItemFlexColumnRenderer"]["text"]);
                                if (it["flexColumns"].size() > 1)
                                    author = extract_text(it["flexColumns"][1]["musicResponsiveListItemFlexColumnRenderer"]["text"]);
                            }
                            if (!title.empty()) {
                                pls.push_back(YtmPublicPlaylist{pid, title, author, extract_thumb(it)});
                            }
                        }
                    }
                    for (auto& [k, v] : node.items()) walk_pl(v);
                } else if (node.is_array()) {
                    for (const auto& el : node) walk_pl(el);
                }
            };
            if (!j_pl.is_discarded() && j_pl.is_object()) walk_pl(j_pl);

            // 2) Artists & User Channels
            auto j_ch = run_innertube("EgWKAQIgAWoKEAMQBBAJEAoQBQ==");
            std::function<void(const nlohmann::json&)> walk_ch = [&](const nlohmann::json& node) {
                if (chans.size() >= 10) return;
                if (node.is_object()) {
                    if (node.contains("musicResponsiveListItemRenderer")) {
                        const auto& it = node["musicResponsiveListItemRenderer"];
                        std::string bid;
                        try { bid = it["navigationEndpoint"]["browseEndpoint"]["browseId"].get<std::string>(); } catch (...) {}
                        if (!bid.empty() && bid.rfind("UC", 0) == 0) {
                            std::string name, sub;
                            if (it.contains("flexColumns") && it["flexColumns"].is_array()) {
                                if (it["flexColumns"].size() > 0)
                                    name = extract_text(it["flexColumns"][0]["musicResponsiveListItemFlexColumnRenderer"]["text"]);
                                if (it["flexColumns"].size() > 1)
                                    sub = extract_text(it["flexColumns"][1]["musicResponsiveListItemFlexColumnRenderer"]["text"]);
                            }
                            if (!name.empty()) {
                                chans.push_back(YtmChannelResult{bid, name, sub, extract_thumb(it)});
                            }
                        }
                    }
                    for (auto& [k, v] : node.items()) walk_ch(v);
                } else if (node.is_array()) {
                    for (const auto& el : node) walk_ch(el);
                }
            };
            if (!j_ch.is_discarded() && j_ch.is_object()) walk_ch(j_ch);
        } catch (...) {}
        if (cb) cb(std::move(pls), std::move(chans));
    });
}

void YtmApi::fetch_ytm_playlist_async(
    const std::string& playlist_id,
    std::function<void(std::vector<Track>)> on_done) {
    if (playlist_id.empty()) {
        if (on_done) on_done({});
        return;
    }
    Compute::run([playlist_id, cb = std::move(on_done)]() {
        std::vector<Track> out;
        std::unordered_set<std::string> seen;
        std::string raw_pid = (playlist_id.rfind("VL", 0) == 0) ? playlist_id.substr(2) : playlist_id;
        std::string browse_id = (playlist_id.rfind("VL", 0) == 0 || playlist_id.rfind("MPRE", 0) == 0)
            ? playlist_id
            : ("VL" + playlist_id);

        auto extract_text = [](const nlohmann::json& j) -> std::string {
            if (!j.is_object()) return "";
            if (j.contains("simpleText") && j["simpleText"].is_string()) return j["simpleText"].get<std::string>();
            if (j.contains("runs") && j["runs"].is_array()) {
                std::string s;
                for (const auto& r : j["runs"]) {
                    if (r.is_object() && r.contains("text") && r["text"].is_string()) s += r["text"].get<std::string>();
                }
                return s;
            }
            return "";
        };

        auto parse_duration = [](const std::string& s) -> float {
            int mins = 0, secs = 0;
            auto colon = s.find(':');
            if (colon != std::string::npos) {
                try {
                    mins = std::stoi(s.substr(0, colon));
                    secs = std::stoi(s.substr(colon + 1));
                } catch (...) {}
            }
            float d = static_cast<float>(mins * 60 + secs);
            return d > 5.0f ? d : 210.0f;
        };

        auto push_track = [&](const std::string& vid, const std::string& title, const std::string& artist,
                              const std::string& thumb, float dur) {
            if (vid.empty() || title.empty() || !seen.insert(vid).second || out.size() >= 50) return;
            Track t{};
            t.id = vid;
            t.title = title;
            t.artist = artist.empty() ? "YouTube Music" : artist;
            t.album = "YouTube Music";
            t.artwork_url = thumb.empty() ? ("https://i.ytimg.com/vi/" + vid + "/hqdefault.jpg") : thumb;
            t.duration_sec = dur > 5.0f ? dur : 210.0f;
            t.accent_a = Color::from_rgb(0x2A2A32);
            t.accent_b = Color::from_rgb(0x121216);
            t.plays = "YouTube Music";
            out.push_back(std::move(t));
        };

        auto extract_from_json = [&](const nlohmann::json& root) {
            std::function<void(const nlohmann::json&)> walk = [&](const nlohmann::json& node) {
                if (out.size() >= 50) return;
                if (node.is_object()) {
                    if (node.contains("musicResponsiveListItemRenderer")) {
                        const auto& it = node["musicResponsiveListItemRenderer"];
                        std::string vid;
                        try { vid = it["playlistItemData"]["videoId"].get<std::string>(); } catch (...) {}
                        if (vid.empty()) {
                            try { vid = it["overlay"]["musicItemThumbnailOverlayRenderer"]["content"]["musicPlayButtonRenderer"]["playNavigationEndpoint"]["watchEndpoint"]["videoId"].get<std::string>(); } catch (...) {}
                        }
                        if (vid.empty()) {
                            try { vid = it["flexColumns"][0]["musicResponsiveListItemFlexColumnRenderer"]["text"]["runs"][0]["navigationEndpoint"]["watchEndpoint"]["videoId"].get<std::string>(); } catch (...) {}
                        }
                        if (!vid.empty()) {
                            std::string title, artist, thumb;
                            float dur = 210.0f;
                            if (it.contains("flexColumns") && it["flexColumns"].is_array()) {
                                if (it["flexColumns"].size() > 0)
                                    title = extract_text(it["flexColumns"][0]["musicResponsiveListItemFlexColumnRenderer"]["text"]);
                                if (it["flexColumns"].size() > 1)
                                    artist = extract_text(it["flexColumns"][1]["musicResponsiveListItemFlexColumnRenderer"]["text"]);
                            }
                            if (it.contains("fixedColumns") && it["fixedColumns"].is_array() && !it["fixedColumns"].empty()) {
                                dur = parse_duration(extract_text(it["fixedColumns"][0]["musicResponsiveListItemFixedColumnRenderer"]["text"]));
                            }
                            try {
                                const auto& th = it["thumbnail"]["musicThumbnailRenderer"]["thumbnail"]["thumbnails"];
                                if (th.is_array() && !th.empty()) thumb = th.back()["url"].get<std::string>();
                            } catch (...) {}
                            push_track(vid, title, artist, thumb, dur);
                        }
                    } else if (node.contains("playlistPanelVideoRenderer")) {
                        const auto& it = node["playlistPanelVideoRenderer"];
                        std::string vid, title, artist, thumb;
                        try { vid = it["videoId"].get<std::string>(); } catch (...) {}
                        if (!vid.empty()) {
                            title = extract_text(it.value("title", nlohmann::json::object()));
                            artist = extract_text(it.value("shortBylineText", nlohmann::json::object()));
                            float dur = parse_duration(extract_text(it.value("lengthText", nlohmann::json::object())));
                            try {
                                const auto& th = it["thumbnail"]["thumbnails"];
                                if (th.is_array() && !th.empty()) thumb = th.back()["url"].get<std::string>();
                            } catch (...) {}
                            push_track(vid, title, artist, thumb, dur);
                        }
                    } else if (node.contains("playlistVideoRenderer")) {
                        const auto& it = node["playlistVideoRenderer"];
                        std::string vid, title, artist, thumb;
                        try { vid = it["videoId"].get<std::string>(); } catch (...) {}
                        if (!vid.empty()) {
                            title = extract_text(it.value("title", nlohmann::json::object()));
                            artist = extract_text(it.value("shortBylineText", nlohmann::json::object()));
                            float dur = parse_duration(extract_text(it.value("lengthText", nlohmann::json::object())));
                            try {
                                const auto& th = it["thumbnail"]["thumbnails"];
                                if (th.is_array() && !th.empty()) thumb = th.back()["url"].get<std::string>();
                            } catch (...) {}
                            push_track(vid, title, artist, thumb, dur);
                        }
                    }
                    for (auto& [k, v] : node.items()) walk(v);
                } else if (node.is_array()) {
                    for (const auto& el : node) walk(el);
                }
            };
            if (!root.is_discarded() && root.is_object()) walk(root);
        };

        try {
            std::vector<std::string> hdrs = {
                "Content-Type: application/json",
                "Origin: https://music.youtube.com",
                "Referer: https://music.youtube.com/",
                "User-Agent: Mozilla/5.0 (Linux; Android 14) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Mobile Safari/537.36"
            };
            // 1) Direct WEB_REMIX browse (handles 2025/2026 twoColumnBrowseResultsRenderer & musicPlaylistShelfRenderer!)
            {
                nlohmann::json body = {
                    {"context", {{"client", {{"clientName", "WEB_REMIX"}, {"clientVersion", "1.20250101.01.00"}, {"hl", "en"}, {"gl", "US"}}}}},
                    {"browseId", browse_id}
                };
                std::string payload = body.dump();
                auto r = CacheManager::instance().http_request("https://music.youtube.com/youtubei/v1/browse?prettyPrint=false", hdrs, &payload, 12);
                if (r.status == 200 && !r.body.empty()) {
                    extract_from_json(nlohmann::json::parse(r.body, nullptr, false));
                }
            }
            // 2) Fallback: WEB_REMIX next endpoint with playlistId (handles RDCLAK / Mix / Radio / OLAK playlists!)
            if (out.empty()) {
                nlohmann::json body = {
                    {"context", {{"client", {{"clientName", "WEB_REMIX"}, {"clientVersion", "1.20250101.01.00"}, {"hl", "en"}, {"gl", "US"}}}}},
                    {"playlistId", raw_pid},
                    {"isAudioOnly", true}
                };
                std::string payload = body.dump();
                auto r = CacheManager::instance().http_request("https://music.youtube.com/youtubei/v1/next?prettyPrint=false", hdrs, &payload, 12);
                if (r.status == 200 && !r.body.empty()) {
                    extract_from_json(nlohmann::json::parse(r.body, nullptr, false));
                }
            }
            // 3) Final fallback: ytmcpp playlist()
            if (out.empty()) {
                std::lock_guard<std::mutex> lk(g_ytm_mu);
                auto& ytm = get_ytm_locked();
                auto raw = ytm.playlist(raw_pid, 3, g_signed_in);
                for (size_t i = 0; i < raw.size() && out.size() < 50; ++i) {
                    out.push_back(convert_ytm_track(raw[i], i));
                }
            }
        } catch (...) {}
        if (cb) cb(std::move(out));
    });
}

void YtmApi::fetch_user_ytm_playlists_async(std::function<void(std::vector<UserPlaylist>)> on_done) {
    if (!g_signed_in.load(std::memory_order_acquire)) {
        if (on_done) on_done({});
        return;
    }
    Compute::run([cb = std::move(on_done)]() {
        std::vector<UserPlaylist> imported;
        try {
            std::vector<std::string> signed_hdrs;
            {
                std::lock_guard<std::mutex> lk(g_ytm_mu);
                auto& ytm = get_ytm_locked();
                if (!ytm.session().has_value()) {
                    if (cb) cb({});
                    return;
                }
                signed_hdrs = ytm.session()->sign_headers("https://music.youtube.com");
            }
            if (signed_hdrs.empty()) {
                if (cb) cb({});
                return;
            }
            nlohmann::json body = {
                {"context", {{"client", {{"clientName", "WEB_REMIX"}, {"clientVersion", "1.20250101.01.00"}, {"hl", "en"}, {"gl", "US"}}}}},
                {"browseId", "FEmusic_liked_playlists"}
            };
            std::string payload = body.dump();
            std::vector<std::string> hdrs = {
                "Content-Type: application/json",
                "Origin: https://music.youtube.com",
                "Referer: https://music.youtube.com/",
                "User-Agent: Mozilla/5.0 (Linux; Android 14) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Mobile Safari/537.36"
            };
            for (const auto& h : signed_hdrs) hdrs.push_back(h);
            auto r = CacheManager::instance().http_request("https://music.youtube.com/youtubei/v1/browse?prettyPrint=false", hdrs, &payload, 12);
            if (r.status == 200 && !r.body.empty()) {
                auto j = nlohmann::json::parse(r.body, nullptr, false);
                std::vector<std::pair<std::string, std::string>> found; // (playlist_id, title)
                std::unordered_set<std::string> seen_pids;
                std::function<void(const nlohmann::json&)> walk = [&](const nlohmann::json& node) {
                    if (found.size() >= 10) return;
                    if (node.is_object()) {
                        if (node.contains("musicTwoRowItemRenderer")) {
                            const auto& it = node["musicTwoRowItemRenderer"];
                            std::string bid, title;
                            try { bid = it["navigationEndpoint"]["browseEndpoint"]["browseId"].get<std::string>(); } catch (...) {}
                            try {
                                const auto& runs = it["title"]["runs"];
                                if (runs.is_array() && !runs.empty()) title = runs[0]["text"].get<std::string>();
                            } catch (...) {}
                            if (!bid.empty() && !title.empty() && bid != "VLLM" && bid != "LM" && bid != "VLSE") {
                                std::string pid = (bid.rfind("VL", 0) == 0) ? bid.substr(2) : bid;
                                if ((pid.rfind("PL", 0) == 0 || pid.rfind("OL", 0) == 0) && seen_pids.insert(pid).second) {
                                    found.emplace_back(pid, title);
                                }
                            }
                        }
                        for (auto& [k, v] : node.items()) walk(v);
                    } else if (node.is_array()) {
                        for (const auto& el : node) walk(el);
                    }
                };
                if (!j.is_discarded() && j.is_object()) walk(j);

                for (const auto& [pid, title] : found) {
                    std::vector<Track> pl_tracks;
                    try {
                        std::lock_guard<std::mutex> lk(g_ytm_mu);
                        auto& ytm = get_ytm_locked();
                        auto raw = ytm.playlist(pid, 2, true);
                        for (size_t i = 0; i < raw.size() && pl_tracks.size() < 40; ++i) {
                            pl_tracks.push_back(convert_ytm_track(raw[i], i));
                        }
                    } catch (...) {}
                    imported.push_back(UserPlaylist{
                        .id = "ytm_" + pid,
                        .name = title,
                        .tracks = std::move(pl_tracks)
                    });
                }
                YTM_LOGI("Imported %zu user playlists from YouTube Music account", imported.size());
            }
        } catch (...) {}
        if (cb) cb(std::move(imported));
    });
}

void YtmApi::fetch_account_profile_async(std::function<void(UserProfile)> on_done) {
    if (!g_signed_in.load(std::memory_order_acquire)) {
        if (on_done) on_done(UserProfile{});
        return;
    }
    Compute::run([cb = std::move(on_done)]() {
        UserProfile prof{};
        try {
            std::vector<std::string> signed_hdrs;
            {
                std::lock_guard<std::mutex> lk(g_ytm_mu);
                auto& ytm = get_ytm_locked();
                if (ytm.session().has_value()) {
                    signed_hdrs = ytm.session()->sign_headers("https://music.youtube.com");
                }
            }
            if (!signed_hdrs.empty()) {
                nlohmann::json body = {
                    {"context", {{"client", {{"clientName", "WEB_REMIX"}, {"clientVersion", "1.20250101.01.00"}, {"hl", "en"}, {"gl", "US"}}}}}
                };
                std::string payload = body.dump();
                std::vector<std::string> hdrs = {
                    "Content-Type: application/json",
                    "Origin: https://music.youtube.com",
                    "Referer: https://music.youtube.com/",
                    "User-Agent: Mozilla/5.0 (Linux; Android 14) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Mobile Safari/537.36"
                };
                for (const auto& h : signed_hdrs) hdrs.push_back(h);
                auto r = CacheManager::instance().http_request("https://music.youtube.com/youtubei/v1/account/account_menu?prettyPrint=false", hdrs, &payload, 10);
                if (r.status == 200 && !r.body.empty()) {
                    auto j = nlohmann::json::parse(r.body, nullptr, false);
                    std::function<void(const nlohmann::json&)> walk = [&](const nlohmann::json& node) {
                        if (!prof.name.empty() && !prof.avatar_url.empty()) return;
                        if (node.is_object()) {
                            if (node.contains("activeAccountHeaderRenderer")) {
                                const auto& hdr = node["activeAccountHeaderRenderer"];
                                try {
                                    if (hdr.contains("accountName")) {
                                        const auto& an = hdr["accountName"];
                                        if (an.contains("simpleText")) prof.name = an["simpleText"].get<std::string>();
                                        else if (an.contains("runs") && an["runs"].is_array() && !an["runs"].empty())
                                            prof.name = an["runs"][0]["text"].get<std::string>();
                                    }
                                    if (hdr.contains("email")) {
                                        const auto& em = hdr["email"];
                                        if (em.contains("simpleText")) prof.email = em["simpleText"].get<std::string>();
                                        else if (em.contains("runs") && em["runs"].is_array() && !em["runs"].empty())
                                            prof.email = em["runs"][0]["text"].get<std::string>();
                                    } else if (hdr.contains("channelHandle")) {
                                        const auto& ch = hdr["channelHandle"];
                                        if (ch.contains("simpleText")) prof.email = ch["simpleText"].get<std::string>();
                                        else if (ch.contains("runs") && ch["runs"].is_array() && !ch["runs"].empty())
                                            prof.email = ch["runs"][0]["text"].get<std::string>();
                                    }
                                    if (hdr.contains("accountPhoto") && hdr["accountPhoto"].contains("thumbnails")) {
                                        const auto& th = hdr["accountPhoto"]["thumbnails"];
                                        if (th.is_array() && !th.empty()) prof.avatar_url = th.back()["url"].get<std::string>();
                                    }
                                } catch (...) {}
                            }
                            for (auto& [k, v] : node.items()) walk(v);
                        } else if (node.is_array()) {
                            for (const auto& el : node) walk(el);
                        }
                    };
                    if (!j.is_discarded() && j.is_object()) walk(j);
                }
            }
        } catch (...) {}
        if (cb) cb(std::move(prof));
    });
}

void YtmApi::fetch_radio_async(const std::string& video_id,
                               const std::string& title,
                               const std::string& artist,
                               std::function<void(std::vector<Track>)> on_done) {
    if (video_id.empty() && artist.empty()) {
        if (on_done) on_done({});
        return;
    }
    Compute::run([video_id, title, artist, cb = std::move(on_done)]() {
        std::vector<Track> out;
        std::unordered_set<std::string> seen;
        if (!video_id.empty()) seen.insert(video_id);
        auto append_items = [&](const std::vector<ytmcpp::Track>& items) {
            for (size_t i = 0; i < items.size() && out.size() < 18; ++i) {
                if (items[i].video_id.empty() || seen.count(items[i].video_id)) continue;
                seen.insert(items[i].video_id);
                out.push_back(convert_ytm_track(items[i], out.size()));
            }
        };

        try {
            std::lock_guard<std::mutex> lk(g_ytm_mu);
            auto& ytm = get_ytm_locked();
            // 1) Primary: YouTube Music Up Next / Radio engine (exact genre, language, mood & artist graph!)
            if (!video_id.empty()) {
                try {
                    auto items = ytm.radio(video_id, 22, g_signed_in);
                    append_items(items);
                } catch (...) {}
            }
            // 2) Secondary fallback: same-artist & similar-vibe search so Nepali/Hindi/English songs stay strictly on-genre!
            if (out.size() < 8 && !artist.empty()) {
                try {
                    auto artist_songs = ytm.search_songs(artist + " songs", g_signed_in);
                    append_items(artist_songs.tracks);
                } catch (...) {}
            }
            if (out.size() < 12 && !title.empty() && !artist.empty()) {
                try {
                    auto sim = ytm.search_songs(title + " " + artist, g_signed_in);
                    append_items(sim.tracks);
                } catch (...) {}
            }
            persist_session_locked(ytm);
            YTM_LOGI("YTM recommendation engine(%s / %s) -> %zu matched tracks",
                     video_id.c_str(), artist.c_str(), out.size());
        } catch (const std::exception& e) {
            YTM_LOGE("YTM radio(%s) failed: %s", video_id.c_str(), e.what());
        } catch (...) {}
        if (cb) cb(std::move(out));
    });
}

namespace {
std::string url_encode_q(const std::string& s) {
    static constexpr const char* kHex = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[c >> 4]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out;
}

std::string clean_track_query(const std::string& raw) {
    std::string out;
    int depth = 0;
    for (char c : raw) {
        if (c == '(' || c == '[') { ++depth; continue; }
        if (c == ')' || c == ']') { if (depth > 0) --depth; continue; }
        if (c == '|' || c == '"' || c == '\'') { out.push_back(' '); continue; }
        if (depth == 0) out.push_back(c);
    }
    // Trim common YouTube noise suffixes
    auto strip_after = [](std::string& s, const char* marker) {
        std::string low = to_lower(s);
        size_t p = low.find(marker);
        if (p != std::string::npos && p > 2) s.resize(p);
    };
    strip_after(out, "official video");
    strip_after(out, "lyric video");
    strip_after(out, "full song");
    strip_after(out, "ft.");
    strip_after(out, "feat.");
    while (!out.empty() && std::isspace(static_cast<unsigned char>(out.front()))) out.erase(out.begin());
    while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back()))) out.pop_back();
    return out.empty() ? raw : out;
}

bool is_generic_channel_name(const std::string& artist) {
    std::string low = to_lower(artist);
    return low.empty() || low.find("youtube") != std::string::npos ||
           low.find("t-series") != std::string::npos || low.find("sony music") != std::string::npos ||
           low.find("zee music") != std::string::npos || low.find("vevo") != std::string::npos ||
           low.find("various") != std::string::npos || low.find("topic") != std::string::npos;
}

// High-definition 160kbps/96kbps/320kbps AAC (.mp4) fallback via JioSaavn official API
// Searches top 3 matches & verifies HTTP 200/206 before returning so playback NEVER gets a dead URL!
bool resolve_hd_aac_fallback(const std::string& title, const std::string& artist,
                             const std::function<bool()>& is_cancelled,
                             std::string& out_url, std::string& out_ua, float& out_dur) {
    if (is_cancelled && is_cancelled()) return false;
    std::vector<std::string> queries;
    std::string ct = clean_track_query(title);
    std::string ca = clean_track_query(artist);
    if (!ct.empty() && !ca.empty() && !is_generic_channel_name(ca)) queries.push_back(ct + " " + ca);
    if (!ct.empty()) queries.push_back(ct);

    const std::vector<std::string> hdrs = {"User-Agent: Mozilla/5.0"};
    const std::vector<std::string> probe_hdrs = {"User-Agent: Mozilla/5.0", "Range: bytes=0-63"};
    const char* bitrates[3] = {"128", "96", "320"};

    for (const auto& q : queries) {
        if (is_cancelled && is_cancelled()) return false;
        std::string search_url =
            "https://www.jiosaavn.com/api.php?__call=search.getResults&_format=json&_marker=0"
            "&api_version=4&ctx=web6dot0&n=4&p=1&q=" + url_encode_q(q);
        auto sr = CacheManager::instance().http_request(search_url, hdrs, nullptr, 6);
        if (is_cancelled && is_cancelled()) return false;
        if (sr.status < 200 || sr.status >= 300 || sr.body.empty()) continue;
        try {
            nlohmann::json sd = nlohmann::json::parse(sr.body);
            if (!sd.contains("results") || !sd["results"].is_array() || sd["results"].empty()) continue;
            size_t max_check = std::min<size_t>(3, sd["results"].size());
            for (size_t idx = 0; idx < max_check; ++idx) {
                if (is_cancelled && is_cancelled()) return false;
                const auto& r0 = sd["results"][idx];
                if (!r0.contains("more_info") || !r0["more_info"].is_object()) continue;
                const auto& mi = r0["more_info"];
                std::string enc = mi.value("encrypted_media_url", "");
                if (enc.empty()) continue;
                float cand_dur = 0.0f;
                if (mi.contains("duration")) {
                    if (mi["duration"].is_string()) {
                        cand_dur = std::strtof(mi["duration"].get<std::string>().c_str(), nullptr);
                    } else if (mi["duration"].is_number()) {
                        cand_dur = mi["duration"].get<float>();
                    }
                }
                for (const char* br : bitrates) {
                    if (is_cancelled && is_cancelled()) return false;
                    std::string auth_url =
                        "https://www.jiosaavn.com/api.php?__call=song.generateAuthToken&url=" +
                        url_encode_q(enc) + "&bitrate=" + std::string(br) +
                        "&api_version=4&_format=json&ctx=web6dot0&_marker=0";
                    auto ar = CacheManager::instance().http_request(auth_url, hdrs, nullptr, 6);
                    if (is_cancelled && is_cancelled()) return false;
                    if (ar.status < 200 || ar.status >= 300 || ar.body.empty()) continue;
                    nlohmann::json ad = nlohmann::json::parse(ar.body);
                    std::string cdn = ad.value("auth_url", "");
                    if (cdn.empty()) continue;
                    auto replace_host = [](std::string& s, const std::string& from, const std::string& to) {
                        size_t p = s.find(from);
                        if (p != std::string::npos) s.replace(p, from.size(), to);
                    };
                    replace_host(cdn, "web.saavncdn.com", "aac.saavncdn.com");
                    replace_host(cdn, "ac.cf.saavncdn.com", "aac.saavncdn.com");
                    size_t qpos = cdn.find('?');
                    if (qpos != std::string::npos) cdn.resize(qpos);
                    if (cdn.rfind("https://", 0) != 0) continue;
                    auto pr = CacheManager::instance().http_request(cdn, probe_hdrs, nullptr, 4);
                    if (is_cancelled && is_cancelled()) return false;
                    if (pr.status == 200 || pr.status == 206) {
                        out_url = std::move(cdn);
                        out_ua = "Mozilla/5.0";
                        out_dur = cand_dur;
                        YTM_LOGI("Resolved verified HD AAC stream (%skbps) for '%s' -> %.70s (dur=%.0fs)",
                                 br, q.c_str(), out_url.c_str(), out_dur);
                        return true;
                    }
                }
            }
        } catch (...) {}
    }
    return false;
}
} // namespace

void YtmApi::resolve_stream_url_async(
    const std::string& video_id,
    const std::string& title,
    const std::string& artist,
    std::function<bool()> is_cancelled,
    std::function<void(std::string stream_url, std::string user_agent, float duration_sec)> on_done) {
    if (video_id.empty() || video_id.rfind("tr_", 0) == 0) {
        if (on_done) on_done("", "", 0.0f);
        return;
    }
    // Snapshot session quickly (< 1us) so stream resolution NEVER blocks on g_ytm_mu!
    std::optional<ytmcpp::Session> sess_copy;
    std::string cdir = CacheManager::instance().cache_dir();
    {
        std::lock_guard<std::mutex> lk(g_ytm_mu);
        if (g_ytm && g_ytm->session().has_value()) sess_copy = g_ytm->session();
    }

    Compute::run([video_id, title, artist, cdir, sess_copy,
                  cancelled = std::move(is_cancelled), cb = std::move(on_done)]() {
        if (cancelled && cancelled()) return;
        std::string url;
        std::string ua;
        float dur = 0.0f;
        try {
            // Isolated per-request YtMusic client -> ZERO contention with home/search/radio/other tracks!
            ytmcpp::YtMusic local_ytm(cdir);
            if (sess_copy.has_value()) local_ytm.sign_in(*sess_copy);
            YTM_LOGI("Resolving YouTube audio stream (non-blocking) for video_id=%s...", video_id.c_str());
            auto st = local_ytm.audio_stream(video_id, true);
            if (cancelled && cancelled()) return;
            url = st.url.empty() && st.hls_manifest_url.has_value() ? *st.hls_manifest_url : st.url;
            ua = st.user_agent;
            if (st.duration_ms > 0) dur = static_cast<float>(st.duration_ms) / 1000.0f;
            YTM_LOGI("Resolved YouTube audio stream video_id=%s itag=%u dur=%.1fs url_len=%zu",
                     video_id.c_str(), st.itag, dur, url.size());
            // Probe into real audio payload (bytes 65536-65599): YouTube lets 0-63 pass but 403s payload without PO token!
            if (!url.empty()) {
                std::vector<std::string> probe_hdrs = {"Range: bytes=65536-65599"};
                if (!ua.empty()) probe_hdrs.push_back("User-Agent: " + ua);
                auto pr = CacheManager::instance().http_request(url, probe_hdrs, nullptr, 4);
                if (cancelled && cancelled()) return;
                if (pr.status != 200 && pr.status != 206) {
                    YTM_LOGE("YouTube CDN returned HTTP %ld for %s — falling back to verified HD AAC...",
                             pr.status, video_id.c_str());
                    url.clear();
                }
            }
        } catch (const std::exception& e) {
            if (cancelled && cancelled()) return;
            YTM_LOGE("YouTube audio stream failed for %s (%s) — engaging HD AAC fallback...",
                     video_id.c_str(), e.what());
        } catch (...) {}

        if (cancelled && cancelled()) return;
#if defined(_WIN32)
        // Windows Media Foundation decodes AAC/M4A natively out-of-the-box on all Windows 10/11 PCs,
        // whereas WebM/Opus requires an optional Store extension. Prefer verified HD AAC when YouTube returns WebM.
        if (!url.empty() && !title.empty() &&
            (url.find("mime=audio%2Fwebm") != std::string::npos || url.find("mime=audio/webm") != std::string::npos)) {
            std::string aac_url, aac_ua;
            float aac_dur = 0.0f;
            if (resolve_hd_aac_fallback(title, artist, cancelled, aac_url, aac_ua, aac_dur) && !aac_url.empty()) {
                url = std::move(aac_url);
                ua = std::move(aac_ua);
                if (aac_dur > 1.0f) dur = aac_dur;
            }
        }
#endif
        if (url.empty() && !title.empty()) {
            resolve_hd_aac_fallback(title, artist, cancelled, url, ua, dur);
        }
        if (cancelled && cancelled()) return;
        if (cb) cb(std::move(url), std::move(ua), dur);
    });
}

void YtmApi::set_like_async(const std::string& video_id, bool liked) {
    if (video_id.empty() || video_id.rfind("tr_", 0) == 0) return;
    Compute::run([video_id, liked]() {
        try {
            std::lock_guard<std::mutex> lk(g_ytm_mu);
            auto& ytm = get_ytm_locked();
            if (g_signed_in) {
                ytm.set_like(video_id, liked);
                persist_session_locked(ytm);
            }
        } catch (...) {}
    });
}

void YtmApi::create_playlist_async(const std::string& title, const std::vector<std::string>& video_ids) {
    if (title.empty()) return;
    Compute::run([title, video_ids]() {
        try {
            std::lock_guard<std::mutex> lk(g_ytm_mu);
            auto& ytm = get_ytm_locked();
            if (g_signed_in) {
                ytm.create_playlist(title, video_ids);
                persist_session_locked(ytm);
            }
        } catch (...) {}
    });
}

std::vector<Track> YtmApi::sample_tracks() {
    return {
        {"fHI8X4OXluQ", "Blinding Lights", "The Weeknd", "", "After Hours", "YouTube Music",
         "https://i.ytimg.com/vi/fHI8X4OXluQ/hqdefault.jpg", "", 200.0f, false,
         kAccents[0][0], kAccents[0][1], default_lyrics("Blinding Lights", "The Weeknd")},
        {"CvBfHwUxHIk", "Umbrella (feat. JAY-Z)", "Rihanna", "", "Good Girl Gone Bad", "YouTube Music",
         "https://i.ytimg.com/vi/CvBfHwUxHIk/hqdefault.jpg", "", 275.0f, false,
         kAccents[1][0], kAccents[1][1], default_lyrics("Umbrella", "Rihanna")},
        {"kJQP7kiw5Fk", "Despacito", "Luis Fonsi", "", "Vida", "YouTube Music",
         "https://i.ytimg.com/vi/kJQP7kiw5Fk/hqdefault.jpg", "", 229.0f, false,
         kAccents[2][0], kAccents[2][1], default_lyrics("Despacito", "Luis Fonsi")},
        {"JGwWNGJdvx8", "Shape of You", "Ed Sheeran", "", "Divide", "YouTube Music",
         "https://i.ytimg.com/vi/JGwWNGJdvx8/hqdefault.jpg", "", 234.0f, false,
         kAccents[3][0], kAccents[3][1], default_lyrics("Shape of You", "Ed Sheeran")},
        {"YQHsXMglC9A", "Hello", "Adele", "", "25", "YouTube Music",
         "https://i.ytimg.com/vi/YQHsXMglC9A/hqdefault.jpg", "", 295.0f, false,
         kAccents[4][0], kAccents[4][1], default_lyrics("Hello", "Adele")},
        {"2Vv-BfVoq4g", "Perfect", "Ed Sheeran", "", "Divide", "YouTube Music",
         "https://i.ytimg.com/vi/2Vv-BfVoq4g/hqdefault.jpg", "", 263.0f, false,
         kAccents[5][0], kAccents[5][1], default_lyrics("Perfect", "Ed Sheeran")}
    };
}

std::vector<MoodCategory> YtmApi::moods_and_moments() {
    return {
        {"Chill",     Color::from_rgb(0x64D2FF)},
        {"Workout",   Color::from_rgb(0xFA2D48)},
        {"Focus",     Color::from_rgb(0x0A84FF)},
        {"Feel Good", Color::from_rgb(0x30D158)},
        {"Party",     Color::from_rgb(0xBF5AF2)},
        {"Romance",   Color::from_rgb(0xFF375F)}
    };
}

std::vector<MoodCategory> YtmApi::genres() {
    return {
        {"Hip-Hop",    Color::from_rgb(0xFF9F0A)},
        {"Pop",        Color::from_rgb(0xFA2D48)},
        {"Bollywood",  Color::from_rgb(0x30D158)},
        {"Electronic", Color::from_rgb(0x0A84FF)},
        {"R&B & Soul", Color::from_rgb(0xBF5AF2)},
        {"Rock",       Color::from_rgb(0xFF453A)}
    };
}

ArtistProfile YtmApi::fetch_artist(const std::string& artist_name, const std::vector<Track>& pool) {
    std::string q = to_lower(artist_name);
    const auto src = pool.empty() ? sample_tracks() : pool;
    std::vector<Track> songs;
    std::vector<AlbumItem> albums;
    std::string banner;
    Color ca = kAccents[1][0], cb = kAccents[1][1];

    for (const auto& t : src) {
        if (to_lower(t.artist).find(q) != std::string::npos) {
            songs.push_back(t);
            if (banner.empty()) { banner = t.artwork_url; ca = t.accent_a; cb = t.accent_b; }
            albums.push_back(AlbumItem{t.id, t.album, t.artist, "Album", t.artwork_url, "", t.accent_a, t.accent_b});
        }
    }
    if (songs.empty()) songs = src;
    if (albums.empty()) {
        for (const auto& t : songs) albums.push_back(AlbumItem{t.id, t.album, t.artist, "Album", t.artwork_url, "", t.accent_a, t.accent_b});
    }
    return ArtistProfile{
        .id = "art_" + q,
        .name = artist_name.empty() ? "Featured Artist" : artist_name,
        .stats = "YouTube Music • Verified Artist",
        .banner_url = banner,
        .accent_a = ca,
        .accent_b = cb,
        .top_songs = std::move(songs),
        .albums = std::move(albums)
    };
}

SearchResult YtmApi::filter_local(const std::string& query, const std::vector<Track>& pool) {
    SearchResult res;
    std::string q = to_lower(query);
    const auto src = pool.empty() ? sample_tracks() : pool;
    for (const auto& t : src) {
        if (q.empty() ||
            to_lower(t.title).find(q) != std::string::npos ||
            to_lower(t.artist).find(q) != std::string::npos ||
            to_lower(t.album).find(q) != std::string::npos) {
            res.songs.push_back(t);
        }
    }
    if (res.songs.empty()) res.songs = src;
    if (!res.songs.empty()) { res.top_result = res.songs[0]; res.has_top = true; }
    for (const auto& t : res.songs) {
        bool dup = false;
        for (const auto& a : res.artists) if (a.name == t.artist) { dup = true; break; }
        if (!dup && res.artists.size() < 4) res.artists.push_back(fetch_artist(t.artist, src));
        if (res.albums.size() < 6) res.albums.push_back(AlbumItem{t.id, t.album, t.artist, "Album", t.artwork_url, "", t.accent_a, t.accent_b});
    }
    return res;
}

} // namespace aeri
