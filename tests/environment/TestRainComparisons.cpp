#define SDL_MAIN_HANDLED
#include "editor/RainComparisonControls.h"
#include "game/environment/WeatherAudio.h"
#include "game/environment/OutdoorRain.h"
#include <cstdlib>
#include <iostream>
#include <limits>

#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__)+": " #x); } while(false)
template<class F> void rejects(F action) { bool rejected=false;try {action();}catch(const std::exception&){rejected=true;}CHECK(rejected); }
void audioStyleEnvironment(const char* value) {
#ifdef _WIN32
    CHECK(_putenv_s("PHLOSION_WEATHER_AUDIO_STYLE",value)==0);
#else
    CHECK(setenv("PHLOSION_WEATHER_AUDIO_STYLE",value,1)==0);
#endif
}
int main() try {
    using namespace cyberpunk::environment;
    WorldEnvironment world;world.configure("night",22);world.configureWeather("overcast");world.configureRain("cycle");
    world.configureRainIntensity(.2);
    for (int i=0;i<=1000;++i) {
        const double strength=i/1000.;world.setRainIntensity(strength);
        CHECK(std::abs(world.snapshot().rainIntensity-strength)<1e-7);
        CHECK(world.hour()==22 && world.weatherCoverage()==.93);
        CHECK(!world.rainSweeping());
        const auto profile=world.rainSnapshot().profile;
        CHECK(std::abs(profile.audio.lightWeight+profile.audio.steadyWeight+profile.audio.heavyWeight-1)<1e-5);
    }
    for (double bad:{-1.,1.01,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()})
        rejects([&]{world.setRainIntensity(bad);});
    world.reset();CHECK(world.rainIntensity()==.2 && !world.rainSweeping());
    world.configureRainIntensity(0,true);
    for (int i=0;i<4;++i) {
        world.advance(45,true);
        CHECK(std::abs(world.rainIntensity()-(i==0||i==2?.5:i==1?1.:0.))<1e-10);
        CHECK(world.hour()==22 && world.weatherCoverage()==.93);
    }
    world.advance(30,true);const auto phase=world.rainIntensity(),clock=world.precipitationSeconds();
    world.advance(60,false);CHECK(world.rainIntensity()==phase && world.precipitationSeconds()==clock);
    CHECK(world.snapshot(.1,true).rainIntensity>phase && world.rainIntensity()==phase);
    world.setRainIntensity(.37);world.advance(30,true);CHECK(world.rainIntensity()==.37);
    world.reset();CHECK(world.rainIntensity()==0 && world.rainSweeping());
    WorldEnvironment legacy;legacy.configure("night");legacy.configureWeather("overcast");
    CHECK(!legacy.rainControlled() && legacy.rainIntensity()==1);
    legacy.configureWeather("clear");CHECK(legacy.rainIntensity()==0);

    WorldEnvironment dryCycle;dryCycle.configure("cycle",12,120);
    dryCycle.configureWeather("overcast");dryCycle.configureRain("cycle");dryCycle.configureRainIntensity(0,false);
    for (double hour:{18.,0.,6.,12.}) {
        dryCycle.advance(30,true);
        CHECK(std::abs(dryCycle.hour()-hour)<1e-9 && dryCycle.cycling());
        CHECK(dryCycle.rainIntensity()==0 && !dryCycle.rainSweeping());
        CHECK(dryCycle.snapshot().surfaceWetness==0 && dryCycle.snapshot().puddleAmount==0);
    }
    dryCycle.advance(30,false);CHECK(dryCycle.hour()==12 && dryCycle.rainIntensity()==0);
    dryCycle.setRainIntensity(.5);dryCycle.advance(5,true);dryCycle.reset();
    CHECK(dryCycle.hour()==12 && dryCycle.cycling() && dryCycle.rainIntensity()==0 && !dryCycle.rainSweeping());

    WorldEnvironment station;station.configure("cycle",12,120);
    station.configureWeather("cycle",417,180);station.configureRain("cycle");
    const double rainLevels[]={.25,.75,1,.75,.25,0};
    const double hours[]={18,0,6,12,18,0};
    for (int i=0;i<6;++i) {
        station.advance(30,true);
        CHECK(std::abs(station.hour()-hours[i])<1e-9);
        CHECK(std::abs(station.rainIntensity()-rainLevels[i])<1e-9);
        CHECK(std::abs(station.weatherCoverage()-.93*rainLevels[i])<1e-9);
        CHECK(station.rainPreset()=="cycle" && station.cycling() && station.weatherCycling());
    }
    station.advance(30,false);CHECK(station.hour()==0 && station.rainIntensity()==0);
    station.reset();CHECK(station.hour()==12 && station.rainIntensity()==0 && station.weatherCycling());

    cyberpunk::editor::RainComparisonControls controls;
    engine::editor::EditorSdlGameInputContext c;
    c.windowId=5;c.windowFocused=c.activeGameViewport=c.viewportFocused=true;c.paused=true;
    c.viewport={100,80,960,540};
    const auto click=[&](int x,int y,Uint32 type=SDL_MOUSEBUTTONDOWN) {
        SDL_Event e{};e.type=type;e.button.windowID=5;e.button.button=SDL_BUTTON_LEFT;e.button.x=x+100;e.button.y=y+80;
        return controls.event(world,c,e);
    };
    CHECK(click(194,95));CHECK(std::abs(world.rainIntensity()-.5)<1e-10 && !world.rainSweeping());
    SDL_Event motion{};motion.type=SDL_MOUSEMOTION;motion.motion.windowID=5;motion.motion.state=SDL_BUTTON_LMASK;
    motion.motion.x=454;motion.motion.y=175;CHECK(controls.event(world,c,motion));CHECK(world.rainIntensity()==1);
    motion.motion.x=134;CHECK(controls.event(world,c,motion));CHECK(world.rainIntensity()==0);
    CHECK(click(34,95,SDL_MOUSEBUTTONUP));
    CHECK(click(410,90));CHECK(world.rainSweeping());CHECK(click(410,90,SDL_MOUSEBUTTONUP));
    CHECK(!click(700,400));
    c.textEditing=true;CHECK(!click(354,95));CHECK(world.rainSweeping());c.textEditing=false;
    c.windowFocused=false;controls.begin(c);CHECK(!click(354,95));c.windowFocused=true;
    CHECK(click(194,95));c.windowFocused=false;controls.begin(c);c.windowFocused=true;
    motion.motion.x=454;controls.event(world,c,motion);CHECK(world.rainIntensity()==.5);
    controls.reset();
    SDL_Event right{};right.type=SDL_MOUSEBUTTONUP;right.button.windowID=5;
    right.button.button=SDL_BUTTON_RIGHT;right.button.x=294;right.button.y=175;
    CHECK(!controls.event(world,c,right)); // Release a camera drag even over the panel.
    motion.motion.state=SDL_BUTTON_RMASK;CHECK(!controls.event(world,c,motion));
    CHECK(outdoorResourceBudget(RainStyle::Cp2077V4)>outdoorResourceBudget(RainStyle::Current));
    rejects([]{parseRainStyle("not-a-source");});rejects([]{parseWeatherAudioStyle("not-a-source");});
    // An explicit source wins over the opposite launcher default, without mutating it.
    audioStyleEnvironment("current");
    WeatherAudio cp(false,WeatherAudioStyle::Cp2077);CHECK(cp.state()["source"]=="cp2077-original-rain/v1");
    CHECK(configuredWeatherAudioStyle()==WeatherAudioStyle::Current);
    audioStyleEnvironment("cp2077");
    WeatherAudio mix(false,WeatherAudioStyle::Current);CHECK(mix.state()["source"]=="colosseum-rain-dance/v1");
    world.setRainIntensity(0);
    cp.advance(.1,world.snapshot(),0,true,world.rainSnapshot().profile.audio);
    mix.advance(.1,world.snapshot(),0,true,world.rainSnapshot().profile.audio);
    CHECK(cp.state()["rain_gain"]==0 && mix.state()["rain_gain"]==0 && mix.state()["wind_gain"]==0);
    world.setRainIntensity(.5);cp.advance(.1,world.snapshot(),0,true,world.rainSnapshot().profile.audio);
    const float gain=cp.state()["rain_gain"];
    world.setRainIntensity(1);cp.advance(.1,world.snapshot(),0,true,world.rainSnapshot().profile.audio);
    CHECK(std::abs(cp.state()["rain_gain"].get<float>()-gain*2)<1e-6);
    audioStyleEnvironment("");
    std::cout<<"Rain comparisons: continuous strength, sweep, pause/reset, slider, source isolation and audio passed\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
