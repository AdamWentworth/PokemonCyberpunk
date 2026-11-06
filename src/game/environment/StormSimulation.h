#pragma once
#include "engine/render/WeatherParticles.h"
#include "engine/render/WorldEnvironmentLighting.h"
#include <filesystem>
#include "engine/render/WeatherTimeline.h"
namespace cyberpunk::environment {
class StormSimulation {
public:
    StormSimulation(const std::filesystem::path&,const engine::render::WorldEnvironmentLighting&,
                    glm::vec3,bool,unsigned);
    void advance(const engine::render::WorldEnvironmentLighting&,glm::vec3,bool,unsigned);
    std::shared_ptr<const engine::render::WeatherParticleFrame> frame()const{return frame_;}
private:
    engine::render::WeatherParticles particles_,front_;
    engine::render::WeatherTimeline frontClock_{{4.00079584,0,.999597847}};
    double start_=0,last_=0;
    std::uint64_t generation_=0;
    glm::vec3 anchor_{},direction_{1,0,0};
    glm::mat3 rotation_{1};
    std::shared_ptr<const engine::render::WeatherParticleFrame> frame_;
};
}
