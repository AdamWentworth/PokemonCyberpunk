#include "game/environment/OutdoorSurfaces.h"
#include "game/environment/OutdoorProfile.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace cyberpunk::environment {
namespace {
void check(bool ok) { if (!ok) throw std::runtime_error("Surface weather resource scope failed"); }
float waterMask(float u,float v) {
    const float radius=std::hypot(u,v),angle=std::atan2(v,u);
    const float shore=.78f+.11f*std::sin(angle*3+.8f)+.07f*std::cos(angle*5-.4f)+.035f*std::sin(angle*7+1.2f);
    const float edge=std::clamp((shore-radius)/.12f,0.f,1.f);
    return edge*edge*(3-2*edge);
}
}
OutdoorSurfaces::OutdoorSurfaces(const OutdoorRain& cover,const std::string& identity)
    : key_("outskirt-weather-water-v2-"+identity) {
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
        const auto first=static_cast<std::uint32_t>(vertices_.size());
        const float angle=static_cast<float>(first/4)*2.39996323f;
        const float cosine=std::cos(angle),sine=std::sin(angle);
        pockets_.push_back({center->point,{p[2],p[3]},cosine,sine});
        rainTargets_.push_back({{p[0],p[1]},{p[2],p[3]}});
        for (auto corner : {glm::vec2(-1,-1),glm::vec2(-1,1),glm::vec2(1,1),glm::vec2(1,-1)}) {
            IRenderBackend::WorldMeshVertex v;
            v.x=p[0]+corner.x*p[2];v.y=center->point.y+.018f;v.z=p[1]+corner.y*p[3];
            v.u=(corner.x*cosine-corner.y*sine+1)*.5f;
            v.v=(corner.x*sine+corner.y*cosine+1)*.5f;
            v.r=.18f;v.g=.22f;v.b=.24f;v.ny=1;v.tx=1;
            vertices_.push_back(v);
        }
        for (auto i : {0u,1u,2u,0u,2u,3u}) indices_.push_back(first+i);
    }
    if (!pockets_.empty()) {
        std::vector<float> heights;
        for (const auto& pocket : pockets_) heights.push_back(pocket.center.y+.018f);
        std::sort(heights.begin(),heights.end());
        reflectionPlaneHeight_=heights[heights.size()/2];
    }
    for (int y=0;y<64;++y) for (int x=0;x<64;++x) {
        const float u=(x+.5f)/32-1,v=(y+.5f)/32-1;
        const auto i=static_cast<std::size_t>(y*64+x)*4;
        pixels_[i]=pixels_[i+1]=pixels_[i+2]=255;
        pixels_[i+3]=static_cast<unsigned char>(std::lround(waterMask(u,v)*255));
    }
}
float OutdoorSurfaces::impactWater(glm::vec3 point,glm::vec3 normal,const engine::render::WorldEnvironmentLighting& e) const {
    return impactWaterQuery(e)(point,normal);
}
RainSurfaceImpacts::WaterQuery OutdoorSurfaces::impactWaterQuery(
    const engine::render::WorldEnvironmentLighting& e) const {
    const bool enabled=e.enabled && !engine::env::flagEnabled("PHLOSION_DISABLE_SURFACE_WEATHER") &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_PUDDLES");
    return [this,enabled,puddleAmount=e.puddleAmount](glm::vec3 point,glm::vec3 normal) {
        if (!enabled || !std::isfinite(puddleAmount) || puddleAmount<=.02f ||
            !std::isfinite(point.x)||!std::isfinite(point.y)||!std::isfinite(point.z)||
            !std::isfinite(normal.y)||std::abs(normal.y)<.985f) return 0.f;
        for (const auto& pocket : pockets_) {
            const float x=(point.x-pocket.center.x)/pocket.extent.x,z=(point.z-pocket.center.z)/pocket.extent.y;
            if (std::abs(x)>1||std::abs(z)>1||std::abs(point.y-pocket.center.y)>.035f) continue;
            return waterMask(x*pocket.cosine-z*pocket.sine,x*pocket.sine+z*pocket.cosine)*
                std::clamp((puddleAmount-.02f)/.45f,0.f,1.f);
        }
        return 0.f;
    };
}
engine::render::WorldEnvironmentLighting OutdoorSurfaces::materialEnvironment(
    const engine::render::WorldEnvironmentLighting& e) const {
    auto out=e;out.surfaceWeatherEnabled=e.enabled && !engine::env::flagEnabled("PHLOSION_DISABLE_SURFACE_WEATHER");
    out.weatherShelters=shelters_;
    if (e.enabled && !engine::env::flagEnabled("CYBERPUNK_DISABLE_REFLECTION_RESPONSE")) {
        out.reflectionResponse={1.2f,1.3f,0,1};
        out.reflectionResponseWeight=1;
        out.reflectionAlbedoF90=true;
    }
    return out;
}
IRenderBackend::WorldTextureData OutdoorSurfaces::texture(const engine::render::WorldEnvironmentLighting& e) const {
    IRenderBackend::WorldTextureData t;
    t.key=t.cacheKey="outskirt-weather-water-mask-v2";t.width=t.height=64;t.rgba=pixels_.data();
    t.wrapS=t.wrapT=33071;t.alphaMode=2;t.materialMode=2;t.textureSrgb=0;
    t.metallicFactor=0;t.roughnessFactor=.16f;
    t.environment=materialEnvironment(e);t.environment.waterSurface=true;
    t.environment.reflectionResponseWeight=0;
    t.environment.surfaceWetness=1;t.environment.surfaceAbsorption=0;
    t.vertexColorMulA=std::clamp((e.puddleAmount-.02f)/.45f,0.f,1.f)*.60f;
    return t;
}
void OutdoorSurfaces::prewarm(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope) const {
    if (vertices_.empty()) return;
    auto* scopes=dynamic_cast<IWorldResourceScope*>(&renderer);check(scopes && scopes->beginWorldResourceScope(scope));
    const auto t=texture();renderer.prewarmWorldTextureData(&t);
    renderer.prewarmWorldIndexedMeshCached(key_.c_str(),vertices_.data(),vertices_.size(),indices_.data(),indices_.size());
    check(scopes->endWorldResourceScope());
}
void OutdoorSurfaces::draw(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope,
    const engine::render::WorldEnvironmentLighting& e,glm::vec3 camera,const float* vp,int width,int height) {
    amount_=e.enabled && !engine::env::flagEnabled("PHLOSION_DISABLE_SURFACE_WEATHER") &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_PUDDLES") ? e.puddleAmount : 0;
    if (amount_<=.02f || vertices_.empty()) return;
    auto* scopes=dynamic_cast<IWorldResourceScope*>(&renderer);check(scopes && scopes->beginWorldResourceScope(scope));
    auto t=texture(e);t.cameraPosX=camera.x;t.cameraPosY=camera.y;t.cameraPosZ=camera.z;
    renderer.drawWorldIndexedMeshTexturedCached(key_.c_str(),vertices_.data(),vertices_.size(),indices_.data(),indices_.size(),&t,vp,width,height);
    check(scopes->endWorldResourceScope());
}
nlohmann::json OutdoorSurfaces::state() const {
    return {{"enabled",!engine::env::flagEnabled("PHLOSION_DISABLE_SURFACE_WEATHER")},
        {"puddles_enabled",!engine::env::flagEnabled("PHLOSION_DISABLE_PUDDLES")},
        {"puddles",vertices_.size()/4},{"rejected_puddles",rejected_},{"shelters",shelterCount_},
        {"visible_amount",amount_},{"reflection_plane_y",reflectionPlaneHeight_}};
}
} // namespace cyberpunk::environment
