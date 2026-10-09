#include "game/battle/presentation/BattleAnimation.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace cyberpunk::battle::presentation {
using namespace engine;
using namespace render::gltf::scene;
namespace {
void require(bool passed, const std::string& error) {
    if (!passed) throw std::runtime_error(error);
}
glm::vec3 forward(const BattleAssets::CastActor& actor) {
    return glm::vec3(std::sin(actor.yawRadians), 0.0f, std::cos(actor.yawRadians));
}
}
BattleAnimation::Attack BattleAnimation::attack(std::size_t index, const battle::MovePresentation& cue) const {
    const auto& actor = assets_.actors()[index];
    const bool physical = cue.motion == battle::AttackMotion::Physical;
    const float duration = physical ? actor.physicalDuration : actor.specialDuration;
    Attack result{physical ? &actor.physicalAnimation : &actor.specialAnimation,
        physical ? actor.physicalClip : actor.specialClip, duration, cue.animationTick,
        cue.animationTick + static_cast<int>(std::ceil(duration / battleFixedDelta))};
    if (const auto found = actor.moveAnimations.find(std::string(cue.id));
        found != actor.moveAnimations.end()) {
        const auto& binding = found->second;
        result = {&binding.animation, binding.clip, binding.duration,
                binding.startTick, binding.endTick, binding.playbackRate, binding.usesRootMotion};
    }
    if (cue.attackPlaybackRate != 1.0f) {
        // Short source clips also last through the attack-side presentation.
        const float window = (cue.damageTick-result.startTick) * battleFixedDelta;
        result.playbackRate = std::min(result.playbackRate * cue.attackPlaybackRate, result.duration/window);
        result.endTick = result.startTick + static_cast<int>(
            std::ceil(result.duration / result.playbackRate / battleFixedDelta));
    }
    return result;
}

int BattleAnimation::attackCameraCut(std::size_t index, const battle::MovePresentation& cue, int requested) const {
    if (!assets_.authoredCast()) return requested;
    const auto attack = this->attack(index, cue);
    const auto& limits = assets_.actors()[index].attackCameraEndSeconds;
    if (const auto found = limits.find(*attack.animation); found != limits.end())
        return std::min(requested, attack.startTick + static_cast<int>(
            std::floor(found->second / attack.playbackRate * 60.0f + 1e-4f)));
    return requested;
}

BattleAnimation::Motion BattleAnimation::motion(std::size_t index, const nlohmann::json& rules,
    const BattleAnimationClock& clock, const BattleArrival* arrival, bool arriving) const {
    const int tick = clock.battleTick;
    const double extraSeconds = clock.remainderSeconds;
    const auto& actor = assets_.actors()[index];
    Motion motion{&actor.idleAnimation, assets_.idleClips()[index],
                      static_cast<float>(tick * battleFixedDelta + extraSeconds) +
                          static_cast<float>(index) * .17f};
    if (arrival && !arriving && index < 4)
        motion.time=arrival->idleSeconds(index,arrival->duration()+tick+extraSeconds*60.0);
    if (!clock.rulesEnabled || index >= reactions_.size()) return motion;

    const auto& action = rules.at("current_action");
    if (action.is_object() && action.value("actor", -1) == static_cast<int>(index)) {
        if (const auto* cue = battle::findMovePresentation(action.value("vfx_cue", ""))) {
            const int delay = clock.actionDelay;
            const auto attack = this->attack(index, *cue);
            const float age = static_cast<float>(
                ((delay - attack.startTick) * battleFixedDelta + extraSeconds) * attack.playbackRate);
            if (delay >= attack.startTick && delay < attack.endTick && age < attack.duration)
                return {attack.animation, attack.clip, age};
        }
    }
    const auto& reaction = reactions_[index];
    const int start = reaction.startTick;
    const float age = static_cast<float>(
        (clock.rulesTick - start) * battleFixedDelta + extraSeconds);
    if (start >= 0 && age >= 0.0f &&
        rules.at("party")[index].at("hp").get<int>() == 0) {
        if (age < actor.faintDuration)
            return {&actor.faintAnimation, actor.faintClip, age, true};
        return motion;
    }
    const float damageAge = age * reaction.playbackRate;
    if (start >= 0 && damageAge >= 0.0f && damageAge < actor.damageDuration)
        return {&actor.damageAnimation, actor.damageClip, damageAge, true};
    return motion;
}

BattleAnimation::Motion BattleAnimation::presentedMotion(std::size_t index, const nlohmann::json& rules,
    BattleAnimationClock clock, const BattleArrival* arrival, bool arriving) const {
    const int hostTick = clock.hostTick;
    const double extraSeconds = clock.remainderSeconds;
    clock.battleTick=arrival ? std::max(0,hostTick-arrival->duration()) : hostTick;
    auto motion=this->motion(index,rules,clock,arrival,arriving);
    // Trainer idles follow the presentation through the opening and handoff;
    // the rules clock remains stopped until all four Pokemon have arrived.
    if (arrival && index >= 4)
        motion.time=static_cast<float>(hostTick*battleFixedDelta+extraSeconds)+
            static_cast<float>(index)*.17f;
    if (!arriving) return motion;
    const double time=hostTick+extraSeconds*60.0;
    if(index<4) motion.time=arrival->idleSeconds(index,time);
    else {
        const double age=time-arrival->throwTick(index);
        if(age>=0 && age<70) {
            motion.clip=2;
            motion.time=static_cast<float>(std::min(age/60.0,
                double(assets_.models()[index]->animations[2].durationSec)));
        }
    }
    return motion;
}

std::optional<glm::vec3> BattleAnimation::sampleAnimatedPart(int index, const nlohmann::json& rules,
    const BattleAnimationClock& clock, const BattleArrival* arrival, bool arriving,
    const render::ModelRenderPluginApi& modelApi) const {
    const int tick = clock.battleTick;
    const double extraSeconds = clock.remainderSeconds;
    if (!assets_.authoredCast() || index < 0 || index >= static_cast<int>(assets_.actors().size()))
        return std::nullopt;
    const auto& actor = assets_.actors()[index];
    if (!actor.nativeObject.empty()) {
        render::ModelNodePoseRequest request;
        request.groundPlaneEnabled = true;
        request.groundClearance = 0.0025f;
        request.assetId = actor.slot.c_str();
        request.phloPath = actor.nativeObject.c_str();
        const auto motion = this->motion(index, rules, clock, arrival, arriving);
        request.animation = motion.animation->c_str();
        request.nodeName = actor.cameraTargetNodeName.c_str();
        request.animationTime = motion.time;
        request.looping = motion.animation == &actor.idleAnimation;
        std::copy_n(glm::value_ptr(actor.position), 3, request.position);
        request.yawRadians = actor.yawRadians;
        request.scale = actor.scale;
        render::ModelNodePoseResult result;
        require(modelApi.sampleNodePose(
            modelApi.context, &request, &result),
            std::string("Native camera target pose failed: ") +
                modelApi.lastError(modelApi.context));
        return glm::vec3{result.worldPosition[0], result.worldPosition[1],
                         result.worldPosition[2]};
    }
    if (actor.cameraTargetNode < 0) {
        if (actor.cameraTargetOffsetAuthored)
            return actor.position + actor.cameraTargetOffset;
        return std::nullopt;
    }
    const auto& model = assets_.models()[index];
    const auto motion = this->motion(index, rules, clock, arrival, arriving);
    const int clip = motion.clip >= 0 ? motion.clip : assets_.idleClips()[index];
    const float sampleTime = motion.clip >= 0 ? motion.time :
        std::fmod(static_cast<float>(tick * battleFixedDelta + extraSeconds) +
                  index * .17f, model->animations[clip].durationSec);
    std::string error;
    GltfScenePose pose;
    require(sampleGltfScenePose(model, sampleTime, clip, pose, &error), error);
    const auto offset = modelOffset(index, motion, pose);
    const glm::mat4 placement = glm::translate(glm::mat4(1.0f), actor.position) *
        glm::rotate(glm::mat4(1.0f), actor.yawRadians,
                    glm::vec3(0.0f, 1.0f, 0.0f)) *
        glm::scale(glm::mat4(1.0f), glm::vec3(actor.scale)) *
        glm::translate(glm::mat4(1.0f), offset);
    return glm::vec3(placement *
        glm::vec4(glm::vec3(pose.global[actor.cameraTargetNode][3]), 1.0f));
}

std::vector<int> BattleAnimation::captureReactions(const nlohmann::json& before,
    const nlohmann::json& after, int rulesTick) {
    std::vector<int> completion;
    // Attribute HP changes to the action that ran, including same-step handoff.
    const auto& executedAction = before.at("current_action");
    const auto* reactionPresentation = executedAction.is_object() ?
        battle::findMovePresentation(executedAction.value("vfx_cue", "")) : nullptr;
    for (std::size_t index = 0; index < reactions_.size(); ++index)
        if (after["party"][index]["hp"].get<int>() <
            before["party"][index]["hp"].get<int>()) {
            const bool moveTarget = reactionPresentation &&
                std::find(executedAction.at("targets").begin(),
                          executedAction.at("targets").end(), index) !=
                          executedAction.at("targets").end();
            const int recoilDelay = moveTarget ?
                reactionPresentation->recoilTick - reactionPresentation->damageTick : 0;
            const bool fainted = after["party"][index]["hp"].get<int>() == 0;
            auto& reaction = reactions_[index];
            reaction = {rulesTick + recoilDelay,
                moveTarget && !fainted ? reactionPresentation->recoilRate : 1.0f,
                moveTarget && reactionPresentation->unscaledRecoilRoot};
            if (assets_.authoredCast() && moveTarget &&
                before.at("turn") == after.at("turn") &&
                before.at("action_index") == after.at("action_index")) {
                const auto& actor = assets_.actors()[index];
                const double duration = fainted ? actor.faintDuration : actor.damageDuration;
                const double endTick = after.at("action_delay").get<int>() + recoilDelay +
                    std::ceil(duration / reaction.playbackRate / battleFixedDelta) + 1;
                require(std::isfinite(endTick) && endTick <= 36000,
                        "Invalid battle reaction duration");
                completion.push_back(static_cast<int>(endTick));
            }
        }
    return completion;
}

std::optional<int> BattleAnimation::attackCompletion(std::size_t index,
    const battle::MovePresentation& cue, int actionDelay) const {
    if (!assets_.authoredCast()) return std::nullopt;
    const auto motion = attack(index, cue);
    if (actionDelay == motion.startTick) return motion.endTick + 1;
    return std::nullopt;
}

const GltfScenePose& BattleAnimation::sampleCastPose(std::size_t index, const Motion& selected,
    const BattleAnimationClock& clock, bool hasArrival, bool arriving,
    const battle::BattleSequenceState& sequence) {
    const int tick = clock.battleTick;
    const double presentationRemainderSeconds = clock.remainderSeconds;
    std::string error;
    auto& pose = castPoses_[index];
    const auto& model = assets_.models()[index];
    const int idleClip = assets_.idleClips()[index];
    const float sampleTime = std::fmod(
        static_cast<float>(tick * battleFixedDelta +
                           presentationRemainderSeconds) + index * .17f,
                                        model->animations[idleClip].durationSec);
    bool sampled = false;
    if (clock.rulesEnabled && (selected.clip != idleClip || arriving)) {
        const float time = selected.clip == idleClip ?
            std::fmod(selected.time,model->animations[idleClip].durationSec) : selected.time;
        sampled = sampleGltfScenePose(model, time,
                                      selected.clip,
                                      pose, &error);
    } else if (!clock.rulesEnabled && index == 4u && sequence.active && tick >= 110 && tick < 119) {
        render::animation::PoseBlendRequest recovery;
        recovery.baseClipIndex = assets_.gestureClip();
        recovery.baseTimeSec = std::fmod(static_cast<float>(
            (tick - 60) * battleFixedDelta + presentationRemainderSeconds),
            model->animations[assets_.gestureClip()].durationSec);
        recovery.targetClipIndex = idleClip;
        recovery.targetTimeSec = sampleTime;
        recovery.crossfadeWeight = (tick - 109) / 9.0f;
        sampled = sampleGltfSceneBlendedPose(model, recovery, pose, &error);
    } else if (!clock.rulesEnabled && index == 4u && sequence.gestureClip == 8) {
        render::animation::PoseBlendRequest gesture;
        gesture.baseClipIndex = idleClip;
        gesture.baseTimeSec = sampleTime;
        gesture.targetClipIndex = assets_.gestureClip();
        gesture.targetTimeSec = std::fmod(static_cast<float>(
            (tick - 60) * battleFixedDelta + presentationRemainderSeconds),
            model->animations[assets_.gestureClip()].durationSec);
        gesture.crossfadeWeight = std::min(1.0f, (tick - 59) / 9.0f);
        sampled = sampleGltfSceneBlendedPose(model, gesture, pose, &error);
    } else {
        const float idleTime = hasArrival ? std::fmod(selected.time,
            model->animations[idleClip].durationSec) : sampleTime;
        sampled = sampleGltfScenePose(model, idleTime, idleClip,
                                      pose, &error);
    }
    require(sampled, error);
    return pose;
}

const GltfScenePose& BattleAnimation::sampleStandInPose(std::size_t index,
    const BattleAnimationClock& clock, const battle::BattleSequenceState& sequence) {
    const int tick = clock.battleTick;
    const double presentationRemainderSeconds = clock.remainderSeconds;
    const float duration = assets_.wes()->animations[1].durationSec;
    std::string error;
    auto& pose = standInPoses_[index];
    const float sampleTime = std::fmod(
        static_cast<float>(tick * battleFixedDelta +
                           presentationRemainderSeconds) + index * .17f,
                                       duration);
    bool sampled = false;
    if (index == 1 && sequence.active && tick >= 110 && tick < 119) {
        render::animation::PoseBlendRequest recovery;
        recovery.baseClipIndex = 8;
        recovery.baseTimeSec = std::fmod(static_cast<float>(
            (tick - 60) * battleFixedDelta + presentationRemainderSeconds),
                                         assets_.wes()->animations[8].durationSec);
        recovery.targetClipIndex = 1;
        recovery.targetTimeSec = sampleTime;
        recovery.crossfadeWeight = (tick - 109) / 9.0f;
        sampled = sampleGltfSceneBlendedPose(assets_.wes(), recovery, pose, &error);
    } else if (index == 1 && sequence.gestureClip == 8) {
        render::animation::PoseBlendRequest gesture;
        gesture.baseClipIndex = 1;
        gesture.baseTimeSec = sampleTime;
        gesture.targetClipIndex = 8;
        gesture.targetTimeSec = std::fmod(static_cast<float>(
            (tick - 60) * battleFixedDelta + presentationRemainderSeconds),
                                          assets_.wes()->animations[8].durationSec);
        gesture.crossfadeWeight = std::min(1.0f, (tick - 59) / 9.0f);
        sampled = sampleGltfSceneBlendedPose(assets_.wes(), gesture, pose, &error);
    } else {
        sampled = sampleGltfScenePose(assets_.wes(), sampleTime, 1,
                                      pose, &error);
    }
    require(sampled, error);
    return pose;
}

BattleAnimation::Trail BattleAnimation::trail(const nlohmann::json& rules,
    const BattleAnimationClock& clock) const {
    Trail result;
    if (clock.rulesEnabled && rules.at("current_action").is_object() &&
        rules["current_action"].value("vfx_cue", "") == "quick-attack") {
        result.actor = rules["current_action"].at("actor").get<int>();
        result.seconds = clock.actionDelay * battleFixedDelta + clock.remainderSeconds;
    }
    result.ghosts = battle::quickAttackTrail(result.seconds);
    if (result.actor >= 0) result.attack = attack(result.actor, *battle::findMovePresentation("quick-attack"));
    return result;
}

glm::vec3 BattleAnimation::actorPosition(std::size_t index, const Trail& trail) const {
    const auto& actor = assets_.actors()[index];
    return actor.position + (static_cast<int>(index) == trail.actor && !trail.attack.usesRootMotion ?
        forward(actor) * battle::quickAttackTravel(trail.seconds) : glm::vec3(0));
}

glm::vec3 BattleAnimation::ghostPosition(std::size_t index, const Trail& trail, std::size_t ghost) const {
    const auto& actor = assets_.actors()[index];
    return actor.position + forward(actor) * (trail.attack.usesRootMotion ? 0.0f : trail.ghosts[ghost].forward);
}

float BattleAnimation::ghostTime(const Trail& trail, std::size_t ghost) const {
    return (trail.ghosts[ghost].seconds - trail.attack.startTick / 60.0f) * trail.attack.playbackRate;
}

const GltfScenePose& BattleAnimation::sampleTrailPose(const Trail& trail, std::size_t ghost) {
    std::string error;
    require(sampleGltfScenePose(assets_.models()[trail.actor], ghostTime(trail, ghost), trail.attack.clip,
        trailPoses_[ghost], &error), error);
    return trailPoses_[ghost];
}

glm::vec3 BattleAnimation::modelOffset(std::size_t index, const Motion& motion, const GltfScenePose& pose) const {
    const auto& actor = assets_.actors()[index];
    const bool confusionDamagePose = actor.confusionDamageCameraRootNode >= 0 &&
        motion.animation == &actor.damageAnimation &&
        index < reactions_.size() && reactions_[index].unscaledRootTravel;
    const auto rootTravel = confusionDamagePose ?
        glm::vec3(pose.global[actor.confusionDamageCameraRootNode][3]) -
            actor.confusionDamageRootRest : glm::vec3(0.0f);
    return actor.modelOffset - rootTravel * (1.0f - 1.0f / actor.scale);
}

bool BattleAnimation::hidden(std::size_t index, const nlohmann::json& rules,
    const Motion& motion, const BattleAnimationClock& clock) const {
    return clock.rulesEnabled && index < 4 && rules["party"][index]["hp"].get<int>() == 0 &&
        !motion.reacting && reactions_[index].startTick < clock.rulesTick;
}
}
