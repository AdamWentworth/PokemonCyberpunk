#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace cyberpunk::battle {
// Host choreography; the accepted standalone package supplies only the impact.
// Sampling a fixed age lattice keeps trail density independent of render FPS.
struct TrailSample { float seconds = 0, forward = 0, alpha = 0; };
inline float quickAttackTravel(double actionSeconds) {
    const double t = (actionSeconds - 64.0 / 60.0) / (56.0 / 60.0);
    if (t <= 0.0 || t >= 1.0) return 0.0f;
    return static_cast<float>(1.6 * std::sin(t * 3.141592653589793));
}
inline std::array<TrailSample, 4> quickAttackTrail(double actionSeconds) {
    std::array<TrailSample, 4> result{};
    if (actionSeconds < 64.0 / 60.0 || actionSeconds >= 120.0 / 60.0) return result;
    for (int index = 0; index < 4; ++index) {
        const double age = (4 - index) / 30.0;
        const double time = actionSeconds - age;
        if (time < 64.0 / 60.0) continue;
        result[index] = {static_cast<float>(time), quickAttackTravel(time),
                        .30f * (index + 1) / 4.0f};
    }
    return result;
}
} // namespace cyberpunk::battle
