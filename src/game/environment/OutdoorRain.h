#pragma once
#include "game/environment/RainPresets.h"
#include "game/environment/OutdoorDust.h"
#include "engine/render/IWorldWetSurfaces.h"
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
#include <memory>
#include "engine/render/WeatherShelter.h"

namespace cyberpunk::environment {
inline std::uint64_t outdoorResourceBudget(RainStyle style=configuredRainStyle()) {
    // Source rain masks/meshes need headroom alongside the detailed station.
    const auto base=(style!=RainStyle::Current?320ull:256ull)*1024ull*1024ull;
    // Reserve the bounded per-view volume and three depth planes so changing
    // presets can retain this scene owner. This admits memory; it does not allocate it.
    const bool raster=style==RainStyle::Cp2077V4||style==RainStyle::HybridExperiment;
    const auto maps=std::uint64_t(engine::render::WorldRainMap::resolution)*
        engine::render::WorldRainMap::resolution*12;
    return base+16ull*1024ull*1024ull+(raster?maps+engine::render::worldPrecipitationLightingByteLimit:0);
}
class OutdoorSurfaces;
struct OutdoorRainCover;
class OutdoorRain {
public:
    OutdoorRain(const engine::render::gltf::scene::GltfSceneAsset&,std::span<const int> excludedNodes,
        const OutdoorProfile* profile = configuredOutdoorProfile(), RainStyle style=configuredRainStyle(),
        std::shared_ptr<const OutdoorRainCover> existingCover = {});
    std::shared_ptr<const OutdoorRainCover> cover() const { return cover_; }
    std::uint64_t resourceBudget() const { return outdoorResourceBudget(style_); }
    const OutdoorProfile* profile() const { return profile_ ? &*profile_ : nullptr; }
    void prewarm(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope) {
        prepareDust();
        dust_->prewarm(renderer,scope);
        if(cp2077v2_) cp2077v2_->prewarm(renderer,scope);
        else if(cp2077_) cp2077_->prewarm(renderer,scope);else rain_.prewarm(renderer,scope);
        if(hybrid_) {rain_.prewarm(renderer,scope);waterRain_->prewarm(renderer,scope);}
        if(rasterRainMaps()) {
            auto* scopes=dynamic_cast<IWorldResourceScope*>(&renderer);
            auto* maps=dynamic_cast<engine::render::IWorldRainMap*>(&renderer);
            if(!scopes||!maps||!scopes->beginWorldResourceScope(scope))throw std::runtime_error("Rain map preparation unavailable");
            try {maps->prewarmWorldRainMap(scope,engine::render::WorldRainMap::resolution);}
            catch(...) {scopes->endWorldResourceScope();throw;}
            if(!scopes->endWorldResourceScope())throw std::runtime_error("Rain map preparation failed");
        }
    }
    void prepareSceneFog(IRenderBackend&,engine::render::WorldResourceScopeId,
        const engine::render::WorldEnvironmentLighting&,const engine::render::WorldTemporalView&,
        std::span<const engine::render::WorldFogParticle> actorParticles={},
        std::span<const engine::render::WorldFogBox> actorFog={});
    void draw(IRenderBackend&,engine::render::WorldResourceScopeId,
        const engine::render::WorldEnvironmentLighting&,glm::vec3 camera,
        const float* viewProjection,int width,int height,const RainPresentation& = {},const OutdoorSurfaces* = nullptr,const engine::render::WorldTemporalView* = nullptr,std::shared_ptr<const engine::render::WeatherParticleFrame> = {});
    std::vector<engine::render::WorldRainMap::Job> planRainMaps(const engine::render::WorldEnvironmentLighting& e,
        std::array<float,3> camera,std::uint64_t revision) {
        if(!rasterRainMaps()||!e.enabled)return {};
        const bool wet=e.surfaceWetness+e.puddleAmount>0 && !engine::env::flagEnabled("PHLOSION_DISABLE_SURFACE_WEATHER");
        const bool rain=e.rainIntensity>.001f && !engine::env::flagEnabled("PHLOSION_DISABLE_RAIN");
        if(!wet&&!rain)return {};
        return rainMap_.plan(camera,revision);
    }
    template<class StaticDraw,class DynamicDraw>
    void renderRainMap(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope,
        const engine::render::WorldRainMap::Job& job,StaticDraw&& draw,DynamicDraw&& dynamic) {
        rainMap_.execute(dynamic_cast<engine::render::IWorldRainMap&>(renderer),scope,job,std::forward<StaticDraw>(draw),std::forward<DynamicDraw>(dynamic));
        if(rainMap_.ready())cp2077v2_->useRainMap(dynamic_cast<engine::render::IWorldRainMap&>(renderer).worldRainMapTexture(scope),rainMap_.published());
    }
    const engine::render::WorldRainMap& surfaceRainMap() const {return rainMap_;}
    float windExposure(glm::vec3 camera,glm::vec3 wind,bool soft=true) const {
        return engine::render::windExposure(camera,wind,[this](auto p,auto d){return query(p,d);},soft);
    }
    nlohmann::json state() const;
    std::optional<engine::render::RainHit> query(glm::vec3 origin,glm::vec3 displacement) const;
    engine::render::WorldEnvironmentLighting presentationEnvironment(engine::render::WorldEnvironmentLighting,bool mistEnabled=true) const;
private:
    void prepareDust();
    std::unique_ptr<OutdoorDust> dust_;
    engine::render::WorldParticleLightingResult impactLighting_;
    bool rasterRainMaps()const{return style_==RainStyle::Cp2077V4||style_==RainStyle::HybridExperiment;}
    engine::render::WorldRainMap rainMap_;
    RainStyle style_;
    std::optional<RainHybridExperiment> hybrid_;
    std::optional<OutdoorProfile> profile_;
    std::shared_ptr<const OutdoorRainCover> cover_;
    engine::render::RainVolume rain_;
    std::unique_ptr<engine::render::RainVolume> waterRain_;
    RainSurfaceImpacts surfaceImpacts_;
    RainSurfaceImpacts::Frame surfaceFrame_;
    engine::render::RainVolumeStats waterStats_;
    std::unique_ptr<Cp2077Rain> cp2077_;
    std::unique_ptr<Cp2077RainV2> cp2077v2_;
    RainPresentation lastRain_;
    engine::render::RainVolumeStats stats_;
    engine::render::WorldPrecipitationLightingResult sceneFogLighting_;
    std::uint64_t sceneFogFrame_=~std::uint64_t{0},sceneFogView_=0;
    std::size_t sceneFogParticles_=0,sceneFogBoxes_=0;
    unsigned reviewMask_=7;
};
} // namespace cyberpunk::environment
