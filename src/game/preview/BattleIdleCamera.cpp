#include "BattleIdleCamera.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace cyberpunk::preview {
namespace {

constexpr float units = .1f; // GameCube battle-grid unit to this scene's unit.
constexpr float radiansToDegrees = 180.0f / std::numbers::pi_v<float>;

glm::vec3 polar(float yaw, float distance, float height) {
    return {std::sin(yaw) * distance, height, std::cos(yaw) * distance};
}

float clampFov(float degrees) {
    return std::clamp(degrees, 15.0f, 85.0f);
}

} // namespace

float battleIdleRandom(std::uint32_t& state) {
    state = state * 1664525u + 1013904223u;
    return static_cast<float>(static_cast<double>(state) / 4294967296.0);
}

BattleIdleShot makeBattleIdleShot(glm::vec3 root, float actorYaw,
                                   float focusHeight, float subjectSpan,
                                   bool trainer, bool wesPattern,
                                   bool reverse, int patternTicks, int motion,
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
    const float heightMax = 9.0f * units;
    float fovRange = distanceMin;

    if (motion == 0) {
        const bool alternate = battleIdleRandom(randomState) <= .7f;
        const float lower = alternate ? .3f : .5f;
        const float upper = alternate ? .65f : .75f;
        if (battleIdleRandom(randomState) >= lower) {
            if (battleIdleRandom(randomState) < upper) {
                result.durationTicks = std::max(result.durationTicks / 2,
                    static_cast<int>(battleIdleRandom(randomState) * result.durationTicks));
            } else {
                const int delay = std::min(result.durationTicks / 2,
                    static_cast<int>(battleIdleRandom(randomState) * result.durationTicks));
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
            ? actorYaw - rotationMin - (rotationMax - rotationMin) * battleIdleRandom(randomState)
            : actorYaw + rotationMin + (rotationMax - rotationMin) * battleIdleRandom(randomState);
        result.eyeStart = root + polar(yaw, nearDistance, height);
        result.eyeEnd = root + polar(yaw, farDistance, height);
        fovRange = std::hypot(nearDistance, height);
    } else if (motion == 1) {
        // The retail lateral track starts one unit to the owner's side and
        // translates out to 2.5..3.5 units while keeping its Z coordinate.
        const float offset = (25.0f + 10.0f * battleIdleRandom(randomState)) * units;
        const float height = (1.0f + 9.0f * battleIdleRandom(randomState)) * units;
        const float distance = (20.0f + 30.0f * battleIdleRandom(randomState)) * units;
        const float sign = reverse ? 1.0f : -1.0f;
        result.eyeStart = root + glm::vec3(sign * units * 10.0f, height, distance);
        result.eyeEnd = root + glm::vec3(sign * offset, height, distance);
        fovRange = std::hypot(offset, height);
    } else if (motion == 2) {
        const float distance = distanceMin +
            (distanceMax - distanceMin) * battleIdleRandom(randomState);
        const float height = heightMin +
            (heightMax - heightMin) * battleIdleRandom(randomState);
        auto angle = [&] {
            return reverse
                ? actorYaw - rotationMax + (rotationMax - rotationMin) * battleIdleRandom(randomState)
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
    } else {
        // Mode 3 deliberately moves to its own position: start and end are
        // identical. The head/part target can still move during this hold.
        const float distance = distanceMin +
            (distanceMax - distanceMin) * battleIdleRandom(randomState);
        const float height = heightMin +
            (heightMax - heightMin) * battleIdleRandom(randomState);
        const float yaw = reverse
            ? (actorYaw - rotationMin) * (battleIdleRandom(randomState) - 1.0f)
            : actorYaw + rotationMin + (rotationMax - rotationMin) * battleIdleRandom(randomState);
        result.eyeStart = result.eyeEnd = root + polar(yaw, distance, height);
        fovRange = std::sqrt(distance * distance + height * height + yaw * yaw * units * units);
    }

    // Source computes FOV from model bounds and shot range, then clamps it to
    // 15..85 degrees. Our Scarlet/Violet replacements do not share those
    // bounds, so their scene-authored focus heights supply the subject span.
    const float span = subjectSpan;
    const float low = clampFov(2.0f * std::atan2(.5f * span, fovRange) * radiansToDegrees);
    const float high = clampFov(2.0f * std::atan2(2.0f * span, fovRange) * radiansToDegrees);
    const float mix = motion == 3 ? .75f + .25f * battleIdleRandom(randomState)
                                  : .35f + .25f * battleIdleRandom(randomState);
    result.fovDegrees = low + (high - low) * mix;
    result.fovEndDegrees = result.fovDegrees;
    if (wesPattern && motion != 0) {
        // Wes's active PKX entry has times [0, 42, 60, 70]. The live
        // mode-2 trace read FOV keys [44,84] and [84,120] after trainer
        // doubling. The first rendered callback has already advanced 2 ticks.
        result.fovRampStartTick = 42;
        result.fovRampEndTick = 82;
        result.fovDegrees = low + (high - low) * (.05f * mix);
        result.fovEndDegrees = low + (high - low) * mix;
    }
    return result;
}

engine::camera::BattleCameraPose sampleBattleIdleShot(
    const BattleIdleShot& shot, int elapsedTicks, int subject,
    float aspectRatio, std::optional<glm::vec3> animatedPart) {
    const float t = std::clamp(static_cast<float>(elapsedTicks) /
                              std::max(1, shot.durationTicks), 0.0f, 1.0f);
    glm::vec3 eye = glm::mix(shot.eyeStart, shot.eyeEnd, t);
    if (shot.motion == 2) {
        const float height = shot.eyeStart.y - shot.root.y;
        eye = shot.root + polar(glm::mix(shot.yawStart, shot.yawEnd, t),
                           shot.orbitDistance, height);
    }
    // Colosseum resolves an animated model part each callback. The replacement
    // models have no equivalent PKX part ID; a bounded idle sway keeps the
    // target live without claiming source-identical bone motion.
    const float phase = elapsedTicks * .075f + subject * .91f;
    const float sway = .008f * std::sin(phase);
    const glm::vec3 focus = animatedPart.value_or(
        shot.focus + glm::vec3(sway, .004f * std::sin(phase * 1.4f),
                               .006f * std::cos(phase)));
    engine::camera::BattleCameraPose pose;
    pose.position = eye;
    pose.aspectRatio = aspectRatio;
    const float fovT = shot.fovRampEndTick > shot.fovRampStartTick
        ? std::clamp(static_cast<float>(elapsedTicks - shot.fovRampStartTick) /
                     (shot.fovRampEndTick - shot.fovRampStartTick), 0.0f, 1.0f)
        : 0.0f;
    pose.verticalFovDegrees = glm::mix(shot.fovDegrees, shot.fovEndDegrees, fovT);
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

} // namespace cyberpunk::preview
