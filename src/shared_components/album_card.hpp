#pragma once

#include "../model/audio_model.hpp"
#include <pixelzero/base.hpp>
#include <functional>

namespace aeri {

pixelzero::Widget build_album_card(const AlbumItem& item, std::function<void()> on_tap = {});

} // namespace aeri
