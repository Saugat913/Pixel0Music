#include "artist_screen.hpp"

#include "../../model/ytm_api.hpp"
#include "../../shared_components/album_card.hpp"
#include "../../shared_components/track_row.hpp"
#include "../../state/player_provider.hpp"

#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace aeri {

using namespace pixelzero;

namespace {

std::mutex g_artist_cache_mu;
std::unordered_map<std::string, std::vector<Track>> g_artist_songs_cache;
std::unordered_set<std::string> g_artist_fetching;

struct ArtistSelectState {
    std::string artist_name{};
    bool multi_select = false;
    std::unordered_set<std::string> selected_ids{};
};

ArtistSelectState& artist_sel(const std::string& name) {
    static ArtistSelectState s{};
    if (s.artist_name != name) {
        s.artist_name = name;
        s.multi_select = false;
        s.selected_ids.clear();
    }
    return s;
}

void ensure_artist_tracks_fetched(const std::string& artist_name) {
    if (artist_name.empty()) return;
    {
        std::lock_guard<std::mutex> lk(g_artist_cache_mu);
        if (g_artist_songs_cache.count(artist_name) || g_artist_fetching.count(artist_name)) {
            return;
        }
        g_artist_fetching.insert(artist_name);
    }
    YtmApi::search_async(artist_name, [artist_name](std::vector<Track> fetched) {
        {
            std::lock_guard<std::mutex> lk(g_artist_cache_mu);
            g_artist_fetching.erase(artist_name);
            if (g_artist_songs_cache.size() >= 24 && !g_artist_songs_cache.count(artist_name)) {
                g_artist_songs_cache.erase(g_artist_songs_cache.begin());
            }
            g_artist_songs_cache[artist_name] = fetched;
        }
        for (size_t i = 0; i < std::min<size_t>(10, fetched.size()); ++i) {
            if (!fetched[i].artwork_url.empty()) {
                CacheManager::instance().get_or_fetch(fetched[i].artwork_url);
            }
        }
        Provider<PlayerProvider>::of().notify_listeners();
    });
}

} // namespace

Widget build_artist_screen(const std::string& artist_name) {
    ensure_artist_tracks_fetched(artist_name);

    auto& player = Provider<PlayerProvider>::of();
    std::vector<Track> merged_pool = player.live_tracks();
    bool is_loading = false;
    {
        std::lock_guard<std::mutex> lk(g_artist_cache_mu);
        is_loading = g_artist_fetching.count(artist_name) > 0;
        if (auto it = g_artist_songs_cache.find(artist_name); it != g_artist_songs_cache.end()) {
            std::unordered_set<std::string> seen;
            for (const auto& t : merged_pool) seen.insert(t.id);
            for (const auto& t : it->second) {
                if (!t.id.empty() && !seen.count(t.id)) {
                    merged_pool.push_back(t);
                    seen.insert(t.id);
                }
            }
        }
    }

    // Build artist profile: prefer fetched YTM tracks for this artist + local matches
    ArtistProfile artist = YtmApi::fetch_artist(artist_name, merged_pool);
    {
        std::lock_guard<std::mutex> lk(g_artist_cache_mu);
        if (auto it = g_artist_songs_cache.find(artist_name); it != g_artist_songs_cache.end() && !it->second.empty()) {
            std::vector<Track> combined;
            std::unordered_set<std::string> seen;
            for (const auto& t : artist.top_songs) {
                if (!t.id.empty() && !seen.count(t.id)) {
                    combined.push_back(t);
                    seen.insert(t.id);
                }
            }
            for (const auto& t : it->second) {
                if (!t.id.empty() && !seen.count(t.id)) {
                    combined.push_back(t);
                    seen.insert(t.id);
                }
            }
            artist.top_songs = std::move(combined);
            if (artist.banner_url.empty() && !artist.top_songs.empty()) {
                artist.banner_url = artist.top_songs[0].artwork_url;
                artist.accent_a = artist.top_songs[0].accent_a;
                artist.accent_b = artist.top_songs[0].accent_b;
            }
            artist.albums.clear();
            std::unordered_set<std::string> seen_albums;
            for (const auto& t : artist.top_songs) {
                std::string alb_key = t.album.empty() ? t.title : t.album;
                if (seen_albums.count(alb_key)) continue;
                seen_albums.insert(alb_key);
                artist.albums.push_back(AlbumItem{t.id, alb_key, t.artist, "Album", t.artwork_url, "", t.accent_a, t.accent_b});
                if (artist.albums.size() >= 10) break;
            }
        }
    }

    auto [art_top, art_bot] = CacheManager::instance().get_gradient_for_url(artist.banner_url, artist.accent_a, artist.accent_b);

    auto& sel = artist_sel(artist.name);
    std::vector<Widget> song_rows;
    size_t max_songs = std::min<size_t>(16, artist.top_songs.size());
    auto shared_songs = std::make_shared<const std::vector<Track>>(artist.top_songs);
    for (size_t i = 0; i < max_songs; ++i) {
        if (!sel.multi_select) {
            song_rows.push_back(build_track_row(artist.top_songs[i], i + 1 < max_songs));
        } else {
            const auto& t = artist.top_songs[i];
            const bool is_sel = sel.selected_ids.count(t.id) > 0;
            Widget row_w = GestureDetector(
                GestureCallbacks{.on_tap = [aname = artist.name, tid = t.id]() {
                    auto& s = artist_sel(aname);
                    if (s.selected_ids.count(tid)) s.selected_ids.erase(tid);
                    else s.selected_ids.insert(tid);
                    Provider<PlayerProvider>::of().notify_listeners();
                }},
                Container({
                    .padding = EdgeInsets::symmetric(12.0f, 9.0f),
                    .corner_radius = 12.0f,
                    .color = is_sel ? Color::from_rgb(0x1ED760).with_alpha(26) : Color{0, 0, 0, 0},
                    .children = {
                        Row({
                            .gap = 10.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                Container({
                                    .width = 24.0f, .height = 24.0f, .corner_radius = 12.0f,
                                    .border_width = is_sel ? 0.0f : 1.5f,
                                    .color = is_sel ? Color::from_rgb(0x1ED760) : Color{0, 0, 0, 0},
                                    .border_color = Color{255, 255, 255, 110},
                                    .children = {is_sel ? Center(Icon(Icons.check, {.size = 14.0f, .color = Color::from_rgb(0x000000)})) : SizedBox({.width = 1.0f})}
                                }),
                                CachedNetworkImage({
                                    .url = t.artwork_url, .width = 46.0f, .height = 46.0f, .corner_radius = 6.0f,
                                    .fallback_start = t.accent_a, .fallback_end = t.accent_b, .fallback_icon = Icons.music
                                }),
                                Expanded({
                                    .flex = 1.0f,
                                    .children = {
                                        Column({
                                            .gap = 2.0f,
                                            .cross_axis = CrossAxisAlignment::Stretch,
                                            .children = {
                                                Text(t.title, {.font_size = 14.5f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                                Text(t.artist, {.font_size = 12.0f, .color = Color::from_rgb(0xA7A7AE), .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                            }
                                        })
                                    }
                                })
                            }
                        })
                    }
                })
            );
            row_w.jelly_press = true;
            song_rows.push_back(std::move(row_w));
        }
    }
    if (is_loading && max_songs <= 2) {
        song_rows.push_back(Padding({
            .padding = EdgeInsets::all(14.0f),
            .children = {Text("Loading more songs from YouTube Music...", {.font_size = 13.5f, .color = Color::from_rgb(0x8E8E93)})}
        }));
    }

    // Build selected tracks vector when in multi-select mode
    std::vector<Track> selected_tracks;
    if (sel.multi_select) {
        for (size_t i = 0; i < max_songs; ++i) {
            if (sel.selected_ids.count(artist.top_songs[i].id)) {
                selected_tracks.push_back(artist.top_songs[i]);
            }
        }
    }

    std::vector<Widget> bulk_bar_kids;
    if (sel.multi_select) {
        auto make_pill = [](IconData ic, std::string lbl, Color bg, Color fg, std::function<void()> cb) {
            Widget b = GestureDetector(
                GestureCallbacks{.on_tap = std::move(cb)},
                Container({
                    .padding = EdgeInsets::symmetric(12.0f, 8.0f),
                    .corner_radius = 18.0f,
                    .color = bg,
                    .children = {
                        Row({
                            .gap = 6.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                Icon(ic, {.size = 15.0f, .color = fg}),
                                Text(std::move(lbl), {.font_size = 13.0f, .weight = FontWeight::SemiBold, .color = fg})
                            }
                        })
                    }
                })
            );
            b.jelly_press = true;
            return b;
        };
        const bool all_sel = (max_songs > 0 && sel.selected_ids.size() >= max_songs);
        bulk_bar_kids.push_back(make_pill(
            Icons.check_circle, all_sel ? "Clear" : "Select All",
            Color{255, 255, 255, 22}, Color::from_rgb(0xFFFFFF),
            [aname = artist.name, shared_songs, max_songs, all_sel]() {
                auto& s = artist_sel(aname);
                s.selected_ids.clear();
                if (!all_sel && shared_songs) {
                    for (size_t i = 0; i < std::min(max_songs, shared_songs->size()); ++i) {
                        s.selected_ids.insert((*shared_songs)[i].id);
                    }
                }
                Provider<PlayerProvider>::of().notify_listeners();
            }));
        if (!selected_tracks.empty()) {
            bulk_bar_kids.push_back(make_pill(
                Icons.plus, "Add to Playlist (" + std::to_string(selected_tracks.size()) + ")",
                Color::from_rgb(0x1ED760), Color::from_rgb(0x000000),
                [aname = artist.name, selected_tracks]() {
                    auto& s = artist_sel(aname);
                    s.multi_select = false;
                    s.selected_ids.clear();
                    open_select_playlist_sheet(selected_tracks);
                }));
            bulk_bar_kids.push_back(make_pill(
                Icons.list_music, "New Playlist",
                Color::from_rgb(0xBF5AF2), Color::from_rgb(0xFFFFFF),
                [aname = artist.name, selected_tracks]() {
                    auto& s = artist_sel(aname);
                    s.multi_select = false;
                    s.selected_ids.clear();
                    open_create_playlist_sheet(selected_tracks, aname + " Mix");
                }));
            bulk_bar_kids.push_back(make_pill(
                Icons.heart, "Save to Library",
                Color::from_rgb(0xFA2D48), Color::from_rgb(0xFFFFFF),
                [aname = artist.name, selected_tracks]() {
                    auto& p = Provider<PlayerProvider>::of();
                    for (const auto& t : selected_tracks) {
                        if (!p.is_liked(t.id)) p.toggle_like(t);
                    }
                    auto& s = artist_sel(aname);
                    s.multi_select = false;
                    s.selected_ids.clear();
                    showToast("Saved " + std::to_string(selected_tracks.size()) + " songs to Library", Icons.heart, Color::from_rgb(0x1ED760));
                }));
            bulk_bar_kids.push_back(make_pill(
                Icons.play, "Queue",
                Color{255, 255, 255, 22}, Color::from_rgb(0xFFFFFF),
                [aname = artist.name, selected_tracks]() {
                    auto& p = Provider<PlayerProvider>::of();
                    for (const auto& t : selected_tracks) p.add_to_queue(t);
                    auto& s = artist_sel(aname);
                    s.multi_select = false;
                    s.selected_ids.clear();
                    showToast("Queued " + std::to_string(selected_tracks.size()) + " songs", Icons.list_music, Color::from_rgb(0x1ED760));
                }));
        }
    }

    std::vector<Widget> album_cards;
    for (size_t i = 0; i < artist.albums.size(); ++i) {
        const auto& alb = artist.albums[i];
        album_cards.push_back(build_album_card(alb, [shared_songs, idx = std::min(i, artist.top_songs.size() > 0 ? artist.top_songs.size() - 1 : 0)]() {
            if (shared_songs && !shared_songs->empty()) Provider<PlayerProvider>::of().play_queue_shared(shared_songs, idx);
        }));
    }

    return ScrollView({
        .key = "aeri_artist_scroll_" + artist.name,
        .gap = 20.0f,
        .padding = EdgeInsets{.left = 0.0f, .top = 0.0f, .right = 0.0f, .bottom = 178.0f},
        .children = {
            // Apple Music Full-Bleed Artist Hero Banner (300ms EaseInOut Hero morph!)
            Container({
                .height = 310.0f,
                .children = {
                    Stack({
                        Hero("artist_hero_" + artist.name, CachedNetworkImage({
                            .url = artist.banner_url,
                            .width = std::max(320.0f, MediaQuery::width() - (MediaQuery::is_landscape() ? (76.0f + PlatformInsets::get().left) : 0.0f)),
                            .height = 310.0f,
                            .corner_radius = 0.0f,
                            .fallback_start = art_top,
                            .fallback_end = art_bot,
                            .fallback_icon = Icons.user
                        })),
                        // Bottom scrim for crisp white artist title & red Play FAB
                        Align({
                            .alignment = Alignment::BottomCenter,
                            .children = {
                                Container({
                                    .height = 120.0f,
                                    .padding = EdgeInsets{.left = 18.0f, .top = 24.0f, .right = 18.0f, .bottom = 18.0f},
                                    .color = Color{0, 0, 0, 0},
                                    .gradient_end = Color{0, 0, 0, 225},
                                    .gradient_angle_deg = 180.0f,
                                    .children = {
                                        Row({
                                            .cross_axis = CrossAxisAlignment::End,
                                            .children = {
                                                Expanded({
                                                    .flex = 1.0f,
                                                    .children = {
                                                        Column({
                                                            .gap = 2.0f,
                                                            .children = {
                                                                Text(artist.name, {.font_size = 34.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                                                Text(artist.stats, {.font_size = 12.5f, .weight = FontWeight::Medium, .color = Color{255, 255, 255, 195}, .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                                            }
                                                        })
                                                    }
                                                }),
                                                Button({
                                                    .label = player.is_artist_followed(artist.name) ? "Following" : "Follow",
                                                    .height = 36.0f,
                                                    .corner_radius = 18.0f,
                                                    .font_size = 13.0f,
                                                    .weight = FontWeight::Bold,
                                                    .color = player.is_artist_followed(artist.name) ? Color::from_rgb(0x1ED760) : Color{255, 255, 255, 24},
                                                    .text_color = player.is_artist_followed(artist.name) ? Color::from_rgb(0x000000) : Color::from_rgb(0xFFFFFF),
                                                    .on_tap = [aname = artist.name, aurl = artist.banner_url]() {
                                                        Provider<PlayerProvider>::of().toggle_follow_artist(aname, aurl);
                                                    }
                                                }),
                                                SizedBox({.width = 10.0f}),
                                                IconButton({
                                                    .icon = Icons.play,
                                                    .width = 48.0f,
                                                    .height = 48.0f,
                                                    .color = Color::from_rgb(0x1ED760),
                                                    .text_color = Color::from_rgb(0x000000),
                                                    .on_tap = [songs = artist.top_songs]() {
                                                        if (!songs.empty()) Provider<PlayerProvider>::of().play_queue(songs, 0);
                                                    }
                                                })
                                            }
                                        })
                                    }
                                })
                            }
                        })
                    })
                }
            }),

            // Top Songs >
            Padding({
                .padding = EdgeInsets::symmetric(16.0f, 0.0f),
                .children = {
                    Column({
                        .gap = 10.0f,
                        .cross_axis = CrossAxisAlignment::Stretch,
                        .children = {
                            Row({
                                .gap = 8.0f,
                                .cross_axis = CrossAxisAlignment::Center,
                                .children = {
                                    IosText::title2("Top Songs", Color::from_rgb(0xFFFFFF)),
                                    Spacer(),
                                    (!artist.top_songs.empty() && !sel.multi_select)
                                        ? Button({
                                              .label = "Save All",
                                              .icon = Icons.plus,
                                              .height = 32.0f,
                                              .corner_radius = 16.0f,
                                              .font_size = 12.5f,
                                              .weight = FontWeight::SemiBold,
                                              .color = Color{255, 255, 255, 18},
                                              .text_color = Color::from_rgb(0xFFFFFF),
                                              .on_tap = [shared_songs]() {
                                                  if (shared_songs && !shared_songs->empty()) {
                                                      open_select_playlist_sheet(*shared_songs);
                                                  }
                                              }
                                          })
                                        : SizedBox({.width = 0.0f}),
                                    !artist.top_songs.empty()
                                        ? Button({
                                              .label = sel.multi_select ? "Done" : "Select",
                                              .height = 32.0f,
                                              .corner_radius = 16.0f,
                                              .font_size = 12.5f,
                                              .weight = FontWeight::Bold,
                                              .color = sel.multi_select ? Color::from_rgb(0x1ED760) : Color{255, 255, 255, 18},
                                              .text_color = sel.multi_select ? Color::from_rgb(0x000000) : Color::from_rgb(0xFFFFFF),
                                              .on_tap = [aname = artist.name]() {
                                                  auto& s = artist_sel(aname);
                                                  s.multi_select = !s.multi_select;
                                                  if (!s.multi_select) s.selected_ids.clear();
                                                  Provider<PlayerProvider>::of().notify_listeners();
                                              }
                                          })
                                        : SizedBox({.width = 0.0f})
                                }
                            }),
                            sel.multi_select
                                ? ScrollView({
                                      .key = "artist_bulk_actions_" + artist.name,
                                      .gap = 8.0f,
                                      .horizontal = true,
                                      .children = std::move(bulk_bar_kids)
                                  })
                                : SizedBox({.height = 0.0f}),
                            Container({
                                .corner_radius = 20.0f,
                                .border_width = 0.75f,
                                .color = Color::from_rgb(0x161618),
                                .border_color = Color{255, 255, 255, 20},
                                .children = {Column({.cross_axis = CrossAxisAlignment::Stretch, .children = std::move(song_rows)})}
                            })
                        }
                    })
                }
            }),

            // Albums
            Column({
                .gap = 10.0f,
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    Padding({
                        .padding = EdgeInsets::symmetric(16.0f, 0.0f),
                        .children = {IosText::title2("Albums", Color::from_rgb(0xFFFFFF))}
                    }),
                    ScrollView({
                        .key = "artist_albums_carousel_" + artist.name,
                        .gap = 14.0f,
                        .horizontal = true,
                        .padding = EdgeInsets::symmetric(16.0f, 0.0f),
                        .children = std::move(album_cards)
                    })
                }
            })
        }
    });
}

} // namespace aeri
