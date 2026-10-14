#pragma once
#include "game/environment/RainPresets.h"
#include "game/environment/OutdoorProfile.h"
#include "game/environment/Cp2077Rain.h"
#include "game/environment/Cp2077RainV2.h"
#include "engine/collision/CollisionWorld.h"
#include "engine/render/RainVolume.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include <nlohmann/json.hpp>

namespace cyberpunk::environment {
class OutdoorSurfaces;
class OutdoorRain {
public:
    OutdoorRain(const engine::render::gltf::scene::GltfSceneAsset&,std::span<const int> excludedNodes,
        const OutdoorProfile* profile = configuredOutdoorProfile());
    const OutdoorProfile* profile() const { return profile_ ? &*profile_ : nullptr; }
    void prewarm(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope) const {
        if(cp2077v2_) cp2077v2_->prewarm(renderer,scope);
        else if(cp2077_) cp2077_->prewarm(renderer,scope);else rain_.prewarm(renderer,scope);
    }
    void draw(IRenderBackend&,engine::render::WorldResourceScopeId,
        const engine::render::WorldEnvironmentLighting&,glm::vec3 camera,
        const float* viewProjection,int width,int height,const RainPresentation& = {},const OutdoorSurfaces* = nullptr);
    nlohmann::json state() const;
    std::optional<engine::render::RainHit> query(glm::vec3 origin,glm::vec3 displacement) const;
private:
    std::optional<OutdoorProfile> profile_;
    engine::collision::CollisionWorld cover_;
    engine::render::RainVolume rain_;
    std::unique_ptr<Cp2077Rain> cp2077_;
    std::unique_ptr<Cp2077RainV2> cp2077v2_;
    RainPresentation lastRain_;
    engine::render::RainVolumeStats stats_;
    std::size_t triangles_ = 0;
    std::size_t degenerateTriangles_ = 0;
    unsigned reviewMask_=7;
};
} // namespace cyberpunk::environment
