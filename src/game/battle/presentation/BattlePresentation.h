#pragma once

#include "game/battle/BattleSequence.h"
#include "game/battle/presentation/BattleArrival.h"
#include "game/battle/presentation/BattleCameraDirector.h"
#include "game/battle/presentation/BattleHudAtlas.h"
#include "game/battle/presentation/BattleFreeCamera.h"
#include "game/battle/presentation/BattleVfxPlugin.h"
#include "game/battle/presentation/BattleAnimation.h"
#include "game/battle/presentation/BattleHpDisplay.h"
#include "game/battle/presentation/BattleMenus.h"
#include "game/battle/MovePresentation.h"
#include "engine/render/ModelRenderPlugin.h"
#include "engine/audio/AudioMixer.h"
#include "engine/audio/SdlAudioOutput.h"
#include "engine/camera/BattleCamera.h"
#include "engine/render/gltf/GltfSceneRenderer.h"
#include "engine/vfx/portable/PortableAudio.h"

#include <array>
#include <cstdint>
#include <optional>
#include <SDL.h>
#include <nlohmann/json.hpp>
#include <vector>
#include <unordered_map>

namespace cyberpunk::battle::presentation {
using namespace engine;

class BattlePresentation {
public:
    explicit BattlePresentation(bool audioOutput = false);
    BattlePresentation(const BattleConstructionInputs& inputs, bool audioOutput = false);
    ~BattlePresentation();
    BattlePresentation(const BattlePresentation&) = delete;
    BattlePresentation& operator=(const BattlePresentation&) = delete;

    void prewarm(IRenderBackend& renderer);
    void draw(IRenderBackend& renderer, int tick, int width, int height,
              bool cameraProbeAllowed = true,
              double presentationRemainderSeconds = 0.0);
    void drawOverlay(IRenderBackend& renderer, int width, int height) const;
    void reset();
    void setFieldState(const nlohmann::json& state);
    void cancel();
    void requestExit();
    void skip();
    bool needsSceneSnapshot() const { return arrival_ && arrival_->needsSnapshot(); }
    void seedSceneSnapshot(IRenderBackend& renderer) { arrival_->seed(renderer); }
    void finishScenePass(IRenderBackend& renderer, int tick) {
        if (arrival_) arrival_->finish(renderer,tick); else renderer.endWorldSceneColorPass();
    }
    bool arriving() const noexcept { return arrival_ && arrivalTick_ < arrival_->duration(); }
    bool departing() const noexcept { return arrival_ && !cancelled_ && usesRules() && plugins_.rules().complete(plugins_.rules().context); }
    bool usesRules() const noexcept { return plugins_.rules().context != nullptr; }
    void menuNavigate(int delta);
    void menuConfirm();
    void menuBack();
    void menuSelect(int index);
    void menuClick(int x, int y, int width, int height);
    void inheritMenuController(std::optional<SDL_JoystickID> instance) { menus_.inheritController(instance); }
    void beginMenuInput(const engine::editor::EditorSdlGameInputContext& c) { if (usesRules() && !arriving() && !departing()) menus_.begin(c); }
    void menuInputEvent(const engine::editor::EditorSdlGameInputContext& c, const SDL_Event& e) { if (usesRules() && !arriving() && !departing()) menus_.event(c,e); }
    void endMenuInput(const engine::editor::EditorSdlGameInputContext& c) { if (usesRules() && !arriving() && !departing()) menus_.end(c); }
    void release();
    void setNavigationEnabled(bool enabled);
    void navigationEvent(const SDL_Event& event, Uint32 windowId, bool pointerInside);
    void navigationFrame(float deltaSeconds);
    bool usesAuthoredCast() const noexcept { return assets_->authoredCast(); }
    bool complete() const noexcept { return usesRules() ? plugins_.rules().complete(plugins_.rules().context) &&
        (!arrival_ || cancelled_ || recallTick_ >= arrival_->recallDuration())
                                                         : !sequence_.state().active; }
    nlohmann::json imports() const;
    nlohmann::json state(int tick, std::array<int, 4> viewport) const;

private:
    bool captureWithoutOverlay_ = false;
    int captureFastForwardUntil_ = -1;
    void ensureScope(IRenderBackend& renderer);
    void drawScene(IRenderBackend& renderer, int hostTick, int tick, int width, int height,
                   double presentationRemainderSeconds, bool prewarming = false);
    bool prewarmed_ = false;
    BattleAnimationClock animationClock(const nlohmann::json& rules, int hostTick,
        int battleTick, double remainder = 0.0) const;
    void frameCamera(int tick, float aspect, double extraSeconds = 0.0);
    BattleCameraScene cameraScene(const nlohmann::json& rules) const;
    void dispatch(cyberpunk::battle::BattleCue cue);
    void loadMoveAudio(const char* id, int phase);
    void startMoveAudio(const char* id, int phase, const glm::vec3& position);
    void tickMoveAudio();
    void openBattleMenu();
    nlohmann::json rulesState() const;
    nlohmann::json displayedRulesState() const;
    BattleEnvironmentColor moveEnvironmentColor(const nlohmann::json& rules, double remainder) const;

    // Consumers and persistent pose data must die before provider code unloads.
    BattlePluginResources plugins_;
    std::unique_ptr<BattleAssets> assets_;
    std::unique_ptr<BattleAnimation> animation_;
    std::array<HealingDisplay, 4> healingDisplay_{};
    camera::BattleCameraPose cameraPose_;
    BattleFreeCamera freeCamera_;
    std::array<bool, 7> navigationKeys_{};
    glm::vec2 pendingLook_{0.0f};
    float pendingDolly_ = 0.0f;
    float navigationSeconds_ = 0.0f;
    bool navigationEnabled_ = false;
    BattleMenus menus_;
    bool rightMouseDown_ = false;
    bool cameraProbe_ = false;
    bool cameraProbeApplied_ = false;
    int cameraProbeAspectNumerator_ = 0;
    BattleCameraDirector cameraDirector_;
    double cameraPresentationRemainderSeconds_ = 0.0;
    cyberpunk::battle::BattleSequence sequence_;
    BattleHudAtlas hudAtlas_;
    std::string portraitRoot_;
    std::string battleFontAtlas_;
    std::string portraitFrameAtlas_;
    std::string statusDetailAtlas_;
    std::string commandFrameAtlas_;
    std::string commandFontAtlas_;
    std::string moveFontAtlas_;
    std::string messageFontAtlas_;
    std::string moveTypeAtlas_;
    BattleVfxPlugin vfxPlugin_;
    int rulesTick_ = 0;
    std::unique_ptr<BattleArrival> arrival_;
    int arrivalTick_ = -1;
    int recallStart_ = -1, recallTick_ = -1;
    bool cancelled_ = false;
    std::optional<std::string> vfxLibraryRoot_;
    audio::AudioMixer mixer_;
    audio::SdlAudioOutput audioOutput_;
    bool audioOutputRequested_ = false;
    std::shared_ptr<const audio::AudioClip> impactClip_;
    struct ScheduledMoveAudio {
        int ticks = 0;
        std::shared_ptr<const audio::AudioClip> clip;
        glm::vec3 position{0.0f};
    };
    std::unordered_map<std::string, std::array<std::vector<vfx::portable::AudioCue>, 2>> moveAudio_;
    std::unordered_map<std::string, std::array<bool, 2>> moveAudioLoaded_;
    std::vector<ScheduledMoveAudio> scheduledMoveAudio_;
    bool activeEffect_ = false;
    float lastAudioPeak_ = 0.0f;
    std::string automationAction_;
    int automationActionTick_ = -1;
    IWorldResourceScope* scopes_ = nullptr;
    render::WorldResourceScopeId scope_ = 0;
};

void writeBattleHandshake(const std::string& path, const char* host,
                          const std::string& requested, const BattlePresentation& preview,
                          IRenderBackend& renderer, int tick, int width, int height,
                          int renderFrame, std::array<int, 4> viewport);

} // namespace cyberpunk::battle::presentation
