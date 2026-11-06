#define SDL_MAIN_HANDLED
#include "game/environment/SandstormProfile.h"
#include "game/environment/WorldEnvironment.h"
#include "game/environment/OutskirtLighting.h"
#include <SDL.h>
#include "engine/render/WeatherParticles.h"
#include "game/environment/StormAudio.h"
#include "game/environment/OutdoorDust.h"
#include <fstream>
#include <iostream>
#include <limits>
#include <nlohmann/json.hpp>
using namespace cyberpunk::environment;
using namespace engine::render;
namespace {
void check(bool ok,const char* text){if(!ok)throw std::runtime_error(text);}
bool near(double a,double b){return std::abs(a-b)<1e-5*std::max({1.,std::abs(a),std::abs(b)});}
template<class F> void rejects(F f){bool rejected=false;try{f();}catch(const std::exception&){rejected=true;}check(rejected,"Invalid storm input accepted");}
}
int main(int argc,char** argv)try {
    check(argc==2,"Expected prepared profile");
    const SandstormProfile profile(argv[1]);
    for(float hour:{0.f,5.f,6.5f,12.f,17.5f,20.f,24.f}) {
        WorldEnvironmentLighting e;e.enabled=true;e.timeOfDayHours=hour;e.blowingDustWeight=1;
        profile.atmosphere(e);validateSkySettings(e.sky);
        check(near(e.sky.turbidity,14)&&near(e.hazeDensity,.1)&&near(e.hazeBaseHeight,500)&&
              e.hazeHeightFalloff==0,"Source storm atmosphere values");
        check(near(e.sky.horizonMinimum,.15)&&near(e.sky.horizonFalloff,.01),"Storm horizon");
        check(e.cloudCoverage==0&&e.clouds.inVsOut==1,"Disabled volumetric cloud coverage");
        WorldDisplaySettings display;profile.display(display,hour,1);
        check(near(display.lowPercentile,.02)&&near(display.highPercentile,.95)&&
              near(display.centerWeight,-3)&&near(display.compensationEV,1),"Source histogram semantics");
        check(near(display.heatHaze.strength,.4)&&near(display.heatHaze.startDistance,60)&&
              near(display.heatHaze.maxDistance,500),"Storm heat haze settings");
        check(near(display.minEV,-8)&&near(display.speedDown,7)&&near(display.speedUp,8),"Source exposure adaptation");
        WorldPrecipitationLightingView fog;fog.environment=e;profile.fog(fog);
        check(near(fog.range,64)&&near(fog.absorption,.5),"Storm fog range");
        check(near(profile.value("VolumetricFogAreaSettings","globalLightAnisotropy",hour)[0],.65),"Prepared fog phase remains intact");
        check(near(fog.environment.localHazeAnisotropy,.35),"Playable storm global fog phase");
        check(fog.distantFog.weight==1&&near(fog.distantFog.start,120),"Storm distant fog");
        check(near(profile.value("WindAreaSettings","strength",hour)[0],20)&&
              near(profile.value("WindAreaSettings","direction",hour)[1],1),"Authored storm wind");
        check(near(fog.medium.albedoTint[0],.915*.2)&&near(fog.medium.albedoTint[1],.7869*.2),
              "Fog HDR authoring alpha missing");
    }
    {
        WorldEnvironmentLighting e;e.enabled=true;e.timeOfDayHours=5;e.blowingDustWeight=.5f;
        profile.atmosphere(e);
        check(near(e.globalSpecularTint[0],.5+.65*.6*.5)&&
              near(e.globalSpecularTint[1],.5+.769*.6*.5)&&
              near(e.globalSpecularTint[2],.8),"Directional specular weather blend");
        WorldPrecipitationLightingView fog;fog.environment=e;fog.environment.localHazeAnisotropy=.25f;
        profile.fog(fog);
        check(near(fog.environment.localHazeAnisotropy,.30),"Fog phase must blend once");
    }
    // The source HDR unit jump used to stop exposure down until 0..1 battle
    // effects became black. Qualify the actual shared weather snapshots over
    // the whole day and partial weather blends, not just isolated profile math.
    for(int step=0;step<96;++step) {
        const float hour=step*.25f;
        WorldEnvironment clear;clear.configure("noon");clear.scrub(hour-12);
        clear.configureWeather("clear");clear.configureRainIntensity(0);
        const auto baseline=clear.snapshot();
        for(float weight:{0.f,.25f,.5f,1.f}) {
            auto mixed=baseline;mixed.blowingDustWeight=weight;profile.atmosphere(mixed);
            for(float c:mixed.sunRadiance)check(c>=0&&c<=6,"Storm sun escaped normalized scene units");
            for(float c:mixed.sky.domeColor)check(c>=0&&c<=20,"Storm sky escaped normalized scene units");
            WorldDisplaySettings display;display.minEV=.75f;display.maxEV=8;
            const auto limits=display;profile.display(display,hour,weight);
            check(display.minEV==limits.minEV&&display.maxEV==limits.maxEV&&
                  display.compensationEV==limits.compensationEV,"Weather changed scene exposure domain");
            if(weight==0)check(mixed.sunRadiance==baseline.sunRadiance&&mixed.sky.domeColor==baseline.sky.domeColor,
                              "Inactive storm changed clear lighting");
        }
    }
    WorldDisplaySettings original,zero=original;profile.display(zero,12,0);
    check(zero==original,"Inactive profile changed display");
    rejects([&]{profile.display(zero,12,-.1f);});
    rejects([&]{profile.display(zero,std::numeric_limits<float>::quiet_NaN(),1);});
    {
        auto text=nlohmann::json::parse(std::ifstream(argv[1]));
        const auto path=std::filesystem::temp_directory_path()/("phlosion-storm-invalid-"+std::to_string(SDL_GetPerformanceCounter())+".json");
        struct Remove{std::filesystem::path path;~Remove(){std::error_code ec;std::filesystem::remove(path,ec);}} remove{path};
        const auto bad=[&](const nlohmann::json& j){std::ofstream(path)<<j;rejects([&]{SandstormProfile invalid(path);});};
        auto invalid=text;invalid["curves"].erase("LightAreaSettings/sunColor");bad(invalid);
        invalid=text;invalid["curves"].begin().value()["mode"]=4294967296ULL;bad(invalid);
        invalid=text;invalid["curves"].begin().value()["knots"]={{2,0,0,0,0},{1,0,0,0,0}};bad(invalid);
        invalid=text;invalid["constants"]["LightAreaSettings/sunColor"]=1;bad(invalid);
    }
    WorldEnvironment storm;storm.configure("noon");storm.configureWeather("clear");
    storm.configureRainIntensity(0);storm.transitionWeather("sandstorm",4);
    check(storm.sandstormWeight()==0&&storm.sandstormEffect().active(),"Storm entry");
    storm.advance(2,true);check(near(storm.sandstormWeight(),.5),"Storm blend");
    const auto clock=storm.sandstormEffect().seconds();
    storm.advance(100,false);check(storm.sandstormEffect().seconds()==clock&&near(storm.sandstormWeight(),.5),"Paused storm advanced");
    check(storm.snapshot(.25,true).blowingDustWeight>.5f&&storm.snapshot().blowingDustWeight==.5f,"Storm presentation mutated simulation");
    storm.advance(2,true);
    check(storm.sandstormWeight()==1&&near(storm.windMetresPerSecond()[1],-20),"Storm shared wind");
    check(storm.rainIntensity()==0&&storm.surfaceWetness()==0&&storm.puddleAmount()==0,"Storm created rain/wetness");
    storm.advance(30,true);check(storm.sandstormEffect().looping()&&storm.sandstormEffect().seconds()>=5&&storm.sandstormEffect().seconds()<7,"Storm loop");
    auto battle=storm;battle.advance(1,true);storm.advance(1,true);
    check(battle.sandstormEffect().seconds()==storm.sandstormEffect().seconds()&&battle.snapshot().precipitationWindOffset==storm.snapshot().precipitationWindOffset,"Scene copy lost storm continuity");
    storm.transitionWeather("clear",4);
    check(storm.sandstormEffect().active()&&!storm.sandstormEffect().looping(),"Storm exit deleted effect tail");
    storm.advance(1,true);const auto interrupted=storm.sandstormWeight();
    const auto tail=storm.snapshot().weatherParticles;const auto generation=storm.sandstormEffect().generation();
    storm.transitionWeather("sandstorm",4);check(storm.sandstormWeight()==interrupted,"Interrupted transition jumped");
    check(storm.sandstormEffect().generation()==generation,"Storm interruption reset its generation");
    storm.advance(1./60.,true);
    const auto resumed=storm.snapshot().weatherParticles;
    check(resumed&&tail,"Interruption lost simulation");
    unsigned survivors=0;
    for(std::size_t i=0;i<tail->emitters.size();++i)for(const auto& p:tail->emitters[i])
        if(p.age+1./60.<p.life&&std::any_of(resumed->emitters[i].begin(),resumed->emitters[i].end(),
            [&](const auto& q){return q.id==p.id;}))++survivors;
    check(survivors>10,"Interruption discarded still-living particles");
    storm.advance(4,true);storm.toggleWeatherCycle();check(storm.sandstormWeight()==1,"Cycle return jumped");
    storm.advance(4,true);check(storm.sandstormWeight()==0,"Cycle retained dry storm");
    storm.advance(30,true);check(!storm.sandstormEffect().active(),"Storm tail failed to expire");
    storm.reset();check(storm.sandstormWeight()==0&&!storm.sandstormEffect().active(),"Reset retained storm");
    {
        const auto make=[]{
            WorldEnvironment e;e.configure("noon");e.configureRainIntensity(0);
            e.configureWeather("sandstorm");e.setWeatherObserver({10,2,30},false,3);return e;
        };
        const auto equal=[](const WeatherParticleFrame& a,const WeatherParticleFrame& b){
            check(a.emitters.size()==b.emitters.size()&&a.count()==b.count(),"Particle replay count");
            for(std::size_t i=0;i<a.emitters.size();++i)for(std::size_t k=0;k<a.emitters[i].size();++k){
                const auto& x=a.emitters[i][k];const auto& y=b.emitters[i][k];
                check(x.id==y.id&&x.random==y.random&&glm::distance(x.position,y.position)<1e-4f&&
                    glm::distance(x.velocity,y.velocity)<1e-4f&&near(x.alpha,y.alpha),"Particle replay state");
            }
        };
        auto a=make(),b=make(),c=make();
        for(int i=0;i<300;++i)a.advance(1./30.,true);
        for(int i=0;i<600;++i)b.advance(1./60.,true);
        for(int i=0;i<1200;++i)c.advance(1./120.,true);
        auto af=a.snapshot().weatherParticles,bf=b.snapshot().weatherParticles,cf=c.snapshot().weatherParticles;
        check(af&&bf&&cf&&af->count()>0,"No host-owned particles");
        unsigned nearDust=0;
        for(unsigned i=0;i<6;++i)for(const auto& p:af->emitters[i])
            if(glm::distance(p.position,glm::vec3(10,-30,2))<20&&p.alpha>.01f)++nearDust;
        check(nearDust>20,"Storm leaves the player inside an empty near field");
        std::cout<<"Near storm particles within 20 m: "<<nearDust<<"\n";
        std::cout<<"Replay counts 30/60/120: "<<af->count()<<"/"<<bf->count()<<"/"<<cf->count()<<"\n";
        for(std::size_t i=0;i<af->emitters.size();++i)
            if(af->emitters[i].size()!=cf->emitters[i].size())std::cout<<"Emitter "<<i<<": "<<af->emitters[i].size()<<" vs "<<cf->emitters[i].size()<<"\n";
        equal(*af,*bf);equal(*af,*cf);
        OutdoorDust dust(std::filesystem::path(argv[1]).parent_path());
        const glm::vec3 camera(0,100,0);
        const auto overhead=glm::ortho(-100.f,100.f,-100.f,100.f,.1f,2000.f)*
            glm::lookAt(camera,glm::vec3(0),glm::vec3(0,0,-1));
        dust.build(a.snapshot(),af,camera,glm::value_ptr(overhead),3,[](glm::vec3,glm::vec3){return std::optional<RainHit>{};});
        std::vector<WorldParticleQuad> quads;dust.appendLighting(quads);
        check(!quads.empty(),"Overhead dust absent");
        for(const auto& q:quads)for(auto v:q.corners)
            check(std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z),"Overhead dust geometry is not finite");
        const auto retained=af;
        a.advance(20,false);check(a.snapshot().weatherParticles==retained,"Pause replaced particles");
        a.snapshot(.013,true);check(a.snapshot().weatherParticles==retained,"Presentation advanced particles");
        auto battle=a;
        battle.advance(1,true);check(a.snapshot().weatherParticles==retained,"Scene copy mutated source");
        a.advance(1,true);equal(*a.snapshot().weatherParticles,*battle.snapshot().weatherParticles);
        a.setWeatherObserver({10,2,30},true,3);
        a.advance(35,true);check(std::all_of(a.snapshot().weatherParticles->emitters.begin(),a.snapshot().weatherParticles->emitters.begin()+8,[](const auto& p){return p.empty();}),"Indoor dust kept spawning");
        battle.transitionWeather("clear",1);battle.advance(120,true);
        check(!battle.snapshot().weatherParticles,"Expired storm retained simulation");
        c.reset();check(!c.snapshot().weatherParticles,"Reset retained particle ownership");
    }
    {
        check(stormAudioWeights(0)==std::array<float,2>{0,0},"Calm audio has wind");
        check(stormAudioWeights(2.5f)==std::array<float,2>{0,1},"Light storm RTPC");
        check(stormAudioWeights(20)==std::array<float,2>{1,1},"Strong storm RTPC");
        rejects([]{stormAudioWeights(-1);});
        for(unsigned i=0;i<=25000;++i){
            const auto weights=stormAudioWeights(float(i)/1000);
            check(std::all_of(weights.begin(),weights.end(),[](float w){return std::isfinite(w)&&w>=0&&w<=1;}),
                "Interpolated wind produced invalid audio weight");
        }

        engine::audio::AudioMixer live,capture;
        StormAudio audio(std::filesystem::path(argv[1]).parent_path()/"audio",live,&capture);
        std::vector<float> pcm(1600),reference(1600);std::string error;
        std::vector<double> accentTimes;std::uint64_t lastAccents=0;
        float peak=0;double energy=0;std::array<std::vector<unsigned>,2> recent;
        for(unsigned tick=0;tick<60*100;++tick){
            const float intensity=tick<60*90?1.f:0.f;
            audio.advance(1./60.,intensity,tick<60*10?2.5f:20.f,tick<60*20?1.f:0.f);
            check(live.activeVoices()<=StormAudio::maxVoices,"Storm voice budget");
            check(live.render(800,pcm,&error)&&capture.render(800,reference,&error),"Storm audio render");
            check(pcm==reference,"Captured storm differs from playback mixer");
            for(float v:pcm){check(std::isfinite(v),"Nonfinite storm audio");peak=std::max(peak,std::abs(v));energy+=double(v)*v;}
            const auto state=audio.state();
            const auto counts=state["accent_selections"].get<std::array<std::uint64_t,2>>();
            const auto count=counts[0]+counts[1];
            if(count!=lastAccents){accentTimes.push_back(double(tick)/60);lastAccents=count;}
            check(counts[0]<=1,"Arrival cue repeated within one storm");
            const auto beforePause=audio.state();
            audio.advance(0,0,0,0);
            check(audio.state()==beforePause,"Paused storm changed its audio sequence");
            for(unsigned l=0;l<2;++l){
                const auto id=state["clips"][l][0].get<unsigned>();
                auto& history=recent[l];
                if(id&&(history.empty()||history.back()!=id)){
                    check(history.size()<2||history[history.size()-2]!=id,"Storm repeated one of previous two recordings");
                    history.push_back(id);
                }
            }
        }
        check(energy>1&&peak<1,"Storm silent or clipping");
        check(accentTimes.size()>=6&&accentTimes.size()<=10,"Missing or repetitive Colosseum accents");
        check(accentTimes[0]<.3&&accentTimes[1]>6&&accentTimes[1]<6.4,"Approved onset/gust timing changed");
        for(std::size_t i=2;i<accentTimes.size();++i)
            check(accentTimes[i]-accentTimes[i-1]>=11,"Colosseum sustain became a short loop");
        check(live.activeVoices()==0&&audio.gain()==0,"Silent storm retained voices");
        check(recent[0].size()>=12&&recent[1].size()>=4,"Full-length Badlands sequences did not progress");
        check(audio.state()["source"]=="badlands-wind-colosseum-sandstorm","Old background palette retained");
        for(unsigned tick=0;tick<1200;++tick){
            const float t=float(tick%240)/239;
            audio.advance(1./60.,tick<600?1.f-t:t,20*(tick<600?1.f-t:t),t);
            check(live.render(800,pcm,&error)&&capture.render(800,reference,&error),"Transition audio render");
            check(pcm==reference&&live.activeVoices()<=StormAudio::maxVoices,"Transition audio capture or voice budget");
        }
        check(audio.state()["accent_selections"][0].get<unsigned>()==2,"New storm did not rearm arrival cue");
        audio.advance(0,1,20,1); // paused updates preserve valid gains
        for(unsigned tick=0;tick<12;++tick)audio.advance(1,1,20,1); // exact crossfade endpoints

        std::cout<<"PASS blended storm audio RTPC/crossfade/avoid-two/shelter/reset/arrival/sparse accents/pause, peak "<<peak<<"\n";
    }
    WorldEnvironment rain;rain.configure("noon");rain.configureRainIntensity(.4);rain.configureWeather("sandstorm");
    rain.advance(1,true);check(near(rain.rainIntensity(),.4),"Independent rain control overwritten");
    std::cout<<"PASS prepared sandstorm atmosphere/exposure/fog, malformed packages, pause/entry/exit/reset/interruption/scene continuity and independent rain\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
