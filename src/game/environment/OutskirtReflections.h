#pragma once
#include "engine/core/Environment.h"
#include "game/settings/GraphicsSettings.h"
#include "engine/render/IWorldLocalReflection.h"
#include "engine/render/IWorldScreenReflection.h"
#include <string_view>
#include "engine/render/WorldTemporalReflection.h"
#include "engine/render/ModelRenderPlugin.h"
#include "engine/render/gltf/GltfSceneRenderer.h"
#include "engine/render/gltf/GltfSceneContentRevision.h"
#include "engine/render/gltf/GltfSceneLod.h"

namespace cyberpunk::environment {
inline engine::render::WorldTemporalReflectionQuality outskirtGraphicsQuality(std::string_view quality) {
    return engine::render::WorldTemporalReflectionQuality(settings::parseGraphicsPreset(quality));
}
inline engine::render::WorldTemporalReflectionQuality outskirtTemporalReflectionQuality() {
    const auto v=settings::graphicsSettings().reflections;
    return engine::render::WorldTemporalReflectionQuality(v?v-1:0);
}
inline bool outskirtContactVisibilityEnabled() { return settings::graphicsSettings().ambientOcclusion!=0; }
inline unsigned outskirtContactVisibilityQuality() {
    const auto v=settings::graphicsSettings().ambientOcclusion;return v?v-1:0;
}
inline bool outskirtScreenReflectionsEnabled() { return settings::graphicsSettings().reflections!=0; }
inline int outskirtReflectionSteps() {
    return outskirtScreenReflectionsEnabled()?engine::render::worldTemporalReflectionBudget(outskirtTemporalReflectionQuality()).steps:0;
}
inline float outskirtReflectionRoughness() {
    return outskirtScreenReflectionsEnabled()?engine::render::worldTemporalReflectionBudget(outskirtTemporalReflectionQuality()).probeRoughness:0.f;
}
inline int outskirtReflectionRays() {
    return outskirtScreenReflectionsEnabled()?engine::render::worldTemporalReflectionBudget(outskirtTemporalReflectionQuality()).rays:0;
}
inline std::array<engine::render::WorldLocalReflectionProbe,2> outskirtPlacedProbes() {
    std::array<engine::render::WorldLocalReflectionProbe,2> probes;
    for(auto& p:probes){p.sampling=engine::render::WorldLocalReflectionSampling::PreparedRadiance;p.resolution=128;p.fade=5;}
    probes[0].position={-16,2.3f,-24};probes[0].minimum={-34,-3,-40};probes[0].maximum={-3,12,6};
    probes[1].position={0,2,-19.5f};probes[1].minimum={-14,-3,-40};probes[1].maximum={19,12,6};
    return probes;
}
// Cached views belong to the station, not the moving player camera. Keep their
// geometry selection stable while still honoring authored hides and quality.
inline std::vector<int> outskirtCachedSceneExclusions(
        const engine::render::gltf::scene::GltfSceneAsset& asset,
        const engine::render::gltf::scene::GltfScenePose& pose,
        std::span<const int> authored,unsigned geometryQuality) {
    std::vector<int> excluded(authored.begin(),authored.end());
    engine::render::gltf::scene::appendGltfSceneLodExclusions(asset,pose,{-8.f,2.f,-22.f},
        std::array{.75f,1.f,1.25f,1.5f}.at(geometryQuality),excluded);
    return excluded;
}
inline std::uint64_t outskirtProbeRevision(std::uint64_t scope,
        const engine::render::gltf::scene::GltfSceneContentRevision& prepared) {
    using namespace engine::render::gltf::scene;
    const auto probes=outskirtPlacedProbes();
    const std::array<engine::render::WorldLocalReflectionUniforms,2> placement{
        engine::render::packWorldLocalReflection(probes[0]),engine::render::packWorldLocalReflection(probes[1])};
    const std::array<std::uint64_t,5> contents{scope,prepared.generation,prepared.pose,prepared.exclusions,
        gltfSceneContentHash(placement.data(),sizeof(placement))};
    const auto revision=gltfSceneContentHash(contents.data(),sizeof(contents));
    return revision?revision:1;
}
inline std::uint64_t outskirtProbeRevision(std::uint64_t scope,
        const engine::render::gltf::scene::GltfSceneAsset& asset,
        const engine::render::gltf::scene::GltfScenePose& pose,std::span<const int> excluded) {
    return outskirtProbeRevision(scope,engine::render::gltf::scene::prepareGltfSceneContentRevision(asset,pose,excluded));
}
inline unsigned outskirtShadowUpdateBudget() {
    return std::array<unsigned,4>{0,2,3,5}.at(settings::graphicsSettings().localShadows);
}
inline unsigned outskirtProbeFaceBudget() {
    return std::array<unsigned,4>{1,3,3,6}.at(settings::graphicsSettings().reflectionProbes);
}
inline void applyOutskirtReflectionView(engine::render::gltf::scene::GltfSceneDrawOptions& options,
                                      const engine::render::WorldLocalReflectionFace& face) {
    options.viewProjectionMatrix=face.viewProjection;options.cullingViewProjection=face.viewProjection;
    options.cameraPosition=face.position;options.cameraForward=face.forward;
    for(int i=0;i<3;++i)options.cameraTarget[i]=face.position[i]+face.forward[i];
    options.surfaceWidth=options.surfaceHeight=face.resolution;
}
inline void applyOutskirtReflectionView(engine::render::ModelRenderFrame& frame,
                                      const engine::render::WorldLocalReflectionFace& face) {
    std::copy_n(face.position.data(),3,frame.cameraPosition);
    std::copy_n(face.up.data(),3,frame.cameraUp);
    for(int i=0;i<3;++i)frame.cameraTarget[i]=face.position[i]+face.forward[i];
    frame.verticalFovDegrees=90.f;frame.nearPlane=face.nearPlane;frame.farPlane=face.farPlane;
    frame.width=frame.height=face.resolution;
}
}
