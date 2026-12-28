#pragma once

#include <pixelzero/base.hpp>

namespace aeri {

// Interactive Apple Music / Spotify-style Personalized Onboarding (Favorite Genres & Artists)
pixelzero::Widget build_onboarding_screen();

// Open onboarding taste tuner anytime from the Aeri avatar button
void open_taste_tuner_sheet();

} // namespace aeri
