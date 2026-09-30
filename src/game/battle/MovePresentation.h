#pragma once

#include "BiteTimeline.h"
#include "ConfusionTimeline.h"

#include <array>
#include <string_view>

namespace cyberpunk::battle {

enum class AttackMotion { Physical, Special };

// Shared by rules, animation, audio and VFX. Actor/target bindings come from
// the current action; model-specific clips belong to the battle cast.
struct MovePresentation {
    std::string_view id;
    std::string_view name;
    AttackMotion motion;
    int animationTick;
    int attackTick;
    int damageTick;
    int recoilTick;
    int completionTick;
    float recoilRate;
    bool unscaledRecoilRoot;
    std::array<const char*, 2> packages;
};

inline constexpr std::array movePresentations{
    MovePresentation{"bite", "Bite", AttackMotion::Physical,
        bite::attackAnimationTick, bite::attackVfxTick, bite::damageVfxTick,
        bite::recoilTick, bite::completionTick, 1.0f, false,
        {"attack.vfx.json", "damage.vfx.json"}},
    MovePresentation{"confusion", "Confusion", AttackMotion::Special,
        confusion::attackAnimationTick, confusion::attackVfxTick, confusion::damageVfxTick,
        confusion::recoilTick, confusion::completionTick, confusion::recoilPlaybackRate, true,
        {"attack-3d.vfx.json", "damage.vfx.json"}},
};

inline const MovePresentation* findMovePresentation(std::string_view idOrName) {
    for (const auto& move : movePresentations)
        if (move.id == idOrName || move.name == idOrName) return &move;
    return nullptr;
}

} // namespace cyberpunk::battle
