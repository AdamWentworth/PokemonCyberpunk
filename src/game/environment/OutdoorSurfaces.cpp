#include "game/environment/OutdoorSurfaces.h"
#include "game/environment/OutdoorProfile.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <fstream>
#include <bit>
#include <iomanip>
#include <sstream>
#include <filesystem>

namespace cyberpunk::environment {
namespace {
std::string wetRead(const std::filesystem::path& p) {
    if(!std::filesystem::is_regular_file(p)||std::filesystem::file_size(p)>16000000)
        throw std::runtime_error("Missing or oversized wet-surface package: "+p.string());
    std::ifstream stream(p,std::ios::binary);return {std::istreambuf_iterator<char>(stream),{}};
}
std::string wetFingerprint(std::span<const unsigned char> data) {
    std::uint64_t hash=14695981039346656037ull;
    for(auto b:data){hash^=b;hash*=1099511628211ull;}
    std::ostringstream out;out<<std::hex<<std::setfill('0')<<std::setw(16)<<hash;return out.str();
}
}
OutdoorSurfaces::OutdoorSurfaces(const OutdoorRain& cover,const std::string& identity):cover_(&cover) {
    const auto package=std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT))/".phlosion/wet-surfaces/v1";
    const auto manifest=nlohmann::json::parse(wetRead(package/"wet.json"));
    if(manifest.at("schema")!="cyberpunk.wet-surfaces/v1"||manifest.at("sampling")!="linear-rgba8-repeat"||
       manifest.at("masks").size()!=3)throw std::runtime_error("Unsupported wet-surface package");
    constexpr std::array<const char*,3> names{"raindrops_mask.rgba","rainleaks_mask.rgba","rainripples_mask.rgba"};
    for(unsigned i=0;i<3;++i) {
        const auto& entry=manifest.at("masks").at(i);auto& mask=masks_[i];
        mask.size=i?1024:512;
        if(entry.at("file")!=names[i]||entry.at("width")!=mask.size||entry.at("height")!=mask.size||
           entry.at("levels")!=(i?11:10))throw std::runtime_error("Invalid wet-surface mask shape");
        const auto bytes=wetRead(package/names[i]);mask.bytes.assign(bytes.begin(),bytes.end());
        const auto hash=wetFingerprint(mask.bytes);
        if(entry.at("bytes")!=mask.bytes.size()||entry.at("fnv64")!=hash)throw std::runtime_error("Wet-surface mask integrity");
        mask.key="wet-surfaces/v1/"+std::string(names[i])+"/"+hash;
        std::size_t offset=0;
        for(int size=mask.size;size>=1;size/=2) {
            if(offset+std::size_t(size)*size*4>mask.bytes.size())throw std::runtime_error("Truncated wet mask mip");
            mask.mips.push_back({mask.bytes.data()+offset,size,size});offset+=std::size_t(size)*size*4;
        }
        if(offset!=mask.bytes.size())throw std::runtime_error("Trailing wet mask bytes");
    }
    fields_.resize(fieldSize*fieldSize*3*4);
    // Actual closed geometry, not canopy rectangles. The open canopy remains
    // governed by the raster rain maps. Empty vehicle/water tiles are explicit.
    for(unsigned z=0;z<fieldSize;++z)for(unsigned x=0;x<fieldSize;++x) {
        const glm::vec3 horizontal(float(x)-63.5f,0,float(z)-63.5f);
        const auto roof=cover.query(horizontal+glm::vec3(0,60,0),{0,-120,0});
        if(!roof||roof->point.y<2)continue;
        std::uint32_t bits=0;
        for(unsigned layer=0;layer<32;++layer) {
            const glm::vec3 p=horizontal+glm::vec3(0,float(layer)-7.5f,0);
            if(p.y>=roof->point.y)continue;
            const auto floor=cover.query(p,{0,-64,0});
            if(!floor||floor->point.y< -7.5f)continue;
            bool enclosed=true;
            for(const auto& direction:std::array<glm::vec3,4>{{{64,0,0},{-64,0,0},{0,0,64},{0,0,-64}}})
                if(!cover.query(p,direction)){enclosed=false;break;}
            if(enclosed)bits|=std::uint32_t(1)<<layer;
        }
        const auto at=(std::size_t(z)*fieldSize*3+x)*4;
        for(unsigned c=0;c<4;++c)fields_[at+c]=static_cast<unsigned char>(bits>>(8*c));
    }
    fieldKey_="wet-surfaces/fields/"+identity+"/"+wetFingerprint(fields_);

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
    const bool enabled=e.enabled && !engine::env::flagEnabled("PHLOSION_DISABLE_SURFACE_WEATHER") &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_PUDDLES");
    return [this,enabled,puddleAmount=e.puddleAmount](glm::vec3 point,glm::vec3 normal) {
        if(!enabled||!std::isfinite(puddleAmount)||puddleAmount<=0||
           !std::isfinite(point.x)||!std::isfinite(point.y)||!std::isfinite(point.z)||
           !std::isfinite(normal.x)||!std::isfinite(normal.y)||!std::isfinite(normal.z)||normal.y<=.96f)return 0.f;
        const auto& mask=masks_[0];
        const auto bytes=std::span<const unsigned char>(mask.bytes.data(),std::size_t(mask.size)*mask.size*4);
        const auto sample=[&](double scale) {
            return engine::render::worldWetMaskChannel(bytes,mask.size,mask.size,point.x/scale,-point.z/scale,3);
        };
        const float fine=sample(5),coarse=sample(25);
        // Exposure can only reduce water. Texture-dry points need no shelter rays.
        if(engine::render::worldWetPuddle(fine,coarse,normal.y,puddleAmount)[1]<=0)return 0.f;
        const float exposure=wetExposure(point,normal);
        return engine::render::worldWetPuddle(fine,coarse,normal.y,puddleAmount*exposure)[1];
    };
}
engine::render::WorldEnvironmentLighting OutdoorSurfaces::materialEnvironment(
    const engine::render::WorldEnvironmentLighting& e) const {
    auto out=e;out.surfaceWeatherEnabled=e.enabled && !engine::env::flagEnabled("PHLOSION_DISABLE_SURFACE_WEATHER");
    out.weatherShelters=shelters_;
    out.puddles={};
    if(engine::env::flagEnabled("PHLOSION_DISABLE_PUDDLES"))out.puddleAmount=0;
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
        {"reflection_mode","shared-surface-ssr-probes"},{"wet_material","source-texture-v1"},{"physical_puddles","two-scale-mask"}};
}

IRenderBackend::WorldTextureData OutdoorSurfaces::wetTexture(unsigned index) const {
    IRenderBackend::WorldTextureData out;
    out.textureSrgb=0;out.wrapS=out.wrapT=10497;out.linearMipSampling=index<3?2u:1u;
    if(index<3) {
        const auto& m=masks_[index];out.key=out.cacheKey=m.key.c_str();out.rgba=m.bytes.data();
        out.width=out.height=m.size;out.mipLevels=m.mips.data();out.mipLevelCount=static_cast<unsigned>(m.mips.size());
    } else {
        out.key=out.cacheKey=fieldKey_.c_str();out.rgba=fields_.data();out.width=fieldSize*3;out.height=fieldSize;
        out.wrapS=out.wrapT=33071;
    }
    return out;
}
void OutdoorSurfaces::prewarm(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope) const {
    auto& scopes=dynamic_cast<IWorldResourceScope&>(renderer);
    if(!scopes.beginWorldResourceScope(scope))throw std::runtime_error("Wet-surface prewarm admission");
    try{for(unsigned i=0;i<4;++i){const auto t=wetTexture(i);renderer.prewarmWorldTextureData(&t);}}
    catch(...){scopes.endWorldResourceScope();throw;}
    if(!scopes.endWorldResourceScope())throw std::runtime_error("Wet-surface prewarm failed");
}
void OutdoorSurfaces::bind(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope,
    const engine::render::WorldEnvironmentLighting& e,const engine::render::WorldTemporalView& camera) const {
    auto& wet=dynamic_cast<engine::render::IWorldWetSurfaces&>(renderer);
    if(!e.enabled||engine::env::flagEnabled("PHLOSION_DISABLE_SURFACE_WEATHER")||!cover_->surfaceRainMap().ready()){
        wet.bindWorldWetSurfaces(nullptr);return;
    }
    engine::render::WorldWetSurfaceView view;view.owner=scope;view.view=camera;view.view.frame=++wetFrame_;
    view.interior={-64,-64,1,float(fieldSize)};view.interiorHeight={-8,1,32,0};
    view.vehicle={-6,-6,12,0};view.water={-64,-64,128,-64};
    for(unsigned i=0;i<4;++i)view.textures[i]=wetTexture(i);
    view.rainMap=dynamic_cast<engine::render::IWorldRainMap&>(renderer).worldRainMapTexture(scope);
    view.cascades=cover_->surfaceRainMap().published();
    auto& scopes=dynamic_cast<IWorldResourceScope&>(renderer);
    if(!scopes.beginWorldResourceScope(scope))throw std::runtime_error("Wet-surface view admission");
    try{wet.bindWorldWetSurfaces(&view);}catch(...){scopes.endWorldResourceScope();throw;}
    if(!scopes.endWorldResourceScope())throw std::runtime_error("Wet-surface view failed");
}
float OutdoorSurfaces::wetExposure(glm::vec3 point,glm::vec3 normal) const {
    using namespace engine::render;
    const auto offset=point+normal*.5f;
    const glm::vec2 grid(offset.x+64,offset.z+64),frac=glm::fract(grid);
    const int layer=int(std::floor(offset.y+8));
    const auto interior=[&](int x,int z) {
        if(x<0||z<0||x>=int(fieldSize)||z>=int(fieldSize)||layer<0||layer>=32)return 0.f;
        const auto at=(std::size_t(z)*fieldSize*3+x)*4;
        std::uint32_t bits=0;for(unsigned i=0;i<4;++i)bits|=std::uint32_t(fields_[at+i])<<(8*i);
        return float((bits>>layer)&1u);
    };
    const int gx=int(std::floor(grid.x))-1,gz=int(std::floor(grid.y))-1;
    float mask=1-std::lerp(std::lerp(interior(gx,gz),interior(gx+1,gz),frac.x),
                          std::lerp(interior(gx,gz+1),interior(gx+1,gz+1),frac.x),frac.y);
    if(mask<=0)return 0;
    auto cascades=cover_->surfaceRainMap().published();
    if(!cover_->surfaceRainMap().ready())cascades={WorldRainMap::Published{{-10,-10},20.f/2048,true},
                                                  WorldRainMap::Published{{-100,-100},200.f/2048,true}};
    const auto sample=[&](glm::vec3 p,bool compare) {
        for(const auto& cascade:cascades) {
            const glm::vec2 uv=(glm::vec2(p.x,p.z)-glm::vec2(cascade.origin[0],cascade.origin[1]))/(cascade.step*2048);
            if(uv.x<=0||uv.y<=0||uv.x>=1||uv.y>=1)continue;
            const glm::vec2 xy=uv*2048.f-.5f,f=glm::fract(xy);
            const auto tap=[&](int x,int z) {
                const float wx=cascade.origin[0]+(std::clamp(x,0,2047)+.5f)*cascade.step;
                const float wz=cascade.origin[1]+(std::clamp(z,0,2047)+.5f)*cascade.step;
                const auto key=std::uint64_t(std::bit_cast<std::uint32_t>(wx))<<32|std::bit_cast<std::uint32_t>(wz);
                auto found=rainDepthCache_.find(key);
                float depth;
                if(found!=rainDepthCache_.end()) {
                    depth=found->second.depth;
                    rainDepthRecency_.splice(rainDepthRecency_.end(),rainDepthRecency_,found->second.recent);
                }
                else {
                    const auto hit=cover_->query({wx,8000,wz},{0,-16000,0});
                    depth=hit?(8000.f-hit->point.y)/16000.f:1.f;
                    if(rainDepthCache_.size()>=65536) {
                        auto oldest=rainDepthRecency_.begin();rainDepthCache_.erase(*oldest);*oldest=key;
                        rainDepthRecency_.splice(rainDepthRecency_.end(),rainDepthRecency_,oldest);
                        rainDepthCache_.emplace(key,RainDepthSample{depth,oldest});
                    } else {
                        rainDepthRecency_.push_back(key);
                        rainDepthCache_.emplace(key,RainDepthSample{depth,std::prev(rainDepthRecency_.end())});
                    }
                }
                return compare?((8000.f-p.y)/16000.f<=depth?1.f:0.f):depth;
            };
            const int x=int(std::floor(xy.x)),z=int(std::floor(xy.y));
            return std::lerp(std::lerp(tap(x,z),tap(x+1,z),f.x),std::lerp(tap(x,z+1),tap(x+1,z+1),f.x),f.y);
        }
        return 1.f;
    };
    const float distance=offset.y+8000-sample(offset,false)*16000;
    if(distance<0)return mask;
    std::uint32_t hash=std::uint32_t(int(std::floor(offset.x*100)))*1597334677u^
        std::uint32_t(int(std::floor(-offset.z*100)))*3812015801u;
    hash^=hash>>16;hash*=2146121005u;hash^=hash>>15;hash*=2221713035u;hash^=hash>>16;
    const glm::vec3 rotation=glm::vec3(hash&1023u,(hash>>10)&1023u,(hash>>20)&1023u)/511.5f-glm::vec3(1);
    float visible=0;
    for(const auto& poisson:std::array<glm::vec2,4>{{{.5857539f,-.01466949f},{.2023499f,-.1068985f},
                                                   {.991432f,.09448081f},{.34052f,-.45828f}}}) {
        const auto delta=(distance*poisson*glm::vec2(rotation.x,rotation.y)+poisson*glm::vec2(rotation.z,rotation.x))*.05f;
        visible+=sample(offset+glm::vec3(delta.x,0,-delta.y),true);
    }
    return mask*visible*.25f;
}
} // namespace cyberpunk::environment
