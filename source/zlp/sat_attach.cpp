// Copyright (C) 2026 - zsliu98
// This file is part of ZLSpectrumEqualizer
//
// ZLSpectrumEqualizer is free software: you can redistribute it and/or modify it under the terms of the GNU Affero General Public License Version 3 as published by the Free Software Foundation.
//
// ZLSpectrumEqualizer is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License along with ZLSpectrumEqualizer. If not, see <https://www.gnu.org/licenses/>.

#include "sat_attach.hpp"

namespace zlp {
    SatAttach::SatAttach(juce::AudioProcessor&,
                         juce::AudioProcessorValueTreeState& parameters,
                         Controller& controller, const size_t idx) :
        parameters_(parameters),
        controller_(controller),
        idx_(idx) {
        for (size_t i = 0; i < kIDs.size(); ++i) {
            const auto ID = kIDs[i] + std::to_string(idx_);
            parameters_.addParameterListener(ID, this);
            parameterChanged(ID, parameters.getRawParameterValue(ID)->load(std::memory_order::relaxed));
        }
    }

    SatAttach::~SatAttach() {
        for (size_t i = 0; i < kIDs.size(); ++i) {
            parameters_.removeParameterListener(kIDs[i] + std::to_string(idx_), this);
        }
    }

    void SatAttach::parameterChanged(const juce::String& parameter_ID, const float value) {
        if (parameter_ID.startsWith(PSatON::kID)) {
            controller_.setSatON(idx_, value > .5f);
        } else if (parameter_ID.startsWith(PSatDrive::kID)) {
            controller_.setSatDrive(idx_, value);
        } else if (parameter_ID.startsWith(PSatPreGain::kID)) {
            controller_.setSatPreGain(idx_, value);
        } else if (parameter_ID.startsWith(PSatMix::kID)) {
            controller_.setSatMix(idx_, value);
        } else if (parameter_ID.startsWith(PSatType::kID)) {
            controller_.setSatType(idx_, static_cast<zldsp::saturation::SatType>(std::round(value)));
        }
    }
}
