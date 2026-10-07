#pragma once

#include "BattleSequence.h"
#include "BattleArrival.h"
#include "BattleIdleCamera.h"
#include "BattleHudAtlas.h"
#include "BattlePreviewFreeCamera.h"
#include "BattleWazaCamera.h"
#include "BattleVfxPlugin.h"
#include "BattleRulesPlugin.h"
#include "BattlePresentation.h"
#include "BattleMenus.h"
#include "../battle/MovePresentation.h"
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

namespace cyberpunk::preview {
using namespace engine;

inline constexpr float battleFixedDelta = 1.0f / 60.0f;

class BattlePreview {
public:
    explicit BattlePreview(bool audioOutput = false);
    ~BattlePreview();
    BattlePreview(const BattlePreview&) = delete;
    BattlePreview& operator=(const BattlePreview&) = delete;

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
    bool departing() const noexcept { return arrival_ && !cancelled_ && usesRules() && rulesApi_.complete(rulesApi_.context); }
    bool usesRules() const noexcept { return rulesApi_.context != nullptr; }
    void menuNavigate(int delta);
    void menuConfirm();
    void menuBack();
    void menuSelect(int index);
    void menuClick(int x, int y, int width, int height);
    void inheritMenuController(std::optional<SDL_JoystickID> instance) { menus_.inheritController(instance); }
    void beginMenuInput(const editor::EditorSdlGameInputContext& c) { if (usesRules() && !arriving() && !departing()) menus_.begin(c); }
    void menuInputEvent(const editor::EditorSdlGameInputContext& c, const SDL_Event& e) { if (usesRules() && !arriving() && !departing()) menus_.event(c,e); }
    void endMenuInput(const editor::EditorSdlGameInputContext& c) { if (usesRules() && !arriving() && !departing()) menus_.end(c); }
    void release();
    void setNavigationEnabled(bool enabled);
    void navigationEvent(const SDL_Event& event, Uint32 windowId, bool pointerInside);
    void navigationFrame(float deltaSeconds);
    bool usesAuthoredCast() const noexcept { return castEnabled_; }
    bool complete() const noexcept { return usesRules() ? rulesApi_.complete(rulesApi_.context) &&
        (!arrival_ || cancelled_ || recallTick_ >= arrival_->recallDuration())
                                                         : !sequence_.state().active; }
    nlohmann::json imports() const;
    nlohmann::json state(int tick, std::array<int, 4> viewport) const;

private:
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
    struct MoveCameraCue {
        int startTick = 0;
        std::uint32_t flags = 0;
        int templateIndex = 0;
        bool recipient = false;
        bool requiresHit = false;
        bool simultaneousGroup = false;
    };
    struct MoveCameraPhase {
        int startRulesTick = 0;
        int startDelay = 0;
        int subject = -1;
        int templateIndex = 0;
        BattleWazaNativeCameraShot shot;
        BattleWazaTargetFollow follow;
    };
    struct MoveCameraCache {
        int turn = -1;
        int actionIndex = -1;
        std::string cue;
        std::array<std::optional<MoveCameraPhase>, 2> phases;
    };
    void advanceMoveCamera(const nlohmann::json& rules, int tick);
    const MoveCameraPhase* moveCameraPhase(const nlohmann::json& rules,
        int phase) const;
    camera::BattleCameraPose confusionCameraPose(double delay, float aspect,
                                                 bool targetFainted = false) const;
    void dispatch(BattleCue cue);
    void loadMoveAudio(const char* id, int phase);
    void startMoveAudio(const char* id, int phase, const glm::vec3& position);
    void tickMoveAudio();
    void openBattleMenu();
    nlohmann::json rulesState() const;
    nlohmann::json displayedRulesState() const;
    BattleEnvironmentColor moveEnvironmentColor(const nlohmann::json& rules, double remainder) const;

    std::shared_ptr<const render::gltf::scene::GltfSceneAsset> field_, wes_;
    std::array<CastActor, 6> castActors_{};
    std::vector<std::array<float, 7>> confusionCameraSamples_;
    std::unordered_map<std::string, std::vector<MoveCameraCue>> moveCameraSequences_;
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
    void* battlePokemonLibrary_ = nullptr;
    render::ModelRenderPluginApi battlePokemonApi_{};
    int castGestureClip_ = -1;
    bool castEnabled_ = false;
    render::gltf::scene::GltfScenePose fieldPose_;
    camera::BattleCameraRig camera_;
    bool cameraRigActive_ = false;
    camera::BattleCameraPose cameraPose_;
    BattlePreviewFreeCamera freeCamera_;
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
    int cameraSubject_ = -1;
    std::vector<int> cameraGroupSubjects_;
    std::array<camera::BattleCameraTarget, 2> cameraGroupTargets_{};
    PairedCameraFollow cameraGroupFollow_;
    glm::vec3 cameraGroupMean_{}, cameraGroupFocus_{};
    int cameraGroupTurn_ = -1, cameraGroupAction_ = -1;
    int cameraMotion_ = 0;
    double cameraMotionSeconds_ = 0.0;
    BattleIdleShot cameraIdleShot_{};
    glm::vec3 cameraIdleAim_{0.0f};
    bool cameraIdleAimValid_ = false;
    int cameraPreviousSubject_ = -1;
    int cameraPreviousMotion_ = -1;
    BattleIdleCountdown cameraIdleTimer_{};
    double cameraFloorSeconds_ = 0.0;
    int cameraLastTick_ = -1;
    double cameraPresentationRemainderSeconds_ = 0.0;
    std::uint32_t cameraRandom_ = 64u;
    BattleWazaCameraRandom moveCameraRandom_{};
    MoveCameraCache moveCameraCache_{};
    BattleSequence sequence_;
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
    void* rulesLibrary_ = nullptr;
    BattleRulesPluginApi rulesApi_{};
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
    std::string phase_ = "wide";
    IWorldResourceScope* scopes_ = nullptr;
    render::WorldResourceScopeId scope_ = 0;
};

void writeBattleHandshake(const std::string& path, const char* host,
                          const std::string& requested, const BattlePreview& preview,
                          IRenderBackend& renderer, int tick, int width, int height,
                          int renderFrame, std::array<int, 4> viewport);

} // namespace cyberpunk::preview
