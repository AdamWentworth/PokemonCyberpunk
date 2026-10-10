#pragma once
#include "engine/render/IRenderBackend.h"
#include <nlohmann/json.hpp>

namespace cyberpunk::field::presentation {
class FieldUiResources;
void drawWorldMap(IRenderBackend&, const nlohmann::json&, int width, int height, FieldUiResources&);
} // namespace cyberpunk::field::presentation
