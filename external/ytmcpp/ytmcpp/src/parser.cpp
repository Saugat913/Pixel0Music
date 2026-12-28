#include "ytmcpp/parser.hpp"

#include <cctype>

namespace ytmcpp {
namespace parse {

const nlohmann::json* jfind(const nlohmann::json& j, const std::string& path) {
    const nlohmann::json* cur = &j;
    size_t i = 0;
    while (i < path.size() && cur) {
        if (cur->is_null()) return nullptr;
        if (path[i] == '[') {
            const size_t close = path.find(']', i);
            if (close == std::string::npos) return nullptr;
            int index = std::stoi(path.substr(i + 1, close - i - 1));
            if (!cur->is_array() || index < 0 ||
                static_cast<size_t>(index) >= cur->size())
                return nullptr;
            cur = &(*cur)[static_cast<size_t>(index)];
            i = close + 1;
            // An index is followed by ".key" in paths like "tabs[0].tabRenderer".
            if (i < path.size() && path[i] == '.') ++i;
        } else {
            size_t end = path.find_first_of(".[", i);
            if (end == std::string::npos) end = path.size();
            const std::string key = path.substr(i, end - i);
            if (!cur->is_object() || !cur->contains(key)) return nullptr;
            cur = &(*cur)[key];
            i = end;
            if (i < path.size() && path[i] == '.') ++i;
        }
    }
    return cur;
}

std::string text(const nlohmann::json* j) { return j ? text(*j) : std::string(); }

std::string text(const nlohmann::json& j) {
    if (j.is_null()) return "";
    if (j.is_string()) return j.get<std::string>();
    std::string out;
    if (j.is_object() && j.contains("runs") && j["runs"].is_array()) {
        for (const auto& run : j["runs"]) {
            if (run.is_object() && run.contains("text") && run["text"].is_string())
                out += run["text"].get<std::string>();
        }
    } else if (j.is_object() && j.contains("simpleText")) {
        out = j.value("simpleText", std::string());
    }
    return out;
}

bool array(const nlohmann::json& j) { return j.is_array() && !j.empty(); }

const nlohmann::json* browse_sections(const nlohmann::json& v) {
    return jfind(
        v,
        "contents.singleColumnBrowseResultsRenderer.tabs[0].tabRenderer.content."
        "sectionListRenderer");
}

std::optional<std::string> continuation(const nlohmann::json& v) {
    // A renderer's own continuations: contents/continuations[0]/*ContinuationData.
    for (const char* next : {"nextContinuationData", "nextRadioContinuationData",
                             "nextSectionListContinuationData"}) {
        if (const auto* token = jfind(
                v, std::string("continuations[0].") + next + ".continuation")) {
            if (token->is_string() && !token->get<std::string>().empty())
                return token->get<std::string>();
        }
    }
    // A trailing "load more" item inside an items array.
    for (const char* key : {"contents", "items"}) {
        if (const auto* items = jfind(v, key)) {
            if (!items->is_array()) continue;
            for (const auto& item : *items) {
                const auto* more = jfind(item, "continuationItemRenderer");
                if (!more) continue;
                if (const auto* token =
                        jfind(*more, "continuationEndpoint.continuationCommand.token")) {
                    if (token->is_string() && !token->get<std::string>().empty())
                        return token->get<std::string>();
                }
                if (const auto* commands =
                        jfind(*more, "commandExecutorCommand.commands")) {
                    for (const auto& c : *commands) {
                        if (const auto* t = jfind(c, "continuationCommand.token")) {
                            if (t->is_string() && !t->get<std::string>().empty())
                                return t->get<std::string>();
                        }
                    }
                }
            }
        }
    }
    // A continuation response itself (sectionListContinuation / gridContinuation).
    if (const auto* cc = jfind(v, "continuationContents")) {
        if (auto token = continuation(*cc)) return token;
    }
    return std::nullopt;
}

std::optional<std::string> watch_target_id(const nlohmann::json& endpoint,
                                            const char* key) {
    // watchEndpoint: {"videoId": ..., "playlistId": ..., "browseId": ...}
    if (endpoint.is_object() && endpoint.contains(key)) {
        const auto& v = endpoint[key];
        if (v.is_string()) return v.get<std::string>();
    }
    return std::nullopt;
}

std::string upgrade_ytm_thumb(std::string url) {
    // Upgrade Google lh3 thumbnail size param (=w60-h60 / =w120-h120) to crisp 544x544 square album art!
    size_t pos = url.find("=w");
    if (pos != std::string::npos && url.find("googleusercontent.com") != std::string::npos) {
        url = url.substr(0, pos) + "=w544-h544-l90-rj";
    }
    return url;
}

std::string extract_best_thumb(const nlohmann::json& j) {
    for (const char* path : {
             "thumbnail.musicThumbnailRenderer.thumbnail.thumbnails",
             "thumbnailRenderer.musicThumbnailRenderer.thumbnail.thumbnails",
             "thumbnail.thumbnails"}) {
        if (const auto* thumbs = jfind(j, path)) {
            if (thumbs->is_array() && !thumbs->empty()) {
                const auto& best = thumbs->back();
                if (best.is_object() && best.contains("url") && best["url"].is_string()) {
                    return upgrade_ytm_thumb(best["url"].get<std::string>());
                }
            }
        }
    }
    return {};
}

std::optional<Track> list_item(const nlohmann::json& j) {
    if (j.is_null() || !j.is_object()) return std::nullopt;

    // The video id: the watch endpoint the row navigates to, or playlistItemData.
    std::string video_id;
    if (const auto* watch = jfind(j, "navigationEndpoint.watchEndpoint")) {
        if (auto id = watch_target_id(*watch, "videoId")) video_id = *id;
    }
    if (video_id.empty()) {
        if (const auto* pid = jfind(j, "playlistItemData.videoId")) {
            if (pid->is_string()) video_id = pid->get<std::string>();
        }
    }

    // Columns: 0 = title, 1 = artist(s) * album, 2 = ...
    std::vector<std::pair<std::string, std::optional<std::string>>> artists;
    std::optional<std::string> album_id;
    std::string album_title;
    std::string title;
    if (const auto* cols = jfind(j, "flexColumns")) {
        if (cols->is_array()) {
            size_t col = 0;
            for (const auto& c : *cols) {
                const auto* runs = jfind(c, "musicResponsiveListItemFlexColumnRenderer.text.runs");
                if (!runs || !runs->is_array()) {
                    ++col;
                    continue;
                }
                for (const auto& run : *runs) {
                    if (!run.is_object()) continue;
                    std::string t = run.value("text", std::string());
                    const bool browse =
                        run.contains("navigationEndpoint") && !t.empty();
                    std::string browse_id;
                    if (browse) {
                        if (const auto* b =
                                jfind(run, "navigationEndpoint.browseEndpoint.browseId")) {
                            if (b->is_string()) browse_id = b->get<std::string>();
                        }
                    }
                    if (col == 0 && !t.empty() && title.empty() && t != " • " && t != " - ") {
                        title += t;
                    } else if (col == 1) {
                        // Column 1 carries the artist(s) and the album; the
                        // album is the linked run whose id starts with MPRE.
                        if (t.empty() || t == " • " || t == "•" || t == " - ") continue;
                        std::string browse_id;
                        if (const auto* b =
                                jfind(run, "navigationEndpoint.browseEndpoint.browseId")) {
                            if (b->is_string()) browse_id = b->get<std::string>();
                        }
                        if (browse_id.rfind("MPRE", 0) == 0) {
                            album_id = browse_id;
                            album_title = t;
                        } else {
                            artists.emplace_back(t, browse_id.empty()
                                                        ? std::nullopt
                                                        : std::optional{browse_id});
                        }
                    } else if (col == 2 && !t.empty() && t != " • " && t != " - " &&
                               album_title.empty()) {
                        album_title += t;
                    }
                }
                ++col;
            }
        }
    }

    std::optional<uint64_t> duration;
    if (const auto* fixed = jfind(j, "fixedColumns[0].musicResponsiveListItemFixedColumnRenderer.text")) {
        const std::string mmss = text(*fixed);
        size_t colon = mmss.find(':');
        if (colon != std::string::npos) {
            try {
                const uint64_t mins = std::stoull(mmss.substr(0, colon));
                const uint64_t secs = std::stoull(mmss.substr(colon + 1));
                duration = (mins * 60 + secs) * 1000;
            } catch (...) {
            }
        }
    }

    // Explicit: a BADGE_STYLE_LABEL "Explicit" badge column.
    bool explicit_ = false;
    if (const auto* badges = jfind(j, "badges")) {
        if (badges->is_array()) {
            for (const auto& b : *badges) {
                const std::string label = text(jfind(b, "musicBadgeRenderer.label"));
                if (label == "Explicit") explicit_ = true;
            }
        }
    }

    // The album's browse id, when the byline links it.
    if (!album_id) {
        if (const auto* cols = jfind(j, "flexColumns")) {
            for (const auto& c : *cols) {
                const auto* runs =
                    jfind(c, "musicResponsiveListItemFlexColumnRenderer.text.runs");
                if (!runs) continue;
                for (const auto& run : *runs) {
                    const auto* b = jfind(run, "navigationEndpoint.browseEndpoint");
                    if (!b) continue;
                    const auto* id = jfind(*b, "browseId");
                    if (id && id->is_string()) {
                        const std::string s = id->get<std::string>();
                        if (s.rfind("MPRE", 0) == 0) album_id = s;
                    }
                }
            }
        }
    }

    Track t;
    t.video_id = video_id;
    t.title = title;
    t.artists = std::move(artists);
    t.album_id = album_id;
    t.album_title = album_title;
    t.duration_ms = duration;
    t.explicit_ = explicit_;
    t.thumbnail_url = extract_best_thumb(j);
    if (video_id.empty() && title.empty()) return std::nullopt;
    return t;
}

std::optional<Track> panel_item(const nlohmann::json& j) {
    // The byline: artists and album, linked or plain.
    std::vector<std::pair<std::string, std::optional<std::string>>> artists;
    std::string album_title;
    std::optional<std::string> album_id;
    if (const auto* byline = jfind(j, "longBylineText.runs")) {
        for (const auto& run : *byline) {
            std::string t = run.value("text", std::string());
            if (t.empty() || t == " • ") continue;
            std::optional<std::string> id;
            if (const auto* b = jfind(run, "navigationEndpoint.browseEndpoint.browseId")) {
                if (b->is_string()) {
                    id = b->get<std::string>();
                    if (id->rfind("MPRE", 0) == 0) {
                        album_id = *id;
                        album_title = t;
                        continue;  // The album, not an artist.
                    }
                }
            }
            artists.emplace_back(t, id);
        }
    }

    Track t;
    if (const auto* vid = jfind(j, "videoId")) {
        if (vid->is_string()) t.video_id = vid->get<std::string>();
    }
    t.title = text(jfind(j, "title"));
    t.artists = std::move(artists);
    t.album_id = album_id;
    t.album_title = album_title;
    if (const auto* len = jfind(j, "lengthText")) {
        const std::string mmss = text(*len);
        size_t colon = mmss.find(':');
        if (colon != std::string::npos) {
            try {
                const uint64_t mins = std::stoull(mmss.substr(0, colon));
                const uint64_t secs = std::stoull(mmss.substr(colon + 1));
                t.duration_ms = (mins * 60 + secs) * 1000;
            } catch (...) {
            }
        }
    }
    if (t.video_id.empty()) return std::nullopt;

    // A queue item for a video (not the album's song) says so in its
    // musicVideoType; queues list whichever the playlist holds.
    if (const auto* watch = jfind(j, "navigationEndpoint.watchEndpoint")) {
        const std::string type = watch->value(
            "musicVideoType", std::string("MUSIC_VIDEO_TYPE_ATV"));
        t.music_video = type == "MUSIC_VIDEO_TYPE_OMV";
    }
    return t;
}

std::pair<std::vector<Track>, std::optional<std::string>> panel_page(
    const nlohmann::json& v) {
    std::vector<Track> tracks;
    const nlohmann::json* panel =
        jfind(v, "contents.singleColumnMusicWatchNextResultsRenderer.tabbedRenderer."
                 "watchNextTabbedResultsRenderer.tabs[0].tabRenderer.content."
                 "musicQueueRenderer.content.playlistPanelRenderer");
    if (!panel) panel = jfind(v, "continuationContents.playlistPanelContinuation");
    if (!panel) return {tracks, std::nullopt};

    if (const auto* items = jfind(*panel, "contents")) {
        for (const auto& item : *items) {
            // Wrapped (a song/video pair) or bare.
            const nlohmann::json* r = jfind(item, "playlistPanelVideoRenderer");
            if (const auto* wrapped =
                    jfind(item, "playlistPanelVideoWrapperRenderer.primaryRenderer."
                                "playlistPanelVideoRenderer")) {
                r = wrapped;
            }
            if (r) {
                if (auto t = panel_item(*r)) tracks.push_back(*t);
            }
        }
    }
    auto token = continuation(*panel);
    return {tracks, token};
}

std::vector<Card> shelf_cards(const nlohmann::json* sections) {
    std::vector<Card> cards;
    if (!sections) return cards;
    // browse_sections() returns sectionListRenderer (an object containing "contents" array)!
    if (sections->is_object() && sections->contains("contents") && (*sections)["contents"].is_array()) {
        sections = &(*sections)["contents"];
    }
    if (!sections->is_array()) return cards;
    for (const auto& section : *sections) {
        for (const char* grid : {"gridRenderer", "musicCarouselShelfRenderer", "musicShelfRenderer"}) {
            const nlohmann::json* items = jfind(section, std::string(grid) + ".items");
            if (!items) items = jfind(section, std::string(grid) + ".contents");
            if (!items || !items->is_array()) continue;
            for (const auto& item : *items) {
                if (const nlohmann::json* r = jfind(item, "musicTwoRowItemRenderer")) {
                    Card card;
                    card.title = text(jfind(*r, "title"));
                    card.subtitle = text(jfind(*r, "subtitle"));
                    card.thumbnail_url = extract_best_thumb(*r);
                    if (const auto* watch = jfind(*r, "navigationEndpoint.watchEndpoint")) {
                        if (auto vid = watch_target_id(*watch, "videoId")) {
                            card.id = *vid;
                            card.kind = "song";
                            if (auto pid = watch_target_id(*watch, "playlistId")) card.playlist_id = *pid;
                        } else if (auto pid = watch_target_id(*watch, "playlistId")) {
                            card.playlist_id = *pid;
                            card.id = *pid;
                            card.kind = "playlist";
                        }
                    }
                    if (card.kind.empty()) {
                        if (const auto* b = jfind(*r, "navigationEndpoint.browseEndpoint.browseId")) {
                            if (b->is_string()) {
                                card.id = b->get<std::string>();
                                const std::string& s = card.id;
                                if (s.rfind("MPRE", 0) == 0) card.kind = "album";
                                else if (s.rfind("UC", 0) == 0) card.kind = "artist";
                                else if (s.rfind("VL", 0) == 0) { card.kind = "playlist"; card.playlist_id = s.substr(2); }
                                else if (s.rfind("MPSP", 0) == 0) card.kind = "podcast";
                                else card.kind = "album";
                            }
                        }
                    }
                    if (!card.id.empty() || !card.title.empty()) cards.push_back(std::move(card));
                } else if (const nlohmann::json* lr = jfind(item, "musicResponsiveListItemRenderer")) {
                    // YouTube Music "Quick picks" shelf uses musicResponsiveListItemRenderer rows!
                    if (auto tr = list_item(*lr); tr.has_value() && !tr->video_id.empty()) {
                        Card card;
                        card.id = tr->video_id;
                        card.title = tr->title;
                        card.subtitle = tr->artists.empty() ? "YouTube Music" : tr->artists[0].first;
                        card.kind = "song";
                        card.thumbnail_url = tr->thumbnail_url;
                        cards.push_back(std::move(card));
                    }
                }
            }
        }
    }
    return cards;
}

SearchPage search_page(const nlohmann::json& v) {
    SearchPage page;
    // First page: tabs > sectionList > musicShelfRenderer...
    const nlohmann::json* shelf = nullptr;
    if (const auto* tabs = jfind(v, "contents.tabbedSearchResultsRenderer.tabs")) {
        for (const auto& tab : *tabs) {
            if (const auto* s = jfind(tab, "tabRenderer.content.sectionListRenderer."
                                           "contents[0].musicShelfRenderer")) {
                shelf = s;
                break;
            }
        }
    }
    // ...a continuation page: musicShelfContinuation instead.
    if (!shelf) {
        shelf = jfind(v, "continuationContents.musicShelfContinuation");
    }
    if (!shelf) return page;
    if (const auto* contents = jfind(*shelf, "contents")) {
        for (const auto& item : *contents) {
            if (const auto* r = jfind(item, "musicResponsiveListItemRenderer")) {
                if (auto t = list_item(*r)) page.tracks.push_back(*t);
            }
        }
    }
    page.continuation = continuation(*shelf);
    return page;
}

Album album_page(const nlohmann::json& v, const std::string& browse_id) {
    Album album;
    album.browse_id = browse_id;
    // Album pages are two-column: the header in tabs[0], the tracks in
    // secondaryContents (as ytm-rs's parse_album reads them).
    const nlohmann::json* two = jfind(v, "contents.twoColumnBrowseResultsRenderer");
    if (!two) return album;
    const nlohmann::json* header =
        jfind(*two, "tabs[0].tabRenderer.content.sectionListRenderer.contents[0]."
                    "musicResponsiveHeaderRenderer");
    if (!header)
        header = jfind(*two, "tabs[0].tabRenderer.content.sectionListRenderer.contents[0]."
                             "musicEditablePlaylistDetailHeaderRenderer.header."
                             "musicResponsiveHeaderRenderer");
    if (header) {
        album.title = text(jfind(*header, "title"));
        // The strapline carries the album's artists (linked).
        if (const auto* strap = jfind(*header, "straplineTextOne.runs")) {
            for (const auto& run : *strap) {
                std::string t = run.value("text", std::string());
                if (t.empty() || t == " • ") continue;
                std::optional<std::string> id;
                if (const auto* b =
                        jfind(run, "navigationEndpoint.browseEndpoint.browseId")) {
                    if (b->is_string()) id = b->get<std::string>();
                }
                album.artists.emplace_back(t, id);
            }
        }
    }
    if (const auto* sections =
            jfind(*two, "secondaryContents.sectionListRenderer.contents")) {
        for (const auto& section : *sections) {
            const nlohmann::json* items =
                jfind(section, "musicShelfRenderer.contents");
            if (!items) continue;
            for (const auto& item : *items) {
                if (const auto* r = jfind(item, "musicResponsiveListItemRenderer")) {
                    if (auto t = list_item(*r)) {
                        // A row without artists takes the album's (the header said them).
                        if (t->artists.empty()) t->artists = album.artists;
                        if (!t->album_id) t->album_id = browse_id;
                        if (t->album_title.empty()) t->album_title = album.title;
                        album.tracks.push_back(*t);
                    }
                }
            }
            if (!album.continuation) {
                if (const auto* sh = jfind(section, "musicShelfRenderer")) {
                    album.continuation = continuation(*sh);
                }
            }
        }
    }
    return album;
}

std::optional<Stream> pick_audio(const nlohmann::json& player_resp, bool aac_only) {
    const nlohmann::json* formats =
        jfind(player_resp, "streamingData.adaptiveFormats");
    if (!formats || !formats->is_array()) return std::nullopt;

    // Opus in WebM (251) when wanted; AAC-LC in MP4 (140), HE-AAC (139) after.
    const std::vector<uint32_t> preference =
        aac_only ? std::vector<uint32_t>{140, 139} : std::vector<uint32_t>{251, 140, 139};

    for (uint32_t itag : preference) {
        // A dubbed video lists one format per language; the original track's
        // xtags carry acont=original (base64 protobuf), else the default one.
        const nlohmann::json* chosen = nullptr;
        for (const auto& f : *formats) {
            if (f.value("itag", 0) != static_cast<int64_t>(itag)) continue;
            if (!chosen) chosen = &f;
            if (f.value("audioTrack/audioIsDefault", false)) chosen = &f;
            const std::string xtags = f.value("xtags", std::string());
            if (xtags.find("Y29udG9udBpPcmlnaW5hbA") != std::string::npos ||
                xtags.find("EghvcmlnaW5hbA") != std::string::npos) {
                // Cheap marker: 'acont' + 'original' protobuf fragment, base64.
                chosen = &f;
                break;
            }
        }
        if (!chosen) continue;

        Stream s;
        if (const auto* url = jfind(*chosen, "url")) {
            if (!url->is_string()) continue;
            s.url = url->get<std::string>();
        } else {
            continue;  // This client ciphered its URLs; try the next itag.
        }
        if (const auto* len = jfind(*chosen, "contentLength")) {
            if (len->is_string()) {
                try {
                    s.size = std::stoull(len->get<std::string>());
                } catch (...) {
                }
            }
        }
        if (const auto* ms = jfind(*chosen, "approxDurationMs")) {
            if (ms->is_string()) {
                try {
                    s.duration_ms = std::stoull(ms->get<std::string>());
                } catch (...) {
                }
            }
        }
        if (const auto* db = jfind(*chosen, "loudnessDb")) {
            if (db->is_number()) s.loudness_db = static_cast<float>(db->get<double>());
        } else if (const auto* db2 =
                       jfind(player_resp, "playerConfig.audioConfig.perceptualLoudnessDb")) {
            if (db2->is_number()) s.loudness_db = static_cast<float>(db2->get<double>());
        }
        if (const auto* br = jfind(*chosen, "averageBitrate")) {
            if (br->is_number_unsigned()) s.bitrate_bps = br->get<uint64_t>();
        } else if (const auto* br2 = jfind(*chosen, "bitrate")) {
            if (br2->is_number_unsigned()) s.bitrate_bps = br2->get<uint64_t>();
        }
        s.opus = (itag == 251);
        s.itag = itag;
        if (const auto* hls = jfind(player_resp, "streamingData.hlsManifestUrl")) {
            if (hls->is_string()) s.hls_manifest_url = hls->get<std::string>();
        }
        return s;
    }
    return std::nullopt;
}

}  // namespace parse
}  // namespace ytmcpp
