#include "game/battle/presentation/BattleVfxPlugin.h"
#include <cstdlib>
#include "game/battle/BattleUtilityEffects.h"
#include <fstream>
#include <map>
#include <nlohmann/json.hpp>

using namespace cyberpunk::battle::presentation;
namespace {
struct Context { std::map<std::string,std::array<std::size_t,2>> active; std::map<std::string,std::array<float,2>> remaining; };
void record(const nlohmann::json& event) {
    const char* path=std::getenv("CYBERPUNK_FLOW_TRACE");
    if(!path || !*path)return;
    static std::string current;static std::ofstream file;
    if(current!=path){file.close();file.clear();current=path;file.open(path,std::ios::app);}
    file<<event.dump()<<'\n';file.flush();
}
bool spawn(void* p,const char* id,int phase,float x,float y,float z,float yaw,float scale) noexcept {
    ++static_cast<Context*>(p)->active[id][phase];
    static_cast<Context*>(p)->remaining[id][phase]=4;
    record({"spawn",id,phase,x,y,z,yaw,scale}); return true;
}
bool warm(void*,const char* id) noexcept {record({"prewarm",id});return true;}
bool stop(void* p,const char* id,int phase) noexcept {
    static_cast<Context*>(p)->active[id][phase]=0;record({"stop",id,phase});return true;
}
std::size_t count(void* p,const char* id,int phase) noexcept {return static_cast<Context*>(p)->active[id][phase];}
bool step(void* p,float dt) noexcept {
    auto& c=*static_cast<Context*>(p);
    for(auto& [id,times]:c.remaining)for(int phase=0;phase<2;++phase)
        if((times[phase]-=dt)<=0)c.active[id][phase]=0;
    record({"step",dt});return true;
}
bool renderFrame(void*,const BattleVfxFrame*) noexcept {
    record({"render"});
    return std::getenv("CYBERPUNK_FLOW_FAIL_RENDER")==nullptr;
}
bool environmentColor(void*,const char*,int,double,bool,BattleEnvironmentColor* out) noexcept {*out={};return true;}
void stopAll(void* p) noexcept {static_cast<Context*>(p)->active.clear();record({"stop-all"});}
std::size_t total(void* p) noexcept {
    std::size_t n=0;for(const auto& [id,phases]:static_cast<Context*>(p)->active)n+=phases[0]+phases[1];return n;
}
void destroy(void* p) noexcept {record({"destroy"});delete static_cast<Context*>(p);}
bool impact(void* p,float x,float y,float z) noexcept {return spawn(p,"impact",0,x,y,z,0,1);}
bool bite(void* p,int phase,float x,float y,float z,float yaw,float scale) noexcept {return spawn(p,"bite",phase,x,y,z,yaw,scale);}
bool confusion(void* p,int phase,float x,float y,float z,float yaw,float scale) noexcept {return spawn(p,"confusion",phase,x,y,z,yaw,scale);}
bool warmBite(void* p) noexcept {return warm(p,"bite");}
bool warmConfusion(void* p) noexcept {return warm(p,"confusion");}
bool stopBite(void* p,int phase) noexcept {return stop(p,"bite",phase);}
bool stopConfusion(void* p,int phase) noexcept {return stop(p,"confusion",phase);}
std::size_t countBite(void* p,int phase) noexcept {return count(p,"bite",phase);}
std::size_t countConfusion(void* p,int phase) noexcept {return count(p,"confusion",phase);}
}
extern "C"
#if defined(_WIN32)
__declspec(dllexport)
#else
__attribute__((visibility("default")))
#endif
bool phlosionBattleVfxPluginCreate(std::uint32_t abi,BattleVfxPluginApi* out) noexcept {
    if(abi!=battleVfxPluginAbi || !out)return false;
    *out={};out->abi=abi;out->size=sizeof(*out);out->context=new Context;
    out->spawnImpact=impact;out->spawnBite=bite;out->prewarmBite=warmBite;out->stopBite=stopBite;
    out->step=step;out->render=renderFrame;out->stopAll=stopAll;out->activeCount=total;
    out->activeBiteCount=countBite;out->destroy=destroy;out->spawnConfusion=confusion;
    out->prewarmConfusion=warmConfusion;out->stopConfusion=stopConfusion;
    out->activeConfusionCount=countConfusion;out->spawnMove=spawn;out->prewarmMove=warm;
    out->stopMove=stop;out->activeMoveCount=count;
    out->sampleMoveEnvironment=environmentColor;
    out->visitMoveAudio=[](void*,const char* id,int phase,void* user,BattleMoveAudioVisitor visitor) noexcept {
        if(phase<0 || phase>1 || !visitor)return false;
        const char* file=std::getenv("CYBERPUNK_FLOW_UTILITY_WAV");
        for(const auto* utility:cyberpunk::battle::utilityEffectIds)
            if(file && *file && phase==0 && std::string_view(id)==utility) {
                const BattleMoveAudioCueView cue{file,0,0,-1};
                return visitor(user,&cue);
            }
        return true;
    };
    return true;
}
