#pragma once
#include "game/battle/presentation/BattleRulesView.h"

#include "game/battle/presentation/BattleIdleCamera.h"
#include "game/battle/presentation/BattleWazaCamera.h"
#include "game/battle/presentation/PairedCameraFollow.h"
#include "game/battle/MovePresentation.h"
#include "game/battle/BattlePlacement.h"
#include "engine/camera/BattleCamera.h"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include <nlohmann/json.hpp>

namespace cyberpunk::battle::presentation {
inline constexpr float battleFixedDelta = 1.0f / 60.0f;

engine::camera::BattleCameraPose battleFloorCameraPose(double elapsedSeconds,
    float aspect, glm::vec3 center);

struct BattleCameraSubject {
    glm::vec3 position{0.0f};
    float focusHeight = .9f;
    float yawRadians = 0;
    float cameraSourceHeightMax = .9f, cameraSourceSpan = .77f;
    bool nativeModel = false, cameraTargetOffsetAuthored = false;
    glm::vec3 cameraTargetOffset{0.0f};
    bool cameraSourceFovKeys = false;
    std::uint16_t cameraModelId = 0;
    int cameraClassifier = -1;
    float cameraBoundMinY = 0, cameraBoundMaxY = 0;
    glm::vec3 cameraBoundExtent{0.0f};
    const std::unordered_map<int, BattleWazaNativeTemplate>* cameraTemplates = nullptr;
};

// Borrowed for one synchronous camera update; model assets and animation
// sampling remain with the presentation that creates this view.
struct BattleCameraScene {
    bool authored = false;
    glm::vec3 origin{0};
    std::array<BattleCameraSubject, 6> actors{};
    std::function<std::optional<glm::vec3>(int, int, double)> animatedPart;
    std::function<int(std::size_t, const battle::MovePresentation&, int)> attackCut;
};

class BattleCameraDirector {
public:
    void configure(const nlohmann::json& sequences, const nlohmann::json& measuredCamera);
    void validateTemplates(const std::unordered_map<int, BattleWazaNativeTemplate>& templates) const;
    void reset();
    void stop();
    void clearGroupFollow() { cameraGroupFollow_.reset(); }
    void advance(const BattleRulesView& rules, int tick, const BattleCameraScene& scene);
    void frame(const BattleRulesView& rules, int tick, float aspect, double remainder,
               const BattleCameraScene& scene);
    const engine::camera::BattleCameraPose& pose() const noexcept { return cameraPose_; }
    const std::string& phase() const noexcept { return phase_; }
    std::string motionShot() const;
    bool active(const BattleRulesView& rules, bool authored) const;
    std::optional<engine::camera::BattleCameraPose> effectPose(const BattleRulesView& rules,
        int phase, glm::vec3 origin, float aspect) const;
    void writeState(nlohmann::json& result, BattlePlacement placement = {}) const;

private:
    void loadConfiguration(const nlohmann::json& sequences, const nlohmann::json& measuredCamera);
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
        int startActionTick = 0;
        int subject = -1;
        int templateIndex = 0;
        int lastUpdateTick = -1;
        BattleWazaNativeCameraShot shot;
        BattleWazaTargetFollow follow;
    };
    struct MoveCameraCache {
        int turn = -1;
        int actionIndex = -1;
        std::string cue;
        // Attack, recipient, then shared result/status resource.
        std::array<std::optional<MoveCameraPhase>, 3> phases;
    };

    void advancePhase(std::optional<MoveCameraPhase>& cached, int subject,
        std::uint32_t flags, int templateIndex, int startTick, int delay, int tick,
        const BattleCameraScene& scene);
    const MoveCameraPhase* moveCameraPhase(const BattleRulesView& rules, int phase) const;
    engine::camera::BattleCameraPose confusionCameraPose(double delay, float aspect,
        bool targetFainted = false) const;
    std::vector<std::array<float, 7>> confusionCameraSamples_;
    static int sequenceCameraTick(const MovePresentation& move, const MoveCameraCue& cue) {
        return move.sequenceStartTick > 0
            ? (cue.recipient ? move.cameraCutTick() : move.sequenceStartTick) : cue.startTick;
    }
    std::unordered_map<std::string, std::vector<MoveCameraCue>> moveCameraSequences_;
    engine::camera::BattleCameraRig camera_;
    engine::camera::BattleCameraPose cameraPose_;
    bool cameraRigActive_ = false;
    std::string phase_ = "wide";
    int cameraSubject_ = -1;
    std::vector<int> cameraGroupSubjects_;
    std::array<engine::camera::BattleCameraTarget, 2> cameraGroupTargets_{};
    PairedCameraFollow cameraGroupFollow_;
    glm::vec3 cameraGroupMean_{}, cameraGroupFocus_{};
    int cameraGroupTurn_ = -1, cameraGroupAction_ = -1;
    int cameraMotion_ = 0;
    double cameraMotionSeconds_ = 0.0;
    BattleIdleShot cameraIdleShot_{};
    std::uint64_t idleShotSerial_ = 0;
    glm::vec3 cameraIdleAim_{0.0f};
    bool cameraIdleAimValid_ = false;
    int cameraPreviousSubject_ = -1;
    int cameraPreviousMotion_ = -1;
    BattleIdleCountdown cameraIdleTimer_{};
    double cameraFloorSeconds_ = 0.0;
    int cameraLastTick_ = -1;
    std::uint32_t cameraRandom_ = 64u;
    BattleWazaCameraRandom moveCameraRandom_{};
    MoveCameraCache moveCameraCache_{};
};
}
