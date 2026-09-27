#pragma once

#include "engine/camera/BattleCamera.h"

#include <cstdint>
#include <optional>

namespace cyberpunk::preview {

// Game-specific adaptation of Colosseum's random command-menu camera. The
// trajectories and timing follow wazaSequenceCamera.c; the focus size is
// supplied by this game's cast because replacement models have other bounds.
struct BattleIdleShot {
    int motion = 3;
    int durationTicks = 0;
    glm::vec3 root{0.0f};
    glm::vec3 eyeStart{0.0f};
    glm::vec3 eyeEnd{0.0f};
    glm::vec3 focus{0.0f};
    float yawStart = 0.0f;
    float yawEnd = 0.0f;
    float orbitDistance = 0.0f;
    float fovDegrees = 30.0f;
    float fovEndDegrees = 30.0f;
    int fovRampStartTick = 0;
    int fovRampEndTick = 0;
};

float battleIdleRandom(std::uint32_t& state);
BattleIdleShot makeBattleIdleShot(glm::vec3 root, float actorYaw,
                                   float focusHeight, float subjectSpan,
                                   bool trainer, bool wesPattern,
                                   bool reverse, int patternTicks, int motion,
                                   std::uint32_t& randomState);
engine::camera::BattleCameraPose sampleBattleIdleShot(
    const BattleIdleShot& shot, int elapsedTicks, int subject,
    float aspectRatio, std::optional<glm::vec3> animatedPart = std::nullopt);
engine::camera::BattleCameraPose aimBattleIdlePose(
    engine::camera::BattleCameraPose pose, glm::vec3 focus);

} // namespace cyberpunk::preview
