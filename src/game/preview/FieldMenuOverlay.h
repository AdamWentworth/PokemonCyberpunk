#pragma once
#include "engine/render/IRenderBackend.h"
#include <nlohmann/json.hpp>
namespace cyberpunk::preview {
void drawFieldMenuOverlay(IRenderBackend&, const nlohmann::json&, int width, int height);
}
