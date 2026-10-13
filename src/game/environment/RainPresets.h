#pragma once
#include "engine/render/RainVolume.h"
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <optional>
#include <nlohmann/json.hpp>

namespace cyberpunk::environment {
struct RainAudioSettings {
    float detailGain=.25f, muffledDetailGain=.09f, bodyGain=.18f, muffledBodyGain=.06f;
    float detailExponent=1, bodyExponent=2, shelterSeconds=.45f, windScale=1, mixGain=1;
    float roofGain=0,dripGain=0;
    float lightWeight=0,steadyWeight=1,heavyWeight=0;
};
struct RainProfile {
    engine::render::RainVisualSettings visual;
    RainAudioSettings audio;
    std::optional<engine::render::RainLayerSettings> layers;
    float wettingScale=1, puddleScale=1;
};
using RainPresets = std::map<std::string,RainProfile,std::less<>>;
struct RainPresentation {
    RainProfile profile;
    std::optional<engine::render::RainMotion> motion;
    std::string selected="steady";
};
RainPresets loadRainPresets(const std::filesystem::path&);
RainPresets configuredRainPresets();
RainProfile blendRainProfiles(const RainProfile&,const RainProfile&,double weight);
nlohmann::json rainProfileState(const RainProfile&);
} // namespace cyberpunk::environment
