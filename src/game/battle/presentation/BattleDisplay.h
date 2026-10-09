#pragma once
#include "game/battle/presentation/BattleRulesView.h"
#include "game/battle/presentation/BattleHpDisplay.h"
#include <array>
#include <nlohmann/json.hpp>
#include <string>

namespace cyberpunk::battle::presentation {
struct BattleConstructionInputs;
struct BattleHudPaths {
    std::string portraits;
    std::string statusFont;
    std::string portraitFrame;
    std::string statusDetails;
    std::string commandFrame;
    std::string commandFont;
    std::string moveFont;
    std::string messageFont;
    std::string moveTypes;
};
class BattleDisplay {
  public:
    void prepare(const BattleConstructionInputs& inputs, const nlohmann::json& rules);
    void captureHealing(const BattleRulesView& before, const BattleRulesView& after, int rulesTick);
    nlohmann::json snapshot(nlohmann::json rules, double seconds) const;
    void reset() noexcept { healing_ = {}; }
    const BattleHudPaths& paths() const noexcept { return paths_; }

  private:
    std::array<HealingDisplay, 4> healing_{};
    BattleHudPaths paths_;
};
} // namespace cyberpunk::battle::presentation
