#include "track_row.hpp"

#include "../state/player_provider.hpp"

#include <unordered_set>

namespace aeri {

using namespace pixelzero;

namespace {

constexpr Color kSpotifyGreen = Color::from_rgb(0x1ED760);
constexpr Color kSheetBgTop   = Color::from_rgb(0x222226);
constexpr Color kSheetBgBot   = Color::from_rgb(0x121214);

Widget build_sheet_action_row(IconData icon,
                              const std::string& title,
                              const std::string& subtitle,
                              Color icon_color,
                              std::function<void()> on_tap,
                              Color icon_bg = Color{255, 255, 255, 18}) {
    std::vector<Widget> texts;
    texts.push_back(Text(title, {
        .font_size = 15.5f,
        .weight = FontWeight::SemiBold,
        .color = Color::from_rgb(0xFFFFFF),
        .overflow = TextOverflow::Ellipsis,
        .max_lines = 1
    }));
    if (!subtitle.empty()) {
        texts.push_back(Text(subtitle, {
            .font_size = 12.5f,
            .color = Color::from_rgb(0xA7A7AE),
            .overflow = TextOverflow::Ellipsis,
            .max_lines = 1
        }));
    }

    Widget row = GestureDetector(
        GestureCallbacks{.on_tap = std::move(on_tap)},
        Container({
            .padding = EdgeInsets::symmetric(12.0f, 10.0f),
            .corner_radius = 12.0f,
            .color = Color{255, 255, 255, 10},
            .children = {
                Row({
                    .gap = 14.0f,
                    .cross_axis = CrossAxisAlignment::Center,
                    .children = {
                        Container({
                            .width = 40.0f,
                            .height = 40.0f,
                            .corner_radius = 20.0f,
                            .color = icon_bg,
                            .children = {Center(Icon(icon, {.size = 20.0f, .color = icon_color}))}
                        }),
                        Expanded({
                            .flex = 1.0f,
                            .children = {
                                Column({
                                    .gap = 2.0f,
                                    .cross_axis = CrossAxisAlignment::Stretch,
                                    .children = std::move(texts)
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
    return row;
}

} // namespace

void open_create_playlist_sheet(std::vector<Track> initial_tracks, std::string heading) {
    auto name_buf = std::make_shared<std::string>("");
    auto tracks_ptr = std::make_shared<std::vector<Track>>(std::move(initial_tracks));
    showModalBottomSheet([name_buf, tracks_ptr, heading = std::move(heading)]() -> Widget {
        std::string sub = tracks_ptr->empty()
            ? "You can add songs anytime from Home, Search, or Library."
            : ("Will include " + std::to_string(tracks_ptr->size()) +
               (tracks_ptr->size() == 1 ? " selected song." : " selected songs."));

        auto commit = [name_buf, tracks_ptr]() {
            if (name_buf->empty()) {
                showToast("Enter a playlist name first", Icons.info, Color::from_rgb(0xFF9F0A));
                return;
            }
            auto& p = Provider<PlayerProvider>::of();
            std::string pid;
            if (tracks_ptr->empty()) {
                p.create_playlist(*name_buf);
            } else {
                pid = p.create_playlist_with_tracks(*name_buf, *tracks_ptr);
            }
            *name_buf = "";
            Navigator::pop();
            if (!pid.empty()) {
                Navigator::push("/playlist", pid);
            }
        };

        return DraggableScrollableSheet({
            .key = "spotify_create_playlist_sheet",
            .title = heading,
            .height_fraction = MediaQuery::is_landscape() ? 0.78f : 0.44f,
            .is_dark = true,
            .ambient_start = Color::from_rgb(0x2C2C30),
            .ambient_end = Color::from_rgb(0x141416),
            .on_dismiss = []() { Navigator::pop(); },
            .children = {
                Text(sub, {.font_size = 13.5f, .color = Color::from_rgb(0xAEAEB2), .overflow = TextOverflow::Wrap}),
                TextField({
                    .key = "spotify_new_playlist_input",
                    .text = *name_buf,
                    .placeholder = "My playlist",
                    .leading_icon = Icons.list_music,
                    .on_changed = [name_buf](const std::string& v) {
                        *name_buf = v;
                        Provider<PlayerProvider>::of().notify_listeners();
                    },
                    .on_submit = [commit](const std::string&) { commit(); }
                }),
                Row({
                    .gap = 12.0f,
                    .children = {
                        Expanded({
                            .flex = 1.0f,
                            .children = {
                                Button({
                                    .label = "Cancel",
                                    .height = 46.0f,
                                    .corner_radius = 23.0f,
                                    .font_size = 15.0f,
                                    .weight = FontWeight::SemiBold,
                                    .color = Color{255, 255, 255, 18},
                                    .text_color = Color::from_rgb(0xFFFFFF),
                                    .on_tap = []() { Navigator::pop(); }
                                })
                            }
                        }),
                        Expanded({
                            .flex = 1.0f,
                            .children = {
                                Button({
                                    .label = "Create",
                                    .height = 46.0f,
                                    .corner_radius = 23.0f,
                                    .font_size = 15.5f,
                                    .weight = FontWeight::Bold,
                                    .color = kSpotifyGreen,
                                    .text_color = Color::from_rgb(0x000000),
                                    .on_tap = commit
                                })
                            }
                        })
                    }
                })
            }
        });
    });
}

void open_select_playlist_sheet(std::vector<Track> tracks, std::string move_from_playlist_id) {
    auto tracks_ptr = std::make_shared<std::vector<Track>>(std::move(tracks));
    showModalBottomSheet([tracks_ptr, move_from = std::move(move_from_playlist_id)]() -> Widget {
        auto& player = Provider<PlayerProvider>::of();
        auto playlists = player.playlists();
        const bool is_move = !move_from.empty();

        std::vector<Widget> items;
        items.push_back(Button({
            .label = is_move ? "New Playlist (Move Selection)" : "New Playlist",
            .icon = Icons.plus,
            .height = 46.0f,
            .corner_radius = 23.0f,
            .font_size = 15.0f,
            .weight = FontWeight::Bold,
            .color = kSpotifyGreen,
            .text_color = Color::from_rgb(0x000000),
            .on_tap = [tracks_ptr, move_from]() {
                if (!move_from.empty()) {
                    std::unordered_set<std::string> ids;
                    for (const auto& t : *tracks_ptr) ids.insert(t.id);
                    Provider<PlayerProvider>::of().remove_tracks_from_playlist(move_from, ids);
                }
                Navigator::pop();
                open_create_playlist_sheet(*tracks_ptr, "New playlist from selection");
            }
        }));

        bool any_target = false;
        for (const auto& pl : playlists) {
            if (is_move && pl.id == move_from) continue;
            any_target = true;
            std::string art_url = pl.tracks.empty() ? "" : pl.tracks[0].artwork_url;
            bool already_in = (!is_move && tracks_ptr->size() == 1 && player.playlist_contains_track(pl.id, (*tracks_ptr)[0].id));

            Widget row = GestureDetector(
                GestureCallbacks{.on_tap = [pid = pl.id, tracks_ptr, move_from, already_in]() {
                    auto& p = Provider<PlayerProvider>::of();
                    if (!move_from.empty()) {
                        std::unordered_set<std::string> ids;
                        for (const auto& t : *tracks_ptr) ids.insert(t.id);
                        p.move_tracks_to_playlist(move_from, pid, ids);
                        Navigator::pop();
                    } else if (already_in && tracks_ptr->size() == 1) {
                        p.remove_track_from_playlist(pid, (*tracks_ptr)[0].id);
                        showToast("Removed from playlist", Icons.check, Color::from_rgb(0xAEAEB2));
                    } else {
                        p.add_tracks_to_playlist(pid, *tracks_ptr);
                        Navigator::pop();
                    }
                }},
                Container({
                    .padding = EdgeInsets::symmetric(12.0f, 10.0f),
                    .corner_radius = 12.0f,
                    .color = Color{255, 255, 255, 12},
                    .children = {
                        Row({
                            .gap = 12.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                CachedNetworkImage({
                                    .url = art_url,
                                    .width = 46.0f,
                                    .height = 46.0f,
                                    .corner_radius = 8.0f,
                                    .fallback_start = Color::from_rgb(0x2A2A2E),
                                    .fallback_end = Color::from_rgb(0x161618),
                                    .fallback_icon = Icons.list_music
                                }),
                                Expanded({
                                    .flex = 1.0f,
                                    .children = {
                                        Column({
                                            .gap = 2.0f,
                                            .cross_axis = CrossAxisAlignment::Stretch,
                                            .children = {
                                                Text(pl.name, {.font_size = 15.5f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                                Text(std::to_string(pl.tracks.size()) + (pl.tracks.size() == 1 ? " song" : " songs"),
                                                     {.font_size = 12.5f, .color = Color::from_rgb(0xA7A7AE)})
                                            }
                                        })
                                    }
                                }),
                                Container({
                                    .width = 28.0f,
                                    .height = 28.0f,
                                    .corner_radius = 14.0f,
                                    .border_width = already_in ? 0.0f : 1.5f,
                                    .color = already_in ? kSpotifyGreen : Color{0, 0, 0, 0},
                                    .border_color = Color{255, 255, 255, 90},
                                    .children = {Center(Icon(already_in ? Icons.check : Icons.plus,
                                                             {.size = 15.0f, .color = already_in ? Color::from_rgb(0x000000) : Color::from_rgb(0xFFFFFF)}))}
                                })
                            }
                        })
                    }
                })
            );
            row.jelly_press = true;
            items.push_back(std::move(row));
        }

        if (!any_target) {
            items.push_back(Container({
                .padding = EdgeInsets::all(18.0f),
                .corner_radius = 14.0f,
                .color = Color{255, 255, 255, 10},
                .children = {
                    Text(is_move ? "Create another playlist above to move these songs into it."
                                 : "No playlists yet. Tap \"New Playlist\" above to create one!",
                         {.font_size = 13.5f, .color = Color::from_rgb(0xAEAEB2), .overflow = TextOverflow::Wrap})
                }
            }));
        }

        return DraggableScrollableSheet({
            .key = is_move ? "move_to_playlist_sheet" : "select_playlist_sheet",
            .title = is_move ? "Move to Playlist" : "Add to Playlist",
            .height_fraction = MediaQuery::is_landscape() ? 0.88f : 0.66f,
            .is_dark = true,
            .ambient_start = kSheetBgTop,
            .ambient_end = kSheetBgBot,
            .on_dismiss = []() { Navigator::pop(); },
            .children = std::move(items)
        });
    });
}

void open_track_options_sheet(const Track& track) {
    showModalBottomSheet([track]() -> Widget {
        auto& player = Provider<PlayerProvider>::of();
        const bool liked = player.is_liked(track.id);
        const float sleep_rem = player.sleep_timer_remaining_sec();
        auto [art_a, art_b] = CacheManager::instance().get_gradient_for_url(track.artwork_url, track.accent_a, track.accent_b);

        std::vector<Widget> items;
        // Track header card
        items.push_back(Row({
            .gap = 12.0f,
            .cross_axis = CrossAxisAlignment::Center,
            .children = {
                CachedNetworkImage({
                    .url = track.artwork_url,
                    .width = 52.0f,
                    .height = 52.0f,
                    .corner_radius = 8.0f,
                    .fallback_start = art_a,
                    .fallback_end = art_b,
                    .fallback_icon = Icons.music
                }),
                Expanded({
                    .flex = 1.0f,
                    .children = {
                        Column({
                            .gap = 3.0f,
                            .cross_axis = CrossAxisAlignment::Stretch,
                            .children = {
                                Text(track.title, {.font_size = 16.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                Text(track.artist + (track.album.empty() ? "" : (" • " + track.album)),
                                     {.font_size = 13.0f, .color = Color::from_rgb(0xA7A7AE), .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                            }
                        })
                    }
                })
            }
        }));

        items.push_back(Divider(Color{255, 255, 255, 20}));

        // 1. Add to Playlist (opens dedicated Select Playlist sheet — never dumps all playlists inline!)
        items.push_back(build_sheet_action_row(
            Icons.plus,
            "Add to playlist",
            "Choose a playlist or create a new one",
            kSpotifyGreen,
            [track]() {
                Navigator::pop();
                open_select_playlist_sheet({track});
            },
            kSpotifyGreen.with_alpha(32)));

        // 2. Like / Unlike
        items.push_back(build_sheet_action_row(
            liked ? Icons.check_circle : Icons.heart,
            liked ? "Remove from Liked Songs" : "Add to Liked Songs",
            liked ? "Saved in your Liked Songs" : "Quick access in Your Library",
            liked ? kSpotifyGreen : Color::from_rgb(0xFFFFFF),
            [track]() {
                Provider<PlayerProvider>::of().toggle_like(track);
                Navigator::pop();
            }));

        const auto profile = player.taste();
        auto feedback = [&](const std::string& label, const std::string& subtitle, auto change) {
            items.push_back(build_sheet_action_row(Icons.music,label,subtitle,kSpotifyGreen,[change](){
                Provider<PlayerProvider>::of().edit_taste(change);
                Navigator::pop();
            }));
        };
        feedback(profile.more.contains(track.id) ? "Undo more like this" : "More like this",
            "Favor this artist in your mix",[track](Taste& t){
                if (!t.more.erase(track.id)) { t.more.insert(track.id); t.hidden.erase(track.id);
                    t.preferred_artists[track.id] = track.artist;
                } else t.preferred_artists.erase(track.id);
            });
        feedback(profile.hidden.contains(track.id) ? "Allow this song" : "Not interested",
            "Change recommendations only",[track](Taste& t){
                if (!t.hidden.erase(track.id)) { t.hidden.insert(track.id); t.more.erase(track.id); t.preferred_artists.erase(track.id); }
            });
        if (!track.artist.empty()) feedback(profile.blocked.contains(track.artist) ? "Allow artist" : "Hide artist",
            track.artist,[track](Taste& t){
                if (!t.blocked.erase(track.artist)) t.blocked.insert(track.artist);
            });

        // 3. Play Next
        items.push_back(build_sheet_action_row(
            Icons.skip_forward,
            "Play next",
            "Insert right after current track",
            Color::from_rgb(0xFFFFFF),
            [track]() {
                Provider<PlayerProvider>::of().play_next(track);
                Navigator::pop();
            }));

        // 4. Add to Queue
        items.push_back(build_sheet_action_row(
            Icons.list_music,
            "Add to queue",
            "Append to the end of Up Next",
            Color::from_rgb(0xFFFFFF),
            [track]() {
                Provider<PlayerProvider>::of().add_to_queue(track);
                Navigator::pop();
            }));

        // 5. Start Song Radio
        items.push_back(build_sheet_action_row(
            Icons.radio,
            "Go to song radio",
            "Build a queue of matching tracks",
            Color::from_rgb(0xFFFFFF),
            [track]() {
                auto& p = Provider<PlayerProvider>::of();
                p.play_track(track);
                p.refresh_radio_queue();
                Navigator::pop();
            }));

        // 6. Go to Artist
        if (!track.artist.empty()) {
            items.push_back(build_sheet_action_row(
                Icons.user,
                "Go to artist",
                track.artist,
                Color::from_rgb(0xFFFFFF),
                [artist = track.artist]() {
                    Navigator::pop();
                    Navigator::push("/artist", artist);
                }));
        }

        // 7. Sleep Timer
        items.push_back(build_sheet_action_row(
            Icons.clock,
            sleep_rem > 0.0f ? ("Cancel Sleep Timer (" + PlayerProvider::format_time(sleep_rem) + ")") : "Sleep timer (30 min)",
            sleep_rem > 0.0f ? "Tap to turn off active timer" : "Auto-pause playback after 30 minutes",
            sleep_rem > 0.0f ? Color::from_rgb(0xFF9F0A) : Color::from_rgb(0xFFFFFF),
            [sleep_rem]() {
                Provider<PlayerProvider>::of().set_sleep_timer_minutes(sleep_rem > 0.0f ? 0 : 30);
                Navigator::pop();
            }));

        return DraggableScrollableSheet({
            .key = "spotify_track_options_sheet",
            .title = "",
            .height_fraction = MediaQuery::is_landscape() ? 0.90f : 0.72f,
            .is_dark = true,
            .ambient_start = kSheetBgTop,
            .ambient_end = kSheetBgBot,
            .on_dismiss = []() { Navigator::pop(); },
            .children = std::move(items)
        });
    });
}

void open_spotify_create_sheet() {
    showModalBottomSheet([]() -> Widget {
        auto& player = Provider<PlayerProvider>::of();
        auto q = player.queue();
        auto liked = player.liked_tracks();

        return DraggableScrollableSheet({
            .key = "spotify_create_menu_sheet",
            .title = "Create",
            .height_fraction = MediaQuery::is_landscape() ? 0.86f : 0.56f,
            .is_dark = true,
            .ambient_start = kSheetBgTop,
            .ambient_end = kSheetBgBot,
            .on_dismiss = []() { Navigator::pop(); },
            .children = {
                build_sheet_action_row(
                    Icons.music,
                    "Playlist",
                    "Create a playlist with songs",
                    Color::from_rgb(0xFFFFFF),
                    []() {
                        Navigator::pop();
                        open_create_playlist_sheet();
                    }),
                build_sheet_action_row(
                    Icons.list_music,
                    "Save Queue as Playlist",
                    std::to_string(q.size()) + " tracks currently in queue",
                    kSpotifyGreen,
                    [q]() {
                        Navigator::pop();
                        if (q.empty()) {
                            showToast("Play a song first to build a queue", Icons.info, Color::from_rgb(0xFF9F0A));
                        } else {
                            open_create_playlist_sheet(q, "Save queue as playlist");
                        }
                    },
                    kSpotifyGreen.with_alpha(30)),
                build_sheet_action_row(
                    Icons.heart,
                    "Mix from Liked Songs",
                    std::to_string(liked.size()) + " liked tracks",
                    Color::from_rgb(0xBF5AF2),
                    [liked]() {
                        Navigator::pop();
                        if (liked.empty()) {
                            showToast("Like a few songs first", Icons.heart, Color::from_rgb(0xBF5AF2));
                        } else {
                            open_create_playlist_sheet(liked, "Name your Liked mix");
                        }
                    },
                    Color::from_rgb(0xBF5AF2).with_alpha(34)),
                build_sheet_action_row(
                    Icons.download,
                    "Offline Library",
                    "Browse cached tracks ready offline",
                    Color::from_rgb(0x64D2FF),
                    []() {
                        Navigator::pop();
                        if (Navigator::current_route() != "/") {
                            Navigator::push_and_remove_until("/", [](const std::string&) { return false; });
                        }
                        Provider<PlayerProvider>::of().set_active_tab(2);
                    },
                    Color::from_rgb(0x64D2FF).with_alpha(30))
            }
        });
    });
}

Widget build_track_row(const Track& track, bool show_divider) {
    auto& player = Provider<PlayerProvider>::of();
    const bool is_current = (player.current_track().id == track.id);
    const bool liked = player.is_liked(track.id);
    const bool offline = player.is_downloaded(track.id);

    auto [art_a, art_b] = CacheManager::instance().get_gradient_for_url(track.artwork_url, track.accent_a, track.accent_b);

    Widget play_area = GestureDetector(
        GestureCallbacks{.on_tap = [track]() {
            Provider<PlayerProvider>::of().play_track(track);
        }},
        Row({
            .gap = 12.0f,
            .cross_axis = CrossAxisAlignment::Center,
            .children = {
                CachedNetworkImage({
                    .url = track.artwork_url,
                    .width = 48.0f,
                    .height = 48.0f,
                    .corner_radius = 6.0f,
                    .fallback_start = art_a,
                    .fallback_end = art_b,
                    .fallback_icon = is_current ? Icons.volume : Icons.music
                }),
                Expanded({
                    .flex = 1.0f,
                    .children = {
                        Column({
                            .gap = 2.0f,
                            .cross_axis = CrossAxisAlignment::Stretch,
                            .children = {
                                Text(track.title, {
                                    .font_size = 15.0f,
                                    .weight = FontWeight::SemiBold,
                                    .color = is_current ? kSpotifyGreen : Color::from_rgb(0xFFFFFF),
                                    .overflow = TextOverflow::Ellipsis,
                                    .max_lines = 1
                                }),
                                Row({
                                    .gap = 5.0f,
                                    .cross_axis = CrossAxisAlignment::Center,
                                    .children = {
                                        offline
                                            ? Container({
                                                  .width = 14.0f,
                                                  .height = 14.0f,
                                                  .corner_radius = 7.0f,
                                                  .color = kSpotifyGreen,
                                                  .children = {Center(Icon(Icons.download, {.size = 9.0f, .color = Color::from_rgb(0x000000)}))}
                                              })
                                            : SizedBox({.width = 0.0f}),
                                        Expanded({
                                            .flex = 1.0f,
                                            .children = {
                                                Text(track.artist, {
                                                    .font_size = 12.5f,
                                                    .color = Color::from_rgb(0xA7A7AE),
                                                    .overflow = TextOverflow::Ellipsis,
                                                    .max_lines = 1
                                                })
                                            }
                                        })
                                    }
                                })
                            }
                        })
                    }
                })
            }
        })
    );
    play_area.jelly_press = true;

    std::vector<Widget> col_kids;
    col_kids.push_back(Padding({
        .padding = EdgeInsets{.left = 10.0f, .top = 7.0f, .right = 8.0f, .bottom = 7.0f},
        .children = {
            Row({
                .gap = 8.0f,
                .cross_axis = CrossAxisAlignment::Center,
                .children = {
                    Expanded({.flex = 1.0f, .children = {std::move(play_area)}}),
                    IconButton({
                        .icon = Icons.heart,
                        .width = 32.0f,
                        .height = 32.0f,
                        .color = Color{0, 0, 0, 0},
                        .text_color = liked ? kSpotifyGreen : Color::from_rgb(0xA7A7AE),
                        .on_tap = [track]() { Provider<PlayerProvider>::of().toggle_like(track); }
                    }),
                    IconButton({
                        .icon = Icons.more_horizontal,
                        .width = 34.0f,
                        .height = 34.0f,
                        .color = Color{255, 255, 255, 16},
                        .text_color = Color::from_rgb(0xD1D1D6),
                        .on_tap = [track]() { open_track_options_sheet(track); }
                    })
                }
            })
        }
    }));

    if (show_divider) {
        col_kids.push_back(Padding({
            .padding = EdgeInsets{.left = 70.0f, .right = 12.0f},
            .children = {Divider(Color{255, 255, 255, 16})}
        }));
    }

    return Column({.cross_axis = CrossAxisAlignment::Stretch, .children = std::move(col_kids)});
}

} // namespace aeri
