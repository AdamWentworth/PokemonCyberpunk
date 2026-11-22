#define SDL_MAIN_HANDLED
#include "game/environment/WeatherAudio.h"
#include "game/environment/WorldEnvironment.h"
#include "game/environment/OutskirtLighting.h"
#include <SDL.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cmath>

using namespace cyberpunk::environment;
#define CHECK(x) do {if(!(x))throw std::runtime_error(std::to_string(__LINE__)+": " #x);}while(false)
void capturePath(const std::string& path) {
#if defined(_MSC_VER)
    CHECK(_putenv_s("PHLOSION_WEATHER_AUDIO_CAPTURE",path.c_str())==0);
#else
    CHECK(setenv("PHLOSION_WEATHER_AUDIO_CAPTURE",path.c_str(),1)==0);
#endif
}
std::vector<std::int16_t> pcm(const std::filesystem::path& path) {
    std::ifstream in(path,std::ios::binary|std::ios::ate);const auto bytes=in.tellg();
    CHECK(bytes>44);std::vector<std::int16_t> samples((static_cast<std::size_t>(bytes)-44)/2);
    in.seekg(44);in.read(reinterpret_cast<char*>(samples.data()),bytes-std::streamoff(44));return samples;
}
double energy(const std::vector<std::int16_t>& p,int first,int last,int channel) {
    double e=0;for(int i=first*48000;i<last*48000;++i){const double v=p[i*2+channel]/32768.;e+=v*v;}return e;
}
int sceneReview(const char* path,bool battle) {
    std::shared_ptr<const engine::render::gltf::scene::GltfSceneAsset> scene;std::string error;
    CHECK(engine::render::gltf::scene::loadGltfSceneAsset(path,scene,&error));
    OutdoorRain cover(*scene,outskirtAtmosphereBackdropNodes(*scene));
    WeatherAcoustics acoustics(cover,battle);
    auto result=nlohmann::json::array();
    for(const auto& s:acoustics.sources())result.push_back({{"id",s.id},{"kind",s.kind==RainSound::Roof?"roof":"drip"},{"position",{s.position.x,s.position.y,s.position.z}}});
    std::cout<<result.dump()<<'\n';
    // Narrow retained probe grid supports adjusting authored eaves against source geometry.
    for(float z : {-30.f,-29.f,-28.f,-27.8f,-27.5f,-27.2f,-7.f,-6.f,-5.f,-4.f,-3.8f,-3.5f,-3.3f,-3.f}) {
        auto row=nlohmann::json::array();
        for(float x : {-2.4f,3.1f}) {auto hit=cover.query({x,60,z},{0,-120,0});row.push_back(hit?hit->point.y:-999);}
        std::cout<<nlohmann::json{{"z",z},{"height",row}}.dump()<<'\n';
    }
    for(float z : {battle?-29.f:-5.f,battle?-29.4f:-5.5f}) {
        auto row=nlohmann::json::array();
        for(float x:{-4.f,-3.8f,-3.5f,-3.3f,-3.1f,-1.5f,4.2f,6.f,6.5f,7.9f,8.2f,8.5f}){
            auto hit=cover.query({x,60,z},{0,-120,0});row.push_back({x,hit?hit->point.y:-999,hit?hit->normal.y:0});}
        std::cout<<nlohmann::json{{"z",z},{"x_height_normal",row}}.dump()<<'\n';
    }
    return 0;
}
int review(const std::filesystem::path& root,bool device) {
    std::filesystem::create_directories(root);
    const auto presets=configuredRainPresets();
    std::array<RainSoundSource,4> sources{{{1,RainSound::Roof,{4,0,0},16},{2,RainSound::Roof,{-5,3,-2},16},
        {3,RainSound::Drip,{3,0,-1},12},{4,RainSound::Drip,{-4,0,-3},12}}};
    WorldEnvironment world;world.configure("noon");world.configureWeather("overcast");
    auto e=world.snapshot();e.precipitationWind={0,0};
    for(const auto& [name,profile]:presets) for(bool localOnly:{false,true}) {
        auto settings=profile.audio;
        if(localOnly) settings.detailGain=settings.muffledDetailGain=settings.bodyGain=settings.muffledBodyGain=settings.windScale=0;
        const auto path=root/(name+(localOnly?"-locals":"-mix")+".wav");capturePath(path.string());
        {
            WeatherAudio audio(device);WeatherAudioFrame frame{{0,0,0},{1,0,0},sources};
            for(int tick=0;tick<1200;++tick) {
                if(tick==240) frame.right={-1,0,0};
                if(tick==480) frame.position={100,0,0};
                if(tick==600) {frame.position={};frame.indoors=true;}
                if(tick==720) {frame.indoors=false;frame.right={1,0,0};}
                if(tick==840) {const auto before=audio.state();audio.advance(.5,e,0,false,settings,frame);
                    CHECK(audio.state()["sample_frames"]==before["sample_frames"] && audio.state()["queued_frames"]==0);}
                audio.advance(1./60,e,frame.indoors?1.f:0.f,true,settings,frame);
                CHECK(audio.state()["voices"]==11 && audio.state()["bed_voices"]==7 && audio.state()["local_voices"]==4);
                CHECK(audio.state()["peak"]<.4);
                CHECK(audio.state()["peak"]==audio.state()["playback_peak"]);
            }
            CHECK(audio.state()["sample_frames"]==960000 && audio.state()["captured_frames"]==960000);
            auto before=audio.state();
            if (device) SDL_Delay(30); // The device consumes queued frames independently of simulation time.
            audio.advance(0,e,0,true,settings,frame);auto after=audio.state();
            CHECK(after["queued_frames"]<=before["queued_frames"]);
            before.erase("queued_frames");after.erase("queued_frames");CHECK(after==before);
            e.rainIntensity=0;for(int i=0;i<60;++i)audio.advance(1./60,e,0,true,settings,frame);
            CHECK(audio.state()["peak"]==0);e.rainIntensity=1;
            audio.reset();CHECK(audio.state()["voices"]==0 && audio.state()["sample_frames"]==0);
        }
        capturePath("");const auto samples=pcm(path);double peak=0,jump=0;
        for(std::size_t i=2;i<samples.size();++i){peak=std::max(peak,std::abs(samples[i]/32768.));jump=std::max(jump,std::abs((samples[i]-samples[i-2])/32768.));}
        CHECK(peak<.4 && peak>.001 && jump<.06);
        if(localOnly){CHECK(energy(samples,9,10,0)==0 && energy(samples,9,10,1)==0);CHECK(energy(samples,11,12,0)<.00001);}
        std::cout<<nlohmann::json{{"file",path.filename().string()},{"peak",peak},{"max_step",jump}}.dump()<<'\n';
    }
    return 0;
}
int main(int argc,char** argv) try {
    if(argc==4 && std::string_view(argv[1])=="--scene-review")return sceneReview(argv[2],std::string_view(argv[3])=="battle");
    if(argc==3 && std::string_view(argv[1])=="--audio-review")return review(argv[2],false);
    const bool preparedAudio=argc==2 && std::string_view(argv[1])=="--prepared-audio";
    if(argc!=1 && !preparedAudio) return 2;
    engine::render::gltf::scene::GltfSceneAsset scene;scene.nodes.resize(1);scene.materials.resize(1);
    engine::render::gltf::scene::GltfScenePrimitive p;p.nodeIndex=0;p.materialIndex=0;
    for(auto point:{glm::vec3(-10,0,-40),glm::vec3(10,0,-40),glm::vec3(10,0,10),glm::vec3(-10,0,10)}){
        IRenderBackend::WorldMeshVertex v;v.x=point.x;v.y=point.y;v.z=point.z;p.vertices.push_back(v);}
    p.indices={0,2,1,0,3,2};scene.primitives.push_back(p);
    OutdoorRain ground(scene,{});WeatherAcoustics rejected(ground,false);
    for(auto& s:rejected.sources())CHECK(s.id==0);
    for(auto& v:scene.primitives[0].vertices)v.y=3;
    OutdoorRain roof(scene,{});WeatherAcoustics supported(roof,false);
    CHECK(supported.sources()[0].id && supported.sources()[1].id);
    CHECK(!supported.sources()[2].id && !supported.sources()[3].id);
    if(!preparedAudio) {
        std::cout<<"PASS local rain source geometry\n";
        return 0;
    }
    CHECK(SDL_setenv("SDL_AUDIODRIVER","dummy",1)==0);
    const auto root=std::filesystem::temp_directory_path()/"cyberpunk-local-rain-audio";
    review(root/"null",false);review(root/"device",true);
    for(const auto& entry:std::filesystem::directory_iterator(root/"null"))CHECK(pcm(entry.path())==pcm(root/"device"/entry.path().filename()));
    capturePath((root/"direction.wav").string());
    {
        WorldEnvironment world;world.configure("noon");world.configureWeather("overcast");
        auto e=world.snapshot();e.precipitationWind={0,0};
        RainAudioSettings settings;settings.detailGain=settings.bodyGain=settings.windScale=0;settings.roofGain=.32f;
        std::array<RainSoundSource,4> sources{{{1,RainSound::Roof,{4,0,0},16},{},{},{}}};
        WeatherAudioFrame frame{{},{1,0,0},sources};WeatherAudio audio(false);
        for(int i=0;i<240;++i){if(i==120)frame.right={-1,0,0};audio.advance(1./60,e,0,true,settings,frame);}
    }
    capturePath("");const auto direction=pcm(root/"direction.wav");
    CHECK(energy(direction,1,2,0)==0 && energy(direction,1,2,1)>.1);
    CHECK(energy(direction,3,4,1)==0 && energy(direction,3,4,0)>.1);
    std::cout<<"PASS local rain geometry, cap, lifecycle, camera/shelter signal and device-independent capture\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
