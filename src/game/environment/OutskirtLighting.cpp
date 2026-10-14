#include "game/environment/OutskirtLighting.h"
#include "game/environment/OutdoorProfile.h"
#include "engine/core/Environment.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace cyberpunk::environment {
bool outskirtFixturePreviewEnabled() {
    return (configuredOutdoorProfile()||engine::env::flagEnabled("PHLOSION_ENABLE_NIGHT_LIGHTS")) &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_NIGHT_LIGHTS");
}
std::vector<int> outskirtAtmosphereBackdropNodes(
    const engine::render::gltf::scene::GltfSceneAsset& asset) {
    std::vector<int> result;
    for (std::size_t node = 0; node < asset.nodes.size(); ++node) {
        const auto& name = asset.nodes[node].name;
        for (int part = 1; part <= 32; ++part) {
            const auto suffix = (part < 10 ? "0" : "") + std::to_string(part);
            // Exact recovered identities: outdoor 01..04 are sky shells and
            // 05..32 are painted ridges; battle 01..02 / 03..30 respectively.
            // The 00 ground plane and nearby arena/building meshes stay drawn.
            if (name == "S1_out_mesh_" + suffix ||
                (part <= 30 && name == "S1_out_bf_mesh_" + suffix + ".001")) {
                result.push_back(static_cast<int>(node));
                break;
            }
        }
    }
    return result;
}
engine::render::WorldEnvironmentLighting outskirtLighting(
    const engine::render::WorldEnvironmentLighting& atmosphere, bool fixturesEnabled) {
    auto result = atmosphere;
    result.pointLights = {};
    const auto packet = engine::render::packWorldEnvironment(atmosphere);
    if (!fixturesEnabled || packet[0][3] == 0) return result;
    float daylight = std::clamp((packet[0][1] + .12f) / .24f, 0.f, 1.f);
    daylight = daylight * daylight * (3.f - 2.f * daylight);
    const auto* profile=configuredOutdoorProfile();
    const float gain = 1.f - daylight*(1.f-(profile?profile->daylightLightGain:0.f));
    // Warm train/platform pools and a restrained cyan utility accent. World
    // positions are shared by the field and the Outskirt battle environment.
    result.pointLights[0] = {{-1.f, 3.8f, -1.8f}, 11.f, {22.f, 11.f, 4.f}};
    result.pointLights[1] = {{-8.f, 4.2f, 2.5f}, 10.f, {16.f, 8.f, 3.f}};
    result.pointLights[2] = {{6.5f, 3.3f, -4.f}, 9.f, {2.f, 10.f, 15.f}};
    if (profile) result.pointLights=profile->lights;
    for (auto& light : result.pointLights)
        for (auto& channel : light.intensity) channel *= gain;
    return result;
}
engine::render::WorldDirectionalShadowView outskirtDirectionalShadow(
    const engine::render::WorldEnvironmentLighting& atmosphere, bool enabled) {
    engine::render::WorldDirectionalShadowView result;
    const auto packet = engine::render::packWorldEnvironment(atmosphere);
    if (!enabled || packet[0][3] == 0) return result;
    const auto brightness = [](const auto& v) { return std::max({v[0],v[1],v[2]}); };
    const bool moon = brightness(packet[7]) > brightness(packet[1]);
    const auto& direction = packet[moon ? 6 : 0];
    if (brightness(packet[moon ? 7 : 1]) <= 0 || direction[1] <= .01f) return result;
    const glm::vec3 light(direction[0],direction[1],direction[2]);
    const glm::vec3 centre(0,2,-3);
    const glm::vec3 up = std::abs(light.z) > .98f ? glm::vec3(1,0,0) : glm::vec3(0,0,1);
    // A fixed 64 m outdoor volume is independent of the player and battle camera.
    const glm::mat4 matrix = glm::ortho(-32.f,32.f,-32.f,32.f,.1f,160.f) *
        glm::lookAt(centre + light*80.f, centre, up);
    std::copy_n(glm::value_ptr(matrix),16,result.viewProjection.begin());
    result.enabled = true;
    result.resolution = 2048;
    result.strength = .8f;
    result.depthBias = .00015f;
    result.normalOffset = .018f;
    return result;
}
}
