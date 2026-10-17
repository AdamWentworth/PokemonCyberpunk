#pragma once
#include "engine/render/WorldEnvironmentLighting.h"
#include "engine/render/IWorldDirectionalShadow.h"
#include "game/environment/OutdoorProfile.h"
#include <span>
#include <vector>

namespace engine::render::gltf::scene { struct GltfSceneAsset; }
class IRenderBackend;

namespace cyberpunk::environment {
void configureOutskirtPost(IRenderBackend&,const OutdoorProfile*,const engine::render::WorldEnvironmentLighting&);
float outskirtFixtureGain(const OutdoorProfile&, const OutdoorFixture&,
    const engine::render::WorldEnvironmentLighting&, bool enabled);
class OutskirtFixtureBinding {
public:
    void bind(const engine::render::gltf::scene::GltfSceneAsset&, const OutdoorProfile*);
    std::span<const std::array<float,3>> update(
        const engine::render::WorldEnvironmentLighting&, bool enabled, bool reflectionCapture = false);
    nlohmann::json state() const;
private:
    const OutdoorProfile* profile_ = nullptr;
    std::vector<std::size_t> materials_;
    std::vector<std::array<float,3>> factors_;
    std::vector<std::array<float,3>> reflectionFactors_;
    std::vector<float> gains_;
};
// Experimental fixtures are opt-in until corresponding scene assets exist.
bool outskirtFixturePreviewEnabled(const OutdoorProfile* profile = configuredOutdoorProfile());
engine::render::WorldEnvironmentLighting outskirtLighting(
    const engine::render::WorldEnvironmentLighting& atmosphere, bool fixturesEnabled = false,
    const OutdoorProfile* profile = configuredOutdoorProfile());
// Recovered sky shells and distant painted billboards replaced by atmosphere.
std::vector<int> outskirtAtmosphereBackdropNodes(
    const engine::render::gltf::scene::GltfSceneAsset& asset);
engine::render::WorldDirectionalShadowView outskirtDirectionalShadow(
    const engine::render::WorldEnvironmentLighting& atmosphere, bool enabled = true);
}
