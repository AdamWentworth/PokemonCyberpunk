#define SDL_MAIN_HANDLED
#include "game/environment/WorldEnvironment.h"
#include "game/environment/WeatherAudio.h"
#include "game/environment/OutdoorSurfaces.h"
#include <SDL.h>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
using namespace cyberpunk::environment;
#define CHECK(x) do {if(!(x))throw std::runtime_error(std::to_string(__LINE__)+": " #x);}while(false)
void setEnvironment(const char* name,const std::string& value) {
#if defined(_MSC_VER)
    CHECK(_putenv_s(name,value.c_str())==0);
#else
    CHECK(setenv(name,value.c_str(),1)==0);
#endif
}
void capturePath(const std::string& path) { setEnvironment("PHLOSION_WEATHER_AUDIO_CAPTURE",path); }
int deviceProbe() {
    WorldEnvironment world;world.configure("noon");world.configureWeather("overcast");
    world.configureRain("heavy");
    std::array<RainSoundSource,4> sources{{{1,RainSound::Roof,{4,3,0},16},{2,RainSound::Roof,{-4,3,0},16},
        {3,RainSound::Drip,{3,0,0},12},{4,RainSound::Drip,{-3,0,0},12}}};
    WeatherAudioFrame frame{{},{1,0,0},sources};
    WeatherAudio audio(true);audio.advance(1./60,world.snapshot(),0,true,world.rainSnapshot().profile.audio,frame);
    CHECK(audio.state()["device_ready"]);
    CHECK(std::string(SDL_GetCurrentAudioDriver())!="dummy");
    std::size_t maximumQueue=0;
    auto previous=SDL_GetPerformanceCounter();const double frequency=static_cast<double>(SDL_GetPerformanceFrequency());
    for (int tick=0;tick<240;++tick) {
        if (tick==120) {
            audio.suspend();CHECK(audio.state()["queued_frames"]==0);
            SDL_Delay(200);previous=SDL_GetPerformanceCounter();
        }
        SDL_Delay(tick==60?60:tick==180?90:16);
        const auto current=SDL_GetPerformanceCounter();
        frame.right=tick>=60?glm::vec3(-1,0,0):glm::vec3(1,0,0);frame.indoors=tick>=180;
        audio.advance((current-previous)/frequency,world.snapshot(),tick>=180?1.f:0.f,true,world.rainSnapshot().profile.audio,frame);
        previous=current;
        maximumQueue=std::max(maximumQueue,audio.state()["queued_frames"].get<std::size_t>());
    }
    auto report=audio.state();report["driver"]=SDL_GetCurrentAudioDriver();report["maximum_queue_frames"]=maximumQueue;
    std::cout<<report.dump()<<'\n';
    CHECK(report["queue_underruns"]==0 && maximumQueue<=8000 && report["voices"]==11);
    audio.reset();return 0;
}
int main(int argc,char** argv) try {
    if (argc==2 && std::string(argv[1])=="--device-probe") return deviceProbe();
    const bool preparedSurfaces=argc==2 && std::string(argv[1])=="--prepared-surfaces";
    if(argc!=1 && !preparedSurfaces) return 2;
    WorldEnvironment wet;wet.configure("noon");wet.configureWeather("overcast");
    CHECK(wet.surfaceWetness()==0 && wet.puddleAmount()==0);
    wet.advance(12,true);
    CHECK(std::abs(wet.surfaceWetness()-1)<1e-10 && std::abs(wet.puddleAmount()-.3)<1e-10);
    const auto before=wet.snapshot();wet.advance(10,false);
    CHECK(wet.snapshot().surfaceWetness==before.surfaceWetness && wet.snapshot().puddleAmount==before.puddleAmount);
    CHECK(wet.snapshot(.25,true).puddleAmount>before.puddleAmount && wet.snapshot().surfaceWetness==before.surfaceWetness);
    wet.transitionWeather("clear",0);wet.advance(1,true);
    CHECK(wet.rainIntensity()==0 && wet.surfaceWetness()>0 && wet.surfaceWetness()<before.surfaceWetness);
    const auto puddles=wet.puddleAmount();wet.advance(120,true);
    CHECK(wet.surfaceWetness()==0 && wet.puddleAmount()==0 && puddles>0);
    wet.reset();CHECK(wet.surfaceWetness()==0 && wet.puddleAmount()==0);
    double referenceWet=0,referencePuddle=0;
    for (int rate : {15,30,60,144}) {
        WorldEnvironment e;e.configure("noon");e.configureWeather("cycle",417,12);
        for (int i=0;i<rate*36;++i)e.advance(1./rate,true);
        if(rate==15){referenceWet=e.surfaceWetness();referencePuddle=e.puddleAmount();}
        else {CHECK(std::abs(e.surfaceWetness()-referenceWet)<.0002);CHECK(std::abs(e.puddleAmount()-referencePuddle)<.0002);}
    }
    engine::render::WorldEnvironmentLighting e;e.enabled=true;e.surfaceWetness=.8f;
    const auto dry=engine::render::packWorldEnvironment(e);CHECK(dry[12][0]==0);
    e.surfaceWeatherEnabled=true;e.precipitationSeconds=13;
    e.weatherShelters[0]={{-2,-4,2,4},3};
    auto packet=engine::render::packWorldEnvironment(e);
    CHECK(packet.size()==19 && packet[12][0]==.8f && packet[12][3]==13 && packet[17][0]==3);
    e.surfaceWetness=std::numeric_limits<float>::quiet_NaN();
    CHECK(engine::render::packWorldEnvironment(e)[12][0]==0 && engine::render::packWorldEnvironment(e)[0][3]==1);
    engine::render::gltf::scene::GltfSceneAsset scene;scene.nodes.resize(2);scene.materials.resize(1);
    for(int i=0;i<2;++i){
        engine::render::gltf::scene::GltfScenePrimitive p;p.nodeIndex=i;p.materialIndex=0;
        for(auto point : {glm::vec3(-20,0,-20),glm::vec3(20,0,-20),glm::vec3(20,0,20),glm::vec3(-20,0,20)}){
            IRenderBackend::WorldMeshVertex v;v.x=point.x;v.z=point.z;p.vertices.push_back(v);
        }
        p.indices={0,2,1,0,3,2};scene.primitives.push_back(p);
        scene.nodes[i].defaultGlobal=glm::translate(glm::mat4(1),glm::vec3(0,i*3,0));
    }
    {
        engine::render::gltf::scene::GltfSceneLodGroup levels;
        levels.nodes={0,1};levels.distances={35};scene.lodGroups.push_back(levels);
        OutdoorRain physical(scene,{});
        const auto hit=physical.query({0,5,0},{0,-10,0});
        CHECK(hit && std::abs(hit->point.y)<1e-5f);
        CHECK(physical.state()["cover_triangles"]==2);
        scene.lodGroups.clear();
    }
    {
        scene.generation=1;
        const std::array excluded{1};
        const std::array duplicateExclusions{1,1};
        OutdoorRain field(scene,excluded);
        OutdoorRain battle(scene,duplicateExclusions,nullptr,RainStyle::Current,field.cover());
        CHECK(battle.cover()==field.cover());
        const auto hit=battle.query({0,5,0},{0,-10,0});
        CHECK(hit && std::abs(hit->point.y)<1e-5f);

        OutdoorRain changedExclusions(scene,{},nullptr,RainStyle::Current,field.cover());
        CHECK(changedExclusions.cover()!=field.cover());
        const auto roof=changedExclusions.query({0,5,0},{0,-10,0});
        CHECK(roof && std::abs(roof->point.y-3)<1e-5f);

        ++scene.generation;
        OutdoorRain reloaded(scene,excluded,nullptr,RainStyle::Current,field.cover());
        CHECK(reloaded.cover()!=field.cover());
        scene.generation=0;
    }
    if(!preparedSurfaces) {
        std::cout<<"PASS wetness accumulation/drying, render packet and physical LOD cover\n";
        return 0;
    }
    const std::array excluded{1};OutdoorRain exposed(scene,excluded);OutdoorSurfaces puddlesOnGround(exposed,"ground");
    CHECK(puddlesOnGround.state()["puddles"]==8 && puddlesOnGround.state()["shelters"]==0);
    auto waterEnvironment=before;waterEnvironment.puddleAmount=.8f;
    auto material=puddlesOnGround.materialEnvironment(waterEnvironment);
    for(const auto& pocket:material.puddles)CHECK(pocket.extent[0]==0 && pocket.extent[1]==0);
    glm::vec3 waterPoint{};float maximum=0;unsigned wetCells=0,dryCells=0;
    // Texture-defined water exists across the exposed ground, including outside
    // the retired authored islands, and retains dry gaps within the same surface.
    for(int z=-45;z<=45;++z)for(int x=-45;x<=45;++x) {
        const glm::vec3 point(x*.4f,0,z*.4f);
        const auto coverage=puddlesOnGround.impactWater(point,{0,1,0},waterEnvironment);
        CHECK(coverage>=0&&coverage<=1);
        if(coverage>maximum){maximum=coverage;waterPoint=point;}
        wetCells+=coverage>.1f;dryCells+=coverage==0;
    }
    CHECK(maximum>.99f && wetCells>100 && dryCells>100);
    // A working set larger than the shelter cache must not change water coverage
    // when revisited in the opposite order.
    const auto stableWater=puddlesOnGround.impactWaterQuery(waterEnvironment);
    std::vector<std::pair<glm::vec3,float>> coverage;
    coverage.reserve(19881);
    for(int z=-70;z<=70;++z)for(int x=-70;x<=70;++x) {
        const glm::vec3 point(x*.25f+.013f,0,z*.25f+.017f);
        coverage.emplace_back(point,stableWater(point,{0,1,0}));
    }
    for(auto it=coverage.rbegin();it!=coverage.rend();++it)
        CHECK(stableWater(it->first,{0,1,0})==it->second);
    auto dryWater=waterEnvironment;dryWater.puddleAmount=0;
    CHECK(puddlesOnGround.impactWater(waterPoint,{0,1,0},dryWater)==0);
    CHECK(puddlesOnGround.impactWater(waterPoint,{.5f,.8f,0},waterEnvironment)==0);
    CHECK(puddlesOnGround.impactWater({std::numeric_limits<float>::quiet_NaN(),0,0},{0,1,0},waterEnvironment)==0);
    waterEnvironment.puddleAmount=.1f;
    CHECK(puddlesOnGround.impactWater(waterPoint,{0,1,0},waterEnvironment)==0);
    const auto fillingQuery=puddlesOnGround.impactWaterQuery(waterEnvironment);
    waterEnvironment.puddleAmount=.8f;
    CHECK(fillingQuery(waterPoint,{0,1,0})==0);
    CHECK(puddlesOnGround.impactWater(waterPoint,{0,1,0},waterEnvironment)>.99f);
    const auto wetQuery=puddlesOnGround.impactWaterQuery(waterEnvironment);
    for(const auto* flag:{"PHLOSION_DISABLE_SURFACE_WEATHER","PHLOSION_DISABLE_PUDDLES"}) {
        setEnvironment(flag,"1");const auto disabled=puddlesOnGround.impactWaterQuery(waterEnvironment);
        CHECK(disabled(waterPoint,{0,1,0})==0);
        CHECK(wetQuery(waterPoint,{0,1,0})>.99f);
        setEnvironment(flag,"");
        CHECK(disabled(waterPoint,{0,1,0})==0);
    }
    auto disabledWeather=waterEnvironment;disabledWeather.enabled=false;
    CHECK(puddlesOnGround.impactWater(waterPoint,{0,1,0},disabledWeather)==0);
    OutdoorRain roof(scene,{});OutdoorSurfaces covered(roof,"roof");
    CHECK(covered.state()["puddles"]==0 && covered.state()["rejected_puddles"]==8 && covered.state()["shelters"]==2);
    CHECK(covered.impactWater(waterPoint,{0,1,0},waterEnvironment)==0);
    auto roofPoint=waterPoint;roofPoint.y=3;
    CHECK(covered.impactWater(roofPoint,{0,1,0},waterEnvironment)>.99f);
    for (auto& primitive : scene.primitives) for (auto& vertex : primitive.vertices) vertex.z*=2;
    OutdoorRain wideRoof(scene,{});OutdoorSurfaces allShelters(wideRoof,"wide-roof");
    CHECK(allShelters.state()["shelters"]==4 && allShelters.state()["puddles"]==0);
    for (int rate : {15,30,60,144}) {
        WeatherAudio audio(false);e=before;
        for(int i=0;i<rate;++i)audio.advance(1./rate,e,0,true);
        CHECK(audio.state()["sample_frames"]==48000 && audio.state()["voices"]==7 && audio.state()["peak"]>0);
        CHECK(audio.state()["peak"]<.06 && audio.state()["rain_gain"]<=.25 && audio.state()["wind_gain"]<=.05);
        const auto frames=audio.state()["sample_frames"];audio.advance(.5,e,1,false);
        CHECK(audio.state()["sample_frames"]==frames && audio.state()["peak"]==0 && audio.state()["queued_frames"]==0);
        for(int i=0;i<rate*2;++i)audio.advance(1./rate,e,1,true);
        CHECK(audio.state()["muffled_gain"]>audio.state()["rain_gain"] && audio.state()["shelter"]>.98);
        CHECK(audio.state()["muffled_wash_gain"]>audio.state()["wash_gain"]);
        audio.reset();CHECK(audio.state()["voices"]==0 && audio.state()["sample_frames"]==0);
    }
    { WeatherAudio audio(false);e=before;e.precipitationWind={0,0};e.rainIntensity=.25f;
      audio.advance(1,e,0,true);const auto light=audio.state();
      e.rainIntensity=1;audio.advance(.1,e,0,true);const auto full=audio.state();
      const auto bodyRatio=[](const auto& state){return state["wash_gain"].template get<float>()/state["rain_gain"].template get<float>();};
      CHECK(full["sample_frames"]==52800 && full["voices"]==7);
      CHECK(bodyRatio(full)>bodyRatio(light)*3.9f && full["peak"]<.06);
      e.rainIntensity=0;audio.advance(.1,e,0,true);
      CHECK(audio.state()["peak"]==0 && audio.state()["voices"]==7 && audio.state()["sample_frames"]==57600);
    }
    CHECK(SDL_setenv("SDL_AUDIODRIVER","dummy",1)==0);
    // Device read-ahead must never change the deterministic review recording.
    std::array<std::vector<char>,2> captures;
    for (int device=0;device<2;++device) {
        const auto path=std::filesystem::temp_directory_path()/
            ("cyberpunk-weather-capture-"+std::to_string(device)+".wav");
        capturePath(path.string());
        {
            WeatherAudio audio(device!=0);
            for(int i=0;i<120;++i) audio.advance(1./60,before,i>=60?1.f:0.f,true);
            CHECK(audio.state()["sample_frames"]==96000 && audio.state()["captured_frames"]==96000);
            CHECK(audio.state()["source"]=="colosseum-rain-dance/v1" && audio.state()["queue_mode"]=="generated");
            audio.suspend();audio.advance(.5,before,0,false);
            CHECK(audio.state()["captured_frames"]==96000 && audio.state()["queued_frames"]==0);
        }
        std::ifstream stream(path,std::ios::binary);
        captures[device]={std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>()};
        stream.close();std::filesystem::remove(path);
    }
    capturePath("");
    CHECK(captures[0].size()==44+96000*4 && captures[0]==captures[1]);
    { WeatherAudio audio(true);audio.advance(1./60,before,0,true);
      CHECK(audio.state()["device_ready"] && audio.state()["queued_frames"]>0);
      audio.suspend();CHECK(audio.state()["queued_frames"]==0 && audio.state()["voices"]==7);
      audio.advance(1./60,before,0,true);CHECK(audio.state()["queued_frames"]>0);audio.reset(); }
    CHECK(SDL_setenv("SDL_AUDIODRIVER","phlosion-invalid-driver",1)==0);
    { WeatherAudio audio(true);audio.advance(1./60,before,0,true);
      CHECK(!audio.state()["device_ready"] && audio.state()["peak"]>0 && audio.state()["queued_frames"]==0); }
    SDL_Quit();
    std::cout<<"PASS source accumulation/drying, physical puddle coverage, shelter and weather audio lifecycle\n";return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
