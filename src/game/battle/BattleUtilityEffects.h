#pragma once
#include "game/battle/MovePresentation.h"
#include <optional>

namespace cyberpunk::battle {
// These are shared recipient resources, not moves or actor animations.
inline constexpr std::array utilityEffectIds{
    "stat-down-red", "stat-down-green", "item-recovery", "stat-up-gray"
};
inline std::optional<std::array<const char*,2>> battleEffectPackages(std::string_view id) {
    if (const auto* move=findMovePresentation(id); move && move->id==id)
        return move->packages;
    for (const auto* utility:utilityEffectIds)
        if (id==utility) return std::array<const char*,2>{"status.vfx.json",nullptr};
    return std::nullopt;
}
} // namespace cyberpunk::battle
