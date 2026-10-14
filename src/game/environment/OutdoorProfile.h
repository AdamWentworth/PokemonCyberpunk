#pragma once
#include "engine/render/WorldEnvironmentLighting.h"
#include <nlohmann/json.hpp>
#include <array>
#include <string>
#include <vector>

namespace cyberpunk::environment {
struct OutdoorAcousticCandidate {
    std::array<float,2> roof{}, eave{}, ground{};
};
struct OutdoorProfile {
    std::string id, geometrySha256, geometryIdentity;
    float daylightLightGain = 0;
    std::array<engine::render::WorldPointLight,4> lights{};
    std::vector<std::array<float,4>> shelters, puddles;
    std::array<OutdoorAcousticCandidate,2> acoustics{};
};
OutdoorProfile parseOutdoorProfile(const nlohmann::json&);
// One immutable profile per host process; no filesystem access on the draw path.
// Absent input selects the existing recovered-location behavior.
const OutdoorProfile* configuredOutdoorProfile();
void validateOutdoorProfileGeometry(const OutdoorProfile&,const std::string& identity);
}
