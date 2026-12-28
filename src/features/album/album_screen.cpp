#include "album_screen.hpp"

#include "../../shared_components/track_row.hpp"
#include "../../state/player_provider.hpp"

#include <algorithm>
#include <random>

namespace aeri {

using namespace pixelzero;

Widget build_album_screen(const std::string& album_title) {
    auto& player = Provider<PlayerProvider>::of();
    const auto all = player.live_tracks();

    std::vector<Track> album_tracks;
    for (const auto& t : all) {
        if (t.album == album_title || t.title == album_title) {
            album_tracks.push_back(t);
        }
    }
    if (album_tracks.empty() && !all.empty()) {
        for (size_t i = 0; i < std::min<size_t>(8, all.size()); ++i) album_tracks.push_back(all[i]);
    }

    const Track hero = !album_tracks.empty() ? album_tracks[0] : player.current_track();
    float total_dur = 0.0f;
    for (const auto& t : album_tracks) total_dur += t.duration_sec;
    int total_mins = std::max(1, static_cast<int>(std::round(total_dur / 60.0f)));

    auto [grad_top, grad_bot] = CacheManager::instance().get_gradient_for_url(
        hero.artwork_url, hero.accent_a, Color::from_rgb(0x000000));

    std::vector<Widget> track_rows;
    for (size_t i = 0; i < album_tracks.size(); ++i) {
        track_rows.push_back(build_track_row(album_tracks[i], i + 1 < album_tracks.size()));
    }

    return Container({
        .color = grad_top,
        .gradient_end = Color::from_rgb(0x000000),
        .gradient_angle_deg = 180.0f,
        .children = {
            SafeArea(ScrollView({
                .key = "aeri_album_scroll_" + album_title,
                .gap = 18.0f,
                .padding = EdgeInsets{.left = 16.0f, .top = 56.0f, .right = 16.0f, .bottom = 178.0f},
                .children = {
                    Center(CachedNetworkImage({
                        .url = hero.artwork_url,
                        .width = 216.0f,
                        .height = 216.0f,
                        .corner_radius = 16.0f,
                        .fallback_start = grad_top,
                        .fallback_end = grad_bot,
                        .fallback_icon = Icons.disc
                    })),
                    Column({
                        .gap = 4.0f,
                        .cross_axis = CrossAxisAlignment::Center,
                        .children = {
                            Text(album_title.empty() ? hero.album : album_title,
                                 {.font_size = 22.0f, .weight = FontWeight::Bold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 2}),
                            GestureDetector(
                                GestureCallbacks{.on_tap = [art = hero.artist]() { Navigator::push("/artist", art); }},
                                Text(hero.artist, {.font_size = 15.5f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFA2D48)})
                            ),
                            Text(std::to_string(album_tracks.size()) + " songs • " + std::to_string(total_mins) + " min",
                                 {.font_size = 13.0f, .color = Color{255, 255, 255, 170}})
                        }
                    }),
                    Row({
                        .gap = 12.0f,
                        .children = {
                            Expanded({
                                .flex = 1.0f,
                                .children = {
                                    Button({
                                        .label = "Play",
                                        .icon = Icons.play,
                                        .height = 46.0f,
                                        .corner_radius = 14.0f,
                                        .color = Color::from_rgb(0xFA2D48),
                                        .text_color = Color::from_rgb(0xFFFFFF),
                                        .on_tap = [album_tracks]() {
                                            if (!album_tracks.empty()) Provider<PlayerProvider>::of().play_queue(album_tracks, 0);
                                        }
                                    })
                                }
                            }),
                            Expanded({
                                .flex = 1.0f,
                                .children = {
                                    Button({
                                        .label = "Shuffle",
                                        .icon = Icons.shuffle,
                                        .height = 46.0f,
                                        .corner_radius = 14.0f,
                                        .color = Color{255, 255, 255, 28},
                                        .text_color = Color::from_rgb(0xFFFFFF),
                                        .on_tap = [album_tracks]() {
                                            if (album_tracks.empty()) return;
                                            auto shuf = album_tracks;
                                            std::mt19937 rng{std::random_device{}()};
                                            std::shuffle(shuf.begin(), shuf.end(), rng);
                                            Provider<PlayerProvider>::of().play_queue(shuf, 0);
                                        }
                                    })
                                }
                            })
                        }
                    }),
                    Container({
                        .padding = EdgeInsets::symmetric(12.0f, 6.0f),
                        .corner_radius = 16.0f,
                        .border_width = 0.7f,
                        .color = Color{18, 18, 22, 210},
                        .border_color = Color{255, 255, 255, 20},
                        .children = {Column({.cross_axis = CrossAxisAlignment::Stretch, .children = std::move(track_rows)})}
                    })
                }
            }), true, false)
        }
    });
}

} // namespace aeri
