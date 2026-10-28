#pragma once
#include "game/environment/OutdoorRain.h"
#include <array>

namespace cyberpunk::environment {
class OutdoorSurfaces {
public:
    OutdoorSurfaces(const OutdoorRain&,const std::string& assetIdentity);
    engine::render::WorldEnvironmentLighting materialEnvironment(
        const engine::render::WorldEnvironmentLighting&) const;
    void prewarm(IRenderBackend&,engine::render::WorldResourceScopeId) const;
    void draw(IRenderBackend&,engine::render::WorldResourceScopeId,
        const engine::render::WorldEnvironmentLighting&,glm::vec3 camera,const float* vp,int width,int height);
    nlohmann::json state() const;
    float impactWater(glm::vec3 point,glm::vec3 normal,const engine::render::WorldEnvironmentLighting&) const;
    // Borrowed for one presentation: freeze wetness and diagnostic flags once.
    RainSurfaceImpacts::WaterQuery impactWaterQuery(const engine::render::WorldEnvironmentLighting&) const;
    std::span<const RainImpactRegion> rainTargets() const {return rainTargets_;}
    float reflectionPlaneHeight() const noexcept { return reflectionPlaneHeight_; }
private:
    IRenderBackend::WorldTextureData texture(const engine::render::WorldEnvironmentLighting& = {}) const;
    std::array<engine::render::WorldWeatherShelter,4> shelters_{};
    std::vector<IRenderBackend::WorldMeshVertex> vertices_;
    std::vector<std::uint32_t> indices_;
    std::array<unsigned char,64*64*4> pixels_{};
    struct Pocket { glm::vec3 center{};glm::vec2 extent{};float cosine=1,sine=0; };
    std::vector<Pocket> pockets_;
    std::vector<RainImpactRegion> rainTargets_;
    std::string key_;
    std::size_t shelterCount_=0, rejected_=0;
    float amount_=0;
    float reflectionPlaneHeight_=0;
};
} // namespace cyberpunk::environment
