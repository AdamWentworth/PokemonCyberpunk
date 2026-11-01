#include "game/environment/OutdoorSurfaces.h"
#include "game/environment/OutdoorProfile.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace cyberpunk::environment {
OutdoorSurfaces::OutdoorSurfaces(const OutdoorRain& cover,const std::string&) {
    // The retained field and battle have different stand/train placements.
    // Accept only candidates whose probes meet solid overhead geometry.
    constexpr std::array<std::array<float,4>,4> footprints{{
        {-3.05f,-6.45f,.15f,-3.65f},{.5f,-6.25f,7.9f,-4.15f},
        {-3.25f,-30.1f,-1.6f,-27.7f},{.5f,-29.85f,5.8f,-28.1f}}};
    const auto* profile=cover.profile();
    const auto shelterCandidates=profile?std::span<const std::array<float,4>>(profile->shelters):std::span<const std::array<float,4>>(footprints);
    for (const auto& bounds : shelterCandidates) {
        float height=100;bool valid=true;
        for (float x : {bounds[0],(bounds[0]+bounds[2])*.5f,bounds[2]})
            for (float z : {bounds[1],(bounds[1]+bounds[3])*.5f,bounds[3]}) {
                const auto hit=cover.query({x,60,z},{0,-120,0});
                if (!hit || hit->point.y<2) valid=false;
                else height=std::min(height,hit->point.y);
            }
        if (valid) shelters_[shelterCount_++]={bounds,height};
    }
    // Authored pockets on the playable ground, not random camera-local decals.
    constexpr std::array<std::array<float,4>,8> pockets{{
        {-6,5,.9f,.6f},{0,3.8f,1.2f,.75f},{3.2f,5,1.3f,.6f},{-7.5f,-.5f,.85f,.6f},
        {5,2.5f,.65f,.5f},{-.5f,7.4f,.9f,.55f},{9.8f,1,.6f,.4f},{-4,-6,.5f,.7f}}};
    const auto pocketCandidates=profile?std::span<const std::array<float,4>>(profile->puddles):std::span<const std::array<float,4>>(pockets);
    for (const auto& p : pocketCandidates) {
        const auto center=cover.query({p[0],60,p[1]},{0,-120,0});
        bool valid=center && std::abs(center->point.y)<.5f && std::abs(center->normal.y)>.985f;
        if (valid) for (int z=-1;z<=1;++z) for (int x=-1;x<=1;++x) {
            const auto hit=cover.query({p[0]+x*p[2],60,p[1]+z*p[3]},{0,-120,0});
            if (!hit || std::abs(hit->normal.y)<.985f || std::abs(hit->point.y-center->point.y)>.035f) valid=false;
        }
        if (!valid) { ++rejected_;continue; }
        if(pockets_.size()==engine::render::worldPuddleCapacity)
            throw std::runtime_error("Surface puddle capacity exceeded");
        const float angle=static_cast<float>(pockets_.size())*2.39996323f;
        pockets_.push_back({{center->point.x,center->point.y,center->point.z},
            {p[2],p[3]},{std::cos(angle),std::sin(angle)}});
        rainTargets_.push_back({{p[0],p[1]},{p[2],p[3]}});
    }
}
float OutdoorSurfaces::impactWater(glm::vec3 point,glm::vec3 normal,const engine::render::WorldEnvironmentLighting& e) const {
    return impactWaterQuery(e)(point,normal);
}
RainSurfaceImpacts::WaterQuery OutdoorSurfaces::impactWaterQuery(
    const engine::render::WorldEnvironmentLighting& e) const {
    const bool enabled=e.enabled && std::isfinite(e.surfaceWetness) && e.surfaceWetness>0 && !engine::env::flagEnabled("PHLOSION_DISABLE_SURFACE_WEATHER") &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_PUDDLES");
    return [this,enabled,puddleAmount=e.puddleAmount](glm::vec3 point,glm::vec3 normal) {
        if (!enabled || !std::isfinite(puddleAmount) || puddleAmount<=.02f ||
            !std::isfinite(point.x)||!std::isfinite(point.y)||!std::isfinite(point.z)||
            !std::isfinite(normal.y)||std::abs(normal.y)<.985f) return 0.f;
        float coverage=0;
        for(const auto& pocket:pockets_)
            coverage=std::max(coverage,engine::render::worldPuddleCoverage(pocket,{point.x,point.y,point.z},normal.y));
        return coverage*engine::render::worldPuddleFill(puddleAmount);
    };
}
engine::render::WorldEnvironmentLighting OutdoorSurfaces::materialEnvironment(
    const engine::render::WorldEnvironmentLighting& e) const {
    auto out=e;out.surfaceWeatherEnabled=e.enabled && !engine::env::flagEnabled("PHLOSION_DISABLE_SURFACE_WEATHER");
    out.weatherShelters=shelters_;
    out.puddles={};
    if(!engine::env::flagEnabled("PHLOSION_DISABLE_PUDDLES"))
        std::copy(pockets_.begin(),pockets_.end(),out.puddles.begin());
    if (e.enabled && !engine::env::flagEnabled("CYBERPUNK_DISABLE_REFLECTION_RESPONSE")) {
        out.reflectionResponse={1.2f,1.3f,0,1};
        out.reflectionResponseWeight=1;
        out.reflectionAlbedoF90=true;
    }
    return out;
}
nlohmann::json OutdoorSurfaces::state(const engine::render::WorldEnvironmentLighting& e) const {
    const bool enabled=e.enabled && std::isfinite(e.surfaceWetness) && e.surfaceWetness>0 && !engine::env::flagEnabled("PHLOSION_DISABLE_SURFACE_WEATHER") &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_PUDDLES");
    return {{"enabled",!engine::env::flagEnabled("PHLOSION_DISABLE_SURFACE_WEATHER")},
        {"puddles_enabled",!engine::env::flagEnabled("PHLOSION_DISABLE_PUDDLES")},
        {"puddles",pockets_.size()},{"rejected_puddles",rejected_},{"shelters",shelterCount_},
        {"visible_amount",enabled?e.puddleAmount:0},
        {"reflection_mode","shared-surface-ssr-probes"}};
}
} // namespace cyberpunk::environment
