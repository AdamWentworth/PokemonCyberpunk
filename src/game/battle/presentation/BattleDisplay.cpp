#include "game/battle/presentation/BattleDisplay.h"
#include "game/battle/presentation/BattleAssets.h"
#include "game/battle/MovePresentation.h"
#include <cmath>
#include <filesystem>
#include <stdexcept>

namespace cyberpunk::battle::presentation {
namespace {
void require(bool passed, const std::string& error) {
    if (!passed)
        throw std::runtime_error(error);
}
} // namespace
void BattleDisplay::prepare(const BattleConstructionInputs& inputs, const nlohmann::json& rules) {
    namespace fs = std::filesystem;
    paths_.portraits = inputs.portraitRoot.value_or("");
    require(!paths_.portraits.empty(), "Battle rules need PHLOSION_BATTLE_PORTRAIT_DIR");
    paths_.statusFont = inputs.battleFontAtlas.value_or("");
    require(!paths_.statusFont.empty() && fs::exists(paths_.statusFont),
            "Battle rules need PHLOSION_BATTLE_FONT_PNG");
    paths_.portraitFrame = inputs.portraitFrameAtlas.value_or("");
    require(!paths_.portraitFrame.empty() && fs::is_regular_file(paths_.portraitFrame),
            "Battle rules need PHLOSION_BATTLE_PORTRAIT_FRAME_PNG");
    paths_.statusDetails = inputs.statusDetailAtlas.value_or("");
    require(!paths_.statusDetails.empty() && fs::is_regular_file(paths_.statusDetails),
            "Battle rules need PHLOSION_BATTLE_STATUS_DETAILS_PNG");
    paths_.commandFrame = inputs.commandFrameAtlas.value_or("");
    require(!paths_.commandFrame.empty() && fs::is_regular_file(paths_.commandFrame),
            "Battle rules need PHLOSION_BATTLE_COMMAND_FRAME_PNG");
    paths_.commandFont = inputs.commandFontAtlas.value_or("");
    require(!paths_.commandFont.empty() && fs::is_regular_file(paths_.commandFont),
            "Battle rules need PHLOSION_BATTLE_COMMAND_FONT_PNG");
    paths_.moveFont = inputs.moveFontAtlas.value_or("");
    require(!paths_.moveFont.empty() && fs::is_regular_file(paths_.moveFont),
            "Battle rules need PHLOSION_BATTLE_MOVE_FONT_PNG");
    paths_.messageFont = inputs.messageFontAtlas.value_or("");
    require(!paths_.messageFont.empty() && fs::is_regular_file(paths_.messageFont),
            "Battle rules need PHLOSION_BATTLE_MESSAGE_FONT_PNG");
    paths_.moveTypes = inputs.moveTypeAtlas.value_or("");
    require(!paths_.moveTypes.empty() && fs::is_regular_file(paths_.moveTypes),
            "Battle rules need PHLOSION_BATTLE_MOVE_TYPE_PNG");
    for (const auto& member : rules.at("party")) {
        const auto path = fs::path(paths_.portraits) / member.at("portrait").get<std::string>();
        require(fs::is_regular_file(path), "Missing Colosseum battle portrait: " + path.string());
    }
}
void BattleDisplay::captureHealing(const nlohmann::json& before, const nlohmann::json& after,
                                   int rulesTick) {
    // A short move can hand off during this step. HP belongs to the executed action.
    const auto& executedAction = before.at("current_action");
    const auto* reaction = executedAction.is_object()
                               ? battle::findMovePresentation(executedAction.value("vfx_cue", ""))
                               : nullptr;
    for (std::size_t i = 0; i < healing_.size(); ++i) {
        const int oldHp = before["party"][i]["hp"].get<int>();
        const int newHp = after["party"][i]["hp"].get<int>();
        if (newHp > oldHp && reaction && reaction->behavior == battle::MoveBehavior::Heal)
            healing_[i].begin(oldHp, newHp, rulesTick / 60.0);
        else if (newHp != oldHp)
            healing_[i] = {};
    }
}
nlohmann::json BattleDisplay::snapshot(nlohmann::json rules, double seconds) const {
    for (std::size_t i = 0; i < healing_.size(); ++i) {
        auto& member = rules["party"][i];
        const double hp = healing_[i].sample(member["hp"].get<int>(), seconds);
        member["display_hp"] = hp;
        member["hp"] = static_cast<int>(std::floor(hp + 1e-7));
    }
    return rules;
}
} // namespace cyberpunk::battle::presentation
