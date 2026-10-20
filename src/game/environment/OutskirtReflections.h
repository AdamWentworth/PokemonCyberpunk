#pragma once
#include "engine/render/IWorldLocalReflection.h"
#include "engine/render/gltf/GltfSceneRenderer.h"

namespace cyberpunk::environment {
inline engine::render::WorldLocalReflectionProbe outskirtReflectionProbe(int width,int height) {
    engine::render::WorldLocalReflectionProbe probe;
    // Open passage between the canopy and bar; never inside either structure.
    probe.position={-8,2,-20};probe.minimum={-32,-3,-40};probe.maximum={16,12,4};probe.fade=4;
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
}
