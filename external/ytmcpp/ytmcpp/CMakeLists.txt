cmake_minimum_required(VERSION 3.16)
project(ytmcpp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(CURL REQUIRED)

# Prefer a system nlohmann_json; fall back to the vendored single header
# (third_party/nlohmann/json.hpp) so the project builds anywhere.
find_package(nlohmann_json 3.2 QUIET)
if(NOT nlohmann_json_FOUND)
  add_library(nlohmann_json INTERFACE)
  target_include_directories(nlohmann_json INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
endif()

add_library(ytmcpp
  src/sha1.cpp
  src/http.cpp
  src/session.cpp
  src/api.cpp
  src/parser.cpp
  src/ytmusic.cpp
)
target_include_directories(ytmcpp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(ytmcpp PUBLIC CURL::libcurl nlohmann_json::nlohmann_json)

add_executable(ytm_example examples/basic.cpp)
target_link_libraries(ytm_example PRIVATE ytmcpp)

if(WIN32)
  target_link_libraries(ytmcpp PUBLIC ws2_32 crypt32)
endif()
