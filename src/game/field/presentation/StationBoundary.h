#pragma once
#include "game/field/StationLayout.h"
#include "engine/render/gltf/GltfSceneRenderer.h"

namespace cyberpunk::field::presentation {
class StationBoundary {
public:
    explicit StationBoundary(const StationLayout&);
    void draw(IRenderBackend&,engine::render::gltf::scene::GltfSceneDrawOptions) const;
private:
    engine::render::gltf::scene::GltfSceneAsset asset_;
    engine::render::gltf::scene::GltfScenePose pose_;
};
}
