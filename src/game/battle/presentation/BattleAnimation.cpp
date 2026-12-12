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
BattleAnimation::BattleAnimation(const BattleAssets& assets) : assets_(assets) {
    if (assets.authoredCast() && assets.actors()[4].hairMotionProfile)
        trainerHair_ = std::make_unique<field::presentation::OutskirtHairWind>(
            *assets.models()[4], *assets.actors()[4].hairMotionProfile);
}

void BattleAnimation::applyTrainerHair(const glm::mat4& placement, int tick, glm::vec2 wind, double seconds) {
    if (trainerHair_) trainerHair_->apply(castPoses_[4], placement, tick, hairResets_, false, wind, seconds);
}

nlohmann::json BattleAnimation::trainerHairState() const {
    return trainerHair_ ? trainerHair_->state() : nlohmann::json(nullptr);
}

BattleAnimation::Attack BattleAnimation::attack(std::size_t index, const battle::MovePresentation& cue) const {
    const auto& actor = assets_.actors()[index];
    if (cue.motion==battle::AttackMotion::Idle)
        return {&actor.idleAnimation,assets_.idleClips()[index],0.0f,cue.animationTick,cue.animationTick};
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
    if (cue.sequenceStartTick > 0) {
        result.startTick = cue.animationTick;
        result.endTick = cue.animationEndTick;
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
    if (cue.sequenceStartTick > 0) return requested;
    if (!assets_.authoredCast()) return requested;
    const auto attack = this->attack(index, cue);
    const auto& limits = assets_.actors()[index].attackCameraEndSeconds;
    if (const auto found = limits.find(*attack.animation); found != limits.end())
        return std::min(requested, attack.startTick + static_cast<int>(
            std::floor(found->second / attack.playbackRate * 60.0f + 1e-4f)));
    return requested;
}

BattleAnimation::Motion BattleAnimation::motion(std::size_t index, const BattleRulesView& rules,
    const BattleAnimationClock& clock, const BattleArrival* arrival, bool arriving) const {
    const int tick = clock.battlePresentationTick;
    const double extraSeconds = clock.presentationRemainderSeconds;
    const auto& actor = assets_.actors()[index];
    Motion motion{&actor.idleAnimation, assets_.idleClips()[index],
                      static_cast<float>(tick * battleFixedDelta + extraSeconds) +
                          static_cast<float>(index) * .17f};
    if (arrival && !arriving && index < 4)
        motion.time=arrival->idleSeconds(index,arrival->duration()+tick+extraSeconds*60.0);
    if (!clock.rulesEnabled || index >= reactions_.size()) return motion;

    const auto& reaction = reactions_[index];
    const int start = reaction.startRulesTick;
    const float age = static_cast<float>(
        (clock.rulesTick - start) * battleFixedDelta + extraSeconds);
    if (reaction.knockout && start >= 0 && age >= 0.0f &&
        rules.document.at("party")[index].at("hp").get<int>() == 0) {
        // A KO goes straight to faint, including recoil damage to the attacker.
        // Hold the final pose while recall shrinks it, never return to idle.
        return {&actor.faintAnimation, actor.faintClip,
            std::min(age, actor.faintDuration), age < actor.faintDuration};
    }
    if (rules.hasAction && rules.actor == static_cast<int>(index)) {
        if (const auto& cue = rules.move) {
            const int delay = clock.actionTick;
            const auto attack = this->attack(index, *cue);
            const float attackAge = static_cast<float>(
                ((delay - attack.startTick) * battleFixedDelta + extraSeconds) * attack.playbackRate);
            if (delay >= attack.startTick && delay < attack.endTick && attackAge < attack.duration)
                return {attack.animation, attack.clip, attackAge, false, true};
        }
    }
    const float damageAge = age * reaction.playbackRate;
    if (start >= 0 && damageAge >= 0.0f && damageAge < actor.damageDuration)
        return {&actor.damageAnimation, actor.damageClip, damageAge, true};
    return motion;
}

BattleAnimation::Motion BattleAnimation::presentedMotion(std::size_t index, const BattleRulesView& rules,
    BattleAnimationClock clock, const BattleArrival* arrival, bool arriving) const {
    const int hostTick = clock.presentationTick;
    const double extraSeconds = clock.presentationRemainderSeconds;
    clock.battlePresentationTick=arrival ? std::max(0,hostTick-arrival->duration()) : hostTick;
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

std::optional<glm::vec3> BattleAnimation::sampleAnimatedPart(int index, const BattleRulesView& rules,
    const BattleAnimationClock& clock, const BattleArrival* arrival, bool arriving,
    const render::ModelRenderPluginApi& modelApi) const {
    const int tick = clock.battlePresentationTick;
    const double extraSeconds = clock.presentationRemainderSeconds;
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

void BattleAnimation::captureReactions(const BattleRulesView& before,
    const BattleRulesView& after, int rulesTick) {
    // Attribute HP changes to the action that ran, including same-step handoff.
    const auto& reactionPresentation = before.move;
    for (std::size_t index = 0; index < reactions_.size(); ++index)
        if (before.document["party"][index]["hp"].get<int>() == 0 &&
            after.document["party"][index]["hp"].get<int>() > 0) {
            reactions_[index] = {};
        } else if (after.document["party"][index]["hp"].get<int>() <
            before.document["party"][index]["hp"].get<int>()) {
            const bool moveTarget = reactionPresentation &&
                std::find(before.targets.begin(),
                          before.targets.end(), index) !=
                          before.targets.end();
            const bool fainted = after.document["party"][index]["hp"].get<int>() == 0;
            // The recipient effect can lead the actual hit (jaws closing, etc.).
            // Both outcomes start at contact; KO replaces recoil, not its cue.
            const int impactDelay = moveTarget ?
                std::max(0,reactionPresentation->recoilTick - reactionPresentation->damageTick) : 0;
            auto& reaction = reactions_[index];
            reaction = {rulesTick + impactDelay,
                moveTarget && !fainted ? reactionPresentation->recoilRate : 1.0f,
                moveTarget && !fainted && reactionPresentation->unscaledRecoilRoot,
                before.turn, before.actionIndex, fainted,{}};
            if(fainted && after.document["party"][index].contains("faint_presentation"))
                reaction.faint=battle::readFaintPresentation(after.document["party"][index]["faint_presentation"]);
        }
}

double BattleAnimation::faintAge(std::size_t index,const BattleRulesView& rules,double rulesTick) const {
    if(index>=reactions_.size() || !rules.document.is_object())return -1;
    const auto& reaction=reactions_[index];
    if(!reaction.knockout || reaction.startRulesTick<0 ||
        rules.document.at("party")[index].at("hp").get<int>()!=0)return -1;
    return rulesTick-reaction.startRulesTick;
}
double BattleAnimation::faintRecallTick(std::size_t index,const BattleRulesView& rules,double rulesTick) const {
    const double age=faintAge(index,rules,rulesTick);
    if(age<0)return -1;
    const auto& reaction=reactions_[index];
    const int faintTicks=reaction.faint?reaction.faint->recallStart:
        static_cast<int>(std::ceil(assets_.actors()[index].faintDuration*60.0f));
    return std::max(-1.0,age-faintTicks);
}
glm::mat4 BattleAnimation::faintAttachment(std::size_t index,const render::ModelRenderPluginApi& modelApi) const {
    const auto& actor=assets_.actors().at(index);
    const auto& reaction=reactions_.at(index);
    auto& cached=faintAttachments_.at(index);
    if(cached.start==reaction.startRulesTick && cached.start>=0)return cached.transform;
    glm::mat4 transform=glm::translate(glm::mat4(1),actor.position);
    if(reaction.faint && !actor.faintRecallNodeName.empty()) {
        const float time=reaction.faint->recallStart/60.f;
        if(!actor.nativeObject.empty()) {
            render::ModelNodePoseRequest request;
            request.assetId=actor.slot.c_str();request.phloPath=actor.nativeObject.c_str();
            request.animation=actor.faintAnimation.c_str();request.animationTime=time;request.looping=false;
            request.nodeName=actor.faintRecallNodeName.c_str();
            std::copy_n(glm::value_ptr(actor.position),3,request.position);
            request.yawRadians=actor.yawRadians;request.scale=actor.scale;
            request.groundPlaneEnabled=true;request.groundClearance=.0025f;
            render::ModelNodePoseResult result;
            require(modelApi.sampleNodePose && modelApi.sampleNodePose(modelApi.context,&request,&result),
                "Could not sample faint attachment");
            transform=glm::make_mat4(result.worldTransform);
        } else {
            const auto& model=assets_.models()[index];
            const auto node=std::find(model->nodeNames.begin(),model->nodeNames.end(),actor.faintRecallNodeName);
            require(node!=model->nodeNames.end(),"Missing faint attachment node: "+actor.faintRecallNodeName+" for "+actor.slot);
            GltfScenePose pose;std::string error;
            require(sampleGltfScenePose(model,time,actor.faintClip,pose,&error),error);
            Motion faint{&actor.faintAnimation,actor.faintClip,time,true};
            const auto offset=modelOffset(index,faint,pose);
            transform=glm::translate(glm::mat4(1),actor.position) *
                glm::rotate(glm::mat4(1),actor.yawRadians,glm::vec3(0,1,0)) *
                glm::scale(glm::mat4(1),glm::vec3(actor.scale)) *
                glm::translate(glm::mat4(1),offset) * pose.global[std::size_t(node-model->nodeNames.begin())];
        }
        // DOWNIN attachment type 4 inherits position/rotation, not the owner's shrink.
        for(int c=0;c<3;++c) {
            const float length=glm::length(glm::vec3(transform[c]));
            require(std::isfinite(length) && length>1e-6f,"Degenerate faint attachment");
            transform[c]/=length;
        }
    }
    cached={reaction.startRulesTick,transform};
    return transform;
}

int BattleAnimation::faintRecallDuration(std::size_t index) const {
    if(index<reactions_.size() && reactions_[index].faint) {
        const auto& p=*reactions_[index].faint;return p.complete-p.recallStart;
    }
    return BattleRecall::durationTicks;
}
float BattleAnimation::faintScale(std::size_t index,const BattleRulesView& rules,double rulesTick) const {
    const double tick=faintRecallTick(index,rules,rulesTick);
    if(tick<0) return 1.0f;
    if(reactions_[index].faint) return reactions_[index].faint->scale(tick+reactions_[index].faint->recallStart);
    return BattleRecall::scale(tick);
}

bool BattleAnimation::actionAnimationPending(const BattleRulesView& rules, int rulesTick) const {
    if (!assets_.authoredCast() || !rules.hasAction) return false;
    // Check the next simulation boundary, using the same selection as rendering.
    // Colosseum's sequence entry checks model completion (0x801D81CC);
    // future animation entries remain pending rather than completing early.
    BattleAnimationClock clock;
    clock.rulesEnabled = true;
    clock.rulesTick = rulesTick + 1;
    clock.actionTick = rules.actionTick + 1;
    for (std::size_t index = 0; index < reactions_.size(); ++index) {
        if (rules.move && rules.actor == static_cast<int>(index) &&
            rules.document.at("party")[index].at("hp").get<int>() > 0) {
            const auto selected = attack(index, *rules.move);
            if (rules.move->motion!=battle::AttackMotion::Idle && (clock.actionTick < selected.startTick ||
                motion(index, rules, clock, nullptr, false).attacking)) return true;
        }
        const auto& reaction = reactions_[index];
        if (reaction.startRulesTick >= 0 && reaction.turn == rules.turn &&
            reaction.actionIndex == rules.actionIndex &&
            (clock.rulesTick < reaction.startRulesTick ||
             (!reaction.faint && motion(index, rules, clock, nullptr, false).reacting) ||
             (reaction.knockout && rules.document.at("party")[index].at("hp").get<int>() == 0 &&
                 faintRecallTick(index, rules, clock.rulesTick) < faintRecallDuration(index)))) return true;
    }
    return false;
}

const GltfScenePose& BattleAnimation::sampleCastPose(std::size_t index, const Motion& selected,
    const BattleAnimationClock& clock, bool hasArrival, bool arriving,
    const battle::BattleSequenceState& sequence) {
    const int tick = clock.battlePresentationTick;
    const double presentationRemainderSeconds = clock.presentationRemainderSeconds;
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
    const int tick = clock.battlePresentationTick;
    const double presentationRemainderSeconds = clock.presentationRemainderSeconds;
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

BattleAnimation::Trail BattleAnimation::trail(const BattleRulesView& rules,
    const BattleAnimationClock& clock) const {
    Trail result;
    if (clock.rulesEnabled && rules.hasAction &&
        rules.cue == "quick-attack") {
        result.actor = rules.actor;
        result.seconds = clock.actionTick * battleFixedDelta + clock.presentationRemainderSeconds;
    }
    if (result.actor>=0 && rules.move) {
        result.ghosts=battle::quickAttackTrail(result.seconds,*rules.move);
        result.forward=battle::quickAttackTravel(result.seconds,*rules.move);
        result.attack=attack(result.actor,*rules.move);
    }
    return result;
}

glm::vec3 BattleAnimation::actorPosition(std::size_t index, const Trail& trail) const {
    const auto& actor = assets_.actors()[index];
    return actor.position + (static_cast<int>(index) == trail.actor && !trail.attack.usesRootMotion ?
        forward(actor) * trail.forward : glm::vec3(0));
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

bool BattleAnimation::hidden(std::size_t index, const BattleRulesView& rules,
    const Motion& motion, const BattleAnimationClock& clock) const {
    if (!clock.rulesEnabled || index >= reactions_.size() ||
        rules.document["party"][index]["hp"].get<int>() != 0) return false;
    const auto& reaction=reactions_[index];
    if(reaction.faint) return clock.rulesTick+clock.presentationRemainderSeconds*60.0 >=
        reaction.startRulesTick+reaction.faint->hide;
    if(motion.reacting) return false;
    if(reaction.knockout && reaction.startRulesTick>=0 &&
        clock.rulesTick<reaction.startRulesTick)return false;
    const double recallTick = faintRecallTick(index, rules,
        clock.rulesTick + clock.presentationRemainderSeconds * 60.0);
    return recallTick < 0 || BattleRecall::scale(recallTick) <= 0.0f;
}
}
