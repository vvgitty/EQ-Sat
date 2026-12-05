// Copyright (C) 2026 - zsliu98
// This file is part of ZLSpectrumEqualizer
//
// ZLSpectrumEqualizer is free software: you can redistribute it and/or modify it under the terms of the GNU Affero General Public License Version 3 as published by the Free Software Foundation.
//
// ZLSpectrumEqualizer is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License along with ZLSpectrumEqualizer. If not, see <https://www.gnu.org/licenses/>.

#pragma once

#include <cmath>

namespace zldsp::saturation {
    enum class SatType {
        kSolidState, kTube
    };

    // Both curves are bounded and have unit slope at the origin after drive normalization.
    // The Tube term adds asymmetry without the high-level growth of an input polynomial.
    template <typename FloatType>
    inline FloatType shapeSample(const FloatType x, const FloatType drive_linear,
                                 const SatType type) noexcept {
        if (type == SatType::kTube) {
            const auto gain = static_cast<FloatType>(0.75) * drive_linear;
            const auto t = std::tanh(gain * x);
            return (t + static_cast<FloatType>(0.28) * t * t) / gain;
        }
        return std::tanh(drive_linear * x) / drive_linear;
    }
}
