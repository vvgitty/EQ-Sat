// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "../dsp/filter/ideal_filter/shape_response.hpp"
#include "../dsp/filter/iir_filter/iir_filter.hpp"
#include "../dsp/saturation/waveshaper.hpp"
#include "../dsp/splitter/inplace_ms_splitter.hpp"

#include <algorithm>
#include <cmath>

namespace zlp {
    // Time-domain building blocks for the Live engine and for phase rotation in Spectral mode.
    template <size_t kSections>
    class LiveBand {
    public:
        void prepare(const double rate, const size_t block) {
            using namespace zldsp::filter;
            sample_rate_ = rate;
            for (auto* filter : {&primary_, &secondary_, &isolate_, &color_return_, &phase_, &dc_block_}) {
                filter->prepare(rate, 2, block);
            }
            dc_block_.forceUpdate({kHighPass, 1, 5.0, 0.0, 0.707});
            configured_ = false;
        }

        void reset() {
            for (auto* filter : {&primary_, &secondary_, &isolate_, &color_return_, &phase_, &dc_block_}) {
                filter->reset();
            }
        }

        void configure(zldsp::filter::FilterParameters base, const float shape, const double scale) {
            using namespace zldsp::filter;
            base.freq = std::min(base.freq, 0.49964 * sample_rate_);
            const auto [main, other] = supportsShape(base.filter_type) ? makeShapeSections(base, shape)
                : std::array{base, base};
            secondary_on_ = supportsShape(base.filter_type) && shape > 0.f;
            limit_color_ = isPass(base.filter_type);
            auto isolate = base;
            isolate.gain = 0.0;
            if (!limit_color_) {
                isolate.filter_type = kBandPass;
                isolate.order = std::max(size_t{2}, isolate.order);
            }
            const FilterParameters rotation{kAllPass, 2, base.freq, 0.0, base.q};
            auto configure_filter = [this](auto& filter, const FilterParameters& p, const double filter_scale) {
                filter.setScale(filter_scale);
                if (configured_) {
                    filter.updateParas(p);
                } else {
                    filter.forceUpdate(p);
                }
            };
            configure_filter(primary_, main, scale);
            configure_filter(secondary_, other, 1.0);
            configure_filter(isolate_, isolate, scale);
            configure_filter(color_return_, isolate, scale);
            configure_filter(phase_, rotation, 1.0);
            configured_ = true;
        }

        void filter(std::span<float*> channels, const size_t count) {
            primary_.process(channels, count);
            if (secondary_on_) {
                secondary_.process(channels, count);
            }
        }

        void rotate(std::span<float*> channels, const size_t count) { phase_.process(channels, count); }

        void color(std::span<float*> channels, const size_t count, const float drive,
                   const float mix, const zldsp::saturation::SatType type, const float pre) {
            isolate_.process(channels, count);
            // Compensate the loudness the shaper adds (pre-gain + clipping): scale the wet signal back
            // toward the dry level. Only reduces; never boosts.
            float energy_dry = 0.f, energy_wet = 0.f;
            for (auto* channel : channels) {
                for (size_t i = 0; i < count; ++i) {
                    const auto x = channel[i];
                    const auto wet = zldsp::saturation::shapeSample(x * pre, drive, type);
                    energy_dry += x * x;
                    energy_wet += wet * wet;
                }
            }
            const auto comp = energy_wet > 1e-20f
                ? std::clamp(std::sqrt(energy_dry / energy_wet), 0.05f, 1.f)
                : 1.f;
            for (auto* channel : channels) {
                for (size_t i = 0; i < count; ++i) {
                    const auto x = channel[i];
                    const auto wet = zldsp::saturation::shapeSample(x * pre, drive, type) * comp;
                    channel[i] = mix * (wet - x);
                }
            }
            if (limit_color_) {
                color_return_.process(channels, count);
            }
            dc_block_.process(channels, count);
        }

    private:
        zldsp::filter::TDF<float, kSections> primary_, secondary_, isolate_, color_return_, phase_, dc_block_;
        double sample_rate_{48000.0};
        bool configured_{false}, secondary_on_{false}, limit_color_{false};
    };
}