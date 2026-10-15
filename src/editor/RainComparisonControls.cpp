#include "editor/RainComparisonControls.h"
#include "game/field/presentation/FieldUiCanvas.h"

namespace cyberpunk::editor {
namespace {
float scaleFor(int width,int height) { return std::min(width/960.f,height/540.f); }
}
bool RainComparisonControls::event(environment::WorldEnvironment& world,
    const engine::editor::EditorSdlGameInputContext& c,const SDL_Event& e) {
    if (!enabled(c)) { dragging_=false;return false; }
    if (e.type!=SDL_MOUSEBUTTONDOWN && e.type!=SDL_MOUSEBUTTONUP && e.type!=SDL_MOUSEMOTION) return false;
    const bool motion=e.type==SDL_MOUSEMOTION;
    if ((motion?e.motion.windowID:e.button.windowID)!=c.windowId) return false;
    const int px=motion?e.motion.x:e.button.x, py=motion?e.motion.y:e.button.y;
    const float scale=scaleFor(c.viewport.width,c.viewport.height);
    const float x=(px-c.viewport.x)/scale,y=(py-c.viewport.y)/scale;
    const bool inside=engine::editor::gamePointerInside(c,px,py);
    const bool panel=inside && x>=20 && x<=540 && y>=20 && y<=138;
    if (e.type==SDL_MOUSEBUTTONUP && e.button.button==SDL_BUTTON_LEFT && dragging_) {
        dragging_=false;return true;
    }
    if (motion && dragging_) {
        if (!(e.motion.state&SDL_BUTTON_LMASK)) { dragging_=false;return panel; }
        if (inside) world.setRainIntensity(std::clamp((x-34)/320.,0.,1.));
        return true;
    }
    if (panel && e.type==SDL_MOUSEBUTTONDOWN && e.button.button==SDL_BUTTON_LEFT) {
        if (x>=26 && x<=362 && y>=78 && y<=108) {
            dragging_=true;world.setRainIntensity(std::clamp((x-34)/320.,0.,1.));
        } else if (x>=380 && x<=520 && y>=78 && y<=108) world.setRainSweep(!world.rainSweeping());
    }
    return panel && !motion && e.button.button==SDL_BUTTON_LEFT;
}
void RainComparisonControls::draw(IRenderBackend& renderer,int width,int height,
    const environment::WorldEnvironment& world,const std::string& source) {
    field::presentation::detail::Canvas canvas(renderer,resources_.assets(),width,height,false);
    canvas.ox=canvas.oy=0;canvas.scale=scaleFor(width,height);
    const field::presentation::detail::Color white{.92f,.97f,1,1}, cyan{.20f,.85f,.95f,1};
    canvas.box(20,20,520,118,{.015f,.035f,.055f,.94f});
    canvas.text(source,34,31,white,.8f);
    canvas.text("Rain intensity: "+std::to_string(static_cast<int>(std::lround(world.rainIntensity()*100)))+"%",34,55,cyan,.7f);
    canvas.box(34,91,320,8,{.18f,.25f,.30f,1});
    const float value=static_cast<float>(world.rainIntensity());
    canvas.box(34,91,320*value,8,cyan);canvas.box(30+320*value,84,8,22,white);
    canvas.text("Dry",34,112,white,.6f);canvas.text("Heavy",310,112,white,.6f);
    canvas.box(380,78,140,30,world.rainSweeping()?field::presentation::detail::Color{.08f,.35f,.40f,1}:field::presentation::detail::Color{.12f,.18f,.24f,1});
    canvas.text(world.rainSweeping()?"Auto sweep: ON":"Auto sweep: OFF",389,87,white,.6f);
    canvas.flush();
}
} // namespace cyberpunk::editor
