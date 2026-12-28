// ytmcpp - response parsing helpers for InnerTube's heavily nested JSON.
//
// InnerTube responses are trees of `*Renderer` objects; the same page can come
// in slightly different shapes. These helpers walk the common paths the way
// ytm-rs does, and tolerate the variations (wrapped vs bare rows, tabs in any
// order, continuation tokens in one of three places).
#pragma once

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <vector>

#include "ytmcpp/models.hpp"

namespace ytmcpp {
namespace parse {

/// Walk a path like "contents.tabs[0].tabRenderer.content" (arrays by [n]).
/// Returns nullptr when any step is missing - InnerTube answers omit fields
/// freely, so callers always check.
const nlohmann::json* jfind(const nlohmann::json& j, const std::string& path);

/// Concatenated `runs[].text` of a text object ("" when absent / null pointer).
/// The pointer overload is for paths InnerTube omits freely.
std::string text(const nlohmann::json* j);
std::string text(const nlohmann::json& j);

/// Whether the element exists and is a non-empty array.
bool array(const nlohmann::json& j);

/// `singleColumnBrowseResultsRenderer.tabs[0]....sectionListRenderer` of a
/// browse response, or nullptr.
const nlohmann::json* browse_sections(const nlohmann::json& v);

/// The continuation token of a response, wherever InnerTube put it:
/// a `continuations[0].next*ContinuationData` pair, a
/// `continuationItemRenderer` at the end of an item list, or a
/// `sectionListContinuation`. nullopt when the list has no next page.
std::optional<std::string> continuation(const nlohmann::json& v);

/// One track of a `musicResponsiveListItemRenderer` (search rows, shelves).
std::optional<Track> list_item(const nlohmann::json& j);

/// One track of a `playlistPanelVideoRenderer` (the /next queue), whether
/// wrapped in a `playlistPanelVideoWrapperRenderer` or not.
std::optional<Track> panel_item(const nlohmann::json& j);

/// All tracks of a `playlistPanelRenderer`-shaped queue, and its next-page token.
std::pair<std::vector<Track>, std::optional<std::string>> panel_page(
    const nlohmann::json& v);

/// Tracks and cards of a page's shelves (home, charts, moods, related...).
/// `sections`: a `sectionListRenderer` contents array (nullptr: empty).
std::vector<Card> shelf_cards(const nlohmann::json* sections);

/// Tracks of the first `musicShelfRenderer` a filtered search returns.
SearchPage search_page(const nlohmann::json& v);

/// An album page (`browse` of an MPREb_ id): title + tracks, paged.
Album album_page(const nlohmann::json& v, const std::string& browse_id);

/// The best audio stream of a /player response, by itag preference
/// (Opus 251 first, then AAC-LC 140, then HE-AAC 139 - as ytm-rs picks).
std::optional<Stream> pick_audio(const nlohmann::json& player_resp, bool aac_only);

}  // namespace parse
}  // namespace ytmcpp
