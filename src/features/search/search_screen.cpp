#include "search_screen.hpp"

#include "../../model/ytm_api.hpp"
#include "../../shared_components/track_row.hpp"
#include "../../state/player_provider.hpp"

#include <mutex>

namespace aeri {

using namespace pixelzero;

namespace {

constexpr Color kSpotifyGreen = Color::from_rgb(0x1ED760);

struct LiveSearchExtras {
    std::mutex mu;
    std::string last_query;
    std::vector<YtmPublicPlaylist> playlists;
    std::vector<YtmChannelResult> channels;
    bool loading = false;
};

LiveSearchExtras& search_extras() {
    static LiveSearchExtras s{};
    return s;
}

void trigger_full_ytm_search(const std::string& q) {
    if (q.size() < 2) return;
    Provider<PlayerProvider>::of().search_live_api(q);
    auto& ex = search_extras();
    {
        std::lock_guard<std::mutex> lk(ex.mu);
        ex.last_query = q;
        ex.loading = true;
    }
    YtmApi::search_playlists_and_channels_async(q, [q](std::vector<YtmPublicPlaylist> pls, std::vector<YtmChannelResult> chs) {
        auto& e = search_extras();
        {
            std::lock_guard<std::mutex> lk(e.mu);
            if (e.last_query != q) return;
            e.playlists = std::move(pls);
            e.channels = std::move(chs);
            e.loading = false;
        }
        Provider<PlayerProvider>::of().notify_listeners();
    });
}

void open_ytm_public_playlist_sheet(const YtmPublicPlaylist& pl) {
    auto tracks_state = std::make_shared<std::vector<Track>>();
    auto loading_state = std::make_shared<bool>(true);

    YtmApi::fetch_ytm_playlist_async(pl.playlist_id, [tracks_state, loading_state](std::vector<Track> fetched) {
        *tracks_state = std::move(fetched);
        *loading_state = false;
        Provider<PlayerProvider>::of().notify_listeners();
    });

    showModalBottomSheet([pl, tracks_state, loading_state]() -> Widget {
        std::vector<Widget> kids;
        kids.push_back(Row({
            .gap = 12.0f,
            .cross_axis = CrossAxisAlignment::Center,
            .children = {
                CachedNetworkImage({
                    .url = pl.artwork_url, .width = 64.0f, .height = 64.0f, .corner_radius = 10.0f,
                    .fallback_start = Color::from_rgb(0x2E2E36), .fallback_end = Color::from_rgb(0x141418),
                    .fallback_icon = Icons.list_music
                }),
                Expanded({
                    .flex = 1.0f,
                    .children = {
                        Column({
                            .gap = 3.0f,
                            .cross_axis = CrossAxisAlignment::Stretch,
                            .children = {
                                Text(pl.title, {.font_size = 17.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 2}),
                                Text(pl.author.empty() ? "YouTube Music Playlist" : pl.author, {.font_size = 13.0f, .color = Color::from_rgb(0xA7A7AE), .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                            }
                        })
                    }
                })
            }
        }));

        if (*loading_state) {
            kids.push_back(Container({
                .padding = EdgeInsets::all(20.0f),
                .corner_radius = 14.0f,
                .color = Color{255, 255, 255, 10},
                .children = {Center(Text("Loading playlist tracks from YouTube Music...", {.font_size = 14.0f, .color = Color::from_rgb(0xAEAEB2)}))}
            }));
        } else if (tracks_state->empty()) {
            kids.push_back(Container({
                .padding = EdgeInsets::all(20.0f),
                .corner_radius = 14.0f,
                .color = Color{255, 255, 255, 10},
                .children = {Center(Text("No playable tracks found in this playlist.", {.font_size = 14.0f, .color = Color::from_rgb(0xAEAEB2)}))}
            }));
        } else {
            auto tracks = *tracks_state;
            kids.push_back(Row({
                .gap = 10.0f,
                .children = {
                    Expanded({
                        .flex = 1.0f,
                        .children = {
                            Button({
                                .label = "Play All (" + std::to_string(tracks.size()) + ")",
                                .icon = Icons.play,
                                .height = 44.0f, .corner_radius = 22.0f,
                                .font_size = 14.5f, .weight = FontWeight::Bold,
                                .color = kSpotifyGreen, .text_color = Color::from_rgb(0x000000),
                                .on_tap = [tracks]() {
                                    Provider<PlayerProvider>::of().play_queue(tracks, 0);
                                    Navigator::pop();
                                }
                            })
                        }
                    }),
                    Expanded({
                        .flex = 1.0f,
                        .children = {
                            Button({
                                .label = "Save to Library",
                                .icon = Icons.plus,
                                .height = 44.0f, .corner_radius = 22.0f,
                                .font_size = 14.5f, .weight = FontWeight::Bold,
                                .color = Color{255, 255, 255, 22}, .text_color = Color::from_rgb(0xFFFFFF),
                                .on_tap = [pl_title = pl.title, tracks]() {
                                    std::string pid = Provider<PlayerProvider>::of().create_playlist_with_tracks(pl_title, tracks);
                                    Navigator::pop();
                                    if (!pid.empty()) Navigator::push("/playlist", pid);
                                }
                            })
                        }
                    })
                }
            }));

            std::vector<Widget> rows;
            for (size_t i = 0; i < std::min<size_t>(25, tracks.size()); ++i) {
                rows.push_back(build_track_row(tracks[i], i + 1 < std::min<size_t>(25, tracks.size())));
            }
            kids.push_back(Container({
                .corner_radius = 14.0f,
                .color = Color{255, 255, 255, 10},
                .children = {Column({.cross_axis = CrossAxisAlignment::Stretch, .children = std::move(rows)})}
            }));
        }

        return DraggableScrollableSheet({
            .key = "ytm_public_playlist_" + pl.playlist_id,
            .title = "YouTube Music Playlist",
            .height_fraction = MediaQuery::is_landscape() ? 0.92f : 0.80f,
            .is_dark = true,
            .ambient_start = Color::from_rgb(0x222228),
            .ambient_end = Color::from_rgb(0x101014),
            .on_dismiss = []() { Navigator::pop(); },
            .children = std::move(kids)
        });
    });
}

} // namespace

Widget build_search_screen() {
    static std::string query = "";
    static std::string submitted_query = "";
    static int g_search_tab = 0; // 0=All, 1=Songs, 2=Playlists, 3=Channels & Artists
    auto& player = Provider<PlayerProvider>::of();
    const auto recent = player.recent_searches();
    static std::string cached_filter_q{};
    static uint64_t cached_pool_ver = UINT64_MAX;
    static size_t cached_pool_size = SIZE_MAX;
    static SearchResult cached_res{};
    const uint64_t cur_ver = player.search_pool_version();
    if (submitted_query != cached_filter_q || cur_ver != cached_pool_ver) {
        const auto pool = player.search_results();
        cached_filter_q = submitted_query;
        cached_pool_ver = cur_ver;
        cached_pool_size = pool.size();
        cached_res = YtmApi::filter_local(submitted_query, pool);
    }
    const auto& res = cached_res;
    (void)cached_pool_size;
    const bool landscape = MediaQuery::is_landscape();

    auto commit_search = [](const std::string& raw) {
        std::string q = raw;
        while (!q.empty() && q.front() == ' ') q.erase(q.begin());
        while (!q.empty() && q.back() == ' ') q.pop_back();
        query = q;
        submitted_query = q;
        SoftKeyboard::unfocus();
        if (q.size() >= 2) {
            trigger_full_ytm_search(q);
        }
        Provider<PlayerProvider>::of().notify_listeners();
    };

    std::vector<YtmPublicPlaylist> ytm_playlists;
    std::vector<YtmChannelResult> ytm_channels;
    bool extras_loading = false;
    {
        auto& ex = search_extras();
        std::lock_guard<std::mutex> lk(ex.mu);
        if (ex.last_query == submitted_query) {
            ytm_playlists = ex.playlists;
            ytm_channels = ex.channels;
            extras_loading = ex.loading;
        }
    }

    std::vector<Widget> children;

    // 1. Clean Search Header (Avatar belongs on Home only!)
    children.push_back(Padding({
        .padding = EdgeInsets::symmetric(12.0f, 0.0f),
        .children = {
            Row({
                .cross_axis = CrossAxisAlignment::Center,
                .children = {
                    Text("Search", {.font_size = 26.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                    Spacer()
                }
            })
        }
    }));

    // 2. Spotify Search Input Bar — strictly fires API ONLY on Enter/Done or Search button tap!
    std::vector<Widget> bar_kids;
    bar_kids.push_back(Expanded({
        .flex = 1.0f,
        .children = {
            TextField({
                .key = "aeri_search_input",
                .text = query,
                .placeholder = "Songs, artists, playlists...",
                .leading_icon = Icons.search,
                .on_changed = [](const std::string& v) {
                    query = v;
                    if (v.empty()) {
                        submitted_query.clear();
                    }
                    Provider<PlayerProvider>::of().notify_listeners();
                },
                .on_submit = [commit_search](const std::string& v) {
                    commit_search(v);
                }
            })
        }
    }));
    if (!query.empty()) {
        bar_kids.push_back(IconButton({
            .icon = Icons.x,
            .width = 40.0f, .height = 40.0f,
            .color = Color{255, 255, 255, 18},
            .text_color = Color::from_rgb(0xAEAEB2),
            .on_tap = []() {
                query.clear();
                submitted_query.clear();
                SoftKeyboard::clear_text();
                Provider<PlayerProvider>::of().notify_listeners();
            }
        }));
        bar_kids.push_back(IconButton({
            .icon = Icons.search,
            .width = 44.0f, .height = 44.0f,
            .color = kSpotifyGreen,
            .text_color = Color::from_rgb(0x000000),
            .on_tap = [commit_search]() { commit_search(query); }
        }));
    }
    children.push_back(Padding({
        .padding = EdgeInsets::symmetric(12.0f, 0.0f),
        .children = {
            Row({
                .gap = 8.0f,
                .cross_axis = CrossAxisAlignment::Center,
                .children = std::move(bar_kids)
            })
        }
    }));

    // Subtle hint when user is typing a new query before pressing Enter / Search
    if (!query.empty() && query != submitted_query) {
        children.push_back(Padding({
            .padding = EdgeInsets::symmetric(14.0f, 0.0f),
            .children = {
                GestureDetector(
                    GestureCallbacks{.on_tap = [commit_search]() { commit_search(query); }},
                    Container({
                        .padding = EdgeInsets::symmetric(14.0f, 10.0f),
                        .corner_radius = 12.0f,
                        .border_width = 0.8f,
                        .color = Color{30, 215, 96, 26},
                        .border_color = Color{30, 215, 96, 80},
                        .children = {
                            Row({
                                .gap = 10.0f,
                                .cross_axis = CrossAxisAlignment::Center,
                                .children = {
                                    Icon(Icons.search, {.size = 16.0f, .color = kSpotifyGreen}),
                                    Expanded({
                                        .flex = 1.0f,
                                        .children = {
                                            Text("Search \"" + query + "\" on YouTube Music", {
                                                .font_size = 13.5f,
                                                .weight = FontWeight::SemiBold,
                                                .color = Color::from_rgb(0xFFFFFF),
                                                .overflow = TextOverflow::Ellipsis,
                                                .max_lines = 1
                                            })
                                        }
                                    }),
                                    Text("Done", {.font_size = 12.5f, .weight = FontWeight::Bold, .color = kSpotifyGreen})
                                }
                            })
                        }
                    })
                )
            }
        }));
    }

    // 3. Category Filter Pills once a search has been submitted (All | Songs | Playlists | Channels)
    if (!submitted_query.empty()) {
        auto make_tab = [](const std::string& label, int idx) {
            bool active = (g_search_tab == idx);
            Widget pill = GestureDetector(
                GestureCallbacks{.on_tap = [idx]() {
                    g_search_tab = idx;
                    Provider<PlayerProvider>::of().notify_listeners();
                }},
                Container({
                    .height = 34.0f,
                    .padding = EdgeInsets::symmetric(15.0f, 0.0f),
                    .corner_radius = 17.0f,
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
            pill.jelly_press = true;
            return pill;
        };

        children.push_back(ScrollView({
            .key = "search_cat_tabs",
            .gap = 8.0f,
            .horizontal = true,
            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
            .children = {
                make_tab("All", 0),
                make_tab("Songs", 1),
                make_tab("Playlists", 2),
                make_tab("Artists & Channels", 3)
            }
        }));
    }

    // 4. Recent Searches (when no submitted query yet)
    if (submitted_query.empty() && !recent.empty()) {
        std::vector<Widget> history_chips;
        for (const auto& q : recent) {
            Widget chip = GestureDetector(
                GestureCallbacks{.on_tap = [commit_search, q]() {
                    commit_search(q);
                }},
                Container({
                    .padding = EdgeInsets::symmetric(14.0f, 8.0f),
                    .corner_radius = 18.0f,
                    .color = Color::from_rgb(0x222226),
                    .children = {
                        Row({
                            .gap = 6.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                Icon(Icons.clock, {.size = 14.0f, .color = Color::from_rgb(0xA7A7AE)}),
                                Text(q, {.font_size = 13.0f, .weight = FontWeight::Medium, .color = Color::from_rgb(0xFFFFFF)})
                            }
                        })
                    }
                })
            );
            chip.jelly_press = true;
            history_chips.push_back(std::move(chip));
        }

        children.push_back(Column({
            .gap = 8.0f,
            .cross_axis = CrossAxisAlignment::Stretch,
            .children = {
                Padding({
                    .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                    .children = {
                        Row({
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                Text("Recent searches", {.font_size = 16.5f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                                Spacer(),
                                GestureDetector(
                                    GestureCallbacks{.on_tap = []() { Provider<PlayerProvider>::of().clear_search_history(); }},
                                    Text("Clear", {.font_size = 13.5f, .weight = FontWeight::SemiBold, .color = kSpotifyGreen})
                                )
                            }
                        })
                    }
                }),
                ScrollView({
                    .key = "search_history_chips",
                    .gap = 8.0f,
                    .horizontal = true,
                    .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                    .children = std::move(history_chips)
                })
            }
        }));
    }

    // 5. Browse All Vibrant Spotify Genre Grid (when no submitted query yet!)
    if (submitted_query.empty()) {
        struct BrowseTile { const char* name; const char* q; uint32_t c1; uint32_t c2; };
        static constexpr BrowseTile kTiles[] = {
            {"Nepali Hits",    "Nepali trending songs",  0xDC148C, 0x7A0B4D},
            {"Hindi & Desi",   "Bollywood top hits",     0xE8115B, 0x7E0932},
            {"Pop",            "Pop hits 2025",          0x148A08, 0x0B4B04},
            {"Hip-Hop & Rap",  "Hip Hop top hits",       0xBC5900, 0x622E00},
            {"Rock & Indie",   "Indie Rock classics",    0xE91429, 0x760A15},
            {"Lo-Fi & Focus",  "Lofi chill study beats", 0x503750, 0x261A26},
            {"Workout",        "Workout pump music",     0x0D73EC, 0x063B7A},
            {"Acoustic",       "Acoustic unplugged",     0x006450, 0x003329}
        };
        const size_t cols = landscape ? 4 : 2;
        std::vector<Widget> grid_rows;
        for (size_t i = 0; i < std::size(kTiles); i += cols) {
            std::vector<Widget> row_cells;
            for (size_t c = 0; c < cols && (i + c) < std::size(kTiles); ++c) {
                const auto& t = kTiles[i + c];
                Widget tile = GestureDetector(
                    GestureCallbacks{.on_tap = [commit_search, sq = std::string(t.q)]() {
                        commit_search(sq);
                    }},
                    Container({
                        .height = 82.0f,
                        .padding = EdgeInsets::all(12.0f),
                        .corner_radius = 10.0f,
                        .color = Color::from_rgb(t.c1),
                        .gradient_end = Color::from_rgb(t.c2),
                        .gradient_angle_deg = 145.0f,
                        .children = {
                            Text(t.name, {.font_size = 16.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)})
                        }
                    })
                );
                tile.jelly_press = true;
                row_cells.push_back(Expanded({.flex = 1.0f, .children = {std::move(tile)}}));
            }
            grid_rows.push_back(Row({.gap = 10.0f, .children = std::move(row_cells)}));
        }

        children.push_back(Padding({
            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
            .children = {
                Column({
                    .gap = 10.0f,
                    .cross_axis = CrossAxisAlignment::Stretch,
                    .children = {
                        Text("Browse all", {.font_size = 18.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                        Column({.gap = 10.0f, .cross_axis = CrossAxisAlignment::Stretch, .children = std::move(grid_rows)})
                    }
                })
            }
        }));
    }

    // 6. Mixed Slideable Fragments (Spotify-style: Top Songs -> Slideable Artists -> Slideable Playlists -> More Songs!)
    if (!submitted_query.empty()) {
        if (g_search_tab == 0) {
            // 6a. Top Songs (first 4 right at the top for immediate 1-tap playback!)
            size_t top_n = std::min<size_t>(4, res.songs.size());
            if (top_n > 0) {
                std::vector<Widget> top_rows;
                for (size_t i = 0; i < top_n; ++i) {
                    top_rows.push_back(build_track_row(res.songs[i], i + 1 < top_n));
                }
                children.push_back(Padding({
                    .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                    .children = {
                        Column({
                            .gap = 8.0f,
                            .cross_axis = CrossAxisAlignment::Stretch,
                            .children = {
                                Row({
                                    .cross_axis = CrossAxisAlignment::Center,
                                    .children = {
                                        Text("Top songs", {.font_size = 19.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                                        Spacer(),
                                        res.songs.size() > 4
                                            ? GestureDetector(
                                                  GestureCallbacks{.on_tap = []() {
                                                      g_search_tab = 1;
                                                      Provider<PlayerProvider>::of().notify_listeners();
                                                  }},
                                                  Text("See all", {.font_size = 13.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xA7A7AE)}))
                                            : SizedBox({.width = 1.0f, .height = 1.0f})
                                    }
                                }),
                                Container({
                                    .corner_radius = 14.0f,
                                    .color = Color::from_rgb(0x18181B),
                                    .children = {Column({.cross_axis = CrossAxisAlignment::Stretch, .children = std::move(top_rows)})}
                                })
                            }
                        })
                    }
                }));
            }

            // 6b. Slideable Circular Artists & Channels Carousel (Spotify "Popular artists" style!)
            std::vector<Widget> artist_cards;
            for (const auto& ch : ytm_channels) {
                Widget card = GestureDetector(
                    GestureCallbacks{.on_tap = [name = ch.name]() { Navigator::push("/artist", name); }},
                    SizedBox({
                        .width = 118.0f,
                        .children = {
                            Column({
                                .gap = 8.0f,
                                .cross_axis = CrossAxisAlignment::Center,
                                .children = {
                                    CachedNetworkImage({
                                        .url = ch.avatar_url, .width = 112.0f, .height = 112.0f, .corner_radius = 56.0f,
                                        .fallback_start = Color::from_rgb(0x2E2E36), .fallback_end = Color::from_rgb(0x16161A),
                                        .fallback_icon = Icons.user
                                    }),
                                    Center(Text(ch.name, {
                                        .font_size = 13.5f, .weight = FontWeight::SemiBold,
                                        .color = Color::from_rgb(0xFFFFFF),
                                        .overflow = TextOverflow::Ellipsis, .max_lines = 1
                                    }))
                                }
                            })
                        }
                    })
                );
                card.jelly_press = true;
                artist_cards.push_back(std::move(card));
            }
            if (artist_cards.empty()) {
                for (const auto& art : res.artists) {
                    Widget card = GestureDetector(
                        GestureCallbacks{.on_tap = [name = art.name]() { Navigator::push("/artist", name); }},
                        SizedBox({
                            .width = 118.0f,
                            .children = {
                                Column({
                                    .gap = 8.0f,
                                    .cross_axis = CrossAxisAlignment::Center,
                                    .children = {
                                        CachedNetworkImage({
                                            .url = art.banner_url, .width = 112.0f, .height = 112.0f, .corner_radius = 56.0f,
                                            .fallback_start = art.accent_a, .fallback_end = art.accent_b,
                                            .fallback_icon = Icons.user
                                        }),
                                        Center(Text(art.name, {
                                            .font_size = 13.5f, .weight = FontWeight::SemiBold,
                                            .color = Color::from_rgb(0xFFFFFF),
                                            .overflow = TextOverflow::Ellipsis, .max_lines = 1
                                        }))
                                    }
                                })
                            }
                        })
                    );
                    card.jelly_press = true;
                    artist_cards.push_back(std::move(card));
                }
            }
            if (!artist_cards.empty()) {
                children.push_back(Column({
                    .gap = 10.0f,
                    .cross_axis = CrossAxisAlignment::Stretch,
                    .children = {
                        Padding({
                            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                            .children = {
                                Row({
                                    .cross_axis = CrossAxisAlignment::Center,
                                    .children = {
                                        Text("Artists & channels", {.font_size = 19.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                                        Spacer(),
                                        GestureDetector(
                                            GestureCallbacks{.on_tap = []() {
                                                g_search_tab = 3;
                                                Provider<PlayerProvider>::of().notify_listeners();
                                            }},
                                            Text("See all", {.font_size = 13.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xA7A7AE)}))
                                    }
                                })
                            }
                        }),
                        ScrollView({
                            .key = "search_artists_carousel",
                            .gap = 14.0f,
                            .horizontal = true,
                            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                            .children = std::move(artist_cards)
                        })
                    }
                }));
            }

            // 6c. Slideable Playlists & Mixes Carousel (Spotify "Popular albums and singles" style!)
            if (!ytm_playlists.empty()) {
                std::vector<Widget> pl_cards;
                for (const auto& pl : ytm_playlists) {
                    Widget card = GestureDetector(
                        GestureCallbacks{.on_tap = [pl]() { open_ytm_public_playlist_sheet(pl); }},
                        SizedBox({
                            .width = 148.0f,
                            .children = {
                                Column({
                                    .gap = 6.0f,
                                    .cross_axis = CrossAxisAlignment::Stretch,
                                    .children = {
                                        CachedNetworkImage({
                                            .url = pl.artwork_url, .width = 148.0f, .height = 148.0f, .corner_radius = 10.0f,
                                            .fallback_start = Color::from_rgb(0x2E2E36), .fallback_end = Color::from_rgb(0x16161A),
                                            .fallback_icon = Icons.list_music
                                        }),
                                        Text(pl.title, {
                                            .font_size = 14.0f, .weight = FontWeight::SemiBold,
                                            .color = Color::from_rgb(0xFFFFFF),
                                            .overflow = TextOverflow::Ellipsis, .max_lines = 1
                                        }),
                                        Text(pl.author.empty() ? "Playlist" : pl.author, {
                                            .font_size = 12.5f,
                                            .color = Color::from_rgb(0xA7A7AE),
                                            .overflow = TextOverflow::Ellipsis, .max_lines = 1
                                        })
                                    }
                                })
                            }
                        })
                    );
                    card.jelly_press = true;
                    pl_cards.push_back(std::move(card));
                }
                children.push_back(Column({
                    .gap = 10.0f,
                    .cross_axis = CrossAxisAlignment::Stretch,
                    .children = {
                        Padding({
                            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                            .children = {
                                Row({
                                    .cross_axis = CrossAxisAlignment::Center,
                                    .children = {
                                        Text("Playlists & mixes", {.font_size = 19.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                                        Spacer(),
                                        GestureDetector(
                                            GestureCallbacks{.on_tap = []() {
                                                g_search_tab = 2;
                                                Provider<PlayerProvider>::of().notify_listeners();
                                            }},
                                            Text("See all", {.font_size = 13.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xA7A7AE)}))
                                    }
                                })
                            }
                        }),
                        ScrollView({
                            .key = "search_playlists_carousel",
                            .gap = 12.0f,
                            .horizontal = true,
                            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                            .children = std::move(pl_cards)
                        })
                    }
                }));
            }

            // 6d. More Songs (remaining songs cleanly below the carousels!)
            if (res.songs.size() > top_n) {
                std::vector<Widget> more_rows;
                size_t end_n = std::min<size_t>(18, res.songs.size());
                for (size_t i = top_n; i < end_n; ++i) {
                    more_rows.push_back(build_track_row(res.songs[i], i + 1 < end_n));
                }
                children.push_back(Padding({
                    .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                    .children = {
                        Column({
                            .gap = 8.0f,
                            .cross_axis = CrossAxisAlignment::Stretch,
                            .children = {
                                Text("More songs", {.font_size = 18.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                                Container({
                                    .corner_radius = 14.0f,
                                    .color = Color::from_rgb(0x18181B),
                                    .children = {Column({.cross_axis = CrossAxisAlignment::Stretch, .children = std::move(more_rows)})}
                                })
                            }
                        })
                    }
                }));
            } else if (res.songs.empty() && ytm_playlists.empty() && ytm_channels.empty()) {
                children.push_back(Padding({
                    .padding = EdgeInsets::symmetric(12.0f, 12.0f),
                    .children = {
                        Container({
                            .padding = EdgeInsets::all(20.0f),
                            .corner_radius = 14.0f,
                            .color = Color::from_rgb(0x18181B),
                            .children = {
                                Center(Text(extras_loading ? "Searching YouTube Music..." : "No results found. Try another keyword.", {
                                    .font_size = 14.0f, .color = Color::from_rgb(0xA7A7AE)
                                }))
                            }
                        })
                    }
                }));
            }
        } else if (g_search_tab == 1) {
            // Focused Songs Tab
            std::vector<Widget> song_rows;
            size_t n = std::min<size_t>(24, res.songs.size());
            for (size_t i = 0; i < n; ++i) {
                song_rows.push_back(build_track_row(res.songs[i], i + 1 < n));
            }
            if (!song_rows.empty()) {
                children.push_back(Padding({
                    .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                    .children = {
                        Container({
                            .corner_radius = 14.0f,
                            .color = Color::from_rgb(0x18181B),
                            .children = {Column({.cross_axis = CrossAxisAlignment::Stretch, .children = std::move(song_rows)})}
                        })
                    }
                }));
            }
        } else if (g_search_tab == 2) {
            // Focused Playlists Tab (clean 2-col / 4-col grid)
            if (!ytm_playlists.empty()) {
                const size_t cols = landscape ? 4 : 2;
                std::vector<Widget> grid_rows;
                for (size_t i = 0; i < ytm_playlists.size(); i += cols) {
                    std::vector<Widget> row_cells;
                    for (size_t c = 0; c < cols; ++c) {
                        if (i + c < ytm_playlists.size()) {
                            const auto& pl = ytm_playlists[i + c];
                            Widget card = GestureDetector(
                                GestureCallbacks{.on_tap = [pl]() { open_ytm_public_playlist_sheet(pl); }},
                                Container({
                                    .padding = EdgeInsets::all(10.0f),
                                    .corner_radius = 12.0f,
                                    .color = Color::from_rgb(0x18181B),
                                    .children = {
                                        Column({
                                            .gap = 8.0f,
                                            .cross_axis = CrossAxisAlignment::Stretch,
                                            .children = {
                                                CachedNetworkImage({
                                                    .url = pl.artwork_url, .height = 136.0f, .corner_radius = 8.0f,
                                                    .fallback_start = Color::from_rgb(0x2E2E36), .fallback_end = Color::from_rgb(0x16161A),
                                                    .fallback_icon = Icons.list_music
                                                }),
                                                Text(pl.title, {.font_size = 14.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                                Text(pl.author.empty() ? "Public Playlist" : pl.author, {.font_size = 12.0f, .color = Color::from_rgb(0xA7A7AE), .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                            }
                                        })
                                    }
                                })
                            );
                            card.jelly_press = true;
                            row_cells.push_back(Expanded({.flex = 1.0f, .children = {std::move(card)}}));
                        } else {
                            row_cells.push_back(Expanded({.flex = 1.0f, .children = {SizedBox({.height = 1.0f})}}));
                        }
                    }
                    grid_rows.push_back(Row({.gap = 10.0f, .children = std::move(row_cells)}));
                }
                children.push_back(Padding({
                    .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                    .children = {Column({.gap = 10.0f, .cross_axis = CrossAxisAlignment::Stretch, .children = std::move(grid_rows)})}
                }));
            } else {
                children.push_back(Padding({
                    .padding = EdgeInsets::symmetric(12.0f, 8.0f),
                    .children = {Text(extras_loading ? "Searching YouTube Music playlists..." : "No playlists found.", {.font_size = 14.0f, .color = Color::from_rgb(0xA7A7AE)})}
                }));
            }
        } else if (g_search_tab == 3) {
            // Focused Artists & Channels Tab
            std::vector<Widget> chan_rows;
            for (const auto& ch : ytm_channels) {
                Widget row = GestureDetector(
                    GestureCallbacks{.on_tap = [name = ch.name]() { Navigator::push("/artist", name); }},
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
                                        .url = ch.avatar_url, .width = 50.0f, .height = 50.0f, .corner_radius = 25.0f,
                                        .fallback_start = Color::from_rgb(0x2E2E36), .fallback_end = Color::from_rgb(0x16161A),
                                        .fallback_icon = Icons.user
                                    }),
                                    Expanded({
                                        .flex = 1.0f,
                                        .children = {
                                            Column({
                                                .gap = 2.0f,
                                                .cross_axis = CrossAxisAlignment::Stretch,
                                                .children = {
                                                    Text(ch.name, {.font_size = 15.5f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                                    Text(ch.subtitle.empty() ? "Artist / Channel" : ch.subtitle, {.font_size = 12.5f, .color = Color::from_rgb(0xA7A7AE), .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                                }
                                            })
                                        }
                                    }),
                                    Icon(Icons.chevron_right, {.size = 16.0f, .color = Color::from_rgb(0x6E6E73)})
                                }
                            })
                        }
                    })
                );
                row.jelly_press = true;
                chan_rows.push_back(std::move(row));
            }
            if (!chan_rows.empty()) {
                children.push_back(Padding({
                    .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                    .children = {Column({.gap = 6.0f, .cross_axis = CrossAxisAlignment::Stretch, .children = std::move(chan_rows)})}
                }));
            }
        }
    }

    return SafeArea(ScrollView({
        .key = "spotify_search_scroll",
        .gap = 16.0f,
        .padding = EdgeInsets{.left = 0.0f, .top = 10.0f, .right = 0.0f, .bottom = 148.0f},
        .children = std::move(children)
    }), true, false);
}

} // namespace aeri
