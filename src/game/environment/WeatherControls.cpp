#include "game/environment/WeatherControls.h"
#include "game/field/presentation/FieldUiCanvas.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace cyberpunk::environment {
namespace {
constexpr std::array choices{"Automatic","Clear","Cloudy","Overcast","Light rain","Medium rain","Heavy rain","Sandstorm"};
constexpr std::array labels{"Weather choice","Rain strength","Mist / haze","Time of day","Day/night cycle","Wind speed","Close"};
constexpr unsigned rows=static_cast<unsigned>(labels.size());
constexpr unsigned windRow=5;

std::string velocityLabel(float value) {
    return std::to_string(std::lround(value))+" m/s";
}
float scaleFor(int w,int h){return std::min(w/960.f,h/540.f);}
std::string percent(double v){return std::to_string(int(std::lround(v*100)))+"%";}
std::string timeLabel(double hour) {
    const int minutes=int(hour*60)%1440;std::ostringstream s;
    s<<std::setfill('0')<<std::setw(2)<<minutes/60<<':'<<std::setw(2)<<minutes%60;return s.str();
}
}
std::string currentWeatherLabel(const WorldEnvironment& world) {
    if(!world.enabled())return "Weather inactive";
    const auto rain=world.rainIntensity(),dust=world.sandstormWeight();
    if(dust>.02)return rain>.02?"Rain + sandstorm":"Sandstorm";
    if(rain>.01)return rain<.35?"Light rain":rain<.75?"Medium rain":"Heavy rain";
    return world.weatherCoverage()<.15?"Clear":world.weatherCoverage()<.75?"Cloudy":"Overcast";
}
void WeatherControls::change(WorldEnvironment& world,int direction) {
    if(selected_==0)world.selectGameplayWeather(GameplayWeather((int(world.gameplayWeather())+direction+8)%8));
    else if(selected_==1) {
        const double rain=std::clamp(std::round(world.rainIntensity()*10)/10+direction*.1,0.,1.);
        if(world.sandstormWeight()>.01||world.weatherPreset()=="sandstorm")world.selectGameplayWeather(GameplayWeather::Overcast);
        else if(world.weatherCycling())world.transitionWeather(world.weatherCoverage()<.15?"clear":world.weatherCoverage()<.75?"cloudy":"overcast",4);
        world.transitionRain("cycle",4);world.setRainIntensity(rain);
    } else if(selected_==2)world.setMistEnabled(!world.mistEnabled());
    else if(selected_==3)world.scrub(direction);
    else if(selected_==4)world.toggleCycle();
    else if(selected_==windRow)world.setWindSpeed(std::clamp(world.baseWindSpeed()+direction*2.f,0.f,20.f));
    else close();
}
bool WeatherControls::event(WorldEnvironment& world,const engine::editor::EditorSdlGameInputContext& c,const SDL_Event& e) {
    if(!c.windowFocused||!c.activeGameViewport||!c.viewportFocused||c.textEditing||c.viewport.width<=0||c.viewport.height<=0)return false;
    if((e.type==SDL_KEYDOWN||e.type==SDL_KEYUP)&&e.key.windowID!=c.windowId)return false;
    if((e.type==SDL_KEYDOWN&&e.key.keysym.sym==SDLK_F10)||
        (e.type==SDL_CONTROLLERBUTTONDOWN&&e.cbutton.button==SDL_CONTROLLER_BUTTON_RIGHTSTICK))return false;
    if(e.type==SDL_KEYDOWN&&!e.key.repeat&&e.key.keysym.sym==SDLK_F9) {
        if(open_)close();else open();return true;
    }
    if(e.type==SDL_MOUSEBUTTONDOWN||e.type==SDL_MOUSEBUTTONUP||e.type==SDL_MOUSEMOTION) {
        const bool motion=e.type==SDL_MOUSEMOTION;
        if((motion?e.motion.windowID:e.button.windowID)!=c.windowId)return false;
        const int px=motion?e.motion.x:e.button.x,py=motion?e.motion.y:e.button.y;
        const float scale=scaleFor(c.viewport.width,c.viewport.height),x=(px-c.viewport.x)/scale,y=(py-c.viewport.y)/scale;
        if(e.type==SDL_MOUSEBUTTONDOWN&&e.button.button==SDL_BUTTON_LEFT&&engine::editor::gamePointerInside(c,px,py)) {
            const float headerX=battleMode_&&!open_?(c.viewport.width/scale-320)/2:12;
            const float headerY=battleMode_&&!open_?48.f:12.f,headerW=battleMode_&&!open_?320.f:440.f;
            if(x>=headerX&&x<headerX+headerW&&y>=headerY&&y<headerY+(battleMode_&&!open_?40.f:52.f)){if(open_)close();else open();return true;}
            if(open_&&x>=24&&x<440&&y>=84&&y<84+rows*30) {
                selected_=unsigned((y-84)/30);change(world,x<300?-1:1);return true;
            }
        }
        return open_;
    }
    if(!open_)return false;
    if(e.type==SDL_KEYDOWN&&!e.key.repeat) {
        switch(e.key.keysym.sym) {
        case SDLK_ESCAPE:close();break;
        case SDLK_UP:selected_=(selected_+rows-1)%rows;break;
        case SDLK_DOWN:selected_=(selected_+1)%rows;break;
        case SDLK_LEFT:change(world,-1);break;
        case SDLK_RIGHT:case SDLK_RETURN:case SDLK_KP_ENTER:change(world,1);break;
        default:break;
        }
    }
    if(e.type==SDL_CONTROLLERBUTTONDOWN) {
        switch(e.cbutton.button) {
        case SDL_CONTROLLER_BUTTON_B:close();break;
        case SDL_CONTROLLER_BUTTON_DPAD_UP:selected_=(selected_+rows-1)%rows;break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN:selected_=(selected_+1)%rows;break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT:change(world,-1);break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:case SDL_CONTROLLER_BUTTON_A:change(world,1);break;
        default:break;
        }
    }
    return e.type==SDL_KEYDOWN||e.type==SDL_KEYUP||e.type==SDL_CONTROLLERBUTTONDOWN||
        e.type==SDL_CONTROLLERBUTTONUP||e.type==SDL_CONTROLLERAXISMOTION||e.type==SDL_MOUSEWHEEL||e.type==SDL_TEXTINPUT;
}
void WeatherControls::draw(IRenderBackend& r,int width,int height,const WorldEnvironment& world) {
    if(width<=0||height<=0)return;
    using namespace field::presentation::detail;
    Canvas c(r,resources_.assets(),width,height,false);c.scale=scaleFor(width,height);c.ox=c.oy=0;
    const Color text{.93f,.97f,1,1},accent{.2f,.85f,1,1},panel{.025f,.045f,.065f,.95f};
    const auto air=world.windMetresPerSecond();
    const auto wind=" | Wind "+velocityLabel(std::hypot(air[0],air[1]));
    if(battleMode_&&!open_) {
        const float x=(width/c.scale-320)/2;
        c.box(x,48,320,40,panel);
        c.text("Weather: "+currentWeatherLabel(world)+" [F9]",x+10,53,accent,.58f);
        c.text("Rain "+percent(world.rainIntensity())+" | Dust "+percent(world.sandstormWeight())+(world.mistEnabled()?" | Mist on | ":" | Mist off | ")+timeLabel(world.hour())+wind,x+10,72,text,.52f);
        c.flush();return;
    }
    c.box(12,12,440,open_?340.f:52.f,panel);
    c.text("Weather: "+currentWeatherLabel(world)+"  [F9]",24,21,accent,.7f);
    const auto mode=world.weatherCycling()||world.rainSweeping()?"Auto":"Manual";
    c.text(std::string(mode)+" | Rain "+percent(world.rainIntensity())+" | Dust "+percent(world.sandstormWeight())+(world.mistEnabled()?" | Mist on | ":" | Mist off | ")+timeLabel(world.hour())+wind,24,43,text,.57f);
    if(open_) {
        c.text("Arrows / D-pad or click < > to change",24,68,text,.57f);
        const std::array<std::string,rows> values{choices[unsigned(world.gameplayWeather())],percent(world.rainIntensity()),
            world.mistEnabled()?"On":"Off",timeLabel(world.hour()),world.cycling()?"On":"Off",velocityLabel(world.baseWindSpeed()),""};
        for(unsigned row=0;row<rows;++row) {
            const float y=84+row*30.f;
            if(selected_==row)c.box(20,y,424,28,{.09f,.20f,.28f,1});
            c.text(labels[row],28,y+8,text,.65f);
            if(row+1<rows)c.text("<  "+values[row]+"  >",250,y+8,selected_==row?accent:text,.65f);
        }
        c.text("Ground wet: "+percent(world.surfaceWetness())+(world.rainIntensity()<=.01&&world.surfaceWetness()>.01?" (drying)":"")+
            (world.weatherTransitioning()?" | Changing weather":""),24,309,text,.55f);
        c.text("Weather stays live. F9 / Esc / B closes this panel.",24,331,text,.52f);
    }
    c.flush();
}
}
