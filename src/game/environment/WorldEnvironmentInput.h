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
        world.selectGameplayWeather(world.weatherPreset()=="clear"?GameplayWeather::Cloudy:
            world.weatherPreset()=="cloudy"?GameplayWeather::Overcast:
            world.weatherPreset()=="overcast"?GameplayWeather::Sandstorm:GameplayWeather::Clear);return true;
    case SDLK_INSERT:
        if(world.weatherCycling()||world.rainSweeping()) {
            const double rain=world.rainIntensity();
            if(world.weatherCycling())world.toggleWeatherCycle();
            world.setRainIntensity(rain);
        } else world.selectGameplayWeather(GameplayWeather::Automatic);
        return true;
    case SDLK_DELETE:
        world.selectGameplayWeather(world.gameplayWeather()==GameplayWeather::LightRain?GameplayWeather::MediumRain:
            world.gameplayWeather()==GameplayWeather::MediumRain?GameplayWeather::HeavyRain:
            world.gameplayWeather()==GameplayWeather::HeavyRain?GameplayWeather::Automatic:GameplayWeather::LightRain);return true;
    default:return false;
    }
}
} // namespace cyberpunk::environment
