#pragma once

#include "game/battle/BiteTimeline.h"
#include "game/battle/ConfusionTimeline.h"

#include <array>
#include <string_view>

namespace cyberpunk::battle {

enum class AttackMotion { Physical, Special, Idle };
enum class DamageFailure { None, Miss, Immune };
enum class SupportFailure { None, FullHp, NoAlly, BarrierActive, StatAtMinimum, Miss };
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
    // Source caller opens the recipient sequence before its first visual entry.
    int recipientStartTick = 0;
    float attackPlaybackRate = 1.0f;
    // Independently activated environment track; zero means no authored cue.
    int environmentStartTick = 0;

    // Nonzero for an action resolved from prepared owner sequence markers.
    int sequenceStartTick = 0;
    int animationEndTick = 0;
    bool waitForEffectCompletion = false;
    int resultTick = 0;
    SupportFailure failure = SupportFailure::None;
    DamageFailure damageFailure = DamageFailure::None;

    constexpr bool playsSuccessSequence() const {
        return failure==SupportFailure::None && damageFailure==DamageFailure::None;
    }

    constexpr int cameraCutTick() const {
        return targetCameraTick > 0 ? targetCameraTick : recipientStartTick > 0 ? recipientStartTick : damageTick;
    }
};

inline constexpr std::array movePresentations{
    MovePresentation{
        .id = "bite",
        .name = "Bite",
        .motion = AttackMotion::Physical,
        .animationTick = bite::attackAnimationTick,
        .attackTick = bite::attackVfxTick,
        .damageTick = bite::damageVfxTick,
        .recoilTick = bite::recoilTick,
        .completionTick = bite::completionTick,
        .recoilRate = 1.0f,
        .unscaledRecoilRoot = false,
        .packages = {"attack.vfx.json", "damage.vfx.json"},
        .behavior = MoveBehavior::Damage,
        .healTick = 0,
        .targetCameraTick = 0,
        .attackPlaybackRate = 1.0f,
        .environmentStartTick = bite::attackerCameraTick,
    },
    MovePresentation{
        .id = "confusion",
        .name = "Confusion",
        .motion = AttackMotion::Special,
        .animationTick = confusion::attackAnimationTick,
        .attackTick = confusion::attackVfxTick,
        .damageTick = confusion::damageVfxTick,
        .recoilTick = confusion::recoilTick,
        .completionTick = confusion::completionTick,
        .recoilRate = confusion::recoilPlaybackRate,
        .unscaledRecoilRoot = true,
        .packages = {"attack-3d.vfx.json", "damage.vfx.json"},
    },
    // These base clocks support isolated legacy previews/tests. Normal battles
    // require prepared sequence programs and replace every phase/event time.
    // Recovery spark stream starts at 1884 ms / 3317 ms in the respective
    // recipient packages. Round up to the next 60 Hz simulation boundary.
    MovePresentation{
        .id = "moonlight",
        .name = "Moonlight",
        .motion = AttackMotion::Special,
        .animationTick = 32,
        .attackTick = 64,
        .damageTick = 64,
        .recoilTick = 64,
        .completionTick = 403,
        .recoilRate = 1.0f,
        .unscaledRecoilRoot = false,
        .packages = {nullptr, "special.vfx.json"},
        .behavior = MoveBehavior::Heal,
        .healTick = 178,
    },
    MovePresentation{
        .id = "helping-hand",
        .name = "Helping Hand",
        .motion = AttackMotion::Special,
        .animationTick = 32,
        .attackTick = 64,
        .damageTick = 205,
        .recoilTick = 205,
        .completionTick = 387,
        .recoilRate = 1.0f,
        .unscaledRecoilRoot = false,
        .packages = {"attack.vfx.json", "special.vfx.json"},
        .behavior = MoveBehavior::AllyBoost,
    },
    MovePresentation{
        .id = "quick-attack",
        .name = "Quick Attack",
        .motion = AttackMotion::Physical,
        .animationTick = 32,
        .attackTick = 64,
        .damageTick = 196,
        .recoilTick = 196,
        .completionTick = 245,
        .recoilRate = 1.0f,
        .unscaledRecoilRoot = false,
        .packages = {"attack.vfx.json", "damage.vfx.json"},
        .behavior = MoveBehavior::Damage,
        .healTick = 0,
        .targetCameraTick = 176,
        .attackPlaybackRate = .75f,
    },
    // Tackle supplies only the target hit; 130 ticks retain its 2,155 ms audio tail.
    MovePresentation{
        .id = "tackle",
        .name = "Tackle",
        .motion = AttackMotion::Physical,
        .animationTick = 32,
        .attackTick = 32,
        .damageTick = 96,
        .recoilTick = 96,
        .completionTick = 226,
        .recoilRate = 1.0f,
        .unscaledRecoilRoot = false,
        .packages = {nullptr, "damage.vfx.json"},
    },
    MovePresentation{
        .id = "growl",
        .name = "Growl",
        .motion = AttackMotion::Special,
        .animationTick = 32,
        .attackTick = 64,
        .damageTick = 134,
        .recoilTick = 134,
        .completionTick = 224,
        .recoilRate = 1.0f,
        .unscaledRecoilRoot = false,
        .packages = {"attack.vfx.json", nullptr},
        .behavior = MoveBehavior::LowerAttack,
    },
    MovePresentation{
        .id = "tail-whip",
        .name = "Tail Whip",
        .motion = AttackMotion::Special,
        .animationTick = 32,
        .attackTick = 64,
        .damageTick = 154,
        .recoilTick = 154,
        .completionTick = 244,
        .recoilRate = 1.0f,
        .unscaledRecoilRoot = false,
        .packages = {"attack.vfx.json", nullptr},
        .behavior = MoveBehavior::LowerDefense,
    },
    MovePresentation{
        .id = "reflect",
        .name = "Reflect",
        .motion = AttackMotion::Special,
        .animationTick = 32,
        .attackTick = 64,
        .damageTick = 64,
        .recoilTick = 64,
        .completionTick = 286,
        .recoilRate = 1.0f,
        .unscaledRecoilRoot = false,
        .packages = {nullptr, "special.vfx.json"},
        .behavior = MoveBehavior::SideBarrier,
    },
    MovePresentation{
        .id = "morning-sun",
        .name = "Morning Sun",
        .motion = AttackMotion::Special,
        .animationTick = 32,
        .attackTick = 64,
        .damageTick = 64,
        .recoilTick = 64,
        .completionTick = 386,
        .recoilRate = 1.0f,
        .unscaledRecoilRoot = false,
        .packages = {nullptr, "special.vfx.json"},
        .behavior = MoveBehavior::Heal,
        .healTick = 264,
    },
    MovePresentation{
        .id = "swift",
        .name = "Swift",
        .motion = AttackMotion::Special,
        .animationTick = 32,
        .attackTick = 64,
        .damageTick = 223,
        // The recipient package begins with an empty lead-in, then an incoming
        // star at 200 ms. Contact/burst starts at 234 ms, not package creation.
        .recoilTick = 238,
        .completionTick = 364,
        .recoilRate = 1.0f,
        .unscaledRecoilRoot = false,
        .packages = {"attack.vfx.json", "damage.vfx.json"},
        .behavior = MoveBehavior::Spread,
    },
    MovePresentation{
        .id="headbutt", .name="Headbutt", .motion=AttackMotion::Physical,
        .animationTick=32, .attackTick=32, .damageTick=96, .recoilTick=96,
        .completionTick=226, .recoilRate=1.0f, .unscaledRecoilRoot=false,
        .packages={nullptr,"damage.vfx.json"},
    },
    MovePresentation{
        .id="struggle", .name="Struggle", .motion=AttackMotion::Physical,
        .animationTick=1, .attackTick=1, .damageTick=24, .recoilTick=24,
        .completionTick=24, .recoilRate=1.0f, .unscaledRecoilRoot=false,
        .packages={nullptr,nullptr},
    },

};

inline const MovePresentation* findMovePresentation(std::string_view idOrName) {
    for (const auto& move : movePresentations)
        if (move.id == idOrName || move.name == idOrName) return &move;
    return nullptr;
}

} // namespace cyberpunk::battle
