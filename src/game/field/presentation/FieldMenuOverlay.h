#pragma once
#include "engine/render/IRenderBackend.h"
#include <nlohmann/json.hpp>
namespace cyberpunk::field::presentation {
class FieldSummaryModel;
// -1: no control, -2: Back; otherwise an option index in the current view.
int fieldMenuOptionAt(const nlohmann::json&, int x, int y, int width, int height);
void drawFieldMenuWorld(IRenderBackend&, const nlohmann::json&, int width, int height, FieldSummaryModel&);
void drawFieldMenuOverlay(IRenderBackend&, const nlohmann::json&, int width, int height);
void drawStoryDialogue(IRenderBackend&, const std::string& text, bool waiting, int width, int height);
void drawInteriorOverlay(IRenderBackend&, const std::string& text, bool waiting, int choice, float fade, int width, int height);
void drawWorldMap(IRenderBackend&, const nlohmann::json&, int width, int height);
}
