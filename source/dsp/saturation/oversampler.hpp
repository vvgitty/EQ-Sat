// Copyright (C) 2026 - zsliu98
// This file is part of ZLSpectrumEqualizer
//
// ZLSpectrumEqualizer is free software: you can redistribute it and/or modify it under the terms of the GNU Affero General Public License Version 3 as published by the Free Software Foundation.
//
// ZLSpectrumEqualizer is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License along with ZLSpectrumEqualizer. If not, see <https://www.gnu.org/licenses/>.

#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace zldsp::saturation {
    /**
     * Streaming 2x oversampler for the time-domain (Live) saturator. Upsamples by zero-stuffing +
     * half-band low-pass, runs the shaper at 2x, then low-passes + decimates back. It also exposes a
     * matched dry delay so the dry/wet difference stays phase-coherent.
     */
    class Oversampler2x {
    public:
        static constexpr std::size_t kTaps = 15;
        static constexpr std::size_t kLatency = (kTaps - 1) / 2; // matched dry delay, in base samples

        Oversampler2x() { reset(); }

        void reset() noexcept {
            up_.fill(0.f); up_pos_ = 0;
            down_.fill(0.f); down_pos_ = 0;
            dry_.fill(0.f); dry_pos_ = 0;
        }

        // Process count samples: shaped = shape(2x upsample -> shape -> downsample); dry_delayed = input
        // delayed by kLatency so that (shaped - dry_delayed) is an aligned saturation delta.
        template <typename Shape>
        void process(const float* in, float* shaped, float* dry_delayed, const std::size_t count,
                     Shape&& shape) noexcept {
            const auto& h = coefficients();
            for (std::size_t k = 0; k < count; ++k) {
                // matched dry delay (ring of length kLatency)
                dry_delayed[k] = dry_[dry_pos_];
                dry_[dry_pos_] = in[k];
                if (++dry_pos_ >= kLatency) { dry_pos_ = 0; }

                // 2x upsample: two samples per input, then run the shaper on each.
                const float u0 = fir(h, up_, up_pos_, 2.f * in[k]);
                const float u1 = fir(h, up_, up_pos_, 0.f);
                const float w0 = shape(u0);
                const float w1 = shape(u1);
                // 2x downsample: low-pass the shaped signal, keep one of each pair.
                const float d0 = fir(h, down_, down_pos_, w0);
                (void) fir(h, down_, down_pos_, w1);
                shaped[k] = d0;
            }
        }

    private:
        std::array<float, kTaps> up_{}, down_{};
        std::array<float, kLatency> dry_{};
        std::size_t up_pos_{0}, down_pos_{0}, dry_pos_{0};

        static float fir(const std::array<float, kTaps>& h, std::array<float, kTaps>& buf,
                         std::size_t& pos, const float x) noexcept {
            buf[pos] = x;
            float acc = 0.f;
            std::size_t idx = pos;
            for (std::size_t m = 0; m < kTaps; ++m) {
                acc += h[m] * buf[idx];
                idx = (idx == 0) ? kTaps - 1 : idx - 1;
            }
            pos = (pos + 1) % kTaps;
            return acc;
        }

        static const std::array<float, kTaps>& coefficients() noexcept {
            static const std::array<float, kTaps> c = [] {
                std::array<float, kTaps> h{};
                constexpr int M = static_cast<int>((kTaps - 1) / 2);
                constexpr double fc = 0.25; // cut at base Nyquist (0.25 of the 2x rate)
                double sum = 0.0;
                for (int n = 0; n < static_cast<int>(kTaps); ++n) {
                    const double t = n - M;
                    const double sinc = t == 0.0 ? 1.0 : std::sin(2.0 * 3.141592653589793 * fc * t)
                        / (2.0 * 3.141592653589793 * fc * t);
                    const double w = 0.42 - 0.5 * std::cos(2.0 * 3.141592653589793 * n / (kTaps - 1))
                        + 0.08 * std::cos(4.0 * 3.141592653589793 * n / (kTaps - 1)); // Blackman
                    h[static_cast<std::size_t>(n)] = static_cast<float>(2.0 * fc * sinc * w);
                    sum += h[static_cast<std::size_t>(n)];
                }
                for (auto& v : h) { v = static_cast<float>(v / sum); }
                return h;
            }();
            return c;
        }
    };
}
