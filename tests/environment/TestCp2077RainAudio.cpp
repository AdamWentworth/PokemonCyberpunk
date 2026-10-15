#define SDL_MAIN_HANDLED
#include "game/environment/WeatherAudio.h"
#include "engine/vfx/portable/PortableAudio.h"
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>

using cyberpunk::environment::WeatherAudio;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__)+": " #x); } while(false)
void env(const char* name,const std::string& value) {
#ifdef _WIN32
    CHECK(_putenv_s(name,value.c_str())==0);
#else
    CHECK(setenv(name,value.c_str(),1)==0);
#endif
}
template<class F> void rejects(F action) {
    bool rejected=false;try {action();} catch(const std::exception&) {rejected=true;}
    CHECK(rejected);
}
int main(int argc,char** argv) try {
    CHECK(argc==3);
    const auto package=std::filesystem::absolute(argv[1]);
    const auto output=std::filesystem::absolute(argv[2]);std::filesystem::create_directories(output);
    env("PHLOSION_WEATHER_AUDIO_STYLE","invalid");rejects([]{WeatherAudio audio(false);});
    env("PHLOSION_WEATHER_AUDIO_STYLE","cp2077");
    env("PHLOSION_CP2077_RAIN_AUDIO_ROOT",(output/"missing").string());
    rejects([]{WeatherAudio audio(false);});
    // These unrelated source paths must never be consulted by this mode.
    env("PHLOSION_RAIN_AUDIO_ROOT",(output/"no-rain-dance").string());
    env("PHLOSION_BATTLE_POKEMON_ROOT",(output/"no-cc0-clips").string());
    env("PHLOSION_CP2077_RAIN_AUDIO_ROOT",package.string());
    auto a=vfx::portable::loadPcmWav(package/"75260803.wav");
    auto b=vfx::portable::loadPcmWav(package/"115524181.wav");
    const auto capture=output/"original-layers-31s.wav";
    env("PHLOSION_WEATHER_AUDIO_CAPTURE",capture.string());
    engine::render::WorldEnvironmentLighting e;e.enabled=true;e.rainIntensity=1;e.precipitationWind={20,20};
    nlohmann::json state;
    {
        WeatherAudio audio(false);
        for (int i=0;i<30*60;++i) audio.advance(1./60,e,0,true);
        state=audio.state();CHECK(state["source"]=="cp2077-original-rain/v1");
        CHECK(state["voices"]==2 && state["local_voices"]==0 && state["wind_gain"]==0);
        CHECK(state["sample_frames"]==30*48000 && state["rain_gain"]==1);
        audio.advance(.5,e,0,false);CHECK(audio.state()["sample_frames"]==state["sample_frames"]);
        CHECK(audio.state()["active"]==false);
        e.rainIntensity=0;for(int i=0;i<60;++i) audio.advance(1./60,e,0,true);
        CHECK(audio.state()["rain_gain"]==0 && audio.state()["peak"]==0);
    }
    env("PHLOSION_WEATHER_AUDIO_CAPTURE","");
    auto rendered=vfx::portable::loadPcmWav(capture);
    CHECK(rendered->frameCount()==31*48000 && rendered->channels()==2);
    double maxError=0,energy=0;
    for(std::size_t i=800;i<30*48000;++i) {
        const float expected=a->samples()[i%a->frameCount()]+b->samples()[i%b->frameCount()];
        for(int channel=0;channel<2;++channel) {
            const double actual=rendered->samples()[i*2+channel];
            maxError=std::max(maxError,std::abs(actual-expected));energy+=actual*actual;
        }
    }
    CHECK(maxError<.00006);CHECK(energy>1);
    for(std::size_t i=(30*48000+800)*2;i<rendered->samples().size();++i) CHECK(rendered->samples()[i]==0);
    {
        WeatherAudio audio(false);e.rainIntensity=1;
        for(int i=0;i<120;++i) audio.advance(1./60,e,1,true);
        CHECK(audio.state()["rain_gain"].get<float>()<.22f);
        e.rainIntensity=std::numeric_limits<float>::quiet_NaN();rejects([&]{audio.advance(.1,e,0,true);});
        audio.reset();CHECK(audio.state()["voices"]==0 && audio.state()["sample_frames"]==0);
        e.rainIntensity=.5;audio.advance(.1,e,0,true);CHECK(audio.state()["rain_gain"]==.5);
    }
    const auto invalid=output/"invalid-package";std::filesystem::create_directories(invalid);
    nlohmann::json manifest;{std::ifstream input(package/"audio.json");input>>manifest;}
    manifest["layers"][0]["file"]="../escape.wav";
    {std::ofstream out(invalid/"audio.json");out<<manifest;}
    env("PHLOSION_CP2077_RAIN_AUDIO_ROOT",invalid.string());rejects([]{WeatherAudio audio(false);});
    manifest["layers"][0]["file"]="75260803.wav";
    {std::ofstream out(invalid/"audio.json");out<<manifest;}
    {std::ofstream out(invalid/"75260803.wav");out<<"changed payload";}
    rejects([]{WeatherAudio audio(false);});
    state["pcm_max_error"]=maxError;state["verified_loop_seconds"]={12,14.5};state["checks"]="source isolation, exact summed PCM across both loop boundaries, dry, pause, shelter, reset, invalid/missing/changed inputs";
    {std::ofstream out(output/"contracts.json");out<<state.dump(2)<<'\n';}
    std::cout<<state.dump()<<'\n';return 0;
} catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
