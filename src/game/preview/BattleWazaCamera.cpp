#include "BattleWazaCamera.h"

#include "BattleIdleCamera.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace cyberpunk::preview {
namespace {

constexpr float units = .1f;
constexpr float radiansToDegrees = 180.0f / std::numbers::pi_v<float>;
constexpr std::array<float, 8> fovWeights{
    .2f, .25f, .2f, .1f, .05f, .05f, .05f, .1f};
constexpr std::array<int, 8> fovInitialFlags{6, 4, 1, 1, 1, 2, 4, 1};

glm::vec3 polar(float yaw, float distance, float height) {
    return {std::sin(yaw) * distance * units, height * units,
            std::cos(yaw) * distance * units};
}

float sourceRandom(std::uint32_t& state) {
    return battleIdleRandom(state);
}

float sourceFov(float sourceSpan, float range, int flags, std::uint32_t& state) {
    const float low = std::clamp(
        2.0f * std::atan2(.5f * sourceSpan, range) * radiansToDegrees,
        15.0f, 85.0f);
    const float high = std::clamp(
        2.0f * std::atan2(2.0f * sourceSpan, range) * radiansToDegrees,
        15.0f, 85.0f);
    float lower = 0.0f, upper = 1.0f;
    bool first = false, second = false;
    if (flags & 1) { upper = .2f; first = true; }
    if (flags & 2) {
        if (!first) lower = .35f;
        upper = .6f;
        second = true;
    }
    if (flags & 4) {
        if (!second) lower = .75f;
        upper = 1.0f;
    }
    return low + (high - low) * (lower + (upper - lower) * sourceRandom(state));
}

int chooseFovPattern(std::uint32_t flags, std::uint32_t& state) {
    const float selection = sourceRandom(state);
    if (flags & 0x00001000u) return 6;
    if (flags & 0x00000800u) return 5;
    if (flags & 0x00000400u) return 4;
    float cumulative = 0.0f;
    for (int index = 0; index < static_cast<int>(fovWeights.size()); ++index) {
        cumulative += fovWeights[index];
        if (selection < cumulative) return index;
    }
    return static_cast<int>(fovWeights.size()) - 1;
}

} // namespace

BattleWazaCameraSequence battleWazaCameraVariant(
    BattleWazaCameraSequence source, int turn) {
    if (turn <= 1) return source;
    // The captured first-turn seed pins our retail reference. Later turns
    // advance the same LCG and select among the modes permitted by the WZX
    // flags, so repeated uses do not replay the one captured camera path.
    for (int index = 1; index < turn; ++index)
        for (int draw = 0; draw < 7; ++draw) sourceRandom(source.randomState);
    std::array<int, 4> options{};
    int count = 0;
    if (source.flags & 0x08u) options[count++] = 3;
    if (source.flags & 0x10u) options[count++] = 0;
    if (source.flags & 0x20u) options[count++] = 1;
    if (source.flags & 0x40u) options[count++] = 2;
    if (count > 0)
        source.motion = options[std::min(count - 1,
            static_cast<int>(sourceRandom(source.randomState) * count))];
    source.fovPattern = -1;
    return source;
}

BattleWazaCameraShot makeBattleWazaCameraShot(
    const BattleWazaCameraSequence& sequence, glm::vec3 root, float actorYaw,
    float sourceHeightMax, float sourceSpan, bool reverse) {
    BattleWazaCameraShot shot;
    shot.root = root;
    shot.motion = sequence.motion;
    shot.durationTicks = std::max(1, sequence.durationTicks);
    shot.fovTransitionTicks = sequence.fovTransitionTicks;
    const bool nearBand = (sequence.flags & 0x00200000u) != 0;
    const float rotationMin = .31415927f;
    const float rotationMax = nearBand ? .62831855f : 1.09955740f;
    const float distanceMin = sequence.flags & 0x00001000u ? 43.75f :
                              sequence.flags & 0x00000800u ? 30.625f : 20.0f;
    const float distanceMax = sequence.flags & 0x00001000u ? 52.5f :
                              sequence.flags & 0x00000800u ? 43.75f : 52.5f;
    auto random = sequence.randomState;
    const float distance = distanceMin +
        (distanceMax - distanceMin) * sourceRandom(random);
    const float height = 6.0f +
        (sourceHeightMax / units - 6.0f) * sourceRandom(random);
    auto angle = [&] {
        const float spread = rotationMin +
            (rotationMax - rotationMin) * sourceRandom(random);
        return actorYaw + (reverse ? -spread : spread);
    };
    shot.distance = distance;
    shot.height = height;
    shot.yawStart = angle();
    shot.yawEnd = shot.motion == 2 ? angle() : shot.yawStart;
    if (shot.yawStart > shot.yawEnd)
        std::swap(shot.yawStart, shot.yawEnd);
    shot.eyeStart = root + polar(shot.yawStart, distance, height);
    shot.eyeEnd = root + polar(shot.yawEnd, distance, height);
    const float fovRange = shot.motion == 2 ?
        std::hypot(distance, height) :
        std::sqrt(distance * distance + height * height +
                  (shot.yawStart - actorYaw) * (shot.yawStart - actorYaw));
    const int selectedPattern = chooseFovPattern(sequence.flags, random);
    shot.fovPattern = sequence.fovPattern >= 0 ? sequence.fovPattern : selectedPattern;
    shot.fovStart = sourceFov(sourceSpan / units, fovRange,
                              fovInitialFlags[shot.fovPattern], random);
    shot.fovEnd = shot.fovStart;
    if (shot.fovPattern == 1 && shot.fovTransitionTicks > 0) {
        sourceRandom(random); // Source pattern 1's duration choice.
        shot.fovEnd = sourceFov(sourceSpan / units, fovRange, 2, random);
    }
    return shot;
}

engine::camera::BattleCameraPose sampleBattleWazaCameraShot(
    const BattleWazaCameraShot& shot, int elapsedTicks, glm::vec3 focus,
    float aspectRatio) {
    const float progress = std::clamp(
        static_cast<float>(elapsedTicks) / shot.durationTicks, 0.0f, 1.0f);
    engine::camera::BattleCameraPose pose;
    if (shot.motion == 2) {
        pose.position = shot.root + polar(
            std::lerp(shot.yawStart, shot.yawEnd, progress),
            shot.distance, shot.height);
    } else {
        pose.position = glm::mix(shot.eyeStart, shot.eyeEnd, progress);
    }
    pose.aspectRatio = aspectRatio;
    pose.verticalFovDegrees = shot.fovTransitionTicks > 0 ?
        std::lerp(shot.fovStart, shot.fovEnd,
            std::clamp(static_cast<float>(elapsedTicks) /
                shot.fovTransitionTicks, 0.0f, 1.0f)) : shot.fovStart;
    pose.nearPlane = .01f;
    pose.farPlane = 3276.8f;
    return aimBattleIdlePose(pose, focus);
}

} // namespace cyberpunk::preview
