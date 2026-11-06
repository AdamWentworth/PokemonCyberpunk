#pragma once
#include "engine/render/WorldEnvironmentLighting.h"
#include "engine/render/WeatherParticles.h"
#include <memory>
namespace cyberpunk::environment {
// Simulation ownership stays inside the game plugin. Render views receive only
// the value base so their caches cannot retain a deleter after plugin unload.
struct WorldEnvironmentSnapshot : engine::render::WorldEnvironmentLighting {
    WorldEnvironmentSnapshot()=default;
    WorldEnvironmentSnapshot(const engine::render::WorldEnvironmentLighting& values)
        :engine::render::WorldEnvironmentLighting(values){}
    std::shared_ptr<const engine::render::WeatherParticleFrame> weatherParticles;
    bool mistEnabled=true;
};
}
