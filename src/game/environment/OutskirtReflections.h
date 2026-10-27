#pragma once
#include "engine/core/Environment.h"
#include "engine/render/IWorldLocalReflection.h"
#include "engine/render/IWorldScreenReflection.h"
#include <string_view>
#include "engine/render/ModelRenderPlugin.h"
#include "engine/render/gltf/GltfSceneRenderer.h"

namespace cyberpunk::environment {
// These are reflection tiers, not whole-game graphics presets. Keep the
// exhaustive renderer selectable for diagnostics and high-fidelity comparison.
inline engine::render::WorldScreenReflectionSettings outskirtScreenReflectionSettings(std::string_view quality) {
    if(engine::env::iequals(quality,"low"))return {32,.5f};
    if(engine::env::iequals(quality,"medium"))return {64,.6f};
    if(engine::env::iequals(quality,"high"))return {128,.7f};
    if(engine::env::iequals(quality,"ultra"))return {256,.8f};
    if(engine::env::iequals(quality,"reference"))return {};
    throw std::invalid_argument("CYBERPUNK_REFLECTION_QUALITY must be low, medium, high, ultra or reference");
}
inline engine::render::WorldScreenReflectionSettings outskirtScreenReflectionSettings() {
    static const auto value=outskirtScreenReflectionSettings(
        engine::env::get("CYBERPUNK_REFLECTION_QUALITY").value_or("medium"));
    return value;
}

inline engine::render::WorldLocalReflectionProbe outskirtReflectionProbe(int width,int height,
                                                                        const std::array<float,3>& cameraPosition) {
    engine::render::WorldLocalReflectionProbe probe;
    if(!engine::env::flagEnabled("PHLOSION_DEPTH_TRACED_LOCAL_REFLECTIONS"))
        probe.sampling=engine::render::WorldLocalReflectionSampling::PreparedRadiance;
    // Preserve camera-visible detail and avoid the fixed probe's edge-on views.
    // Receiver influence stays fixed as the capture follows the view.
    probe.position=cameraPosition;probe.minimum={-32,-3,-40};probe.maximum={16,12,4};probe.fade=4;
    while(probe.resolution>std::min(width,height))probe.resolution/=2;
    return probe;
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
