#pragma once

#include "engine/render/IRenderBackend.h"
#include "game/battle/presentation/BattleUiAssets.h"
#include <nlohmann/json.hpp>
#include <string>
#include <array>
#include <vector>

namespace cyberpunk::battle::presentation {
using namespace engine;
struct BattleOpeningOverlay {
    std::array<bool,4> visible{};
    std::vector<std::string> lines;
};
void drawBattleRulesOverlay(IRenderBackend& renderer, const nlohmann::json& state,
                            int width, int height,
                            BattleUiAssets& ui,
                            const BattleOpeningOverlay* opening = nullptr);
int battleRulesOptionAt(const nlohmann::json& state, int x, int y,
                        int width, int height);
}
