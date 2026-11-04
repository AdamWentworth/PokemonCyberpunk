#define SDL_MAIN_HANDLED
#include "game/field/presentation/ExplorationPresentation.h"
#include "game/field/OutskirtLocomotion.h"
#include "game/battle/presentation/BattleRulesOverlay.h"
#include "game/battle/presentation/BattleMenus.h"
#include "game/field/presentation/FieldMenuOverlay.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/input/SdlInputReplay.h"
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <limits>

using namespace engine;
namespace {
#define CHECK(x) do { if(!(x))throw std::runtime_error(std::string(__func__)+":"+std::to_string(__LINE__)+" " #x); } while(false)
void extension() {
    engine::editor::EditorSdlGameInputExtension e{1,sizeof(engine::editor::EditorSdlGameInputExtension),engine::editor::kEditorSdlGameInputFingerprint,
        [](engine::editor::IEditorProjectRuntime*,const engine::editor::EditorSdlGameInputContext*){},
        [](engine::editor::IEditorProjectRuntime*,const engine::editor::EditorSdlGameInputContext*,const SDL_Event*){},
        [](engine::editor::IEditorProjectRuntime*,const engine::editor::EditorSdlGameInputContext*){}};
    std::string error;CHECK(engine::editor::validateEditorSdlGameInput(&e,error));CHECK(!engine::editor::validateEditorSdlGameInput(nullptr,error));
    e.version=2;CHECK(!engine::editor::validateEditorSdlGameInput(&e,error));e.version=1;
    e.structureSize=8;CHECK(!engine::editor::validateEditorSdlGameInput(&e,error));e.structureSize=sizeof(e);
    e.layoutFingerprint^=1;CHECK(!engine::editor::validateEditorSdlGameInput(&e,error));e.layoutFingerprint^=1;
    e.event=nullptr;CHECK(!engine::editor::validateEditorSdlGameInput(&e,error));
    CHECK(engine::editor::kEditorProjectPluginAbiVersion==59);
}
engine::editor::EditorSdlGameInputContext context() {return {42,true,true,true,false,true,true,false,true,{20,30,640,360}};}
void restoredMenuInput() {
    using cyberpunk::battle::presentation::BattleMenus;
    using Command=BattleMenus::Command;
    BattleMenus menus;auto c=context();
    const auto key=[&](SDL_Keycode code,bool down,Uint32 window=42){
        SDL_Event e{};e.type=down?SDL_KEYDOWN:SDL_KEYUP;e.key.windowID=window;e.key.keysym.sym=code;
        menus.event(c,e);
    };
    const auto tick=[&](){menus.end(c);const auto intent=menus.tick();menus.begin(c);return intent;};
    menus.begin(c);key(SDLK_RETURN,true);CHECK(tick().command==Command::Confirm);
    CHECK(tick().command==Command::None);key(SDLK_RETURN,false);tick();
    c.paused=true;menus.begin(c);key(SDLK_RETURN,true);CHECK(tick().command==Command::None);
    c.paused=false;menus.begin(c);CHECK(tick().command==Command::None);
    key(SDLK_RETURN,false);tick();key(SDLK_RETURN,true);CHECK(tick().command==Command::Confirm);
    key(SDLK_RETURN,false);tick();
    c.windowFocused=false;menus.begin(c);key(SDLK_ESCAPE,true);CHECK(tick().command==Command::None);
    c.windowFocused=true;menus.begin(c);CHECK(tick().command==Command::None);
    key(SDLK_ESCAPE,false);tick();key(SDLK_ESCAPE,true);CHECK(tick().command==Command::Back);
    key(SDLK_ESCAPE,false);tick();
    key(SDLK_RIGHT,true);auto next=tick();CHECK(next.command==Command::Navigate && next.value==2);
    CHECK(tick().command==Command::None);key(SDLK_RIGHT,false);tick();
    key(SDLK_DOWN,true);next=tick();CHECK(next.command==Command::Navigate && next.value==1);
    key(SDLK_DOWN,false);tick();
    key(SDLK_RETURN,true,99);CHECK(tick().command==Command::None);
    key(SDLK_RETURN,false,99);tick();key(SDLK_RETURN,true);key(SDLK_ESCAPE,true);
    CHECK(tick().command==Command::Back);
    key(SDLK_RETURN,false);key(SDLK_ESCAPE,false);tick();
    SDL_Event click{};click.type=SDL_MOUSEBUTTONDOWN;click.button.windowID=c.windowId;
    click.button.button=SDL_BUTTON_LEFT;click.button.x=c.viewport.x+100;click.button.y=c.viewport.y+70;
    menus.event(c,click);next=tick();CHECK(next.command==Command::Click && next.x==100 && next.y==70);
    menus.reset();CHECK(tick().command==Command::None);
}
void restoredMenuControllers() {
    using cyberpunk::battle::presentation::BattleMenus;
    using Command=BattleMenus::Command;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
    const int first=SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,6,15,0);
    const int second=SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,6,15,0);
    CHECK(first>=0 && second>=0);
    auto* a=SDL_JoystickOpen(first);auto* b=SDL_JoystickOpen(second);CHECK(a&&b);
    {
        BattleMenus menus;menus.inheritController(SDL_JoystickInstanceID(b));auto c=context();
        menus.begin(c);
        const auto tick=[&](){menus.end(c);const auto intent=menus.tick();menus.begin(c);return intent;};
        tick();
        CHECK(SDL_JoystickSetVirtualButton(a,0,1)==0);CHECK(tick().command==Command::None);
        CHECK(SDL_JoystickSetVirtualButton(b,0,1)==0);CHECK(tick().command==Command::Confirm);
        CHECK(SDL_JoystickSetVirtualButton(a,0,0)==0);CHECK(SDL_JoystickSetVirtualButton(b,0,0)==0);tick();
        CHECK(SDL_JoystickSetVirtualAxis(b,0,26000)==0);auto move=tick();
        CHECK(move.command==Command::Navigate && move.value==2);CHECK(tick().command==Command::None);
        CHECK(SDL_JoystickDetachVirtual(second)==0);CHECK(tick().command==Command::None);
        // Select the remaining pad while A is held: selection must wait for a fresh press.
        CHECK(SDL_JoystickSetVirtualButton(a,0,1)==0);SDL_GameControllerUpdate();
        SDL_Event select{};select.type=SDL_CONTROLLERBUTTONDOWN;select.cbutton.which=SDL_JoystickInstanceID(a);
        select.cbutton.button=SDL_CONTROLLER_BUTTON_START;menus.event(c,select);
        CHECK(tick().command==Command::None);
        CHECK(SDL_JoystickSetVirtualButton(a,0,0)==0);tick();
        CHECK(SDL_JoystickSetVirtualButton(a,0,1)==0);CHECK(tick().command==Command::Confirm);
    }
    SDL_JoystickClose(b);SDL_JoystickClose(a);CHECK(SDL_JoystickDetachVirtual(first)==0);
}
void restoredMenuHitboxes() {
    using cyberpunk::field::presentation::fieldMenuOptionAt;
    nlohmann::json state={{"screen","party"},{"options",{"Umbreon","Espeon","Exit"}},
        {"presentation",{{"progress",1}}}};
    for(const auto [width,height]:{std::pair{832,468},std::pair{840,360}}) {
        const float scale=std::min(width/640.0f,height/480.0f);
        const auto hit=[&](int x,int y){return fieldMenuOptionAt(state,
            static_cast<int>((width-640*scale)/2+x*scale),static_cast<int>((height-480*scale)/2+y*scale),width,height);};
        CHECK(hit(100,120)==0 && hit(100,250)==1 && hit(500,410)==2 && hit(600,100)==-1);
        state["screen"]="party-action";state["options"]={"SUMMARY","SWITCH","CANCEL"};
        CHECK(hit(470,361)==0 && hit(470,390)==1 && hit(470,420)==2 && hit(100,120)==-1);
        state["screen"]="items";state["options"]={"POTION","CANCEL"};
        CHECK(hit(350,155)==0 && hit(350,187)==1);
        state["screen"]="item-action";CHECK(hit(100,155)==0 && hit(100,188)==1 && hit(350,155)==-1);
        state["screen"]="summary";state["summary_page"]=1;state["move_info"]=false;
        CHECK(hit(560,50)==-2 && hit(440,50)==0);
        state["move_info"]=true;CHECK(hit(440,50)==-1);
        state["presentation"]["progress"]=.5;CHECK(hit(560,50)==-1);
        state["presentation"]["progress"]=1;state["screen"]="party";state["options"]={"Umbreon","Espeon","Exit"};
    }
}
void battleHudHitboxes() {
    nlohmann::json state={{"screen","command"},{"options",nlohmann::json::array({
        {{"label","FIGHT"}},{{"label","POKEMON"}},{{"label","ITEM"}},{{"label","CALL"}}
    })}};
    for(const auto [width,height]:{std::pair{832,468},std::pair{840,360}}) {
        const float s=std::min({1.0f,height/400.0f,width/640.0f});
        const float left=38*s, top=height-121*s;
        const float commandScale=std::min({1.0f,height/480.0f,width/640.0f});
        for(int index=0;index<4;++index) {
            const int x=static_cast<int>((index>=2 ? 261 : 121)*commandScale);
            const int y=static_cast<int>(height-(480-(index%2 ? 406 : 378))*commandScale);
            CHECK(cyberpunk::battle::presentation::battleRulesOptionAt(state,x,y,width,height)==index);
        }
        state["screen"]="move";
        state["options"]=nlohmann::json::array({
            {{"label","BITE"}},{{"label","QUICK ATTACK"}},
            {{"label","SNARL"}},{{"label","TACKLE"}},{{"label","BACK"}}
        });
        for(int index=0;index<4;++index) {
            const int x=static_cast<int>((index>=2 ? 310 : 145)*commandScale);
            const int y=static_cast<int>(height-(480-(index%2 ? 406 : 378))*commandScale);
            CHECK(cyberpunk::battle::presentation::battleRulesOptionAt(state,x,y,width,height)==index);
        }
        CHECK(cyberpunk::battle::presentation::battleRulesOptionAt(state,
              static_cast<int>(520*commandScale),
              static_cast<int>(height-90*commandScale),width,height)==-1);
        state["screen"]="command";
        state["options"]=nlohmann::json::array({
            {{"label","FIGHT"}},{{"label","POKEMON"}},{{"label","ITEM"}},{{"label","CALL"}}
        });
        CHECK(cyberpunk::battle::presentation::battleRulesOptionAt(state,
              static_cast<int>(350*commandScale),
              static_cast<int>(height-90*commandScale),width,height)==-1);
        CHECK(cyberpunk::battle::presentation::battleRulesOptionAt(state,width/2,20,width,height)==-1);
        state["screen"]="target";
        state["party"]=nlohmann::json::array({
            {{"name","Umbreon"}},{{"name","Espeon"}},
            {{"name","Zigzagoon"}},{{"name","Poochyena"}}
        });
        state["options"]=nlohmann::json::array({
            {{"label","Zigzagoon 52/52"}},{{"label","Poochyena 55/55"}}
        });
        const float t=std::min({1.0f,height/480.0f,width/640.0f});
        CHECK(cyberpunk::battle::presentation::battleRulesOptionAt(state,
              static_cast<int>(width-(640-378)*t+31*t),
              static_cast<int>(48*t+31*t),width,height)==0);
        CHECK(cyberpunk::battle::presentation::battleRulesOptionAt(state,
              static_cast<int>(width-(640-402)*t+31*t),
              static_cast<int>(114*t+31*t),width,height)==1);
        CHECK(cyberpunk::battle::presentation::battleRulesOptionAt(state,static_cast<int>(left+49*s),
              static_cast<int>(top+48*s),width,height)==-1);
        state["options"]=nlohmann::json::array({
            {{"label","Umbreon 83/83"}},{{"label","Espeon 85/85"}}
        });
        CHECK(cyberpunk::battle::presentation::battleRulesOptionAt(state,
              static_cast<int>((37+194)*t),
              static_cast<int>((48+31)*t),width,height)==0);
        CHECK(cyberpunk::battle::presentation::battleRulesOptionAt(state,
              static_cast<int>((13+194)*t),
              static_cast<int>((114+31)*t),width,height)==1);
        state["screen"]="command";
        state["options"]=nlohmann::json::array({
            {{"label","FIGHT"}},{{"label","POKEMON"}},{{"label","ITEM"}},{{"label","CALL"}}
        });
    }
}
void policy() {
    for(int w:{1,7,63,641,1200})for(int h:{1,9,100,361,800})for(auto ratio:{glm::ivec2(16,9),glm::ivec2(21,9)}) {
        const auto r=engine::editor::fitGameViewport(w,h,ratio.x,ratio.y);
        CHECK(r.width<=w&&r.height<=h&&r.width*ratio.y==r.height*ratio.x);
        CHECK(r.x>=0&&r.y>=0&&2*r.x+r.width<=w&&2*r.y+r.height<=h);
    }
    auto c=context();CHECK(engine::editor::gameInputEnabled(c));
    for(int gate=0;gate<7;++gate){auto d=c;switch(gate){case 0:d.windowFocused=false;break;case 1:d.activeGameViewport=false;break;case 2:d.playing=false;break;case 3:d.paused=true;break;case 4:d.viewportFocused=false;break;case 5:d.textEditing=true;break;default:d.viewport.width=0;break;}CHECK(!engine::editor::gameInputEnabled(d));}
    CHECK(engine::editor::gamePointerInside(c,20,30));CHECK(!engine::editor::gamePointerInside(c,660,30));
    input::InputActions actions;CHECK(actions.define({"reset",input::ActionKind::Button,{input::KeyBinding{InputEvent::Key::R}}}));
    input::SdlGameInput input(actions,42,false);input.begin(c);
    SDL_Event key{};key.type=SDL_KEYDOWN;key.key.windowID=42;key.key.keysym.sym=SDLK_r;input.event(c,key);
    key.type=SDL_KEYUP;input.event(c,key);input.end(c); // No tick this render frame.
    input.begin(c);input.end(c);actions.advanceFrame();input::ActionState state;CHECK(actions.state("reset",state));CHECK(state.pressed&&state.released&&!state.down);
    actions.advanceFrame();CHECK(actions.state("reset",state));CHECK(!state.pressed&&!state.released); // Catch-up tick consumes nothing twice.
    key.type=SDL_KEYDOWN;key.key.repeat=1;input.event(c,key);input.event(c,key);actions.advanceFrame();CHECK(actions.state("reset",state));CHECK(!state.down&&!state.pressed);
    key.key.repeat=0;key.key.windowID=99;input.event(c,key);actions.advanceFrame();CHECK(actions.state("reset",state));CHECK(!state.down);
    SDL_Event mouse{};mouse.type=SDL_MOUSEBUTTONDOWN;mouse.button.windowID=42;mouse.button.button=SDL_BUTTON_RIGHT;mouse.button.x=40;mouse.button.y=40;input.event(c,mouse);
    mouse={};mouse.type=SDL_MOUSEMOTION;mouse.motion.windowID=42;mouse.motion.x=50;mouse.motion.y=50;mouse.motion.xrel=20;input.event(c,mouse);
    input.begin(c);input.end(c);CHECK(std::abs(input.takeLookDelta().x+.12f)<.0001f);CHECK(input.takeLookDelta()==glm::vec2(0));
    c.paused=true;input.begin(c);CHECK(!input.dragging());CHECK(input.takeLookDelta()==glm::vec2(0));
    c.paused=false;input.begin(c);input.event(c,mouse);CHECK(input.takeLookDelta()==glm::vec2(0));
    SDL_Event wheel{};wheel.type=SDL_MOUSEWHEEL;wheel.wheel.windowID=42;wheel.wheel.y=1;input.event(c,wheel);input.event(c,wheel);
    input.begin(c);input.end(c);CHECK(input.takeZoomDelta()==-1);CHECK(input.takeZoomDelta()==0);
    input.event(c,wheel);c.textEditing=true;input.begin(c);CHECK(input.takeZoomDelta()==0);
    c.textEditing=false;c.viewportHovered=false;input.begin(c);input.event(c,wheel);CHECK(input.takeZoomDelta()==0);
    c.viewportHovered=true;
    auto settings=cyberpunk::field::cameraSettings();settings.desiredDistance=9;settings.initialPitchRadians=.3f;
    cyberpunk::field::ExplorationSession configured("walk",true,settings);configured.reset();
    CHECK(configured.settings().desiredDistance==9&&configured.settings().initialPitchRadians==.3f);
    CHECK(configured.cameraPose().desiredDistance==9&&configured.cameraPose().pitchRadians==.3f);
    cyberpunk::field::ExplorationSession freePlay("walk",false);freePlay.begin(c);
    SDL_Event move{};move.type=SDL_KEYDOWN;move.key.windowID=42;move.key.keysym.sym=SDLK_d;freePlay.event(c,move);
    for(int tick=0;tick<900;++tick){freePlay.begin(c);freePlay.end(c);freePlay.tick();}
    CHECK(freePlay.state().at("resets")==1&&std::abs(freePlay.player().center.x)<.001f&&std::abs(freePlay.player().center.z-4)<.001f);
}
void outskirtLocomotion() {
    using namespace cyberpunk::battle::presentation;
    using namespace cyberpunk::field;
    using namespace cyberpunk::field::presentation;
    const float walk = 2.0f, run = 4.5f;
    for (const auto [amount, speed] : {std::pair{0.0f, 0.0f},
            std::pair{.2f, .5f}, std::pair{.4f, 1.0f},
            std::pair{.8f, 1.6666667f}, std::pair{1.0f, 2.0f},
            std::pair{1.5f, 3.25f}, std::pair{2.0f, 4.5f}}) {
        CHECK(std::abs(outskirtDesiredSpeed(amount, walk, run) - speed) < .0001f);
        const float animation = speed <= walk ? speed / walk :
            1.0f + (speed - walk) / (run - walk);
        CHECK(std::abs(outskirtAnimationAmount(speed, amount, walk, run) - animation) < .0001f);
    }
    CHECK(outskirtMotionAmount(.5f) == 1.0f);
    CHECK(outskirtAnimationAmount(0.0f, 2.0f, walk, run) == .2f);
    const auto slow = outskirtLocomotionPose(.2f, .25f, 1.0f, 1.0f, .5f);
    CHECK(slow.baseClipIndex == 1 && slow.targetClipIndex == 2 &&
          std::abs(slow.crossfadeWeight - .5f) < .0001f &&
          std::abs(slow.baseTimeSec - .25f) < .0001f);
    const auto fast = outskirtLocomotionPose(1.5f, .25f, 1.0f, 1.0f, .5f);
    CHECK(fast.baseClipIndex == 2 && fast.targetClipIndex == 3 &&
          std::abs(fast.crossfadeWeight - .5f) < .0001f &&
          std::abs(fast.targetTimeSec - .125f) < .0001f);
}
nlohmann::json run(const std::string& name,const std::filesystem::path& dir) {
    const auto script=dir/(name+".json");{std::ofstream out(script);out<<cyberpunk::field::replayScript(name).dump(2);}
    input::SdlInputReplay replay(script);cyberpunk::field::ExplorationSession session(name,true);auto c=context();
    session.setTrace((dir/(name+".jsonl")).string());
    for(int f=0;f<150;++f) {
        replay.frame(c);session.begin(c);SDL_Event e{};while(SDL_PollEvent(&e))session.event(c,e);session.end(c);
        if(c.playing&&!c.paused)session.tick();
    }
    const auto state=session.state();CHECK(session.ticks()==120);return state;
}
void malformed(const std::filesystem::path& dir) {
    const auto path=dir/"bad.json";
    for(const auto& events : std::vector<nlohmann::json>{
        {{{"frame",2},{"type","attach"}},{{"frame",1},{"type","detach"}}},
        {{{"frame",1},{"type","axis"},{"index",0},{"value",100}}},
        {{{"frame",1},{"type","state"},{"focus",3}}},
        {{{"frame",1},{"type","motion"},{"x",1e100},{"y",0}}},
        {{{"frame",1},{"type","surprise"}}}}) {
        {std::ofstream out(path);out<<nlohmann::json{{"schema","phlosion-sdl-replay-v1"},{"events",events}};}
        bool rejected=false;try{input::SdlInputReplay replay(path);}catch(const std::exception&){rejected=true;}CHECK(rejected);
    }
    {std::ofstream out(path);out<<std::string(1024*1024+1,' ');}
    bool oversized=false;try{input::SdlInputReplay replay(path);}catch(const std::exception&){oversized=true;}CHECK(oversized);
    nlohmann::json nested=0;for(int i=0;i<20;++i)nested=nlohmann::json{{"nested",nested}};
    {std::ofstream out(path);out<<nested;}
    bool deep=false;try{input::SdlInputReplay replay(path);}catch(const std::exception&){deep=true;}CHECK(deep);
    const auto parseEvents=[&](const nlohmann::json& events,bool accept){
        {std::ofstream out(path);out<<nlohmann::json{{"schema","phlosion-sdl-replay-v1"},{"events",events}};}
        bool parsed=false;try{input::SdlInputReplay replay(path);parsed=true;}catch(const std::exception&){}
        CHECK(parsed==accept);
    };
    for(const std::uint64_t large:{std::numeric_limits<std::uint64_t>::max(),
                                 static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())+1u}) {
        parseEvents({{{"frame",1},{"type","motion"},{"x",large},{"y",0}}},false);
        parseEvents({{{"frame",1},{"type","attach"}},{{"frame",2},{"type","axis"},{"index",0},{"value",large}}},false);
        parseEvents({{{"frame",1},{"type","attach"}},{{"frame",2},{"type","axis"},{"index",large},{"value",0}}},false);
    }
    parseEvents({{{"frame",1},{"type","motion"},{"x",-1000},{"y",1000}},
                 {{"frame",1},{"type","attach"}},{{"frame",2},{"type","axis"},{"index",0},{"value",-32768}},
                 {{"frame",2},{"type","axis"},{"index",5},{"value",32767}}},true);
}
void reconnectSelection(const std::filesystem::path& dir) {
    const auto script=dir/"reconnect-selection.json";
    {std::ofstream out(script);out<<nlohmann::json{{"schema","phlosion-sdl-replay-v1"},{"events",nlohmann::json::array({
        {{"frame",1},{"type","attach"}},
        {{"frame",2},{"type","button"},{"index",6},{"value",1}},
        {{"frame",3},{"type","button"},{"index",6},{"value",0}},
        {{"frame",4},{"type","detach"}},
        {{"frame",5},{"type","attach"}},
        {{"frame",6},{"type","state"},{"viewport_focus",false}},
        {{"frame",6},{"type","button"},{"index",6},{"value",1}},
        {{"frame",7},{"type","button"},{"index",6},{"value",0}},
        {{"frame",8},{"type","state"},{"viewport_focus",true}},
        {{"frame",9},{"type","axis"},{"index",1},{"value",-32767}}
    })}};}
    input::InputActions actions;
    CHECK(actions.define({"move",input::ActionKind::Axis2D,{input::StickBinding{input::GamepadStick::Left}}}));
    input::SdlInputReplay replay(script);
    input::SdlGameInput game(actions,42,false);
    auto c=context();
    for(int frame=1;frame<=10;++frame) {
        replay.frame(c);game.begin(c);
        SDL_Event e{};while(SDL_PollEvent(&e))game.event(c,e);
        game.end(c);actions.advanceFrame();
        if(frame==2)CHECK(actions.selectedController());
        if(frame==4)CHECK(!actions.selectedController());
        if(frame==6){CHECK(!c.viewportFocused);CHECK(actions.selectedController());}
        if(frame==9){input::ActionState state;CHECK(actions.state("move",state));CHECK(state.value.y<-.9f);}
    }
}
}
int main(int argc,char** argv) {
    try {
        battleHudHitboxes();restoredMenuHitboxes();
        CHECK(SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER|SDL_INIT_EVENTS)==0);
        const int ambientDevices=SDL_NumJoysticks();restoredMenuInput();restoredMenuControllers();
        const auto dir=argc>1?std::filesystem::path(argv[1]):std::filesystem::temp_directory_path()/("phlosion-exploration-"+std::to_string(SDL_GetPerformanceCounter()));
        std::filesystem::create_directories(dir);extension();policy();outskirtLocomotion();malformed(dir);reconnectSelection(dir);
        nlohmann::json states;
        for(const auto& name:cyberpunk::field::cases()){states[name]=run(name,dir);std::cout<<name<<" "<<states[name].dump()<<'\n';}
        for(const auto& name:cyberpunk::field::supplementalCases()){states[name]=run(name,dir);std::cout<<name<<" "<<states[name].dump()<<'\n';}
        {std::ofstream out(dir/"states.json");out<<states.dump(2);}
        CHECK(std::abs(states["walk"]["player"][2].get<float>()-2.0f)<.08f);
        CHECK(std::abs(states["run"]["player"][2].get<float>()-1.5f)<.08f);
        CHECK(states["wall-blocked"]["player"][2].get<float>()>-.6f);
        CHECK(states["ramp"]["player"][1].get<float>()>1.1f);
        CHECK(states["stairs"]["player"][1].get<float>()>1.2f);
        CHECK(states["trigger-active"]["sensor"].get<bool>());
        CHECK(states["camera-obstructed"]["camera"]["distance"].get<float>()<2);
        CHECK(states["recovered-reset"]["camera"]["distance"].get<float>()>6.9f);
        CHECK(states["recovered-reset"]["resets"]==1);
        CHECK(states["walk"]["npc_blocked"].get<int>()>=1&&states["walk"]["npc_retries"].get<int>()>=1);
        CHECK(states["steep"]["player"][2].get<float>()>-2.4f&&states["steep"]["player"][1].get<float>()<1.1f);
        CHECK(std::abs(states["ledge-drop"]["player"][0].get<float>()-7)<.01f&&std::abs(states["ledge-drop"]["player"][1].get<float>()-.905f)<.01f);
        // The import path remains CPU-only; drawing is native-host qualification.
        {cyberpunk::field::presentation::ExplorationPresentation presentation;CHECK(presentation.imports().size()==10);}
        CHECK(SDL_NumJoysticks()==ambientDevices);CHECK((SDL_WasInit(SDL_INIT_GAMECONTROLLER)&SDL_INIT_GAMECONTROLLER)!=0);
        SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER|SDL_INIT_EVENTS);std::cout<<"Exploration contracts PASS\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
