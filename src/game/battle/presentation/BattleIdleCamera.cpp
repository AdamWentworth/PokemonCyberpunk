#include "game/battle/presentation/BattleIdleCamera.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace cyberpunk::battle::presentation {
namespace {

constexpr float units = .1f; // GameCube battle-grid unit to this scene's unit.
constexpr float radiansToDegrees = 180.0f / std::numbers::pi_v<float>;

glm::vec3 polar(float yaw, float distance, float height) {
    return {std::sin(yaw) * distance, height, std::cos(yaw) * distance};
}

float clampFov(float degrees) {
    return std::clamp(degrees, 15.0f, 85.0f);
}

struct FovStep {
    int mode;
    int durationMode;
    float threshold0;
    float threshold2;
    int initialFlags;
    int flags;
    int timingMode;
};

struct FovPattern {
    float weight;
    std::array<FovStep, 2> steps;
};

// The eight short-table patterns at GC6E01 Start.dol 0x80371F60. Idle
// Pokemon and trainers in motion modes 1..3 choose from this table; trainers
// also execute its two FOV-key instructions. Only thresholds 0 and 2 are
// read by these entries' duration modes (2, 5, and 13).
constexpr std::array<FovPattern, 8> fovPatterns{{
    {.2f,  {{{3, 13, .2f, .7f, 6, 1, 1}, {4, 5, .8f, .2f, 0, 2, 1}}}},
    {.25f, {{{3, 13, .3f, .4f, 4, 2, 2}, {0, 0, 0, 0, 0, 0, 0}}}},
    {.2f,  {{{1, 0, 0, 0, 1, 0, 0}, {4, 5, .8f, .2f, 0, 2, 1}}}},
    {.1f,  {{{4, 13, .1f, .2f, 1, 2, 2}, {0, 0, 0, 0, 0, 0, 0}}}},
    {.05f, {{{1, 0, 0, 0, 1, 0, 0}, {0, 0, 0, 0, 0, 0, 0}}}},
    {.05f, {{{1, 0, 0, 0, 2, 0, 0}, {0, 0, 0, 0, 0, 0, 0}}}},
    {.05f, {{{1, 0, 0, 0, 4, 0, 0}, {0, 0, 0, 0, 0, 0, 0}}}},
    {.1f,  {{{4, 2, 0, 0, 1, 2, 2}, {0, 0, 0, 0, 0, 0, 0}}}},
}};

float fovMix(int flags, std::uint32_t& randomState) {
    float lower = 0.0f;
    float upper = 1.0f;
    bool first = false;
    bool second = false;
    if (flags & 1) {
        upper = .2f;
        first = true;
    }
    if (flags & 2) {
        if (!first) lower = .35f;
        upper = .6f;
        second = true;
    }
    if (flags & 4) {
        if (!second) lower = .75f;
        upper = 1.0f;
    }
    return lower + (upper - lower) * battleIdleRandom(randomState);
}

float sourceFov(float span, float range, int flags, std::uint32_t& randomState) {
    const float low = clampFov(2.0f * std::atan2(.5f * span, range) * radiansToDegrees);
    const float high = clampFov(2.0f * std::atan2(2.0f * span, range) * radiansToDegrees);
    return low + (high - low) * fovMix(flags, randomState);
}

int sourceFovDuration(const FovStep& step, int span, std::uint32_t& randomState) {
    if (step.durationMode == 2) return std::min(span, 20);
    if (step.durationMode == 5)
        return battleIdleRandom(randomState) < step.threshold0
            ? std::min(span, 12) : std::min(span, 45);
    if (step.durationMode == 13) {
        const float random = battleIdleRandom(randomState);
        if (random < step.threshold0) return std::min(span, 12);
        if (random < step.threshold2) return std::min(span, 45);
    }
    return span;
}

} // namespace

void BattleIdleCountdown::advance(double deltaSeconds) {
    elapsedSeconds += std::max(0.0, deltaSeconds);
}

bool BattleIdleCountdown::consumeInterval() {
    if (elapsedSeconds + 1e-9 < battleIdleIntervalSeconds) return false;
    elapsedSeconds = std::max(0.0, elapsedSeconds - battleIdleIntervalSeconds);
    return true;
}

float battleIdleRandom(std::uint32_t& state) {
    state = state * 0x343FDu + 0x269EC3u;
    return static_cast<float>(state >> 16) / 65536.0f;
}

int battleIdleRandomIndex(std::uint32_t& state, int count) {
    const std::uint32_t low = static_cast<std::uint32_t>(battleIdleRandom(state) * 65536.0f);
    const std::uint32_t high = static_cast<std::uint32_t>(battleIdleRandom(state) * 65536.0f);
    return static_cast<int>(((high << 16) | low) % static_cast<std::uint32_t>(count));
}

BattleIdleShot makeBattleIdleShot(glm::vec3 root, float actorYaw,
                                   float focusHeight, float sourceHeightMax,
                                   float subjectSpan, bool trainer,
                                   bool sourceFovKeys, bool reverse,
                                   int patternTicks, int motion,
                                   std::uint32_t& randomState) {
    BattleIdleShot result;
    result.motion = motion;
    result.durationTicks = patternTicks << (trainer ? 1 : 0);
    result.root = root;
    result.focus = root + glm::vec3(0.0f, focusHeight, 0.0f);

    // Idle NULL-sequence uses paramsFlags=4 for Pokemon. A trainer with two
    // party members changes that to flags=1. These are the retail constants
    // at 0x8047E200..0x8047E2D8, read from the supplied GC6E01 save.
    const float rotationMin = trainer ? 0.0f : .62831855f;
    const float rotationMax = trainer ? .52370352f : .94247788f;
    const float distanceMin = 20.0f * units;
    const float distanceMax = (trainer ? 60.0f : 52.5f) * units;
    const float heightMin = 6.0f * units;
    const float heightMax = sourceHeightMax;
    float fovRange = distanceMin;
    float fovMidRange = distanceMin;

    if (motion == 0) {
        const bool alternate = battleIdleRandom(randomState) <= .7f;
        const float lower = alternate ? .3f : .5f;
        const float upper = alternate ? .65f : .75f;
        const float tier = battleIdleRandom(randomState);
        if (tier >= lower) {
            if (tier < upper) {
                result.durationTicks = std::max(result.durationTicks / 2,
                    battleIdleRandomIndex(randomState, result.durationTicks));
            } else {
                const int delay = std::min(result.durationTicks / 2,
                    battleIdleRandomIndex(randomState, result.durationTicks));
                result.durationTicks -= delay;
            }
        }
        float nearDistance = distanceMin +
            (distanceMax - distanceMin) * battleIdleRandom(randomState);
        float farDistance = distanceMin +
            (distanceMax - distanceMin) * battleIdleRandom(randomState);
        if ((alternate && nearDistance < farDistance) ||
            (!alternate && nearDistance > farDistance))
            std::swap(nearDistance, farDistance);
        const float height = heightMin +
            (heightMax - heightMin) * battleIdleRandom(randomState);
        const float yaw = reverse
            ? actorYaw - rotationMin -
                (rotationMax - rotationMin) * battleIdleRandom(randomState)
            : actorYaw + rotationMin + (rotationMax - rotationMin) * battleIdleRandom(randomState);
        result.eyeStart = root + polar(yaw, nearDistance, height);
        result.eyeEnd = root + polar(yaw, farDistance, height);
        fovRange = std::hypot(nearDistance, height);
        fovMidRange = std::hypot(.5f * (nearDistance + farDistance), height);
    } else if (motion == 1) {
        // The retail lateral track starts one unit to the owner's side and
        // translates out to 2.5..3.5 units while keeping its Z coordinate.
        const float offset = (25.0f + 10.0f * battleIdleRandom(randomState)) * units;
        const float height = (1.0f + 9.0f * battleIdleRandom(randomState)) * units;
        const float distance = (20.0f + 30.0f * battleIdleRandom(randomState)) * units;
        const float sign = reverse ? 1.0f : -1.0f;
        result.eyeStart = root + glm::vec3(sign * units * 10.0f, height, distance);
        result.eyeEnd = result.eyeStart + glm::vec3(sign * offset, 0.0f, 0.0f);
        fovRange = std::hypot(offset, height);
        fovMidRange = .5f * (fovRange + std::hypot(distance, fovRange));
    } else if (motion == 2) {
        const float distance = distanceMin +
            (distanceMax - distanceMin) * battleIdleRandom(randomState);
        const float height = heightMin +
            (heightMax - heightMin) * battleIdleRandom(randomState);
        auto angle = [&] {
            return reverse
                ? actorYaw - rotationMin -
                    (rotationMax - rotationMin) * battleIdleRandom(randomState)
                : actorYaw + rotationMin + (rotationMax - rotationMin) * battleIdleRandom(randomState);
        };
        result.yawStart = angle();
        result.yawEnd = angle();
        if (result.yawStart > result.yawEnd)
            std::swap(result.yawStart, result.yawEnd);
        result.orbitDistance = distance;
        result.eyeStart = root + polar(result.yawStart, distance, height);
        result.eyeEnd = root + polar(result.yawEnd, distance, height);
        fovRange = std::hypot(distance, height);
        // The live GC6E01 mode-2 params expose the same length in all three
        // slots, despite the candidate decompilation's second sqrt branch.
        fovMidRange = fovRange;
    } else {
        // Mode 3 deliberately moves to its own position: start and end are
        // identical. The head/part target can still move during this hold.
        const float distance = distanceMin +
            (distanceMax - distanceMin) * battleIdleRandom(randomState);
        const float height = heightMin +
            (heightMax - heightMin) * battleIdleRandom(randomState);
        const float yaw = reverse
            ? actorYaw - rotationMin -
                (rotationMax - rotationMin) * battleIdleRandom(randomState)
            : actorYaw + rotationMin + (rotationMax - rotationMin) * battleIdleRandom(randomState);
        result.eyeStart = result.eyeEnd = root + polar(yaw, distance, height);
        fovRange = std::hypot(distance, height);
        fovMidRange = fovRange;
    }

    // Mode 0 uses the direct middle FOV band and returns before the pattern
    // selector, including for trainers. The other idle modes choose from the
    // GC6E01 short table; trainer entries also execute two FOV instructions.
    if (motion == 0) {
        result.fovDegrees = result.fovEndDegrees =
            sourceFov(subjectSpan, fovRange, 2, randomState);
        return result;
    }
    const float selection = battleIdleRandom(randomState);
    float cumulative = 0.0f;
    for (int index = 0; index < static_cast<int>(fovPatterns.size()); ++index) {
        cumulative += fovPatterns[index].weight;
        if (selection < cumulative || index == static_cast<int>(fovPatterns.size()) - 1) {
            result.fovPatternIndex = index;
            break;
        }
    }
    const auto& pattern = fovPatterns[result.fovPatternIndex];
    result.fovDegrees = sourceFov(subjectSpan, fovRange,
                                  pattern.steps[0].initialFlags, randomState);
    result.fovEndDegrees = result.fovDegrees;
    if (trainer && sourceFovKeys) {
        // Wes's active count-4 idle entry uses [0, 42, 60, 70], shifted
        // once to battle time units. Willie's count-2 entry has no keys.
        constexpr std::array<int, 2> nextFrames{42, 60};
        int previousFrame = 0;
        float currentFov = result.fovDegrees;
        for (int index = 0; index < 2; ++index) {
            const auto& step = pattern.steps[index];
            auto& key = result.fovKeys[index];
            key.startDegrees = key.endDegrees = currentFov;
            key.startTick = previousFrame * 2;
            key.endTick = nextFrames[index] * 2;
            if ((step.mode == 3 || step.mode == 4) &&
                previousFrame != nextFrames[index]) {
                const int duration = sourceFovDuration(
                    step, nextFrames[index] - previousFrame, randomState);
                key.endDegrees = sourceFov(subjectSpan, fovMidRange,
                                            step.flags, randomState);
                if (step.timingMode == 2) {
                    key.startTick = (nextFrames[index] - duration) * 2;
                } else {
                    key.endTick = (previousFrame + duration) * 2;
                }
            }
            currentFov = key.endDegrees;
            previousFrame = nextFrames[index];
        }
        result.fovKeyCount = 2;
        result.fovEndDegrees = currentFov;
    }
    return result;
}

engine::camera::BattleCameraPose sampleBattleIdleShot(
    const BattleIdleShot& shot, double elapsedSeconds, int subject,
    float aspectRatio, std::optional<glm::vec3> animatedPart) {
    const float t = static_cast<float>(std::clamp(
        elapsedSeconds / battleCameraSeconds(std::max(1, shot.durationTicks)), 0.0, 1.0));
    glm::vec3 eye = glm::mix(shot.eyeStart, shot.eyeEnd, t);
    if (shot.motion == 2) {
        const float height = shot.eyeStart.y - shot.root.y;
        eye = shot.root + polar(glm::mix(shot.yawStart, shot.yawEnd, t),
                           shot.orbitDistance, height);
    }
    // Colosseum resolves an animated model part each callback. The replacement
    // models have no equivalent PKX part ID; a bounded idle sway keeps the
    // target live without claiming source-identical bone motion.
    const float phase = static_cast<float>(elapsedSeconds / battleCameraSourceTickSeconds) *
                        .075f + subject * .91f;
    const float sway = .008f * std::sin(phase);
    const glm::vec3 focus = animatedPart.value_or(
        shot.focus + glm::vec3(sway, .004f * std::sin(phase * 1.4f),
                               .006f * std::cos(phase)));
    engine::camera::BattleCameraPose pose;
    pose.position = eye;
    pose.aspectRatio = aspectRatio;
    pose.verticalFovDegrees = shot.fovDegrees;
    const double sourceTick = elapsedSeconds / battleCameraSourceTickSeconds + 2.0;
    for (int index = 0; index < shot.fovKeyCount; ++index) {
        const auto& key = shot.fovKeys[index];
        if (sourceTick <= key.startTick) {
            pose.verticalFovDegrees = key.startDegrees;
            break;
        }
        if (sourceTick <= key.endTick) {
            const float keyProgress = static_cast<float>((sourceTick - key.startTick) /
                std::max(1, key.endTick - key.startTick));
            pose.verticalFovDegrees = glm::mix(key.startDegrees, key.endDegrees, keyProgress);
            break;
        }
        pose.verticalFovDegrees = key.endDegrees;
    }
    pose.nearPlane = .01f;
    pose.farPlane = 3276.8f;
    return aimBattleIdlePose(pose, focus);
}

engine::camera::BattleCameraPose aimBattleIdlePose(
    engine::camera::BattleCameraPose pose, glm::vec3 focus) {
    const glm::vec3 forward = glm::normalize(focus - pose.position);
    const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    pose.lookTarget = focus;
    pose.forward = forward;
    pose.right = right;
    pose.up = glm::normalize(glm::cross(right, forward));
    pose.yawRadians = std::atan2(pose.position.x - focus.x,
                                 pose.position.z - focus.z);
    pose.pitchRadians = std::asin(-forward.y);
    pose.distance = glm::length(focus - pose.position);
    return pose;
}

} // namespace cyberpunk::battle::presentation
