// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "state_definitions.hpp"

namespace zlstate {
    inline constexpr std::array kWindowScalePresets{100, 125, 150, 200};

    inline juce::Point<int> getWindowPresetSize(const int percent) noexcept {
        return {juce::roundToInt(PWindowW::kDefaultV * static_cast<float>(percent) / 100.f),
                juce::roundToInt(PWindowH::kDefaultV * static_cast<float>(percent) / 100.f)};
    }
}