#pragma once
#include "game/environment/WorldEnvironment.h"
#include "engine/editor/EditorSdlGameInput.h"

namespace cyberpunk::environment {
// Authoring shortcuts use the active Game surface and consume only their own
// events. They remain available while paused for time-of-day visual review.
inline bool environmentEvent(WorldEnvironment& world,
    const engine::editor::EditorSdlGameInputContext& c, const SDL_Event& event) {
    if (!c.windowFocused || !c.activeGameViewport || !c.viewportFocused || c.textEditing ||
        event.type!=SDL_KEYDOWN || event.key.repeat || event.key.windowID!=c.windowId ||
        !(event.key.keysym.mod & KMOD_CTRL)) return false;
    switch (event.key.keysym.sym) {
    case SDLK_PAGEUP: world.scrub(.25);return true;
    case SDLK_PAGEDOWN: world.scrub(-.25);return true;
    case SDLK_HOME: world.toggleCycle();return true;
    case SDLK_END:
        world.transitionWeather(world.weatherPreset() == "clear" ? "cloudy" :
            world.weatherPreset() == "cloudy" ? "overcast" :
            world.weatherPreset() == "overcast" ? "sandstorm" : "clear");return true;
    case SDLK_INSERT: world.toggleWeatherCycle();return true;
    case SDLK_DELETE:
        world.transitionRain(world.rainPreset()=="cycle"?"light":world.rainPreset()=="light"?"steady":
            world.rainPreset()=="steady"?"heavy":"cycle");return true;
    default:return false;
    }
}
} // namespace cyberpunk::environment
