#pragma once
#include "game/battle/presentation/BattleRulesView.h"
#include "game/battle/presentation/BattleAssets.h"
#include "game/battle/MovePresentation.h"
#include <functional>

namespace cyberpunk::battle::presentation {
// Inputs and callbacks are borrowed only while binding this frame's effect.
struct BattleMoveEffectScene {
    const BattleAssets& assets;
    const BattleRulesView& rules;
    const engine::camera::BattleCameraPose& camera;
    std::array<glm::vec3, 4> fallbackPositions;
    std::function<std::optional<glm::vec3>(int)> animatedPart;
    std::function<std::optional<engine::camera::BattleCameraPose>(int, glm::vec3)> effectCamera;
};
struct BattleMoveEffectBinding {
    glm::vec3 effectPosition{0};
    glm::vec3 audioPosition{0};
    float yaw = 0.0f;
    float scale = 1.0f;
};
glm::vec3 statCasterPosition(const BattleMoveEffectScene& scene, int slot);
BattleMoveEffectBinding bindMoveEffect(const BattleMoveEffectScene& scene,
                                       const battle::MovePresentation& move, int phase, int slot);
} // namespace cyberpunk::battle::presentation
