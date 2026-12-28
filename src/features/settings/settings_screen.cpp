#include "settings_screen.hpp"

#include "../onboarding/onboarding_screen.hpp"
#include "../../model/ytm_api.hpp"
#include "../../state/player_provider.hpp"

namespace aeri {

using namespace pixelzero;

namespace {

constexpr Color kSpotifyGreen = Color::from_rgb(0x1ED760);

Widget sp_setting_row(IconData icon,
                      const std::string& title,
                      const std::string& subtitle,
                      const std::string& trailing,
                      std::function<void()> on_tap,
                      bool destructive = false) {
    const bool interactive = static_cast<bool>(on_tap);
    Widget inner = Container({
        .padding = EdgeInsets::symmetric(12.0f, 11.0f),
        .corner_radius = 12.0f,
        .color = Color{255, 255, 255, 8},
        .children = {
            Row({
                .gap = 12.0f,
                .cross_axis = CrossAxisAlignment::Center,
                .children = {
                    Container({
                        .width = 36.0f,
                        .height = 36.0f,
                        .corner_radius = 18.0f,
                        .color = destructive ? Color{255, 69, 58, 28} : Color{255, 255, 255, 18},
                        .children = {Center(Icon(icon, {.size = 18.0f, .color = destructive ? Color::from_rgb(0xFF453A) : Color::from_rgb(0xE5E5EA)}))}
                    }),
                    Expanded({
                        .flex = 1.0f,
                        .children = {
                            Column({
                                .gap = 2.0f,
                                .cross_axis = CrossAxisAlignment::Stretch,
                                .children = {
                                    Text(title, {
                                        .font_size = 15.0f,
                                        .weight = FontWeight::SemiBold,
                                        .color = destructive ? Color::from_rgb(0xFF453A) : Color::from_rgb(0xFFFFFF),
                                        .overflow = TextOverflow::Ellipsis,
                                        .max_lines = 1
                                    }),
                                    subtitle.empty()
                                        ? SizedBox({.height = 0.0f})
                                        : Text(subtitle, {.font_size = 12.5f, .color = Color::from_rgb(0xA7A7AE), .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                }
                            })
                        }
                    }),
                    trailing.empty()
                        ? SizedBox({.width = 0.0f})
                        : Text(trailing, {.font_size = 13.0f, .weight = FontWeight::SemiBold, .color = kSpotifyGreen}),
                    interactive
                        ? Icon(Icons.chevron_right, {.size = 16.0f, .color = Color::from_rgb(0x6E6E73)})
                        : SizedBox({.width = 0.0f})
                }
            })
        }
    });
    if (!interactive) return inner;
    Widget row = GestureDetector(GestureCallbacks{.on_tap = std::move(on_tap)}, std::move(inner));
    row.jelly_press = true;
    return row;
}

Widget sp_switch_row(const std::string& key,
                     IconData icon,
                     const std::string& title,
                     const std::string& subtitle,
                     bool value,
                     std::function<void()> on_toggle) {
    return Container({
        .padding = EdgeInsets::symmetric(12.0f, 10.0f),
        .corner_radius = 12.0f,
        .color = Color{255, 255, 255, 8},
        .children = {
            Row({
                .gap = 12.0f,
                .cross_axis = CrossAxisAlignment::Center,
                .children = {
                    Container({
                        .width = 36.0f,
                        .height = 36.0f,
                        .corner_radius = 18.0f,
                        .color = Color{255, 255, 255, 18},
                        .children = {Center(Icon(icon, {.size = 18.0f, .color = Color::from_rgb(0xE5E5EA)}))}
                    }),
                    Expanded({
                        .flex = 1.0f,
                        .children = {
                            Column({
                                .gap = 2.0f,
                                .cross_axis = CrossAxisAlignment::Stretch,
                                .children = {
                                    Text(title, {.font_size = 15.0f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                    subtitle.empty()
                                        ? SizedBox({.height = 0.0f})
                                        : Text(subtitle, {.font_size = 12.5f, .color = Color::from_rgb(0xA7A7AE), .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                }
                            })
                        }
                    }),
                    Switch({.key = key, .value = value, .on_tap = std::move(on_toggle)})
                }
            })
        }
    });
}

Widget sp_section(const std::string& title, std::vector<Widget> rows) {
    return Column({
        .gap = 8.0f,
        .cross_axis = CrossAxisAlignment::Stretch,
        .children = {
            Padding({
                .padding = EdgeInsets{.left = 4.0f},
                .children = {Text(title, {.font_size = 13.5f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xA7A7AE)})}
            }),
            Column({.gap = 6.0f, .cross_axis = CrossAxisAlignment::Stretch, .children = std::move(rows)})
        }
    });
}

void open_audio_quality_sheet() {
    showModalBottomSheet([]() -> Widget {
        const auto cur = Provider<PlayerProvider>::of().preferences().audio_quality;
        auto opt = [&](const std::string& name, const std::string& desc) {
            bool active = (cur == name);
            Widget r = GestureDetector(
                GestureCallbacks{.on_tap = [name]() {
                    Provider<PlayerProvider>::of().set_audio_quality(name);
                    Navigator::pop();
                }},
                Container({
                    .padding = EdgeInsets::all(12.0f),
                    .corner_radius = 12.0f,
                    .color = active ? kSpotifyGreen.with_alpha(26) : Color{255, 255, 255, 10},
                    .children = {
                        Row({
                            .gap = 12.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                Expanded({
                                    .flex = 1.0f,
                                    .children = {
                                        Column({
                                            .gap = 2.0f,
                                            .children = {
                                                Text(name, {.font_size = 15.5f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF)}),
                                                Text(desc, {.font_size = 12.5f, .color = Color::from_rgb(0xA7A7AE)})
                                            }
                                        })
                                    }
                                }),
                                active ? Icon(Icons.check_circle, {.size = 20.0f, .color = kSpotifyGreen}) : SizedBox({.width = 20.0f})
                            }
                        })
                    }
                })
            );
            r.jelly_press = true;
            return r;
        };

        return DraggableScrollableSheet({
            .key = "spotify_quality_sheet",
            .title = "Audio Quality",
            .height_fraction = MediaQuery::is_landscape() ? 0.85f : 0.48f,
            .is_dark = true,
            .ambient_start = Color::from_rgb(0x222226),
            .ambient_end = Color::from_rgb(0x121214),
            .on_dismiss = []() { Navigator::pop(); },
            .children = {
                opt("High",   "Highest AAC/Opus bitrate — best fidelity"),
                opt("Normal", "Balanced quality and data usage"),
                opt("Low",    "Data Saver — fastest caching on cellular")
            }
        });
    });
}

void open_sign_out_sheet() {
    showModalBottomSheet([]() -> Widget {
        return DraggableScrollableSheet({
            .key = "spotify_signout_sheet",
            .title = "Sign Out",
            .height_fraction = MediaQuery::is_landscape() ? 0.80f : 0.44f,
            .is_dark = true,
            .ambient_start = Color::from_rgb(0x222226),
            .ambient_end = Color::from_rgb(0x121214),
            .on_dismiss = []() { Navigator::pop(); },
            .children = {
                Text("Choose whether to keep your current recommendations or start fresh.",
                     {.font_size = 13.5f, .color = Color::from_rgb(0xA7A7AE), .overflow = TextOverflow::Wrap}),
                Button({
                    .label = "Sign Out & Keep Feed",
                    .height = 46.0f, .corner_radius = 23.0f,
                    .font_size = 15.0f, .weight = FontWeight::Bold,
                    .color = Color{255, 255, 255, 22}, .text_color = Color::from_rgb(0xFFFFFF),
                    .on_tap = []() {
                        Provider<PlayerProvider>::of().sign_out(false);
                        Navigator::pop();
                    }
                }),
                Button({
                    .label = "Sign Out & Clear Feed",
                    .height = 46.0f, .corner_radius = 23.0f,
                    .font_size = 15.0f, .weight = FontWeight::Bold,
                    .color = Color::from_rgb(0xFF453A), .text_color = Color::from_rgb(0xFFFFFF),
                    .on_tap = []() {
                        Provider<PlayerProvider>::of().sign_out(true);
                        Navigator::pop();
                    }
                })
            }
        });
    });
}

void open_restore_backup_sheet() {
    auto json_input = std::make_shared<std::string>("");
    showModalBottomSheet([json_input]() -> Widget {
        return DraggableScrollableSheet({
            .key = "restore_backup_sheet",
            .title = "Restore Backup (JSON)",
            .height_fraction = 0.62f,
            .is_dark = true,
            .ambient_start = Color::from_rgb(0x202026),
            .ambient_end = Color::from_rgb(0x101014),
            .on_dismiss = []() { Navigator::pop(); },
            .children = {
                Text("Restore playlists, liked songs, followed artists, queue, and search history from a Music JSON backup.", {
                    .font_size = 14.0f,
                    .color = Color::from_rgb(0xA7A7AE),
                    .overflow = TextOverflow::Wrap
                }),
                Button({
                    .label = "Restore from Backup File",
                    .icon = Icons.download,
                    .height = 48.0f,
                    .corner_radius = 24.0f,
                    .font_size = 15.0f,
                    .weight = FontWeight::Bold,
                    .color = kSpotifyGreen,
                    .text_color = Color::from_rgb(0x000000),
                    .on_tap = []() {
                        if (Provider<PlayerProvider>::of().restore_user_data_json("")) {
                            Navigator::pop();
                        }
                    }
                }),
                Divider(Color{255, 255, 255, 16}, 0.6f),
                Text("Or paste JSON backup text from another device:", {
                    .font_size = 13.5f,
                    .weight = FontWeight::Medium,
                    .color = Color::from_rgb(0xAEAEB2)
                }),
                TextArea({
                    .key = "restore_json_input",
                    .text = *json_input,
                    .placeholder = "{\"app\": \"Music\", ...}",
                    .on_changed = [json_input](const std::string& v) {
                        *json_input = v;
                        Provider<PlayerProvider>::of().notify_listeners();
                    }
                }),
                Button({
                    .label = "Import Pasted JSON",
                    .icon = Icons.check,
                    .height = 46.0f,
                    .corner_radius = 23.0f,
                    .font_size = 14.5f,
                    .weight = FontWeight::Bold,
                    .color = Color{255, 255, 255, 22},
                    .text_color = Color::from_rgb(0xFFFFFF),
                    .on_tap = [json_input]() {
                        if (json_input->empty()) {
                            showToast("Paste JSON backup text first", Icons.info, Color::from_rgb(0xFF9F0A));
                            return;
                        }
                        if (Provider<PlayerProvider>::of().restore_user_data_json(*json_input)) {
                            SoftKeyboard::unfocus();
                            Navigator::pop();
                        }
                    }
                })
            }
        });
    });
}

} // namespace

Widget build_settings_screen() {
    auto& player = Provider<PlayerProvider>::of();
    const auto prefs = player.preferences();
    const auto prof = player.user_profile();
    const bool signed_in = YtmApi::is_signed_in();
    const auto dl_bytes = player.downloaded_bytes();

    std::string app_logo_path = CacheManager::instance().cache_dir() + "/app_logo.png";
    Widget avatar_img = (signed_in && !prof.avatar_url.empty())
        ? CachedNetworkImage({
              .url = prof.avatar_url,
              .width = 84.0f, .height = 84.0f, .corner_radius = 42.0f,
              .fallback_start = Color::from_rgb(0x1E3A2F), .fallback_end = Color::from_rgb(0x121216),
              .fallback_icon = Icons.user
          })
        : (signed_in
               ? Container({
                     .width = 84.0f,
                     .height = 84.0f,
                     .corner_radius = 42.0f,
                     .color = Color::from_rgb(0x1E2622),
                     .children = {Center(Icon(Icons.user, {.size = 38.0f, .color = kSpotifyGreen}))}
                 })
               : Widget{
                     .kind = WidgetKind::Container,
                     .width = 90.0f,
                     .height = 90.0f,
                     .corner_radius = 45.0f,
                     .background_color = Color::from_rgb(0x000000),
                     .image_path = app_logo_path
                 });

    std::string display_name = (signed_in && !prof.name.empty()) ? prof.name : "Music";
    std::string display_email = signed_in ? (!prof.email.empty() ? prof.email : "YouTube Music Connected") : "";

    std::vector<Widget> kids;

    // 1. Signature Centered Profile Card (Banner + Overlapping Circular Avatar + Floating Badge + Action Pills)
    std::vector<Widget> card_text_kids;
    card_text_kids.push_back(Center(Text(display_name, {
        .font_size = 23.0f,
        .weight = FontWeight::Bold,
        .color = Color::from_rgb(0xFFFFFF)
    })));
    if (!display_email.empty()) {
        card_text_kids.push_back(Center(Text(display_email, {
            .font_size = 13.5f,
            .color = Color::from_rgb(0xA7A7AE)
        })));
    }

    Widget profile_card = Container({
        .corner_radius = 24.0f,
        .border_width = 0.8f,
        .color = Color::from_rgb(0x1A1A1E),
        .border_color = Color{255, 255, 255, 24},
        .children = {
            Stack({
                // Top ambient gradient banner fading seamlessly into the card surface
                Column({
                    .cross_axis = CrossAxisAlignment::Stretch,
                    .children = {
                        Container({
                            .height = 118.0f,
                            .corner_radius = 24.0f,
                            .color = signed_in ? Color::from_rgb(0x1F6E47) : Color::from_rgb(0x5E2138),
                            .gradient_end = Color::from_rgb(0x1A1A1E),
                            .gradient_angle_deg = 90.0f
                        })
                    }
                }),
                // Foreground centered avatar + floating badge + name + email + dual pills
                Padding({
                    .padding = EdgeInsets{.left = 18.0f, .top = 46.0f, .right = 18.0f, .bottom = 18.0f},
                    .children = {
                        Column({
                            .gap = 12.0f,
                            .cross_axis = CrossAxisAlignment::Stretch,
                            .children = {
                                // Overlapping Fully Circular Avatar + Circular Mini Badge
                                Center(SizedBox({
                                    .width = 92.0f,
                                    .height = 104.0f,
                                    .children = {
                                        Stack({
                                            Align({
                                                .alignment = Alignment::TopCenter,
                                                .children = {
                                                    Container({
                                                        .width = 90.0f,
                                                        .height = 90.0f,
                                                        .padding = EdgeInsets::all(0.0f),
                                                        .corner_radius = 45.0f,
                                                        .border_width = 2.0f,
                                                        .color = signed_in ? Color::from_rgb(0x1A1A1E) : Color::from_rgb(0x000000),
                                                        .border_color = Color{255, 255, 255, 42},
                                                        .children = {std::move(avatar_img)}
                                                    })
                                                }
                                            }),
                                            Align({
                                                .alignment = Alignment::BottomCenter,
                                                .children = {
                                                    Container({
                                                        .width = 32.0f,
                                                        .height = 32.0f,
                                                        .corner_radius = 16.0f,
                                                        .border_width = 2.5f,
                                                        .color = signed_in ? kSpotifyGreen : Color::from_rgb(0xFA2D48),
                                                        .border_color = Color::from_rgb(0x1A1A1E),
                                                        .children = {Center(Icon(signed_in ? Icons.check : Icons.music,
                                                                                 {.size = 15.0f, .color = signed_in ? Color::from_rgb(0x000000) : Color::from_rgb(0xFFFFFF)}))}
                                                    })
                                                }
                                            })
                                        })
                                    }
                                })),
                                Column({
                                    .gap = 4.0f,
                                    .cross_axis = CrossAxisAlignment::Stretch,
                                    .children = std::move(card_text_kids)
                                }),
                                SizedBox({.height = 2.0f}),
                                MediaQuery::is_desktop()
                                    ? Button({
                                          .label = "Refresh Feed",
                                          .icon = Icons.refresh_cw,
                                          .height = 44.0f,
                                          .corner_radius = 14.0f,
                                          .font_size = 14.0f,
                                          .weight = FontWeight::SemiBold,
                                          .color = Color{255, 255, 255, 16},
                                          .text_color = Color::from_rgb(0xFFFFFF),
                                          .on_tap = []() {
                                              Provider<PlayerProvider>::of().refresh_personalized_feed();
                                              showToast("Refreshing feed...", Icons.refresh_cw, kSpotifyGreen);
                                          }
                                      })
                                    : Row({
                                          .gap = 10.0f,
                                          .children = {
                                              Expanded({
                                                  .flex = 1.0f,
                                                  .children = {
                                                      Button({
                                                          .label = signed_in ? "Sync Again" : "Refresh Feed",
                                                          .icon = Icons.refresh_cw,
                                                          .height = 44.0f,
                                                          .corner_radius = 14.0f,
                                                          .font_size = 14.0f,
                                                          .weight = FontWeight::SemiBold,
                                                          .color = Color{255, 255, 255, 16},
                                                          .text_color = Color::from_rgb(0xFFFFFF),
                                                          .on_tap = [signed_in]() {
                                                              if (signed_in) {
                                                                  Provider<PlayerProvider>::of().reload_google_session();
                                                              } else {
                                                                  Provider<PlayerProvider>::of().refresh_personalized_feed();
                                                                  showToast("Refreshing feed...", Icons.refresh_cw, kSpotifyGreen);
                                                              }
                                                          }
                                                      })
                                                  }
                                              }),
                                              Expanded({
                                                  .flex = 1.0f,
                                                  .children = {
                                                      signed_in
                                                          ? Button({
                                                                .label = "Sign Out",
                                                                .height = 44.0f,
                                                                .corner_radius = 14.0f,
                                                                .font_size = 14.0f,
                                                                .weight = FontWeight::Bold,
                                                                .color = Color::from_rgb(0xFF453A),
                                                                .text_color = Color::from_rgb(0xFFFFFF),
                                                                .on_tap = []() { open_sign_out_sheet(); }
                                                            })
                                                          : Button({
                                                                .label = "Sign In",
                                                                .icon = Icons.user,
                                                                .height = 44.0f,
                                                                .corner_radius = 14.0f,
                                                                .font_size = 14.0f,
                                                                .weight = FontWeight::Bold,
                                                                .color = kSpotifyGreen,
                                                                .text_color = Color::from_rgb(0x000000),
                                                                .on_tap = []() {
                                                                    CacheManager::instance().launch_google_auth();
                                                                    showToast("Opening Google Sign-In...", Icons.user, kSpotifyGreen);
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
            })
        }
    });
    kids.push_back(std::move(profile_card));

    // 3. Playback
    kids.push_back(sp_section("Playback", {
        sp_switch_row("sp_sw_gapless", Icons.play, "Gapless Playback", "Seamless transitions between tracks",
                      prefs.gapless_playback, [v = prefs.gapless_playback]() { Provider<PlayerProvider>::of().set_gapless_playback(!v); }),
        sp_switch_row("sp_sw_norm", Icons.volume, "Normalize Volume", "Keep consistent loudness across songs",
                      prefs.normalize_volume, [v = prefs.normalize_volume]() { Provider<PlayerProvider>::of().set_normalize_volume(!v); }),
        sp_switch_row("sp_sw_autoplay", Icons.radio, "Autoplay Similar Songs", "Keep music playing with matched radio tracks",
                      prefs.auto_queue_recs, [v = prefs.auto_queue_recs]() { Provider<PlayerProvider>::of().set_auto_queue_recs(!v); }),
        sp_switch_row("sp_sw_offline", Icons.download, "Offline Mode", "Play only locally cached tracks",
                      prefs.offline_mode, [v = prefs.offline_mode]() { Provider<PlayerProvider>::of().set_offline_mode(!v); })
    }));

    // 4. Content & Audio Quality
    const std::string detected_reg = prefs.detected_country.empty() ? "US" : prefs.detected_country;
    kids.push_back(sp_section("Content & Audio Quality", {
        sp_setting_row(Icons.sliders, "Streaming Quality", "Audio bitrate for online playback", prefs.audio_quality, []() { open_audio_quality_sheet(); }),
        sp_setting_row(Icons.globe, "Region & Language", "Automatically matched to your location", "Auto (" + detected_reg + ")", nullptr),
        sp_switch_row("sp_sw_lyrics", Icons.lyrics, "Synced Lyrics Auto-Scroll", "Keep active lyric line centered during playback",
                      prefs.lyrics_autoscroll, [v = prefs.lyrics_autoscroll]() { Provider<PlayerProvider>::of().set_lyrics_autoscroll(!v); })
    }));

    // 5. Backup & Restore (Native OS File Picker JSON Export & Import of all user_* SQLite tables!)
    kids.push_back(sp_section("Backup & Restore", {
        sp_setting_row(Icons.download, "Export Backup (JSON)", "Choose where to save playlists, likes & queue", "Save As", []() {
            Provider<PlayerProvider>::of().backup_user_data_json();
        }),
        sp_setting_row(Icons.upload, "Import Backup (JSON)", "Pick a Music JSON backup file to restore", "Browse", []() {
            if (!CacheManager::instance().launch_backup_import([](const std::string& json_str) {
                if (!json_str.empty()) {
                    Provider<PlayerProvider>::of().restore_user_data_json(json_str);
                }
            })) {
                open_restore_backup_sheet();
            }
        })
    }));

    // 6. Storage & Cache
    kids.push_back(sp_section("Storage", {
        sp_setting_row(Icons.trash, "Clear Audio Cache", "Removes cached offline audio streams", PlayerProvider::format_bytes(dl_bytes), []() {
            Provider<PlayerProvider>::of().clear_audio_cache();
        }, true),
        sp_setting_row(Icons.trash, "Clear Image Cache", "Removes cached album covers & thumbnails", "", []() {
            Provider<PlayerProvider>::of().clear_image_cache();
        }, true)
    }));

    return DraggableScrollableSheet({
        .key = "spotify_settings_sheet",
        .title = "Settings",
        .height_fraction = 0.94f,
        .is_dark = true,
        .ambient_start = Color::from_rgb(0x1E1E24),
        .ambient_end = Color::from_rgb(0x121214),
        .on_dismiss = []() { Navigator::pop(); },
        .children = std::move(kids)
    });
}

void open_settings_sheet() {
    showModalBottomSheet([]() -> Widget {
        return build_settings_screen();
    });
}

} // namespace aeri
