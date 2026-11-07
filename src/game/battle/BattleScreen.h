#pragma once
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace cyberpunk::battle {
enum class BattleScreen { Command, Move, Target, Item, Pokemon, Inspect, Resolving, Result, Call };

constexpr const char *battleScreenName(BattleScreen screen) {
    switch (screen) {
    case BattleScreen::Command:
        return "command";
    case BattleScreen::Move:
        return "move";
    case BattleScreen::Call:
        return "call";
    case BattleScreen::Target:
        return "target";
    case BattleScreen::Item:
        return "item";
    case BattleScreen::Pokemon:
        return "pokemon";
    case BattleScreen::Inspect:
        return "inspect";
    case BattleScreen::Resolving:
        return "resolving";
    case BattleScreen::Result:
        return "result";
    }
    throw std::runtime_error("Invalid battle screen");
}
constexpr std::optional<BattleScreen> battleScreenFromName(std::string_view name) {
    for (const auto screen : {BattleScreen::Command, BattleScreen::Move, BattleScreen::Target,
                              BattleScreen::Item, BattleScreen::Pokemon, BattleScreen::Inspect,
                              BattleScreen::Resolving, BattleScreen::Result, BattleScreen::Call})
        if (name == battleScreenName(screen))
            return screen;
    return std::nullopt;
}
} // namespace cyberpunk::battle
