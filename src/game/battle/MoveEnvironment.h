#pragma once

#include "game/battle/MovePresentation.h"
#include <cmath>
#include <optional>

namespace cyberpunk::battle {
struct MoveEnvironmentPhase {
    int phase;
    double timeMs;
};

// One current action owns the arena request. Replacing that action replaces the
// request; no accumulated material mutation or independently ticking tail exists.
inline std::optional<MoveEnvironmentPhase> moveEnvironmentPhase(
    const MovePresentation* move, double actionTick, bool succeeded, bool enabled) {
    if (!enabled || !move || move->environmentStartTick <= 0 ||
        !std::isfinite(actionTick) || actionTick < move->environmentStartTick) return std::nullopt;
    const int phase = actionTick >= move->damageTick ? 1 : 0;
    if (phase == 1 && !succeeded) return std::nullopt;
    const int origin = phase == 0 ? move->environmentStartTick : move->damageTick;
    return MoveEnvironmentPhase{phase, (actionTick - origin) * (1000.0 / 60.0)};
}
}
