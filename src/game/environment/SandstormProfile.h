#pragma once
#include "engine/render/WeatherCurve.h"
#include "engine/render/WorldEnvironmentLighting.h"
#include "engine/render/WorldDisplay.h"
#include "engine/render/IWorldPrecipitationLighting.h"
#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace cyberpunk::environment {
class SandstormProfile {
public:
    explicit SandstormProfile(const std::filesystem::path&);
    std::array<float,4> value(const std::string& area,const std::string& name,float hour) const;
    void atmosphere(engine::render::WorldEnvironmentLighting&) const;
    void display(engine::render::WorldDisplaySettings&,float hour,float weight) const;
    void fog(engine::render::WorldPrecipitationLightingView&) const;
    const engine::render::WorldHeatHazeNoise& heatNoise() const {return heatNoise_;}
private:
    engine::render::WorldHeatHazeNoise heatNoise_;
    std::map<std::string,engine::render::WeatherCurve> curves_;
};
const SandstormProfile& sandstormProfile();
}
