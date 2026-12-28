#include "album_card.hpp"

namespace aeri {

using namespace pixelzero;

Widget build_album_card(const AlbumItem& item, std::function<void()> on_tap) {
    auto [ga, gb] = CacheManager::instance().get_gradient_for_url(item.artwork_url, item.accent_a, item.accent_b);

    Widget card = Container({
        .width = 152.0f,
        .children = {
            Column({
                .gap = 8.0f,
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    CachedNetworkImage({
                        .url = item.artwork_url,
                        .width = 152.0f,
                        .height = 152.0f,
                        .corner_radius = 16.0f,
                        .fallback_start = ga,
                        .fallback_end = gb,
                        .badge_text = item.badge,
                        .fallback_icon = Icons.disc
                    }),
                    Column({
                        .gap = 3.0f,
                        .cross_axis = CrossAxisAlignment::Stretch,
                        .children = {
                            Text(item.title, {.font_size = 14.5f, .weight = FontWeight::SemiBold, .color = Color::from_rgb(0xFFFFFF), .overflow = TextOverflow::Ellipsis, .max_lines = 1}),
                            Text(item.subtitle, {.font_size = 12.5f, .weight = FontWeight::Regular, .color = Color::from_rgb(0x8E8E93), .overflow = TextOverflow::Ellipsis, .max_lines = 1})
                        }
                    })
                }
            })
        }
    });

    if (on_tap) {
        Widget gd = GestureDetector(GestureCallbacks{.on_tap = std::move(on_tap)}, std::move(card));
        gd.jelly_press = true;
        return gd;
    }
    return card;
}

} // namespace aeri
