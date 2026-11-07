#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include "game/battle/MovePresentation.h"

namespace cyberpunk::battle {
// Body motion, copied silhouettes and the recovered attack sound share
// one elapsed-time window. Recovery happens behind the recipient camera.
// Sampling a fixed age lattice keeps trail density independent of render FPS.
struct TrailSample { float seconds = 0, forward = 0, alpha = 0; };
inline float quickAttackTravel(double actionSeconds, const MovePresentation& cue) {
    const double tick = actionSeconds * 60.0;
    if (tick <= cue.attackTick || tick >= cue.damageTick) return 0.0f;
    const double t = tick < cue.cameraCutTick() ?
        (tick-cue.attackTick)/(cue.cameraCutTick()-cue.attackTick) :
        (cue.damageTick-tick)/(cue.damageTick-cue.cameraCutTick());
    return static_cast<float>(1.6 * std::sin(t * 1.5707963267948966));
}
inline std::array<TrailSample, 4> quickAttackTrail(double actionSeconds, const MovePresentation& cue) {
    std::array<TrailSample, 4> result{};
    if (actionSeconds < cue.attackTick / 60.0 || actionSeconds >= cue.damageTick / 60.0) return result;
    for (int index = 0; index < 4; ++index) {
        const double age = (4 - index) / 30.0;
        const double time = actionSeconds - age;
        if (time < cue.attackTick / 60.0) continue;
        result[index] = {static_cast<float>(time), quickAttackTravel(time,cue),
                        .30f * (index + 1) / 4.0f};
    }
    return result;
}
// Legacy preview helpers; interactive battle always supplies its resolved action.
inline float quickAttackTravel(double seconds) {
    return quickAttackTravel(seconds,*findMovePresentation("quick-attack"));
}
inline std::array<TrailSample,4> quickAttackTrail(double seconds) {
    return quickAttackTrail(seconds,*findMovePresentation("quick-attack"));
}
} // namespace cyberpunk::battle
