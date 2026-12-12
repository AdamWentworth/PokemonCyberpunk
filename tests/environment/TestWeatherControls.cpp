#define SDL_MAIN_HANDLED
#include "game/environment/WeatherControls.h"
#include "game/environment/WorldEnvironmentInput.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace cyberpunk::environment;
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
void close(double a,double b){check(std::abs(a-b)<1e-6,"Weather discontinuity");}
int main(int argc,char** argv)try {
    if(argc!=1 && (argc!=2 || std::string_view(argv[1])!="--sandstorm")) return 2;
    WorldEnvironment w;w.configure("cycle");w.configureWeather("cycle");w.configureRain("cycle");
    w.configureRainIntensity(.9,true);
    w.selectGameplayWeather(GameplayWeather::Clear);w.advance(5,true);
    close(w.rainIntensity(),0);check(!w.weatherCycling()&&!w.rainSweeping(),"Fixed weather still cycling");
    check(currentWeatherLabel(w)=="Clear","Clear label");
    w.selectGameplayWeather(GameplayWeather::Overcast);w.advance(5,true);
    close(w.rainIntensity(),0);check(currentWeatherLabel(w)=="Overcast","Dry overcast label");
    w.selectGameplayWeather(GameplayWeather::MediumRain);w.advance(5,true);
    close(w.rainIntensity(),.55);check(currentWeatherLabel(w)=="Medium rain","Rain label");
    if (argc==2) {
        w.selectGameplayWeather(GameplayWeather::Sandstorm);
        close(w.rainIntensity(),0);w.advance(.5,true);close(w.rainIntensity(),0);
        w.selectGameplayWeather(GameplayWeather::MediumRain);w.advance(5,true);
    }
    const auto rain=w.rainIntensity(),clouds=w.weatherCoverage();
    w.selectGameplayWeather(GameplayWeather::Automatic);close(w.rainIntensity(),rain);close(w.weatherCoverage(),clouds);
    check(w.weatherCycling()&&!w.rainControlled(),"Automatic failed to release manual override");
    w.advance(10,true);const auto live=w.rainIntensity();w.advance(10,false);close(w.rainIntensity(),live);
    w.setMistEnabled(false);check(!w.snapshot().mistEnabled,"Mist toggle not in snapshot");
    const auto wet=w.surfaceWetness();w.selectGameplayWeather(GameplayWeather::Clear);
    check(w.surfaceWetness()==wet,"Weather choice erased accumulated wetness");

    WeatherControls panel;engine::editor::EditorSdlGameInputContext c;
    c.windowFocused=c.activeGameViewport=c.viewportFocused=c.viewportHovered=c.playing=true;
    c.windowId=8;c.viewport={100,60,960,540};
    auto key=[&](SDL_Keycode code){SDL_Event e{};e.type=SDL_KEYDOWN;e.key.windowID=8;e.key.keysym.sym=code;return e;};
    c.textEditing=true;check(!panel.event(w,c,key(SDLK_F9))&&!panel.isOpen(),"Text entry stole F9");
    c.textEditing=false;check(panel.event(w,c,key(SDLK_F9))&&panel.isOpen(),"F9 did not open");
    check(!engine::editor::gameInputEnabled(panel.inputContext(c)),"Panel allowed movement");
    panel.event(w,c,key(SDLK_DOWN));panel.event(w,c,key(SDLK_DOWN));
    panel.event(w,c,key(SDLK_RIGHT));check(w.mistEnabled(),"Keyboard mist control");
    const auto hour=w.hour();w.advance(1,true);check(w.hour()!=hour,"Live weather stopped");
    panel.event(w,c,key(SDLK_ESCAPE));check(!panel.isOpen(),"Esc did not close");
    SDL_Event click{};click.type=SDL_MOUSEBUTTONDOWN;click.button.windowID=8;click.button.button=SDL_BUTTON_LEFT;
    click.button.x=120;click.button.y=80;check(panel.event(w,c,click)&&panel.isOpen(),"Viewport-offset header click");
    click.button.x=440;click.button.y=214;panel.event(w,c,click);check(!w.mistEnabled(),"Viewport-offset mist click");
    const auto windBefore=w.windMetresPerSecond();
    click.button.y=305;panel.event(w,c,click);
    check(w.baseWindSpeed()==14.f,"Wind speed row did not set the new prevailing speed");
    const auto windAfter=w.windMetresPerSecond();
    close(windBefore[0],windAfter[0]);close(windBefore[1],windAfter[1]);
    w.advance(2.,true);
    const auto turningWind=w.windMetresPerSecond();
    check(std::hypot(turningWind[0],turningWind[1])>=13.99f,"Wind did not reach the new prevailing speed");
    c.viewportFocused=false;check(!panel.event(w,c,key(SDLK_RIGHT))&&!w.mistEnabled(),"Unfocused controls changed weather");
    w.reset();check(w.mistEnabled(),"Play reset did not restore mist");
    check(w.baseWindSpeed()==12.f,"Play reset did not restore the area's wind");
    WorldEnvironment breeze;
    breeze.configure("noon");
    breeze.configureWeather("clear");
    breeze.setWindSpeed(4.f);
    breeze.advance(2., true);
    float peakBreeze = 0.f;
    for (int sample = 0; sample < 240; ++sample) {
        breeze.advance(.05, true);
        const auto velocity = breeze.windMetresPerSecond();
        peakBreeze = std::max(peakBreeze, std::hypot(velocity[0], velocity[1]));
    }
    check(peakBreeze > 4.5 && peakBreeze < 5., "A light prevailing wind should produce light gusts");
    c.viewportFocused=true;
    w.configureWeather("clear");w.setRainIntensity(.9);
    auto shortcut=key(SDLK_END);shortcut.key.keysym.mod=KMOD_CTRL;
    check(environmentEvent(w,c,shortcut),"Weather shortcut not consumed");
    w.advance(5,true);close(w.rainIntensity(),0);
    shortcut.key.keysym.sym=SDLK_DELETE;environmentEvent(w,c,shortcut);
    w.advance(5,true);close(w.rainIntensity(),.2);
    shortcut.key.keysym.sym=SDLK_INSERT;environmentEvent(w,c,shortcut);
    check(w.weatherCycling()&&!w.rainControlled(),"Shortcut did not restore automatic weather");
    const auto autoRain=w.rainIntensity();environmentEvent(w,c,shortcut);
    check(!w.weatherCycling()&&!w.rainSweeping(),"Shortcut did not hold weather");
    close(w.rainIntensity(),autoRain);w.advance(10,true);close(w.rainIntensity(),autoRain);
    std::cout<<"Weather selection, transitions, labels, mist, focus and viewport controls passed\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
