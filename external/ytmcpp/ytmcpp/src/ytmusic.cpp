#include "ytmcpp/ytmusic.hpp"

#include "ytmcpp/parser.hpp"

namespace ytmcpp {
namespace {

/// Search filter `params` values, as the chips on music.youtube.com set them.
/// Opaque base64 - keep them verbatim (ytm-rs hardcodes the same strings).
constexpr const char* SEARCH_FILTER_SONGS =
    "EgWKAQIIAWoQEAMQBBAJEAoQBRAREBAQFQ%3D%3D";

}  // namespace

YtMusic::YtMusic(const std::string& cache_dir) : http_(), api_(http_, cache_dir) {}

void YtMusic::sign_in(const Session& session) { api_.set_session(session); }

void YtMusic::sign_out() { api_.set_session(std::nullopt); }

const std::optional<Session>& YtMusic::session() const { return api_.session(); }

void YtMusic::set_locale(const std::string& hl, const std::string& gl) {
    api_.set_locale(hl, gl);
}

SearchPage YtMusic::search_songs(const std::string& query, bool auth) {
    nlohmann::json body = {{"query", query}, {"params", SEARCH_FILTER_SONGS}};
    return parse::search_page(api_.call("search", std::move(body), auth));
}

SearchPage YtMusic::search_continue(const std::string& token, bool auth) {
    return parse::search_page(
        api_.call("search", {{"continuation", token}}, auth));
}

std::vector<Card> YtMusic::home(bool auth) {
    nlohmann::json v =
        api_.call("browse", {{"browseId", "FEmusic_home"}}, auth);
    const nlohmann::json* sections = parse::browse_sections(v);
    return parse::shelf_cards(sections);
}

Album YtMusic::album(const std::string& browse_id) {
    nlohmann::json v = api_.call("browse", {{"browseId", browse_id}}, false);
    return parse::album_page(v, browse_id);
}

Album YtMusic::album_continue(const Album& page) {
    if (!page.continuation) return Album{};
    nlohmann::json v = api_.call("browse", {{"continuation", *page.continuation}}, false);
    Album next;
    next.browse_id = page.browse_id;
    next.title = page.title;
    next.artists = page.artists;
    const nlohmann::json* items = parse::jfind(
        v, "onResponseReceivedActions[0].appendContinuationItemsAction."
           "continuationItems");
    if (!items) items = parse::jfind(v, "continuationContents."
                                        "sectionListContinuation.contents");
    if (items) {
        for (const auto& item : *items) {
            if (const nlohmann::json* r =
                    parse::jfind(item, "musicResponsiveListItemRenderer")) {
                if (auto t = parse::list_item(*r)) {
                    if (t->artists.empty()) t->artists = next.artists;
                    if (!t->album_id) t->album_id = next.browse_id;
                    if (t->album_title.empty()) t->album_title = next.title;
                    next.tracks.push_back(*t);
                }
            }
        }
    }
    next.continuation = parse::continuation(v);
    return next;
}

std::vector<Track> YtMusic::playlist(const std::string& playlist_id, int max_pages,
                                     bool auth) {
    std::vector<Track> tracks;
    std::optional<std::string> token;

    // YouTube Music's own browse id for a playlist is "VL" + the playlist id.
    // Playlist pages (like album pages) are two-column: rows live in
    // secondaryContents > sectionListRenderer > musicShelfRenderer (as ytm-rs
    // reads them), with more pages arriving as appendContinuationItemsAction.
    nlohmann::json v = api_.call("browse", {{"browseId", "VL" + playlist_id}}, auth);

    const nlohmann::json* shelf = parse::jfind(
        v, "contents.twoColumnBrowseResultsRenderer.secondaryContents."
           "sectionListRenderer.contents[0].musicShelfRenderer");
    if (!shelf) {
        // Some library pages come single-column instead.
        if (const nlohmann::json* sections = parse::browse_sections(v)) {
            if (const nlohmann::json* contents = parse::jfind(*sections, "contents")) {
                for (const auto& section : *contents) {
                    if (const nlohmann::json* s =
                            parse::jfind(section, "musicShelfRenderer")) {
                        shelf = s;
                        break;
                    }
                }
            }
        }
    }
    if (!shelf) return tracks;

    if (const nlohmann::json* items = parse::jfind(*shelf, "contents")) {
        for (const auto& item : *items) {
            if (const nlohmann::json* r =
                    parse::jfind(item, "musicResponsiveListItemRenderer")) {
                if (auto t = parse::list_item(*r)) tracks.push_back(*t);
            }
        }
    }
    token = parse::continuation(*shelf);

    for (int page = 1; page < max_pages && token; ++page) {
        nlohmann::json more = api_.call("browse", {{"continuation", *token}}, auth);
        const nlohmann::json* items = parse::jfind(
            more, "onResponseReceivedActions[0].appendContinuationItemsAction."
                  "continuationItems");
        if (!items) items = parse::jfind(more, "continuationContents."
                                                "sectionListContinuation.contents");
        if (!items) break;
        size_t added = 0;
        for (const auto& item : *items) {
            if (const nlohmann::json* r =
                    parse::jfind(item, "musicResponsiveListItemRenderer")) {
                if (auto t = parse::list_item(*r)) {
                    tracks.push_back(*t);
                    ++added;
                }
            }
        }
        if (added == 0) break;
        token = parse::continuation(more);
    }
    return tracks;
}

nlohmann::json YtMusic::next(const std::string& video_id,
                             const std::optional<std::string>& playlist_id, bool auth,
                             const std::optional<std::string>& continuation) {
    nlohmann::json body = {
        {"videoId", video_id},
        {"isAudioOnly", true},
        {"enablePersistentPlaylistPanel", true},
    };
    if (playlist_id) {
        body["playlistId"] = *playlist_id;
    }
    if (continuation) {
        body = {{"continuation", *continuation},
                {"enablePersistentPlaylistPanel", true},
                {"isAudioOnly", true}};
    }
    return auth ? api_.call_signed_in("next", std::move(body))
                : api_.call("next", std::move(body), false);
}

std::vector<Track> YtMusic::watch_queue(const std::string& video_id,
                                         const std::optional<std::string>& playlist_id,
                                         bool auth) {
    return parse::panel_page(next(video_id, playlist_id, auth)).first;
}

std::vector<Track> YtMusic::radio(const std::string& video_id, int limit, bool auth) {
    std::vector<Track> tracks;
    // RDAMVM + video id: the song's own radio, as the site queues it.
    nlohmann::json body = {
        {"playlistId", "RDAMVM" + video_id},
        {"params", "wAEB8gECeAE%3D"},
        {"enablePersistentPlaylistPanel", true},
        {"isAudioOnly", true},
        {"tunerSettingValue", "AUTOMIX_SETTING_NORMAL"},
    };
    nlohmann::json v =
        auth ? api_.call_signed_in("next", std::move(body))
             : api_.call("next", std::move(body), false);
    auto [items, token] = parse::panel_page(v);
    tracks = std::move(items);
    for (int page = 0; page < 20 && static_cast<int>(tracks.size()) < limit && token;
         ++page) {
        nlohmann::json more = next(video_id, std::nullopt, auth, token);
        auto [next_items, next_token] = parse::panel_page(more);
        if (next_items.empty()) break;
        tracks.insert(tracks.end(), next_items.begin(), next_items.end());
        token = next_token;
    }
    if (static_cast<int>(tracks.size()) > limit)
        tracks.resize(static_cast<size_t>(limit));
    return tracks;
}

std::string YtMusic::lyrics(const std::string& video_id) {
    // The Lyrics tab of a song's watch page carries an MPLY... browse id.
    nlohmann::json v = api_.call("next", {{"videoId", video_id}}, false);
    std::string lyrics_browse_id;
    if (const nlohmann::json* tabs = parse::jfind(
            v, "contents.singleColumnMusicWatchNextResultsRenderer.tabbedRenderer."
               "watchNextTabbedResultsRenderer.tabs")) {
        for (const auto& tab : *tabs) {
            const nlohmann::json* id =
                parse::jfind(tab, "tabRenderer.endpoint.browseEndpoint.browseId");
            if (id && id->is_string() &&
                id->get<std::string>().rfind("MPLY", 0) == 0) {
                lyrics_browse_id = id->get<std::string>();
                break;
            }
        }
    }
    if (lyrics_browse_id.empty()) return "";

    nlohmann::json page =
        api_.call("browse", {{"browseId", lyrics_browse_id}}, false);
    std::string out;
    if (const nlohmann::json* contents =
            parse::jfind(page, "contents.sectionListRenderer.contents")) {
        for (const auto& section : *contents) {
            if (const nlohmann::json* runs = parse::jfind(
                    section, "musicDescriptionShelfRenderer.description.runs")) {
                for (const auto& run : *runs) {
                    if (run.is_object() && run.contains("text"))
                        out += run.value("text", std::string());
                    out += "\n";
                }
            }
        }
    }
    return out;
}

Stream YtMusic::audio_stream(const std::string& video_id, bool aac_only) {
    struct Attempt {
        ClientProfile client;
        bool use_visitor;
        bool with_auth;
    };
    ClientProfile ios_main;
    ios_main.name = "IOS";
    ios_main.id = "5";
    ios_main.version = "20.10.4";
    ios_main.origin = "https://youtubei.googleapis.com";
    ios_main.user_agent = "com.google.ios.youtube/20.10.4 (iPhone16,2; U; CPU iOS 18_3_2 like Mac OS X;)";
    ios_main.model = "iPhone16,2";
    ios_main.os = "iPhone";
    ios_main.os_version = "18.3.2.22D82";

    std::string visitor;
    try { visitor = api_.visitor_data(); } catch (...) {}

    const Attempt attempts[5] = {
        {ios_producer(), false, false},
        {visionos(),     true,  false},
        {ios_producer(), false, true},
        {android_vr(),   false, false},
        {ios_main,       false, false},
    };
    std::string all_errs;
    for (const auto& a : attempts) {
        try {
            nlohmann::json resp = api_.player(a.client, video_id, a.use_visitor ? visitor : "", a.with_auth);
            bool force_aac = aac_only || (a.client.name == "IOS_PRODUCER") || (a.client.name == "IOS");
            if (auto s = parse::pick_audio(resp, force_aac)) {
                s->user_agent = a.client.user_agent;
                return *s;
            }
            if (const auto* hls = parse::jfind(resp, "streamingData.hlsManifestUrl");
                hls && hls->is_string() && !hls->get<std::string>().empty()) {
                Stream s{};
                s.url = hls->get<std::string>();
                s.hls_manifest_url = s.url;
                s.user_agent = a.client.user_agent;
                return s;
            }
            all_errs += a.client.name + "(auth=" + (a.with_auth ? "1" : "0") + "):no_audio; ";
        } catch (const std::exception& e) {
            all_errs += a.client.name + "(auth=" + (a.with_auth ? "1" : "0") + "):" + e.what() + "; ";
        }
    }
    throw Error(Error::Kind::Parse, all_errs);
}

bool YtMusic::set_like(const std::string& video_id, bool like_it) {
    const char* endpoint = like_it ? "like/like" : "like/removelike";
    nlohmann::json v = api_.call_signed_in(endpoint,
                                           {{"target", {{"videoId", video_id}}}});
    const std::string status = v.value("status", std::string());
    return status.find("SUCCEEDED") != std::string::npos || status.empty();
}

bool YtMusic::dislike(const std::string& video_id) {
    nlohmann::json v = api_.call_signed_in(
        "like/dislike", {{"target", {{"videoId", video_id}}}});
    const std::string status = v.value("status", std::string());
    return status.find("SUCCEEDED") != std::string::npos || status.empty();
}

std::optional<std::string> YtMusic::create_playlist(
    const std::string& title, const std::vector<std::string>& video_ids) {
    // YouTube Music errors out on titles containing < or >.
    std::string clean;
    for (char c : title) {
        if (c != '<' && c != '>') clean.push_back(c);
    }
    nlohmann::json body = {{"title", clean},
                           {"description", ""},
                           {"privacyStatus", "PRIVATE"}};
    if (!video_ids.empty()) body["videoIds"] = video_ids;
    nlohmann::json v = api_.call_signed_in("playlist/create", std::move(body));
    const std::string status = v.value("status", std::string());
    if (status.find("SUCCEEDED") == std::string::npos) return std::nullopt;
    if (v.contains("playlistId") && v["playlistId"].is_string())
        return v["playlistId"].get<std::string>();
    return std::nullopt;
}

bool YtMusic::add_to_playlist(const std::string& playlist_id,
                              const std::vector<std::string>& video_ids,
                              bool skip_duplicates) {
    // DEDUPE_OPTION_SKIP skips the check, not the songs - it's the one that
    // adds twice (ytm-rs's comment on the same trap).
    const char* option =
        skip_duplicates ? "DEDUPE_OPTION_DROP_DUPLICATE" : "DEDUPE_OPTION_CHECK";
    nlohmann::json actions = nlohmann::json::array();
    for (const auto& id : video_ids) {
        actions.push_back({{"action", "ACTION_ADD_VIDEO"},
                           {"addedVideoId", id},
                           {"dedupeOption", option}});
    }
    nlohmann::json v = api_.call_signed_in(
        "browse/edit_playlist",
        {{"playlistId", playlist_id}, {"actions", actions}});
    const std::string status = v.value("status", std::string());
    if (status.find("SUCCEEDED") != std::string::npos) return true;
    // A refused add that offers to add anyway: that means duplicates were found.
    return false;
}

bool YtMusic::edit_playlist(const std::string& playlist_id,
                            const std::vector<nlohmann::json>& actions) {
    nlohmann::json v = api_.call_signed_in(
        "browse/edit_playlist",
        {{"playlistId", playlist_id}, {"actions", actions}});
    const std::string status = v.value("status", std::string());
    if (status.find("SUCCEEDED") == std::string::npos && !status.empty()) return false;
    return true;
}

bool YtMusic::rename_playlist(const std::string& playlist_id,
                              const std::string& title) {
    return edit_playlist(playlist_id, {
                                          {{"action", "ACTION_SET_PLAYLIST_NAME"},
                                           {"playlistName", title}},
                                      });
}

bool YtMusic::remove_from_playlist(const std::string& playlist_id,
                                   const std::vector<std::string>& video_ids) {
    nlohmann::json actions = nlohmann::json::array();
    for (const auto& id : video_ids) {
        actions.push_back({{"action", "ACTION_REMOVE_VIDEO"}, {"removedVideoId", id}});
    }
    return edit_playlist(playlist_id, actions);
}

}  // namespace ytmcpp
