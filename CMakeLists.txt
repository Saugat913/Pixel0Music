cmake_minimum_required(VERSION 3.28)
project(pixelzero_music LANGUAGES C CXX)

set(PIXELZERO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PIXELZERO_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(PIXELZERO_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../framework" CACHE PATH "Pixel0 SDK source directory")
add_subdirectory("${PIXELZERO_SDK_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/pixelzero_sdk")

set(YTMCPP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/external/ytmcpp/ytmcpp")
set(SQLITE3_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/external/sqlite3")

set_source_files_properties("${SQLITE3_ROOT}/sqlite3.c" PROPERTIES COMPILE_FLAGS "-w")

pixelzero_add_app(pixelzero_music
    SOURCES
        src/main.cpp
        src/model/lyrics_store.cpp
        src/model/taste.cpp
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

option(PIXEL0MUSIC_BUILD_TESTS "Build the local library regression test" OFF)
if(PIXEL0MUSIC_BUILD_TESTS)
    enable_testing()
    add_executable(test_music_library test_library.cpp src/model/music_db.cpp "${SQLITE3_ROOT}/sqlite3.c")
    target_compile_features(test_music_library PRIVATE cxx_std_23)
    target_link_libraries(test_music_library PRIVATE pixelzero::foundation ${CMAKE_DL_LIBS})
    target_include_directories(test_music_library PRIVATE "${SQLITE3_ROOT}" "${YTMCPP_ROOT}/third_party")
    add_test(NAME music_library COMMAND test_music_library)
endif()

if(PIXEL0MUSIC_BUILD_TESTS)
    add_executable(test_taste test_taste.cpp src/model/taste.cpp)
    target_compile_features(test_taste PRIVATE cxx_std_23)
    target_link_libraries(test_taste PRIVATE pixelzero::foundation)
    target_include_directories(test_taste PRIVATE "${YTMCPP_ROOT}/third_party")
    add_test(NAME listening_profile COMMAND test_taste)
endif()
