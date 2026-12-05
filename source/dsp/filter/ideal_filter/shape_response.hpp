// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ideal.hpp"

#include <algorithm>
#include <array>
#include <span>

namespace zldsp::filter {
    inline constexpr bool supportsShape(const FilterType type) noexcept {
        return type == kPeak || type == kLowShelf || type == kHighShelf || type == kTiltShelf || isPass(type);
    }

    inline std::array<FilterParameters, 2> makeShapeSections(FilterParameters base, const double amount) {
        auto other = base;
        if (isPass(base.filter_type)) {
            other.filter_type = kPeak;
            other.order = 2;
            other.gain = 6.0 * amount;
        } else if (base.filter_type == kPeak) {
            other.filter_type = kHighShelf;
            other.gain *= amount;
            base.gain *= 1.0 - amount;
        } else {
            other.filter_type = kPeak;
            other.order = std::max(size_t{2}, other.order);
            other.gain *= amount;
            base.gain *= 1.0 - amount;
        }
        return {base, other};
    }

    // The caller has already evaluated the base response into powers.
    // Use the same cascaded responses for Live, Spectral, the graph, and dynamic targets.
    template <typename Float, size_t kSections>
    void applyShape(const FilterParameters& base, const Float shape, Ideal<Float, kSections>& primary,
                    Ideal<Float, kSections>& secondary, std::span<Float> ws,
                    std::span<Float> powers, std::span<Float> scratch) {
        if (shape <= Float(0) || !supportsShape(base.filter_type)) {
            return;
        }
        const auto [main, other] = makeShapeSections(base, static_cast<double>(shape));
        if (!isPass(base.filter_type)) {
            primary.forceUpdate(main);
            primary.updateMagnitudeSquare(ws, powers);
            primary.forceUpdate(base);
        }
        secondary.forceUpdate(other);
        secondary.updateMagnitudeSquare(ws, scratch);
        for (size_t i = 0; i < ws.size(); ++i) {
            powers[i] *= scratch[i];
        }
    }
}