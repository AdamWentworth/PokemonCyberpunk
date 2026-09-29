#pragma once

#include "BattleSequence.h"
#include "BattleIdleCamera.h"
#include "BattleHudAtlas.h"
#include "BattlePreviewFreeCamera.h"
#include "BattleWazaCamera.h"
#include "BattleVfxPlugin.h"
#include "BattleRulesPlugin.h"
#include "engine/render/ModelRenderPlugin.h"
#include "engine/audio/AudioMixer.h"
#include "engine/audio/SdlAudioOutput.h"
#include "engine/camera/BattleCamera.h"
#include "engine/render/gltf/GltfSceneRenderer.h"
#include "vfx/portable/PortableAudio.h"

#include <array>
#include <cstdint>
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

    void draw(IRenderBackend& renderer, int tick, int width, int height,
              bool cameraProbeAllowed = true);
    void drawOverlay(IRenderBackend& renderer, int width, int height) const;
    void reset();
    void cancel();
    void skip();
    bool usesRules() const noexcept { return rulesApi_.context != nullptr; }
    void menuNavigate(int delta);
    void menuConfirm();
    void menuBack();
    void menuSelect(int index);
    void menuClick(int x, int y, int width, int height);
    void menuStickEvent(const SDL_Event& event);
    void release();
    void setNavigationEnabled(bool enabled);
    void navigationEvent(const SDL_Event& event, Uint32 windowId, bool pointerInside);
    void navigationFrame(float deltaSeconds);
    bool usesAuthoredCast() const noexcept { return castEnabled_; }
    bool complete() const noexcept { return usesRules() ? rulesApi_.complete(rulesApi_.context)
                                                         : !sequence_.state().active; }
    nlohmann::json imports() const;
    nlohmann::json state(int tick, std::array<int, 4> viewport) const;

private:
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
        bool cameraSourceFovKeys = false;
        glm::vec3 cameraTargetOffset{0.0f};
        bool cameraTargetOffsetAuthored = false;
        int cameraTargetNode = -1;
        int confusionDamageCameraRootNode = -1;
        glm::vec3 confusionDamageCameraFocusFromRoot{0.0f};
        glm::vec3 confusionDamageRootRest{0.0f};
        std::string idleAnimation;
        std::string gestureAnimation;
        std::string biteAnimation;
        std::string confusionAnimation;
        std::string damageAnimation;
        std::string faintAnimation;
        float biteDuration = 0.0f;
        float confusionDuration = 0.0f;
        float damageDuration = 0.0f;
        float faintDuration = 0.0f;
        int biteClip = -1;
        int confusionClip = -1;
        int damageClip = -1;
        int faintClip = -1;
    };
    struct CastMotion {
        const std::string* animation = nullptr;
        int clip = -1;
        float time = 0.0f;
        bool reacting = false;
    };
    CastMotion castMotion(std::size_t index, const nlohmann::json& rules,
                          int tick) const;
    void frameCamera(int tick, float aspect);
    struct MoveCameraCue {
        int startTick = 0;
        BattleWazaCameraSequence sequence;
    };
    BattleWazaCameraShot makeMoveCameraShot(const MoveCameraCue& cue,
                                            int subject, int turn) const;
    camera::BattleCameraPose confusionCameraPose(int delay, float aspect,
                                                 bool targetFainted = false) const;
    void dispatch(BattleCue cue);
    void loadMoveAudio(bool confusion, int phase);
    void startMoveAudio(bool confusion, int phase, const glm::vec3& position);
    void tickMoveAudio();
    nlohmann::json rulesState() const;

    std::shared_ptr<const render::gltf::scene::GltfSceneAsset> field_, wes_;
    std::array<CastActor, 6> castActors_{};
    std::vector<std::array<float, 7>> confusionCameraSamples_;
    std::unordered_map<std::string, std::array<MoveCameraCue, 2>> moveCameraSequences_;
    std::array<std::shared_ptr<const render::gltf::scene::GltfSceneAsset>, 6> castModels_{};
    std::array<render::gltf::scene::GltfScenePose, 6> castPoses_{};
    std::array<render::gltf::scene::GltfScenePose, 4> standInPoses_{};
    std::array<int, 6> castIdleClips_{};
    std::array<int, 4> damageStartTicks_{{-1, -1, -1, -1}};
    void* battlePokemonLibrary_ = nullptr;
    render::ModelRenderPluginApi battlePokemonApi_{};
    int castGestureClip_ = -1;
    bool castEnabled_ = false;
    render::gltf::scene::GltfScenePose fieldPose_;
    camera::BattleCameraRig camera_;
    camera::BattleCameraPose cameraPose_;
    BattlePreviewFreeCamera freeCamera_;
    std::array<bool, 7> navigationKeys_{};
    glm::vec2 pendingLook_{0.0f};
    float pendingDolly_ = 0.0f;
    float navigationSeconds_ = 0.0f;
    bool navigationEnabled_ = false;
    SDL_JoystickID menuStickController_ = -1;
    std::array<float, 2> menuStickAxes_{};
    int menuStickDirection_ = 0;
    bool rightMouseDown_ = false;
    bool cameraProbe_ = false;
    bool cameraProbeApplied_ = false;
    int cameraProbeAspectNumerator_ = 0;
    int cameraSubject_ = -1;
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
    std::uint32_t cameraRandom_ = 64u;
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
    void* rulesLibrary_ = nullptr;
    BattleRulesPluginApi rulesApi_{};
    int rulesTick_ = 0;
    audio::AudioMixer mixer_;
    audio::SdlAudioOutput audioOutput_;
    bool audioOutputRequested_ = false;
    std::shared_ptr<const audio::AudioClip> impactClip_;
    struct ScheduledMoveAudio {
        int ticks = 0;
        std::shared_ptr<const audio::AudioClip> clip;
        glm::vec3 position{0.0f};
    };
    std::array<std::vector<vfx::portable::AudioCue>, 2> biteAudio_{};
    std::array<bool, 2> biteAudioLoaded_{};
    std::array<std::vector<vfx::portable::AudioCue>, 2> confusionAudio_{};
    std::array<bool, 2> confusionAudioLoaded_{};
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
