#include "playlist_screen.hpp"

#include "../../shared_components/track_row.hpp"
#include "../../state/player_provider.hpp"

#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace aeri {

using namespace pixelzero;

namespace {

constexpr Color kSpotifyGreen = Color::from_rgb(0x1ED760);

struct PlaylistSelectionState {
    std::string active_playlist_id{};
    bool multi_select = false;
    std::unordered_set<std::string> selected_ids{};
};

PlaylistSelectionState& sel_state(const std::string& pid) {
    static PlaylistSelectionState s{};
    if (s.active_playlist_id != pid) {
        s.active_playlist_id = pid;
        s.multi_select = false;
        s.selected_ids.clear();
    }
    return s;
}

void open_rename_playlist_sheet(const std::string& playlist_id, const std::string& current_name) {
    auto buf = std::make_shared<std::string>(current_name);
    showModalBottomSheet([playlist_id, buf]() -> Widget {
        auto commit = [playlist_id, buf]() {
            if (!buf->empty()) {
                Provider<PlayerProvider>::of().rename_playlist(playlist_id, *buf);
                Navigator::pop();
            }
        };
        return DraggableScrollableSheet({
            .key = "rename_playlist_sheet",
            .title = "Rename Playlist",
            .height_fraction = MediaQuery::is_landscape() ? 0.76f : 0.40f,
            .is_dark = true,
            .ambient_start = Color::from_rgb(0x28282C),
            .ambient_end = Color::from_rgb(0x141416),
            .on_dismiss = []() { Navigator::pop(); },
            .children = {
                TextField({
                    .key = "rename_pl_input",
                    .text = *buf,
                    .placeholder = "Playlist name",
                    .leading_icon = Icons.edit,
                    .on_changed = [buf](const std::string& v) {
                        *buf = v;
                        Provider<PlayerProvider>::of().notify_listeners();
                    },
                    .on_submit = [commit](const std::string&) { commit(); }
                }),
                Button({
                    .label = "Save Name",
                    .height = 46.0f,
                    .corner_radius = 23.0f,
                    .font_size = 15.5f,
                    .weight = FontWeight::Bold,
                    .color = kSpotifyGreen,
                    .text_color = Color::from_rgb(0x000000),
                    .on_tap = commit
                })
            }
        });
    });
}

void open_add_songs_picker_sheet(const std::string& playlist_id, const std::string& playlist_name) {
    auto filter_q = std::make_shared<std::string>("");
    showModalBottomSheet([playlist_id, playlist_name, filter_q]() -> Widget {
        auto& player = Provider<PlayerProvider>::of();
        std::vector<Track> pool;
        std::unordered_set<std::string> seen;
        auto push_pool = [&](const std::vector<Track>& list) {
            for (const auto& t : list) {
                if (!t.id.empty() && seen.insert(t.id).second) pool.push_back(t);
            }
        };
        push_pool(player.live_tracks());
        push_pool(player.liked_tracks());
        push_pool(player.search_results());
        push_pool(player.downloaded_tracks());

        auto lower = [](std::string s) {
            for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        };
        std::string lq = lower(*filter_q);

        std::vector<Widget> kids;
        kids.push_back(TextField({
            .key = "add_songs_filter_input",
            .text = *filter_q,
            .placeholder = "Filter songs by title or artist...",
            .leading_icon = Icons.search,
            .on_changed = [filter_q](const std::string& v) {
                *filter_q = v;
                Provider<PlayerProvider>::of().notify_listeners();
            }
        }));

        for (const auto& t : pool) {
            if (!lq.empty() && lower(t.title).find(lq) == std::string::npos && lower(t.artist).find(lq) == std::string::npos) {
                continue;
            }
            bool in_pl = player.playlist_contains_track(playlist_id, t.id);
            Widget r = GestureDetector(
                GestureCallbacks{.on_tap = [playlist_id, t, in_pl]() {
                    auto& p = Provider<PlayerProvider>::of();
                    if (in_pl) p.remove_track_from_playlist(playlist_id, t.id);
                    else p.add_track_to_playlist(playlist_id, t);
                }},
                Container({
                    .padding = EdgeInsets::symmetric(10.0f, 8.0f),
                    .corner_radius = 10.0f,
                    .color = in_pl ? kSpotifyGreen.with_alpha(20) : Color{255, 255, 255, 10},
                    .children = {
                        Row({
                            .gap = 10.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                CachedNetworkImage({
                                    .url = t.artwork_url, .width = 44.0f, .height = 44.0f, .corner_radius = 6.0f,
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
                                }),
                                Container({
                                    .width = 28.0f, .height = 28.0f, .corner_radius = 14.0f,
                                    .border_width = in_pl ? 0.0f : 1.5f,
                                    .color = in_pl ? kSpotifyGreen : Color{0, 0, 0, 0},
                                    .border_color = Color{255, 255, 255, 110},
                                    .children = {Center(Icon(in_pl ? Icons.check : Icons.plus,
                                                             {.size = 15.0f, .color = in_pl ? Color::from_rgb(0x000000) : Color::from_rgb(0xFFFFFF)}))}
                                })
                            }
                        })
                    }
                })
            );
            r.jelly_press = true;
            kids.push_back(std::move(r));
        }

        return DraggableScrollableSheet({
            .key = "add_songs_to_playlist_sheet",
            .title = "Add to " + playlist_name,
            .height_fraction = MediaQuery::is_landscape() ? 0.90f : 0.80f,
            .is_dark = true,
            .ambient_start = Color::from_rgb(0x222226),
            .ambient_end = Color::from_rgb(0x121214),
            .on_dismiss = []() { Navigator::pop(); },
            .children = std::move(kids)
        });
    });
}

void open_playlist_menu_sheet(const std::string& playlist_id, const std::string& name) {
    showModalBottomSheet([playlist_id, name]() -> Widget {
        auto make_opt = [](IconData icon, const std::string& label, Color ic, std::function<void()> cb) {
            Widget w = GestureDetector(
                GestureCallbacks{.on_tap = std::move(cb)},
                Container({
                    .padding = EdgeInsets::symmetric(12.0f, 12.0f),
                    .corner_radius = 12.0f,
                    .color = Color{255, 255, 255, 10},
                    .children = {
                        Row({
                            .gap = 12.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                Icon(icon, {.size = 20.0f, .color = ic}),
                                Expanded({.flex = 1.0f, .children = {Text(label, {.font_size = 15.5f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF)})}})
                            }
                        })
                    }
                })
            );
            w.jelly_press = true;
            return w;
        };

        return DraggableScrollableSheet({
            .key = "playlist_more_menu_sheet",
            .title = name,
            .height_fraction = MediaQuery::is_landscape() ? 0.90f : 0.64f,
            .is_dark = true,
            .ambient_start = Color::from_rgb(0x222226),
            .ambient_end = Color::from_rgb(0x121214),
            .on_dismiss = []() { Navigator::pop(); },
            .children = {
                make_opt(Icons.edit, "Rename playlist", Color::from_rgb(0xFFFFFF), [playlist_id, name]() {
                    Navigator::pop();
                    open_rename_playlist_sheet(playlist_id, name);
                }),
                make_opt(Icons.arrow_down, "Sort by Title (A–Z)", Color::from_rgb(0xFFFFFF), [playlist_id]() {
                    Provider<PlayerProvider>::of().sort_playlist(playlist_id, 0);
                    Navigator::pop();
                }),
                make_opt(Icons.user, "Sort by Artist (A–Z)", Color::from_rgb(0xFFFFFF), [playlist_id]() {
                    Provider<PlayerProvider>::of().sort_playlist(playlist_id, 1);
                    Navigator::pop();
                }),
                make_opt(Icons.refresh_cw, "Reverse order", Color::from_rgb(0xFFFFFF), [playlist_id]() {
                    Provider<PlayerProvider>::of().sort_playlist(playlist_id, 2);
                    Navigator::pop();
                }),
                make_opt(Icons.list_music, "Duplicate playlist", kSpotifyGreen, [playlist_id]() {
                    Provider<PlayerProvider>::of().duplicate_playlist(playlist_id);
                    Navigator::pop();
                }),
                make_opt(Icons.trash, "Delete playlist", Color::from_rgb(0xFF453A), [playlist_id]() {
                    Provider<PlayerProvider>::of().delete_playlist(playlist_id);
                    Navigator::pop();
                    Navigator::pop();
                })
            }
        });
    });
}

} // namespace

Widget build_playlist_screen(const std::string& playlist_id) {
    auto& player = Provider<PlayerProvider>::of();
    const bool is_liked_col = (playlist_id == "__liked__");
    const bool is_dl_col    = (playlist_id == "__downloaded__");
    const bool is_custom    = (!is_liked_col && !is_dl_col);

    std::string title;
    std::vector<Track> tracks;
    Color bg_a = Color::from_rgb(0x2B2B32);
    Color bg_b = Color::from_rgb(0x121214);
    IconData hero_icon = Icons.list_music;

    if (is_liked_col) {
        title = "Liked Songs";
        tracks = player.liked_tracks();
        bg_a = Color::from_rgb(0x4C24D6);
        bg_b = Color::from_rgb(0x121214);
        hero_icon = Icons.heart;
    } else if (is_dl_col) {
        title = "Downloaded";
        tracks = player.downloaded_tracks();
        bg_a = Color::from_rgb(0x0F6E3B);
        bg_b = Color::from_rgb(0x121214);
        hero_icon = Icons.download;
    } else {
        for (const auto& pl : player.playlists()) {
            if (pl.id == playlist_id) {
                title = pl.name;
                tracks = pl.tracks;
                break;
            }
        }
        if (title.empty()) {
            return SafeArea(Center(Column({
                .gap = 12.0f,
                .cross_axis = CrossAxisAlignment::Center,
                .children = {
                    Icon(Icons.list_music, {.size = 44.0f, .color = Color::from_rgb(0x8E8E93)}),
                    Text("Playlist not found", {.font_size = 18.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                    Button({
                        .label = "Back to Library",
                        .height = 42.0f, .corner_radius = 21.0f,
                        .color = kSpotifyGreen, .text_color = Color::from_rgb(0x000000),
                        .on_tap = []() { Navigator::pop(); }
                    })
                }
            })), true, false);
        }
        if (!tracks.empty()) {
            auto [a, b] = CacheManager::instance().get_gradient_for_url(tracks[0].artwork_url, tracks[0].accent_a, tracks[0].accent_b);
            bg_a = a; bg_b = b;
        }
    }

    auto& st = sel_state(playlist_id);
    // Prune any selected IDs no longer in tracks
    {
        std::unordered_set<std::string> valid_ids;
        for (const auto& t : tracks) valid_ids.insert(t.id);
        for (auto it = st.selected_ids.begin(); it != st.selected_ids.end();) {
            if (!valid_ids.count(*it)) it = st.selected_ids.erase(it);
            else ++it;
        }
    }

    float total_sec = 0.0f;
    for (const auto& t : tracks) total_sec += (t.duration_sec > 0.0f ? t.duration_sec : 210.0f);
    int total_mins = std::max(0, static_cast<int>(total_sec / 60.0f));
    std::string meta_sub = std::to_string(tracks.size()) + (tracks.size() == 1 ? " song" : " songs");
    if (total_mins > 0) meta_sub += " • " + std::to_string(total_mins) + " min";

    std::vector<Widget> kids;

    // 1. Clean Top Bar (Back | Title / Selection Count | Add Songs | Multi-Select | More)
    std::vector<Widget> top_actions;
    if (st.multi_select) {
        bool all_selected = !tracks.empty() && st.selected_ids.size() == tracks.size();
        top_actions.push_back(TintedButton({
            .label = all_selected ? "Clear" : "Select All",
            .height = 32.0f,
            .accent = kSpotifyGreen,
            .is_dark = true,
            .on_tap = [playlist_id, tracks, all_selected]() {
                auto& s = sel_state(playlist_id);
                s.selected_ids.clear();
                if (!all_selected) {
                    for (const auto& t : tracks) s.selected_ids.insert(t.id);
                }
                Provider<PlayerProvider>::of().notify_listeners();
            }
        }));
        top_actions.push_back(Button({
            .label = "Done",
            .height = 32.0f,
            .corner_radius = 16.0f,
            .font_size = 13.0f,
            .weight = FontWeight::Bold,
            .color = kSpotifyGreen,
            .text_color = Color::from_rgb(0x000000),
            .on_tap = [playlist_id]() {
                auto& s = sel_state(playlist_id);
                s.multi_select = false;
                s.selected_ids.clear();
                Provider<PlayerProvider>::of().notify_listeners();
            }
        }));
    } else {
        if (is_custom) {
            top_actions.push_back(IconButton({
                .icon = Icons.plus,
                .width = 36.0f, .height = 36.0f,
                .color = Color{255, 255, 255, 20},
                .text_color = Color::from_rgb(0xFFFFFF),
                .on_tap = [playlist_id, title]() { open_add_songs_picker_sheet(playlist_id, title); }
            }));
        }
        if (!tracks.empty()) {
            top_actions.push_back(TintedButton({
                .label = "Select",
                .height = 34.0f,
                .accent = Color::from_rgb(0xFFFFFF),
                .is_dark = true,
                .on_tap = [playlist_id]() {
                    auto& s = sel_state(playlist_id);
                    s.multi_select = true;
                    s.selected_ids.clear();
                    Provider<PlayerProvider>::of().notify_listeners();
                }
            }));
        }
        if (is_custom) {
            top_actions.push_back(IconButton({
                .icon = Icons.more_horizontal,
                .width = 36.0f, .height = 36.0f,
                .color = Color{255, 255, 255, 20},
                .text_color = Color::from_rgb(0xFFFFFF),
                .on_tap = [playlist_id, title]() { open_playlist_menu_sheet(playlist_id, title); }
            }));
        }
    }

    std::vector<Widget> header_row_kids;
    header_row_kids.push_back(IconButton({
        .icon = Icons.chevron_left,
        .width = 38.0f, .height = 38.0f,
        .color = Color{0, 0, 0, 120},
        .text_color = Color::from_rgb(0xFFFFFF),
        .on_tap = [playlist_id]() {
            auto& s = sel_state(playlist_id);
            if (s.multi_select) {
                s.multi_select = false;
                s.selected_ids.clear();
                Provider<PlayerProvider>::of().notify_listeners();
            } else {
                Navigator::pop();
            }
        }
    }));
    header_row_kids.push_back(Expanded({
        .flex = 1.0f,
        .children = {
            Text(st.multi_select ? (std::to_string(st.selected_ids.size()) + " selected") : title, {
                .font_size = 17.5f,
                .weight = FontWeight::Bold,
                .color = Color::from_rgb(0xFFFFFF),
                .overflow = TextOverflow::Ellipsis,
                .max_lines = 1
            })
        }
    }));
    for (auto& act : top_actions) header_row_kids.push_back(std::move(act));

    kids.push_back(Padding({
        .padding = EdgeInsets::symmetric(12.0f, 0.0f),
        .children = {Row({.gap = 8.0f, .cross_axis = CrossAxisAlignment::Center, .children = std::move(header_row_kids)})}
    }));

    // 2. Spotify Hero Artwork + Play / Shuffle / Add Controls (compact in landscape!)
    std::string hero_art = tracks.empty() ? "" : tracks[0].artwork_url;
    if (!st.multi_select) {
        kids.push_back(Padding({
            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
            .children = {
                Container({
                    .padding = EdgeInsets::all(16.0f),
                    .corner_radius = 16.0f,
                    .color = bg_a,
                    .gradient_end = bg_b,
                    .gradient_angle_deg = 160.0f,
                    .children = {
                        Row({
                            .gap = 14.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                CachedNetworkImage({
                                    .url = hero_art,
                                    .width = MediaQuery::is_landscape() ? 92.0f : 112.0f,
                                    .height = MediaQuery::is_landscape() ? 92.0f : 112.0f,
                                    .corner_radius = 10.0f,
                                    .fallback_start = bg_a,
                                    .fallback_end = bg_b,
                                    .fallback_icon = hero_icon
                                }),
                                Expanded({
                                    .flex = 1.0f,
                                    .children = {
                                        Column({
                                            .gap = 6.0f,
                                            .cross_axis = CrossAxisAlignment::Stretch,
                                            .children = {
                                                Text(title, {.font_size = 21.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 2}),
                                                Text(meta_sub, {.font_size = 13.0f, .color = Color{255, 255, 255, 195}}),
                                                Row({
                                                    .gap = 10.0f,
                                                    .cross_axis = CrossAxisAlignment::Center,
                                                    .children = {
                                                        IconButton({
                                                            .icon = Icons.play,
                                                            .width = 46.0f, .height = 46.0f,
                                                            .color = kSpotifyGreen,
                                                            .text_color = Color::from_rgb(0x000000),
                                                            .on_tap = [tracks]() {
                                                                if (!tracks.empty()) Provider<PlayerProvider>::of().play_queue(tracks, 0);
                                                                else showToast("Add songs to play", Icons.music, kSpotifyGreen);
                                                            }
                                                        }),
                                                        IconButton({
                                                            .icon = Icons.shuffle,
                                                            .width = 40.0f, .height = 40.0f,
                                                            .color = Color{255, 255, 255, 22},
                                                            .text_color = player.shuffle_enabled() ? kSpotifyGreen : Color::from_rgb(0xFFFFFF),
                                                            .on_tap = [tracks]() {
                                                                auto& p = Provider<PlayerProvider>::of();
                                                                if (!p.shuffle_enabled()) p.toggle_shuffle();
                                                                if (!tracks.empty()) p.play_queue(tracks, 0);
                                                            }
                                                        }),
                                                        is_custom
                                                            ? Button({
                                                                  .label = "Add Songs",
                                                                  .icon = Icons.plus,
                                                                  .height = 38.0f,
                                                                  .corner_radius = 19.0f,
                                                                  .font_size = 13.0f,
                                                                  .weight = FontWeight::SemiBold,
                                                                  .color = Color{255, 255, 255, 24},
                                                                  .text_color = Color::from_rgb(0xFFFFFF),
                                                                  .on_tap = [playlist_id, title]() { open_add_songs_picker_sheet(playlist_id, title); }
                                                              })
                                                            : SizedBox({.width = 1.0f})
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
            }
        }));
    }

    // 3. MULTI-SELECT BULK ACTION BAR (Move | Copy/Add | New Playlist | Queue | Remove!)
    if (st.multi_select && !st.selected_ids.empty()) {
        std::vector<Track> selected_tracks;
        for (const auto& t : tracks) {
            if (st.selected_ids.count(t.id)) selected_tracks.push_back(t);
        }

        auto make_bulk_btn = [](IconData icon, const std::string& label, Color accent, std::function<void()> cb) {
            Widget b = GestureDetector(
                GestureCallbacks{.on_tap = std::move(cb)},
                Container({
                    .padding = EdgeInsets::symmetric(12.0f, 9.0f),
                    .corner_radius = 12.0f,
                    .border_width = 0.8f,
                    .color = accent.with_alpha(30),
                    .border_color = accent.with_alpha(96),
                    .children = {
                        Row({
                            .gap = 6.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                Icon(icon, {.size = 16.0f, .color = accent}),
                                Text(label, {.font_size = 12.5f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)})
                            }
                        })
                    }
                })
            );
            b.jelly_press = true;
            return b;
        };

        std::vector<Widget> bulk_btns;
        if (is_custom) {
            bulk_btns.push_back(make_bulk_btn(Icons.arrow_right, "Move to...", kSpotifyGreen, [playlist_id, selected_tracks]() {
                open_select_playlist_sheet(selected_tracks, playlist_id);
            }));
        }
        bulk_btns.push_back(make_bulk_btn(Icons.plus, "Add to...", Color::from_rgb(0x64D2FF), [selected_tracks]() {
            open_select_playlist_sheet(selected_tracks, "");
        }));
        bulk_btns.push_back(make_bulk_btn(Icons.list_music, "New Playlist", Color::from_rgb(0xBF5AF2), [playlist_id, selected_tracks]() {
            auto& s = sel_state(playlist_id);
            s.multi_select = false;
            s.selected_ids.clear();
            open_create_playlist_sheet(selected_tracks, "New playlist from " + std::to_string(selected_tracks.size()) + " songs");
        }));
        bulk_btns.push_back(make_bulk_btn(Icons.play, "Queue All", Color::from_rgb(0xFFFFFF), [playlist_id, selected_tracks]() {
            auto& p = Provider<PlayerProvider>::of();
            for (const auto& t : selected_tracks) p.add_to_queue(t);
            auto& s = sel_state(playlist_id);
            s.multi_select = false;
            s.selected_ids.clear();
            showToast("Added " + std::to_string(selected_tracks.size()) + " songs to queue", Icons.list_music, kSpotifyGreen);
        }));
        if (is_custom) {
            bulk_btns.push_back(make_bulk_btn(Icons.trash, "Remove", Color::from_rgb(0xFF453A), [playlist_id]() {
                auto& s = sel_state(playlist_id);
                auto ids = s.selected_ids;
                s.selected_ids.clear();
                s.multi_select = false;
                Provider<PlayerProvider>::of().remove_tracks_from_playlist(playlist_id, ids);
            }));
        }

        kids.push_back(ScrollView({
            .key = "playlist_bulk_actions_bar",
            .gap = 8.0f,
            .horizontal = true,
            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
            .children = std::move(bulk_btns)
        }));
    }

    // 4. Track List (Multi-Select Checkboxes OR Standard Playback + Reorder/Remove!)
    if (tracks.empty()) {
        kids.push_back(Padding({
            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
            .children = {
                Container({
                    .padding = EdgeInsets::all(24.0f),
                    .corner_radius = 16.0f,
                    .color = Color::from_rgb(0x18181B),
                    .children = {
                        Column({
                            .gap = 10.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                Icon(Icons.music, {.size = 36.0f, .color = Color::from_rgb(0x8E8E93)}),
                                Text("This playlist is empty", {.font_size = 17.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                                Text("Tap \"Add Songs\" to pick tracks from your feed, likes, or search.",
                                     {.font_size = 13.5f, .color = Color::from_rgb(0xA7A7AE), .overflow = TextOverflow::Wrap}),
                                is_custom
                                    ? Button({
                                          .label = "Add Songs",
                                          .icon = Icons.plus,
                                          .height = 44.0f, .corner_radius = 22.0f,
                                          .font_size = 15.0f, .weight = FontWeight::Bold,
                                          .color = kSpotifyGreen, .text_color = Color::from_rgb(0x000000),
                                          .on_tap = [playlist_id, title]() { open_add_songs_picker_sheet(playlist_id, title); }
                                      })
                                    : SizedBox({.height = 1.0f})
                            }
                        })
                    }
                })
            }
        }));
    } else {
        std::vector<Widget> rows;
        rows.reserve(tracks.size());
        auto shared_tracks = std::make_shared<const std::vector<Track>>(tracks);
        const std::string cur_id = player.current_track().id;
        for (size_t i = 0; i < tracks.size(); ++i) {
            const auto& t = tracks[i];
            const bool selected = st.selected_ids.count(t.id) > 0;
            const bool is_cur = (t.id == cur_id);

            Widget row_content = GestureDetector(
                GestureCallbacks{.on_tap = [playlist_id, shared_tracks, i, tid = t.id]() {
                    auto& s = sel_state(playlist_id);
                    if (s.multi_select) {
                        if (s.selected_ids.count(tid)) s.selected_ids.erase(tid);
                        else s.selected_ids.insert(tid);
                        Provider<PlayerProvider>::of().notify_listeners();
                    } else {
                        Provider<PlayerProvider>::of().play_queue_shared(shared_tracks, i);
                    }
                }},
                Container({
                    .padding = EdgeInsets::symmetric(10.0f, 8.0f),
                    .corner_radius = 10.0f,
                    .color = selected ? kSpotifyGreen.with_alpha(26) : Color{0, 0, 0, 0},
                    .children = {
                        Row({
                            .gap = 10.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                st.multi_select
                                    ? Container({
                                          .width = 24.0f, .height = 24.0f, .corner_radius = 12.0f,
                                          .border_width = selected ? 0.0f : 1.5f,
                                          .color = selected ? kSpotifyGreen : Color{0, 0, 0, 0},
                                          .border_color = Color{255, 255, 255, 110},
                                          .children = {selected ? Center(Icon(Icons.check, {.size = 14.0f, .color = Color::from_rgb(0x000000)})) : SizedBox({.width = 1.0f})}
                                      })
                                    : SizedBox({.width = 0.0f}),
                                CachedNetworkImage({
                                    .url = t.artwork_url, .width = 48.0f, .height = 48.0f, .corner_radius = 6.0f,
                                    .fallback_start = t.accent_a, .fallback_end = t.accent_b, .fallback_icon = Icons.music
                                }),
                                Expanded({
                                    .flex = 1.0f,
                                    .children = {
                                        Column({
                                            .gap = 2.0f,
                                            .cross_axis = CrossAxisAlignment::Stretch,
                                            .children = {
                                                Text(t.title, {.font_size = 15.0f, .weight = FontWeight::SemiBold, .color = is_cur ? kSpotifyGreen : Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                                Text(t.artist, {.font_size = 12.5f, .color = Color::from_rgb(0xA7A7AE), .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                            }
                                        })
                                    }
                                }),
                                st.multi_select
                                    ? SizedBox({.width = 0.0f})
                                    : Row({
                                          .gap = 4.0f,
                                          .cross_axis = CrossAxisAlignment::Center,
                                          .children = {
                                              (is_custom && i > 0)
                                                  ? IconButton({
                                                        .icon = Icons.chevron_up,
                                                        .width = 28.0f, .height = 28.0f,
                                                        .color = Color{255, 255, 255, 12},
                                                        .text_color = Color::from_rgb(0xAEAEB2),
                                                        .on_tap = [playlist_id, i]() { Provider<PlayerProvider>::of().reorder_playlist_track(playlist_id, i, i - 1); }
                                                    })
                                                  : SizedBox({.width = 0.0f}),
                                              is_custom
                                                  ? IconButton({
                                                        .icon = Icons.x,
                                                        .width = 28.0f, .height = 28.0f,
                                                        .color = Color{255, 69, 58, 22},
                                                        .text_color = Color::from_rgb(0xFF453A),
                                                        .on_tap = [playlist_id, tid = t.id]() { Provider<PlayerProvider>::of().remove_track_from_playlist(playlist_id, tid); }
                                                    })
                                                  : SizedBox({.width = 0.0f}),
                                              IconButton({
                                                  .icon = Icons.more_horizontal,
                                                  .width = 32.0f, .height = 32.0f,
                                                  .color = Color{255, 255, 255, 14},
                                                  .text_color = Color::from_rgb(0xD1D1D6),
                                                  .on_tap = [t]() { open_track_options_sheet(t); }
                                              })
                                          }
                                      })
                            }
                        })
                    }
                })
            );
            row_content.jelly_press = true;
            rows.push_back(std::move(row_content));
        }
        kids.push_back(Padding({
            .padding = EdgeInsets::symmetric(12.0f, 0.0f),
            .children = {
                Container({
                    .corner_radius = 14.0f,
                    .color = Color::from_rgb(0x18181B),
                    .children = {Column({.gap = 2.0f, .cross_axis = CrossAxisAlignment::Stretch, .children = std::move(rows)})}
                })
            }
        }));
    }

    return SafeArea(ScrollView({
        .key = "spotify_playlist_detail_" + playlist_id,
        .gap = 14.0f,
        .padding = EdgeInsets{.left = 0.0f, .top = 10.0f, .right = 0.0f, .bottom = 148.0f},
        .children = std::move(kids)
    }), true, false);
}

} // namespace aeri
