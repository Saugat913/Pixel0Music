#include "onboarding_screen.hpp"

#include "../../state/player_provider.hpp"

namespace aeri {

using namespace pixelzero;

namespace {

struct FeatureCardSpec {
    IconData icon;
    std::string title_line1;
    std::string title_line2;
    std::string sub_line1;
    std::string sub_line2;
    Color grad_start;
    Color grad_end;
    Color border_col;
};

Widget build_brand_mark() {
    // Crisp pre-rounded Pixel0Music app logo (transparent corners, zero redundant frame!)
    return Widget{
        .kind = WidgetKind::Container,
        .width = 58.0f,
        .height = 58.0f,
        .corner_radius = 0.0f,
        .background_color = Color{0, 0, 0, 0},
        .image_path = CacheManager::instance().cache_dir() + "/app_logo.png"
    };
}

Widget build_feature_card(const FeatureCardSpec& spec, float w, float h, float rot_deg,
                          float tx, float ty, bool is_hero, std::function<void()> on_tap) {
    Widget card = GestureDetector(
        GestureCallbacks{.on_tap = std::move(on_tap)},
        Container({
            .width = w,
            .height = h,
            .padding = EdgeInsets{.left = 14.0f, .top = 26.0f, .right = 14.0f, .bottom = 22.0f},
            .corner_radius = 24.0f,
            .border_width = is_hero ? 1.4f : 1.0f,
            .color = spec.grad_start,
            .gradient_end = spec.grad_end,
            .gradient_angle_deg = 165.0f,
            .border_color = spec.border_col,
            .children = {
                Column({
                    .gap = 12.0f,
                    .main_axis = MainAxisAlignment::Center,
                    .cross_axis = CrossAxisAlignment::Center,
                    .children = {
                        // Soft translucent circular icon badge
                        Container({
                            .width = is_hero ? 76.0f : 64.0f,
                            .height = is_hero ? 76.0f : 64.0f,
                            .corner_radius = is_hero ? 38.0f : 32.0f,
                            .color = Color{255, 255, 255, 38},
                            .children = {
                                Center(Icon(spec.icon, {
                                    .size = is_hero ? 32.0f : 26.0f,
                                    .stroke_width = 2.0f,
                                    .color = Color::from_rgb(0xFFFFFF)
                                }))
                            }
                        }),
                        SizedBox({.height = 6.0f}),
                        Column({
                            .gap = 1.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                Text(spec.title_line1, {
                                    .font_size = is_hero ? 19.5f : 17.5f,
                                    .weight = FontWeight::Bold,
                                    .color = Color::from_rgb(0xFFFFFF)
                                }),
                                Text(spec.title_line2, {
                                    .font_size = is_hero ? 19.5f : 17.5f,
                                    .weight = FontWeight::Bold,
                                    .color = Color::from_rgb(0xFFFFFF)
                                })
                            }
                        }),
                        Column({
                            .gap = 1.0f,
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                Text(spec.sub_line1, {
                                    .font_size = 12.5f,
                                    .weight = FontWeight::Medium,
                                    .color = Color{255, 255, 255, 190}
                                }),
                                spec.sub_line2.empty()
                                    ? SizedBox({.height = 0.0f})
                                    : Text(spec.sub_line2, {
                                          .font_size = 12.5f,
                                          .weight = FontWeight::Medium,
                                          .color = Color{255, 255, 255, 190}
                                      })
                            }
                        })
                    }
                })
            }
        })
    );
    card.rotation_deg = rot_deg;
    card.translate_x = tx;
    card.translate_y = ty;
    card.jelly_press = true;
    return card;
}

Widget build_connect_youtube_cta(std::function<void()> on_tap) {
    Widget pill = GestureDetector(
        GestureCallbacks{.on_tap = std::move(on_tap)},
        Container({
            .height = 54.0f,
            .padding = EdgeInsets::symmetric(20.0f, 0.0f),
            .corner_radius = 27.0f,
            .color = Color::from_rgb(0xFFFFFF),
            .children = {
                Row({
                    .gap = 10.0f,
                    .main_axis = MainAxisAlignment::Center,
                    .cross_axis = CrossAxisAlignment::Center,
                    .children = {
                        // Red circular YouTube icon (red circle -> white rounded rect -> red play mark)
                        Container({
                            .width = 28.0f,
                            .height = 28.0f,
                            .corner_radius = 14.0f,
                            .color = Color::from_rgb(0xFF0000),
                            .children = {
                                Center(Container({
                                    .width = 16.0f,
                                    .height = 11.5f,
                                    .corner_radius = 3.2f,
                                    .color = Color::from_rgb(0xFFFFFF),
                                    .children = {
                                        Center(Icon(Icons.play, {
                                            .size = 7.0f,
                                            .stroke_width = 2.6f,
                                            .color = Color::from_rgb(0xFF0000)
                                        }))
                                    }
                                }))
                            }
                        }),
                        Text("Connect with YouTube", {
                            .font_size = 16.0f,
                            .weight = FontWeight::Bold,
                            .color = Color::from_rgb(0x111114)
                        })
                    }
                })
            }
        })
    );
    pill.jelly_press = true;
    return pill;
}

} // namespace

// Immersive Dark Plum Onboarding with 3-Card Fanned Rotated Feature Carousel:
// - Tap either tilted side card to bring it into the center spotlight!
// - Connect with YouTube (Google OAuth) OR Skip for now.
Widget build_onboarding_screen() {
    static int active_card = 1; // 0=Free/No Ads, 1=Background Playback (default center hero), 2=Offline Available

    static const FeatureCardSpec kSpecs[3] = {
        {
            Icons.sparkles,
            "Free with", "no ads",
            "Zero", "interruptions",
            Color::from_rgb(0x7076F4), Color::from_rgb(0x3639A8),
            Color{180, 188, 255, 95}
        },
        {
            Icons.music,
            "Background", "playback",
            "Listen with screen off", "",
            Color::from_rgb(0xE24A94), Color::from_rgb(0x7A0E46),
            Color{255, 160, 210, 125}
        },
        {
            Icons.download,
            "Offline", "available",
            "Listen without", "internet",
            Color::from_rgb(0x06C78A), Color::from_rgb(0x046244),
            Color{130, 255, 210, 95}
        }
    };

    const int left_idx   = (active_card + 2) % 3;
    const int center_idx = active_card;
    const int right_idx  = (active_card + 1) % 3;

    // Fanned 3-card Stack: clean 3:4 portrait aspect ratio — left (-7 deg) & right (+7 deg) behind, center hero (0 deg) in front!
    Widget fanned_cards = SizedBox({
        .height = 264.0f,
        .children = {
            Stack({
                // Left tilted card
                Align({
                    .alignment = Alignment::Center,
                    .children = {
                        build_feature_card(kSpecs[left_idx], 156.0f, 224.0f, -7.0f, -152.0f, 14.0f, false, [left_idx]() {
                            active_card = left_idx;
                            Provider<PlayerProvider>::of().notify_listeners();
                        })
                    }
                }),
                // Right tilted card
                Align({
                    .alignment = Alignment::Center,
                    .children = {
                        build_feature_card(kSpecs[right_idx], 156.0f, 224.0f, 7.0f, 152.0f, 14.0f, false, [right_idx]() {
                            active_card = right_idx;
                            Provider<PlayerProvider>::of().notify_listeners();
                        })
                    }
                }),
                // Center hero card (painted last -> cleanly in front!)
                Align({
                    .alignment = Alignment::Center,
                    .children = {
                        build_feature_card(kSpecs[center_idx], 180.0f, 248.0f, 0.0f, 0.0f, 0.0f, true, [center_idx]() {
                            active_card = (center_idx + 1) % 3;
                            Provider<PlayerProvider>::of().notify_listeners();
                        })
                    }
                })
            })
        }
    });

    return Container({
        .color = Color::from_rgb(0x16050C),
        .gradient_end = Color::from_rgb(0x220A15),
        .gradient_angle_deg = 175.0f,
        .children = {
            SafeArea(Padding({
                .padding = EdgeInsets{.left = 20.0f, .top = 18.0f, .right = 20.0f, .bottom = 22.0f},
                .children = {
                    Column({
                        .main_axis = MainAxisAlignment::SpaceBetween,
                        .cross_axis = CrossAxisAlignment::Stretch,
                        .children = {
                            // Top centered brand mark
                            Padding({
                                .padding = EdgeInsets{.top = 6.0f},
                                .children = {Center(build_brand_mark())}
                            }),

                            // Fanned rotated 3-card hero showcase
                            std::move(fanned_cards),

                            // Centered editorial copy (tight, balanced typographic hierarchy)
                            Padding({
                                .padding = EdgeInsets::symmetric(12.0f, 0.0f),
                                .children = {
                                    Column({
                                        .gap = 10.0f,
                                        .cross_axis = CrossAxisAlignment::Center,
                                        .children = {
                                            Column({
                                                .gap = 2.0f,
                                                .cross_axis = CrossAxisAlignment::Center,
                                                .children = {
                                                    Text("Music that moves", {
                                                        .font_size = 30.0f,
                                                        .weight = FontWeight::Bold,
                                                        .color = Color::from_rgb(0xFFFFFF)
                                                    }),
                                                    Text("with you", {
                                                        .font_size = 30.0f,
                                                        .weight = FontWeight::Bold,
                                                        .color = Color::from_rgb(0xFFFFFF)
                                                    })
                                                }
                                            }),
                                            Column({
                                                .gap = 3.0f,
                                                .cross_axis = CrossAxisAlignment::Center,
                                                .children = {
                                                    Text("Discover, stream, and download your favorite", {
                                                        .font_size = 14.0f,
                                                        .color = Color::from_rgb(0xB4A7AC)
                                                    }),
                                                    Text("music completely free. Connect to sync your", {
                                                        .font_size = 14.0f,
                                                        .color = Color::from_rgb(0xB4A7AC)
                                                    }),
                                                    Text("library across devices.", {
                                                        .font_size = 14.0f,
                                                        .color = Color::from_rgb(0xB4A7AC)
                                                    })
                                                }
                                            })
                                        }
                                    })
                                }
                            }),

                            // Bottom Actions: Mobile shows Connect with YouTube + Skip; Desktop shows clean Continue button!
                            MediaQuery::is_desktop()
                                ? Column({
                                      .gap = 12.0f,
                                      .cross_axis = CrossAxisAlignment::Stretch,
                                      .children = {
                                          GestureDetector(
                                              GestureCallbacks{.on_tap = []() {
                                                  Provider<PlayerProvider>::of().complete_onboarding();
                                              }},
                                              Container({
                                                  .height = 54.0f,
                                                  .padding = EdgeInsets::symmetric(20.0f, 0.0f),
                                                  .corner_radius = 27.0f,
                                                  .color = Color::from_rgb(0xFFFFFF),
                                                  .children = {
                                                      Center(Text("Continue", {
                                                          .font_size = 16.5f,
                                                          .weight = FontWeight::Bold,
                                                          .color = Color::from_rgb(0x111114)
                                                      }))
                                                  }
                                              })
                                          )
                                      }
                                  })
                                : Column({
                                      .gap = 12.0f,
                                      .cross_axis = CrossAxisAlignment::Stretch,
                                      .children = {
                                          build_connect_youtube_cta([]() {
                                              if (!CacheManager::instance().launch_google_auth()) {
                                                  showToast("Google Sign-In is available on mobile devices", Icons.info, Color::from_rgb(0xE24A94));
                                              }
                                          }),
                                          Center(GestureDetector(
                                              GestureCallbacks{.on_tap = []() {
                                                  Provider<PlayerProvider>::of().complete_onboarding();
                                              }},
                                              Padding({
                                                  .padding = EdgeInsets::symmetric(18.0f, 8.0f),
                                                  .children = {
                                                      Text("Skip for now", {
                                                          .font_size = 14.5f,
                                                          .weight = FontWeight::Medium,
                                                          .color = Color::from_rgb(0x9C9095)
                                                      })
                                                  }
                                              })
                                          ))
                                      }
                                  })
                        }
                    })
                }
            }), true, true)
        }
    });
}

void open_taste_tuner_sheet() {}

} // namespace aeri
