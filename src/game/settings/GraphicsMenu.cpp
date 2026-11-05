#include "game/settings/GraphicsMenu.h"
#include "game/field/presentation/FieldUiCanvas.h"

namespace cyberpunk::settings {
namespace {
constexpr unsigned applyRow=15,defaultRow=16,cancelRow=17;
float scaleFor(int w,int h){return std::min(w/960.f,h/540.f);}
bool canUse(const engine::editor::EditorSdlGameInputContext& c) {
    return c.windowFocused&&c.activeGameViewport&&c.viewportFocused&&!c.textEditing&&c.viewport.width>0&&c.viewport.height>0;
}
}
void GraphicsMenu::open() {
    pending_=graphicsPreferences().requested();selected_=0;open_=true;
}
void GraphicsMenu::change(int direction) {
    if(selected_==0) {
        const auto label=matchingPreset(pending_);
        int preset=label=="Custom"?1:int(parseGraphicsPreset(label));
        preset=(preset+direction+4)%4;
        pending_=presetSettings(GraphicsPreset(preset),pending_.textureDetail);
    } else if(selected_<=graphicsOptions().size()) {
        const auto& o=graphicsOptions()[selected_-1];
        pending_.*o.value=unsigned((int(pending_.*o.value)+direction+int(o.count))%int(o.count));
    }
}
void GraphicsMenu::activate() {
    if(selected_==applyRow){if(graphicsPreferences().apply(pending_))open_=false;}
    else if(selected_==defaultRow)pending_=presetSettings(GraphicsPreset::Medium);
    else if(selected_==cancelRow)cancel();
    else change(1);
}
bool GraphicsMenu::event(const engine::editor::EditorSdlGameInputContext& c,const SDL_Event& e) {
    if(!canUse(c))return false;
    if((e.type==SDL_KEYDOWN||e.type==SDL_KEYUP)&&e.key.windowID!=c.windowId)return false;
    if((e.type==SDL_KEYDOWN&&!e.key.repeat&&e.key.keysym.sym==SDLK_F10)||
       (e.type==SDL_CONTROLLERBUTTONDOWN&&e.cbutton.button==SDL_CONTROLLER_BUTTON_RIGHTSTICK)) {
        if(open_)cancel();else open();return true;
    }
    if(e.type==SDL_MOUSEBUTTONDOWN||e.type==SDL_MOUSEBUTTONUP||e.type==SDL_MOUSEMOTION) {
        const bool motion=e.type==SDL_MOUSEMOTION;
        if((motion?e.motion.windowID:e.button.windowID)!=c.windowId)return false;
        const float scale=scaleFor(c.viewport.width,c.viewport.height);
        const float x=((motion?e.motion.x:e.button.x)-c.viewport.x)/scale;
        const float y=((motion?e.motion.y:e.button.y)-c.viewport.y)/scale;
        const float width=c.viewport.width/scale,height=c.viewport.height/scale;
        const bool inside=engine::editor::gamePointerInside(c,motion?e.motion.x:e.button.x,motion?e.motion.y:e.button.y);
        if(e.type==SDL_MOUSEBUTTONDOWN&&e.button.button==SDL_BUTTON_LEFT&&inside) {
            const float buttonX=battleMode_?(width-200)/2:width-212;
            if(!open_&&x>=buttonX&&x<=buttonX+200&&y>=12&&y<42){open();return true;}
            if(open_) {
                const float px=(width-820)/2,py=(height-500)/2;
                if(x>=px+20&&x<px+800&&y>=py+62&&y<py+392) {
                    selected_=unsigned((y-py-62)/22);change(x<px+550?-1:1);
                } else if(y>=py+415&&y<py+449) {
                    if(x>=px+20&&x<px+235)selected_=applyRow;
                    else if(x>=px+280&&x<px+495)selected_=defaultRow;
                    else if(x>=px+540&&x<px+755)selected_=cancelRow;
                    else return true;
                    activate();
                }
                return true;
            }
        }
        return open_;
    }
    if(!open_)return false;
    if(e.type==SDL_KEYDOWN&&!e.key.repeat) {
        switch(e.key.keysym.sym) {
        case SDLK_ESCAPE:cancel();break;
        case SDLK_UP:selected_=(selected_+cancelRow)%(cancelRow+1);break;
        case SDLK_DOWN:selected_=(selected_+1)%(cancelRow+1);break;
        case SDLK_LEFT:change(-1);break;
        case SDLK_RIGHT:change(1);break;
        case SDLK_RETURN:case SDLK_KP_ENTER:activate();break;
        default:break;
        }
    }
    if(e.type==SDL_CONTROLLERBUTTONDOWN) {
        switch(e.cbutton.button) {
        case SDL_CONTROLLER_BUTTON_B:cancel();break;
        case SDL_CONTROLLER_BUTTON_DPAD_UP:selected_=(selected_+cancelRow)%(cancelRow+1);break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN:selected_=(selected_+1)%(cancelRow+1);break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT:change(-1);break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:change(1);break;
        case SDL_CONTROLLER_BUTTON_A:activate();break;
        default:break;
        }
    }
    return e.type==SDL_KEYDOWN||e.type==SDL_KEYUP||e.type==SDL_CONTROLLERBUTTONDOWN||
        e.type==SDL_CONTROLLERBUTTONUP||e.type==SDL_CONTROLLERAXISMOTION||e.type==SDL_MOUSEWHEEL||e.type==SDL_TEXTINPUT;
}
void GraphicsMenu::draw(IRenderBackend& r,int width,int height) {
    using namespace field::presentation::detail;
    Canvas c(r,resources_.assets(),width,height,false);c.scale=scaleFor(width,height);c.ox=c.oy=0;
    const float w=width/c.scale,h=height/c.scale;
    const Color text{.93f,.97f,1,1},accent{.2f,.85f,1,1},panel{.025f,.045f,.065f,.98f};
    if(!open_) {
        const float buttonX=battleMode_?(w-200)/2:w-212;
        c.box(buttonX,12,200,30,panel);c.text("Graphics [F10 / R3]",buttonX+12,20,text,.65f);c.flush();return;
    }
    c.box(0,0,w,h,{0,0,0,.55f});
    const float x=(w-820)/2,y=(h-500)/2;c.box(x,y,820,500,panel);
    c.text("Graphics",x+20,y+16,accent,1);
    c.text("Arrows / D-pad: select and adjust   Enter / A: choose   Esc / B: cancel",x+20,y+43,text,.58f);
    for(unsigned row=0;row<15;++row) {
        const float cy=y+62+row*22;
        if(selected_==row)c.box(x+15,cy-1,790,22,{.09f,.20f,.28f,1});
        const auto label=row?graphicsOptions()[row-1].label:"Preset";
        const auto value=row?graphicsOptions()[row-1].choices[pending_.*graphicsOptions()[row-1].value]:
            matchingPreset(pending_).data();
        c.text(label,x+26,cy+3,text,.68f);
        c.text("<  "+std::string(value)+"  >",x+555,cy+3,selected_==row?accent:text,.68f);
    }
    for(unsigned i=0;i<3;++i) {
        c.box(x+20+i*260,y+415,215,34,selected_==applyRow+i?Color{.1f,.35f,.45f,1}:Color{.09f,.15f,.21f,1});
        c.text(std::array{"Apply","Defaults","Cancel"}[i],x+40+i*260,y+424,text,.7f);
    }
    auto& preferences=graphicsPreferences();
    bool restart=preferences.restartRequired();
    for(const auto& o:graphicsOptions())if(o.restart&&pending_.*o.value!=preferences.active().*o.value)restart=true;
    const auto message=preferences.message().empty()?(restart?"Texture changes apply after restarting the game or editor.":"Changes apply when you choose Apply."):preferences.message();
    c.text(message.substr(0,108),x+20,y+465,text,.58f);c.flush();
}
}
