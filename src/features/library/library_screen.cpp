#include "library_screen.hpp"

#include "../../shared_components/track_row.hpp"
#include "../../state/player_provider.hpp"

#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace aeri {

using namespace pixelzero;

namespace {

constexpr Color kSpotifyGreen = Color::from_rgb(0x1ED760);

struct LibraryItem {
    std::string id;
    std::string title;
    std::string subtitle;
    std::string artwork_url;
    Color fallback_a;
    Color fallback_b;
    IconData fallback_icon;
    bool is_circle = false;
    bool pinned = false;
    size_t count = 0;
    std::function<void()> on_tap;
    std::function<void()> on_play;
};

Widget build_library_list_row(const LibraryItem& item) {
    float r = item.is_circle ? 28.0f : 8.0f;
    Widget row = GestureDetector(
        GestureCallbacks{.on_tap = item.on_tap},
        Container({
            .padding = EdgeInsets::symmetric(10.0f, 8.0f),
            .corner_radius = 10.0f,
            .color = Color{255, 255, 255, 8},
            .children = {
                Row({
                    .gap = 12.0f,
                    .cross_axis = CrossAxisAlignment::Center,
                    .children = {
                        CachedNetworkImage({
                            .url = item.artwork_url,
                            .width = 56.0f,
                            .height = 56.0f,
                            .corner_radius = r,
                            .fallback_start = item.fallback_a,
                            .fallback_end = item.fallback_b,
                            .fallback_icon = item.fallback_icon
                        }),
                        Expanded({
                            .flex = 1.0f,
                            .children = {
                                Column({
                                    .gap = 3.0f,
                                    .cross_axis = CrossAxisAlignment::Stretch,
                                    .children = {
                                        Text(item.title, {
                                            .font_size = 15.5f,
                                            .weight = FontWeight::SemiBold,
                                            .color = Color::from_rgb(0xFFFFFF),
                                            .overflow = TextOverflow::Ellipsis,
                                            .max_lines = 1
                                        }),
                                        Text(item.subtitle, {
                                            .font_size = 12.5f,
                                            .color = item.pinned ? kSpotifyGreen : Color::from_rgb(0xA7A7AE),
                                            .overflow = TextOverflow::Ellipsis,
                                            .max_lines = 1
                                        })
                                    }
                                })
                            }
                        }),
                        item.on_play
                            ? IconButton({
                                  .icon = Icons.play,
                                  .width = 34.0f,
                                  .height = 34.0f,
                                  .color = Color{255, 255, 255, 16},
                                  .text_color = Color::from_rgb(0xFFFFFF),
                                  .on_tap = item.on_play
                              })
                            : Icon(Icons.chevron_right, {.size = 16.0f, .color = Color::from_rgb(0x6E6E73)})
                    }
                })
            }
        })
    );
    row.jelly_press = true;
    return row;
}

Widget build_library_grid_card(const LibraryItem& item, float card_art_sz) {
    float r = item.is_circle ? (card_art_sz * 0.5f) : 10.0f;
    Widget card = GestureDetector(
        GestureCallbacks{.on_tap = item.on_tap},
        Container({
            .padding = EdgeInsets::all(8.0f),
            .corner_radius = 12.0f,
            .color = Color::from_rgb(0x1A1A1E),
            .children = {
                Column({
                    .gap = 8.0f,
                    .cross_axis = CrossAxisAlignment::Stretch,
                    .children = {
                        Center(CachedNetworkImage({
                            .url = item.artwork_url,
                            .width = card_art_sz,
                            .height = card_art_sz,
                            .corner_radius = r,
                            .fallback_start = item.fallback_a,
                            .fallback_end = item.fallback_b,
                            .fallback_icon = item.fallback_icon
                        })),
                        Column({
                            .gap = 2.0f,
                            .cross_axis = CrossAxisAlignment::Stretch,
                            .children = {
                                Text(item.title, {
                                    .font_size = 14.0f,
                                    .weight = FontWeight::SemiBold,
                                    .color = Color::from_rgb(0xFFFFFF),
                                    .overflow = TextOverflow::Ellipsis,
                                    .max_lines = 1
                                }),
                                Text(item.subtitle, {
                                    .font_size = 12.0f,
                                    .color = item.pinned ? kSpotifyGreen : Color::from_rgb(0xA7A7AE),
                                    .overflow = TextOverflow::Ellipsis,
                                    .max_lines = 1
                                })
                            }
                        })
                    }
                })
            }
        })
    );
    card.jelly_press = true;
    return card;
}

} // namespace

Widget build_library_screen() {
    auto& player = Provider<PlayerProvider>::of();
    const auto playlists = player.playlists();
    const auto liked = player.liked_tracks();
    const auto downloaded = player.downloaded_tracks();
    const auto dl_bytes = player.downloaded_bytes();
    const auto live_tracks = player.live_tracks();
    const bool landscape = MediaQuery::is_landscape();

    // Persistent Library UI State: filter (0=All, 1=Playlists, 2=Liked, 3=Downloaded, 4=Artists), sort (0=Recents, 1=A-Z, 2=Most Songs), grid_mode
    static int g_lib_filter = 0;
    static int g_lib_sort = 0;
    static bool g_lib_grid = false;

    std::vector<LibraryItem> items;

    // 1. Pinned Liked Songs (shows inline in All / Playlists / Liked!)
    if (g_lib_filter == 0 || g_lib_filter == 1 || g_lib_filter == 2) {
        items.push_back(LibraryItem{
            .id = "__liked__",
            .title = "Liked Songs",
            .subtitle = "Playlist • " + std::to_string(liked.size()) + (liked.size() == 1 ? " song" : " songs"),
            .artwork_url = "",
            .fallback_a = Color::from_rgb(0x4C24D6),
            .fallback_b = Color::from_rgb(0x8E7CFF),
            .fallback_icon = Icons.heart,
            .pinned = true,
            .count = liked.size(),
            .on_tap = []() { Navigator::push("/playlist", std::string("__liked__")); },
            .on_play = [liked]() {
                if (!liked.empty()) Provider<PlayerProvider>::of().play_queue(liked, 0);
                else showToast("Like songs to build your collection", Icons.heart, Color::from_rgb(0x8E7CFF));
            }
        });
    }

    // 2. Pinned Downloaded (Offline Media)
    if (g_lib_filter == 0 || g_lib_filter == 3) {
        std::string dl_sub = std::to_string(downloaded.size()) + " songs";
        if (dl_bytes > 0) dl_sub += " • " + PlayerProvider::format_bytes(dl_bytes);
        items.push_back(LibraryItem{
            .id = "__downloaded__",
            .title = "Downloaded",
            .subtitle = "Offline • " + dl_sub,
            .artwork_url = downloaded.empty() ? "" : downloaded[0].artwork_url,
            .fallback_a = Color::from_rgb(0x0F6E3B),
            .fallback_b = Color::from_rgb(0x1ED760),
            .fallback_icon = Icons.download,
            .pinned = true,
            .count = downloaded.size(),
            .on_tap = []() { Navigator::push("/playlist", std::string("__downloaded__")); },
            .on_play = [downloaded]() {
                if (!downloaded.empty()) Provider<PlayerProvider>::of().play_queue(downloaded, 0);
                else showToast("Play any song to cache it offline", Icons.download, kSpotifyGreen);
            }
        });
    }

    // 3. ALL User Playlists DIRECTLY INLINE (no separate modal needed!)
    if (g_lib_filter == 0 || g_lib_filter == 1) {
        std::vector<UserPlaylist> sorted_pls = playlists;
        auto lower = [](std::string s) {
            for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        };
        if (g_lib_sort == 1) {
            std::sort(sorted_pls.begin(), sorted_pls.end(), [&](const UserPlaylist& a, const UserPlaylist& b) {
                return lower(a.name) < lower(b.name);
            });
        } else if (g_lib_sort == 2) {
            std::sort(sorted_pls.begin(), sorted_pls.end(), [](const UserPlaylist& a, const UserPlaylist& b) {
                return a.tracks.size() > b.tracks.size();
            });
        }
        for (const auto& pl : sorted_pls) {
            std::string art = pl.tracks.empty() ? "" : pl.tracks[0].artwork_url;
            Color ca = pl.tracks.empty() ? Color::from_rgb(0x2A2A32) : pl.tracks[0].accent_a;
            Color cb = pl.tracks.empty() ? Color::from_rgb(0x141418) : pl.tracks[0].accent_b;
            items.push_back(LibraryItem{
                .id = pl.id,
                .title = pl.name,
                .subtitle = "Playlist • " + std::to_string(pl.tracks.size()) + (pl.tracks.size() == 1 ? " song" : " songs"),
                .artwork_url = art,
                .fallback_a = ca,
                .fallback_b = cb,
                .fallback_icon = Icons.list_music,
                .count = pl.tracks.size(),
                .on_tap = [pid = pl.id]() { Navigator::push("/playlist", pid); },
                .on_play = [tracks = pl.tracks, pid = pl.id]() {
                    if (!tracks.empty()) Provider<PlayerProvider>::of().play_queue(tracks, 0);
                    else Navigator::push("/playlist", pid);
                }
            });
        }
    }

    // 4. Artists inline (Followed Artists pinned first, then discovered artists!)
    if (g_lib_filter == 0 || g_lib_filter == 4) {
        std::unordered_set<std::string> seen;
        for (const auto& fa : player.followed_artists()) {
            if (fa.name.empty() || !seen.insert(fa.name).second) continue;
            items.push_back(LibraryItem{
                .id = "art_" + fa.name,
                .title = fa.name,
                .subtitle = "Following • Artist",
                .artwork_url = fa.avatar_url,
                .fallback_a = Color::from_rgb(0x1ED760),
                .fallback_b = Color::from_rgb(0x0E4A24),
                .fallback_icon = Icons.user,
                .is_circle = true,
                .pinned = true,
                .on_tap = [art = fa.name]() { Navigator::push("/artist", art); },
                .on_play = nullptr
            });
        }
        for (const auto& t : live_tracks) {
            if (t.artist.empty() || !seen.insert(t.artist).second) continue;
            items.push_back(LibraryItem{
                .id = "art_" + t.artist,
                .title = t.artist,
                .subtitle = "Artist",
                .artwork_url = t.artwork_url,
                .fallback_a = t.accent_a,
                .fallback_b = t.accent_b,
                .fallback_icon = Icons.user,
                .is_circle = true,
                .on_tap = [art = t.artist]() { Navigator::push("/artist", art); },
                .on_play = nullptr
            });
            if (seen.size() >= (g_lib_filter == 4 ? 20u : 6u)) break;
        }
    }

    // Build filter pills
    auto make_chip = [](const std::string& label, int idx) {
        bool active = (g_lib_filter == idx);
        Widget chip = GestureDetector(
            GestureCallbacks{.on_tap = [idx]() {
                g_lib_filter = idx;
                Provider<PlayerProvider>::of().notify_listeners();
            }},
            Container({
                .height = 32.0f,
                .padding = EdgeInsets::symmetric(14.0f, 0.0f),
                .corner_radius = 16.0f,
                .color = active ? kSpotifyGreen : Color::from_rgb(0x242428),
                .children = {
                    Center(Text(label, {
                        .font_size = 13.0f,
                        .weight = active ? FontWeight::Bold : FontWeight::Medium,
                        .color = active ? Color::from_rgb(0x000000) : Color::from_rgb(0xFFFFFF)
                    }))
                }
            })
        );
        chip.jelly_press = true;
        return chip;
    };

    const char* sort_labels[] = {"Recents", "Alphabetical", "Most Songs"};
    std::vector<Widget> body_children;

    // Header: Clean "Your Library" + Search + Create (+) (Avatar belongs on Home only!)
    body_children.push_back(Padding({
        .padding = EdgeInsets::symmetric(12.0f, 0.0f),
        .children = {
            Row({
                .gap = 10.0f,
                .cross_axis = CrossAxisAlignment::Center,
                .children = {
                    Text("Your Library", {.font_size = 26.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                    Spacer(),
                    IconButton({
                        .icon = Icons.search,
                        .width = 36.0f, .height = 36.0f,
                        .color = Color{255, 255, 255, 14},
                        .text_color = Color::from_rgb(0xFFFFFF),
                        .on_tap = []() { Provider<PlayerProvider>::of().set_active_tab(1); }
                    }),
                    IconButton({
                        .icon = Icons.plus,
                        .width = 36.0f, .height = 36.0f,
                        .color = kSpotifyGreen,
                        .text_color = Color::from_rgb(0x000000),
                        .on_tap = []() { open_create_playlist_sheet(); }
                    })
                }
            })
        }
    }));

    // Filter Chips Row (horizontal scrollable)
    body_children.push_back(ScrollView({
        .key = "lib_filter_chips",
        .gap = 8.0f,
        .horizontal = true,
        .padding = EdgeInsets::symmetric(12.0f, 0.0f),
        .children = {
            make_chip("All", 0),
            make_chip("Playlists", 1),
            make_chip("Liked", 2),
            make_chip("Downloaded", 3),
            make_chip("Artists", 4)
        }
    }));

    // Sort & Grid/List View Toggle Bar
    body_children.push_back(Padding({
        .padding = EdgeInsets::symmetric(12.0f, 0.0f),
        .children = {
            Row({
                .cross_axis = CrossAxisAlignment::Center,
                .children = {
                    GestureDetector(
                        GestureCallbacks{.on_tap = []() {
                            g_lib_sort = (g_lib_sort + 1) % 3;
                            Provider<PlayerProvider>::of().notify_listeners();
                        }},
                        Row({
                            .gap = 6.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                Icon(Icons.arrow_down, {.size = 15.0f, .color = Color::from_rgb(0xD1D1D6)}),
                                Text(sort_labels[g_lib_sort], {.font_size = 13.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xD1D1D6)})
                            }
                        })
                    ),
                    Spacer(),
                    IconButton({
                        .key = "lib_view_mode_toggle",
                        .icon = g_lib_grid ? Icons.menu : Icons.copy,
                        .width = 34.0f, .height = 34.0f,
                        .color = Color{255, 255, 255, 14},
                        .text_color = Color::from_rgb(0xFFFFFF),
                        .on_tap = []() {
                            g_lib_grid = !g_lib_grid;
                            Provider<PlayerProvider>::of().notify_listeners();
                        }
                    })
                }
            })
        }
    }));

    // Inline Media Items (Grid Mode OR List Mode!)
    if (g_lib_grid) {
        const size_t cols = landscape ? 4 : 2;
        const float avail_w = MediaQuery::width() - (landscape ? 78.0f : 0.0f) - 24.0f;
        const float art_sz = std::clamp((avail_w - static_cast<float>(cols - 1) * 10.0f) / static_cast<float>(cols) - 18.0f, 96.0f, 168.0f);

        std::vector<Widget> grid_rows;
        for (size_t i = 0; i < items.size(); i += cols) {
            std::vector<Widget> row_cells;
            for (size_t c = 0; c < cols; ++c) {
                if (i + c < items.size()) {
                    row_cells.push_back(Expanded({.flex = 1.0f, .children = {build_library_grid_card(items[i + c], art_sz)}}));
                } else {
                    row_cells.push_back(Expanded({.flex = 1.0f, .children = {SizedBox({.height = 1.0f})}}));
                }
            }
            grid_rows.push_back(Row({.gap = 10.0f, .children = std::move(row_cells)}));
        }
        body_children.push_back(Padding({
            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
            .children = {Column({.gap = 10.0f, .cross_axis = CrossAxisAlignment::Stretch, .children = std::move(grid_rows)})}
        }));
    } else {
        std::vector<Widget> list_rows;
        for (const auto& item : items) {
            list_rows.push_back(build_library_list_row(item));
        }
        body_children.push_back(Padding({
            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
            .children = {Column({.gap = 8.0f, .cross_axis = CrossAxisAlignment::Stretch, .children = std::move(list_rows)})}
        }));
    }

    // Inline "+ Create New Playlist" CTA row (always 1 tap away!)
    {
        Widget add_pl = GestureDetector(
            GestureCallbacks{.on_tap = []() { open_create_playlist_sheet(); }},
            Container({
                .padding = EdgeInsets::symmetric(12.0f, 12.0f),
                .corner_radius = 12.0f,
                .border_width = 0.8f,
                .color = Color{255, 255, 255, 8},
                .border_color = Color{255, 255, 255, 24},
                .children = {
                    Row({
                        .gap = 12.0f,
                        .cross_axis = CrossAxisAlignment::Center,
                        .children = {
                            Container({
                                .width = 48.0f, .height = 48.0f, .corner_radius = 8.0f,
                                .color = Color{255, 255, 255, 16},
                                .children = {Center(Icon(Icons.plus, {.size = 24.0f, .color = kSpotifyGreen}))}
                            }),
                            Expanded({
                                .flex = 1.0f,
                                .children = {
                                    Column({
                                        .gap = 2.0f,
                                        .children = {
                                            Text("Create new playlist", {.font_size = 15.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF)}),
                                            Text("Organize songs, multi-select, move & mix", {.font_size = 12.5f, .color = Color::from_rgb(0xA7A7AE)})
                                        }
                                    })
                                }
                            })
                        }
                    })
                }
            })
        );
        add_pl.jelly_press = true;
        body_children.push_back(Padding({
            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
            .children = {std::move(add_pl)}
        }));
    }

    // Recently Added / All Songs section inline below
    if (g_lib_filter == 0 && !live_tracks.empty()) {
        std::vector<Widget> song_rows;
        size_t n = std::min<size_t>(10, live_tracks.size());
        for (size_t i = 0; i < n; ++i) {
            song_rows.push_back(build_track_row(live_tracks[i], i + 1 < n));
        }
        body_children.push_back(Padding({
            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
            .children = {
                Column({
                    .gap = 10.0f,
                    .cross_axis = CrossAxisAlignment::Stretch,
                    .children = {
                        Text("Quick Add from Your Feed", {.font_size = 18.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                        Container({
                            .corner_radius = 14.0f,
                            .color = Color::from_rgb(0x18181B),
                            .children = {Column({.cross_axis = CrossAxisAlignment::Stretch, .children = std::move(song_rows)})}
                        })
                    }
                })
            }
        }));
    }

    return SafeArea(ScrollView({
        .key = "spotify_library_scroll",
        .gap = 14.0f,
        .padding = EdgeInsets{.left = 0.0f, .top = 10.0f, .right = 0.0f, .bottom = 148.0f},
        .children = std::move(body_children)
    }), true, false);
}

} // namespace aeri
