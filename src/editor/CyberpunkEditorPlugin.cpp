#include "game/battle/BattleEncounter.h"
#include "game/battle/presentation/BattlePerformance.h"
#include "editor/BattleAssetPreview.h"
#include "game/field/presentation/ExplorationPresentation.h"
#include "engine/core/Environment.h"
#include "game/environment/WorldEnvironmentInput.h"
#include "game/environment/WorldEnvironmentDiagnostics.h"
#include "game/environment/WeatherAudio.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/vfx/portable/PortableEffect.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <optional>
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace {
using namespace engine;
bool battleNavigationEnabled(const engine::editor::EditorSdlGameInputContext& c) {
    return c.windowFocused && c.activeGameViewport && c.viewportFocused &&
           !c.textEditing && c.viewport.width > 0 && c.viewport.height > 0;
}
class Runtime final : public engine::editor::IEditorProjectRuntime {
public:
    bool open(const engine::editor::EditorProjectOpenContext&,std::string* outError) override {
        try {
        assetPreview_.configure(env::get("PHLOSION_VFX_LIBRARY_ROOT").value_or(""),
            env::get("PHLOSION_COLOSSEUM_MODEL_ROOT").value_or(""));
        worldEnvironment_.emplace(cyberpunk::environment::configuredWorldEnvironment());
        weatherAudio_=std::make_unique<cyberpunk::environment::WeatherAudio>(env::get("PHLOSION_WEATHER_AUDIO_OUTPUT").value_or(env::get("PHLOSION_BATTLE_AUDIO_OUTPUT").value_or("1"))!="0");
        automation_=env::get("PHLOSION_EXPLORATION_AUTOMATION").value_or("0")=="1";
        traceBattleClock_=automation_ && env::get("PHLOSION_BATTLE_STARTUP_TRACE").value_or("0")=="1";
        const auto caseName=env::get("PHLOSION_EXPLORATION_CASE").value_or("walk");
        battleMode_=caseName=="outskirt-battle";
        encounterMode_=caseName=="outskirt-encounter";
        if(!battleMode_) {
            const auto settings = cyberpunk::field::configuredCameraSettings();
            session_ = encounterMode_ ?
                std::make_unique<cyberpunk::field::ExplorationSession>(cyberpunk::field::loadOutskirtEncounterScene(), automation_) :
                std::make_unique<cyberpunk::field::ExplorationSession>(caseName, automation_, settings);
            session_->setTrace(env::get("PHLOSION_EXPLORATION_TRACE").value_or(""));
            presentation_=std::make_unique<cyberpunk::field::presentation::ExplorationPresentation>(
                session_->caseName()=="outskirt" || encounterMode_, session_->encounterScene());
        }
        if(battleMode_ || encounterMode_)
            encounter_=std::make_unique<cyberpunk::battle::BattleEncounter>(session_.get(),
                env::get("PHLOSION_BATTLE_AUDIO_OUTPUT").value_or("1")=="1");
        if(outError)outError->clear();
        return true;
        } catch(const std::exception& exception) {
            if(outError)*outError=exception.what();
            encounter_.reset();
            session_.reset();
            presentation_.reset();
            return false;
        }
    }
    void prewarm(IRenderBackend& renderer,const engine::editor::EditorProjectCameraContext&) override {
        renderer.prewarmWorldRenderAssets();
        if(presentation_)presentation_->prewarmAtmosphere(renderer);
        if(encounter_)encounter_->prewarm(renderer);
    }
    void update(float) override {
        if (!battle()) return;
        const auto now = std::chrono::steady_clock::now();
        const float delta = cameraUpdateTime_ == std::chrono::steady_clock::time_point{}
            ? 0.0f : std::chrono::duration<float>(now - cameraUpdateTime_).count();
        cameraUpdateTime_ = now;
        battle()->navigationFrame(delta);
    }
    void render(const engine::editor::EditorProjectRenderContext& c) override {
        if(!c.renderer)return;
        if(battle())battle()->draw(*c.renderer,encounter_->ticks(),c.surfaceWidth,c.surfaceHeight,false,
            c.fixedUpdateRemainderSeconds,worldEnvironment_->snapshot(),worldEnvironment_->rainSnapshot());
        else presentation_->draw(*c.renderer,*session_,c.surfaceWidth,c.surfaceHeight,worldEnvironment_->snapshot(),worldEnvironment_->rainSnapshot());
    }
    engine::editor::EditorProjectStats stats() const override {
        if(battle() || (session_ && (session_->caseName()=="outskirt" || encounterMode_))) {
            engine::editor::EditorProjectStats result{.sceneCount=1};
            std::size_t assetIndex=0;
            for(const auto& item : battle() ? battle()->imports() : presentation_->imports()) {
                result.materialCount += item.at("materials").get<std::uint32_t>();
                const std::uint32_t instances =
                    battle() && !battle()->usesAuthoredCast() && assetIndex == 1 ? 4u : 1u;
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
        if (battleMode_ && battle() && battle()->usesAuthoredCast())
            return "Battle camera: WASD move, Q/E down/up, RMB look, Shift fast, "
                   "wheel dolly, R reset.";
        if (battleMode_)
            return "Provisional Outskirt battle camera and four Wes actor stand-ins.";
        return "WASD / left stick move; Shift / L3 run; RMB / right stick orbit; "
               "wheel / bumpers zoom; R / Back reset; Tab / Start select pad.";
    }
    std::size_t gamePreviewCount() const noexcept override {return 1;}
    engine::editor::EditorProjectGamePreview gamePreview(std::size_t) const noexcept override {
        if (encounterMode_) return {"exploration","Outskirt Stand (temporary)",
            "Prototypes",status(),"fixture/scene"};
        if (battleMode_) {
            const bool cast = battle() && battle()->usesAuthoredCast();
            return {"battle", cast ? "Wes vs Rider Willie (temporary)" :
                    "Outskirt battle (provisional)",
                    cast ? "Prototypes" : "Samples", status(), "fixture/scene"};
        }
        if(session_ && session_->caseName()=="outskirt")return {"exploration","Outskirt Stand (provisional)","Samples",status(),"fixture/scene"};
        return {"exploration","Public exploration course","Samples",status(),"fixture/scene"};
    }
    bool initializeGamePreview(const engine::editor::EditorProjectGamePreviewContext&,std::string*) override {ready_=true;return true;}
    bool selectGamePreview(const char* id,std::string*) override {
        if(std::string(id)!=(battleMode_?"battle":"exploration"))return false;
        if(selected_)resetGamePreview();
        selected_=true;return true;
    }
    bool gamePreviewReady() const noexcept override {return ready_;}
    std::size_t assetCount() const noexcept override { return cyberpunk::editor::battlePreviewAssets().size(); }
    engine::editor::EditorProjectAsset asset(std::size_t index) const noexcept override { return assetPreview_.asset(index); }
    bool selectAssetPreview(const char* id,const char*,std::string* error) override {
        return assetPreview_.select(id ? id : "", error);
    }
    engine::editor::EditorProjectAssetPreviewInfo assetPreviewInfo() const noexcept override { return assetPreview_.info(); }
    engine::editor::EditorProjectAssetAnimation assetPreviewAnimation(std::size_t index) const noexcept override {
        return assetPreview_.animation(index);
    }
    void setAssetPreviewOptions(const engine::editor::EditorProjectAssetPreviewOptions& options) override { assetPreview_.setOptions(options); }
    void updateAssetPreview(float seconds) override { assetPreview_.update(seconds); }
    void renderAssetPreview(const engine::editor::EditorProjectRenderContext& context) override { assetPreview_.render(context); }
    void resetGamePreview() override {
        worldEnvironment_->reset();
        weatherAudio_->reset();
        gameTimeReset_ = true;
        if (encounter_) {
            encounter_->resetPreview();
            cameraUpdateTime_={};
        } else session_->reset();
    }
    void fixedUpdateGamePreview(float dt) override {
        if(std::abs(dt-cyberpunk::field::fixedDelta)>.00001f)throw std::runtime_error("Fixture requires 60 Hz ticks");
        worldEnvironment_->advance(dt,environmentActive_);
        const float shelter=session_ && session_->indoors()?1.f: battle()?battle()->weatherShelter():
            presentation_ && session_?presentation_->weatherShelter(session_->cameraPose().position):0.f;
        const auto acousticFrame=battle()?battle()->weatherAudioFrame():
            presentation_ && session_?presentation_->weatherAudioFrame(session_->cameraPose(),session_->indoors()):cyberpunk::environment::WeatherAudioFrame{};
        weatherAudio_->advance(dt,worldEnvironment_->snapshot(),shelter,environmentActive_,worldEnvironment_->rainSnapshot().profile.audio,acousticFrame);
        if (encounter_) {
            if (encounter_->tick(battleViewport_)) {
                cameraUpdateTime_={};
                gameTimeReset_=true;
            }
        } else session_->tick();
    }
    bool consumeGamePreviewTimeReset() override {
        const bool reset = gameTimeReset_;
        gameTimeReset_ = false;
        return reset;
    }
    void renderGamePreview(const engine::editor::EditorProjectRenderContext& c) override {
        cyberpunk::battle::presentation::BattlePerformance frameTrace("host-render", frames_+1);
        if(!c.renderer)return;++frames_;c.renderer->beginWorldSceneColorPass(c.surfaceWidth,c.surfaceHeight);
        if (automation_ && !battle() && frames_ < std::stoi(env::get("PHLOSION_EXPLORATION_CAPTURE_DRAW_FROM").value_or("0"))) {
            c.renderer->endWorldSceneColorPass(); return;
        }
        const auto environment = worldEnvironment_->snapshot(c.fixedUpdateRemainderSeconds,environmentActive_);
        const auto rain = worldEnvironment_->rainSnapshot(c.fixedUpdateRemainderSeconds,environmentActive_);
        if(battle() && presentation_ && battle()->needsSceneSnapshot()) {
            presentation_->draw(*c.renderer,*session_,c.surfaceWidth,c.surfaceHeight,environment,rain);
            battle()->seedSceneSnapshot(*c.renderer);
            c.renderer->beginWorldSceneColorPass(c.surfaceWidth,c.surfaceHeight);
        }
        if(battle())battle()->draw(*c.renderer,encounter_->ticks(),c.surfaceWidth,c.surfaceHeight,true,
            c.fixedUpdateRemainderSeconds,environment,rain);
        else presentation_->draw(*c.renderer,*session_,c.surfaceWidth,c.surfaceHeight,environment,rain);
        if(!battle())session_->drawFieldMenuWorld(*c.renderer,c.surfaceWidth,c.surfaceHeight);
        if(battle())battle()->finishScenePass(*c.renderer,encounter_->ticks());
        else c.renderer->endWorldSceneColorPass();
        if (traceBattleClock_ && battle() && frames_ <= 120) {
            const auto state = battle()->state(encounter_->ticks(), {0,0,c.surfaceWidth,c.surfaceHeight});
            std::cout << "[BattleStartup] " << nlohmann::json{
                {"frame",frames_}, {"tick",encounter_->ticks()}, {"encounters",encounter_->count()},
                {"mode",state["camera_mode"]}, {"subject",state["camera_subject"]},
                {"random",state["move_camera_random"]}, {"load_ms",encounter_->activationMilliseconds()}}.dump() << '\n';
        }
        if(battle())battle()->drawOverlay(*c.renderer,c.surfaceWidth,c.surfaceHeight);
        else session_->drawFieldOverlay(*c.renderer,c.surfaceWidth,c.surfaceHeight);
        cyberpunk::environment::traceEnvironment(*worldEnvironment_,*c.renderer,frames_,environmentActive_,
            battle() ? "battle" : session_ && session_->indoors() ? "interior" : "field",weatherAudio_.get());
        const int capture=std::stoi(env::get("PHLOSION_BACKEND_SCREENSHOT_FRAME").value_or("160"));
        if(frames_==capture) {
            if(encounterMode_)cyberpunk::field::presentation::writeEncounterHandshake(env::get("PHLOSION_EXPLORATION_HANDSHAKE").value_or(""),"editor",
                env::get("PHLOSION_EXPLORATION_API").value_or(c.renderer->backendId()),*session_,*presentation_,
                battle(),encounter_->ticks(),encounter_->count(),encounter_->lastOutcome(),*c.renderer,c.surfaceWidth,c.surfaceHeight,frames_,battleViewport_,weatherAudio_->state());
            else if(battle())cyberpunk::battle::presentation::writeBattleHandshake(env::get("PHLOSION_EXPLORATION_HANDSHAKE").value_or(""),"editor",
                env::get("PHLOSION_EXPLORATION_API").value_or(c.renderer->backendId()),*battle(),*c.renderer,encounter_->ticks(),c.surfaceWidth,c.surfaceHeight,frames_,battleViewport_,weatherAudio_->state());
            else cyberpunk::field::presentation::writeHandshake(env::get("PHLOSION_EXPLORATION_HANDSHAKE").value_or(""),"editor",
                env::get("PHLOSION_EXPLORATION_API").value_or(c.renderer->backendId()),*session_,*presentation_,*c.renderer,c.surfaceWidth,c.surfaceHeight,frames_,weatherAudio_->state());
        }
    }
    void begin(const engine::editor::EditorSdlGameInputContext& c){
        environmentActive_=engine::editor::gameInputEnabled(c);
        if(!environmentActive_ && weatherAudio_)weatherAudio_->suspend();
        if(battle()){
            battle()->beginMenuInput(c);
            battleViewport_={c.viewport.x,c.viewport.y,c.viewport.width,c.viewport.height};
            battle()->setNavigationEnabled(battleNavigationEnabled(c) &&
                (!battle()->usesRules() || engine::editor::gameInputEnabled(c)));
        }
        else session_->begin(c);
    }
    void event(const engine::editor::EditorSdlGameInputContext& c,const SDL_Event& e){
        if(cyberpunk::environment::environmentEvent(*worldEnvironment_,c,e))return;
        if(session_ && !battle()){session_->event(c,e);return;}
        if(!battle())return;
        battle()->menuInputEvent(c,e);
        battle()->setNavigationEnabled(battleNavigationEnabled(c) &&
            (!battle()->usesRules() || engine::editor::gameInputEnabled(c)));
        const bool inside = e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP
            ? engine::editor::gamePointerInside(c,e.button.x,e.button.y)
            : e.type == SDL_MOUSEMOTION
                ? engine::editor::gamePointerInside(c,e.motion.x,e.motion.y)
                : c.viewportHovered;
        battle()->navigationEvent(e,c.windowId,inside);
        if(battleNavigationEnabled(c)&&(!battle()->usesRules()||engine::editor::gameInputEnabled(c))&&
           e.type==SDL_KEYDOWN&&e.key.repeat==0&&
           e.key.keysym.sym==SDLK_r){
            gameTimeReset_=true;
            if(battle()->usesRules()){encounter_->restartBattle();cameraUpdateTime_={};}
            else resetGamePreview();
            return;
        }
        if(!engine::editor::gameInputEnabled(c))return;
        if(battle()->usesRules()) return;
        if(e.type==SDL_KEYDOWN&&e.key.repeat==0){
            if(e.key.keysym.sym==SDLK_ESCAPE)battle()->cancel();
            if(e.key.keysym.sym==SDLK_SPACE)battle()->skip();
        }
        if(e.type==SDL_CONTROLLERBUTTONDOWN){
            if(e.cbutton.button==SDL_CONTROLLER_BUTTON_B)battle()->cancel();
            if(e.cbutton.button==SDL_CONTROLLER_BUTTON_A)battle()->skip();
        }
    }
    void end(const engine::editor::EditorSdlGameInputContext& c){
        environmentActive_=engine::editor::gameInputEnabled(c);
        if(session_ && !battle())session_->end(c);
        if(battle())battle()->endMenuInput(c);
        if(battle())battle()->setNavigationEnabled(battleNavigationEnabled(c) &&
            (!battle()->usesRules() || engine::editor::gameInputEnabled(c)));
    }
private:
    std::optional<cyberpunk::environment::WorldEnvironment> worldEnvironment_;
    std::unique_ptr<cyberpunk::environment::WeatherAudio> weatherAudio_;
    bool environmentActive_=false;
    bool gameTimeReset_=false;
    bool traceBattleClock_=false;
    std::unique_ptr<cyberpunk::field::ExplorationSession> session_;
    std::unique_ptr<cyberpunk::field::presentation::ExplorationPresentation> presentation_;
    std::unique_ptr<cyberpunk::battle::BattleEncounter> encounter_;
    cyberpunk::battle::presentation::BattlePresentation* battle() const noexcept {
        return encounter_ ? encounter_->activeBattle() : nullptr;
    }
    std::array<int,4> battleViewport_{0,0,0,0};
    bool automation_=false,ready_=false,selected_=false,battleMode_=false,encounterMode_=false;
    int frames_=0;
    std::chrono::steady_clock::time_point cameraUpdateTime_{};
    cyberpunk::editor::BattleAssetPreview assetPreview_;
};
engine::editor::IEditorProjectRuntime* create(){return new Runtime;}
void destroy(engine::editor::IEditorProjectRuntime* r){delete r;cyberpunk::battle::presentation::BattlePerformance::flush();}
const engine::editor::EditorProjectPluginContract contract{engine::editor::kEditorProjectPluginAbiVersion,sizeof(engine::editor::EditorProjectPluginContract),engine::editor::kEditorProjectPluginLayoutFingerprint,PHLOSION_EDITOR_BUILD_CONFIGURATION,engine::editor::kEditorProjectPluginCompilerAbi,&create,&destroy};
const engine::editor::EditorSdlGameInputExtension extension{1,sizeof(engine::editor::EditorSdlGameInputExtension),engine::editor::kEditorSdlGameInputFingerprint,
    [](engine::editor::IEditorProjectRuntime* r,const engine::editor::EditorSdlGameInputContext* c){static_cast<Runtime*>(r)->begin(*c);},
    [](engine::editor::IEditorProjectRuntime* r,const engine::editor::EditorSdlGameInputContext* c,const SDL_Event* e){static_cast<Runtime*>(r)->event(*c,*e);},
    [](engine::editor::IEditorProjectRuntime* r,const engine::editor::EditorSdlGameInputContext* c){static_cast<Runtime*>(r)->end(*c);}};
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorProjectPluginContract* phlosionEditorProjectPluginContract(){return &contract;}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorSdlGameInputExtension* phlosionEditorSdlGameInput(){return &extension;}
