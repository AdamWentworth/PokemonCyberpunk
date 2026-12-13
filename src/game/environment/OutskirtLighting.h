#pragma once
#include "engine/render/WorldEnvironmentLighting.h"
#include "engine/render/IWorldDirectionalShadow.h"
#include "engine/render/WorldSunShadows.h"
#include "game/environment/OutdoorProfile.h"
#include <optional>
#include <span>
#include <vector>

namespace engine::render::gltf::scene { struct GltfSceneAsset; }
namespace cyberpunk::field { struct StationActor; }
class IRenderBackend;

namespace cyberpunk::environment {
void resolveOutskirtHeatHaze(IRenderBackend& renderer);
void configureOutskirtPost(IRenderBackend&,const OutdoorProfile*,const engine::render::WorldEnvironmentLighting&);
float outskirtFixtureGain(const OutdoorProfile&, const OutdoorFixture&,
    const engine::render::WorldEnvironmentLighting&, bool enabled);
class OutskirtFixtureBinding {
public:
    void bind(const engine::render::gltf::scene::GltfSceneAsset&, const OutdoorProfile*);
    std::span<const std::array<float,3>> update(
        const engine::render::WorldEnvironmentLighting&, bool enabled, bool reflectionCapture = false);
    std::span<const std::array<float,3>> probeEmission() const {return probeFactors_;}
    std::span<const float> probeChannels() const {return probeChannels_;}
    std::array<std::array<float,4>,32> probeGains(const engine::render::WorldEnvironmentLighting&,bool) const;
    nlohmann::json state() const;
private:
    const OutdoorProfile* profile_ = nullptr;
    std::vector<std::size_t> materials_;
    std::vector<std::array<float,3>> factors_;
    std::vector<std::array<float,3>> reflectionFactors_;
    std::vector<float> gains_,probeChannels_;
    std::vector<std::array<float,3>> probeFactors_;
};
// Experimental fixtures are opt-in until corresponding scene assets exist.
bool outskirtFixturePreviewEnabled(const OutdoorProfile* profile = configuredOutdoorProfile());
engine::render::WorldEnvironmentLighting outskirtLighting(
    const engine::render::WorldEnvironmentLighting& atmosphere, bool fixturesEnabled = false,
    const OutdoorProfile* profile = configuredOutdoorProfile());
std::optional<glm::vec3> standLampEmission(const field::StationActor&);
void applyStationLights(engine::render::WorldEnvironmentLighting&,std::span<const field::StationActor>,
    std::optional<glm::vec3> roomFocus=std::nullopt);
void applyStorefrontLights(engine::render::WorldEnvironmentLighting&,
    std::span<const field::StationActor>,glm::vec3 eye,bool doorway=false);
void applyStandGlassLighting(engine::render::WorldEnvironmentLighting&);
// Recovered sky shells and distant painted billboards replaced by atmosphere.
std::vector<int> outskirtAtmosphereBackdropNodes(
    const engine::render::gltf::scene::GltfSceneAsset& asset);
engine::render::WorldSunShadowInput outskirtSunShadowInput(
    const engine::render::WorldEnvironmentLighting&,const std::array<float,3>& camera,
    const std::array<float,3>& forward,const glm::mat4& projection,unsigned quality,bool enabled);
engine::render::WorldDirectionalShadowView outskirtDirectionalShadow(
    const engine::render::WorldEnvironmentLighting& atmosphere, bool enabled = true);
}
