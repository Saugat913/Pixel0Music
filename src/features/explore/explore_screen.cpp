#include "explore_screen.hpp"

#include "../../model/ytm_api.hpp"
#include "../../shared_components/album_card.hpp"
#include "../../state/player_provider.hpp"

namespace aeri {

using namespace pixelzero;

namespace {
Widget build_mood_grid(const std::vector<MoodCategory>& items) {
    std::vector<Widget> rows;
    for (size_t i = 0; i < items.size(); i += 2) {
        std::vector<Widget> pair;
        for (size_t j = 0; j < 2 && (i + j) < items.size(); ++j) {
            const auto& m = items[i + j];
            pair.push_back(Expanded({
                .flex = 1.0f,
                .children = {
                    GestureDetector(
                        GestureCallbacks{.on_tap = [lbl = m.label]() {
                            Provider<PlayerProvider>::of().search_live_api(lbl);
                            Provider<PlayerProvider>::of().set_active_tab(2);
                        }},
                        Container({
                            .height = 48.0f,
                            .corner_radius = 12.0f,
                            .color = Color::from_rgb(0x1C1C1E),
                            .children = {
                                Row({
                                    .gap = 12.0f,
                                    .cross_axis = CrossAxisAlignment::Center,
                                    .children = {
                                        Container({
                                            .width = 6.0f,
                                            .height = 48.0f,
                                            .corner_radius = 3.0f,
                                            .color = m.stripe
                                        }),
                                        Text(m.label, {.font_size = 14.5f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                                    }
                                })
                            }
                        })
                    )
                }
            }));
        }
        rows.push_back(Row({.gap = 10.0f, .children = std::move(pair)}));
    }
    return Column({.gap = 10.0f, .cross_axis = CrossAxisAlignment::Stretch, .children = std::move(rows)});
}
} // namespace

Widget build_explore_screen() {
    auto& player = Provider<PlayerProvider>::of();
    const auto tracks = player.live_tracks();
    auto shared_tracks = std::make_shared<const std::vector<Track>>(tracks);

    std::vector<Widget> rel_cards;
    for (size_t i = 0; i < std::min<size_t>(6, tracks.size()); ++i) {
        const auto& t = tracks[i];
        AlbumItem item{t.id, t.album, t.artist, "", t.artwork_url, "NEW", t.accent_a, t.accent_b};
        rel_cards.push_back(build_album_card(item, [shared_tracks, i]() {
            Provider<PlayerProvider>::of().play_queue_shared(shared_tracks, i);
        }));
    }

    std::vector<Widget> chart_cards;
    for (size_t i = 0; i < std::min<size_t>(6, tracks.size()); ++i) {
        size_t idx = (tracks.size() - 1 - i) % tracks.size();
        const auto& t = tracks[idx];
        AlbumItem item{t.id, t.title, t.artist, "", t.artwork_url, "TOP " + std::to_string(i + 1), t.accent_a, t.accent_b};
        chart_cards.push_back(build_album_card(item, [shared_tracks, idx]() {
            Provider<PlayerProvider>::of().play_queue_shared(shared_tracks, idx);
        }));
    }

    return SafeArea(ScrollView({
        .key = "aeri_explore_scroll",
        .gap = 22.0f,
        .padding = EdgeInsets{.left = 0.0f, .top = 12.0f, .right = 0.0f, .bottom = 178.0f},
        .children = {
            Padding({
                .padding = EdgeInsets::symmetric(16.0f, 0.0f),
                .children = {IosText::large_title("Browse", Color::from_rgb(0xFFFFFF))}
            }),

            Column({
                .gap = 10.0f,
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    Padding({
                        .padding = EdgeInsets::symmetric(16.0f, 0.0f),
                        .children = {IosText::title2("Popular New Releases", Color::from_rgb(0xFFFFFF))}
                    }),
                    ScrollView({
                        .key = "explore_releases_carousel",
                        .gap = 14.0f,
                        .horizontal = true,
                        .padding = EdgeInsets::symmetric(16.0f, 0.0f),
                        .children = std::move(rel_cards)
                    })
                }
            }),

            Column({
                .gap = 10.0f,
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    Padding({
                        .padding = EdgeInsets::symmetric(16.0f, 0.0f),
                        .children = {IosText::title2("Top Charts", Color::from_rgb(0xFFFFFF))}
                    }),
                    ScrollView({
                        .key = "explore_charts_carousel",
                        .gap = 14.0f,
                        .horizontal = true,
                        .padding = EdgeInsets::symmetric(16.0f, 0.0f),
                        .children = std::move(chart_cards)
                    })
                }
            }),

            Padding({
                .padding = EdgeInsets::symmetric(16.0f, 0.0f),
                .children = {
                    Column({
                        .gap = 12.0f,
                        .cross_axis = CrossAxisAlignment::Stretch,
                        .children = {
                            IosText::title2("Moods & Moments", Color::from_rgb(0xFFFFFF)),
                            build_mood_grid(YtmApi::moods_and_moments())
                        }
                    })
                }
            }),

            Padding({
                .padding = EdgeInsets::symmetric(16.0f, 0.0f),
                .children = {
                    Column({
                        .gap = 12.0f,
                        .cross_axis = CrossAxisAlignment::Stretch,
                        .children = {
                            IosText::title2("Genres", Color::from_rgb(0xFFFFFF)),
                            build_mood_grid(YtmApi::genres())
                        }
                    })
                }
            })
        }
    }), true, false);
}

} // namespace aeri
