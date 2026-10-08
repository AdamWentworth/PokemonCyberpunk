#include "BattlePreview.h"
#include "BattlePerformance.h"
#include "BattleAssetPreview.h"
#include "ExplorationPresentation.h"
#include "engine/core/Environment.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/vfx/portable/PortableEffect.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace {
using namespace engine;
bool battleNavigationEnabled(const editor::EditorSdlGameInputContext& c) {
    return c.windowFocused && c.activeGameViewport && c.viewportFocused &&
           !c.textEditing && c.viewport.width > 0 && c.viewport.height > 0;
}
class Runtime final : public editor::IEditorProjectRuntime {
public:
    bool open(const editor::EditorProjectOpenContext&,std::string* outError) override {
        try {
        assetPreview_.configure(env::get("PHLOSION_VFX_LIBRARY_ROOT").value_or(""),
            env::get("PHLOSION_COLOSSEUM_MODEL_ROOT").value_or(""));
        automation_=env::get("PHLOSION_EXPLORATION_AUTOMATION").value_or("0")=="1";
        traceBattleClock_=automation_ && env::get("PHLOSION_BATTLE_STARTUP_TRACE").value_or("0")=="1";
        const auto caseName=env::get("PHLOSION_EXPLORATION_CASE").value_or("walk");
        battleMode_=caseName=="outskirt-battle";
        encounterMode_=caseName=="outskirt-encounter";
        if(battleMode_) battle_=std::make_unique<cyberpunk::preview::BattlePreview>(
            env::get("PHLOSION_BATTLE_AUDIO_OUTPUT").value_or("1")=="1");
        else {
            session_=std::make_unique<cyberpunk::preview::ExplorationSession>(caseName,automation_,cyberpunk::preview::configuredCameraSettings());
            session_->setTrace(env::get("PHLOSION_EXPLORATION_TRACE").value_or(""));
            presentation_=std::make_unique<cyberpunk::preview::ExplorationPresentation>(
                session_->caseName()=="outskirt" || encounterMode_, session_->encounterScene());
        }
        if(encounterMode_) preparedBattle_=std::make_unique<cyberpunk::preview::BattlePreview>(
            env::get("PHLOSION_BATTLE_AUDIO_OUTPUT").value_or("1")=="1");
        if(outError)outError->clear();
        return true;
        } catch(const std::exception& exception) {
            if(outError)*outError=exception.what();
            battle_.reset(); preparedBattle_.reset();
            session_.reset();
            presentation_.reset();
            return false;
        }
    }
    void prewarm(IRenderBackend& renderer,const editor::EditorProjectCameraContext&) override {
        renderer.prewarmWorldRenderAssets();
        if(preparedBattle_)preparedBattle_->prewarm(renderer);
        if(battle_)battle_->prewarm(renderer);
    }
    void update(float) override {
        if (!battle_) return;
        const auto now = std::chrono::steady_clock::now();
        const float delta = cameraUpdateTime_ == std::chrono::steady_clock::time_point{}
            ? 0.0f : std::chrono::duration<float>(now - cameraUpdateTime_).count();
        cameraUpdateTime_ = now;
        battle_->navigationFrame(delta);
    }
    void render(const editor::EditorProjectRenderContext& c) override {
        if(!c.renderer)return;
        if(battle_)battle_->draw(*c.renderer,battleTicks_,c.surfaceWidth,c.surfaceHeight,false,
            c.fixedUpdateRemainderSeconds);
        else presentation_->draw(*c.renderer,*session_,c.surfaceWidth,c.surfaceHeight);
    }
    editor::EditorProjectStats stats() const override {
        if(battle_ || (session_ && (session_->caseName()=="outskirt" || encounterMode_))) {
            editor::EditorProjectStats result{.sceneCount=1};
            std::size_t assetIndex=0;
            for(const auto& item : battle_ ? battle_->imports() : presentation_->imports()) {
                result.materialCount += item.at("materials").get<std::uint32_t>();
                const std::uint32_t instances =
                    battle_ && !battle_->usesAuthoredCast() && assetIndex == 1 ? 4u : 1u;
                result.drawClassCount += item.at("primitives").get<std::uint32_t>()*instances;
                result.visibleTriangleCount += item.at("indices").get<std::uint64_t>()/3*instances;
                ++assetIndex;
            }
            return result;
        }
        return {.sceneCount=1,.materialCount=10,.drawClassCount=14,.visibleTriangleCount=168};
    }
    const char* status() const noexcept override {
        if (session_ && session_->indoors())
            return "Outskirt interior: WASD / left stick move; face a resident and press E / A to talk. "
                "Enter / E / A advances; arrows / D-pad choose; Escape / B cancels. Walk through the doorway to leave.";
        if (session_ && session_->story())
            return "Outskirt opening: walk toward the stand to trigger it. Enter / E / A advances dialogue; "
                "F6 resets the approach; F7 skips. Enter the stand to talk to its residents; E / A talks to Willie outside.";
        if (encounterMode_) return "Outskirt: WASD / left stick move; Shift / L3 run; E / A talk to Willie nearby; Escape / Start opens the field menu. "
            "Battle: arrows / D-pad / left stick choose, Enter / A confirm, Escape / B back; WASD / RMB camera; R reset.";
        if (battleMode_ && battle_ && battle_->usesAuthoredCast())
            return "Battle camera: WASD move, Q/E down/up, RMB look, Shift fast, "
                   "wheel dolly, R reset.";
        if (battleMode_)
            return "Provisional Outskirt battle camera and four Wes actor stand-ins.";
        return "WASD / left stick move; Shift / L3 run; RMB / right stick orbit; "
               "wheel / bumpers zoom; R / Back reset; Tab / Start select pad.";
    }
    std::size_t gamePreviewCount() const noexcept override {return 1;}
    editor::EditorProjectGamePreview gamePreview(std::size_t) const noexcept override {
        if (encounterMode_) return {"exploration","Outskirt Stand (temporary)",
            "Prototypes",status(),"fixture/scene"};
        if (battleMode_) {
            const bool cast = battle_ && battle_->usesAuthoredCast();
            return {"battle", cast ? "Wes vs Rider Willie (temporary)" :
                    "Outskirt battle (provisional)",
                    cast ? "Prototypes" : "Samples", status(), "fixture/scene"};
        }
        if(session_ && session_->caseName()=="outskirt")return {"exploration","Outskirt Stand (provisional)","Samples",status(),"fixture/scene"};
        return {"exploration","Public exploration course","Samples",status(),"fixture/scene"};
    }
    bool initializeGamePreview(const editor::EditorProjectGamePreviewContext&,std::string*) override {ready_=true;return true;}
    bool selectGamePreview(const char* id,std::string*) override {
        if(std::string(id)!=(battleMode_?"battle":"exploration"))return false;
        if(selected_)resetGamePreview();
        selected_=true;return true;
    }
    bool gamePreviewReady() const noexcept override {return ready_;}
    std::size_t assetCount() const noexcept override { return cyberpunk::preview::battlePreviewAssets().size(); }
    editor::EditorProjectAsset asset(std::size_t index) const noexcept override { return assetPreview_.asset(index); }
    bool selectAssetPreview(const char* id,const char*,std::string* error) override {
        return assetPreview_.select(id ? id : "", error);
    }
    editor::EditorProjectAssetPreviewInfo assetPreviewInfo() const noexcept override { return assetPreview_.info(); }
    editor::EditorProjectAssetAnimation assetPreviewAnimation(std::size_t index) const noexcept override {
        return assetPreview_.animation(index);
    }
    void setAssetPreviewOptions(const editor::EditorProjectAssetPreviewOptions& options) override { assetPreview_.setOptions(options); }
    void updateAssetPreview(float seconds) override { assetPreview_.update(seconds); }
    void renderAssetPreview(const editor::EditorProjectRenderContext& context) override { assetPreview_.render(context); }
    void resetGamePreview() override {
        gameTimeReset_ = true;
        if (encounterMode_) {
            if (battle_) { battle_->reset(); preparedBattle_=std::move(battle_); }
            session_->resetOpening(); if (session_->fieldMenu()) session_->fieldMenu()->reset(); battleTicks_=0;cameraUpdateTime_={};lastOutcome_="reset";
        } else if(battle_){battle_->reset();battleTicks_=0;cameraUpdateTime_={};}
        else session_->reset();
    }
    void fixedUpdateGamePreview(float dt) override {
        if(std::abs(dt-cyberpunk::preview::fixedDelta)>.00001f)throw std::runtime_error("Fixture requires 60 Hz ticks");
        if (encounterMode_) {
            if (battle_) {
                if (session_->fieldMenu()) session_->fieldMenu()->advancePlayTime();
                if (battle_->complete()) {
                    const auto state = battle_->state(battleTicks_, battleViewport_);
                    lastOutcome_ = battle_->usesRules() ? state["rules"]["outcome"].get<std::string>() :
                        state["encounter"]["cancelled"].get<bool>() ? "cancelled" :
                        state["encounter"]["skipped"].get<bool>() ? "skipped" : "completed";
                    if (battle_->usesRules() && session_->fieldMenu()) session_->fieldMenu()->acceptBattle(state.at("rules"));
                    battle_->reset();preparedBattle_=std::move(battle_);battleTicks_=0;cameraUpdateTime_={};
                    gameTimeReset_ = true;
                    session_->suspendInput();
                } else ++battleTicks_;
            } else {
                session_->tick();
                if (session_->takeEncounterRequest()) {
                    const auto loadStart = std::chrono::steady_clock::now();
                    cyberpunk::preview::BattlePerformance enterTrace("activate-battle");
                    battle_=std::move(preparedBattle_);
                    battle_->inheritMenuController(session_->selectedControllerInstance());
                    if (session_->fieldMenu()) battle_->setFieldState(session_->fieldMenu()->battleState());
                    ++encounterCount_;battleTicks_=0;cameraUpdateTime_={};
                    gameTimeReset_ = true;
                    battleLoadMilliseconds_ = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - loadStart).count();
                    session_->suspendInput();
                }
            }
        } else if(battle_)++battleTicks_;else session_->tick();
    }
    bool consumeGamePreviewTimeReset() override {
        const bool reset = gameTimeReset_;
        gameTimeReset_ = false;
        return reset;
    }
    void renderGamePreview(const editor::EditorProjectRenderContext& c) override {
        cyberpunk::preview::BattlePerformance frameTrace("host-render", frames_+1);
        if(!c.renderer)return;++frames_;c.renderer->beginWorldSceneColorPass(c.surfaceWidth,c.surfaceHeight);
        if (automation_ && !battle_ && frames_ < std::stoi(env::get("PHLOSION_EXPLORATION_CAPTURE_DRAW_FROM").value_or("0"))) {
            c.renderer->endWorldSceneColorPass(); return;
        }
        if(battle_ && presentation_ && battle_->needsSceneSnapshot()) {
            presentation_->draw(*c.renderer,*session_,c.surfaceWidth,c.surfaceHeight);
            battle_->seedSceneSnapshot(*c.renderer);
            c.renderer->beginWorldSceneColorPass(c.surfaceWidth,c.surfaceHeight);
        }
        if(battle_)battle_->draw(*c.renderer,battleTicks_,c.surfaceWidth,c.surfaceHeight,true,
            c.fixedUpdateRemainderSeconds);
        else presentation_->draw(*c.renderer,*session_,c.surfaceWidth,c.surfaceHeight);
        if(!battle_)session_->drawFieldMenuWorld(*c.renderer,c.surfaceWidth,c.surfaceHeight);
        if(battle_)battle_->finishScenePass(*c.renderer,battleTicks_);
        else c.renderer->endWorldSceneColorPass();
        if (traceBattleClock_ && battle_ && frames_ <= 120) {
            const auto state = battle_->state(battleTicks_, {0,0,c.surfaceWidth,c.surfaceHeight});
            std::cout << "[BattleStartup] " << nlohmann::json{
                {"frame",frames_}, {"tick",battleTicks_}, {"encounters",encounterCount_},
                {"mode",state["camera_mode"]}, {"subject",state["camera_subject"]},
                {"random",state["move_camera_random"]}, {"load_ms",battleLoadMilliseconds_}}.dump() << '\n';
        }
        if(battle_)battle_->drawOverlay(*c.renderer,c.surfaceWidth,c.surfaceHeight);
        else session_->drawFieldMenu(*c.renderer,c.surfaceWidth,c.surfaceHeight);
        const int capture=std::stoi(env::get("PHLOSION_BACKEND_SCREENSHOT_FRAME").value_or("160"));
        if(frames_==capture) {
            if(encounterMode_)cyberpunk::preview::writeEncounterHandshake(env::get("PHLOSION_EXPLORATION_HANDSHAKE").value_or(""),"editor",
                env::get("PHLOSION_EXPLORATION_API").value_or(c.renderer->backendId()),*session_,*presentation_,
                battle_.get(),battleTicks_,encounterCount_,lastOutcome_,*c.renderer,c.surfaceWidth,c.surfaceHeight,frames_,battleViewport_);
            else if(battle_)cyberpunk::preview::writeBattleHandshake(env::get("PHLOSION_EXPLORATION_HANDSHAKE").value_or(""),"editor",
                env::get("PHLOSION_EXPLORATION_API").value_or(c.renderer->backendId()),*battle_,*c.renderer,battleTicks_,c.surfaceWidth,c.surfaceHeight,frames_,battleViewport_);
            else cyberpunk::preview::writeHandshake(env::get("PHLOSION_EXPLORATION_HANDSHAKE").value_or(""),"editor",
                env::get("PHLOSION_EXPLORATION_API").value_or(c.renderer->backendId()),*session_,*presentation_,*c.renderer,c.surfaceWidth,c.surfaceHeight,frames_);
        }
    }
    void begin(const editor::EditorSdlGameInputContext& c){
        if(battle_){
            battle_->beginMenuInput(c);
            battleViewport_={c.viewport.x,c.viewport.y,c.viewport.width,c.viewport.height};
            battle_->setNavigationEnabled(battleNavigationEnabled(c) &&
                (!battle_->usesRules() || editor::gameInputEnabled(c)));
        }
        else session_->begin(c);
    }
    void event(const editor::EditorSdlGameInputContext& c,const SDL_Event& e){
        if(session_ && !battle_){session_->event(c,e);return;}
        if(!battle_)return;
        battle_->menuInputEvent(c,e);
        battle_->setNavigationEnabled(battleNavigationEnabled(c) &&
            (!battle_->usesRules() || editor::gameInputEnabled(c)));
        const bool inside = e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP
            ? editor::gamePointerInside(c,e.button.x,e.button.y)
            : e.type == SDL_MOUSEMOTION
                ? editor::gamePointerInside(c,e.motion.x,e.motion.y)
                : c.viewportHovered;
        battle_->navigationEvent(e,c.windowId,inside);
        if(battleNavigationEnabled(c)&&(!battle_->usesRules()||editor::gameInputEnabled(c))&&
           e.type==SDL_KEYDOWN&&e.key.repeat==0&&
           e.key.keysym.sym==SDLK_r){
            gameTimeReset_=true;
            if(battle_->usesRules()){battle_->reset();battleTicks_=0;cameraUpdateTime_={};}
            else resetGamePreview();
            return;
        }
        if(!editor::gameInputEnabled(c))return;
        if(battle_->usesRules()) return;
        if(e.type==SDL_KEYDOWN&&e.key.repeat==0){
            if(e.key.keysym.sym==SDLK_ESCAPE)battle_->cancel();
            if(e.key.keysym.sym==SDLK_SPACE)battle_->skip();
        }
        if(e.type==SDL_CONTROLLERBUTTONDOWN){
            if(e.cbutton.button==SDL_CONTROLLER_BUTTON_B)battle_->cancel();
            if(e.cbutton.button==SDL_CONTROLLER_BUTTON_A)battle_->skip();
        }
    }
    void end(const editor::EditorSdlGameInputContext& c){
        if(session_ && !battle_)session_->end(c);
        if(battle_)battle_->endMenuInput(c);
        if(battle_)battle_->setNavigationEnabled(battleNavigationEnabled(c) &&
            (!battle_->usesRules() || editor::gameInputEnabled(c)));
    }
private:
    bool gameTimeReset_=false;
    bool traceBattleClock_=false;
    double battleLoadMilliseconds_=0;
    std::unique_ptr<cyberpunk::preview::ExplorationSession> session_;
    std::unique_ptr<cyberpunk::preview::ExplorationPresentation> presentation_;
    std::unique_ptr<cyberpunk::preview::BattlePreview> battle_,preparedBattle_;
    std::array<int,4> battleViewport_{0,0,0,0};
    bool automation_=false,ready_=false,selected_=false,battleMode_=false,encounterMode_=false;
    int frames_=0,battleTicks_=0,encounterCount_=0;
    std::string lastOutcome_="none";
    std::chrono::steady_clock::time_point cameraUpdateTime_{};
    cyberpunk::preview::BattleAssetPreview assetPreview_;
};
editor::IEditorProjectRuntime* create(){return new Runtime;}
void destroy(editor::IEditorProjectRuntime* r){delete r;}
const editor::EditorProjectPluginContract contract{editor::kEditorProjectPluginAbiVersion,sizeof(editor::EditorProjectPluginContract),editor::kEditorProjectPluginLayoutFingerprint,PHLOSION_EDITOR_BUILD_CONFIGURATION,editor::kEditorProjectPluginCompilerAbi,&create,&destroy};
const editor::EditorSdlGameInputExtension extension{1,sizeof(editor::EditorSdlGameInputExtension),editor::kEditorSdlGameInputFingerprint,
    [](editor::IEditorProjectRuntime* r,const editor::EditorSdlGameInputContext* c){static_cast<Runtime*>(r)->begin(*c);},
    [](editor::IEditorProjectRuntime* r,const editor::EditorSdlGameInputContext* c,const SDL_Event* e){static_cast<Runtime*>(r)->event(*c,*e);},
    [](editor::IEditorProjectRuntime* r,const editor::EditorSdlGameInputContext* c){static_cast<Runtime*>(r)->end(*c);}};
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorProjectPluginContract* phlosionEditorProjectPluginContract(){return &contract;}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorSdlGameInputExtension* phlosionEditorSdlGameInput(){return &extension;}
