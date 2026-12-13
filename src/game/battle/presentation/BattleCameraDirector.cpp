#include "game/battle/presentation/BattleCameraDirector.h"
#include "game/battle/BiteTimeline.h"
#include "game/battle/ConfusionTimeline.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace cyberpunk::battle::presentation {
using namespace engine;
namespace {
// Retail publishes the prior FOV before each 30 Hz callback updates it.
constexpr double moveCameraCallbackSeconds = 2.0 / 60.0;
void require(bool passed, const std::string& error) {
    if (!passed) throw std::runtime_error(error);
}
nlohmann::json vec(glm::vec3 v) { return {v.x, v.y, v.z}; }
struct ResultCameraRequest {
    int startTick = 0;
    std::uint32_t flags = 0x78;
    std::vector<int> recipients;
    std::string phase;
};
std::optional<ResultCameraRequest> resultCamera(const BattleRulesView& rules) {
    if (rules.utilityEffect && !rules.utilityEffect->recipients.empty()) {
        const auto& effect = *rules.utilityEffect;
        // Common status resources: kind 0, camera part 2, no embedded camera.
        if (effect.id == "stat-down-red" || effect.id == "stat-down-green" ||
            effect.id == "stat-up-gray" || effect.id == "item-recovery")
            return ResultCameraRequest{effect.startTick,
                effect.id == "stat-down-green" ? 0u : 0x78u, effect.recipients, "utility"};
    }
    if (!rules.move) return {};
    const auto& move = *rules.move;
    if (move.damageFailure != battle::DamageFailure::None)
        return ResultCameraRequest{move.recipientStartTick, 0x78, rules.targets,
            move.damageFailure == battle::DamageFailure::Immune ? "immune" : "miss"};
    // A capped stat branches straight to its message; it starts no new resource.
    if (move.failure == battle::SupportFailure::None ||
        move.failure == battle::SupportFailure::StatAtMinimum) return {};
    const bool self = move.failure == battle::SupportFailure::FullHp;
    auto recipients = self ? std::vector<int>{rules.actor} : rules.targets;
    // The missing-ally adapter has no defender model to own the source idle shot.
    if (recipients.empty()) recipients.push_back(rules.actor);
    return ResultCameraRequest{move.resultTick, 0x78, std::move(recipients),
        move.failure == battle::SupportFailure::Miss ? "miss" : "failure"};
}
camera::BattleCameraShot shot(float yaw, float pitch, float fov) {
    camera::BattleCameraShot value;
    value.yawRadians = yaw;
    value.pitchRadians = pitch;
    value.verticalFovDegrees = fov;
    value.marginFraction = .15f;
    value.minDistance = 5.0f;
    value.maxDistance = 20.0f;
    value.farPlane = 2500.0f;
    return value;
}

void orientBitePose(camera::BattleCameraPose& pose) {
    pose.forward = glm::normalize(pose.lookTarget - pose.position);
    pose.right = glm::normalize(glm::cross(pose.forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    pose.up = glm::normalize(glm::cross(pose.right, pose.forward));
    const auto outward = -pose.forward;
    pose.yawRadians = std::atan2(outward.x, outward.z);
    pose.pitchRadians = std::atan2(-pose.forward.y,
                                  glm::length(glm::vec2(pose.forward.x, pose.forward.z)));
    pose.distance = glm::length(pose.lookTarget - pose.position);
}

camera::BattleCameraPose biteAnnouncementPose(double delay, float aspect) {
    const float travel = static_cast<float>(
        std::clamp(delay - 1.0, 0.0, 54.0) / 54.0);
    camera::BattleCameraPose pose;
    pose.position = glm::mix(glm::vec3{-8.9191f, 9.7311f, -4.9335f},
                             glm::vec3{6.8746f, 9.7311f, -4.9335f}, travel) * .1f;
    pose.lookTarget = glm::mix(glm::vec3{-32.5939f, 3.8094f, -26.25f},
                               glm::vec3{-32.4383f, 3.9039f, -26.25f}, travel) * .1f;
    orientBitePose(pose);
    pose.aspectRatio = aspect;
    pose.verticalFovDegrees = 38.0125f;
    pose.nearPlane = .01f;
    pose.farPlane = 3276.8f;
    return pose;
}

float colosseumFloorFov(float frame) {
    // Synchronized HSD lens samples from the Outskirt 0x7B1800 loop. Dense
    // keys preserve its three short transitions; the long holds need few keys.
    struct Key { float frame, fov; };
    static constexpr auto keys = std::to_array<Key>({
        {0.0f, 39.0903f}, {20.5f, 39.0871f}, {40.0f, 39.0804f},
        {60.0f, 39.0750f}, {65.5f, 39.0747f}, {67.0f, 39.0651f},
        {68.5f, 38.9255f}, {70.0f, 38.6321f}, {71.5f, 38.2008f},
        {73.0f, 37.6476f}, {74.5f, 36.9883f}, {76.0f, 36.2389f},
        {79.0f, 34.5333f}, {83.5f, 31.6965f}, {88.0f, 28.9074f},
        {91.0f, 27.2866f}, {92.5f, 26.5956f}, {94.0f, 26.0052f},
        {95.5f, 25.5315f}, {97.0f, 25.1904f}, {98.5f, 24.9978f},
        {100.0f, 24.9597f}, {146.5f, 24.9597f}, {148.0f, 25.0308f},
        {149.5f, 25.2307f}, {151.0f, 25.5390f}, {152.5f, 25.9354f},
        {155.5f, 26.9112f}, {160.0f, 28.5273f}, {163.0f, 29.4692f},
        {164.5f, 29.8385f}, {166.0f, 30.1130f}, {167.5f, 30.2722f},
        {169.0f, 30.3043f}, {200.0f, 30.3045f}, {350.0f, 30.3070f},
        {500.0f, 30.3079f}, {544.0f, 30.3079f}, {545.5f, 30.3558f},
        {547.0f, 30.5937f}, {548.5f, 31.0053f}, {550.0f, 31.5616f},
        {551.5f, 32.2336f}, {553.0f, 32.9925f}, {557.5f, 35.5006f},
        {560.5f, 37.0763f}, {562.0f, 37.7483f}, {563.5f, 38.3046f},
        {565.0f, 38.7162f}, {566.5f, 38.9542f}, {568.0f, 39.0020f},
        {700.0f, 39.0120f},
        {800.0f, 39.0290f}, {900.0f, 39.0500f}, {1000.0f, 39.0690f},
        {1100.0f, 39.0840f}, {1200.0f, 39.0903f},
    });
    frame = std::fmod(std::max(0.0f, frame), 1200.0f);
    const auto upper = std::upper_bound(keys.begin(), keys.end(), frame,
        [](float value, const Key& key) { return value < key.frame; });
    if (upper == keys.begin()) return upper->fov;
    const auto lower = upper - 1;
    if (upper == keys.end()) return lower->fov;
    const float fraction = (frame - lower->frame) / (upper->frame - lower->frame);
    return std::lerp(lower->fov, upper->fov, fraction);
}

} // namespace

camera::BattleCameraPose battleFloorCameraPose(double elapsedSeconds, float aspect,
                                            glm::vec3 center) {
    // GC6E01 0x7B1800 camera: end frame 1201 at half-rate, measured
    // against the Willie battle in Dolphin. Its eye has a small repeatable
    // deviation from a circle; Fourier coefficients fit the HSD eye over the
    // full loop, with <=0.1 GC-unit error on interleaved held-out samples.
    struct Harmonic { float cosine, sine; };
    static constexpr std::array<Harmonic, 16> radiusHarmonics{{
        { .1051635f, .1145841f}, { .0873150f,-.0086425f},
        {-.0646467f,-.0037672f}, { .0354046f, .0874181f},
        { .0771379f,-.0802340f}, {-.0515417f,-.1423360f},
        {-.0366101f, .0219683f}, { .1405276f, .2121601f},
        { .0776528f,-.0314852f}, { .0052499f,-.0046901f},
        { .0238453f, .0038511f}, { .0024876f,-.0199121f},
        { .0019499f,-.0122573f}, { .0012881f,-.0061524f},
        { .0005305f,-.0067590f}, { .0405884f, .0017902f},
    }};
    static constexpr std::array<Harmonic, 16> phaseHarmonics{{
        {-.0407775f, .4105960f}, { .2673434f, .3493774f},
        {-.3356881f, .2277807f}, {-.0416929f,-.1740491f},
        { .1727851f, .2039543f}, {-.3274749f, .2459805f},
        {-.0347267f, .2561789f}, { .6756852f,-.0049205f},
        {-.0297357f,-.1417270f}, {-.0628542f,-.0581292f},
        { .0465149f,-.0278743f}, {-.0065162f, .0092204f},
        { .0071782f,-.0015849f}, { .0237849f, .0012412f},
        { .0164183f,-.0055011f}, { .0350890f,-.1720889f},
    }};
    constexpr float inward = 4.6053f;
    constexpr float downward = 1.7888f;
    const float frame = static_cast<float>(elapsedSeconds / battleCameraSeconds(2));
    const float fov = colosseumFloorFov(frame);
    const float baseAngle = 2.0f * std::numbers::pi_v<float> * frame / 1200.0f;
    const float baseCosine = std::cos(baseAngle), baseSine = std::sin(baseAngle);
    float harmonicCosine = 1.0f, harmonicSine = 0.0f;
    float radius = 156.4217801f, phaseFrames = -2.2247064f;
    for (std::size_t index = 0; index < radiusHarmonics.size(); ++index) {
        const float nextCosine = harmonicCosine * baseCosine - harmonicSine * baseSine;
        harmonicSine = harmonicSine * baseCosine + harmonicCosine * baseSine;
        harmonicCosine = nextCosine;
        radius += radiusHarmonics[index].cosine * harmonicCosine +
                  radiusHarmonics[index].sine * harmonicSine;
        phaseFrames += phaseHarmonics[index].cosine * harmonicCosine +
                       phaseHarmonics[index].sine * harmonicSine;
    }
    const float angle = 2.0f * std::numbers::pi_v<float> *
        (frame + phaseFrames) / 1200.0f;
    const glm::vec3 outward{-std::sin(angle), 0.0f, std::cos(angle)};
    const float height = 6.9989216f;
    const glm::vec3 eye = center + .1f * radius * outward +
                          glm::vec3(0.0f, height, 0.0f);
    const glm::vec3 forward = glm::normalize(
        -inward * outward + glm::vec3(0.0f, -downward, 0.0f));
    const glm::vec3 focus = eye + forward * (height / -forward.y);
    const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    camera::BattleCameraPose pose;
    pose.position = eye;
    pose.lookTarget = focus;
    pose.forward = forward;
    pose.right = right;
    pose.up = glm::normalize(glm::cross(right, forward));
    pose.yawRadians = std::atan2(outward.x, outward.z);
    pose.pitchRadians = std::atan2(downward, inward);
    pose.distance = glm::length(focus - eye);
    pose.aspectRatio = aspect;
    pose.verticalFovDegrees = fov;
    pose.nearPlane = .01f;
    pose.farPlane = 3276.8f;
    return pose;
}


void BattleCameraDirector::configure(const nlohmann::json& moveCameras, const nlohmann::json& cameraDocument) {
    // Build a candidate so rejected source data cannot partially replace a live configuration.
    BattleCameraDirector candidate;
    candidate.loadConfiguration(moveCameras, cameraDocument);
    confusionCameraSamples_.swap(candidate.confusionCameraSamples_);
    moveCameraSequences_.swap(candidate.moveCameraSequences_);
    reset();
}

void BattleCameraDirector::loadConfiguration(const nlohmann::json& moveCameras, const nlohmann::json& cameraDocument) {
    require(cameraDocument.at("schema") == "pokemon-cyberpunk-retail-move-camera-v1" &&
            cameraDocument.at("move") == "Confusion" &&
            cameraDocument.at("sample_rate_hz") == 60 &&
            cameraDocument.at("source_units_per_world_unit") == 10 &&
            cameraDocument.at("samples").is_array() &&
            cameraDocument.at("samples").size() >= battle::confusion::completionTick,
            "Measured Confusion camera has an invalid timeline");
    for (const auto& source : cameraDocument["samples"]) {
        const auto sample = source.get<std::array<float, 7>>();
        require(std::all_of(sample.begin(), sample.end(),
                            [](float value) { return std::isfinite(value); }) &&
                sample[6] > 10.0f && sample[6] < 120.0f,
                "Measured Confusion camera contains an invalid sample");
        confusionCameraSamples_.push_back(sample);
    }
    require(moveCameras.is_object(), "Battle move cameras must be an object");
    for (auto it = moveCameras.begin(); it != moveCameras.end(); ++it) {
        require(battle::findMovePresentation(it.key()) && it.value().is_array() &&
                !it.value().empty() && it.value().size() <= 2,
                "Invalid move-camera profile: " + it.key());
        std::vector<MoveCameraCue> cues;
        for (const auto& source : it.value()) {
            MoveCameraCue cue;
            cue.startTick = source.at("start_tick").get<int>();
            cue.flags = source.at("flags").get<std::uint32_t>();
            cue.templateIndex = source.at("template_index").get<int>();
            const auto subject = source.at("subject").get<std::string>();
            cue.recipient = subject == "recipient";
            cue.requiresHit = source.value("requires_hit", false);
            cue.simultaneousGroup = source.value("simultaneous_group", false);
            require((subject == "actor" || cue.recipient) &&
                    cue.startTick > 0 && cue.templateIndex >= 0 &&
                    (cues.empty() || cues.back().startTick < cue.startTick),
                    "Invalid move-camera sequence for " + it.key());
            cues.push_back(cue);
        }
        moveCameraSequences_.emplace(it.key(), std::move(cues));
    }
    for (const auto& move : battle::movePresentations)
        require(moveCameraSequences_.contains(std::string(move.id)),
                "Missing recovered move-camera profile: " + std::string(move.id));
}

void BattleCameraDirector::validateTemplates(const std::unordered_map<int, BattleWazaNativeTemplate>& templates) const {
    require(templates.contains(0), "Actor lacks shared result-camera template");
    for (const auto& [move, cues] : moveCameraSequences_)
        for (const auto& cue : cues)
            require(templates.contains(cue.templateIndex), "Actor lacks recovered camera template for " + move);
}

void BattleCameraDirector::reset() {
    cameraGroupFollow_.reset();
    cameraGroupTurn_ = cameraGroupAction_ = -1;
    camera_.reset();
    cameraRigActive_ = false;
    cameraSubject_ = -1;
    cameraGroupSubjects_.clear();
    cameraMotion_ = 0;
    cameraMotionSeconds_ = 0.0;
    cameraIdleAimValid_ = false;
    cameraPreviousSubject_ = -1;
    cameraPreviousMotion_ = -1;
    cameraIdleTimer_.reset();
    cameraFloorSeconds_ = 0.0;
    cameraLastTick_ = -1;
    cameraRandom_ = 64u;
    moveCameraRandom_.reset(cameraRandom_);
    moveCameraCache_ = {};
    phase_ = "wide";
}

void BattleCameraDirector::stop() {
    camera_.reset();
    cameraRigActive_ = false;
    moveCameraCache_ = {};
    phase_ = "complete";
}

bool BattleCameraDirector::active(const BattleRulesView& rules, bool authored) const {
    camera::BattleCameraPose unused;
    return (rules.hasAction && authored && moveCameraSequences_.contains(
        rules.cue)) || camera_.pose(unused);
}

std::optional<camera::BattleCameraPose> BattleCameraDirector::effectPose(
    const BattleRulesView& rules, int phase, glm::vec3 origin, float aspect) const {
    const auto* active = moveCameraPhase(rules, phase);
    if (!active) return std::nullopt;
    const double age = (rules.actionTick - active->startActionTick) * battleFixedDelta;
    return sampleBattleWazaNativeCameraShot(active->shot, age + moveCameraCallbackSeconds,
        std::max(0.0, age - moveCameraCallbackSeconds), origin + active->follow.current, aspect);
}

std::string BattleCameraDirector::motionShot() const {
    // Authored shot selection, independent of distance moved between samples.
    auto key=phase_+"/"+std::to_string(cameraSubject_)+"/"+std::to_string(cameraMotion_)+
        "/"+std::to_string(idleShotSerial_)+"/"+std::to_string(moveCameraCache_.turn)+
        "/"+std::to_string(moveCameraCache_.actionIndex)+"/"+std::to_string(cameraGroupTurn_)+
        "/"+std::to_string(cameraGroupAction_);
    for(const auto& phase:moveCameraCache_.phases)
        key+="/"+std::to_string(phase ? phase->startRulesTick : -1);
    return key;
}

void BattleCameraDirector::writeState(nlohmann::json& result, BattlePlacement placement) const {
    result["camera_subject"] = cameraSubject_;
    result["camera_group"] = nlohmann::json::array();
    if (!cameraGroupSubjects_.empty()) {
        result["camera_group_mean"] = vec(placement.point(cameraGroupMean_));
        result["camera_group_focus"] = vec(placement.point(cameraGroupFocus_));
    }
    for (std::size_t i = 0; i < cameraGroupSubjects_.size(); ++i)
        result["camera_group"].push_back({{"slot", cameraGroupSubjects_[i]},
            {"center", vec(placement.point(cameraGroupTargets_[i].position))}, {"radius", cameraGroupTargets_[i].radius}});
    result["camera_motion"] = cameraMotion_;
    result["camera_idle_frames"] =
        static_cast<int>(std::lround(cameraIdleTimer_.elapsedSeconds /
                                     battleCameraSourceTickSeconds));
    result["camera_floor_frames"] =
        static_cast<int>(std::lround(cameraFloorSeconds_ / battleCameraSourceTickSeconds));
    result["move_camera_random"] = {
        {"state", cameraRandom_},
        {"draw_count", moveCameraRandom_.drawCount},
        {"previous_motion", cameraPreviousMotion_}};
    nlohmann::json phases = nlohmann::json::array();
    for (std::size_t index = 0; index < moveCameraCache_.phases.size(); ++index) {
        const auto& phase = moveCameraCache_.phases[index];
        if (!phase) continue;
        phases.push_back({
            {"phase", index}, {"turn", moveCameraCache_.turn},
            {"action_index", moveCameraCache_.actionIndex},
            {"cue", moveCameraCache_.cue},
            {"start_rules_tick", phase->startRulesTick},
            {"start_delay", phase->startActionTick},
            {"subject", phase->subject},
            {"template_index", phase->templateIndex},
            {"motion", phase->shot.motion},
            {"fov_pattern", phase->shot.fovPattern},
            {"duration_frames", phase->shot.durationFrames},
            {"eye_start_source", vec(phase->shot.eyeStartSource)},
            {"eye_end_source", vec(phase->shot.eyeEndSource)},
            {"fov_initial", phase->shot.initialFov},
            {"fov_keys", nlohmann::json::array({
                {{"start", phase->shot.fovKeys[0].start},
                 {"end", phase->shot.fovKeys[0].end},
                 {"start_frame", phase->shot.fovKeys[0].startFrame},
                 {"end_frame", phase->shot.fovKeys[0].endFrame}},
                {{"start", phase->shot.fovKeys[1].start},
                 {"end", phase->shot.fovKeys[1].end},
                 {"start_frame", phase->shot.fovKeys[1].startFrame},
                 {"end_frame", phase->shot.fovKeys[1].endFrame}}})},
            {"follow", {
                {"current", vec(placement.direction(phase->follow.current))},
                {"start", vec(placement.direction(phase->follow.start))},
                {"end", vec(placement.direction(phase->follow.end))},
                {"elapsed_seconds", phase->follow.elapsedSeconds},
                {"duration_seconds", phase->follow.durationSeconds}}}});
    }
    result["move_camera_phases"] = std::move(phases);
}

camera::BattleCameraPose BattleCameraDirector::confusionCameraPose(double delay, float aspect,
                                                            bool targetFainted) const {
    require(!confusionCameraSamples_.empty(), "Measured Confusion camera is unavailable");
    const double frame = std::clamp(delay - 1.0, 0.0,
        static_cast<double>(targetFainted ?
            confusionCameraSamples_.size() - 1 :
            battle::confusion::lastNonlethalCameraFrame));
    const auto lower = static_cast<std::size_t>(frame);
    const auto upper = std::min(lower + 1, confusionCameraSamples_.size() - 1);
    const float fraction = static_cast<float>(frame - lower);
    const auto& first = confusionCameraSamples_[lower];
    const auto& second = confusionCameraSamples_[upper];
    camera::BattleCameraPose pose;
    pose.position = glm::mix(glm::vec3(first[0], first[1], first[2]),
                             glm::vec3(second[0], second[1], second[2]),
                             fraction) * .1f;
    pose.lookTarget = glm::mix(glm::vec3(first[3], first[4], first[5]),
                               glm::vec3(second[3], second[4], second[5]),
                               fraction) * .1f;
    orientBitePose(pose);
    pose.aspectRatio = aspect;
    pose.verticalFovDegrees = std::lerp(first[6], second[6], fraction);
    pose.nearPlane = .01f;
    pose.farPlane = 3276.8f;
    return pose;
}

const BattleCameraDirector::MoveCameraPhase* BattleCameraDirector::moveCameraPhase(
    const BattleRulesView& rules, int phase) const {
    if (phase < 0 || phase > 1 || rules.screen != BattleScreen::Resolving ||
        !rules.hasAction) return nullptr;
    const std::string cue = rules.cue;
    const auto profile = moveCameraSequences_.find(cue);
    if (profile == moveCameraSequences_.end() ||
        static_cast<std::size_t>(phase) >= profile->second.size()) return nullptr;
    if (moveCameraCache_.turn != rules.turn ||
        moveCameraCache_.actionIndex != rules.actionIndex ||
        moveCameraCache_.cue != cue ||
        (profile->second[phase].requiresHit && rules.actionTick >=
            rules.move->damageTick && !rules.hit)) return nullptr;
    const auto& cached = moveCameraCache_.phases[phase];
    return cached ? &*cached : nullptr;
}

void BattleCameraDirector::advance(const BattleRulesView& rules, int tick, const BattleCameraScene& scene) {
    if (!scene.authored || rules.screen != BattleScreen::Resolving ||
        !rules.hasAction) return;
    const std::string cueName = rules.cue;
    const int turn = rules.turn;
    const int actionIndex = rules.actionIndex;
    if (moveCameraCache_.turn != turn ||
        moveCameraCache_.actionIndex != actionIndex ||
        moveCameraCache_.cue != cueName) {
        moveCameraCache_ = {};
        moveCameraCache_.turn = turn;
        moveCameraCache_.actionIndex = actionIndex;
        moveCameraCache_.cue = cueName;
    }
    if (const auto request = resultCamera(rules);
        request && rules.actionTick >= request->startTick) {
        // Simultaneous groups retain the game's paired shot and consume no
        // invisible per-recipient camera draws.
        if (request->recipients.size() == 1)
            advancePhase(moveCameraCache_.phases[2], request->recipients.front(),
                request->flags, 0, request->startTick, rules.actionTick, tick, scene);
        return;
    }
    if (!rules.moveAction || (rules.move && !rules.move->playsSuccessSequence())) return;
    const auto found = moveCameraSequences_.find(cueName);
    if (found == moveCameraSequences_.end()) return;
    const int delay = rules.actionTick;
    const auto& cues = found->second;
    const auto& presentation = *rules.move;
    const int cut = cues.size() == 2 ? scene.attackCut(
        rules.actor, presentation, sequenceCameraTick(presentation, cues[1])) : sequenceCameraTick(presentation, cues[0]);
    const int phase = cues.size() == 2 && delay >= cut ? 1 : 0;
    const auto& cue = cues[phase];
    const int startTick = sequenceCameraTick(presentation, cue);
    if (delay < (phase == 1 ? cut : startTick) ||
        (cue.requiresHit && delay >= presentation.damageTick && !rules.hit) ||
        (cue.simultaneousGroup && rules.targets.size() > 1)) return;
    advancePhase(moveCameraCache_.phases[phase], cue.recipient ? rules.target : rules.actor,
        cue.flags, cue.templateIndex, startTick, delay, tick, scene);
}

void BattleCameraDirector::advancePhase(std::optional<MoveCameraPhase>& cached, int subject,
    std::uint32_t flags, int templateIndex, int startTick, int delay, int tick,
    const BattleCameraScene& scene) {
    if (!cached) {
        require(subject >= 0 && subject < 4,
                "Invalid procedural move-camera subject");
        const auto& actor = scene.actors[subject];
        BattleWazaNativeCameraInput input;
        input.sequenceFlags = flags;
        input.modelId = actor.cameraModelId;
        input.ownerSignedByte76 = subject < 2 ? -1 : 1;
        input.modelPositionZ = actor.position.z * 10.0f;
        input.trainerPokemonCount = 2;
        input.classifier = actor.cameraClassifier;
        input.modelYaw = actor.yawRadians;
        input.boundMinY = actor.cameraBoundMinY;
        input.boundMaxY = actor.cameraBoundMaxY;
        input.boundExtent = actor.cameraBoundExtent;
        require(actor.cameraTemplates != nullptr, "Camera subject has no native templates");
        input.cameraTemplate = actor.cameraTemplates->at(templateIndex);
        input.origin = actor.position;
        moveCameraRandom_.state = cameraRandom_;
        moveCameraRandom_.previousMotion = cameraPreviousMotion_;
        MoveCameraPhase phaseState;
        // An early clip cutoff shows the recipient's opening pose sooner.
        // Keep the native shot/follow clock on its authored impact boundary.
        phaseState.startRulesTick = tick + std::max(0, startTick-delay);
        phaseState.startActionTick = std::max(delay, startTick);
        phaseState.subject = subject;
        phaseState.templateIndex = templateIndex;
        phaseState.shot = makeBattleWazaNativeCameraShot(
            input, moveCameraRandom_);
        cameraRandom_ = moveCameraRandom_.state;
        cameraPreviousMotion_ = moveCameraRandom_.previousMotion;
        const auto focus = scene.animatedPart(subject, tick, 0).value_or(
            actor.position + glm::vec3(0.0f, actor.focusHeight, 0.0f));
        phaseState.follow.reset(focus - actor.position);
        cached = std::move(phaseState);
    } else if (tick == cached->startRulesTick && tick > cached->lastUpdateTick) {
        const auto& actor = scene.actors[cached->subject];
        const auto focus = scene.animatedPart(cached->subject, tick, 0).value_or(
            actor.position + glm::vec3(0.0f, actor.focusHeight, 0.0f));
        cached->follow.reset(focus - actor.position);
    } else if (tick > cached->startRulesTick && tick > cached->lastUpdateTick) {
        cached->follow.advance((tick - std::max(cached->startRulesTick, cached->lastUpdateTick)) / 60.0);
        if ((tick - cached->startRulesTick) % 2 == 0) {
            const auto& actor = scene.actors[cached->subject];
            const auto focus = scene.animatedPart(
                cached->subject, tick, 0).value_or(
                    actor.position + glm::vec3(0.0f, actor.focusHeight, 0.0f));
            cached->follow.retarget(focus - actor.position);
        }
    }
    cached->lastUpdateTick = std::max(tick, cached->lastUpdateTick);
}

void BattleCameraDirector::frame(const BattleRulesView& rules, int tick, float aspect, double extraSeconds, const BattleCameraScene& scene) {
    std::string error;
    cameraGroupSubjects_.clear();
    std::array<camera::BattleCameraTarget, 6> all{};
    for (std::size_t index = 0; index < (scene.authored ? 6u : 4u); ++index)
        all[index] = {scene.actors[index].position +
                      glm::vec3(0.0f, scene.actors[index].focusHeight, 0.0f),
                      scene.actors[index].focusHeight};
    const std::array<camera::BattleCameraTarget, 2> first{all[0], all[2]};
    const std::array<camera::BattleCameraTarget, 2> second{all[1], all[3]};
    const std::span<const camera::BattleCameraTarget> wide(all.data(), scene.authored ? 6u : 4u);
    auto wideShot = shot(.10f, scene.authored ? .25f : .38f, 48.0f);
    if (scene.authored) wideShot.focusOffset.y = -.4f;
    if (!rules.document.is_null()) {
        const auto screen = rules.screen;
        if (screen != BattleScreen::Result) {
            auto commandTargets = all;
            for (std::size_t index = 0; index < commandTargets.size(); ++index)
                commandTargets[index].radius = index >= 4 ? .55f : .3f;
            auto subjectTargets = [&](int index) {
                return std::span<const camera::BattleCameraTarget>(&commandTargets[index], 1);
            };
            auto animatedPart = [&](int index) {
                const auto& actor = scene.actors[index];
                if (actor.nativeModel) {
                    if (actor.cameraTargetOffsetAuthored)
                        return std::optional<glm::vec3>{
                            actor.position + actor.cameraTargetOffset};
                    return std::optional<glm::vec3>{};
                }
                return scene.animatedPart(index, tick, extraSeconds);
            };
            auto actorShot = [&](int index, int motion) {
                const bool ally = index == 0 || index == 1 || index == 4;
                const float sign = ally ? 1.0f : -1.0f;
                const float yaw[] = {.55f, .80f, 1.45f, 1.75f};
                const float pitch[] = {.04f, .16f, .02f, .12f};
                const float distance[] = {1.85f, 2.6f, 2.2f, 3.0f};
                auto value = shot(sign * yaw[motion], pitch[motion], 45.0f);
                value.minDistance = distance[motion] * (index >= 4 ? 2.1f : 1.0f);
                value.maxDistance = 14.0f;
                value.marginFraction = .08f;
                value.focusOffset = glm::vec3(std::cos(value.yawRadians), 0.0f,
                                              -std::sin(value.yawRadians)) * .25f;
                value.focusOffset.y = index >= 4 ? 0.0f : -.2f;
                return value;
            };
            const int elapsed = cameraLastTick_ < 0 ? 0 : std::max(0, tick - cameraLastTick_);
            const double elapsedSeconds = battleCameraSeconds(elapsed);
            cameraLastTick_ = tick;
            if (screen == BattleScreen::Resolving && rules.hasAction) {
                const int actor = std::clamp(rules.actor, 0, 3);
                const int requestedTarget = rules.target;
                const int target = requestedTarget >= 0 && requestedTarget < 4 ? requestedTarget : actor;
                const int delay = rules.actionTick;
                const bool failed=rules.move && rules.move->failure!=battle::SupportFailure::None;
                const bool damageFailed=rules.move && rules.move->damageFailure!=battle::DamageFailure::None;
                const auto request = resultCamera(rules);
                const bool atResult = request && delay >= request->startTick;
                const bool utility = atResult && request->phase == "utility";
                const bool atFailure = atResult && !utility;
                const auto& recipients = atResult ? request->recipients : rules.targets;
                if (atResult && recipients.size() == 1 && scene.authored &&
                    moveCameraCache_.turn == rules.turn &&
                    moveCameraCache_.actionIndex == rules.actionIndex &&
                    moveCameraCache_.cue == rules.cue && moveCameraCache_.phases[2]) {
                    const auto& active = *moveCameraCache_.phases[2];
                    const auto& owner = scene.actors[active.subject];
                    const double age = std::max(0.0,
                        (delay - active.startActionTick) * battleFixedDelta + extraSeconds);
                    cameraPose_ = sampleBattleWazaNativeCameraShot(active.shot,
                        age + moveCameraCallbackSeconds,
                        std::max(0.0, age - moveCameraCallbackSeconds),
                        owner.position + active.follow.sample(extraSeconds), aspect);
                    cameraSubject_ = active.subject;
                    cameraMotion_ = active.shot.motion;
                    phase_ = request->phase;
                    cameraRigActive_ = false;
                    cameraIdleTimer_.reset();
                    return;
                }
                const bool move = rules.moveAction && !failed && !damageFailed;
                const bool missed=move && rules.move &&
                    (rules.move->behavior==battle::MoveBehavior::Damage ||
                     rules.move->behavior==battle::MoveBehavior::Spread) &&
                    delay>=rules.move->damageTick && !rules.hit;
                const auto& presentation = rules.move;
                const bool bite = rules.cue == "bite";
                const bool confusion = rules.cue == "confusion";
                const auto foundCamera = moveCameraSequences_.find(
                    rules.cue);
                if (!utility && !missed && move && presentation && scene.authored && foundCamera != moveCameraSequences_.end()) {
                    const auto& cues = foundCamera->second;
                    const int cut = cues.size() == 2 ? scene.attackCut(
                        actor, *presentation, sequenceCameraTick(*presentation, cues[1])) : sequenceCameraTick(*presentation, cues[0]);
                    const int phaseIndex = cues.size() == 2 && delay >= cut ? 1 : 0;
                    const auto& cue = cues[phaseIndex];
                    const int startTick = sequenceCameraTick(*presentation, cue);
                    const bool impact = cue.recipient;
                    if (delay >= (phaseIndex == 1 ? cut : startTick) &&
                        (!cue.requiresHit || delay < presentation->damageTick || rules.hit) &&
                        !(cue.simultaneousGroup && rules.targets.size() > 1)) {
                        const int subject = impact ? target : actor;
                        const auto& subjectActor = scene.actors[subject];
                        if (const auto* active = moveCameraPhase(
                                rules, phaseIndex)) {
                            const auto focus = subjectActor.position +
                                active->follow.sample(extraSeconds);
                            cameraSubject_ = subject;
                            cameraMotion_ = active->shot.motion;
                            phase_ = impact ? "impact" :
                                delay >= presentation->attackTick ? "effect" : "attack";
                            cameraRigActive_ = false;
                            cameraIdleTimer_.reset();
                            const double age = std::max(0.0,
                                (delay - active->startActionTick) * battleFixedDelta +
                                extraSeconds);
                            cameraPose_ = sampleBattleWazaNativeCameraShot(
                                active->shot, age + moveCameraCallbackSeconds,
                                std::max(0.0, age - moveCameraCallbackSeconds),
                                focus, aspect);
                            if (impact && rules.document["party"][target]["hp"].get<int>() == 0 &&
                                bite && delay > startTick + 50) {
                                const float progress = std::clamp(
                                    static_cast<float>((delay - startTick - 50) /
                                                       60.0 + extraSeconds),
                                    0.0f, 1.0f);
                                const float blend = progress * progress * (3.0f - 2.0f * progress);
                                cameraPose_.lookTarget = glm::mix(cameraPose_.lookTarget,
                                    subjectActor.position + glm::vec3(0.0f,
                                        subjectActor.focusHeight, 0.0f), blend);
                                cameraPose_.verticalFovDegrees = glm::mix(
                                    cameraPose_.verticalFovDegrees, 38.0f, blend);
                                orientBitePose(cameraPose_);
                                phase_ = "faint";
                            }
                            return;
                        }
                    }
                }
                if (!damageFailed && bite && actor == 0 && target == 2 && scene.authored &&
                    delay < battle::bite::attackerCameraTick) {
                    cameraSubject_ = actor;
                    phase_ = "attack";
                    cameraRigActive_ = false;
                    cameraIdleTimer_.reset();
                    cameraPose_ = biteAnnouncementPose(
                        delay + extraSeconds * 60.0, aspect);
                    cameraPose_.position+=scene.origin;cameraPose_.lookTarget+=scene.origin;
                    return;
                }
                if (!damageFailed && confusion && actor == 1 && target == 2 && scene.authored &&
                    !confusionCameraSamples_.empty() &&
                    delay < moveCameraSequences_.at("confusion")[0].startTick) {
                    cameraSubject_ = actor;
                    phase_ = "attack";
                    cameraRigActive_ = false;
                    cameraIdleTimer_.reset();
                    cameraPose_ = confusionCameraPose(
                        delay + extraSeconds * 60.0, aspect);
                    cameraPose_.position+=scene.origin;cameraPose_.lookTarget+=scene.origin;
                    return;
                }
                const bool impact = utility || atFailure || (move && delay >=
                    (presentation ? scene.attackCut(actor, *presentation, presentation->cameraCutTick()) : 24));
                const bool targetEffect = move && delay >=
                    (presentation ? presentation->attackTick : 12);
                int subject = atResult && !recipients.empty()?recipients.front():presentation ? (impact ? target : actor) :
                    (targetEffect ? target : actor);
                const std::string phase = atResult ? request->phase :
                    missed?"miss":failed ? "failure" : impact ? "impact" :
                                          targetEffect ? "effect" : "attack";
                auto activeTargets = subjectTargets(subject);
                const bool group = (atResult || (presentation && impact &&
                    (presentation->behavior == battle::MoveBehavior::Spread ||
                     presentation->behavior == battle::MoveBehavior::SideBarrier))) &&
                    recipients.size() > 1;
                if (group) {
                    float radius = 1.0f;
                    for (const auto& recipient : recipients) {
                        const int slot = recipient;
                        cameraGroupSubjects_.push_back(slot);
                        if (scene.authored) radius = std::max(radius,
                            std::max(scene.actors[slot].focusHeight * 1.25f, scene.actors[slot].cameraSourceSpan));
                    }
                    require(cameraGroupSubjects_.size() == 2, "Paired camera requires two recipients");
                    for (std::size_t i = 0; i < cameraGroupSubjects_.size(); ++i) {
                        const int slot = cameraGroupSubjects_[i];
                        cameraGroupTargets_[i] = {scene.animatedPart(slot, tick, extraSeconds)
                            .value_or(all[slot].position), radius};
                    }
                    // Equal sphere radii make the fitted focus the arithmetic
                    // mean of the two posed centers, regardless of actor size.
                    cameraGroupMean_ = (cameraGroupTargets_[0].position + cameraGroupTargets_[1].position) * .5f;
                    cameraGroupFocus_ = cameraGroupMean_;
                    if (presentation && presentation->behavior == battle::MoveBehavior::Spread) {
                        const int turn = rules.turn;
                        const int actionIndex = rules.actionIndex;
                        if (turn != cameraGroupTurn_ || actionIndex != cameraGroupAction_) {
                            cameraGroupFollow_.reset();
                            cameraGroupTurn_ = turn;
                            cameraGroupAction_ = actionIndex;
                        }
                        const auto focus = cameraGroupFollow_.sample(
                            {cameraGroupMean_.x, cameraGroupMean_.y, cameraGroupMean_.z}, tick, extraSeconds);
                        cameraGroupFocus_ = {focus[0], focus[1], focus[2]};
                    }
                    auto pairedShot = actorShot(target, 0);
                    pairedShot.yawRadians = target < 2 ? 1.35f : -1.35f;
                    pairedShot.pitchRadians = .12f;
                    pairedShot.verticalFovDegrees = 42.0f;
                    pairedShot.marginFraction = .15f;
                    pairedShot.minDistance = 6.0f;
                    pairedShot.maxDistance = 30.0f;
                    // Fit the actual spheres about the filtered focus. Inflating
                    // their radii by follow lag introduces unnecessary zoom.
                    pairedShot.focusOffset = cameraGroupFocus_ - cameraGroupMean_;
                    require(camera_.cut(pairedShot, cameraGroupTargets_,
                                        aspect, cameraPose_, &error), error);
                    cameraSubject_ = -1;
                    cameraMotion_ = 0;
                    cameraIdleTimer_.reset();
                    cameraRigActive_ = true;
                    phase_ = phase;
                    return;
                }
                if (!cameraRigActive_ || cameraSubject_ != subject ||
                    ((presentation || utility) && phase_ != phase) ||
                    (phase_ != "attack" && phase_ != "failure" &&
                    phase_ != "effect" && phase_ != "impact" && phase_ != "utility" && phase_ != "miss" && phase_ != "immune")) {
                    cameraSubject_ = subject;
                    cameraMotion_ = 0;
                    cameraIdleTimer_.reset();
                    auto actionShot = actorShot(subject < 0 ? target : subject, 0);
                    if (bite && phase != "impact") {
                        // Hold the caster shot through the physical attack and its effect.
                        actionShot = shot(0.0f, .10f, 48.0f);
                        actionShot.minDistance = 5.5f;
                        actionShot.maxDistance = 10.0f;
                        actionShot.marginFraction = .08f;
                        actionShot.focusOffset = {0.45f, 0.0f, 0.0f};
                    } else if (bite && phase == "impact") {
                        // The Inspector views this unrotated effect from +X.
                        // Keep that handedness while framing the recoil.
                        actionShot = shot(.47f, .21f, 55.0f);
                        actionShot.minDistance = 5.0f;
                        actionShot.maxDistance = 14.0f;
                        actionShot.marginFraction = .08f;
                        actionShot.focusOffset = {0.5f, 0.0f, 0.0f};
                    } else if (confusion) {
                        // Frame the fixed-plane ring and the full target
                        // model; the default actor close-up clips both.
                        actionShot.minDistance = phase == "impact" ? 4.5f : 4.0f;
                        actionShot.maxDistance = 12.0f;
                        actionShot.marginFraction = .08f;
                        actionShot.focusOffset = {0.0f, 0.0f, 0.0f};
                    }
                    if ((presentation || utility) && !bite && !confusion) {
                        actionShot.minDistance = 5.0f;
                        actionShot.maxDistance = 16.0f;
                        actionShot.focusOffset = {0.0f, .4f, 0.0f};
                        actionShot.marginFraction = .15f;
                    }
                    require(camera_.cut(actionShot, activeTargets,
                                        aspect, cameraPose_, &error), error);
                    cameraRigActive_ = true;
                }
                require(camera_.step(activeTargets, aspect,
                                     std::min(elapsed, 15) * battleFixedDelta,
                                     false, cameraPose_, &error), error);
                phase_ = phase;
                return;
            }
            // The floor clip continues behind idle actor shots; move/action
            // sequences replace it until selection resumes.
            cameraRigActive_ = false;
            cameraFloorSeconds_ = std::fmod(cameraFloorSeconds_ + elapsedSeconds,
                                            battleCameraSeconds(2400));
            if (phase_ == "idle") {
                cameraMotionSeconds_ += elapsedSeconds;
                // Retail mode 8 presents the final actor frame for one more
                // camera callback before the running floor clip takes over.
                if (cameraMotionSeconds_ + 1e-9 >=
                    battleCameraSeconds(cameraIdleShot_.durationTicks + 2)) {
                    phase_ = "floor";
                    cameraSubject_ = -1;
                    cameraMotionSeconds_ = 0.0;
                    cameraIdleTimer_.reset();
                }
            }
            if (phase_ != "idle") {
                if (phase_ != "floor") {
                    camera_.reset();
                    cameraSubject_ = -1;
                    cameraIdleTimer_.reset();
                }
                const glm::vec3 center = (all[0].position + all[1].position +
                                          all[2].position + all[3].position) * .25f;
                cameraPose_ = battleFloorCameraPose(
                    cameraFloorSeconds_ + extraSeconds, aspect,
                    glm::vec3(center.x, 0.0f, center.z));
                phase_ = "floor";
            }
            if (screen == BattleScreen::Command || screen == BattleScreen::Move || screen == BattleScreen::Call || screen == BattleScreen::Target ||
                screen == BattleScreen::Item || screen == BattleScreen::Pokemon || screen == BattleScreen::Inspect) {
                if (phase_ == "floor") cameraIdleTimer_.advance(elapsedSeconds);
                while (cameraIdleTimer_.consumeInterval()) {
                    if (battleIdleRandom(cameraRandom_) > .5f) continue;
                    constexpr std::array<int, 6> order{4, 0, 1, 5, 2, 3};
                    std::array<int, 6> candidates{};
                    int count = 0;
                    for (int index : order)
                        if (index < 4 ? rules.document["party"][index]["hp"].get<int>() > 0 : scene.authored)
                            candidates[count++] = index;
                    if (count == 0) continue;
                    do {
                        cameraSubject_ = candidates[battleIdleRandomIndex(cameraRandom_, count)];
                    } while (count > 1 && cameraSubject_ == cameraPreviousSubject_);
                    cameraPreviousSubject_ = cameraSubject_;
                    BattleWazaCameraRandom idleRandom;
                    idleRandom.state = cameraRandom_;
                    idleRandom.previousMotion = cameraPreviousMotion_;
                    cameraMotion_ = idleRandom.selectMotion(0);
                    cameraRandom_ = idleRandom.state;
                    cameraPreviousMotion_ = idleRandom.previousMotion;
                    constexpr std::array<int, 6> duration{118, 180, 98, 118, 60, 60};
                    const bool trainer = cameraSubject_ >= 4;
                    const bool reverse = cameraSubject_ == 0 || cameraSubject_ == 1 ||
                                         cameraSubject_ == 4;
                    const glm::vec3 root = scene.authored ? scene.actors[cameraSubject_].position
                                                        : scene.actors[cameraSubject_ % 4].position;
                    const float yaw = scene.authored ? scene.actors[cameraSubject_].yawRadians
                                                   : (reverse ? 1.57079637f : -1.57079637f);
                    const float focusHeight = scene.authored
                        ? scene.actors[cameraSubject_].focusHeight : .9f;
                    const float sourceHeightMax = scene.authored
                        ? scene.actors[cameraSubject_].cameraSourceHeightMax : .9f;
                    const float subjectSpan = scene.authored
                        ? scene.actors[cameraSubject_].cameraSourceSpan : focusHeight * 1.4f;
                    ++idleShotSerial_;
                    cameraIdleShot_ = makeBattleIdleShot(root, yaw, focusHeight,
                        sourceHeightMax, subjectSpan, trainer,
                        scene.authored && scene.actors[cameraSubject_].cameraSourceFovKeys,
                        reverse,
                        duration[cameraSubject_], cameraMotion_, cameraRandom_);
                    cameraMotionSeconds_ = 0.0;
                    cameraIdleAimValid_ = false;
                    phase_ = "idle";
                }
            }
            if (phase_ == "idle") {
                const auto raw = sampleBattleIdleShot(cameraIdleShot_,
                    cameraMotionSeconds_ + extraSeconds,
                    cameraSubject_, aspect, animatedPart(cameraSubject_));
                if (!cameraIdleAimValid_) {
                    cameraIdleAim_ = raw.lookTarget;
                    cameraIdleAimValid_ = true;
                } else {
                    // Retail cameraMoveTargetOfs uses 0.2 seconds. The source
                    // callback runs at 30 Hz (2 battle ticks), so one callback
                    // closes 1/6 of the gap to the newly sampled model part.
                    const float follow = 1.0f - std::pow(5.0f / 6.0f,
                        static_cast<float>(elapsedSeconds * 30.0));
                    cameraIdleAim_ = glm::mix(cameraIdleAim_, raw.lookTarget, follow);
                }
                cameraPose_ = aimBattleIdlePose(raw, cameraIdleAim_);
            }
            return;
        }
        cameraSubject_ = -1;
        cameraIdleTimer_.reset();
        cameraLastTick_ = tick;
    }
    camera_.reset();
    cameraRigActive_ = false;
    require(camera_.cut(wideShot, wide, aspect, cameraPose_, &error), error);
    phase_ = "wide";
    for (int current = 1; current <= (!rules.document.is_null() ? 0 : tick); ++current) {
        if (current == 30) {
            const bool blended = camera_.blendTo(shot(-.48f, .25f, 42.0f), first,
                                                 aspect, .5f, cameraPose_, &error);
            require(blended, error);
            phase_ = "blend";
        }
        if (current == 60) {
            const bool cut = camera_.cut(shot(.52f, .28f, 42.0f), second,
                                         aspect, cameraPose_, &error);
            require(cut, error);
            phase_ = "counter";
        }
        if (current == 90) {
            const bool shaken = camera_.startShake({.12f, 8.0f, .3f, 17u}, &error);
            require(shaken, error);
            phase_ = "impact";
        }
        const auto active = current < 30 ? wide
                           : current < 60 ? std::span<const camera::BattleCameraTarget>(first)
                                          : std::span<const camera::BattleCameraTarget>(second);
        const bool stepped = camera_.step(active, aspect, battleFixedDelta,
                                          false, cameraPose_, &error);
        require(stepped, error);
        if (current == 110) phase_ = "settle";
    }
}

} // namespace cyberpunk::battle::presentation
