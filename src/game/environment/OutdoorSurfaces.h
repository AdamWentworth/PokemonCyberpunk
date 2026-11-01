#pragma once
#include "game/environment/OutdoorRain.h"
#include <array>

namespace cyberpunk::environment {
class OutdoorSurfaces {
public:
    OutdoorSurfaces(const OutdoorRain&,const std::string& assetIdentity);
    engine::render::WorldEnvironmentLighting materialEnvironment(
        const engine::render::WorldEnvironmentLighting&) const;
    nlohmann::json state(const engine::render::WorldEnvironmentLighting& = {}) const;
    float impactWater(glm::vec3 point,glm::vec3 normal,const engine::render::WorldEnvironmentLighting&) const;
    // Borrowed for one presentation: freeze wetness and diagnostic flags once.
    RainSurfaceImpacts::WaterQuery impactWaterQuery(const engine::render::WorldEnvironmentLighting&) const;
    std::span<const RainImpactRegion> rainTargets() const {return rainTargets_;}
private:
    std::array<engine::render::WorldWeatherShelter,4> shelters_{};
    std::vector<engine::render::WorldPuddleRegion> pockets_;
    std::vector<RainImpactRegion> rainTargets_;
    std::size_t shelterCount_=0, rejected_=0;
};
} // namespace cyberpunk::environment
