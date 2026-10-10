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
