#define SDL_MAIN_HANDLED
#include "game/settings/GraphicsSettings.h"
#include "game/settings/GraphicsMenu.h"
#include "game/environment/OutskirtReflections.h"
#include "engine/render/WorldTextureQuality.h"
#include <fstream>
#include <iostream>
#include <chrono>
#if defined(_WIN32)
#define NOMINMAX
#include <Windows.h>
#endif
using namespace cyberpunk::settings;
namespace {
void check(bool v,const char* what){if(!v)throw std::runtime_error(what);}
template<class F> void reject(F f){bool failed=false;try{f();}catch(const std::exception&){failed=true;}check(failed,"Invalid input accepted");}
void env(const char* k,const char* v) {
#if defined(_WIN32)
    if(_putenv_s(k,v))throw std::runtime_error("Test environment");
#else
    if(*v?setenv(k,v,1):unsetenv(k))throw std::runtime_error("Test environment");
#endif
}
struct Temp {
    std::filesystem::path path=std::filesystem::temp_directory_path()/("phlosion-graphics-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Temp(){check(std::filesystem::create_directory(path),"Temp collision");}
    ~Temp(){std::error_code e;std::filesystem::remove_all(path,e);}
};
}
int main(int argc,char** argv) {
    try {
        Temp tmp;const auto file=tmp.path/"settings/graphics.json";
        for(unsigned q=0;q<4;++q) {
            auto s=presetSettings(GraphicsPreset(q));
            check(parseGraphicsSettings(graphicsSettingsJson(s))==s,"Settings roundtrip");
            check(matchingPreset(s)==graphicsPresetName(GraphicsPreset(q)),"Preset identity");
            s.textureDetail=0;check(matchingPreset(s)==graphicsPresetName(GraphicsPreset(q)),"Texture independent from preset");
        }
        const auto low=presetSettings(GraphicsPreset::Low),medium=presetSettings(GraphicsPreset::Medium),
            high=presetSettings(GraphicsPreset::High),ultra=presetSettings(GraphicsPreset::Ultra);
        check(!low.reflections&&!low.localShadows&&!low.fog&&!low.clouds&&!low.ambientOcclusion&&!low.bloom,"Low switches");
        check(medium.reflections==2&&medium.localShadows==1&&medium.fog==1&&medium.ambientOcclusion==1,"Medium budgets");
        check(high.localShadows==2&&high.fog==3&&high.ambientOcclusion==2,"High budgets");
        check(ultra.localShadows==3&&ultra.fog==4&&ultra.ambientOcclusion==3,"Ultra budgets");
        auto custom=medium;custom.foliage=3;check(matchingPreset(custom)=="Custom","Custom detection");
        auto invalid=custom;invalid.localShadows=4;reject([&]{validateGraphicsSettings(invalid);});
        auto j=graphicsSettingsJson(medium);j["bloom"]="typo";reject([&]{parseGraphicsSettings(j);});
        j=graphicsSettingsJson(medium);j.erase("fog");reject([&]{parseGraphicsSettings(j);});
        j=graphicsSettingsJson(medium);j["unknown"]=1;reject([&]{parseGraphicsSettings(j);});
        reject([&]{parseGraphicsPreset("medum");});
        GraphicsPreferences prefs(file);check(prefs.active()==medium&&!std::filesystem::exists(file),"Missing file defaults");
        custom.textureDetail=0;custom.filtering=3;
        check(prefs.apply(custom),"Save custom");check(prefs.revision()==2,"Live revision");
        check(prefs.active().foliage==3&&prefs.active().textureDetail==2&&prefs.active().filtering==1&&prefs.restartRequired(),"Restart-only split");
        GraphicsPreferences restart(file);check(restart.active()==custom&&!restart.restartRequired(),"Restart persistence");
        const auto bytes=std::filesystem::file_size(file);
        GraphicsPreferences launch(file,"low");check(launch.active().localShadows==0&&launch.active().textureDetail==0,"Temporary override preserves textures");
        check(std::filesystem::file_size(file)==bytes&&GraphicsPreferences(file).active()==custom,"Launch wrote preferences");
        reject([&]{GraphicsPreferences bad(file,"wrong");});
#if defined(_WIN32)
        check(SetFileAttributesW(file.c_str(),FILE_ATTRIBUTE_READONLY)!=0,"Read-only test");
        check(!prefs.apply(low)&&prefs.active().foliage==3&&prefs.revision()==2,"Failed save changed active state");
        check(!prefs.message().empty(),"Failed save hidden");
        check(SetFileAttributesW(file.c_str(),FILE_ATTRIBUTE_NORMAL)!=0,"Restore test file");
        check(GraphicsPreferences(file).active()==custom,"Failed save replaced old preferences");
#endif
        {std::ofstream out(file);out<<"broken";}
        GraphicsPreferences corrupt(file);check(corrupt.active()==medium&&!corrupt.message().empty(),"Corrupt recovery");
        check(std::filesystem::file_size(file)==6,"Corrupt file silently overwritten");
        {std::ofstream out(file);out<<nlohmann::json{{"version",99},{"settings",graphicsSettingsJson(low)}};}
        check(!GraphicsPreferences(file).message().empty(),"Unknown schema accepted");
        {std::ofstream out(file);out<<std::string(65537,'x');}
        check(!GraphicsPreferences(file).message().empty(),"Unbounded settings input");
        check(corrupt.apply(medium),"Explicit defaults could not replace corrupt file");
        env("CYBERPUNK_GRAPHICS_SETTINGS_PATH",file.string().c_str());
        env("CYBERPUNK_GRAPHICS_QUALITY","");env("CYBERPUNK_REFLECTION_QUALITY","");
        std::optional<std::string> cli;const std::string mode=argc>1?argv[1]:"menu";
        if(mode=="legacy")env("CYBERPUNK_REFLECTION_QUALITY","high");
        if(mode=="environment"||mode=="cli"){env("CYBERPUNK_REFLECTION_QUALITY","high");env("CYBERPUNK_GRAPHICS_QUALITY","low");}
        if(mode=="cli")cli="ultra";
        initializeGraphicsSettings(cli);
        const auto expected=mode=="legacy"?high:mode=="environment"?low:mode=="cli"?ultra:medium;
        check(graphicsSettings()==expected,"Launch precedence");
        check(GraphicsPreferences(file).active()==medium,"Override persisted");
        if(mode=="menu") {
            GraphicsMenu menu;engine::editor::EditorSdlGameInputContext c;
            c.windowId=1;c.windowFocused=c.activeGameViewport=c.viewportFocused=true;c.viewport={30,40,960,540};c.playing=true;
            auto key=[&](SDL_Keycode k){SDL_Event e{};e.type=SDL_KEYDOWN;e.key.windowID=1;e.key.keysym.sym=k;return menu.event(c,e);};
            check(key(SDLK_F10)&&menu.isOpen(),"Menu shortcut");
            check(!menu.inputContext(c).viewportFocused&&menu.inputContext(c).paused,"Menu input isolation");
            key(SDLK_RIGHT);check(menu.pending()==high&&graphicsSettings()==medium,"Pending modified live settings");
            key(SDLK_ESCAPE);check(!menu.isOpen()&&graphicsSettings()==medium,"Cancel leaked changes");
            key(SDLK_F10);key(SDLK_RIGHT);for(int i=0;i<15;++i)key(SDLK_DOWN);
            key(SDLK_RETURN);check(!menu.isOpen()&&graphicsSettings().sunShadows==2,"Menu apply");
            check(graphicsPreferences().restartRequired(),"Filtering restart missing");
            check(GraphicsPreferences(file).active()==high,"Menu save");
            menu.open();auto before=menu.pending();c.viewportFocused=false;key(SDLK_RIGHT);
            check(menu.pending()==before,"Unfocused menu changed settings");c.viewportFocused=true;
            SDL_Event mouse{};mouse.type=SDL_MOUSEBUTTONDOWN;mouse.button.windowID=2;mouse.button.button=SDL_BUTTON_LEFT;
            check(!menu.event(c,mouse),"Other window captured");menu.cancel();
            mouse.button.windowID=1;mouse.button.x=30+749;mouse.button.y=40+20;
            check(menu.event(c,mouse)&&menu.isOpen(),"Visible button left edge ignored");
            mouse.button.x=30+70+550;mouse.button.y=40+20+425;
            check(menu.event(c,mouse)&&!menu.isOpen(),"Mouse cancel");
            menu.open();key(SDLK_RIGHT);for(int i=0;i<16;++i)key(SDLK_DOWN);
            key(SDLK_RETURN);check(menu.pending()==medium,"Defaults do not restore Medium");
            menu.cancel();check(graphicsSettings().sunShadows==2,"Defaults applied without Apply");
            menu.setBattleMode(true);mouse.button.x=30+480;mouse.button.y=40+20;
            check(menu.event(c,mouse)&&menu.isOpen(),"Centered battle button missed");
            menu.cancel();menu.setBattleMode(false);
            SDL_Event pad{};pad.type=SDL_CONTROLLERBUTTONDOWN;pad.cbutton.button=SDL_CONTROLLER_BUTTON_RIGHTSTICK;
            check(menu.event(c,pad)&&menu.isOpen(),"Controller open");
            pad.cbutton.button=SDL_CONTROLLER_BUTTON_B;check(menu.event(c,pad)&&!menu.isOpen(),"Controller cancel");
        }
        std::array<unsigned char,64> base{};std::array<unsigned char,16> smallerMip{};std::array<unsigned char,4> one{7,8,9,10};
        const std::array<IRenderBackend::WorldTextureMipLevel,3> chain{{{base.data(),4,4},{smallerMip.data(),2,2},{one.data(),1,1}}};
        const unsigned char* data=base.data();auto levels=chain.data();std::uint32_t count=3;int w=4,h=4;
        engine::render::texture_quality::Selection select;select.reduce(2,data,w,h,10497,10497,true,levels,count);
        check(w==1&&h==1&&count==1&&data[0]==7,"Authored mip reduction");
        levels=nullptr;count=0;w=4;h=4;data=base.data();
        select.reduce(1,data,w,h,10497,10497,false,levels,count);check(w==2&&h==2&&count==2,"Generated mip reduction");
        levels=nullptr;count=0;w=h=1;data=one.data();
        engine::render::texture_quality::Selection tiny;tiny.reduce(2,data,w,h,10497,10497,true,levels,count);
        check(w==1&&h==1&&count==1&&data[0]==7,"Tiny mip reduction");
        engine::render::WorldMaterialProfile profile;profile.textureMipDrop=3;reject([&]{profile.validate();});
        std::cout<<"Graphics settings contracts passed: "<<mode<<'\n';return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
