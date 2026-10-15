#pragma once
#include "engine/render/RainVolume.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <set>
#include <stdexcept>

namespace cyberpunk::environment {
struct RainHybridExperiment {
    std::set<std::string> spreadMaterials;
    float radiusLight=0, radiusHeavy=0, lifetime=0, opacity=0, growth=0, phaseSeconds=0;
    float solidRate=0,waterRate=0,waterLifetime=0,waterRadius=0,waterGrowth=0,waterOpacity=0;
    float hazeStart=0,hazeDensity=0,hazeMaxOpacity=0;
    static RainHybridExperiment parse(const nlohmann::json& j) {
        if(j.at("schema")!="cyberpunk.rain-hybrid-experiment/v1") throw std::runtime_error("Unknown hybrid rain schema");
        RainHybridExperiment r;
        for(const auto& value:j.at("spread_materials")) {
            const auto name=value.get<std::string>();
            if(name.empty()||!r.spreadMaterials.insert(name).second) throw std::runtime_error("Invalid hybrid rain surface rule");
        }
        const auto number=[&](const char* key,float lo,float hi) {
            const float v=j.at(key).get<float>();
            if(!std::isfinite(v)||v<lo||v>hi) throw std::runtime_error(std::string("Invalid hybrid rain ")+key);
            return v;
        };
        r.radiusLight=number("impact_radius_light",.001f,.5f);r.radiusHeavy=number("impact_radius_heavy",r.radiusLight,.5f);
        r.lifetime=number("impact_lifetime",.01f,1);r.opacity=number("impact_opacity",0,1);r.growth=number("impact_growth",0,1);
        r.phaseSeconds=number("presentation_phase_seconds",0,3600);
        r.solidRate=number("solid_impacts_per_square_metre_second",1,16);
        r.waterRate=number("water_impacts_per_square_metre_second",1,24);
        r.waterLifetime=number("water_impact_lifetime",.1f,1);
        r.waterRadius=number("water_impact_radius",.001f,.2f);
        r.waterGrowth=number("water_impact_growth",0,.5f);
        r.waterOpacity=number("water_impact_opacity",0,1);
        r.hazeStart=number("distant_haze_start_metres",40,200);
        r.hazeDensity=number("distant_haze_density",0,.02f);
        r.hazeMaxOpacity=number("distant_haze_max_opacity",0,.3f);
        return r;
    }
    static RainHybridExperiment load(const std::filesystem::path& path) {
        std::ifstream in(path);if(!in) throw std::runtime_error("Missing hybrid rain settings: "+path.string());
        return parse(nlohmann::json::parse(in));
    }
    bool spread(std::string_view material) const { return spreadMaterials.contains(std::string(material)); }
    static bool spreadAt(bool hardSurface,float water) { return hardSurface||water>0; }
    engine::render::RainVisualSettings visual(engine::render::RainVisualSettings v,float intensity) const {
        v.sprayOpacity=v.glowOpacity=v.mistOpacity=0;
        v.impactRadius=radiusLight+(radiusHeavy-radiusLight)*std::clamp(intensity,0.f,1.f);
        v.impactLifetime=lifetime;v.impactOpacity=opacity;v.impactGrowth=growth;
        v.brightnessMin=.18f;v.brightnessMax=.75f;
        return v;
    }
    engine::render::RainVisualSettings waterVisual(engine::render::RainVisualSettings v,float intensity) const {
        v=visual(v,intensity);v.impactLifetime=waterLifetime;v.impactRadius=waterRadius;
        v.impactGrowth=waterGrowth;v.impactOpacity=waterOpacity;v.brightnessMin=.35f;
        return v;
    }
};
}
