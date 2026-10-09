#pragma once

#include "engine/camera/BattleCamera.h"

#include <array>
#include <cstdint>
#include <optional>

namespace cyberpunk::battle::presentation {

// Colosseum advances two battle units per 30 Hz camera callback. Its 200-unit
// idle countdown therefore lasts 200/60 seconds, independent of render rate.
inline constexpr double battleCameraSourceTickSeconds = 1.0 / 60.0;
inline constexpr double battleIdleIntervalSeconds = 200.0 * battleCameraSourceTickSeconds;
constexpr double battleCameraSeconds(int sourceTicks) {
    return sourceTicks * battleCameraSourceTickSeconds;
}

struct BattleIdleCountdown {
    double elapsedSeconds = 0.0;
    void advance(double deltaSeconds);
    bool consumeInterval();
    void reset() { elapsedSeconds = 0.0; }
};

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
    struct FovKey {
        float startDegrees = 30.0f;
        float endDegrees = 30.0f;
        int startTick = 0;
        int endTick = 0;
    };
    std::array<FovKey, 2> fovKeys{};
    int fovKeyCount = 0;
    int fovPatternIndex = -1;
};

float battleIdleRandom(std::uint32_t& state);
int battleIdleRandomIndex(std::uint32_t& state, int count);
BattleIdleShot makeBattleIdleShot(glm::vec3 root, float actorYaw,
                                   float focusHeight, float sourceHeightMax,
                                   float subjectSpan, bool trainer,
                                   bool sourceFovKeys, bool reverse,
                                   int patternTicks, int motion,
                                   std::uint32_t& randomState);
engine::camera::BattleCameraPose sampleBattleIdleShot(
    const BattleIdleShot& shot, double elapsedSeconds, int subject,
    float aspectRatio, std::optional<glm::vec3> animatedPart = std::nullopt);
engine::camera::BattleCameraPose aimBattleIdlePose(
    engine::camera::BattleCameraPose pose, glm::vec3 focus);

} // namespace cyberpunk::battle::presentation
