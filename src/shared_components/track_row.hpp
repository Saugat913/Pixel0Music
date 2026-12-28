#pragma once

#include "../model/audio_model.hpp"
#include <pixelzero/base.hpp>

#include <string>
#include <vector>

namespace aeri {

pixelzero::Widget build_track_row(const Track& track, bool show_divider = false);

// Spotify-style solid dark bottom sheets (shared across Home, Search, Library, Playlist & Now Playing)
void open_create_playlist_sheet(std::vector<Track> initial_tracks = {}, std::string heading = "Give your playlist a name");
void open_select_playlist_sheet(std::vector<Track> tracks, std::string move_from_playlist_id = "");
void open_track_options_sheet(const Track& track);
void open_spotify_create_sheet();

} // namespace aeri
