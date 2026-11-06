#pragma once
#include "game/environment/WorldEnvironment.h"
#include "game/field/presentation/FieldUiAssets.h"
#include "engine/editor/EditorSdlGameInput.h"

namespace cyberpunk::environment {
std::string currentWeatherLabel(const WorldEnvironment&);
class WeatherControls {
public:
    void setBattleMode(bool value) { battleMode_=value; }
    void open() { open_=true;selected_=0; }
    void close() { open_=false; }
    bool isOpen() const { return open_; }
    bool event(WorldEnvironment&,const engine::editor::EditorSdlGameInputContext&,const SDL_Event&);
    void draw(IRenderBackend&,int width,int height,const WorldEnvironment&);
    engine::editor::EditorSdlGameInputContext inputContext(engine::editor::EditorSdlGameInputContext c) const {
        if(open_){c.paused=true;c.viewportFocused=false;}return c;
    }
private:
    void change(WorldEnvironment&,int direction);
    bool open_=false,battleMode_=false;
    unsigned selected_=0;
    field::presentation::FieldUiResources resources_;
};
}
