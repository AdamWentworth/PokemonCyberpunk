#pragma once
#include <list>
#include "game/environment/OutdoorRain.h"
#include <array>
#include <unordered_map>

namespace cyberpunk::environment {
class OutdoorSurfaces {
public:
    OutdoorSurfaces(const OutdoorSurfaces&)=delete;
    OutdoorSurfaces& operator=(const OutdoorSurfaces&)=delete;
    OutdoorSurfaces(const OutdoorRain&,const std::string& assetIdentity);
    void prewarm(IRenderBackend&,engine::render::WorldResourceScopeId) const;
    void bind(IRenderBackend&,engine::render::WorldResourceScopeId,const engine::render::WorldEnvironmentLighting&,
              const engine::render::WorldTemporalView&) const;
    engine::render::WorldEnvironmentLighting materialEnvironment(
        const engine::render::WorldEnvironmentLighting&) const;
    nlohmann::json state(const engine::render::WorldEnvironmentLighting& = {}) const;
    float impactWater(glm::vec3 point,glm::vec3 normal,const engine::render::WorldEnvironmentLighting&) const;
    // Borrowed for one presentation: freeze wetness and diagnostic flags once.
    RainSurfaceImpacts::WaterQuery impactWaterQuery(const engine::render::WorldEnvironmentLighting&) const;
    std::span<const RainImpactRegion> rainTargets() const {return rainTargets_;}
private:
    IRenderBackend::WorldTextureData wetTexture(unsigned) const;
    struct Mask {int size=0;std::string key;std::vector<unsigned char> bytes;
        std::vector<IRenderBackend::WorldTextureMipLevel> mips;};
    std::array<Mask,3> masks_;
    std::vector<unsigned char> fields_;
    std::string fieldKey_;
    const OutdoorRain* cover_=nullptr;
    mutable std::uint64_t wetFrame_=0;
    float wetExposure(glm::vec3,glm::vec3) const;
    struct RainDepthSample {float depth;std::list<std::uint64_t>::iterator recent;};
    mutable std::unordered_map<std::uint64_t,RainDepthSample> rainDepthCache_;
    mutable std::list<std::uint64_t> rainDepthRecency_;
    static constexpr unsigned fieldSize=128;

    std::array<engine::render::WorldWeatherShelter,4> shelters_{};
    std::vector<engine::render::WorldPuddleRegion> pockets_;
    std::vector<RainImpactRegion> rainTargets_;
    std::size_t shelterCount_=0, rejected_=0;
};
} // namespace cyberpunk::environment
