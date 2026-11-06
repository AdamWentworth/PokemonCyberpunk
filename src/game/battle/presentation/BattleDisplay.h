#pragma once
#include "game/battle/presentation/BattleRulesView.h"
#include "game/battle/presentation/BattleHpDisplay.h"
#include "game/battle/presentation/BattleUiAssets.h"
#include <array>
#include <nlohmann/json.hpp>
#include <string>

namespace cyberpunk::battle::presentation {
struct BattleConstructionInputs;
class BattleDisplay {
  public:
    void prepare(const BattleConstructionInputs& inputs, const nlohmann::json& rules);
    void captureHpChanges(const BattleRulesView& before, const BattleRulesView& after, int rulesTick);
    nlohmann::json snapshot(nlohmann::json rules, double seconds) const;
    void reset() noexcept { hp_ = {}; }
    BattleUiAssets& uiAssets() const noexcept { return ui_; }
    const BattleHudPaths& paths() const noexcept { return ui_.paths; }

  private:
    std::array<HpDisplay, 4> hp_{};
    mutable BattleUiAssets ui_;
};
} // namespace cyberpunk::battle::presentation
