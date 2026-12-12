#pragma once

#include "game/battle/presentation/BattleCameraDirector.h"
#include "game/battle/presentation/BattlePluginResources.h"
#include "engine/render/gltf/GltfSceneRenderer.h"
#include "game/environment/OutdoorProfile.h"
#include "game/field/StationLayout.h"
#include "game/environment/RainSelection.h"
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace cyberpunk::environment { struct OutdoorRainCover; }

namespace cyberpunk::battle::presentation {

// Snapshot the launcher contract at construction, using the existing environment
// helper's empty-as-absent semantics and optional input pairing.
struct BattleConstructionInputs {
    std::optional<cyberpunk::field::StationLayout> layout;
    cyberpunk::environment::RainStyle rainStyle=cyberpunk::environment::configuredRainStyle();
    std::optional<cyberpunk::environment::OutdoorProfile> outdoorProfile;
    std::shared_ptr<const cyberpunk::environment::OutdoorRainCover> rainCover;
    std::optional<std::string> fieldPath;
    std::optional<std::string> wesPath;
    std::optional<std::string> stationWesRoot;
    std::optional<std::string> castScene;
    std::optional<std::string> castRoot;
    std::optional<std::string> pokemonRoot;
    std::optional<std::string> modelPlugin;
    std::optional<std::string> hudAtlas;
    std::optional<std::string> vfxPlugin;
    std::optional<std::string> automation;
    std::optional<std::string> captureWithoutOverlay;
    std::optional<std::string> rulesPlugin;
    std::optional<std::string> rulesConfig;
    std::optional<std::string> portraitRoot;
    std::optional<std::string> battleFontAtlas;
    std::optional<std::string> portraitFrameAtlas;
    std::optional<std::string> statusDetailAtlas;
    std::optional<std::string> commandFrameAtlas;
    std::optional<std::string> commandFontAtlas;
    std::optional<std::string> moveFontAtlas;
    std::optional<std::string> messageFontAtlas;
    std::optional<std::string> moveTypeAtlas;
    std::optional<std::string> skipArrival;
    std::optional<std::string> vfxLibraryRoot;
    std::optional<std::string> cameraProbe;
    std::optional<std::string> cameraProbeAspect;
    std::optional<std::string> automationAction;
    std::optional<std::string> automationActionTick;
    std::optional<std::string> captureFastForwardUntil;
    static BattleConstructionInputs fromEnvironment();
    bool usesStationCharacter(const nlohmann::json& actor) const;
};

// Prepared definitions and bindings; BattleAnimation owns mutable playback
// poses. Providers and the camera director are borrowed only at setup.
class BattleAssets {
public:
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
        std::string cryFile;
        std::optional<std::string> hairMotionProfile;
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
        std::string faintRecallNodeName;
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
    BattleAssets(const BattleConstructionInputs& inputs, BattlePluginResources& plugins,
                 BattleCameraDirector& cameraDirector);
    const auto& field() const noexcept { return field_; }
    const auto& fieldPose() const noexcept { return fieldPose_; }
    const auto& wes() const noexcept { return wes_; }
    const auto& actors() const noexcept { return castActors_; }
    const auto& models() const noexcept { return castModels_; }
    const auto& idleClips() const noexcept { return castIdleClips_; }
    int gestureClip() const noexcept { return castGestureClip_; }
    bool authoredCast() const noexcept { return castEnabled_; }
    bool moveEnvironmentEnabled() const noexcept { return moveEnvironmentEnabled_; }
    const auto& heldBallNodes() const noexcept { return heldBallNodes_; }
    void prepareArrivalBindings();
    void swapPlayerActors();
    nlohmann::json imports() const;

private:
    std::shared_ptr<const engine::render::gltf::scene::GltfSceneAsset> field_, wes_;
    std::array<CastActor, 6> castActors_{};
    std::array<std::shared_ptr<const engine::render::gltf::scene::GltfSceneAsset>, 6> castModels_{};
    std::array<int, 6> castIdleClips_{};
    int castGestureClip_ = -1;
    bool castEnabled_ = false;
    bool moveEnvironmentEnabled_ = false;
    engine::render::gltf::scene::GltfScenePose fieldPose_;
    std::array<int, 2> heldBallNodes_{-1, -1};
};

} // namespace cyberpunk::battle::presentation
