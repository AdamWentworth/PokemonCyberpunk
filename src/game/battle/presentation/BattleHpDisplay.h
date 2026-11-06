#pragma once
#include "game/battle/BattleHpTiming.h"
#include <algorithm>

namespace cyberpunk::battle::presentation {
struct HpDisplay {
    int from = 0, to = 0, startTick = -1, durationTicks = 0;

    void begin(int oldHp, int newHp, int maxHp, int tick) {
        from = oldHp;
        to = newHp;
        startTick = tick;
        durationTicks = battle::hpChangeTicks(oldHp, newHp, maxHp);
    }
    double sample(int actualHp, double seconds) const {
        if (startTick < 0 || durationTicks == 0 || actualHp != to) return actualHp;
        const double t = std::clamp((seconds * 60.0 - startTick) / durationTicks, 0.0, 1.0);
        return from + (to - from) * t;
    }
};
} // namespace cyberpunk::battle::presentation
