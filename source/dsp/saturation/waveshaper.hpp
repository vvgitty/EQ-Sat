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
        kTape, kTubeTransformer // indices kept 0/1 for session compatibility
    };

    /**
     * Stateful saturator. Tape uses magnetic hysteresis (one-sample memory); Tube->Transformer is
     * a static two-stage curve. Call reset() to clear the hysteresis state.
     */
    template <typename FloatType>
    class Shaper {
    public:
        void reset() noexcept {
            tape_state_ = FloatType(0);
            lp_state_ = FloatType(0);
        }

        // Processing rate in Hz (base, or 2x when oversampled) so the tape HF loss is the same cutoff.
        void setRate(const double fs) noexcept {
            const double safe = fs > 0.0 ? fs : 48000.0;
            lp_coeff_ = static_cast<FloatType>(1.0 - std::exp(-2.0 * 3.141592653589793 * kTapeLpfHz / safe));
        }

        FloatType process(const FloatType x, const FloatType drive_linear, const SatType type) noexcept {
            if (type == SatType::kTubeTransformer) {
                return tubeTransformer(x, drive_linear);
            }
            return tape(x, drive_linear);
        }

    private:
        FloatType tape_state_{};
        FloatType lp_state_{};
        FloatType lp_coeff_{0};
        static constexpr double kTapeLpfHz = 11000.0; // gentle tape high-frequency loss

        // Tape: biased tanh (even harmonics) with a feedback memory term (hysteresis). Normalized to
        // unit slope at the origin, DC removed. Feedback < 1 keeps the implicit loop stable.
        FloatType tape(const FloatType x, const FloatType drive) noexcept {
            // Warm, even-harmonic, strongly compressed with noticeable hysteresis memory.
            constexpr FloatType bias = static_cast<FloatType>(0.45);
            constexpr FloatType feedback = static_cast<FloatType>(0.50);
            const auto k = drive;
            const auto t = std::tanh(k * x + bias + feedback * tape_state_);
            tape_state_ = t;
            const auto dc = std::tanh(bias);
            const auto slope = k * (static_cast<FloatType>(1) - dc * dc);
            const auto y = (t - dc) / (slope > static_cast<FloatType>(1e-4) ? slope : static_cast<FloatType>(1));
            // Gentle one-pole high-frequency loss (tape "softness").
            if (lp_coeff_ > static_cast<FloatType>(0)) {
                lp_state_ += lp_coeff_ * (y - lp_state_);
                return lp_state_;
            }
            return y;
        }

        // Tube (asymmetric -> even harmonics) feeding a transformer (symmetric soft clip -> odd
        // harmonics). Deliberately cleaner/odd-dominant than Tape so the two voices are clearly distinct.
        static FloatType tubeTransformer(const FloatType x, const FloatType drive) noexcept {
            const auto gt = static_cast<FloatType>(0.75) * drive;
            const auto tt = std::tanh(gt * x);
            const auto tube = (tt + static_cast<FloatType>(0.12) * tt * tt) / gt; // low even content (odder)
            const auto kt = static_cast<FloatType>(0.85) * drive;
            const auto xf = std::tanh(kt * tube) / kt;
            return xf; // transformer: odd-harmonic dominant, brighter
        }
    };
}
