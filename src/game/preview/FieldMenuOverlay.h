#pragma once
#include "engine/render/IRenderBackend.h"
#include <nlohmann/json.hpp>
namespace cyberpunk::preview {
class FieldSummaryModel;
void drawFieldMenuWorld(IRenderBackend&, const nlohmann::json&, int width, int height, FieldSummaryModel&);
void drawFieldMenuOverlay(IRenderBackend&, const nlohmann::json&, int width, int height);
}
