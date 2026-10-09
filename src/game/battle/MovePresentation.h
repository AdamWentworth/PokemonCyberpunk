#pragma once

#include "game/battle/BiteTimeline.h"
#include "game/battle/ConfusionTimeline.h"

#include <array>
#include <string_view>

namespace cyberpunk::battle {

enum class AttackMotion { Physical, Special };
enum class MoveBehavior { Damage, Heal, AllyBoost, SideBarrier, Spread, LowerAttack, LowerDefense };

constexpr bool lowersOpponentStat(MoveBehavior behavior) {
    return behavior == MoveBehavior::LowerAttack || behavior == MoveBehavior::LowerDefense;
}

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
    MoveBehavior behavior = MoveBehavior::Damage;
    // Recovery applies at the visible recovery particles, after the opening.
    int healTick = 0;
    // Lunges cut to the recipient before the attacker begins recovering.
    // Zero retains the normal impact cut; this belongs to the move, not a cast slot.
    int targetCameraTick = 0;
    float attackPlaybackRate = 1.0f;
    // Independently activated environment track; zero means no authored cue.
    int environmentStartTick = 0;

    constexpr int cameraCutTick() const {
        return targetCameraTick > 0 ? targetCameraTick : damageTick;
    }
};

inline constexpr std::array movePresentations{
    MovePresentation{"bite", "Bite", AttackMotion::Physical,
        bite::attackAnimationTick, bite::attackVfxTick, bite::damageVfxTick,
        bite::recoilTick, bite::completionTick, 1.0f, false,
        {"attack.vfx.json", "damage.vfx.json"}, MoveBehavior::Damage,
        0, 0, 1.0f, bite::attackerCameraTick},
    MovePresentation{"confusion", "Confusion", AttackMotion::Special,
        confusion::attackAnimationTick, confusion::attackVfxTick, confusion::damageVfxTick,
        confusion::recoilTick, confusion::completionTick, confusion::recoilPlaybackRate, true,
        {"attack-3d.vfx.json", "damage.vfx.json"}},
    // Standalone package durations are retained. Phase offsets below are game
    // choreography on the 60 Hz simulation clock, not retail timing claims.
    // Recovery spark stream starts at 1884 ms / 3317 ms in the respective
    // recipient packages. Round up to the next 60 Hz simulation boundary.
    MovePresentation{"moonlight", "Moonlight", AttackMotion::Special,
        32, 64, 64, 64, 403, 1.0f, false,
        {nullptr, "special.vfx.json"}, MoveBehavior::Heal, 178},
    MovePresentation{"helping-hand", "Helping Hand", AttackMotion::Special,
        32, 64, 205, 205, 387, 1.0f, false,
        {"attack.vfx.json", "special.vfx.json"}, MoveBehavior::AllyBoost},
    MovePresentation{"quick-attack", "Quick Attack", AttackMotion::Physical,
        32, 64, 196, 196, 245, 1.0f, false,
        {"attack.vfx.json", "damage.vfx.json"}, MoveBehavior::Damage, 0, 176, .75f},
    // Tackle supplies only the target hit; 130 ticks retain its 2,155 ms audio tail.
    MovePresentation{"tackle", "Tackle", AttackMotion::Physical,
        32, 32, 96, 96, 226, 1.0f, false,
        {nullptr, "damage.vfx.json"}},
    MovePresentation{"growl", "Growl", AttackMotion::Special,
        32, 64, 134, 134, 224, 1.0f, false,
        {"attack.vfx.json", nullptr}, MoveBehavior::LowerAttack},
    MovePresentation{"tail-whip", "Tail Whip", AttackMotion::Special,
        32, 64, 154, 154, 244, 1.0f, false,
        {"attack.vfx.json", nullptr}, MoveBehavior::LowerDefense},
    MovePresentation{"reflect", "Reflect", AttackMotion::Special,
        32, 64, 64, 64, 286, 1.0f, false,
        {nullptr, "special.vfx.json"}, MoveBehavior::SideBarrier},
    MovePresentation{"morning-sun", "Morning Sun", AttackMotion::Special,
        32, 64, 64, 64, 386, 1.0f, false,
        {nullptr, "special.vfx.json"}, MoveBehavior::Heal, 264},
    MovePresentation{"swift", "Swift", AttackMotion::Special,
        32, 64, 223, 223, 364, 1.0f, false,
        {"attack.vfx.json", "damage.vfx.json"}, MoveBehavior::Spread},
};

inline const MovePresentation* findMovePresentation(std::string_view idOrName) {
    for (const auto& move : movePresentations)
        if (move.id == idOrName || move.name == idOrName) return &move;
    return nullptr;
}

} // namespace cyberpunk::battle
