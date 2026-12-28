#include "home_screen.hpp"

#include "../onboarding/onboarding_screen.hpp"
#include "../settings/settings_screen.hpp"
#include "../../model/ytm_api.hpp"
#include "../../shared_components/album_card.hpp"
#include "../../shared_components/track_row.hpp"
#include "../../state/player_provider.hpp"

#include <ctime>
#include <unordered_set>

namespace aeri {

using namespace pixelzero;

namespace {

// Apple Music Editorial "Top Picks" card — clean borderless artwork + thumbnail-extracted gradient band
Widget build_editorial_pick_card(const Track& track, const std::string& caption, std::function<void()> on_tap) {
    auto [grad_top, grad_bot] = CacheManager::instance().get_gradient_for_url(track.artwork_url, track.accent_a, track.accent_b);
    Widget card = Container({
        .width = 232.0f,
        .corner_radius = 18.0f,
        .border_width = 0.75f,
        .color = grad_top,
        .gradient_end = grad_bot,
        .gradient_angle_deg = 165.0f,
        .border_color = Color{255, 255, 255, 34},
        .children = {
            Column({
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    CachedNetworkImage({
                        .url = track.artwork_url,
                        .width = 232.0f,
                        .height = 198.0f,
                        .corner_radius = 18.0f,
                        .fallback_start = grad_top,
                        .fallback_end = grad_bot,
                        .fallback_icon = Icons.disc
                    }),
                    Padding({
                        .padding = EdgeInsets::symmetric(16.0f, 14.0f),
                        .children = {
                            Column({
                                .gap = 4.0f,
                                .cross_axis = CrossAxisAlignment::Stretch,
                                .children = {
                                    Text(track.title, {.font_size = 15.5f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                    Text(caption, {.font_size = 12.5f, .weight = FontWeight::Regular, .color = Color{255, 255, 255, 205}, .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                }
                            })
                        }
                    })
                }
            })
        }
    });
    Widget gd = GestureDetector(GestureCallbacks{.on_tap = std::move(on_tap)}, std::move(card));
    gd.jelly_press = true;
    return gd;
}

// Circular Artist Avatar for Home "Your Favorite Artists" shelf (tapping opens full Artist Page!)
Widget build_home_artist_circle(const std::string& name, const std::string& artwork_url, Color a, Color b) {
    Widget circle = Column({
        .gap = 8.0f,
        .cross_axis = CrossAxisAlignment::Center,
        .children = {
            Container({
                .width = 96.0f,
                .height = 96.0f,
                .corner_radius = 48.0f,
                .border_width = 1.0f,
                .color = Color::from_rgb(0x18181B),
                .border_color = Color{255, 255, 255, 32},
                .children = {
                    Center(CachedNetworkImage({
                        .url = artwork_url,
                        .width = 90.0f,
                        .height = 90.0f,
                        .corner_radius = 45.0f,
                        .fallback_start = a,
                        .fallback_end = b,
                        .fallback_icon = Icons.user
                    }))
                }
            }),
            Container({
                .width = 96.0f,
                .children = {
                    Center(Text(name, {
                        .font_size = 13.0f,
                        .weight = FontWeight::SemiBold,
                        .color = Color::from_rgb(0xFFFFFF),
                        .overflow = TextOverflow::Ellipsis,
                        .max_lines = 1
                    }))
                }
            })
        }
    });
    Widget gd = GestureDetector(GestureCallbacks{.on_tap = [name]() {
        Navigator::push("/artist", name);
    }}, std::move(circle));
    gd.jelly_press = true;
    return gd;
}

// Playlist Card on Home ("Your Playlists" shelf):
// - Up to 4-tile artwork grid collage when playlist has multiple songs
// - Tapping opens the Playlist Viewer (/playlist) instead of immediately playing!
Widget build_home_playlist_card(const UserPlaylist& pl) {
    std::string sub = std::to_string(pl.tracks.size()) + (pl.tracks.size() == 1 ? " song" : " songs");

    auto make_tile = [&](size_t idx, float w, float h, float r) -> Widget {
        const auto& t = pl.tracks[idx];
        return CachedNetworkImage({
            .url = t.artwork_url,
            .width = w,
            .height = h,
            .corner_radius = r,
            .fallback_start = t.accent_a,
            .fallback_end = t.accent_b,
            .fallback_icon = Icons.music
        });
    };

    Widget cover;
    if (pl.tracks.size() >= 4) {
        // 2x2 4-tile mosaic grid
        cover = Container({
            .width = 152.0f,
            .height = 152.0f,
            .corner_radius = 16.0f,
            .color = Color::from_rgb(0x18181C),
            .children = {
                Column({
                    .gap = 2.0f,
                    .children = {
                        Row({.gap = 2.0f, .children = {make_tile(0, 75.0f, 75.0f, 6.0f), make_tile(1, 75.0f, 75.0f, 6.0f)}}),
                        Row({.gap = 2.0f, .children = {make_tile(2, 75.0f, 75.0f, 6.0f), make_tile(3, 75.0f, 75.0f, 6.0f)}})
                    }
                })
            }
        });
    } else if (pl.tracks.size() == 3) {
        // 3-tile collage: tall left + 2 stacked right
        cover = Container({
            .width = 152.0f,
            .height = 152.0f,
            .corner_radius = 16.0f,
            .color = Color::from_rgb(0x18181C),
            .children = {
                Row({
                    .gap = 2.0f,
                    .children = {
                        make_tile(0, 75.0f, 152.0f, 6.0f),
                        Column({.gap = 2.0f, .children = {make_tile(1, 75.0f, 75.0f, 6.0f), make_tile(2, 75.0f, 75.0f, 6.0f)}})
                    }
                })
            }
        });
    } else if (pl.tracks.size() == 2) {
        // 2-tile split collage
        cover = Container({
            .width = 152.0f,
            .height = 152.0f,
            .corner_radius = 16.0f,
            .color = Color::from_rgb(0x18181C),
            .children = {
                Row({.gap = 2.0f, .children = {make_tile(0, 75.0f, 152.0f, 6.0f), make_tile(1, 75.0f, 152.0f, 6.0f)}})
            }
        });
    } else {
        std::string art = pl.tracks.empty() ? "" : pl.tracks[0].artwork_url;
        Color ca = pl.tracks.empty() ? Color::from_rgb(0x9D174D) : pl.tracks[0].accent_a;
        Color cb = pl.tracks.empty() ? Color::from_rgb(0x1F0D18) : pl.tracks[0].accent_b;
        cover = CachedNetworkImage({
            .url = art,
            .width = 152.0f,
            .height = 152.0f,
            .corner_radius = 16.0f,
            .fallback_start = ca,
            .fallback_end = cb,
            .fallback_icon = Icons.list_music
        });
    }

    Widget card = Container({
        .width = 152.0f,
        .children = {
            Column({
                .gap = 8.0f,
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    std::move(cover),
                    Column({
                        .gap = 2.0f,
                        .cross_axis = CrossAxisAlignment::Stretch,
                        .children = {
                            Text(pl.name, {.font_size = 14.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                            Text(sub, {.font_size = 12.5f, .color = Color::from_rgb(0x8E8E93), .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                        }
                    })
                }
            })
        }
    });
    Widget gd = GestureDetector(GestureCallbacks{.on_tap = [pid = pl.id]() {
        Navigator::push("/playlist", pid);
    }}, std::move(card));
    gd.jelly_press = true;
    return gd;
}

// Clean Shimmer Skeleton shown on first launch while personalized feed is loading!
Widget build_home_skeleton() {
    auto skel_box = [](float w, float h, float r) {
        return Container({
            .width = w, .height = h, .corner_radius = r,
            .color = Color::from_rgb(0x1C1C1F),
            .gradient_end = Color::from_rgb(0x28282D),
            .gradient_angle_deg = 120.0f
        });
    };

    return ScrollView({
        .key = "aeri_home_skeleton_scroll",
        .gap = 22.0f,
        .padding = EdgeInsets{.left = 16.0f, .top = 56.0f, .right = 16.0f, .bottom = 178.0f},
        .children = {
            Row({
                .cross_axis = CrossAxisAlignment::Center,
                .children = {
                    IosText::large_title("Listen Now", Color::from_rgb(0xFFFFFF)),
                    Spacer(),
                    skel_box(42.0f, 42.0f, 21.0f)
                }
            }),
            Column({
                .gap = 12.0f,
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    skel_box(130.0f, 22.0f, 8.0f),
                    Row({
                        .gap = 16.0f,
                        .children = {skel_box(232.0f, 260.0f, 18.0f), skel_box(120.0f, 260.0f, 18.0f)}
                    })
                }
            }),
            Column({
                .gap = 12.0f,
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    skel_box(160.0f, 22.0f, 8.0f),
                    Row({
                        .gap = 16.0f,
                        .children = {skel_box(92.0f, 92.0f, 46.0f), skel_box(92.0f, 92.0f, 46.0f), skel_box(92.0f, 92.0f, 46.0f)}
                    })
                }
            }),
            Column({
                .gap = 10.0f,
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    skel_box(120.0f, 22.0f, 8.0f),
                    skel_box(358.0f, 64.0f, 16.0f),
                    skel_box(358.0f, 64.0f, 16.0f),
                    skel_box(358.0f, 64.0f, 16.0f)
                }
            })
        }
    });
}

} // namespace

Widget build_home_screen() {
    auto& player = Provider<PlayerProvider>::of();
    if (player.is_loading_home()) {
        return build_home_skeleton();
    }

    const auto tracks = player.live_tracks();
    auto shared_tracks = std::make_shared<const std::vector<Track>>(tracks);
    const auto home_cards = player.home_cards();
    const auto prefs = player.preferences();
    const auto playlists = player.playlists();

    // 1. Top Picks Editorial Cards
    std::vector<Widget> top_picks;
    for (size_t i = 0; i < std::min<size_t>(8, tracks.size()); ++i) {
        const auto& t = tracks[i];
        std::string cap = t.artist + " • " + t.album;
        top_picks.push_back(build_editorial_pick_card(t, cap, [shared_tracks, i]() {
            Provider<PlayerProvider>::of().play_queue_shared(shared_tracks, i);
        }));
    }

    // 2. Artists Spotlight (unique artists from live feed + onboarding favorites)
    std::vector<Widget> artist_circles;
    std::unordered_set<std::string> seen_artists;
    for (const auto& t : tracks) {
        if (t.artist.empty() || seen_artists.count(t.artist)) continue;
        seen_artists.insert(t.artist);
        artist_circles.push_back(build_home_artist_circle(t.artist, t.artwork_url, t.accent_a, t.accent_b));
        if (artist_circles.size() >= 10) break;
    }

    // 3. Your Playlists (custom playlists right on Home + quick Jump to Library)
    std::vector<Widget> playlist_cards;
    for (const auto& pl : playlists) {
        playlist_cards.push_back(build_home_playlist_card(pl));
    }
    {
        Widget add_card = GestureDetector(
            GestureCallbacks{.on_tap = []() {
                Provider<PlayerProvider>::of().set_active_tab(3);
            }},
            Container({
                .width = 152.0f,
                .children = {
                    Column({
                        .gap = 8.0f,
                        .cross_axis = CrossAxisAlignment::Stretch,
                        .children = {
                            Container({
                                .width = 152.0f,
                                .height = 152.0f,
                                .corner_radius = 16.0f,
                                .border_width = 1.0f,
                                .color = Color::from_rgb(0x161618),
                                .border_color = Color{255, 255, 255, 28},
                                .children = {Center(Icon(Icons.plus, {.size = 34.0f, .color = Color::from_rgb(0xFA2D48)}))}
                            }),
                            Text("All Playlists", {.font_size = 14.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF)}),
                            Text("Manage in Library", {.font_size = 12.5f, .color = Color::from_rgb(0x8E8E93)})
                        }
                    })
                }
            }));
        add_card.jelly_press = true;
        playlist_cards.push_back(std::move(add_card));
    }

    // 4. Featured Mixes & Playlists (tapping loads & plays THAT exact playlist/mix — never mismatched!)
    std::vector<Widget> recent_cards;
    if (!home_cards.empty()) {
        for (size_t i = 0; i < std::min<size_t>(10, home_cards.size()); ++i) {
            const auto& card = home_cards[i];
            recent_cards.push_back(build_album_card(card, [card]() {
                std::string bid = card.id;
                if (bid.rfind("VL", 0) == 0) bid = bid.substr(2);
                showToast("Loading \"" + card.title + "\"...", Icons.music, Color::from_rgb(0x1ED760), true, 1.8f);
                if (!bid.empty() && (bid.rfind("PL", 0) == 0 || bid.rfind("RD", 0) == 0 || bid.rfind("OL", 0) == 0)) {
                    YtmApi::fetch_ytm_playlist_async(bid, [title = card.title](std::vector<Track> fetched) {
                        if (!fetched.empty()) {
                            Provider<PlayerProvider>::of().play_queue(fetched, 0);
                        } else {
                            YtmApi::search_async(title, [](std::vector<Track> found) {
                                if (!found.empty()) Provider<PlayerProvider>::of().play_queue(found, 0);
                            });
                        }
                    });
                } else {
                    std::string q = card.title + (card.subtitle.empty() ? "" : (" " + card.subtitle));
                    YtmApi::search_async(q, [](std::vector<Track> found) {
                        if (!found.empty()) Provider<PlayerProvider>::of().play_queue(found, 0);
                    });
                }
            }));
        }
    } else {
        for (size_t i = 0; i < std::min<size_t>(10, tracks.size()); ++i) {
            const auto& t = tracks[(i + 2) % tracks.size()];
            AlbumItem item{t.id, t.title, t.artist, "", t.artwork_url, "", t.accent_a, t.accent_b};
            recent_cards.push_back(build_album_card(item, [shared_tracks, idx = (i + 2) % tracks.size()]() {
                Provider<PlayerProvider>::of().play_queue_shared(shared_tracks, idx);
            }));
        }
    }

    // 5. Personalized Shelf: organic based on recent searches or detected region (NO hardcoded artists!)
    const auto searches = player.recent_searches();
    std::string fav_artist_title = !searches.empty()
        ? ("Inspired by \"" + searches[0] + "\"")
        : (!prefs.detected_country.empty() ? ("Trending in " + prefs.detected_country) : "Fresh Discoveries");
    std::vector<Widget> discovery_cards;
    size_t start_disc = tracks.size() > 6 ? 6 : 0;
    for (size_t i = 0; i < std::min<size_t>(10, tracks.size()); ++i) {
        size_t idx = (start_disc + i) % tracks.size();
        const auto& t = tracks[idx];
        AlbumItem item{t.id, t.title, t.artist, "", t.artwork_url, "", t.accent_a, t.accent_b};
        discovery_cards.push_back(build_album_card(item, [shared_tracks, idx]() {
            Provider<PlayerProvider>::of().play_queue_shared(shared_tracks, idx);
        }));
    }

    // 6. Top Songs
    std::vector<Widget> song_rows;
    size_t song_count = std::min<size_t>(14, tracks.size());
    for (size_t i = 0; i < song_count; ++i) {
        song_rows.push_back(build_track_row(tracks[i], i + 1 < song_count));
    }

    std::vector<Widget> home_children;
    // Apple Music Large Title Header + User Profile Avatar on Top Right -> opens iOS Settings!
    const bool signed_in = YtmApi::is_signed_in();
    const auto prof = player.user_profile();
    Widget profile_avatar = (signed_in && !prof.avatar_url.empty())
        ? CachedNetworkImage({
              .url = prof.avatar_url,
              .width = 32.0f,
              .height = 32.0f,
              .corner_radius = 16.0f,
              .fallback_start = Color::from_rgb(0x1C1C1E),
              .fallback_end = Color::from_rgb(0x141416),
              .fallback_icon = Icons.user
          })
        : Center(Icon(Icons.user, {
              .size = 19.0f,
              .color = signed_in ? Color::from_rgb(0x1ED760) : Color::from_rgb(0xFFFFFF)
          }));

    // Time-of-day personalized greeting (Spotify + Apple Music style!)
    std::time_t now_t = std::time(nullptr);
    std::tm* lt = std::localtime(&now_t);
    int hr = lt ? lt->tm_hour : 12;
    std::string greeting = (hr < 12) ? "Good Morning" : (hr < 17 ? "Good Afternoon" : "Good Evening");
    if (signed_in && !prof.name.empty()) {
        std::string first = prof.name;
        auto sp = first.find(' ');
        if (sp != std::string::npos) first = first.substr(0, sp);
        // Never display generic fallback labels like "YouTube" or "Guest" in the personal greeting!
        if (first != "YouTube" && first != "Guest" && first != "Pixel0Music" && first != "Music" && first != "User") {
            greeting += ", " + first;
        }
    }

    // Clean Branded Home Header: [Logo] Music -------gap------- [Profile]
    std::string logo_path = CacheManager::instance().cache_dir() + "/app_logo.png";
    Widget brand_logo = Container({
        .width = 34.0f,
        .height = 34.0f,
        .padding = EdgeInsets::all(4.0f),
        .corner_radius = 9.0f,
        .border_width = 0.7f,
        .color = Color::from_rgb(0x000000),
        .border_color = Color{255, 255, 255, 34},
        .children = {
            Center(Widget{
                .kind = WidgetKind::Container,
                .width = 26.0f,
                .height = 26.0f,
                .corner_radius = 4.0f,
                .background_color = Color::from_rgb(0x000000),
                .image_path = logo_path
            })
        }
    });

    Widget profile_btn = GestureDetector(
        GestureCallbacks{.on_tap = []() { open_settings_sheet(); }},
        Container({
            .width = 36.0f,
            .height = 36.0f,
            .corner_radius = 18.0f,
            .border_width = 1.2f,
            .color = Color::from_rgb(0x1C1C1E),
            .border_color = signed_in ? Color::from_rgb(0x1ED760) : Color{255, 255, 255, 42},
            .children = {std::move(profile_avatar)}
        })
    );
    profile_btn.jelly_press = true;

    home_children.push_back(Padding({
        .padding = EdgeInsets::symmetric(12.0f, 0.0f),
        .children = {
            Column({
                .gap = 12.0f,
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    Row({
                        .gap = 10.0f,
                        .cross_axis = CrossAxisAlignment::Center,
                        .children = {
                            std::move(brand_logo),
                            Text("Music", {
                                .font_size = 21.0f,
                                .weight = FontWeight::Bold,
                                .color = Color::from_rgb(0xFFFFFF)
                            }),
                            Spacer(),
                            std::move(profile_btn)
                        }
                    }),
                    SizedBox({.height = 2.0f}),
                    Text(greeting, {.font_size = 24.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                }
            })
        }
    }));

    // Spotify-Style Edge-to-Edge Quick Access Grid (2 cols Portrait, 3 cols Landscape — 12dp outer, 8dp mid gap!)
    if (!tracks.empty()) {
        const size_t cols = MediaQuery::is_landscape() ? 3 : 2;
        std::vector<Widget> qa_rows;
        size_t qa_n = std::min<size_t>(6, tracks.size());
        for (size_t i = 0; i < qa_n; i += cols) {
            std::vector<Widget> pair;
            for (size_t j = 0; j < cols && (i + j) < qa_n; ++j) {
                const auto& t = tracks[i + j];
                Widget pill = GestureDetector(
                    GestureCallbacks{.on_tap = [t]() {
                        Provider<PlayerProvider>::of().play_track(t);
                    }},
                    Container({
                        .height = 54.0f,
                        .corner_radius = 8.0f,
                        .color = Color::from_rgb(0x232327),
                        .children = {
                            Row({
                                .gap = 8.0f,
                                .cross_axis = CrossAxisAlignment::Center,
                                .children = {
                                    CachedNetworkImage({
                                        .url = t.artwork_url,
                                        .width = 54.0f,
                                        .height = 54.0f,
                                        .corner_radius = 8.0f,
                                        .fallback_start = t.accent_a,
                                        .fallback_end = t.accent_b,
                                        .fallback_icon = Icons.music
                                    }),
                                    Expanded({
                                        .flex = 1.0f,
                                        .children = {
                                            Padding({
                                                .padding = EdgeInsets{.right = 6.0f},
                                                .children = {
                                                    Text(t.title, {.font_size = 13.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 2})
                                                }
                                            })
                                        }
                                    })
                                }
                            })
                        }
                    })
                );
                pill.jelly_press = true;
                pair.push_back(Expanded({.flex = 1.0f, .children = {std::move(pill)}}));
            }
            qa_rows.push_back(Row({.gap = 8.0f, .children = std::move(pair)}));
        }
        home_children.push_back(Padding({
            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
            .children = {Column({.gap = 8.0f, .cross_axis = CrossAxisAlignment::Stretch, .children = std::move(qa_rows)})}
        }));
    }

    // Previously Played (horizontal carousel of last 10 songs + "See All >" to dedicated /history screen!)
    const auto hist = player.recently_played();
    if (!hist.empty()) {
        std::vector<Widget> hist_cards;
        auto shared_hist = std::make_shared<const std::vector<Track>>(hist);
        size_t hc = std::min<size_t>(10, hist.size());
        for (size_t i = 0; i < hc; ++i) {
            const auto& t = hist[i];
            AlbumItem item{t.id, t.title, t.artist, "", t.artwork_url, "", t.accent_a, t.accent_b};
            hist_cards.push_back(build_album_card(item, [shared_hist, i]() {
                Provider<PlayerProvider>::of().play_queue_shared(shared_hist, i);
            }));
        }
        Widget header_btn = GestureDetector(
            GestureCallbacks{.on_tap = []() { Navigator::push("/history"); }},
            Row({
                .gap = 8.0f,
                .cross_axis = CrossAxisAlignment::Center,
                .children = {
                    IosText::title2("Previously Played", Color::from_rgb(0xFFFFFF)),
                    Spacer(),
                    Text("See All", {.font_size = 13.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0x1ED760)}),
                    Icon(Icons.chevron_right, {.size = 18.0f, .color = Color::from_rgb(0x1ED760)})
                }
            })
        );
        home_children.push_back(Column({
            .gap = 12.0f,
            .cross_axis = CrossAxisAlignment::Stretch,
            .children = {
                Padding({
                    .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                    .children = {std::move(header_btn)}
                }),
                ScrollView({
                    .key = "home_previously_played_carousel",
                    .gap = 12.0f,
                    .horizontal = true,
                    .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                    .children = std::move(hist_cards)
                })
            }
        }));
    }

    // Top Picks
    home_children.push_back(Column({
        .gap = 12.0f,
        .cross_axis = CrossAxisAlignment::Stretch,
        .children = {
            Padding({
                .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                .children = {IosText::title2("Top Picks", Color::from_rgb(0xFFFFFF))}
            }),
            ScrollView({
                .key = "home_top_picks_carousel",
                .gap = 12.0f,
                .horizontal = true,
                .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                .children = std::move(top_picks)
            })
        }
    }));

    // Artists For You
    home_children.push_back(Column({
        .gap = 12.0f,
        .cross_axis = CrossAxisAlignment::Stretch,
        .children = {
            Padding({
                .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                .children = {
                    Row({
                        .gap = 8.0f,
                        .cross_axis = CrossAxisAlignment::Center,
                        .children = {
                            IosText::title2("Artists For You", Color::from_rgb(0xFFFFFF)),
                            Icon(Icons.chevron_right, {.size = 20.0f, .color = Color::from_rgb(0x8E8E93)})
                        }
                    })
                }
            }),
            ScrollView({
                .key = "home_artists_carousel",
                .gap = 12.0f,
                .horizontal = true,
                .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                .children = std::move(artist_circles)
            })
        }
    }));

    // Your Playlists — only shown once the user creates playlists!
    if (!playlists.empty()) {
        home_children.push_back(Column({
            .gap = 12.0f,
            .cross_axis = CrossAxisAlignment::Stretch,
            .children = {
                Padding({
                    .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                    .children = {
                        Row({
                            .gap = 8.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                IosText::title2("Your Playlists", Color::from_rgb(0xFFFFFF)),
                                Icon(Icons.chevron_right, {.size = 20.0f, .color = Color::from_rgb(0x8E8E93)})
                            }
                        })
                    }
                }),
                ScrollView({
                    .key = "home_playlists_carousel",
                    .gap = 12.0f,
                    .horizontal = true,
                    .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                    .children = std::move(playlist_cards)
                })
            }
        }));
    }

    // Recently Played >
    home_children.push_back(Column({
        .gap = 12.0f,
        .cross_axis = CrossAxisAlignment::Stretch,
        .children = {
            Padding({
                .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                .children = {
                    Row({
                        .gap = 8.0f,
                        .cross_axis = CrossAxisAlignment::Center,
                        .children = {
                            IosText::title2(!home_cards.empty() ? "Featured Mixes" : "Recently Played", Color::from_rgb(0xFFFFFF)),
                            Icon(Icons.chevron_right, {.size = 20.0f, .color = Color::from_rgb(0x8E8E93)})
                        }
                    })
                }
            }),
            ScrollView({
                .key = "home_recent_carousel",
                .gap = 12.0f,
                .horizontal = true,
                .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                .children = std::move(recent_cards)
            })
        }
    }));

    // Personalized Discovery Carousel (Because You Like <Artist>)
    home_children.push_back(Column({
        .gap = 12.0f,
        .cross_axis = CrossAxisAlignment::Stretch,
        .children = {
            Padding({
                .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                .children = {IosText::title2(fav_artist_title, Color::from_rgb(0xFFFFFF))}
            }),
            ScrollView({
                .key = "home_discovery_carousel",
                .gap = 12.0f,
                .horizontal = true,
                .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                .children = std::move(discovery_cards)
            })
        }
    }));

    // Top Songs
    home_children.push_back(Padding({
        .padding = EdgeInsets::symmetric(12.0f, 0.0f),
        .children = {
            Column({
                .gap = 10.0f,
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    Row({
                        .cross_axis = CrossAxisAlignment::Center,
                        .children = {
                            IosText::title2("Top Songs", Color::from_rgb(0xFFFFFF)),
                            Spacer(),
                            TintedButton({
                                .label = "Play All",
                                .height = 32.0f,
                                .accent = Color::from_rgb(0x1ED760),
                                .is_dark = true,
                                .on_tap = [tracks]() {
                                    Provider<PlayerProvider>::of().play_queue(tracks, 0);
                                }
                            })
                        }
                    }),
                    Container({
                        .corner_radius = 14.0f,
                        .color = Color::from_rgb(0x18181B),
                        .children = {Column({.cross_axis = CrossAxisAlignment::Stretch, .children = std::move(song_rows)})}
                    })
                }
            })
        }
    }));

    return SafeArea(ScrollView({
        .key = "aeri_home_scroll",
        .gap = 20.0f,
        .is_refreshing = player.is_refreshing_home(),
        .padding = EdgeInsets{.left = 0.0f, .top = 10.0f, .right = 0.0f, .bottom = 148.0f},
        .children = std::move(home_children),
        .on_refresh = []() {
            Provider<PlayerProvider>::of().refresh_personalized_feed();
        }
    }), true, false);
}

Widget build_history_screen() {
    auto& player = Provider<PlayerProvider>::of();
    const auto hist = player.recently_played();
    auto shared_hist = std::make_shared<const std::vector<Track>>(hist);

    std::vector<Widget> kids;
    kids.push_back(Padding({
        .padding = EdgeInsets::symmetric(12.0f, 0.0f),
        .children = {
            Row({
                .gap = 10.0f,
                .cross_axis = CrossAxisAlignment::Center,
                .children = {
                    IconButton({
                        .icon = Icons.chevron_left,
                        .width = 36.0f, .height = 36.0f,
                        .color = Color{255, 255, 255, 18},
                        .text_color = Color::from_rgb(0xFFFFFF),
                        .on_tap = []() { Navigator::pop(); }
                    }),
                    Expanded({
                        .flex = 1.0f,
                        .children = {
                            Column({
                                .gap = 1.0f,
                                .children = {
                                    Text("Previously Played", {.font_size = 22.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                                    Text(std::to_string(hist.size()) + (hist.size() == 1 ? " track" : " tracks"),
                                         {.font_size = 12.5f, .color = Color::from_rgb(0xA7A7AE)})
                                }
                            })
                        }
                    }),
                    !hist.empty()
                        ? Button({
                              .label = "Play All",
                              .height = 34.0f,
                              .corner_radius = 17.0f,
                              .font_size = 13.0f,
                              .weight = FontWeight::Bold,
                              .color = Color::from_rgb(0x1ED760),
                              .text_color = Color::from_rgb(0x000000),
                              .on_tap = [shared_hist]() {
                                  Provider<PlayerProvider>::of().play_queue_shared(shared_hist, 0);
                              }
                          })
                        : SizedBox({.width = 0.0f}),
                    !hist.empty()
                        ? Button({
                              .label = "Clear",
                              .height = 34.0f,
                              .corner_radius = 17.0f,
                              .font_size = 13.0f,
                              .weight = FontWeight::SemiBold,
                              .color = Color{255, 69, 58, 32},
                              .text_color = Color::from_rgb(0xFF453A),
                              .on_tap = []() {
                                  Provider<PlayerProvider>::of().clear_play_history();
                              }
                          })
                        : SizedBox({.width = 0.0f})
                }
            })
        }
    }));

    if (hist.empty()) {
        kids.push_back(Padding({
            .padding = EdgeInsets::symmetric(16.0f, 36.0f),
            .children = {
                Container({
                    .padding = EdgeInsets::all(24.0f),
                    .corner_radius = 16.0f,
                    .color = Color::from_rgb(0x18181B),
                    .children = {
                        Column({
                            .gap = 8.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                Icon(Icons.clock, {.size = 34.0f, .color = Color::from_rgb(0x8E8E93)}),
                                Text("No Listening History Yet", {.font_size = 16.5f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                                Text("Songs you play will appear here so you can jump right back in.",
                                     {.font_size = 13.0f, .color = Color::from_rgb(0xA7A7AE), .overflow = TextOverflow::Wrap})
                            }
                        })
                    }
                })
            }
        }));
    } else {
        std::vector<Widget> rows;
        rows.reserve(hist.size());
        for (size_t i = 0; i < hist.size(); ++i) {
            rows.push_back(build_track_row(hist[i], i + 1 < hist.size()));
        }
        kids.push_back(Padding({
            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
            .children = {
                Container({
                    .corner_radius = 14.0f,
                    .color = Color::from_rgb(0x18181B),
                    .children = {Column({.cross_axis = CrossAxisAlignment::Stretch, .children = std::move(rows)})}
                })
            }
        }));
    }

    return SafeArea(ScrollView({
        .key = "aeri_history_scroll",
        .gap = 16.0f,
        .padding = EdgeInsets{.left = 0.0f, .top = 12.0f, .right = 0.0f, .bottom = 148.0f},
        .children = std::move(kids)
    }), true, false);
}

} // namespace aeri
