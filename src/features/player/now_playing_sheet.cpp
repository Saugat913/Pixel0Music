#include "now_playing_sheet.hpp"

#include "../../shared_components/track_row.hpp"
#include "../../state/player_provider.hpp"

#include <pixelzero/base.hpp>

#include <cmath>

namespace aeri {

using namespace pixelzero;

void open_now_playing_sheet() {
    auto expanded = std::make_shared<bool>(true);
    // 0 = Cover Art, 1 = Auto-Centered Line-to-Line Lyrics, 2 = Playing Next Queue
    auto view_mode = std::make_shared<int>(0);

    showModalBottomSheet([expanded, view_mode]() -> Widget {
        auto& player = Provider<PlayerProvider>::of();
        const auto track = player.current_track();
        const bool playing = player.is_playing();
        const bool buffering = player.is_buffering();
        const bool liked = player.is_liked(track.id);
        const size_t active_line = player.active_lyric_index();

        // Real thumbnail-extracted harmonious ambient gradient (NEVER random!)
        auto [ambient_top, ambient_bot] = CacheManager::instance().get_gradient_for_url(
            track.artwork_url, track.accent_a, track.accent_b);

        // Album-harmonized soft pearl button + rich deep tint glyph (never harsh pure black-on-white!)
        Color play_glyph_c{
            static_cast<uint8_t>(std::min(58, static_cast<int>(ambient_top.r) / 2 + 16)),
            static_cast<uint8_t>(std::min(58, static_cast<int>(ambient_top.g) / 2 + 16)),
            static_cast<uint8_t>(std::min(66, static_cast<int>(ambient_top.b) / 2 + 18)),
            255
        };
        Color play_btn_bg{248, 248, 252, 255};

        auto build_play_bucket_btn = [playing, buffering, play_glyph_c, play_btn_bg](float btn_size, std::string key) -> Widget {
            Widget icon_w = buffering
                ? Icon(Icons.loader, {
                      .key = key + "_spin",
                      .size = btn_size * 0.44f,
                      .stroke_width = 2.4f,
                      .color = play_glyph_c
                  })
                : Icon(playing ? Icons.pause : Icons.play, {
                      .key = key + "_glyph",
                      .size = btn_size * 0.43f,
                      .stroke_width = 2.5f,
                      .color = play_glyph_c
                  });
            icon_w.icon_spin = buffering;

            Widget btn = Container({
                .key = std::move(key),
                .width = btn_size,
                .height = btn_size,
                .corner_radius = btn_size * 0.5f,
                .color = play_btn_bg,
                .children = {Center(std::move(icon_w))}
            });
            btn.jelly_press = true;
            return GestureDetector(
                GestureCallbacks{.on_tap = [buffering]() {
                    if (!buffering) Provider<PlayerProvider>::of().toggle_play_pause();
                }},
                std::move(btn));
        };

        auto build_compact_header = [&]() -> Widget {
            return Row({
                .gap = 14.0f,
                .cross_axis = CrossAxisAlignment::Center,
                .children = {
                    Hero("now_playing_art", CachedNetworkImage({
                        .url = track.artwork_url,
                        .width = 52.0f, .height = 52.0f, .corner_radius = 10.0f,
                        .fallback_start = ambient_bot, .fallback_end = ambient_top,
                        .fallback_icon = Icons.disc
                    })),
                    Expanded({
                        .flex = 1.0f,
                        .children = {
                            Column({
                                .gap = 3.0f,
                                .cross_axis = CrossAxisAlignment::Stretch,
                                .children = {
                                    Text(track.title, {.font_size = 16.5f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                    Text(track.artist, {.font_size = 14.0f, .weight = FontWeight::Regular, .color = Color{255, 255, 255, 190}, .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                }
                            })
                        }
                    }),
                    IconButton({
                        .icon = Icons.heart,
                        .width = 38.0f, .height = 38.0f,
                        .color = Color{255, 255, 255, 24},
                        .text_color = liked ? Color::from_rgb(0xFA2D48) : Color::from_rgb(0xFFFFFF),
                        .on_tap = [track]() { Provider<PlayerProvider>::of().toggle_like(track); }
                    })
                }
            });
        };

        // Keep the transport and utility row above the fold in short windows.
        // The title bar is outside the sheet, but included in desktop MediaQuery.
        const float available = MediaQuery::of().height - (MediaQuery::is_desktop() ? 40.0f : 0.0f);
        const float stage_height = std::clamp(0.94f * available - 412.0f, 112.0f, 412.0f);
        const float viewport = stage_height - 68.0f;
        std::vector<Widget> stage_body;

        if (*view_mode == 1) {
            // MODE 1: Synced 480ms Cubic-Bezier Mobile Lyrics — constant base size + synchronized GPU scale, fade & center-scroll!
            stage_body.push_back(build_compact_header());

            const float kViewportH = viewport;
            constexpr float kGap = 24.0f;

            std::vector<Widget> lyric_widgets;
            lyric_widgets.reserve(track.lyrics.size());
            for (size_t i = 0; i < track.lyrics.size(); ++i) {
                const bool is_active = (i == active_line);
                const size_t dist = (i >= active_line) ? (i - active_line) : (active_line - i);
                // Constant 30.0sp base layout size -> ZERO reflow jump! Active/inactive scale & fade animate in 100% sync with scroll!
                const float target_opacity = is_active
                    ? 1.0f
                    : (dist == 1 ? 0.28f : (dist == 2 ? 0.17f : 0.10f));
                const float target_scale = is_active ? 1.0f : (dist == 1 ? 0.78f : 0.72f);

                Widget txt = Text(track.lyrics[i].text, {
                    .key = "lyric_txt_" + track.id + "_" + std::to_string(i),
                    .font_size = 30.0f,
                    .weight = is_active ? FontWeight::Bold : FontWeight::SemiBold,
                    .color = Color::from_rgb(0xFFFFFF),
                    .overflow = TextOverflow::Wrap,
                    .karaoke_progress = -1.0f
                });
                txt.opacity = target_opacity;
                txt.scale = target_scale;
                txt.animate_opacity = true;

                lyric_widgets.push_back(GestureDetector(
                    GestureCallbacks{.on_tap = [sec = track.lyrics[i].start_sec, dur = track.duration_sec]() {
                        Provider<PlayerProvider>::of().seek_normalized(sec / std::max(1.0f, dur));
                    }},
                    std::move(txt),
                    "lyric_line_" + track.id + "_" + std::to_string(i)));
            }

            stage_body.push_back(Container({
                .height = kViewportH,
                .children = {
                    ScrollView({
                        .key = "now_playing_lyrics_scroll_" + track.id,
                        .scroll_to_child_index = (!player.preferences().lyrics_autoscroll || lyric_widgets.empty())
                            ? -1
                            : static_cast<int32_t>(std::min(active_line, lyric_widgets.size() - 1)),
                        .scroll_to_child_lead = 32.0f,
                        .scroll_to_child_center = true,
                        .gap = kGap,
                        .padding = EdgeInsets{.left = 10.0f, .top = viewport * 0.35f, .right = 10.0f, .bottom = viewport * 0.4f},
                        .children = std::move(lyric_widgets)
                    })
                }
            }));
        } else if (*view_mode == 2) {
            // MODE 2: Non-Repeating Spotify/Apple Queue — Strictly Up Next (index > current) + Reorder + Clear + History!
            stage_body.push_back(build_compact_header());

            auto upcoming = player.upcoming_queue();

            std::vector<Widget> q_rows;
            q_rows.push_back(Padding({
                .padding = EdgeInsets{.left = 4.0f, .top = 6.0f, .right = 4.0f, .bottom = 10.0f},
                .children = {
                    Row({
                        .gap = 8.0f,
                        .cross_axis = CrossAxisAlignment::Center,
                        .children = {
                            Expanded({
                                .flex = 1.0f,
                                .children = {
                                    Column({
                                        .gap = 2.0f,
                                        .cross_axis = CrossAxisAlignment::Stretch,
                                        .children = {
                                            Text("Up Next", {.font_size = 16.5f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                                            Text(std::to_string(upcoming.size()) + (upcoming.size() == 1 ? " track queued" : " tracks queued"),
                                                 {.font_size = 12.0f, .color = Color{255, 255, 255, 165}})
                                        }
                                    })
                                }
                            }),
                            upcoming.empty()
                                ? SizedBox({.width = 0.0f})
                                : GestureDetector(
                                      GestureCallbacks{.on_tap = []() { Provider<PlayerProvider>::of().clear_upcoming_queue(); }},
                                      Container({
                                          .padding = EdgeInsets::symmetric(10.0f, 6.0f),
                                          .corner_radius = 14.0f,
                                          .color = Color{255, 69, 58, 32},
                                          .children = {Text("Clear", {.font_size = 12.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFF453A)})}
                                      })
                                  ),
                            GestureDetector(
                                GestureCallbacks{.on_tap = []() {
                                    Provider<PlayerProvider>::of().refresh_radio_queue();
                                    showToast("Refreshing radio queue...", Icons.radio, Color::from_rgb(0x1ED760));
                                }},
                                Container({
                                    .padding = EdgeInsets::symmetric(10.0f, 6.0f),
                                    .corner_radius = 14.0f,
                                    .border_width = 0.7f,
                                    .color = Color{255, 255, 255, 22},
                                    .border_color = Color{255, 255, 255, 42},
                                    .children = {
                                        Row({
                                            .gap = 5.0f,
                                            .cross_axis = CrossAxisAlignment::Center,
                                            .children = {
                                                Icon(Icons.radio, {.size = 13.0f, .color = Color::from_rgb(0x1ED760)}),
                                                Text("Radio", {.font_size = 12.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF)})
                                            }
                                        })
                                    }
                                })
                            )
                        }
                    })
                }
            }));

            if (upcoming.empty()) {
                q_rows.push_back(Padding({
                    .padding = EdgeInsets::symmetric(8.0f, 22.0f),
                    .children = {
                        Column({
                            .gap = 8.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                Icon(Icons.list_music, {.size = 28.0f, .color = Color::from_rgb(0x1ED760)}),
                                Text("Queue is empty", {.font_size = 15.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF)}),
                                Text("Tap Radio above or use ••• → Play Next / Add to Queue", {.font_size = 12.5f, .color = Color{255, 255, 255, 160}})
                            }
                        })
                    }
                }));
            } else {
                for (size_t i = 0; i < upcoming.size(); ++i) {
                    const size_t q_idx = upcoming[i].first;
                    const auto& t = upcoming[i].second;

                    Widget reorder_btn = IconButton({
                        .icon = Icons.chevron_up,
                        .width = 28.0f, .height = 28.0f,
                        .color = Color{255, 255, 255, 16},
                        .text_color = Color{255, 255, 255, 195},
                        .on_tap = [i, q_idx]() {
                            if (i > 0) Provider<PlayerProvider>::of().move_queue_item(q_idx, q_idx - 1);
                        }
                    });
                    reorder_btn.reorder_handle = true;

                    Widget row = GestureDetector(
                        GestureCallbacks{.on_tap = [q_idx]() {
                            // Advances inside the EXISTING queue without rebuilding or repeating!
                            Provider<PlayerProvider>::of().play_queue_index(q_idx);
                        }},
                        Container({
                            .padding = EdgeInsets{.left = 4.0f, .top = 6.0f, .right = 4.0f, .bottom = 6.0f},
                            .corner_radius = 12.0f,
                            .children = {
                                Row({
                                    .gap = 10.0f,
                                    .cross_axis = CrossAxisAlignment::Center,
                                    .children = {
                                        CachedNetworkImage({
                                            .url = t.artwork_url,
                                            .width = 48.0f,
                                            .height = 48.0f,
                                            .corner_radius = 8.0f,
                                            .fallback_start = ambient_bot,
                                            .fallback_end = ambient_top,
                                            .fallback_icon = Icons.music
                                        }),
                                        Expanded({
                                            .flex = 1.0f,
                                            .children = {
                                                Column({
                                                    .gap = 2.0f,
                                                    .cross_axis = CrossAxisAlignment::Stretch,
                                                    .children = {
                                                        Text(t.title, {.font_size = 14.5f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                                        Text(t.artist + (t.duration_sec > 1.0f ? (" • " + PlayerProvider::format_time(t.duration_sec)) : ""),
                                                             {.font_size = 12.0f, .color = Color{255, 255, 255, 170}, .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                                    }
                                                })
                                            }
                                        }),
                                        std::move(reorder_btn),
                                        IconButton({
                                            .icon = Icons.x,
                                            .width = 28.0f, .height = 28.0f,
                                            .color = Color{255, 255, 255, 16},
                                            .text_color = Color{255, 255, 255, 180},
                                            .on_tap = [tid = t.id, q_idx]() { Provider<PlayerProvider>::of().remove_from_queue(tid, q_idx); }
                                        })
                                    }
                                })
                            }
                        })
                    );
                    q_rows.push_back(DraggableListItem({
                        .key = "q_drag_item_" + t.id + "_" + std::to_string(i),
                        .can_drag = true,
                        .child = std::move(row)
                    }));
                }
            }

            stage_body.push_back(Container({
                .height = viewport,
                .children = {
                    DraggableList({
                        .key = "now_playing_queue_scroll",
                        .reorderable = !upcoming.empty(),
                        .gap = 2.0f,
                        .padding = EdgeInsets{.left = 2.0f, .top = 2.0f, .right = 2.0f, .bottom = 18.0f},
                        .children = std::move(q_rows),
                        .on_drag_end = [upcoming](size_t old_idx, size_t new_idx) {
                            if (old_idx < upcoming.size() && new_idx < upcoming.size() && old_idx != new_idx) {
                                Provider<PlayerProvider>::of().move_queue_item(upcoming[old_idx].first, upcoming[new_idx].first);
                            }
                        }
                    })
                }
            }));
        } else if (stage_height < 200.0f) {
            stage_body.push_back(build_compact_header());
        } else {
            // MODE 0: Full-Artwork Now Playing with 300ms EaseInOut Hero morph!
            stage_body.push_back(SizedBox({.height = 6.0f}));
            stage_body.push_back(Center(
                Hero("now_playing_art", CachedNetworkImage({
                    .url = track.artwork_url,
                    .width = stage_height - 116.0f,
                    .height = stage_height - 116.0f,
                    .corner_radius = 18.0f,
                    .fallback_start = ambient_bot,
                    .fallback_end = ambient_top,
                    .fallback_icon = Icons.disc
                }))
            ));
            stage_body.push_back(SizedBox({.height = 14.0f}));
            stage_body.push_back(Row({
                .gap = 14.0f,
                .cross_axis = CrossAxisAlignment::Center,
                .children = {
                    Expanded({
                        .flex = 1.0f,
                        .children = {
                            Column({
                                .gap = 3.0f,
                                .cross_axis = CrossAxisAlignment::Stretch,
                                .children = {
                                    Text(track.title, {.font_size = 21.5f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                    GestureDetector(
                                        GestureCallbacks{.on_tap = [artist = track.artist]() {
                                            Navigator::pop();
                                            Navigator::push("/artist", artist);
                                        }},
                                        Text(track.artist, {.font_size = 16.5f, .weight = FontWeight::Regular, .color = Color{255, 255, 255, 195}, .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                    )
                                }
                            })
                        }
                    }),
                    IconButton({
                        .icon = Icons.heart,
                        .width = 40.0f, .height = 40.0f,
                        .color = Color{255, 255, 255, 20},
                        .text_color = liked ? Color::from_rgb(0x1ED760) : Color::from_rgb(0xFFFFFF),
                        .on_tap = [track]() { Provider<PlayerProvider>::of().toggle_like(track); }
                    })
                }
            }));
        }

        // Use the same height for cover, lyrics and queue to keep controls aligned.
        std::vector<Widget> main_body;
        main_body.push_back(Container({
            .height = stage_height,
            .children = {
                Column({
                    .gap = 12.0f,
                    .cross_axis = CrossAxisAlignment::Stretch,
                    .children = std::move(stage_body)
                })
            }
        }));

        // Material 3 Expressive Wavy (Sine-Wave) Progress Seeker + Timestamps
        main_body.push_back(Column({
            .gap = 4.0f,
            .cross_axis = CrossAxisAlignment::Stretch,
            .children = {
                Slider({
                    .key = "now_playing_scrubber",
                    .value = player.progress(),
                    .active_color = Color::from_rgb(0xFFFFFF),
                    .wavy = true,
                    .wave_active = playing && !buffering,
                    .on_changed = [](float norm) {
                        Provider<PlayerProvider>::of().seek_normalized(norm);
                    }
                }),
                Row({
                    .children = {
                        IosText::caption(PlayerProvider::format_time(player.position_sec()), Color{255, 255, 255, 185}),
                        Spacer(),
                        IosText::caption(PlayerProvider::format_time(player.duration_sec()), Color{255, 255, 255, 185})
                    }
                })
            }
        }));

        // Transport Controls: Repeat | Prev | Big White Play/Pause Circle | Next | Shuffle
        main_body.push_back(Row({
            .main_axis = MainAxisAlignment::SpaceEvenly,
            .cross_axis = CrossAxisAlignment::Center,
            .children = {
                IconButton({
                    .icon = Icons.repeat,
                    .width = 44.0f, .height = 44.0f,
                    .color = Color{0, 0, 0, 0},
                    .text_color = player.repeat_enabled() ? Color::from_rgb(0xFA2D48) : Color{255, 255, 255, 185},
                    .on_tap = []() { Provider<PlayerProvider>::of().toggle_repeat(); }
                }),
                IconButton({
                    .icon = Icons.skip_back,
                    .width = 50.0f, .height = 50.0f,
                    .color = Color{0, 0, 0, 0},
                    .text_color = Color::from_rgb(0xFFFFFF),
                    .on_tap = []() { Provider<PlayerProvider>::of().prev_track(); }
                }),
                build_play_bucket_btn(68.0f, "np_play_bucket_port"),
                IconButton({
                    .icon = Icons.skip_forward,
                    .width = 50.0f, .height = 50.0f,
                    .color = Color{0, 0, 0, 0},
                    .text_color = Color::from_rgb(0xFFFFFF),
                    .on_tap = []() { Provider<PlayerProvider>::of().next_track(); }
                }),
                IconButton({
                    .icon = Icons.shuffle,
                    .width = 44.0f, .height = 44.0f,
                    .color = Color{0, 0, 0, 0},
                    .text_color = player.shuffle_enabled() ? Color::from_rgb(0xFA2D48) : Color{255, 255, 255, 185},
                    .on_tap = []() { Provider<PlayerProvider>::of().toggle_shuffle(); }
                })
            }
        }));

        // Extra vertical breathing room between Transport Row and Volume / Utility Row
        main_body.push_back(SizedBox({.height = 10.0f}));

        // Native Volume Slider + Audio Output Device Switcher Popup
        main_body.push_back(Row({
            .gap = 10.0f,
            .cross_axis = CrossAxisAlignment::Center,
            .children = {
                Icon(Icons.volume, {.size = 18.0f, .color = Color{255, 255, 255, 185}}),
                Expanded({
                    .flex = 1.0f,
                    .children = {
                        Slider({
                            .key = "now_playing_volume_slider",
                            .value = AudioPlayer::instance().state().volume,
                            .active_color = Color::from_rgb(0x1ED760),
                            .on_changed = [](float vol) {
                                Provider<PlayerProvider>::of().set_volume(vol);
                            }
                        })
                    }
                }),
                IconButton({
                    .icon = Icons.radio,
                    .width = 36.0f, .height = 36.0f,
                    .color = Color{255, 255, 255, 22},
                    .text_color = Color::from_rgb(0x1ED760),
                    .on_tap = []() {
                        showModalBottomSheet([]() -> Widget {
                            auto devices = AudioPlayer::instance().list_output_devices();
                            std::vector<Widget> rows;
                            for (const auto& dev : devices) {
                                rows.push_back(GestureDetector(
                                    GestureCallbacks{.on_tap = [did = dev.id, dname = dev.name]() {
                                        if (!AudioPlayer::instance().set_output_device(did)) {
                                            showToast("Output unavailable", Icons.info);
                                            return;
                                        }
                                        Navigator::pop();
                                        showToast("Audio output: " + dname, Icons.radio, Color::from_rgb(0x1ED760));
                                    }},
                                    Container({
                                        .padding = EdgeInsets::symmetric(14.0f, 12.0f),
                                        .corner_radius = 12.0f,
                                        .color = dev.is_active ? Color::from_rgb(0x1ED760).with_alpha(28) : Color{255, 255, 255, 10},
                                        .children = {
                                            Row({
                                                .gap = 12.0f,
                                                .cross_axis = CrossAxisAlignment::Center,
                                                .children = {
                                                    Icon(Icons.radio, {.size = 20.0f, .color = dev.is_active ? Color::from_rgb(0x1ED760) : Color{255, 255, 255, 190}}),
                                                    Expanded({
                                                        .flex = 1.0f,
                                                        .children = {
                                                            Column({
                                                                .gap = 2.0f,
                                                                .cross_axis = CrossAxisAlignment::Stretch,
                                                                .children = {
                                                                    Text(dev.name, {.font_size = 14.5f, .weight = dev.is_active ? FontWeight::Bold : FontWeight::Medium, .color = dev.is_active ? Color::from_rgb(0x1ED760) : Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                                                    dev.is_default
                                                                        ? Text("System Default", {.font_size = 11.5f, .color = Color{255, 255, 255, 145}})
                                                                        : SizedBox({.height = 0.0f})
                                                                }
                                                            })
                                                        }
                                                    }),
                                                    dev.is_active
                                                        ? Icon(Icons.check, {.size = 18.0f, .color = Color::from_rgb(0x1ED760)})
                                                        : SizedBox({.width = 0.0f})
                                                }
                                            })
                                        }
                                    })
                                ));
                            }
                            return DraggableScrollableSheet({
                                .key = "audio_output_devices_sheet",
                                .title = "Audio Output",
                                .height_fraction = 0.50f,
                                .is_dark = true,
                                .on_dismiss = []() { Navigator::pop(); },
                                .children = std::move(rows)
                            });
                        });
                    }
                })
            }
        }));

        main_body.push_back(SizedBox({.height = 8.0f}));

        // Bottom Utility Row: Add to Playlist (+) | Focused Lyrics | Queue | More Options (•••)
        main_body.push_back(Row({
            .main_axis = MainAxisAlignment::SpaceEvenly,
            .cross_axis = CrossAxisAlignment::Center,
            .children = {
                IconButton({
                    .icon = Icons.plus,
                    .width = 44.0f, .height = 44.0f,
                    .color = Color{0, 0, 0, 0},
                    .text_color = Color{255, 255, 255, 200},
                    .on_tap = [track]() { open_select_playlist_sheet({track}); }
                }),
                IconButton({
                    .icon = Icons.mic_vocal,
                    .width = 44.0f, .height = 44.0f,
                    .color = (*view_mode == 1) ? Color{255, 255, 255, 56} : Color{0, 0, 0, 0},
                    .text_color = (*view_mode == 1) ? Color::from_rgb(0x1ED760) : Color::from_rgb(0xFFFFFF),
                    .on_tap = [view_mode]() {
                        *view_mode = (*view_mode == 1 ? 0 : 1);
                        Navigator::trigger_tab_transition();
                        Provider<PlayerProvider>::of().notify_listeners();
                    }
                }),
                IconButton({
                    .icon = Icons.list_music,
                    .width = 44.0f, .height = 44.0f,
                    .color = (*view_mode == 2) ? Color{255, 255, 255, 56} : Color{0, 0, 0, 0},
                    .text_color = (*view_mode == 2) ? Color::from_rgb(0x1ED760) : Color::from_rgb(0xFFFFFF),
                    .on_tap = [view_mode]() {
                        *view_mode = (*view_mode == 2 ? 0 : 2);
                        Navigator::trigger_tab_transition();
                        Provider<PlayerProvider>::of().notify_listeners();
                    }
                }),
                IconButton({
                    .icon = Icons.more_horizontal,
                    .width = 44.0f, .height = 44.0f,
                    .color = Color{0, 0, 0, 0},
                    .text_color = Color{255, 255, 255, 200},
                    .on_tap = [track]() { open_track_options_sheet(track); }
                })
            }
        }));

        // Landscape Adaptive Split Layout: used on landscape mobile/tablet; on desktop the sheet is a centered vertical card!
        if (MediaQuery::is_landscape() && !MediaQuery::is_desktop()) {
            Widget left_col = Column({
                .gap = 10.0f,
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    Row({
                        .gap = 14.0f,
                        .cross_axis = CrossAxisAlignment::Center,
                        .children = {
                            Hero("now_playing_art", CachedNetworkImage({
                                .url = track.artwork_url,
                                .width = 112.0f, .height = 112.0f, .corner_radius = 12.0f,
                                .fallback_start = ambient_bot, .fallback_end = ambient_top,
                                .fallback_icon = Icons.disc
                            })),
                            Expanded({
                                .flex = 1.0f,
                                .children = {
                                    Column({
                                        .gap = 4.0f,
                                        .cross_axis = CrossAxisAlignment::Stretch,
                                        .children = {
                                            Text(track.title, {.font_size = 19.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 2}),
                                            Text(track.artist, {.font_size = 14.5f, .color = Color{255, 255, 255, 195}, .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                        }
                                    })
                                }
                            })
                        }
                    }),
                    Slider({
                        .key = "now_playing_scrubber_land",
                        .value = player.progress(),
                        .active_color = Color::from_rgb(0xFFFFFF),
                        .wavy = true,
                        .wave_active = playing && !buffering,
                        .on_changed = [](float norm) { Provider<PlayerProvider>::of().seek_normalized(norm); }
                    }),
                    Row({
                        .main_axis = MainAxisAlignment::SpaceEvenly,
                        .cross_axis = CrossAxisAlignment::Center,
                        .children = {
                            IconButton({.icon = Icons.shuffle, .width = 38.0f, .height = 38.0f, .color = Color{0,0,0,0}, .text_color = player.shuffle_enabled() ? Color::from_rgb(0x1ED760) : Color{255,255,255,185}, .on_tap = [](){ Provider<PlayerProvider>::of().toggle_shuffle(); }}),
                            IconButton({.icon = Icons.skip_back, .width = 44.0f, .height = 44.0f, .color = Color{0,0,0,0}, .text_color = Color::from_rgb(0xFFFFFF), .on_tap = [](){ Provider<PlayerProvider>::of().prev_track(); }}),
                            build_play_bucket_btn(56.0f, "np_play_bucket_land"),
                            IconButton({.icon = Icons.skip_forward, .width = 44.0f, .height = 44.0f, .color = Color{0,0,0,0}, .text_color = Color::from_rgb(0xFFFFFF), .on_tap = [](){ Provider<PlayerProvider>::of().next_track(); }}),
                            IconButton({.icon = Icons.more_horizontal, .width = 38.0f, .height = 38.0f, .color = Color{255,255,255,22}, .text_color = Color::from_rgb(0xFFFFFF), .on_tap = [track](){ open_track_options_sheet(track); }})
                        }
                    })
                }
            });

            std::vector<Widget> land_lyrics;
            for (size_t i = 0; i < track.lyrics.size(); ++i) {
                bool is_act = (i == active_line);
                Widget t = Text(track.lyrics[i].text, {
                    .key = "land_lyr_" + track.id + "_" + std::to_string(i),
                    .font_size = 20.0f,
                    .weight = is_act ? FontWeight::Bold : FontWeight::Medium,
                    .color = Color::from_rgb(0xFFFFFF),
                    .overflow = TextOverflow::Wrap
                });
                t.opacity = is_act ? 1.0f : 0.30f;
                land_lyrics.push_back(std::move(t));
            }
            if (land_lyrics.empty()) {
                land_lyrics.push_back(Text("Synced lyrics will appear here when available.", {.font_size = 15.0f, .color = Color{255,255,255,150}, .overflow = TextOverflow::Wrap}));
            }

            return DraggableScrollableSheet({
                .key = "aeri_now_playing_sheet",
                .title = "Now Playing",
                .height_fraction = 0.94f,
                .is_dark = true,
                .ambient_start = ambient_top,
                .ambient_end = ambient_bot,
                .on_dismiss = []() { Navigator::pop(); },
                .children = {
                    Row({
                        .gap = 20.0f,
                        .cross_axis = CrossAxisAlignment::Start,
                        .children = {
                            Expanded({.flex = 1.0f, .children = {std::move(left_col)}}),
                            Expanded({
                                .flex = 1.0f,
                                .children = {
                                    Container({
                                        .height = 240.0f,
                                        .corner_radius = 16.0f,
                                        .color = Color{0, 0, 0, 56},
                                        .children = {
                                            ScrollView({
                                                .key = "land_lyrics_scroll_" + track.id,
                                                .scroll_to_child_index = (!player.preferences().lyrics_autoscroll || track.lyrics.empty()) ? -1 : static_cast<int32_t>(std::min(active_line, track.lyrics.size() - 1)),
                                                .scroll_to_child_center = true,
                                                .gap = 14.0f,
                                                .padding = EdgeInsets::all(14.0f),
                                                .children = std::move(land_lyrics)
                                            })
                                        }
                                    })
                                }
                            })
                        }
                    })
                }
            });
        }

        return DraggableScrollableSheet({
            .key = "aeri_now_playing_sheet",
            .title = "Now Playing",
            .height_fraction = *expanded ? 0.94f : 0.64f,
            .is_dark = true,
            .ambient_start = ambient_top,
            .ambient_end = ambient_bot,
            .on_toggle_expand = [expanded]() {
                *expanded = !(*expanded);
                Provider<PlayerProvider>::of().notify_listeners();
            },
            .on_dismiss = []() { Navigator::pop(); },
            .children = std::move(main_body)
        });
    });
}

} // namespace aeri
