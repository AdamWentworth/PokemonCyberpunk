#pragma once

#include "game/battle/BattleSequence.h"
#include "game/battle/presentation/BattleArrival.h"
#include "game/battle/presentation/BattleCameraDirector.h"
#include "game/battle/presentation/BattleHudAtlas.h"
#include "game/battle/presentation/BattleFreeCamera.h"
#include "game/battle/presentation/BattleVfxPlugin.h"
#include "game/battle/presentation/BattlePluginResources.h"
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
    bool usesAuthoredCast() const noexcept { return castEnabled_; }
    bool complete() const noexcept { return usesRules() ? plugins_.rules().complete(plugins_.rules().context) &&
        (!arrival_ || cancelled_ || recallTick_ >= arrival_->recallDuration())
                                                         : !sequence_.state().active; }
    nlohmann::json imports() const;
    nlohmann::json state(int tick, std::array<int, 4> viewport) const;

private:
    bool captureWithoutOverlay_ = false;
    void ensureScope(IRenderBackend& renderer);
    void drawScene(IRenderBackend& renderer, int hostTick, int tick, int width, int height,
                   double presentationRemainderSeconds, bool prewarming = false);
    bool prewarmed_ = false;
    struct MoveAnimation {
        std::string animation;
        int startTick = 0;
        int endTick = 0;
        int clip = -1;
        float duration = 0.0f;
        float attackVfxForward = .6f;
        float playbackRate = 1.0f;
        bool usesRootMotion = false;
    };
    struct CastActor {
        std::string slot;
        std::string model;
        std::string nativeObject;
        std::string nativeSha256;
        nlohmann::json nativeStats;
        std::string displayName;
        glm::vec3 position{0.0f};
        glm::vec3 modelOffset{0.0f};
        float yawRadians = 0.0f;
        float scale = 1.0f;
        float focusHeight = 0.9f;
        float cameraSourceHeightMax = 0.9f;
        float cameraSourceSpan = 0.77f;
        int cameraClassifier = -1;
        std::uint16_t cameraModelId = 0;
        float cameraBoundMinY = 0.0f;
        float cameraBoundMaxY = 0.0f;
        glm::vec3 cameraBoundExtent{0.0f};
        std::unordered_map<int, BattleWazaNativeTemplate> cameraTemplates;
        std::string cameraTargetNodeName;
        std::string cameraBoundsProvenance = "native";
        bool cameraSourceFovKeys = false;
        glm::vec3 cameraTargetOffset{0.0f};
        bool cameraTargetOffsetAuthored = false;
        int cameraTargetNode = -1;
        int confusionDamageCameraRootNode = -1;
        glm::vec3 confusionDamageRootRest{0.0f};
        std::string idleAnimation;
        std::string gestureAnimation;
        std::string physicalAnimation;
        std::string specialAnimation;
        std::string damageAnimation;
        std::string faintAnimation;
        std::unordered_map<std::string, MoveAnimation> moveAnimations;
        std::unordered_map<std::string, float> attackCameraEndSeconds;
        float physicalDuration = 0.0f;
        float specialDuration = 0.0f;
        float damageDuration = 0.0f;
        float faintDuration = 0.0f;
        int physicalClip = -1;
        int specialClip = -1;
        int damageClip = -1;
        int faintClip = -1;
    };
    struct CastMotion {
        const std::string* animation = nullptr;
        int clip = -1;
        float time = 0.0f;
        bool reacting = false;
    };
    struct CastAttack {
        const std::string* animation;
        int clip;
        float duration;
        int startTick;
        int endTick;
        float playbackRate = 1.0f;
        bool usesRootMotion = false;
    };
    CastAttack castAttack(std::size_t index, const battle::MovePresentation& cue) const;
    int attackCameraCut(std::size_t index, const battle::MovePresentation& cue, int requested) const;
    CastMotion castMotion(std::size_t index, const nlohmann::json& rules,
                          int tick, double extraSeconds = 0.0) const;
    CastMotion presentedMotion(std::size_t index, const nlohmann::json& rules,
                               int hostTick, double extraSeconds = 0.0) const;
    std::optional<glm::vec3> sampleAnimatedPart(int index,
        const nlohmann::json& rules, int tick, double extraSeconds = 0.0) const;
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

    std::shared_ptr<const render::gltf::scene::GltfSceneAsset> field_, wes_;
    std::array<CastActor, 6> castActors_{};
    std::array<std::shared_ptr<const render::gltf::scene::GltfSceneAsset>, 6> castModels_{};
    std::array<render::gltf::scene::GltfScenePose, 6> castPoses_{};
    std::array<render::gltf::scene::GltfScenePose, 4> trailPoses_{};
    std::array<render::gltf::scene::GltfScenePose, 4> standInPoses_{};
    std::array<int, 6> castIdleClips_{};
    struct DamageReaction {
        int startTick = -1;
        float playbackRate = 1.0f;
        bool unscaledRootTravel = false;
    };
    std::array<DamageReaction, 4> damageReactions_{};
    std::array<HealingDisplay, 4> healingDisplay_{};
    int castGestureClip_ = -1;
    bool castEnabled_ = false;
    render::gltf::scene::GltfScenePose fieldPose_;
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
    bool moveEnvironmentEnabled_ = false;
    BattlePluginResources plugins_;
    int rulesTick_ = 0;
    std::unique_ptr<BattleArrival> arrival_;
    int arrivalTick_ = -1;
    std::array<int, 2> heldBallNodes_{-1, -1};
    int recallStart_ = -1, recallTick_ = -1;
    bool cancelled_ = false;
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
