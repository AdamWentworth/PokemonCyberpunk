#pragma once

#include "engine/camera/BattleCamera.h"

#include <cstdint>

namespace cyberpunk::preview {

// The move sequence supplies flags and a random-camera variant. The same
// Colosseum camera calculation is used for both attack and damage sequences.
struct BattleWazaCameraSequence {
    std::uint32_t flags = 0;
    std::uint32_t randomState = 0;
    int motion = 3;
    int fovPattern = -1;
    int durationTicks = 0;
    int fovTransitionTicks = 0;
};

struct BattleWazaCameraShot {
    glm::vec3 root{0.0f};
    glm::vec3 eyeStart{0.0f};
    glm::vec3 eyeEnd{0.0f};
    float yawStart = 0.0f;
    float yawEnd = 0.0f;
    float distance = 0.0f;
    float height = 0.0f;
    float fovStart = 30.0f;
    float fovEnd = 30.0f;
    int motion = 3;
    int durationTicks = 0;
    int fovTransitionTicks = 0;
    int fovPattern = -1;
};

BattleWazaCameraShot makeBattleWazaCameraShot(
    const BattleWazaCameraSequence& sequence, glm::vec3 root, float actorYaw,
    float sourceHeightMax, float sourceSpan, bool reverse);
BattleWazaCameraSequence battleWazaCameraVariant(
    BattleWazaCameraSequence source, int turn);
engine::camera::BattleCameraPose sampleBattleWazaCameraShot(
    const BattleWazaCameraShot& shot, int elapsedTicks, glm::vec3 focus,
    float aspectRatio);

} // namespace cyberpunk::preview
