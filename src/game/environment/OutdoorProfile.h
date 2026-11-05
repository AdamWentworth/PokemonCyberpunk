#pragma once
#include "engine/render/WorldEnvironmentLighting.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include <nlohmann/json.hpp>
#include <array>
#include <optional>
#include <string>
#include <vector>

namespace cyberpunk::environment {
struct OutdoorAcousticCandidate {
    std::array<float,2> roof{}, eave{}, ground{};
};
enum class FixtureCondition { Healthy, Dim, Dead, Flicker };
struct OutdoorFixture {
    std::string id, node, material;
    std::array<float,3> color{};
    float emission = 0, weight = 1;
    std::size_t group = 0;
    FixtureCondition condition = FixtureCondition::Healthy;
    std::optional<engine::render::WorldRectLight> rectangle;
};
struct OutdoorProfile {
    std::string id, geometrySha256, geometryIdentity;
    std::string layeredMaterialPackage, staticLodPackage;
    float daylightLightGain = 0;
    std::array<engine::render::WorldPointLight,4> lights{};
    std::vector<std::array<float,4>> shelters, puddles;
    std::array<OutdoorAcousticCandidate,2> acoustics{};
    std::vector<OutdoorFixture> fixtures;
    std::vector<std::string> rainCoverExcludedNodes;
    float rainCoverMinAltitude = 0;
};
engine::render::gltf::scene::GltfSceneLoadOptions outdoorSceneLoadOptions(
    const std::string& scene,const OutdoorProfile*);
OutdoorProfile parseOutdoorProfile(const nlohmann::json&);
// Immutable launch default for legacy callers. Switchable scenes load and own
// explicit snapshots; an empty path selects recovered-location behavior.
const OutdoorProfile* configuredOutdoorProfile();
std::optional<OutdoorProfile> loadOutdoorProfile(const std::string& path);
void validateOutdoorProfileGeometry(const OutdoorProfile&,const std::string& identity);
}
