#pragma once
#include "engine/render/IWorldLocalShadowCache.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include "engine/core/Environment.h"
#include <span>

namespace cyberpunk::environment {
// Only the immutable field snapshot is cached. Foliage, boundaries, story
// actors and characters remain fresh. A new scope distinguishes scene owners;
// the digest also catches a replaced asset, moved node or changed exclusion.
inline engine::render::WorldShadowCacheKey outskirtShadowCacheKey(std::uint64_t scope,
        const engine::render::gltf::scene::GltfSceneAsset& asset,
        const engine::render::gltf::scene::GltfScenePose& pose, std::span<const int> excluded) {
    using namespace engine::render::gltf::scene;
    if(engine::env::flagEnabled("PHLOSION_DISABLE_STATIC_SHADOW_CACHE") || !asset.skins.empty() ||
       !asset.animations.empty() || pose.clipIndex!=kBindPoseClip || !gltfScenePoseMatchesAsset(asset,pose)) return {};
    const std::array<std::uint64_t,3> contents{asset.generation,
        gltfSceneContentHash(pose.global.data(),pose.global.size()*sizeof(glm::mat4)),
        gltfSceneContentHash(excluded.data(),excluded.size_bytes())};
    return {scope,gltfSceneContentHash(contents.data(),sizeof(contents))};
}
}
