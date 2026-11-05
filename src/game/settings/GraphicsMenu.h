#pragma once
#include "game/settings/GraphicsSettings.h"
#include "game/field/presentation/FieldUiAssets.h"
#include "engine/editor/EditorSdlGameInput.h"
#include "engine/render/IRenderBackend.h"

namespace cyberpunk::settings {
class GraphicsMenu {
public:
    void open();
    void setBattleMode(bool enabled) { battleMode_=enabled; }
    void cancel() { open_=false; }
    bool isOpen() const { return open_; }
    bool event(const engine::editor::EditorSdlGameInputContext&, const SDL_Event&);
    void draw(IRenderBackend&,int width,int height);
    engine::editor::EditorSdlGameInputContext inputContext(engine::editor::EditorSdlGameInputContext c) const {
        if(open_) {c.paused=true;c.viewportFocused=false;}return c;
    }
    const GraphicsSettings& pending() const { return pending_; }
    unsigned selection() const { return selected_; }
private:
    void change(int direction);
    void activate();
    bool open_=false,battleMode_=false;
    unsigned selected_=0;
    GraphicsSettings pending_;
    field::presentation::FieldUiResources resources_;
};
}
