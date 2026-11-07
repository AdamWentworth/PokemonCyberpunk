#pragma once
#include "game/battle/MovePresentation.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <optional>
#include <stdexcept>

namespace cyberpunk::battle {
// Prepared PKX rows at 60 Hz; model identity travels with the party member.
// Raw PKX/WZX parsing and qualification belong to PokemonGCAssetResearch.
struct BattleSequenceMarkers {
    std::array<int, 4> physical{};
    std::array<int, 3> damage{};
};
inline std::optional<BattleSequenceMarkers> readSequenceMarkers(const nlohmann::json& pokemon) {
    if (!pokemon.contains("sequence_markers")) return std::nullopt;
    const auto& data = pokemon.at("sequence_markers");
    if (data.at("physical").size() != 4 || data.at("damage").size() != 3)
        throw std::runtime_error("Invalid prepared battle sequence marker count");
    BattleSequenceMarkers result;
    result.physical = data.at("physical").get<decltype(result.physical)>();
    result.damage = data.at("damage").get<decltype(result.damage)>();
    const auto valid = [](const auto& markers) {
        return markers.front() == 0 && markers.back() > 0 && markers.back() <= 15000 &&
            std::is_sorted(markers.begin(), markers.end());
    };
    if (!valid(result.physical) || !valid(result.damage) || result.physical[2] < 18)
        throw std::runtime_error("Invalid prepared battle sequence markers");
    return result;
}

inline std::optional<MovePresentation> resolveMoveSequence(
    const MovePresentation& base, const std::optional<BattleSequenceMarkers>& actor,
    const std::optional<BattleSequenceMarkers>& target) {
    if (base.id != "bite" || !actor || !target) return std::nullopt;
    auto result = base;
    // GC6E01 Bite WZX: model anchor 18 at owner marker 2; stop control at
    // that marker +5. Recipient pre-roll is 22. See SOURCE_BITE_SCHEDULE.md.
    result.sequenceStartTick = bite::attackerCameraTick;
    result.animationTick = result.sequenceStartTick + actor->physical[0];
    result.attackTick = result.sequenceStartTick + actor->physical[2] - 18;
    result.damageTick = result.sequenceStartTick + actor->physical[2] + 5;
    result.animationEndTick = result.damageTick;
    // The prepared impact package's first contact sample is at 23 ticks.
    // Keep that clock conversion separate from the source's 22-tick pre-roll.
    result.recoilTick = result.damageTick + (base.recoilTick - base.damageTick);
    result.completionTick = result.damageTick + 22 + target->damage[2];
    result.environmentStartTick = result.sequenceStartTick;
    return result;
}

// One schedule crosses the rules/presentation boundary. All consumers use it;
// no camera, VFX or animation owner independently derives species-specific ticks.
inline nlohmann::json moveSequenceJson(const MovePresentation& move) {
    return {{"sequence_start", move.sequenceStartTick}, {"animation", move.animationTick},
        {"animation_end", move.animationEndTick}, {"attack", move.attackTick},
        {"damage", move.damageTick}, {"recoil", move.recoilTick},
        {"completion", move.completionTick}, {"environment", move.environmentStartTick}};
}
inline void readMoveSequence(MovePresentation& move, const nlohmann::json& data) {
    move.sequenceStartTick = data.at("sequence_start");
    move.animationTick = data.at("animation");
    move.animationEndTick = data.at("animation_end");
    move.attackTick = data.at("attack");
    move.damageTick = data.at("damage");
    move.recoilTick = data.at("recoil");
    move.completionTick = data.at("completion");
    move.environmentStartTick = data.at("environment");
    if (move.sequenceStartTick <= 0 || move.animationTick < move.sequenceStartTick ||
        move.attackTick < move.sequenceStartTick || move.damageTick < move.attackTick ||
        move.animationEndTick <= move.animationTick || move.recoilTick < move.damageTick ||
        move.completionTick < move.recoilTick || move.completionTick > 36000 ||
        move.environmentStartTick != move.sequenceStartTick)
        throw std::runtime_error("Invalid resolved move sequence");
}
} // namespace cyberpunk::battle
