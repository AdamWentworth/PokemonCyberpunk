#pragma once

#include "engine/render/IRenderBackend.h"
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
                            const std::string& portraitRoot,
                            const std::string& fontAtlasPath,
                            const std::string& statusPlateAtlasPath,
                            const std::string& statusDetailAtlasPath,
                            const std::string& commandFrameAtlasPath,
                            const std::string& commandFontAtlasPath,
                            const std::string& moveFontAtlasPath,
                            const std::string& messageFontAtlasPath,
                            const std::string& moveTypeAtlasPath,
                            const BattleOpeningOverlay* opening = nullptr);
int battleRulesOptionAt(const nlohmann::json& state, int x, int y,
                        int width, int height);
}
