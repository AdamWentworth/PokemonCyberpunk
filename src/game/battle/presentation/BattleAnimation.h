#pragma once
#include "game/battle/presentation/BattleRulesView.h"

#include "game/battle/presentation/BattleAssets.h"
#include "game/battle/presentation/BattleArrival.h"
#include "game/battle/presentation/BattleRecall.h"
#include "game/battle/BattleSequence.h"
#include "game/battle/BattleFaintTiming.h"
#include "game/battle/QuickAttackTrail.h"
#include "game/field/presentation/OutskirtHairWind.h"

namespace cyberpunk::battle::presentation {

struct BattleAnimationClock {
    int presentationTick = 0;
    int battlePresentationTick = 0;
    int rulesTick = 0;
    int actionTick = 0;
    double presentationRemainderSeconds = 0.0;
    bool rulesEnabled = false;
};

// Borrows prepared definitions. Pose storage survives synchronous sampling and
// remains valid while a backend consumes palettes queued by the coordinator.
class BattleAnimation {
public:
    struct Motion {
        const std::string* animation = nullptr;
        int clip = -1;
        float time = 0.0f;
        bool reacting = false;
        bool attacking = false;
    };
    struct Attack {
        const std::string* animation = nullptr;
        int clip = -1;
        float duration = 0.0f;
        int startTick = 0;
        int endTick = 0;
        float playbackRate = 1.0f;
        bool usesRootMotion = false;
    };
    struct Reaction {
        int startRulesTick = -1;
        float playbackRate = 1.0f;
        bool unscaledRootTravel = false;
        int turn = -1;
        int actionIndex = -1;
        bool knockout = false;
        std::optional<battle::FaintPresentation> faint;
    };
    struct Trail {
        int actor = -1;
        double seconds = 0.0;
        Attack attack;
        float forward = 0;
        std::array<battle::TrailSample, 4> ghosts{};
    };

    explicit BattleAnimation(const BattleAssets& assets);
    void applyTrainerHair(const glm::mat4& placement, int tick, glm::vec2 wind, double seconds);
    nlohmann::json trainerHairState() const;
    BattleAnimation(const BattleAnimation&) = delete;
    BattleAnimation& operator=(const BattleAnimation&) = delete;
    Attack attack(std::size_t index, const battle::MovePresentation& cue) const;
    int attackCameraCut(std::size_t index, const battle::MovePresentation& cue, int requested) const;
    Motion motion(std::size_t index, const BattleRulesView& rules,
        const BattleAnimationClock& clock, const BattleArrival* arrival, bool arriving) const;
    Motion presentedMotion(std::size_t index, const BattleRulesView& rules,
        BattleAnimationClock clock, const BattleArrival* arrival, bool arriving) const;
    std::optional<glm::vec3> sampleAnimatedPart(int index, const BattleRulesView& rules,
        const BattleAnimationClock& clock, const BattleArrival* arrival, bool arriving,
        const engine::render::ModelRenderPluginApi& model) const;
    void captureReactions(const BattleRulesView& before,
        const BattleRulesView& after, int rulesTick);
    double faintAge(std::size_t index,const BattleRulesView&,double rulesTick) const;
    double faintRecallTick(std::size_t index, const BattleRulesView&, double rulesTick) const;
    glm::mat4 faintAttachment(std::size_t index,const engine::render::ModelRenderPluginApi&) const;
    int faintRecallDuration(std::size_t index) const;
    bool statusVisible(std::size_t index, const BattleRulesView& rules, double rulesTick) const {
        return faintRecallTick(index,rules,rulesTick)<faintRecallDuration(index);
    }
    float faintScale(std::size_t index, const BattleRulesView&, double rulesTick) const;
    bool actionAnimationPending(const BattleRulesView& rules, int rulesTick) const;
    const auto& reactions() const noexcept { return reactions_; }
    void reset() noexcept { reactions_ = {}; faintAttachments_={}; ++hairResets_; }
    void swapPlayerPoses() { std::swap(castPoses_[0], castPoses_[1]); }

    const engine::render::gltf::scene::GltfScenePose& sampleCastPose(std::size_t index,
        const Motion& motion, const BattleAnimationClock& clock, bool hasArrival,
        bool arriving, const battle::BattleSequenceState& sequence);
    const engine::render::gltf::scene::GltfScenePose& castPose(std::size_t index) const { return castPoses_[index]; }
    const engine::render::gltf::scene::GltfScenePose& sampleStandInPose(std::size_t index,
        const BattleAnimationClock& clock, const battle::BattleSequenceState& sequence);
    const engine::render::gltf::scene::GltfScenePose& standInPose(std::size_t index) const { return standInPoses_[index]; }
    Trail trail(const BattleRulesView& rules, const BattleAnimationClock& clock) const;
    glm::vec3 actorPosition(std::size_t index, const Trail& trail) const;
    glm::vec3 ghostPosition(std::size_t index, const Trail& trail, std::size_t ghost) const;
    float ghostTime(const Trail& trail, std::size_t ghost) const;
    const engine::render::gltf::scene::GltfScenePose& sampleTrailPose(const Trail& trail, std::size_t ghost);
    glm::vec3 modelOffset(std::size_t index, const Motion& motion,
        const engine::render::gltf::scene::GltfScenePose& pose) const;
    bool hidden(std::size_t index, const BattleRulesView& rules,
        const Motion& motion, const BattleAnimationClock& clock) const;

private:
    const BattleAssets& assets_;
    std::unique_ptr<field::presentation::OutskirtHairWind> trainerHair_;
    int hairResets_ = 0;
    std::array<Reaction, 4> reactions_{};
    struct FaintAttachment { int start=-1; glm::mat4 transform{1}; };
    mutable std::array<FaintAttachment,4> faintAttachments_{};
    std::array<engine::render::gltf::scene::GltfScenePose, 6> castPoses_{};
    std::array<engine::render::gltf::scene::GltfScenePose, 4> trailPoses_{};
    std::array<engine::render::gltf::scene::GltfScenePose, 4> standInPoses_{};
};
}
