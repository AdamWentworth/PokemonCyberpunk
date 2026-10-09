#pragma once

#include "engine/camera/BattleCamera.h"

#include <array>
#include <cstdint>
#include <optional>

namespace cyberpunk::battle::presentation {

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

// Persistent retail selector state. Rendering and pose sampling must not draw.
struct BattleWazaCameraRandom {
    std::uint32_t state = 64;
    int previousMotion = -1;
    std::uint64_t drawCount = 0;

    void reset(std::uint32_t seed);
    float nextFloat();
    int nextIndex(int count);
    int selectMotion(std::uint32_t flags, std::uint16_t modelId = 0);
};

// Target offset changes on explicit retarget events; sampling has no side effects.
struct BattleWazaTargetFollow {
    glm::vec3 current{0.0f};
    glm::vec3 start{0.0f};
    glm::vec3 end{0.0f};
    double elapsedSeconds = 0.0;
    double durationSeconds = 0.0;

    void reset(glm::vec3 initial);
    void retarget(glm::vec3 target, double durationSeconds = 0.2);
    void advance(double deltaSeconds);
    glm::vec3 sample(double extraSeconds = 0.0) const;
};

struct BattleWazaNativeTemplate {
    int index = 0;
    int count = 0;
    std::array<int, 3> markers{};
    int movementFrames = 0;
};

struct BattleWazaNativeCameraParams {
    float sizeEstimate = 0.0f;
    float verticalSize = 0.0f;
    float minYaw = 0.0f;
    float maxYaw = 0.0f;
    float baseYaw = 0.0f;
    float minHeight = 0.0f;
    float maxHeight = 0.0f;
    float minDistance = 0.0f;
    float maxDistance = 0.0f;
};

struct BattleWazaNativeCameraInput {
    std::optional<std::uint32_t> sequenceFlags;
    std::uint16_t modelId = 0;
    std::uint8_t ownerByte75 = 1;
    std::int8_t ownerSignedByte76 = 0;
    float modelPositionZ = 0.0f;
    int trainerPokemonCount = 0;
    int classifier = 0;
    float modelYaw = 0.0f;
    float boundMinY = 0.0f;
    float boundMaxY = 0.0f;
    glm::vec3 boundExtent{0.0f};
    // Recorded phases may supply native post-bounds parameters directly.
    std::optional<BattleWazaNativeCameraParams> sourceParams;
    BattleWazaNativeTemplate cameraTemplate;
    glm::vec3 origin{0.0f};
    float sourceUnitsToWorld = 0.1f;
    double sourceFramesPerSecond = 60.0;
};

struct BattleWazaNativeFovKey {
    float start = 30.0f;
    float end = 30.0f;
    int startFrame = 0;
    int endFrame = 0;
};

struct BattleWazaNativeCameraShot {
    glm::vec3 origin{0.0f};
    float sourceUnitsToWorld = 0.1f;
    double sourceFramesPerSecond = 60.0;
    int motion = 3;
    int durationFrames = 0;
    float startRadius = 0.0f;
    float endRadius = 0.0f;
    float height = 0.0f;
    float startYaw = 0.0f;
    float endYaw = 0.0f;
    float startXOffset = 0.0f;
    float endXOffset = 0.0f;
    glm::vec3 eyeStartSource{0.0f};
    glm::vec3 eyeEndSource{0.0f};
    std::array<float, 3> fovDistances{};
    float initialFov = 30.0f;
    int initialTimerFrame = 0;
    std::array<BattleWazaNativeFovKey, 2> fovKeys{};
    int fovPattern = -1;
    bool longFovTable = false;
};

BattleWazaNativeCameraShot makeBattleWazaNativeCameraShot(
    const BattleWazaNativeCameraInput& input, BattleWazaCameraRandom& random);
// Bypasses selector only; used when a recorded native phase supplies its mode.
BattleWazaNativeCameraShot makeBattleWazaNativeCameraShotForMotion(
    const BattleWazaNativeCameraInput& input, int motion,
    BattleWazaCameraRandom& random);
engine::camera::BattleCameraPose sampleBattleWazaNativeCameraShot(
    const BattleWazaNativeCameraShot& shot, double elapsedSeconds,
    glm::vec3 focus, float aspectRatio);
engine::camera::BattleCameraPose sampleBattleWazaNativeCameraShot(
    const BattleWazaNativeCameraShot& shot, double eyeElapsedSeconds,
    double fovElapsedSeconds, glm::vec3 focus, float aspectRatio);

BattleWazaCameraShot makeBattleWazaCameraShot(
    const BattleWazaCameraSequence& sequence, glm::vec3 root, float actorYaw,
    float sourceHeightMax, float sourceSpan, bool reverse);
BattleWazaCameraSequence battleWazaCameraVariant(
    BattleWazaCameraSequence source, int turn);
engine::camera::BattleCameraPose sampleBattleWazaCameraShot(
    const BattleWazaCameraShot& shot, int elapsedTicks, glm::vec3 focus,
    float aspectRatio);

} // namespace cyberpunk::battle::presentation
