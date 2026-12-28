#include "features/album/album_screen.hpp"
#include "features/artist/artist_screen.hpp"
#include "features/explore/explore_screen.hpp"
#include "features/home/home_screen.hpp"
#include "features/library/library_screen.hpp"
#include "features/onboarding/onboarding_screen.hpp"
#include "features/playlist/playlist_screen.hpp"
#include "features/search/search_screen.hpp"
#include "features/settings/settings_screen.hpp"
#include "shared_components/miniplayer_widget.hpp"
#include "shared_components/track_row.hpp"
#include "state/player_provider.hpp"

#include <pixelzero/base.hpp>

namespace {

using namespace pixelzero;

Widget build_nav_item(IconData icon, const std::string& label, bool active, std::function<void()> on_tap, bool vertical_rail = false) {
    Color fg = active ? Color::from_rgb(0xFFFFFF) : Color::from_rgb(0x9E9EA6);
    Widget item = GestureDetector(
        GestureCallbacks{.on_tap = std::move(on_tap)},
        Container({
            .height = vertical_rail ? 58.0f : 52.0f,
            .padding = EdgeInsets::symmetric(4.0f, 4.0f),
            .corner_radius = 12.0f,
            .color = (vertical_rail && active) ? Color{255, 255, 255, 18} : Color{0, 0, 0, 0},
            .children = {
                Center(Column({
                    .gap = 3.0f,
                    .cross_axis = CrossAxisAlignment::Center,
                    .children = {
                        Icon(icon, {.size = 22.0f, .color = fg}),
                        Text(label, {
                            .font_size = 11.0f,
                            .weight = active ? FontWeight::Bold : FontWeight::Medium,
                            .color = fg
                        })
                    }
                }))
            }
        })
    );
    item.jelly_press = true;
    return item;
}

void navigate_tab(size_t idx) {
    if (idx == 3) {
        aeri::open_spotify_create_sheet();
        return;
    }
    if (Navigator::current_route() != "/") {
        Navigator::push_and_remove_until("/", [](const std::string&) { return false; });
    }
    Provider<aeri::PlayerProvider>::of().set_active_tab(idx);
}

ExpressiveApp create_aeri_app() {
    FrameProfiler::instance().set_enabled(false);
    GlassSystemConfig::set_auto_adaptive(false);
    GlassSystemConfig::set_enabled(false);

    auto& player = Provider<aeri::PlayerProvider>::of();
    player.add_listener([]() {
        Navigator::request_rebuild();
    });
    player.bootstrap_live_catalog();

    return ExpressiveApp{
        .title = "Music",
        .theme = ExpressiveTheme::dark(),
        .system_chrome = SystemChromeConfig{
            .ui_mode = SystemUiMode::ImmersiveSticky,
            .overlay_style = SystemUiOverlayStyle::light()
        },
        .window = DesktopWindowOptions{
            .width = 1280,
            .height = 800,
            .min_width = 420,
            .min_height = 600,
            .max_width = 0,
            .max_height = 0,
            .fullscreen = false,
            .resizable = true,
            .title_bar = TitleBarStyle::CustomDefault,
            .title_bar_title = "Music",
            .title_bar_icon_path = CacheManager::instance().cache_dir() + "/app_logo.png",
            .minimize_to_tray_on_close = true,
            .enable_system_tray = true,
            .tray_tooltip = "Music",
            .tray_menu = {
                TrayMenuItem{.id = "open", .label = "Open Music", .on_click = []() {
                    platform::SystemTray::trigger_activate();
                }},
                TrayMenuItem{.id = "sep1", .is_separator = true},
                TrayMenuItem{.id = "play_pause", .label = "Play / Pause", .on_click = []() {
                    Provider<aeri::PlayerProvider>::of().toggle_play_pause();
                }},
                TrayMenuItem{.id = "next", .label = "Next Track", .on_click = []() {
                    Provider<aeri::PlayerProvider>::of().next_track();
                }},
                TrayMenuItem{.id = "sep2", .is_separator = true},
                TrayMenuItem{.id = "nav_home", .label = "Home", .on_click = []() {
                    platform::SystemTray::trigger_activate();
                    navigate_tab(0);
                }},
                TrayMenuItem{.id = "nav_search", .label = "Search", .on_click = []() {
                    platform::SystemTray::trigger_activate();
                    navigate_tab(1);
                }},
                TrayMenuItem{.id = "nav_library", .label = "Library", .on_click = []() {
                    platform::SystemTray::trigger_activate();
                    navigate_tab(2);
                }},
                TrayMenuItem{.id = "nav_settings", .label = "Settings", .on_click = []() {
                    platform::SystemTray::trigger_activate();
                    aeri::open_settings_sheet();
                }},
                TrayMenuItem{.id = "sep3", .is_separator = true},
                TrayMenuItem{.id = "quit", .label = "Quit Music", .on_click = []() {
                    platform::SystemTray::hide();
                    std::exit(0);
                }}
            }
        },
        .initial_route = "/",
        .routes = {
            {"/", [](const RouteArgs&) -> Widget {
                auto& p = Provider<aeri::PlayerProvider>::of();
                if (!p.onboarding_completed()) {
                    return aeri::build_onboarding_screen();
                }
                switch (p.active_tab()) {
                    case 0: return aeri::build_home_screen();
                    case 1: return aeri::build_search_screen();
                    case 2: return aeri::build_library_screen();
                    default: return aeri::build_explore_screen();
                }
            }},
            {"/artist", [](const RouteArgs& args) -> Widget {
                const auto* name = args.as<std::string>();
                return aeri::build_artist_screen(name ? *name : "Artist");
            }},
            {"/album", [](const RouteArgs& args) -> Widget {
                const auto* title = args.as<std::string>();
                return aeri::build_album_screen(title ? *title : "");
            }},
            {"/playlist", [](const RouteArgs& args) -> Widget {
                const auto* pid = args.as<std::string>();
                return aeri::build_playlist_screen(pid ? *pid : "");
            }},
            {"/history", [](const RouteArgs&) -> Widget {
                return aeri::build_history_screen();
            }}
        },
        .builder = [](Widget active_screen) -> Widget {
            auto& p = Provider<aeri::PlayerProvider>::of();
            if (!p.onboarding_completed()) {
                return Scaffold({
                    .key = "aeri_root_scaffold",
                    .body = std::move(active_screen),
                    .background_color = Color::from_rgb(0x121212)
                });
            }
            const bool on_subpage = (Navigator::current_route() != "/");
            const bool landscape = MediaQuery::is_landscape();
            const size_t tab = p.active_tab();

            const std::string cur_route = Navigator::current_route();
            std::optional<Widget> top_bar{};
            if (on_subpage && cur_route != "/playlist" && cur_route != "/history") {
                const float left_pad = landscape ? (76.0f + PlatformInsets::get().left + 12.0f) : 12.0f;
                top_bar = Padding({
                    .padding = EdgeInsets{.left = left_pad, .top = std::max(14.0f, PlatformInsets::get().top + 4.0f), .right = 12.0f},
                    .children = {
                        Row({
                            .cross_axis = CrossAxisAlignment::Center,
                            .children = {
                                IconButton({
                                    .key = "subpage_back_btn",
                                    .icon = Icons.chevron_left,
                                    .width = 38.0f,
                                    .height = 38.0f,
                                    .color = Color{0, 0, 0, 140},
                                    .text_color = Color::from_rgb(0xFFFFFF),
                                    .on_tap = []() { Navigator::pop(); }
                                }),
                                Spacer()
                            }
                        })
                    }
                });
            }

            // Landscape Adaptive Layout (MediaQuery): Left Spotify Navigation Rail + Content + Bottom MiniPlayer!
            if (landscape) {
                const auto ins = PlatformInsets::get();
                Widget rail = Container({
                    .key = "spotify_landscape_rail",
                    .width = 76.0f + ins.left,
                    .padding = EdgeInsets{.left = 6.0f + ins.left, .top = std::max(10.0f, ins.top), .right = 6.0f, .bottom = 10.0f},
                    .border_width = 0.5f,
                    .color = Color::from_rgb(0x0B0B0D),
                    .border_color = Color{255, 255, 255, 18},
                    .children = {
                        Column({
                            .gap = 8.0f,
                            .cross_axis = CrossAxisAlignment::Stretch,
                            .children = {
                                build_nav_item(Icons.home,       "Home",    !on_subpage && tab == 0, []() { navigate_tab(0); }, true),
                                build_nav_item(Icons.search,     "Search",  !on_subpage && tab == 1, []() { navigate_tab(1); }, true),
                                build_nav_item(Icons.list_music, "Library", !on_subpage && tab == 2, []() { navigate_tab(2); }, true),
                                build_nav_item(Icons.plus,       "Create",  false,                   []() { navigate_tab(3); }, true)
                            }
                        })
                    }
                });

                Widget right_pane = Padding({
                    .padding = EdgeInsets{.right = ins.right},
                    .children = {
                        Column({
                            .cross_axis = CrossAxisAlignment::Stretch,
                            .children = {
                                Expanded({.flex = 1.0f, .children = {std::move(active_screen)}}),
                                Padding({
                                    .padding = EdgeInsets{.bottom = std::max(4.0f, ins.bottom)},
                                    .children = {aeri::build_miniplayer_widget()}
                                })
                            }
                        })
                    }
                });

                return Scaffold({
                    .key = "aeri_root_scaffold",
                    .app_bar = std::move(top_bar),
                    .body = Row({
                        .cross_axis = CrossAxisAlignment::Stretch,
                        .children = {
                            std::move(rail),
                            Expanded({.flex = 1.0f, .children = {std::move(right_pane)}})
                        }
                    }),
                    .background_color = Color::from_rgb(0x121212),
                    .extend_body_behind_app_bar = true
                });
            }

            // Portrait Edge-to-Edge Spotify Bottom Bar (Home | Search | Your Library | Create) + MiniPlayer!
            float nav_bot = std::max(10.0f, PlatformInsets::get().bottom + 2.0f);
            Widget bottom_nav = Container({
                .key = "spotify_edge_bottom_nav",
                .padding = EdgeInsets{.left = 4.0f, .top = 4.0f, .right = 4.0f, .bottom = nav_bot},
                .border_width = 0.5f,
                .color = Color{14, 14, 16, 244},
                .border_color = Color{255, 255, 255, 18},
                .children = {
                    Row({
                        .children = {
                            Expanded({.flex = 1.0f, .children = {build_nav_item(Icons.home,       "Home",         !on_subpage && tab == 0, []() { navigate_tab(0); })}}),
                            Expanded({.flex = 1.0f, .children = {build_nav_item(Icons.search,     "Search",       !on_subpage && tab == 1, []() { navigate_tab(1); })}}),
                            Expanded({.flex = 1.0f, .children = {build_nav_item(Icons.list_music, "Library",      !on_subpage && tab == 2, []() { navigate_tab(2); })}}),
                            Expanded({.flex = 1.0f, .children = {build_nav_item(Icons.plus,       "Create",       false,                   []() { navigate_tab(3); })}})
                        }
                    })
                }
            });

            Widget bottom_chrome = Column({
                .gap = 0.0f,
                .cross_axis = CrossAxisAlignment::Stretch,
                .children = {
                    aeri::build_miniplayer_widget(),
                    std::move(bottom_nav)
                }
            });

            return Scaffold({
                .key = "aeri_root_scaffold",
                .app_bar = std::move(top_bar),
                .body = std::move(active_screen),
                .bottom_bar = std::move(bottom_chrome),
                .background_color = Color::from_rgb(0x121212),
                .extend_body_behind_app_bar = true
            });
        },
        .on_tick = [](float dt) -> bool {
            return Provider<aeri::PlayerProvider>::of().tick(dt);
        }
    };
}

} // namespace

PIXELZERO_RUN_APP(create_aeri_app);
