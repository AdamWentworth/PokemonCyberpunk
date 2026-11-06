#pragma once
#include "game/environment/RainHybridExperiment.h"
#include <map>

namespace cyberpunk::environment {
struct RainImpactRegion { glm::vec2 center{},halfExtent{}; };

// Surface rain is sampled in world cells, independently of the visual drop cards.
// Only the current lifetime window is evaluated, including after a clock jump.
class RainSurfaceImpacts {
public:
    static constexpr std::size_t maxSolid=64,maxWater=32,maxQueries=4096,maxCache=4096;
    struct Frame {
        std::vector<engine::render::RainImpact> solid,water;
        std::size_t queries=0,cached=0,waterQueries=0;
    };
    using WaterQuery=std::function<float(glm::vec3,glm::vec3)>;
    Frame build(const engine::render::WorldEnvironmentLighting& e,glm::vec3 camera,std::uint64_t generation,
        const engine::render::RainCoverQuery& cover,std::span<const RainImpactRegion> /*legacyRegions*/,
        const WaterQuery& water,const RainHybridExperiment& settings) {
        Frame frame;
        const auto sampleWater=[&](glm::vec3 p,glm::vec3 n){++frame.waterQueries;return water(p,n);};
        if(!std::isfinite(e.precipitationSeconds)||e.precipitationSeconds<0||e.precipitationSeconds>8192 ||
            !std::isfinite(e.rainIntensity)||!std::isfinite(camera.x)||!std::isfinite(camera.y)||!std::isfinite(camera.z)||
            glm::length(camera)>1000000.f||!cover||!water) return frame;
        const bool older=generation&&generation_&&generation<generation_;
        if(!e.enabled) {if(!older){cache_.clear();seconds_=-1;}return frame;}
        const bool reset=!older&&(seconds_<0||generation!=generation_||seed_!=e.precipitationSeed||
            (generation==0&&e.precipitationSeconds<seconds_));
        const double previous=seconds_;
        if(reset) {cache_.clear();seconds_=e.precipitationSeconds;generation_=generation;seed_=e.precipitationSeed;}
        else if(!older) seconds_=std::max(seconds_,e.precipitationSeconds);
        const double longest=std::max(settings.lifetime,settings.waterLifetime);
        for(auto it=cache_.begin();it!=cache_.end();) {
            if(seconds_-it->second.born>longest) it=cache_.erase(it);else ++it;
        }
        const float intensity=std::clamp(e.rainIntensity,0.f,1.f);
        const auto sample=[&](int kind,int x,int z,glm::vec2 center,glm::vec2 halfExtent,float rate,float lifetime) {
            const auto cell=hash(static_cast<std::uint32_t>(x)*73856093u ^ static_cast<std::uint32_t>(z)*19349663u ^
                static_cast<std::uint32_t>(kind)*83492791u ^ seed_);
            const double offset=random(cell);
            const int last=static_cast<int>(std::floor(seconds_*rate-offset));
            for(int tick=last;tick>=(seconds_-lifetime)*rate-offset;--tick) {
                const double born=(tick+offset)/rate,age=seconds_-born;
                const auto id=hash(cell^hash(static_cast<std::uint32_t>(tick)));
                float strength=0;
                const auto point=center+glm::vec2(random(id+1)*2-1,random(id+2)*2-1)*halfExtent;
                if(glm::length(point-glm::vec2(camera.x,camera.z))>10) continue;
                const Key key{kind,x,z,tick};
                auto found=cache_.find(key);
                std::optional<engine::render::RainHit> hit;
                if(found!=cache_.end()) {hit=found->second.hit;strength=found->second.strength;}
                else {
                    if(!reset && born<=previous)continue;
                    strength=std::clamp((intensity-random(id+17))/.08f,0.f,1.f);
                    if(strength==0)continue;
                    if(frame.queries>=maxQueries) continue;
                    ++frame.queries;
                    hit=cover({point.x,256,point.y},{0,-512,0});
                    if(cache_.size()>=maxCache) cache_.erase(cache_.begin());
                    cache_.emplace(key,Entry{born,hit,strength});
                }
                if(!hit || !std::isfinite(hit->fraction)||hit->fraction<0||hit->fraction>1 || !std::isfinite(hit->point.x)||!std::isfinite(hit->point.y)||!std::isfinite(hit->point.z)||
                    !std::isfinite(hit->normal.x)||!std::isfinite(hit->normal.y)||!std::isfinite(hit->normal.z)||
                    glm::dot(hit->normal,hit->normal)<.001f||glm::length(hit->point-camera)>12) continue;
                auto normal=glm::normalize(hit->normal);if(normal.y<0) normal=-normal;
                if(normal.y<.4f) continue;
                if(kind==0 && !hit->spawnImpact) continue;
                const float wet=std::clamp(sampleWater(hit->point,normal),0.f,1.f);
                // Puddles own their events; no duplicate hard-surface response.
                if(kind==0 && (!hit->spawnImpact||wet>0)) continue;
                if(kind!=0 && wet<=.02f) continue;
                auto& output=kind==0?frame.solid:frame.water;
                output.push_back({hit->point,normal,age,id,kind==0?0.f:wet,strength});
            }
        };
        const auto origin=glm::ivec2(glm::floor(glm::vec2(camera.x,camera.z)/2.f));
        for(int z=-5;z<=5;++z) for(int x=-5;x<=5;++x) {
            const auto cell=origin+glm::ivec2(x,z);
            sample(0,cell.x,cell.y,(glm::vec2(cell)+.5f)*2.f,{1,1},settings.solidRate*4,settings.lifetime);
            sample(1,cell.x,cell.y,(glm::vec2(cell)+.5f)*2.f,{1,1},settings.waterRate*4,settings.waterLifetime);
        }
        const auto trim=[&](auto& entries,std::size_t limit) {
            std::sort(entries.begin(),entries.end(),[&](const auto& a,const auto& b) {
                const float da=glm::length(a.point-camera),db=glm::length(b.point-camera);
                return da==db?a.id<b.id:da<db;
            });
            if(entries.size()>limit) entries.resize(limit);
        };
        trim(frame.solid,maxSolid);trim(frame.water,frame.water.size());
        // Test expensive shoreline exposure in distance order, stopping once the
        // same nearest valid ring set is full. Unselected candidates keep their
        // birth/collision history but need no ring-perimeter evaluation.
        const float reach=settings.waterRadius*1.2f+settings.waterLifetime*settings.waterGrowth+.01f;
        std::size_t accepted=0;
        for(std::size_t i=0;i<frame.water.size()&&accepted<maxWater;++i) {
            const auto hit=frame.water[i];bool inside=true;
            for(int edge=0;edge<12;++edge) {
                const float angle=edge*6.283185307f/12;
                if(sampleWater(hit.point+glm::vec3(std::cos(angle)*reach,0,std::sin(angle)*reach),hit.normal)<=.02f) {
                    inside=false;break;
                }
            }
            if(inside)frame.water[accepted++]=hit;
        }
        frame.water.resize(accepted);frame.cached=cache_.size();return frame;
    }
private:
    static std::uint32_t hash(std::uint32_t v) { v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;return v^(v>>16); }
    static float random(std::uint32_t v) {return (hash(v)&0x00ffffffu)/16777216.f;}
    using Key=std::array<int,4>;
    struct Entry {double born;std::optional<engine::render::RainHit> hit;float strength;};
    std::map<Key,Entry> cache_;
    double seconds_=-1;
    std::uint64_t generation_=0;
    std::uint32_t seed_=0;
};
}
