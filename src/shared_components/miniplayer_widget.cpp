#include "miniplayer_widget.hpp"

#include "../features/player/now_playing_sheet.hpp"
#include "../state/player_provider.hpp"

namespace aeri {

using namespace pixelzero;

Widget build_miniplayer_widget() {
    auto& player = Provider<PlayerProvider>::of();
    const auto track = player.current_track();
    if (track.id.empty() && track.title.empty()) {
        return SizedBox({.height = 0.0f});
    }
    const bool playing = player.is_playing();
    const bool liked = player.is_liked(track.id);
    const float prog = player.progress();
    const bool landscape = MediaQuery::is_landscape();

    auto [art_top, art_bot] = CacheManager::instance().get_gradient_for_url(
        track.artwork_url, track.accent_a, track.accent_b);

    // Rich Spotify-style edge-to-edge album-colored MiniPlayer bar with bottom 2dp progress hairline!
    float bar_avail_w = std::max(220.0f, MediaQuery::width() - (landscape ? 92.0f : 16.0f) - 16.0f);
    Widget bar = Container({
        .key = "spotify_miniplayer_bar",
        .height = 58.0f,
        .padding = EdgeInsets{.left = 8.0f, .top = 7.0f, .right = 8.0f, .bottom = 0.0f},
        .corner_radius = 10.0f,
        .border_width = 0.6f,
        .color = art_top,
        .gradient_end = art_bot,
        .gradient_angle_deg = 145.0f,
        .border_color = Color{255, 255, 255, 36},
        .children = {
            Column({
                .gap = 6.0f,
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    Row({
                        .gap = 10.0f,
                        .cross_axis = CrossAxisAlignment::Center,
                        .children = {
                            Hero("now_playing_art", CachedNetworkImage({
                                .url = track.artwork_url,
                                .width = 42.0f,
                                .height = 42.0f,
                                .corner_radius = 6.0f,
                                .fallback_start = art_top,
                                .fallback_end = art_bot,
                                .fallback_icon = Icons.music
                            })),
                            Expanded({
                                .flex = 1.0f,
                                .children = {
                                    Column({
                                        .gap = 1.0f,
                                        .cross_axis = CrossAxisAlignment::Stretch,
                                        .children = {
                                            Text(track.title, {.font_size = 14.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                                            Text(track.artist, {.font_size = 12.0f, .weight = FontWeight::Regular, .color = Color{255, 255, 255, 196}, .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                        }
                                    })
                                }
                            }),
                            IconButton({
                                .key = "mini_like_btn",
                                .icon = Icons.heart,
                                .width = 34.0f,
                                .height = 34.0f,
                                .color = Color{0, 0, 0, 0},
                                .text_color = liked ? Color::from_rgb(0x1ED760) : Color::from_rgb(0xFFFFFF),
                                .on_tap = [track]() { Provider<PlayerProvider>::of().toggle_like(track); }
                            }),
                            IconButton({
                                .key = "mini_play_btn",
                                .icon = playing ? Icons.pause : Icons.play,
                                .width = 36.0f,
                                .height = 36.0f,
                                .color = Color{0, 0, 0, 0},
                                .text_color = Color::from_rgb(0xFFFFFF),
                                .on_tap = []() { Provider<PlayerProvider>::of().toggle_play_pause(); }
                            })
                        }
                    }),
                    Container({
                        .height = 2.0f,
                        .corner_radius = 1.0f,
                        .color = Color{255, 255, 255, 56},
                        .children = {
                            Row({
                                .children = {
                                    Container({
                                        .width = std::max(4.0f, bar_avail_w * prog),
                                        .height = 2.0f,
                                        .corner_radius = 1.0f,
                                        .color = Color::from_rgb(0xFFFFFF)
                                    })
                                }
                            })
                        }
                    })
                }
            })
        }
    });

    Widget tap = GestureDetector(
        GestureCallbacks{.on_tap = []() { open_now_playing_sheet(); }},
        std::move(bar)
    );
    tap.jelly_press = true;

    return Padding({
        .padding = EdgeInsets{.left = 8.0f, .right = 8.0f, .bottom = 2.0f},
        .children = {std::move(tap)}
    });
}

} // namespace aeri
