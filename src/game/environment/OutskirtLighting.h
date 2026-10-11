#pragma once
#include "engine/render/WorldEnvironmentLighting.h"
#include "engine/render/IWorldDirectionalShadow.h"
#include <vector>

namespace engine::render::gltf::scene { struct GltfSceneAsset; }

namespace cyberpunk::environment {
// Experimental fixtures are opt-in until corresponding scene assets exist.
bool outskirtFixturePreviewEnabled();
engine::render::WorldEnvironmentLighting outskirtLighting(
    const engine::render::WorldEnvironmentLighting& atmosphere, bool fixturesEnabled = false);
// Recovered sky shells and distant painted billboards replaced by atmosphere.
std::vector<int> outskirtAtmosphereBackdropNodes(
    const engine::render::gltf::scene::GltfSceneAsset& asset);
engine::render::WorldDirectionalShadowView outskirtDirectionalShadow(
    const engine::render::WorldEnvironmentLighting& atmosphere, bool enabled = true);
}
