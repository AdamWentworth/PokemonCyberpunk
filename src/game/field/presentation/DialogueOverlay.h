#pragma once
#include "engine/render/IRenderBackend.h"
#include <string>

namespace cyberpunk::field::presentation {
class FieldUiResources;
void drawStoryDialogue(IRenderBackend&, const std::string& text, bool waiting,
                       int width, int height, FieldUiResources&);
void drawInteriorOverlay(IRenderBackend&, const std::string& text, bool waiting,
                         int choice, float fade, int width, int height, FieldUiResources&);
} // namespace cyberpunk::field::presentation
