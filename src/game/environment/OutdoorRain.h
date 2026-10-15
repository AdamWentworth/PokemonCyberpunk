#pragma once
#include "game/environment/RainPresets.h"
#include "game/environment/RainSelection.h"
#include "game/environment/RainHybridExperiment.h"
#include "game/environment/RainSurfaceImpacts.h"
#include "game/environment/OutdoorProfile.h"
#include "game/environment/Cp2077Rain.h"
#include "game/environment/Cp2077RainV2.h"
#include "engine/collision/CollisionWorld.h"
#include "engine/render/RainVolume.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include <nlohmann/json.hpp>

namespace cyberpunk::environment {
inline std::uint64_t outdoorResourceBudget(RainStyle style=configuredRainStyle()) {
    // Source rain masks/meshes need headroom alongside the detailed station.
    return (style!=RainStyle::Current?320ull:256ull)*1024ull*1024ull;
}
class OutdoorSurfaces;
class OutdoorRain {
public:
    OutdoorRain(const engine::render::gltf::scene::GltfSceneAsset&,std::span<const int> excludedNodes,
        const OutdoorProfile* profile = configuredOutdoorProfile(), RainStyle style=configuredRainStyle());
    std::uint64_t resourceBudget() const { return outdoorResourceBudget(style_); }
    const OutdoorProfile* profile() const { return profile_ ? &*profile_ : nullptr; }
    void prewarm(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope) const {
        if(cp2077v2_) cp2077v2_->prewarm(renderer,scope);
        else if(cp2077_) cp2077_->prewarm(renderer,scope);else rain_.prewarm(renderer,scope);
        if(hybrid_) {rain_.prewarm(renderer,scope);waterRain_->prewarm(renderer,scope);}
    }
    void draw(IRenderBackend&,engine::render::WorldResourceScopeId,
        const engine::render::WorldEnvironmentLighting&,glm::vec3 camera,
        const float* viewProjection,int width,int height,const RainPresentation& = {},const OutdoorSurfaces* = nullptr);
    nlohmann::json state() const;
    std::optional<engine::render::RainHit> query(glm::vec3 origin,glm::vec3 displacement) const;
    engine::render::WorldEnvironmentLighting presentationEnvironment(engine::render::WorldEnvironmentLighting) const;
private:
    RainStyle style_;
    std::optional<RainHybridExperiment> hybrid_;
    nlohmann::json surfaceRules_=nlohmann::json::object();
    std::optional<OutdoorProfile> profile_;
    engine::collision::CollisionWorld cover_;
    engine::render::RainVolume rain_;
    std::unique_ptr<engine::render::RainVolume> waterRain_;
    RainSurfaceImpacts surfaceImpacts_;
    RainSurfaceImpacts::Frame surfaceFrame_;
    engine::render::RainVolumeStats waterStats_;
    std::unique_ptr<Cp2077Rain> cp2077_;
    std::unique_ptr<Cp2077RainV2> cp2077v2_;
    RainPresentation lastRain_;
    engine::render::RainVolumeStats stats_;
    std::size_t triangles_ = 0;
    std::size_t degenerateTriangles_ = 0;
    unsigned reviewMask_=7;
};
} // namespace cyberpunk::environment
