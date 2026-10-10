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
    ui_.paths.portraits = inputs.portraitRoot.value_or("");
    require(!ui_.paths.portraits.empty(), "Battle rules need PHLOSION_BATTLE_PORTRAIT_DIR");
    ui_.paths.statusFont = inputs.battleFontAtlas.value_or("");
    require(!ui_.paths.statusFont.empty() && fs::exists(ui_.paths.statusFont),
            "Battle rules need PHLOSION_BATTLE_FONT_PNG");
    ui_.paths.portraitFrame = inputs.portraitFrameAtlas.value_or("");
    require(!ui_.paths.portraitFrame.empty() && fs::is_regular_file(ui_.paths.portraitFrame),
            "Battle rules need PHLOSION_BATTLE_PORTRAIT_FRAME_PNG");
    ui_.paths.statusDetails = inputs.statusDetailAtlas.value_or("");
    require(!ui_.paths.statusDetails.empty() && fs::is_regular_file(ui_.paths.statusDetails),
            "Battle rules need PHLOSION_BATTLE_STATUS_DETAILS_PNG");
    ui_.paths.commandFrame = inputs.commandFrameAtlas.value_or("");
    require(!ui_.paths.commandFrame.empty() && fs::is_regular_file(ui_.paths.commandFrame),
            "Battle rules need PHLOSION_BATTLE_COMMAND_FRAME_PNG");
    ui_.paths.commandFont = inputs.commandFontAtlas.value_or("");
    require(!ui_.paths.commandFont.empty() && fs::is_regular_file(ui_.paths.commandFont),
            "Battle rules need PHLOSION_BATTLE_COMMAND_FONT_PNG");
    ui_.paths.moveFont = inputs.moveFontAtlas.value_or("");
    require(!ui_.paths.moveFont.empty() && fs::is_regular_file(ui_.paths.moveFont),
            "Battle rules need PHLOSION_BATTLE_MOVE_FONT_PNG");
    ui_.paths.messageFont = inputs.messageFontAtlas.value_or("");
    require(!ui_.paths.messageFont.empty() && fs::is_regular_file(ui_.paths.messageFont),
            "Battle rules need PHLOSION_BATTLE_MESSAGE_FONT_PNG");
    ui_.paths.moveTypes = inputs.moveTypeAtlas.value_or("");
    require(!ui_.paths.moveTypes.empty() && fs::is_regular_file(ui_.paths.moveTypes),
            "Battle rules need PHLOSION_BATTLE_MOVE_TYPE_PNG");
    for (const auto& member : rules.at("party")) {
        const auto path = fs::path(ui_.paths.portraits) / member.at("portrait").get<std::string>();
        require(fs::is_regular_file(path), "Missing Colosseum battle portrait: " + path.string());
    }
}
void BattleDisplay::captureHealing(const BattleRulesView& before, const BattleRulesView& after,
                                   int rulesTick) {
    // A short move can hand off during this step. HP belongs to the executed action.
    const auto* reaction = before.move;
    for (std::size_t i = 0; i < healing_.size(); ++i) {
        const int oldHp = before.document["party"][i]["hp"].get<int>();
        const int newHp = after.document["party"][i]["hp"].get<int>();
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
