#define SDL_MAIN_HANDLED
#include "game/field/presentation/ExplorationPresentation.h"
#include "game/field/presentation/OutskirtHairWind.h"
#include "game/field/OutskirtLocomotion.h"
#include "game/battle/presentation/BattleRulesOverlay.h"
#include "game/battle/presentation/BattleMenus.h"
#include "game/field/presentation/FieldMenuOverlay.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/input/SdlInputReplay.h"
#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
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
    CHECK(engine::editor::kEditorProjectPluginAbiVersion==66);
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
    {
        std::string why;
        const auto initial=configured.player().center;
        const auto down=[&](float x,float z) {return configured.walkthroughStart({x,4,z},{x,-1,z},&why);};
        CHECK(!down(18,18)&&!why.empty()); // outside the floor
        CHECK(!down(-8,-3)&&!why.empty()); // steep
        CHECK(!down(0,-.8f)&&!why.empty()); // floor is visible but the wall blocks the capsule
        CHECK(!down(-1,3)&&!why.empty()); // occupied
        CHECK(!configured.walkthroughStart({0,1,1},{0,1,-2},&why));
        CHECK(down(-5,-3)&&down(3,3)); // usable ramp and a non-blocking sensor
        const auto farClip=configured.walkthroughStart({1,2.172f,4.738f},{1,-779.421f,-620.537f},&why);
        CHECK(farClip&&glm::distance(farClip->center,glm::vec3(1,.906f,3))<.01f);
        const auto start=configured.walkthroughStart({-2,3,3},{2,-1,3},&why);
        CHECK(start&&why.empty()&&configured.player().center==initial);
        auto stale=*start;
        stale.center.y+=.1f;
        CHECK(!configured.startWalkthroughAt(stale,&why)&&configured.player().center==initial);
        CHECK(configured.startWalkthroughAt(*start,&why)&&why.empty());
        CHECK(glm::distance(configured.player().center,glm::vec3(1,.906f,3))<.01f);
        CHECK(configured.cameraPose().forward.x>.9f);
        configured.reset();
        CHECK(glm::distance(configured.player().center,initial)<.001f);
    }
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
    std::array<engine::render::model_types::AnimationClip, 4> clips;
    for (auto& clip : clips) clip.durationSec = 1.0f;
    auto binding = outskirtLocomotionClips(clips);
    CHECK(binding && binding->idle == 1 && binding->walk == 2 && binding->run == 3);
    clips[0].name = "Anim22";
    clips[1].name = "Idle";
    clips[2].name = "Run";
    CHECK(!outskirtLocomotionClips(clips));
    clips[3].name = "Walk";
    binding = outskirtLocomotionClips(clips);
    CHECK(binding && binding->idle == 1 && binding->walk == 3 && binding->run == 2);
    const auto reordered = outskirtLocomotionPose(1.5f, .25f, 1.0f, 1.0f, .5f, *binding);
    CHECK(reordered.baseClipIndex == 3 && reordered.targetClipIndex == 2);
    clips[0].name = "Walk";
    CHECK(!outskirtLocomotionClips(clips));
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
void characterWind(const std::filesystem::path& dir) {
    using engine::render::gltf::scene::GltfSceneAsset;
    using engine::render::gltf::scene::GltfScenePose;
    using cyberpunk::field::presentation::OutskirtHairWind;

    GltfSceneAsset wall;
    wall.nodes.resize(1);
    wall.nodes[0].name = "Bar shell repaired";
    auto& shell = wall.primitives.emplace_back();
    shell.nodeIndex = 0;
    shell.boundsValid = true;
    shell.boundsMin = {-1.f, 0.f, -1.f};
    shell.boundsMax = {1.f, 3.f, 1.f};
    cyberpunk::environment::OutdoorWind outdoor;
    outdoor.bind(wall);
    engine::render::WorldWindSnapshot wind;
    wind.velocity = {20.f, 0.f};
    CHECK(outdoor.characterWind(wind, {-2.f, 1.f, 0.f}).x == 20.f);
    const auto sheltered = outdoor.characterWind(wind, {2.f, 1.f, 0.f});
    CHECK(sheltered.x > 3.f && sheltered.x < 5.f);
    CHECK(outdoor.characterWind(wind, {10.f, 1.f, 0.f}).x == 20.f);

    GltfSceneAsset character;
    character.nodeNames = {"Head", "Tip"};
    character.skins.resize(1);
    character.skins[0].joints = {0, 1};
    auto& hair = character.primitives.emplace_back();
    hair.nodeIndex = 0;
    hair.skinIndex = 0;
    const auto profile = dir / "hair-wind.json";
    {
        std::ofstream out(profile);
        out << R"({"schema":"phlosion-field-hair-wind-v1","controls":[{"joint":"Tip",
                   "displacement_at_20_m":0.05,"response_hz":2,"flutter_hz":0}]})";
    }
    OutskirtHairWind driver(character, profile);
    const GltfScenePose rest = [] {
        GltfScenePose pose;
        pose.global = {glm::mat4(1.f)};
        pose.palettes = {{glm::mat4(1.f), glm::mat4(1.f)}};
        return pose;
    }();
    GltfScenePose pose;
    for (int tick = 0; tick <= 60; ++tick) {
        pose = rest;
        driver.apply(pose, glm::mat4(1.f), tick, 0, false, {20.f, 0.f}, tick / 60.);
        CHECK(pose.palettes[0][0] == rest.palettes[0][0]);
    }
    const float displacement = pose.palettes[0][1][3].x;
    CHECK(displacement > .049f && displacement < .051f);
    pose = rest;
    driver.apply(pose, glm::mat4(1.f), 60, 0, false, {-20.f, 0.f}, 1.);
    CHECK(pose.palettes[0][1][3].x == displacement);
    pose = rest;
    driver.apply(pose, glm::mat4(1.f), 61, 0, true, {20.f, 0.f}, 61. / 60.);
    CHECK(pose.palettes == rest.palettes);
    pose = rest;
    driver.apply(pose, glm::mat4(1.f), 61, 1, false, {0.f, 0.f}, 61. / 60.);
    CHECK(pose.palettes == rest.palettes);

    character.nodes.resize(2);
    character.nodes[0].name = "Near";
    character.nodes[1].name = "Far";
    character.primitives.push_back(character.primitives.front());
    character.primitives[1].nodeIndex = 1;
    character.skins[0].joints = {0, 1, 2, 3};
    {
        std::ofstream out(profile);
        out << R"({"schema":"phlosion-field-hair-wind-v2","banks":[{"draws":["Near","Far"],"feathers":[
                  [0.5,0,0,0,1,0,0.4,2,1.6,0],[0,0,0.5,1,0,0,0.38,2,2.25,1.8],
                  [0.25,0,0.25,0,1,0,0,2,1.5,0]]}]})";
    }
    OutskirtHairWind feathers(character, profile);
    GltfScenePose featherRest;
    featherRest.global = {glm::mat4(1.f), glm::mat4(1.f)};
    featherRest.palettes.resize(2, std::vector<glm::mat4>(4, glm::mat4(1.f)));
    pose = featherRest;
    feathers.apply(pose, glm::mat4(1.f), 0, 0, false, {0.f, 0.f}, 0.);
    CHECK(pose.palettes == featherRest.palettes);
    for (int tick = 1; tick <= 30; ++tick) {
        pose = featherRest;
        feathers.apply(pose, glm::mat4(1.f), tick, 0, false, {10.f, 18.f}, tick / 60.);
    }
    CHECK(pose.palettes[0] == pose.palettes[1]);
    CHECK(pose.palettes[0][0] == glm::mat4(1.f));
    CHECK(pose.palettes[0][3] == glm::mat4(1.f));
    const glm::vec4 rootA(.5f, 0.f, 0.f, 1.f), rootB(0.f, 0.f, .5f, 1.f);
    const auto motionA = pose.palettes[0][1] * (rootA + glm::vec4(0.f,.1f,0.f,0.f));
    const auto motionB = pose.palettes[0][2] * (rootB + glm::vec4(.1f,0.f,0.f,0.f));
    CHECK(glm::length(pose.palettes[0][1] * rootA - rootA) < 1e-6f);
    CHECK(glm::length(pose.palettes[0][2] * rootB - rootB) < 1e-6f);
    CHECK(glm::length(motionA - rootA - glm::vec4(0.f,.1f,0.f,0.f)) > .01f);
    CHECK(glm::length(motionB - rootB - glm::vec4(.1f,0.f,0.f,0.f)) > .01f);
    CHECK(glm::length((motionA - rootA) - (motionB - rootB)) > .05f);
    pose = featherRest;
    feathers.apply(pose, glm::mat4(1.f), 31, 0, true, {10.f,18.f}, 31. / 60.);
    CHECK(pose.palettes == featherRest.palettes);

    // Hold the scalp center fixed while the head turns in still air.
    const auto center = glm::vec3(.25f, 0.f, .25f);
    const auto turn = glm::translate(glm::mat4(1.f), center) *
        glm::rotate(glm::mat4(1.f), .9f, glm::vec3(0.f,1.f,0.f)) *
        glm::translate(glm::mat4(1.f), -center);
    float peakTurn = 0.f;
    for (int tick = 32; tick <= 39; ++tick) {
        pose = featherRest;
        feathers.apply(pose, turn, tick, 0, true, {0.f,0.f}, tick / 60.);
        peakTurn = std::max(peakTurn, feathers.state().at("head_turn_radians_per_s").get<float>());
    }
    const auto moving = feathers.state();
    CHECK(moving.at("head_speed_mps").get<float>() < .001f);
    CHECK(peakTurn > 2.f);
    CHECK(moving.at("head_turn_radians_per_s").get<float>() < peakTurn);
    CHECK(moving.at("peak_bend_degrees").get<float>() > .025f);
    CHECK(glm::length(pose.palettes[0][1] * rootA - rootA) < 1e-6f);
    CHECK(pose.palettes[0] == pose.palettes[1]);
    const auto held = pose.palettes;
    pose = featherRest;
    feathers.apply(pose, turn, 39, 0, true, {0.f,0.f}, 39. / 60.);
    CHECK(pose.palettes == held);

    for (int tick = 40; tick <= 110; ++tick) {
        pose = featherRest;
        feathers.apply(pose, turn, tick, 0, true, {0.f,0.f}, tick / 60.);
    }
    CHECK(feathers.state().at("peak_bend_degrees").get<float>() < .01f);

    const auto relocated = glm::translate(turn, glm::vec3(0.f,0.f,2.f));
    pose = featherRest;
    feathers.apply(pose, relocated, 111, 0, true, {0.f,0.f}, 111. / 60.);
    CHECK(pose.palettes == featherRest.palettes);
    CHECK(feathers.state().at("head_speed_mps") == 0.f);

    // A guide drives two palette entries on both detail levels, with a fixed root
    // and two moving segments. The inner wind pushes against the contact sphere.
    {
        std::ofstream out(profile);
        out << R"({"schema":"phlosion-field-hair-wind-v3",
          "guides":[{"name":"Fringe", "points":[[0,0,0],[0,0.045,0],[0.006,0.094,0]],
                     "stiffness":110,"damping":11,"wind_influence":1}],
          "colliders":[{"name":"Scalp", "start":[0.027,0.061,0],"end":[0.027,0.061,0],"radius_m":0.027}],
          "banks":[{"draws":["Near","Far"],"feathers":[[0,0,0,0,1,0,0.4,2,1.6,0,0,0.094]]}]})";
    }
    OutskirtHairWind guided(character, profile);
    pose = featherRest;
    guided.apply(pose, glm::mat4(1.f), 0, 0, false, {0.f,0.f}, 0.);
    CHECK(pose.palettes == featherRest.palettes);
    bool contacted = false;
    for (int tick = 1; tick <= 60; ++tick) {
        pose = featherRest;
        guided.apply(pose, glm::mat4(1.f), tick, 0, false, {20.f, 0.f}, tick / 60.);
        const auto row = guided.state().at("guides").at(0);
        CHECK(row.at("clearance_m").get<float>() > -.0005f);
        contacted |= !row.at("contacts").empty();
    }
    CHECK(contacted);
    CHECK(guided.state().at("guided_feathers") == 1);
    CHECK(pose.palettes[0] == pose.palettes[1]);
    const auto& p = pose.palettes[0];
    const glm::vec4 root(0,0,0,1), middle(0,.047f,0,1);
    CHECK(glm::length(p[2] * root - root) < 1e-6f);
    CHECK(glm::length(p[2] * middle - p[1] * middle) < 1e-6f);
    CHECK(glm::length(p[2] * glm::vec4(0,.094f,0,1) - p[1] * glm::vec4(0,.094f,0,1)) > .002f);
    pose = featherRest;
    guided.apply(pose, glm::mat4(1.f), 61, 0, true, {20.f, 0.f}, 61. / 60.);
    CHECK(pose.palettes == featherRest.palettes);
    CHECK(guided.state().at("guides").at(0).at("tip_offset_m") == 0.f);

    nlohmann::json protectedProfile;
    { std::ifstream in(profile); in >> protectedProfile; }
    protectedProfile["colliders"] = nlohmann::json::array();
    protectedProfile["banks"][0]["contact_probes"] = nlohmann::json::array({
        {{"ribbon", 0}, {"samples", {{0.f,.094f,0.f,-1.f,0.f,0.f,.002f,1.f,0.f}}}}
    });
    { std::ofstream out(profile); out << protectedProfile; }
    OutskirtHairWind protectedHair(character, profile);
    const glm::vec4 tipSample(0.f,.094f,0.f,1.f);
    bool limited = false;
    for (int tick = 0; tick <= 60; ++tick) {
        pose = featherRest;
        protectedHair.apply(pose, glm::mat4(1.f), tick, 0, false, {20.f,0.f}, tick / 60.);
        CHECK((pose.palettes[0][1] * tipSample).x <= .00201f);
        CHECK(pose.palettes[0] == pose.palettes[1]);
        limited |= protectedHair.state().at("contact_limited_feathers") == 1;
    }
    CHECK(limited);
    for (int tick = 61; tick <= 145; ++tick) {
        pose = featherRest;
        protectedHair.apply(pose, glm::mat4(1.f), tick, 0, false, {-10.f,0.f}, tick / 60.);
    }
    CHECK((pose.palettes[0][1] * tipSample).x < -.005f);
    CHECK(glm::length(pose.palettes[0][2] * root - root) < 1e-6f);

    auto neighborProfile = protectedProfile;
    neighborProfile["banks"][0].erase("contact_probes");
    auto adjacent = neighborProfile["guides"][0];
    adjacent["name"] = "Adjacent";
    adjacent["points"] = {{.04,0,0},{.04,.045,0},{.046,.094,0}};
    adjacent["wind_influence"] = 0;
    neighborProfile["guides"].push_back(adjacent);
    { std::ofstream out(profile); out << neighborProfile; }
    OutskirtHairWind independent(character, profile);
    neighborProfile["neighbor_contacts"] = nlohmann::json::array({
        {{"guides", {"Fringe","Adjacent"}}, {"points", {2,2}}, {"distance_m", .035}}
    });
    { std::ofstream out(profile); out << neighborProfile; }
    OutskirtHairWind together(character, profile);
    bool spread = false;
    for (int tick = 0; tick <= 72; ++tick) {
        pose = featherRest;
        independent.apply(pose, glm::mat4(1.f), tick, 0, false, {18.f,0.f}, tick / 60.);
        pose = featherRest;
        together.apply(pose, glm::mat4(1.f), tick, 0, false, {18.f,0.f}, tick / 60.);
        const auto state = together.state();
        const auto nominal = independent.state().at("guides");
        const auto a = nominal[0].at("points")[2].get<std::array<float,3>>();
        const auto b = nominal[1].at("points")[2].get<std::array<float,3>>();
        const float freeGap = glm::distance(glm::vec3(a[0],a[1],a[2]),glm::vec3(b[0],b[1],b[2]));
        const auto adjusted = state.at("neighbor_gaps")[0].at("m").get<float>();
        if (state.at("active_neighbor_contacts") == 1 && adjusted > freeGap + .002f) spread = true;
        CHECK(pose.palettes[0] == pose.palettes[1]);
        CHECK(glm::length(pose.palettes[0][2] * root - root) < 1e-6f);
    }
    CHECK(spread);

    auto collarCharacter = character;
    auto& shoulder = collarCharacter.primitives.emplace_back(collarCharacter.primitives[0]);
    shoulder.nodeIndex = 2;
    collarCharacter.nodes.emplace_back().name = "Shoulder";
    shoulder.vertices.resize(1);
    shoulder.vertices.front().weight0 = 1.f;
    collarCharacter.primitives[0].vertices.resize(1);
    auto& tip = collarCharacter.primitives[0].vertices.front();
    tip.joint1 = 1.f;
    tip.weight0 = .5f;
    tip.weight1 = .5f;
    auto collarProfile = neighborProfile;
    collarProfile["schema"] = "phlosion-field-hair-wind-v2";
    collarProfile["banks"][0]["feathers"] = {{0,0,0,0,1,0,.4,2,1.6,0},
                                             {0,0,0,0,1,0,.4,2,1.6,0},
                                             {0,0,0,0,1,0,.4,2,1.6,0}};
    collarProfile["garment_contact"] = {{"escape_direction",{0,1,0}},
        {"max_lift_m",.04}, {"probe_min",{-.1,-.1,-.1}}, {"probe_max",{.1,.1,.1}},
        {"spheres",nlohmann::json::array({{{"draw","Shoulder"},{"anchor",{0,0,0}},
                                          {"center",{0,-.005,0}},{"radius_m",.02}}})}};
    { std::ofstream out(profile); out << collarProfile; }
    OutskirtHairWind collar(collarCharacter, profile);
    auto coatRest = featherRest;
    coatRest.global.push_back(glm::mat4(1.f));
    coatRest.palettes.push_back(coatRest.palettes.front());
    pose = coatRest;
    collar.apply(pose, glm::mat4(1.f), 0, 0, false, {0.f,0.f}, 0.);
    CHECK(collar.state()["garment_contacts"] == 1);
    CHECK(std::abs(pose.palettes[0][1][3].y - .03f) < .0001f);
    CHECK(pose.palettes[0] == pose.palettes[1]);
    CHECK(pose.palettes[0][0] == glm::mat4(1.f));
    CHECK(pose.palettes[0][2] == glm::mat4(1.f));
    const float inContact = pose.palettes[0][1][3].y;
    pose = coatRest;
    pose.palettes[2][0][3].x = .25f;
    collar.apply(pose, glm::mat4(1.f), 1, 0, false, {0.f,0.f}, 1. / 60.);
    CHECK(pose.palettes[0][1][3].y > 0.f && pose.palettes[0][1][3].y < inContact);
    pose = coatRest;
    pose.palettes[2][0][3].x = .25f;
    collar.apply(pose, glm::mat4(1.f), 2, 1, false, {0.f,0.f}, 2. / 60.);
    CHECK(pose.palettes[0][1] == glm::mat4(1.f));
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
        std::filesystem::create_directories(dir);extension();policy();outskirtLocomotion();characterWind(dir);malformed(dir);reconnectSelection(dir);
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
