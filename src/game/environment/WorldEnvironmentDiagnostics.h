#pragma once
#include "game/settings/GraphicsSettings.h"
#include "game/environment/WorldEnvironment.h"
#include "game/environment/WeatherAudio.h"
#include "engine/core/Environment.h"
#include "engine/render/IRenderBackend.h"
#include "engine/render/IWorldResourceScope.h"
#include <nlohmann/json.hpp>
#include <iostream>

namespace cyberpunk::environment {
inline bool environmentTraceEnabled() {
    static const bool enabled=engine::env::get("PHLOSION_WORLD_ENVIRONMENT_TRACE").value_or("0")=="1";
    return enabled;
}
inline void traceEnvironment(const WorldEnvironment& world, IRenderBackend& renderer,
    int frame, bool activePlay, const char* phase="draw",const WeatherAudio* audio=nullptr) {
    if (!environmentTraceEnabled()) return;
    IRenderBackend::BackendFrameTimings timings;
    const bool hasTimings=renderer.getLastFrameTimings(timings);
    nlohmann::json data{{"frame",frame},{"hour",world.hour()},{"enabled",world.enabled()},
        {"cycling",world.cycling()},{"active",activePlay},{"phase",phase},
        {"weather",world.weatherPreset()},{"weather_cycling",world.weatherCycling()},
        {"weather_transitioning",world.weatherTransitioning()},
        {"weather_cycle_seconds",world.weatherCycleSeconds()},{"weather_cycle_position",world.weatherCyclePosition()},
        {"cloud_coverage",world.weatherCoverage()},{"weather_seed",world.weatherSeed()},
        {"rain_intensity",world.enabled()?world.rainIntensity():0},
        {"rain_preset",world.rainPreset()},{"rain_transitioning",world.rainTransitioning()},
        {"rain_controlled",world.rainControlled()},{"rain_sweeping",world.rainSweeping()},
        {"rain_resolved",rainProfileState(world.rainSnapshot().profile)},
        {"rain_strength",world.enabled()?std::min(1.,world.rainIntensity()*world.rainSnapshot().profile.visual.densityScale):0},
        {"precipitation_seconds",world.precipitationSeconds()},
        {"surface_wetness",world.surfaceWetness()},{"puddle_amount",world.puddleAmount()},
        {"wind_metres_per_second",world.windMetresPerSecond()},
        {"gpu_ms",timings.gpuFrameMs},{"gpu_valid",hasTimings && timings.gpuFrameValid}};
    if (const auto* scopes=dynamic_cast<IWorldResourceScope*>(&renderer)) {
        const auto stats=scopes->getWorldResourceStats();
        data["live_scopes"]=stats.liveScopes;data["pending_scopes"]=stats.pendingReleaseScopes;
        data["retained_bytes"]=stats.retained.payloadBytes;data["reclaimed_bytes"]=stats.reclaimed.payloadBytes;
        data["allocation_failures"]=stats.allocationFailures;
    }
    data["graphics"]=settings::graphicsPreferences().state();
    if (audio) data["weather_audio"]=audio->state();
    std::cout<<"[WorldEnvironment] "<<data.dump()<<'\n';
}
} // namespace cyberpunk::environment
