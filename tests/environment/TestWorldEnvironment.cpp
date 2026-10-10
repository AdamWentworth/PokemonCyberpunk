#define SDL_MAIN_HANDLED
#include "game/environment/WorldEnvironmentInput.h"
#include "engine/render/AtmosphereSky.h"
#include "engine/render/vulkan/VulkanWorldViewState.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejected(F action) { bool failed=false;try { action(); } catch (const std::runtime_error&) { failed=true; } check(failed,"Invalid input accepted"); }
}
int main() {
    try {
    using cyberpunk::environment::WorldEnvironment;
    WorldEnvironment legacy;legacy.configure("legacy");
    check(engine::render::packWorldEnvironment(legacy.snapshot())==engine::render::WorldEnvironmentUniforms{},"Legacy is not disabled");
    for (int rate : {15,30,60,144}) {
        WorldEnvironment world;world.configure("cycle",23,120);
        for (int i=0;i<rate*10;++i) world.advance(1.0/rate,true);
        check(std::abs(world.hour()-1)<1e-9,"Environment rate dependence or midnight discontinuity");
        const auto before=world.hour();world.advance(90,false);check(world.hour()==before,"Inactive environment advanced");
        const auto first=world.snapshot();
        check(world.snapshot(.01,true).sunDirection!=first.sunDirection && world.hour()==before,"Presentation interpolation mutated world time");for (int i=0;i<10;++i) world.snapshot();
        check(world.hour()==before && world.snapshot().sunDirection==first.sunDirection,"Draw advanced environment");
        world.scrub(-2);check(std::abs(world.hour()-23)<1e-9 && !world.cycling(),"Scrub failed");
        world.reset();check(world.hour()==23 && world.cycling(),"Stop did not restore configured state");
    }
    WorldEnvironment noon,sunset,night;
    noon.configure("noon");sunset.configure("sunset");night.configure("night");
    check(noon.snapshot().sunDirection[1]>.8f,"Noon sun is below the scene");
    check(sunset.snapshot().sunDirection[1]>0 && sunset.snapshot().sunDirection[1]<.15f,"Sunset elevation failed");
    check(night.snapshot().sunDirection[1]<0 && night.snapshot().sunRadiance[0]==0,"Night sun remains lit");
    check(noon.snapshot().ambientRadiance[0]>night.snapshot().ambientRadiance[0]*5,"Night is daytime bright");
    WorldEnvironment dawn;dawn.configure("dawn");
    check(dawn.hour()==6.5 && dawn.snapshot().sunDirection[1]>0,"Named dawn preview failed");
    check(std::abs(noon.snapshot().sunAngularRadius/.00465f-1.5f)<1e-5,"Authored sun size changed");
    check(noon.snapshot().moonRadiance[2]==0 && night.snapshot().moonRadiance[2]>.1f && night.snapshot().moonDirection[1]>0,"Moon daylight fade/night lighting failed");
    for (double boundary : {0.,5.,6.,6.5,9.,12.,16.,17.5,18.,18.5,20.,24.}) {
        WorldEnvironment left,right;left.configure("noon",boundary-.0001);right.configure("noon",boundary+.0001);
        const auto a=engine::render::packWorldEnvironment(left.snapshot()),b=engine::render::packWorldEnvironment(right.snapshot());
        for (std::size_t i=0;i<a.size();++i) for (int j=0;j<4;++j)
            check(std::abs(a[i][j]-b[i][j])<.002f,"Celestial/profile loop discontinuity");
    }
    engine::render::WorldEnvironmentLighting defaults;defaults.enabled=true;
    const auto defaultPacket=engine::render::packWorldEnvironment(defaults);
    check(defaultPacket[8][0]==.00465f && defaultPacket[6][3]==0 && defaultPacket[8][3]==0,"Generic celestial defaults changed existing appearance");
    auto celestial=night.snapshot();celestial.moonDirection={0,10,0};celestial.moonPhase=2;
    celestial.sunAngularRadius=1;celestial.moonAngularRadius=1;celestial.starIntensity=4;celestial.sunHaloStrength=4;
    const auto bounded=engine::render::packWorldEnvironment(celestial);
    check(bounded[6][1]==1 && bounded[6][3]==.04f && bounded[7][3]==1 && bounded[8][0]==.04f && bounded[8][1]==1 && bounded[8][3]==1,"Celestial bounds failed");
    celestial.moonDirection={0,0,0};check(engine::render::packWorldEnvironment(celestial)==engine::render::WorldEnvironmentUniforms{},"Invalid lunar direction reached GPU");
    celestial=night.snapshot();celestial.starIntensity=std::numeric_limits<float>::infinity();
    check(engine::render::packWorldEnvironment(celestial)==engine::render::WorldEnvironmentUniforms{},"Non-finite celestial input reached GPU");
    auto e=noon.snapshot();e.sunDirection={0,10,0};auto packed=engine::render::packWorldEnvironment(e);
    check(packed[0][1]==1 && packed[0][3]==1,"World sun direction not normalized");
    IRenderBackend::WorldTextureData t;t.environment=e;
    check(engine::render::vulkan_backend::makeWorldViewState(&t).environment==packed,"Vulkan environment layout differs");
    e.sunRadiance[0]=std::numeric_limits<float>::max();
    check(engine::render::packWorldEnvironment(e)[1][0]==65504.f,"Radiance overflow was not bounded");
    e.sunDirection={std::numeric_limits<float>::max(),std::numeric_limits<float>::max(),std::numeric_limits<float>::max()};
    check(engine::render::packWorldEnvironment(e)==engine::render::WorldEnvironmentUniforms{},"Overflowing sun direction accepted");
    e=noon.snapshot();
    e.exposure=std::numeric_limits<float>::quiet_NaN();check(engine::render::packWorldEnvironment(e)==engine::render::WorldEnvironmentUniforms{},"Non-finite environment reached GPU");
    rejected([&]{noon.configure("storm");});rejected([&]{noon.configure("cycle",12,0);});
    rejected([&]{noon.advance(-1,true);});rejected([&]{noon.scrub(std::numeric_limits<double>::infinity());});
    engine::editor::EditorSdlGameInputContext c;c.windowId=3;c.windowFocused=c.viewportFocused=c.activeGameViewport=true;
    SDL_Event event{};event.type=SDL_KEYDOWN;event.key.windowID=3;event.key.keysym.sym=SDLK_PAGEUP;event.key.keysym.mod=KMOD_CTRL;
    check(cyberpunk::environment::environmentEvent(noon,c,event) && noon.hour()==12.25,"Paused authoring scrub failed");
    c.textEditing=true;check(!cyberpunk::environment::environmentEvent(noon,c,event),"Authoring stole text input");
    c.textEditing=false;c.windowFocused=false;check(!cyberpunk::environment::environmentEvent(noon,c,event),"Unfocused authoring input accepted");
    for (float elevation : {0.f,.1f,.5f,1.5f}) {
        const auto radiance=engine::render::AtmosphereSky::referenceRadiance(.8f,elevation,1.f);
        for (float channel : radiance) check(std::isfinite(channel) && channel>=0,"Atmosphere reference is non-finite");
    }
    const auto blue=engine::render::AtmosphereSky::referenceRadiance(.8f,1.5f,1.f);
    check(blue[2]>blue[0],"Day zenith lacks Rayleigh blue");
    const auto warm=engine::render::AtmosphereSky::referenceRadiance(.02f,.03f,0.f);
    check(warm[0]>warm[2],"Sunset horizon lacks attenuation");
    std::cout<<"PASS world environment ownership, time, authoring, GPU packing and atmosphere reference\n";
    return 0;
    } catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
