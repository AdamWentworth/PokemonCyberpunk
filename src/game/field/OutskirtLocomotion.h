#pragma once

#include "engine/render/AnimationBlend.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <string_view>

namespace cyberpunk::field {
using namespace engine;
// Forward-stick thresholds recovered from Colosseum's hero_move/people routines.
inline float outskirtMotionAmount(float stickMagnitude) {
    return 2.0f * std::clamp(stickMagnitude, 0.0f, 1.0f);
}
inline float outskirtDesiredSpeed(float amount, float walkSpeed, float runSpeed) {
    amount = std::clamp(amount, 0.0f, 2.0f);
    if (amount <= .4f) return amount / .4f * walkSpeed * .5f;
    if (amount <= 1.0f) return walkSpeed * (.5f + (amount - .4f) / .6f * .5f);
    return walkSpeed + (amount - 1.0f) * (runSpeed - walkSpeed);
}
inline float outskirtAnimationAmount(float actualSpeed, float requestedAmount,
                                     float walkSpeed, float runSpeed) {
    const float measured = actualSpeed <= walkSpeed ? actualSpeed / walkSpeed :
        1.0f + (actualSpeed - walkSpeed) / (runSpeed - walkSpeed);
    // The retail leader keeps a small walk pose when collision blocks motion.
    return std::clamp(measured < .2f ? std::min(requestedAmount, .2f) : measured, 0.0f, 2.0f);
}
struct OutskirtLocomotionClips {
    int idle = 1;
    int walk = 2;
    int run = 3;
};

inline std::optional<OutskirtLocomotionClips> outskirtLocomotionClips(
    std::span<const render::model_types::AnimationClip> animations) {
    constexpr std::array<std::string_view, 3> names{"Idle", "Walk", "Run"};
    std::array<int, 3> indices{-1, -1, -1};
    for (std::size_t index = 0; index < animations.size(); ++index) {
        auto name = std::ranges::find(names, std::string_view(animations[index].name));
        if (name == names.end()) continue;
        auto& role = indices[static_cast<std::size_t>(name - names.begin())];
        if (role >= 0) return std::nullopt;
        role = static_cast<int>(index);
    }
    if (std::ranges::all_of(indices, [](int index) { return index < 0; })) {
        // Recovered Colosseum Wes assets use their original indexed clips.
        indices = {1, 2, 3};
    }
    for (const int index : indices) {
        if (index < 0 || static_cast<std::size_t>(index) >= animations.size()) return std::nullopt;
        const auto duration = animations[index].durationSec;
        if (!std::isfinite(duration) || duration <= 0.0f) return std::nullopt;
    }
    return OutskirtLocomotionClips{indices[0], indices[1], indices[2]};
}

inline render::animation::PoseBlendRequest outskirtLocomotionPose(float amount,
        float cyclePhase, float idleDuration, float walkDuration, float runDuration, OutskirtLocomotionClips clips = {}) {
    render::animation::PoseBlendRequest pose;
    const float phase = cyclePhase - static_cast<int>(cyclePhase);
    if (amount <= 0.0f) {
        pose.baseClipIndex = clips.idle;
        pose.baseTimeSec = phase * idleDuration;
    } else if (amount < .4f) {
        pose.baseClipIndex = clips.idle;
        pose.baseTimeSec = phase * idleDuration;
        pose.targetClipIndex = clips.walk;
        pose.targetTimeSec = phase * walkDuration;
        pose.crossfadeWeight = amount / .4f;
    } else if (amount <= 1.0f) {
        pose.baseClipIndex = clips.walk;
        pose.baseTimeSec = phase * walkDuration;
    } else {
        pose.baseClipIndex = clips.walk;
        pose.baseTimeSec = phase * walkDuration;
        pose.targetClipIndex = clips.run;
        pose.targetTimeSec = phase * runDuration;
        pose.crossfadeWeight = std::min(amount - 1.0f, 1.0f);
    }
    return pose;
}
} // namespace cyberpunk::field
