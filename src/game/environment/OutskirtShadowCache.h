#pragma once
#include "engine/render/IWorldLocalShadowCache.h"
#include "engine/render/gltf/GltfSceneContentRevision.h"
#include "engine/core/Environment.h"
#include <span>
#include "engine/render/gltf/GltfSceneCulling.h"

namespace cyberpunk::environment {
inline engine::render::WorldShadowCacheKey outskirtShadowCacheKey(std::uint64_t scope,
        const engine::render::gltf::scene::GltfSceneContentRevision& prepared) {
    if(engine::env::flagEnabled("PHLOSION_DISABLE_STATIC_SHADOW_CACHE") ||
       !prepared.staticCompatible)return {};
    const std::array<std::uint64_t,3> contents{prepared.generation,prepared.pose,prepared.exclusions};
    return {scope,engine::render::gltf::scene::gltfSceneContentHash(contents.data(),sizeof(contents))};
}

// Only the immutable field snapshot is cached. Foliage, boundaries, story
// actors and characters remain fresh. A new scope distinguishes scene owners;
// the digest also catches a replaced asset, moved node or changed exclusion.
// A light-specific digest uses exactly the draw's conservative clip test; a
// caster leaving the frustum removes its contribution as well as entering it.
inline engine::render::WorldShadowCacheKey outskirtShadowCacheKey(std::uint64_t scope,
        const engine::render::gltf::scene::GltfSceneAsset& asset,
        const engine::render::gltf::scene::GltfScenePose& pose, std::span<const int> excluded,
        const engine::render::WorldDirectionalShadowView* lightView=nullptr) {
    using namespace engine::render::gltf::scene;
    if(engine::env::flagEnabled("PHLOSION_DISABLE_STATIC_SHADOW_CACHE") || !asset.skins.empty() ||
       !asset.animations.empty() || pose.clipIndex!=kBindPoseClip || !gltfScenePoseMatchesAsset(asset,pose)) return {};
    if(lightView) {
        std::uint64_t revision=asset.generation;
        const auto append=[&](std::uint64_t value) {
            const std::array<std::uint64_t,2> values{revision,value};
            revision=gltfSceneContentHash(values.data(),sizeof(values));
        };
        for(std::size_t i=0;i<asset.primitives.size();++i) {
            const auto& primitive=asset.primitives[i];
            if(std::find(excluded.begin(),excluded.end(),primitive.nodeIndex)!=excluded.end())continue;
            if(primitive.nodeIndex<0 || std::size_t(primitive.nodeIndex)>=pose.global.size() ||
               primitive.skinIndex>=0)return {};
            std::array<float,16> matrix{};
            std::copy_n(glm::value_ptr(pose.global[primitive.nodeIndex]),16,matrix.begin());
            if(gltfScenePrimitiveOutsideView(primitive,gltfSceneMultiplyMatrices(engine::render::worldShadowCasterProjection(*lightView),matrix)))continue;
            append(i+1);
            append(gltfSceneContentHash(matrix.data(),sizeof(matrix)));
        }
        return {scope,revision?revision:1};
    }
    return outskirtShadowCacheKey(scope,prepareGltfSceneContentRevision(asset,pose,excluded));
}

// Membership only needs reevaluation after immutable scene/pose/exclusion input
// changes or a light changes projection. Each presentation owns its own entries.
class OutskirtShadowCache {
    struct Entry {
        engine::render::WorldShadowCacheKey contents{}, key{};
        engine::render::WorldDirectionalShadowView view{};
        bool valid=false;
    };
    std::array<Entry,engine::render::worldLocalShadowSourceCapacity> entries_{};
public:
    engine::render::WorldShadowCacheKey key(std::uint32_t light,
            engine::render::WorldShadowCacheKey contents,
            const engine::render::gltf::scene::GltfSceneAsset& asset,
            const engine::render::gltf::scene::GltfScenePose& pose, std::span<const int> excluded,
            const engine::render::WorldDirectionalShadowView& view) {
        if(!contents.scene || !contents.revision || light>=entries_.size())return {};
        auto& entry=entries_[light];
        if(!entry.valid || entry.contents!=contents ||
           !engine::render::WorldShadowCache::sameProjection(entry.view,view)) {
            entry.key=outskirtShadowCacheKey(contents.scene,asset,pose,excluded,&view);
            entry.contents=contents;entry.view=view;entry.valid=true;
        }
        return entry.key;
    }
};
}
