cmake_minimum_required(VERSION 3.28)
project(pixelzero_music LANGUAGES C CXX)

set(PIXELZERO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PIXELZERO_BUILD_CLI OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../.." "${CMAKE_CURRENT_BINARY_DIR}/pixelzero_sdk")

set(YTMCPP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/external/ytmcpp/ytmcpp")
set(SQLITE3_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/external/sqlite3")

set_source_files_properties("${SQLITE3_ROOT}/sqlite3.c" PROPERTIES COMPILE_FLAGS "-w")

pixelzero_add_app(pixelzero_music
    SOURCES
        src/main.cpp
        src/model/lyrics_store.cpp
        src/model/music_db.cpp
        src/model/ytmcpp_android_http.cpp
        src/model/ytm_api.cpp
        src/state/player_provider.cpp
        src/shared_components/album_card.cpp
        src/shared_components/track_row.cpp
        src/shared_components/miniplayer_widget.cpp
        src/features/home/home_screen.cpp
        src/features/explore/explore_screen.cpp
        src/features/search/search_screen.cpp
        src/features/artist/artist_screen.cpp
        src/features/album/album_screen.cpp
        src/features/playlist/playlist_screen.cpp
        src/features/library/library_screen.cpp
        src/features/onboarding/onboarding_screen.cpp
        src/features/settings/settings_screen.cpp
        src/features/player/now_playing_sheet.cpp
        "${SQLITE3_ROOT}/sqlite3.c"
        "${YTMCPP_ROOT}/src/sha1.cpp"
        "${YTMCPP_ROOT}/src/session.cpp"
        "${YTMCPP_ROOT}/src/parser.cpp"
        "${YTMCPP_ROOT}/src/api.cpp"
        "${YTMCPP_ROOT}/src/ytmusic.cpp"
)

target_include_directories(pixelzero_music PRIVATE
    "${SQLITE3_ROOT}"
    "${YTMCPP_ROOT}/include"
    "${YTMCPP_ROOT}/third_party"
)
