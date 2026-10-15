#pragma once
#include "game/environment/WorldEnvironment.h"
#include "game/field/presentation/FieldUiAssets.h"
#include "engine/editor/EditorSdlGameInput.h"
#include "engine/render/IRenderBackend.h"

namespace cyberpunk::editor {
class RainComparisonControls {
public:
    void reset() { dragging_=false; }
    void begin(const engine::editor::EditorSdlGameInputContext& context) {
        if (!enabled(context)) dragging_=false;
    }
    bool event(environment::WorldEnvironment&,const engine::editor::EditorSdlGameInputContext&,const SDL_Event&);
    void draw(IRenderBackend&,int width,int height,const environment::WorldEnvironment&,const std::string& source);
private:
    static bool enabled(const engine::editor::EditorSdlGameInputContext& c) {
        return c.windowFocused && c.activeGameViewport && c.viewportFocused && !c.textEditing &&
            c.viewport.width>0 && c.viewport.height>0;
    }
    bool dragging_=false;
    field::presentation::FieldUiResources resources_;
};
} // namespace cyberpunk::editor
