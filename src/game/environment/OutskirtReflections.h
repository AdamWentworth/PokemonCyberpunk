#pragma once
#include "engine/core/Environment.h"
#include "engine/render/IWorldLocalReflection.h"
#include "engine/render/IWorldScreenReflection.h"
#include <string_view>
#include "engine/render/WorldTemporalReflection.h"
#include "engine/render/ModelRenderPlugin.h"
#include "engine/render/gltf/GltfSceneRenderer.h"
#include "engine/render/gltf/GltfSceneContentRevision.h"

namespace cyberpunk::environment {
// All quality levels use the same temporal renderer. Low omits SSR; the
// engine's individual Low SSR variant remains available to native diagnostics.
inline engine::render::WorldTemporalReflectionQuality outskirtGraphicsQuality(std::string_view quality) {
    using Q=engine::render::WorldTemporalReflectionQuality;
    if(engine::env::iequals(quality,"low"))return Q::Low;
    if(engine::env::iequals(quality,"medium"))return Q::Medium;
    if(engine::env::iequals(quality,"high"))return Q::High;
    if(engine::env::iequals(quality,"ultra"))return Q::Ultra;
    throw std::invalid_argument("Graphics quality must be low, medium, high or ultra");
}
inline engine::render::WorldTemporalReflectionQuality outskirtTemporalReflectionQuality() {
    return outskirtGraphicsQuality(engine::env::get("CYBERPUNK_GRAPHICS_QUALITY").value_or(
        engine::env::get("CYBERPUNK_REFLECTION_QUALITY").value_or("medium")));
}
inline bool outskirtContactVisibilityEnabled() {
    return outskirtTemporalReflectionQuality()!=engine::render::WorldTemporalReflectionQuality::Low;
}
inline unsigned outskirtContactVisibilityQuality() {
    const auto preset=unsigned(outskirtTemporalReflectionQuality());
    return preset?std::min(preset-1,2u):0u;
}
inline bool outskirtScreenReflectionsEnabled() {
    return outskirtTemporalReflectionQuality()!=engine::render::WorldTemporalReflectionQuality::Low;
}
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
    using Q=engine::render::WorldTemporalReflectionQuality;
    switch(outskirtTemporalReflectionQuality()){case Q::Low:return 2;case Q::Medium:return 4;case Q::High:return 6;case Q::Ultra:return 8;}
    return 4;
}
inline unsigned outskirtProbeFaceBudget() {
    using Q=engine::render::WorldTemporalReflectionQuality;
    switch(outskirtTemporalReflectionQuality()){case Q::Low:return 1;case Q::Ultra:return 6;default:return 3;}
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
