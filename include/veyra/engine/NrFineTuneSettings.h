#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace veyra::engine {

inline constexpr std::size_t kNrFineTuneConstantOffset = 42;
inline constexpr std::size_t kNrFineTuneConstantCount = 14;
inline constexpr std::size_t kNrResidualConstantCount = kNrFineTuneConstantOffset + kNrFineTuneConstantCount;

struct NrFineTuneSettings {
    bool enabled = false;
    float maxBrighten = 0, maxDarken = 0; // Stops, zero disables that limit.
    float hue = 1, maxChroma = 0; // Chroma excursion in units of diffuse white.
    float shadows = 1, midtones = 1, highlights = 1;
    float tone = 1, texture = 1, clarity = 1;
    float radius = 2; // Broad sampling radius is twice this value in NR working pixels.
    float darkHalo = 0, brightHalo = 0;

    bool operator==(const NrFineTuneSettings&) const = default;

    bool valid() const {
        const auto inRange = [](float value, float lower, float upper) {
            return std::isfinite(value) && value >= lower && value <= upper;
        };
        for (float value : {maxBrighten, maxDarken, hue, shadows, midtones, highlights,
                            tone, texture, clarity})
            if (!inRange(value, 0, 4)) return false;
        return inRange(maxChroma, 0, 2) && inRange(radius, 1, 4) &&
               inRange(darkHalo, 0, 1) && inRange(brightHalo, 0, 1);
    }

    bool active() const {
        return enabled && (maxBrighten != 0 || maxDarken != 0 || hue != 1 || maxChroma != 0 ||
                           shadows != 1 || midtones != 1 || highlights != 1 || tone != 1 ||
                           texture != 1 || clarity != 1 || darkHalo != 0 || brightHalo != 0);
    }

    std::array<float, kNrFineTuneConstantCount> constants() const {
        return {active() ? 1.f : 0.f, maxBrighten, maxDarken, hue, maxChroma, shadows, midtones,
                highlights, tone, texture, clarity, radius, darkHalo, brightHalo};
    }
};

} // namespace veyra::engine
