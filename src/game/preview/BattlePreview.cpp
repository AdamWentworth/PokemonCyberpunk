#include "../battle/QuickAttackTrail.h"
#include "BattlePreview.h"
#include "BattlePerformance.h"
#include "engine/render/IWorldDepthControl.h"
#include "../battle/MovePresentation.h"
#include "../battle/MoveEnvironment.h"

#include "engine/core/Environment.h"
#include "engine/assets/phlosion/PhlosionCookedModelPackage.h"
#include "engine/render/Camera3D.h"
#include "BattleRulesOverlay.h"
#include "../battle/BiteTimeline.h"
#include "../battle/ConfusionTimeline.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <SDL_loadso.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace cyberpunk::preview {
namespace {
using namespace render::gltf::scene;
namespace fs = std::filesystem;

struct ActorSlot {
    const char* name;
    glm::vec3 position;
};

constexpr std::array<ActorSlot, 4> slots{{
    {"ally-left", {-3.2f, 0.0f, 5.0f}},
    {"ally-right", {-0.8f, 0.0f, 5.0f}},
    {"opponent-left", {-3.2f, 0.0f, 2.0f}},
    {"opponent-right", {-0.8f, 0.0f, 2.0f}},
}};

// Retail move-camera publishes an eye step at setup, then publishes the
// previously computed FOV before each 30 Hz camera callback updates it.
constexpr double moveCameraCallbackSeconds = 2.0 / 60.0;

enum NavigationKey : std::size_t {
    Forward, Backward, Left, Right, Down, Up, Fast
};

void require(bool passed, const std::string& error) {
    if (!passed) throw std::runtime_error(error);
}

nlohmann::json vec(glm::vec3 value) {
    return {value.x, value.y, value.z};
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

camera::BattleCameraPose colosseumFloorPose(double elapsedSeconds, float aspect,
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

std::array<camera::BattleCameraTarget, 6> targets() {
    std::array<camera::BattleCameraTarget, 6> result{};
    for (std::size_t index = 0; index < slots.size(); ++index)
        result[index] = {slots[index].position + glm::vec3(0.0f, .9f, 0.0f), .9f};
    return result;
}
} // namespace

BattlePreview::BattlePreview(bool audioOutput)
    : hudAtlas_(env::get("PHLOSION_BATTLE_HUD_PNG").value_or("")),
      vfxPlugin_(env::get("PHLOSION_BATTLE_VFX_PLUGIN").value_or("")),
      audioOutput_(mixer_),
      audioOutputRequested_(audioOutput) {
    BattlePerformance loadTrace("load-battle");
    const auto fieldPath = env::get("PHLOSION_OUTSKIRT_BATTLE_GLB");
    const auto wesPath = env::get("PHLOSION_OUTSKIRT_WES_GLB");
    const auto castScene = env::get("PHLOSION_BATTLE_SCENE_JSON");
    const auto castRoot = env::get("PHLOSION_BATTLE_CAST_ROOT");
    const auto pokemonRoot = env::get("PHLOSION_BATTLE_POKEMON_ROOT");
    require(fieldPath && !fieldPath->empty(),
            "Battle preview requires PHLOSION_OUTSKIRT_BATTLE_GLB");
    require(static_cast<bool>(castScene) == static_cast<bool>(castRoot),
            "Battle cast needs both PHLOSION_BATTLE_SCENE_JSON and PHLOSION_BATTLE_CAST_ROOT");
    std::string error;
    { BattlePerformance trace("load-field");
    const bool loadedField = loadGltfSceneAsset(*fieldPath, field_, &error);
    require(loadedField, error);
    const bool posedField = sampleGltfScenePose(field_, 0.0f, kBindPoseClip,
                                                fieldPose_, &error);
    require(posedField, error); }
    if (castScene) {
        std::ifstream input(*castScene);
        require(static_cast<bool>(input), "Cannot open battle cast scene: " + *castScene);
        nlohmann::json document;
        input >> document;
        require(document.at("schema") == "pokemon-cyberpunk-outskirt-battle-preview-v1" &&
                document.at("actors").is_array() && document.at("actors").size() == 6u,
                "Battle cast scene must contain six ordered actors");
        moveEnvironmentEnabled_ = document.value("move_environment_color", false);
        const fs::path cameraRelative(document.at("confusion_camera").get<std::string>());
        require(!cameraRelative.empty() && !cameraRelative.is_absolute() &&
                std::find(cameraRelative.begin(), cameraRelative.end(), fs::path("..")) ==
                    cameraRelative.end(),
                "Confusion camera must be a scene-relative asset");
        const fs::path cameraPath = fs::path(*castScene).parent_path() / cameraRelative;
        std::ifstream cameraInput(cameraPath);
        require(static_cast<bool>(cameraInput),
                "Cannot open measured Confusion camera: " + cameraPath.string());
        nlohmann::json cameraDocument;
        cameraInput >> cameraDocument;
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
        const auto& moveCameras = document.at("move_camera_sequences");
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
        constexpr std::array<const char*, 6> expectedSlots{
            "ally-left", "ally-right", "opponent-left", "opponent-right",
            "ally-trainer", "opponent-trainer"};
        for (std::size_t index = 0; index < castActors_.size(); ++index) {
            const auto& authored = document["actors"][index];
            auto& actor = castActors_[index];
            actor.slot = authored.at("slot").get<std::string>();
            require(actor.slot == expectedSlots[index], "Unexpected battle cast slot: " + actor.slot);
            actor.model = authored.value("model", authored.value("native_object", std::string{}));
            if (authored.contains("native_object")) {
                actor.nativeObject = authored.at("native_object").get<std::string>();
                actor.nativeSha256 = authored.at("native_sha256").get<std::string>();
                actor.nativeStats = authored.at("native_stats");
                require(actor.nativeSha256.size() == 64u,
                        "Native battle Pokemon needs a SHA-256 identity");
                for (const char* key : {"primitives", "vertices", "indices", "materials", "clips"})
                    require(actor.nativeStats.at(key).get<std::uint32_t>() > 0u,
                            std::string("Invalid native battle model stat: ") + key);
                require(pokemonRoot && !pokemonRoot->empty(),
                        "Native battle Pokemon need PHLOSION_BATTLE_POKEMON_ROOT");
                const fs::path nativeRelative(actor.nativeObject);
                require(!nativeRelative.empty() && !nativeRelative.is_absolute() &&
                        std::find(nativeRelative.begin(), nativeRelative.end(), fs::path("..")) == nativeRelative.end(),
                        "Native battle Pokemon path must be relative");
                actor.nativeObject = (fs::path(*pokemonRoot) / nativeRelative).string();
                require(fs::is_regular_file(actor.nativeObject),
                        "Missing native battle Pokemon: " + actor.nativeObject);
            }
            actor.displayName = authored.at("display_name").get<std::string>();
            const auto position = authored.at("position").get<std::array<float, 3>>();
            actor.position = {position[0], position[1], position[2]};
            const auto offset = authored.value("model_offset", std::array<float, 3>{0.0f, 0.0f, 0.0f});
            actor.modelOffset = {offset[0], offset[1], offset[2]};
            actor.yawRadians = glm::radians(authored.at("yaw_degrees").get<float>());
            actor.scale = authored.value("scale", 1.0f);
            actor.focusHeight = authored.at("focus_height").get<float>();
            actor.cameraSourceHeightMax = authored.at("camera_source_height_max").get<float>();
            actor.cameraSourceSpan = authored.at("camera_source_span").get<float>();
            if (index < 4) {
                actor.cameraClassifier = authored.at("camera_classifier").get<int>();
                const int cameraModelId = authored.value("camera_model_id", 0);
                require(cameraModelId >= 0 && cameraModelId <= 65535,
                        "Invalid camera model ID");
                actor.cameraModelId = static_cast<std::uint16_t>(cameraModelId);
                const auto& bounds = authored.at("camera_source_bounds");
                actor.cameraBoundMinY = bounds.at("min_y").get<float>();
                actor.cameraBoundMaxY = bounds.at("max_y").get<float>();
                const auto extent = bounds.at("extent").get<std::array<float, 3>>();
                actor.cameraBoundExtent = {extent[0], extent[1], extent[2]};
                actor.cameraBoundsProvenance = authored.value(
                    "camera_bounds_provenance", "native");
                for (const auto& descriptor : authored.at("camera_templates")) {
                    BattleWazaNativeTemplate cameraTemplate;
                    cameraTemplate.index = descriptor.at("index").get<int>();
                    cameraTemplate.count = descriptor.at("count").get<int>();
                    cameraTemplate.markers = descriptor.at("markers").get<std::array<int, 3>>();
                    cameraTemplate.movementFrames = descriptor.at("movement_frames").get<int>();
                    require(cameraTemplate.index >= 0 && cameraTemplate.count >= 2 &&
                            cameraTemplate.count <= 4 && cameraTemplate.movementFrames > 0 &&
                            actor.cameraTemplates.emplace(cameraTemplate.index, cameraTemplate).second,
                            "Invalid or duplicate source camera template for " + actor.slot);
                }
                for (const auto& [move, cues] : moveCameraSequences_)
                    for (const auto& cue : cues)
                        require(actor.cameraTemplates.contains(cue.templateIndex),
                                "Missing camera template for " + actor.slot + ": " + move);
                actor.cameraTargetNodeName = authored.value(
                    "camera_target_node_name", std::string{});
                require(std::isfinite(actor.cameraBoundMinY) &&
                        std::isfinite(actor.cameraBoundMaxY) &&
                        actor.cameraBoundMaxY >= actor.cameraBoundMinY &&
                        std::isfinite(actor.cameraBoundExtent.x) &&
                        std::isfinite(actor.cameraBoundExtent.y) &&
                        std::isfinite(actor.cameraBoundExtent.z) &&
                        glm::all(glm::greaterThan(actor.cameraBoundExtent,
                                                  glm::vec3(0.0f))) &&
                        (actor.nativeObject.empty() ||
                         !actor.cameraTargetNodeName.empty()),
                        "Invalid source camera model inputs for " + actor.slot);
            }
            actor.cameraSourceFovKeys = authored.value("camera_source_fov_keys", false);
            if (const auto target = authored.find("camera_target_offset");
                target != authored.end()) {
                require(target->is_array() && target->size() == 3,
                        "Invalid battle camera target offset");
                actor.cameraTargetOffset = {(*target)[0].get<float>(),
                                            (*target)[1].get<float>(),
                                            (*target)[2].get<float>()};
                actor.cameraTargetOffsetAuthored = true;
            }
            actor.idleAnimation = authored.at("idle_animation").get<std::string>();
            actor.gestureAnimation = authored.value("gesture_animation", std::string{});
            actor.physicalAnimation = authored.value("physical_animation", std::string{});
            actor.specialAnimation = authored.value("special_animation", std::string{});
            actor.damageAnimation = authored.value("damage_animation", std::string{});
            if (const auto limits = authored.find("attack_camera_end_seconds"); limits != authored.end()) {
                require(index < 4u && limits->is_object(), "Invalid attack camera limits");
                for (const auto& [clip, value] : limits->items()) {
                    const float seconds = value.get<float>();
                    require(!clip.empty() && std::isfinite(seconds) && seconds > 0,
                            "Invalid attack camera endpoint");
                    actor.attackCameraEndSeconds.emplace(clip, seconds);
                }
            }
            if (const auto overrides = authored.find("move_animations"); overrides != authored.end()) {
                require(index < 4u && overrides->is_object(), "Invalid actor move animations");
                for (const auto& [id, binding] : overrides->items()) {
                    const auto* move = battle::findMovePresentation(id);
                    require(move && move->id == id, "Unknown move animation: " + id);
                    MoveAnimation animation;
                    animation.animation = binding.at("animation").get<std::string>();
                    animation.startTick = binding.at("start_tick").get<int>();
                    animation.endTick = binding.at("end_tick").get<int>();
                    animation.attackVfxForward = binding.value("attack_vfx_forward", .6f);
                    animation.playbackRate = binding.value("playback_rate", 1.0f);
                    animation.usesRootMotion = binding.value("uses_root_motion", false);
                    require(!animation.animation.empty() && std::isfinite(animation.attackVfxForward) &&
                        std::isfinite(animation.playbackRate) && animation.playbackRate > 0 &&
                        animation.playbackRate <= 8 &&
                        animation.startTick >= 1 &&
                        animation.endTick > animation.startTick && animation.endTick <= 36000,
                        "Invalid move animation window: " + id);
                    actor.moveAnimations.emplace(id, std::move(animation));
                }
            }
            actor.faintAnimation = authored.value("faint_animation", std::string{});
            require((index < 4u) == !actor.physicalAnimation.empty() &&
                    (index < 4u) == !actor.specialAnimation.empty() &&
                    (index < 4u) == !actor.damageAnimation.empty() &&
                    (index < 4u) == !actor.faintAnimation.empty(),
                    "Battle Pokemon animation bindings are incomplete");
            require(std::isfinite(actor.position.x) && std::isfinite(actor.position.y) &&
                    std::isfinite(actor.position.z) && std::isfinite(actor.yawRadians) &&
                    std::isfinite(actor.modelOffset.x) && std::isfinite(actor.modelOffset.y) &&
                    std::isfinite(actor.modelOffset.z) && std::isfinite(actor.scale) &&
                    actor.scale > 0.0f && actor.scale < 4.0f &&
                    actor.focusHeight > 0.0f && actor.focusHeight < 4.0f &&
                    std::isfinite(actor.cameraSourceHeightMax) &&
                    actor.cameraSourceHeightMax >= .6f &&
                    actor.cameraSourceHeightMax <= 2.0f &&
                    std::isfinite(actor.cameraSourceSpan) &&
                    actor.cameraSourceSpan > 0.0f && actor.cameraSourceSpan < 4.0f &&
                    std::isfinite(actor.cameraTargetOffset.x) &&
                    std::isfinite(actor.cameraTargetOffset.y) &&
                    std::isfinite(actor.cameraTargetOffset.z),
                    "Invalid battle cast placement");
            BattlePerformance actorTrace("load-actor", -1, static_cast<int>(index));
            if (actor.nativeObject.empty()) {
                const fs::path relative(actor.model);
                require(!relative.empty() && !relative.is_absolute() &&
                        std::find(relative.begin(), relative.end(), fs::path("..")) == relative.end(),
                        "Battle cast model must be relative to the private cast root");
                const auto path = (fs::path(*castRoot) / relative).string();
                require(loadGltfSceneAsset(path, castModels_[index], &error), error);
                auto findClip = [&](const std::string& name) {
                    const auto& animations = castModels_[index]->animations;
                    const auto found = std::find_if(animations.begin(), animations.end(),
                        [&](const auto& clip) { return clip.name == name && clip.durationSec > 0.0f; });
                    require(found != animations.end(), "Missing battle cast clip " + name);
                    return static_cast<int>(found - animations.begin());
                };
                castIdleClips_[index] = findClip(actor.idleAnimation);
                for (auto& [id, binding] : actor.moveAnimations) {
                    binding.clip = findClip(binding.animation);
                    binding.duration = castModels_[index]->animations[binding.clip].durationSec;
                }
                if (!actor.physicalAnimation.empty()) {
                    actor.physicalClip = findClip(actor.physicalAnimation);
                    actor.physicalDuration = castModels_[index]->animations[actor.physicalClip].durationSec;
                    require(actor.physicalDuration > 0.0f, "Empty battle attack clip");
                }
                if (!actor.damageAnimation.empty()) {
                    actor.damageClip = findClip(actor.damageAnimation);
                    actor.damageDuration = castModels_[index]->animations[actor.damageClip].durationSec;
                    require(actor.damageDuration > 0.0f, "Empty battle damage clip");
                }
                if (!actor.specialAnimation.empty()) {
                    actor.specialClip = findClip(actor.specialAnimation);
                    actor.specialDuration = castModels_[index]->animations[actor.specialClip].durationSec;
                    require(actor.specialDuration > 0.0f, "Empty battle special attack clip");
                }
                if (!actor.faintAnimation.empty()) {
                    actor.faintClip = findClip(actor.faintAnimation);
                    actor.faintDuration = castModels_[index]->animations[actor.faintClip].durationSec;
                    require(actor.faintDuration > 0.0f, "Empty battle faint clip");
                }
                constexpr std::array<int, 6> idlePartIds{
                    0x2A, 0x3E, 0x35, 0x3B, 0x19, 0x06};
                const int partId = idlePartIds[index];
                const std::string partName = "Bone_" +
                    std::string(partId < 10 ? "0" : "") + std::to_string(partId);
                const auto& nodes = castModels_[index]->nodes;
                const auto part = std::find_if(nodes.begin(), nodes.end(),
                    [&](const auto& node) {
                        return node.name == partName ||
                               node.name.starts_with(partName + "_");
                    });
                require(part != nodes.end(), "Missing idle camera target part " + partName);
                actor.cameraTargetNode = static_cast<int>(part - nodes.begin());
                if (authored.contains("confusion_damage_camera_root")) {
                    const auto rootName = authored.at("confusion_damage_camera_root")
                        .get<std::string>();
                    const auto root = std::find_if(nodes.begin(), nodes.end(),
                        [&](const auto& node) { return node.name == rootName; });
                    require(root != nodes.end(), "Missing Confusion camera root " + rootName);
                    actor.confusionDamageCameraRootNode = static_cast<int>(root - nodes.begin());
                    GltfScenePose damageStartPose;
                    require(sampleGltfScenePose(castModels_[index], 0.0f,
                        actor.damageClip, damageStartPose, &error), error);
                    actor.confusionDamageRootRest = glm::vec3(
                        damageStartPose.global[actor.confusionDamageCameraRootNode][3]);
                }
                if (!actor.gestureAnimation.empty()) {
                    require(index == 4u, "Only the ally trainer can drive the preview gesture");
                    castGestureClip_ = findClip(actor.gestureAnimation);
                }
            } else if (!actor.damageAnimation.empty()) {
                assets::phlosion::CookedModelPackage package;
                require(assets::phlosion::loadCookedModelPackage(
                            actor.nativeObject, package, &error), error);
                auto duration = [&](const std::string& name) {
                    const auto found = std::find_if(package.clips.begin(), package.clips.end(),
                        [&](const auto& clip) {
                            return clip.name == name && clip.durationSeconds > 0.0f;
                        });
                    require(found != package.clips.end(), "Missing native battle clip " + name);
                    return found->durationSeconds;
                };
                duration(actor.idleAnimation);
                if (!actor.physicalAnimation.empty())
                    actor.physicalDuration = duration(actor.physicalAnimation);
                if (!actor.specialAnimation.empty())
                    actor.specialDuration = duration(actor.specialAnimation);
                actor.damageDuration = duration(actor.damageAnimation);
                actor.faintDuration = duration(actor.faintAnimation);
                for (auto& [id, binding] : actor.moveAnimations)
                    binding.duration = duration(binding.animation);
            }
            for (const auto& [id, binding] : actor.moveAnimations) {
                require(std::isfinite(binding.duration) && binding.duration > 0.0f &&
                    (binding.endTick-binding.startTick) * battleFixedDelta * binding.playbackRate <= binding.duration + 1e-5f,
                    "Move animation window exceeds clip: " + id);
                const auto& move = *battle::findMovePresentation(id);
                require(move.attackPlaybackRate == 1.0f || binding.startTick < move.damageTick,
                        "Slowed attack must begin before impact: " + id);
            }
            for (const auto& [clip, seconds] : actor.attackCameraEndSeconds) {
                float duration = clip == actor.physicalAnimation ? actor.physicalDuration :
                    clip == actor.specialAnimation ? actor.specialDuration : 0.0f;
                for (const auto& [id, binding] : actor.moveAnimations)
                    if (binding.animation == clip) duration = binding.duration;
                require(seconds < duration, "Attack camera endpoint is outside a bound clip: " + clip);
            }
        }
        require(castGestureClip_ >= 0, "Battle cast needs Wes's gesture animation");
        if (std::any_of(castActors_.begin(), castActors_.end(),
                        [](const CastActor& actor) { return !actor.nativeObject.empty(); })) {
            const auto pluginPath = env::get("PHLOSION_BATTLE_POKEMON_PLUGIN");
            require(pluginPath && !pluginPath->empty(),
                    "Native battle Pokemon need PHLOSION_BATTLE_POKEMON_PLUGIN");
#ifdef _WIN32
            // LoadLibraryEx searches next to the staged plugin for its native
            // dependencies; SDL_LoadObject uses the process search path.
            battlePokemonLibrary_ = LoadLibraryExW(
                fs::path(*pluginPath).wstring().c_str(), nullptr,
                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
            const auto loadError = GetLastError();
#else
            battlePokemonLibrary_ = SDL_LoadObject(pluginPath->c_str());
#endif
            if (!battlePokemonLibrary_) {
#ifdef _WIN32
                throw std::runtime_error("Battle Pokemon plugin load failed (Windows " +
                    std::to_string(loadError) + "): " + *pluginPath);
#else
                throw std::runtime_error("Battle Pokemon plugin load failed: " +
                    *pluginPath + ": " + SDL_GetError());
#endif
            }
#ifdef _WIN32
            const auto symbol = GetProcAddress(
                static_cast<HMODULE>(battlePokemonLibrary_),
                render::modelRenderPluginEntryPoint);
#else
            const auto symbol = SDL_LoadFunction(battlePokemonLibrary_,
                render::modelRenderPluginEntryPoint);
#endif
            if (!symbol) {
#ifdef _WIN32
                FreeLibrary(static_cast<HMODULE>(battlePokemonLibrary_));
#else
                SDL_UnloadObject(battlePokemonLibrary_);
#endif
                battlePokemonLibrary_ = nullptr;
                throw std::runtime_error("Battle Pokemon plugin entry point missing");
            }
            const auto create = reinterpret_cast<render::CreateModelRenderPlugin>(symbol);
            const bool created = create(render::modelRenderPluginAbi, &battlePokemonApi_);
            if (!created || battlePokemonApi_.abi != render::modelRenderPluginAbi ||
                battlePokemonApi_.size != sizeof(render::ModelRenderPluginApi) ||
                !battlePokemonApi_.context || !battlePokemonApi_.render ||
                !battlePokemonApi_.lastError || !battlePokemonApi_.destroy ||
                !battlePokemonApi_.sampleNodePose) {
                if (battlePokemonApi_.context && battlePokemonApi_.destroy)
                    battlePokemonApi_.destroy(battlePokemonApi_.context);
#ifdef _WIN32
                FreeLibrary(static_cast<HMODULE>(battlePokemonLibrary_));
#else
                SDL_UnloadObject(battlePokemonLibrary_);
#endif
                battlePokemonLibrary_ = nullptr;
                throw std::runtime_error("Battle Pokemon plugin ABI mismatch");
            }
        }
        castEnabled_ = true;
    } else {
        require(wesPath && !wesPath->empty(),
                "Battle preview requires PHLOSION_OUTSKIRT_WES_GLB");
        require(loadGltfSceneAsset(*wesPath, wes_, &error), error);
        require(wes_->animations.size() > 8u &&
                wes_->animations[1].durationSec > 0.0f &&
                wes_->animations[8].durationSec > 0.0f,
                "Battle preview needs Wes's idle and gesture clips");
    }
    std::array<float, 9600> tone{};
    for (std::size_t index = 0; index < tone.size(); ++index) {
        const float time = static_cast<float>(index) / audio::sampleRate;
        const float falloff = 1.0f - static_cast<float>(index) / tone.size();
        tone[index] = .2f * falloff * std::sin(2.0f * 3.14159265f * 330.0f * time);
    }
    require(audio::AudioClip::create(audio::sampleRate, 1u, tone, impactClip_, &error), error);
    if (audioOutput && !audioOutput_.start(&error))
        std::cerr << "[BattlePreview] Audio device unavailable; using null sink: " << error << '\n';
    const auto rulesPath = env::get("PHLOSION_BATTLE_RULES_PLUGIN");
    const auto rulesConfig = env::get("PHLOSION_BATTLE_RULES_JSON");
    require(static_cast<bool>(rulesPath) == static_cast<bool>(rulesConfig),
            "Battle rules need both plugin and JSON config");
    if (rulesPath) {
#ifdef _WIN32
        rulesLibrary_ = LoadLibraryExW(fs::path(*rulesPath).wstring().c_str(), nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
#else
        rulesLibrary_ = SDL_LoadObject(rulesPath->c_str());
#endif
        require(rulesLibrary_ != nullptr, "Could not load battle rules plugin: " + *rulesPath);
#ifdef _WIN32
        const auto symbol = GetProcAddress(static_cast<HMODULE>(rulesLibrary_),
                                           "phlosionBattleRulesPluginCreate");
#else
        const auto symbol = SDL_LoadFunction(rulesLibrary_, "phlosionBattleRulesPluginCreate");
#endif
        require(symbol != nullptr, "Battle rules plugin entry point missing");
        const auto create = reinterpret_cast<CreateBattleRulesPlugin>(symbol);
        require(create(battleRulesPluginAbi, rulesConfig->c_str(), &rulesApi_) &&
                rulesApi_.abi == battleRulesPluginAbi &&
                rulesApi_.size == sizeof(BattleRulesPluginApi) && rulesApi_.context &&
                rulesApi_.destroy && rulesApi_.reset && rulesApi_.navigate &&
                rulesApi_.confirm && rulesApi_.back && rulesApi_.select &&
                rulesApi_.step && rulesApi_.abort && rulesApi_.complete &&
                rulesApi_.stateJson && rulesApi_.lastError && rulesApi_.deferActionCompletion && rulesApi_.setPlayerState && rulesApi_.queuePotion,
                "Battle rules plugin could not initialize");
        portraitRoot_ = env::get("PHLOSION_BATTLE_PORTRAIT_DIR").value_or("");
        require(!portraitRoot_.empty(), "Battle rules need PHLOSION_BATTLE_PORTRAIT_DIR");
        battleFontAtlas_ = env::get("PHLOSION_BATTLE_FONT_PNG").value_or("");
        require(!battleFontAtlas_.empty() && fs::exists(battleFontAtlas_),
                "Battle rules need PHLOSION_BATTLE_FONT_PNG");
        portraitFrameAtlas_ = env::get("PHLOSION_BATTLE_PORTRAIT_FRAME_PNG").value_or("");
        require(!portraitFrameAtlas_.empty() && fs::is_regular_file(portraitFrameAtlas_),
                "Battle rules need PHLOSION_BATTLE_PORTRAIT_FRAME_PNG");
        statusDetailAtlas_ = env::get("PHLOSION_BATTLE_STATUS_DETAILS_PNG").value_or("");
        require(!statusDetailAtlas_.empty() && fs::is_regular_file(statusDetailAtlas_),
                "Battle rules need PHLOSION_BATTLE_STATUS_DETAILS_PNG");
        commandFrameAtlas_ = env::get("PHLOSION_BATTLE_COMMAND_FRAME_PNG").value_or("");
        require(!commandFrameAtlas_.empty() && fs::is_regular_file(commandFrameAtlas_),
                "Battle rules need PHLOSION_BATTLE_COMMAND_FRAME_PNG");
        commandFontAtlas_ = env::get("PHLOSION_BATTLE_COMMAND_FONT_PNG").value_or("");
        require(!commandFontAtlas_.empty() && fs::is_regular_file(commandFontAtlas_),
                "Battle rules need PHLOSION_BATTLE_COMMAND_FONT_PNG");
        moveFontAtlas_ = env::get("PHLOSION_BATTLE_MOVE_FONT_PNG").value_or("");
        require(!moveFontAtlas_.empty() && fs::is_regular_file(moveFontAtlas_),
                "Battle rules need PHLOSION_BATTLE_MOVE_FONT_PNG");
        messageFontAtlas_ = env::get("PHLOSION_BATTLE_MESSAGE_FONT_PNG").value_or("");
        require(!messageFontAtlas_.empty() && fs::is_regular_file(messageFontAtlas_),
                "Battle rules need PHLOSION_BATTLE_MESSAGE_FONT_PNG");
        moveTypeAtlas_ = env::get("PHLOSION_BATTLE_MOVE_TYPE_PNG").value_or("");
        require(!moveTypeAtlas_.empty() && fs::is_regular_file(moveTypeAtlas_),
                "Battle rules need PHLOSION_BATTLE_MOVE_TYPE_PNG");
        const auto initialRules = rulesState();
        for (const auto& member : initialRules.at("party")) {
            const auto path = fs::path(portraitRoot_) /
                member.at("portrait").get<std::string>();
            require(fs::is_regular_file(path), "Missing Colosseum battle portrait: " + path.string());
        }
        BattlePerformance moveTrace("load-moves");
        // Prewarm only moves participating in this encounter. Shared IDs cache
        // repeated users, including the opponent, without render-time loading.
        for (const auto& member : initialRules.at("party"))
            for (const auto& entry : member.at("moves"))
                if (const auto* move = battle::findMovePresentation(entry.at("id").get<std::string>())) {
                    require(vfxPlugin_.prewarmMove(move->id.data()),
                            "Could not prewarm move VFX: " + std::string(move->id));
                    for (int phase = 0; phase < 2; ++phase)
                        if (move->packages[phase]) loadMoveAudio(move->id.data(), phase);
                }
    }
    const bool skipArrival = env::get("PHLOSION_EXPLORATION_AUTOMATION").value_or("0") == "1" &&
        env::get("PHLOSION_BATTLE_SKIP_ARRIVAL").value_or("0") == "1";
    if (usesRules() && castEnabled_ && !skipArrival) {
        const auto library = env::get("PHLOSION_VFX_LIBRARY_ROOT");
        require(library.has_value(), "Battle opening requires VFXLibrary");
        BattlePerformance arrivalTrace("load-arrival");
        arrival_ = std::make_unique<BattleArrival>(
            fs::path(*castScene).parent_path() / "outskirt_battle_opening.json", *library);
        for (std::size_t i=0;i<2;++i) {
            const auto& model=*castModels_[i+4];
            const std::string node=i==0?"Bone_44":"Bone_20";
            const auto found=std::find(model.nodeNames.begin(),model.nodeNames.end(),node);
            require(found!=model.nodeNames.end(), "Missing trainer held-ball attachment: " + node);
            require(model.animations.size()>2, "Missing trainer throw clip");
            heldBallNodes_[i]=static_cast<int>(found-model.nodeNames.begin());
        }
    }
    if (env::get("PHLOSION_EXPLORATION_AUTOMATION").value_or("0") == "1") {
        cameraProbe_ = env::get("PHLOSION_BATTLE_CAMERA_PROBE").value_or("0") == "1";
        if (cameraProbe_) {
            const auto aspect = env::get("PHLOSION_BATTLE_CAMERA_PROBE_ASPECT").value_or("");
            require(aspect == "16x9" || aspect == "21x9",
                    "Battle camera probe needs a 16x9 or 21x9 aspect");
            cameraProbeAspectNumerator_ = aspect == "16x9" ? 16 : 21;
        }
        automationAction_ = env::get("PHLOSION_BATTLE_ACTION").value_or("");
        if (!automationAction_.empty()) {
            require(automationAction_ == "cancel" || automationAction_ == "skip",
                    "Invalid battle automation action");
            automationActionTick_ = std::stoi(env::get("PHLOSION_BATTLE_ACTION_TICK").value_or("-1"));
            require(automationActionTick_ > 0 && automationActionTick_ < 150,
                    "Invalid battle automation action tick");
        }
    }
}

BattlePreview::~BattlePreview() {
    cancel();
    release();
    if (rulesApi_.context) rulesApi_.destroy(rulesApi_.context);
    if (rulesLibrary_) {
#ifdef _WIN32
        FreeLibrary(static_cast<HMODULE>(rulesLibrary_));
#else
        SDL_UnloadObject(rulesLibrary_);
#endif
    }
    if (battlePokemonLibrary_) {
        if (battlePokemonApi_.context && battlePokemonApi_.destroy)
            battlePokemonApi_.destroy(battlePokemonApi_.context);
#ifdef _WIN32
        FreeLibrary(static_cast<HMODULE>(battlePokemonLibrary_));
#else
        SDL_UnloadObject(battlePokemonLibrary_);
#endif
    }
}

void BattlePreview::release() {
    prewarmed_=false;
    menus_.reset();
    if (scopes_ && scope_) {
        if (!scopes_->requestWorldResourceScopeRelease(scope_)) std::terminate();
        scope_ = 0;
        scopes_ = nullptr;
    }
}

void BattlePreview::dispatch(BattleCue cue) {
    if (cue == BattleCue::ImpactSound) {
        audio::AudioVoiceId voice = 0;
        audio::AudioPlayOptions options;
        options.bus = audio::AudioBus::Sfx;
        options.spatial = true;
        options.emitterPosition = castEnabled_ ? castActors_[3].position : slots[3].position;
        std::string error;
        require(mixer_.play(impactClip_, options, voice, &error), error);
    } else if (cue == BattleCue::ImpactEffect) {
        activeEffect_ = true;
        const auto target = castEnabled_ ? castActors_[3].position : slots[3].position;
        vfxPlugin_.spawnImpact(target.x, target.y + .9f, target.z);
    } else if (cue == BattleCue::EffectStop) {
        activeEffect_ = false;
        vfxPlugin_.stopAll();
    } else if (cue == BattleCue::Cleanup) {
        audioOutput_.stopAll();
        vfxPlugin_.stopAll();
        lastAudioPeak_ = 0.0f;
        camera_.reset();
        cameraRigActive_ = false;
        activeEffect_ = false;
        phase_ = "complete";
    }
}

BattleEnvironmentColor BattlePreview::moveEnvironmentColor(
    const nlohmann::json& rules, double remainder) const {
    if (!moveEnvironmentEnabled_ || !usesRules() || cancelled_ || arriving() || departing() ||
        rules.value("screen", "") != "resolving") return {};
    const auto& action = rules.at("current_action");
    if (!action.is_object()) return {};
    const auto* move = battle::findMovePresentation(action.value("vfx_cue", ""));
    const auto phase = battle::moveEnvironmentPhase(move,
        rules.at("action_delay").get<int>() + remainder * 60.0,
        rules.value("last_move_succeeded", false), moveEnvironmentEnabled_);
    if (!phase) return {};
    return vfxPlugin_.sampleMoveEnvironment(move->id.data(), phase->phase, phase->timeMs, true);
}

void BattlePreview::loadMoveAudio(const char* id, int phase) {
    require(phase == 0 || phase == 1, "Invalid move audio phase");
    const auto* move = battle::findMovePresentation(id);
    require(move && move->packages[phase], "Missing move audio package");
    auto& loaded = moveAudioLoaded_[id];
    auto& audio = moveAudio_[id];
    if (!loaded[static_cast<std::size_t>(phase)]) {
        const auto root = env::get("PHLOSION_VFX_LIBRARY_ROOT");
        require(root && !root->empty(), "Move audio needs PHLOSION_VFX_LIBRARY_ROOT");
        audio[static_cast<std::size_t>(phase)] = vfx::portable::loadAudio(
            fs::path(*root) / "effects/colosseum" /
            id / move->packages[phase]);
        loaded[static_cast<std::size_t>(phase)] = true;
    }
}

void BattlePreview::startMoveAudio(const char* id, int phase, const glm::vec3& position) {
    if (audioOutputRequested_ && !audioOutput_.deviceReady()) {
        std::string error;
        if (!audioOutput_.start(&error))
            std::cerr << "[BattlePreview] Move audio device unavailable: " << error << '\n';
    }
    loadMoveAudio(id, phase);
    const auto& audio = moveAudio_.at(id);
    for (const auto& cue : audio[static_cast<std::size_t>(phase)])
        scheduledMoveAudio_.push_back({(cue.startMs * 60 + 999) / 1000 + 1,
            cue.clip, position});
}

void BattlePreview::tickMoveAudio() {
    for (auto& cue : scheduledMoveAudio_) {
        if (cue.ticks > 0) --cue.ticks;
        if (cue.ticks != 0) continue;
        audio::AudioPlayOptions options;
        options.bus = audio::AudioBus::Sfx;
        options.spatial = cue.clip->channels() == 1u;
        options.emitterPosition = cue.position;
        audio::AudioVoiceId voice = 0;
        std::string error;
        require(mixer_.play(cue.clip, options, voice, &error), error);
        cue.ticks = -1;
    }
    std::erase_if(scheduledMoveAudio_,
        [](const ScheduledMoveAudio& cue) { return cue.ticks < 0; });
}

void BattlePreview::setFieldState(const nlohmann::json& state) {
    if (!usesRules()) return;
    require(rulesTick_ == 0, "Field state must be applied before battle playback");
    const auto before = rulesState();
    const auto encoded = state.dump();
    rulesApi_.setPlayerState(rulesApi_.context, encoded.c_str());
    const char* error = rulesApi_.lastError(rulesApi_.context);
    require(!error || !*error, error ? error : "Field state failed");
    if (castEnabled_ && before["party"][0]["name"] != state["party"][0]["name"]) {
        std::swap(castActors_[0], castActors_[1]);
        // Slot transforms belong to the field; model and camera anatomy follow the Pokemon.
        std::swap(castActors_[0].position, castActors_[1].position);
        std::swap(castActors_[0].yawRadians, castActors_[1].yawRadians);
        std::swap(castActors_[0].slot, castActors_[1].slot);
        std::swap(castModels_[0], castModels_[1]);
        std::swap(castPoses_[0], castPoses_[1]);
        std::swap(castIdleClips_[0], castIdleClips_[1]);
    }
}

void BattlePreview::reset() {
    arrivalTick_ = -1;
    recallStart_ = recallTick_ = -1; cancelled_ = false;
    if (arrival_) arrival_->reset();
    menus_.reset();
    if (usesRules()) { rulesApi_.reset(rulesApi_.context); rulesTick_ = 0; }
    damageReactions_ = {};
    healingDisplay_ = {};
    cameraGroupFollow_.reset();
    cameraGroupTurn_ = cameraGroupAction_ = -1;
    sequence_.reset();
    audioOutput_.stopAll();
    scheduledMoveAudio_.clear();
    vfxPlugin_.stopAll();
    mixer_.reset();
    camera_.reset();
    cameraRigActive_ = false;
    freeCamera_.reset();
    navigationKeys_.fill(false);
    pendingLook_ = {};
    pendingDolly_ = 0.0f;
    navigationSeconds_ = 0.0f;
    rightMouseDown_ = false;
    cameraProbeApplied_ = false;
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
    cameraPresentationRemainderSeconds_ = 0.0;
    // Fixed local stream exercises all four source idle modes during the
    // long selection replay; the retail stream depends on earlier gameplay.
    cameraRandom_ = 64u;
    moveCameraRandom_.reset(cameraRandom_);
    moveCameraCache_ = {};
    activeEffect_ = false;
    lastAudioPeak_ = 0.0f;
    phase_ = "wide";
}

void BattlePreview::setNavigationEnabled(bool enabled) {
    enabled = enabled && !arriving() && !departing();
    navigationEnabled_ = enabled;
    if (!enabled) {
        navigationKeys_.fill(false);
        rightMouseDown_ = false;
        pendingLook_ = {};
        pendingDolly_ = 0.0f;
        navigationSeconds_ = 0.0f;
    }
}

void BattlePreview::navigationEvent(const SDL_Event& event, Uint32 windowId,
                                    bool pointerInside) {
    if (!navigationEnabled_ || menus_.visible()) return;
    if ((event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) &&
        event.key.windowID == windowId) {
        const bool down = event.type == SDL_KEYDOWN;
        switch (event.key.keysym.sym) {
        case SDLK_w: navigationKeys_[Forward] = down; break;
        case SDLK_s: navigationKeys_[Backward] = down; break;
        case SDLK_a: navigationKeys_[Left] = down; break;
        case SDLK_d: navigationKeys_[Right] = down; break;
        case SDLK_q: navigationKeys_[Down] = down; break;
        case SDLK_e: navigationKeys_[Up] = down; break;
        case SDLK_LSHIFT:
        case SDLK_RSHIFT: navigationKeys_[Fast] = down; break;
        default: break;
        }
    } else if ((event.type == SDL_MOUSEBUTTONDOWN ||
                event.type == SDL_MOUSEBUTTONUP) &&
               event.button.windowID == windowId &&
               event.button.button == SDL_BUTTON_RIGHT) {
        rightMouseDown_ = event.type == SDL_MOUSEBUTTONDOWN && pointerInside;
    } else if (event.type == SDL_MOUSEMOTION &&
               event.motion.windowID == windowId && rightMouseDown_ &&
               pointerInside) {
        pendingLook_ += glm::vec2(event.motion.xrel, -event.motion.yrel) * .006f;
        pendingLook_ = glm::clamp(pendingLook_, glm::vec2(-.4f), glm::vec2(.4f));
    } else if (event.type == SDL_MOUSEWHEEL &&
               event.wheel.windowID == windowId && pointerInside) {
        pendingDolly_ = glm::clamp(pendingDolly_ +
            static_cast<float>(event.wheel.y), -8.0f, 8.0f);
    }
}

void BattlePreview::navigationFrame(float deltaSeconds) {
    if (navigationEnabled_)
        navigationSeconds_ = glm::clamp(deltaSeconds, 0.0f, 0.05f);
}

void BattlePreview::cancel() {
    cancelled_ = true;
    if (arrival_) arrivalTick_ = arrival_->duration();
    menus_.reset();
    if (usesRules()) {
        healingDisplay_ = {};
        cameraGroupFollow_.reset();
        rulesApi_.abort(rulesApi_.context);
        vfxPlugin_.stopAll();
        audioOutput_.stopAll();
        scheduledMoveAudio_.clear();
        mixer_.reset();
        lastAudioPeak_ = 0.0f;
        return;
    }
    for (const auto cue : sequence_.cancel()) dispatch(cue);
}

void BattlePreview::requestExit() {
    if (!arrival_ || arriving()) { cancel(); return; }
    menus_.reset();
    rulesApi_.abort(rulesApi_.context);
    vfxPlugin_.stopAll();
    audioOutput_.stopAll(); scheduledMoveAudio_.clear(); mixer_.reset();
}

void BattlePreview::skip() {
    if (usesRules()) { menuConfirm(); return; }
    for (const auto cue : sequence_.skip()) dispatch(cue);
}

void BattlePreview::menuNavigate(int delta) {
    if (arriving() || departing()) return;
    if (usesRules() && !menus_.visible()) rulesApi_.navigate(rulesApi_.context, delta);
}
void BattlePreview::menuConfirm() {
    if (arriving() || departing()) return;
    if (usesRules() && !menus_.visible()) { rulesApi_.confirm(rulesApi_.context); openBattleMenu(); }
}
void BattlePreview::menuBack() {
    if (arriving() || departing()) return;
    if (usesRules() && !menus_.visible() && !rulesApi_.back(rulesApi_.context)) requestExit();
}
void BattlePreview::menuSelect(int index) {
    if (arriving() || departing()) return;
    if (usesRules() && !menus_.visible()) { rulesApi_.select(rulesApi_.context, index); openBattleMenu(); }
}
void BattlePreview::menuClick(int x, int y, int width, int height) {
    if (arriving() || departing()) return;
    if (!usesRules() || menus_.visible() || width <= 0 || height <= 0) return;
    const int option = battleRulesOptionAt(rulesState(), x, y, width, height);
    if (option >= 0) menuSelect(option);
}
void BattlePreview::openBattleMenu() {
    menus_.open(rulesState());
    if (menus_.visible()) {
        navigationKeys_.fill(false); rightMouseDown_ = false;
        pendingLook_ = {}; pendingDolly_ = navigationSeconds_ = 0;
    }
}
nlohmann::json BattlePreview::rulesState() const {
    if (!usesRules()) return nullptr;
    const char* value = rulesApi_.stateJson(rulesApi_.context);
    require(value != nullptr, std::string("Battle rules state failed: ") +
            rulesApi_.lastError(rulesApi_.context));
    return nlohmann::json::parse(value);
}

camera::BattleCameraPose BattlePreview::confusionCameraPose(double delay, float aspect,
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

std::optional<glm::vec3> BattlePreview::sampleAnimatedPart(
    int index, const nlohmann::json& rules, int tick,
    double extraSeconds) const {
    if (!castEnabled_ || index < 0 || index >= static_cast<int>(castActors_.size()))
        return std::nullopt;
    const auto& actor = castActors_[index];
    if (!actor.nativeObject.empty()) {
        render::ModelNodePoseRequest request;
        request.groundPlaneEnabled = true;
        request.groundClearance = 0.0025f;
        request.assetId = actor.slot.c_str();
        request.phloPath = actor.nativeObject.c_str();
        const auto motion = castMotion(index, rules, tick, extraSeconds);
        request.animation = motion.animation->c_str();
        request.nodeName = actor.cameraTargetNodeName.c_str();
        request.animationTime = motion.time;
        request.looping = motion.animation == &actor.idleAnimation;
        std::copy_n(glm::value_ptr(actor.position), 3, request.position);
        request.yawRadians = actor.yawRadians;
        request.scale = actor.scale;
        render::ModelNodePoseResult result;
        require(battlePokemonApi_.sampleNodePose(
            battlePokemonApi_.context, &request, &result),
            std::string("Native camera target pose failed: ") +
                battlePokemonApi_.lastError(battlePokemonApi_.context));
        return glm::vec3{result.worldPosition[0], result.worldPosition[1],
                         result.worldPosition[2]};
    }
    if (actor.cameraTargetNode < 0) {
        if (actor.cameraTargetOffsetAuthored)
            return actor.position + actor.cameraTargetOffset;
        return std::nullopt;
    }
    const auto& model = castModels_[index];
    const auto motion = castMotion(index, rules, tick, extraSeconds);
    const int clip = motion.clip >= 0 ? motion.clip : castIdleClips_[index];
    const float sampleTime = motion.clip >= 0 ? motion.time :
        std::fmod(static_cast<float>(tick * battleFixedDelta + extraSeconds) +
                  index * .17f, model->animations[clip].durationSec);
    std::string error;
    GltfScenePose pose;
    require(sampleGltfScenePose(model, sampleTime, clip, pose, &error), error);
    const bool confusionDamagePose = actor.confusionDamageCameraRootNode >= 0 &&
        motion.animation == &actor.damageAnimation &&
        index < static_cast<int>(damageReactions_.size()) &&
        damageReactions_[index].unscaledRootTravel;
    const auto rootTravel = confusionDamagePose ?
        glm::vec3(pose.global[actor.confusionDamageCameraRootNode][3]) -
            actor.confusionDamageRootRest : glm::vec3(0.0f);
    const auto modelOffset = actor.modelOffset -
        rootTravel * (1.0f - 1.0f / actor.scale);
    const glm::mat4 placement = glm::translate(glm::mat4(1.0f), actor.position) *
        glm::rotate(glm::mat4(1.0f), actor.yawRadians,
                    glm::vec3(0.0f, 1.0f, 0.0f)) *
        glm::scale(glm::mat4(1.0f), glm::vec3(actor.scale)) *
        glm::translate(glm::mat4(1.0f), modelOffset);
    return glm::vec3(placement *
        glm::vec4(glm::vec3(pose.global[actor.cameraTargetNode][3]), 1.0f));
}

const BattlePreview::MoveCameraPhase* BattlePreview::moveCameraPhase(
    const nlohmann::json& rules, int phase) const {
    if (phase < 0 || phase > 1 || rules.at("screen") != "resolving" ||
        !rules.at("current_action").is_object()) return nullptr;
    const auto& action = rules.at("current_action");
    const std::string cue = action.value("vfx_cue", std::string{});
    const auto profile = moveCameraSequences_.find(cue);
    if (profile == moveCameraSequences_.end() ||
        static_cast<std::size_t>(phase) >= profile->second.size()) return nullptr;
    if (moveCameraCache_.turn != rules.at("turn").get<int>() ||
        moveCameraCache_.actionIndex != rules.at("action_index").get<int>() ||
        moveCameraCache_.cue != cue ||
        (profile->second[phase].requiresHit && rules.at("action_delay").get<int>() >=
            battle::findMovePresentation(cue)->damageTick && !rules.value("last_move_hit", false))) return nullptr;
    const auto& cached = moveCameraCache_.phases[phase];
    return cached ? &*cached : nullptr;
}

void BattlePreview::advanceMoveCamera(const nlohmann::json& rules, int tick) {
    if (!castEnabled_ || rules.at("screen") != "resolving" ||
        !rules.at("current_action").is_object()) return;
    const auto& action = rules.at("current_action");
    if (action.value("kind", "") != "move") return;
    const std::string cueName = action.value("vfx_cue", std::string{});
    const auto found = moveCameraSequences_.find(cueName);
    if (found == moveCameraSequences_.end()) return;
    const int turn = rules.at("turn").get<int>();
    const int actionIndex = rules.at("action_index").get<int>();
    if (moveCameraCache_.turn != turn ||
        moveCameraCache_.actionIndex != actionIndex ||
        moveCameraCache_.cue != cueName) {
        moveCameraCache_ = {};
        moveCameraCache_.turn = turn;
        moveCameraCache_.actionIndex = actionIndex;
        moveCameraCache_.cue = cueName;
    }
    const int delay = rules.at("action_delay").get<int>();
    const auto& cues = found->second;
    const auto& presentation = *battle::findMovePresentation(cueName);
    const int cut = cues.size() == 2 ? attackCameraCut(
        action.at("actor").get<int>(), presentation, cues[1].startTick) : cues[0].startTick;
    const int phase = cues.size() == 2 && delay >= cut ? 1 : 0;
    const auto& cue = cues[phase];
    if (delay < (phase == 1 ? cut : cue.startTick) ||
        (cue.requiresHit && delay >= presentation.damageTick && !rules.value("last_move_hit", false)) ||
        (cue.simultaneousGroup && action.at("targets").size() > 1)) return;
    auto& cached = moveCameraCache_.phases[phase];
    if (!cached) {
        const int subject = action.at(cue.recipient ? "target" : "actor").get<int>();
        require(subject >= 0 && subject < 4,
                "Invalid procedural move-camera subject");
        const auto& actor = castActors_[subject];
        BattleWazaNativeCameraInput input;
        input.sequenceFlags = cue.flags;
        input.modelId = actor.cameraModelId;
        input.ownerSignedByte76 = subject < 2 ? -1 : 1;
        input.modelPositionZ = actor.position.z * 10.0f;
        input.trainerPokemonCount = 2;
        input.classifier = actor.cameraClassifier;
        input.modelYaw = actor.yawRadians;
        input.boundMinY = actor.cameraBoundMinY;
        input.boundMaxY = actor.cameraBoundMaxY;
        input.boundExtent = actor.cameraBoundExtent;
        input.cameraTemplate = actor.cameraTemplates.at(cue.templateIndex);
        input.origin = actor.position;
        moveCameraRandom_.state = cameraRandom_;
        moveCameraRandom_.previousMotion = cameraPreviousMotion_;
        MoveCameraPhase phaseState;
        // An early clip cutoff shows the recipient's opening pose sooner.
        // Keep the native shot/follow clock on its authored impact boundary.
        phaseState.startRulesTick = tick + std::max(0, cue.startTick-delay);
        phaseState.startDelay = std::max(delay, cue.startTick);
        phaseState.subject = subject;
        phaseState.templateIndex = cue.templateIndex;
        phaseState.shot = makeBattleWazaNativeCameraShot(
            input, moveCameraRandom_);
        cameraRandom_ = moveCameraRandom_.state;
        cameraPreviousMotion_ = moveCameraRandom_.previousMotion;
        const auto focus = sampleAnimatedPart(subject, rules, tick).value_or(
            actor.position + glm::vec3(0.0f, actor.focusHeight, 0.0f));
        phaseState.follow.reset(focus - actor.position);
        cached = std::move(phaseState);
    } else if (tick == cached->startRulesTick) {
        const auto& actor = castActors_[cached->subject];
        const auto focus = sampleAnimatedPart(cached->subject, rules, tick).value_or(
            actor.position + glm::vec3(0.0f, actor.focusHeight, 0.0f));
        cached->follow.reset(focus - actor.position);
    } else if (tick > cached->startRulesTick) {
        cached->follow.advance(1.0 / 60.0);
        if ((tick - cached->startRulesTick) % 2 == 0) {
            const auto& actor = castActors_[cached->subject];
            const auto focus = sampleAnimatedPart(
                cached->subject, rules, tick).value_or(
                    actor.position + glm::vec3(0.0f, actor.focusHeight, 0.0f));
            cached->follow.retarget(focus - actor.position);
        }
    }
}

void BattlePreview::frameCamera(int tick, float aspect, double extraSeconds) {
    std::string error;
    cameraGroupSubjects_.clear();
    auto all = targets();
    if (castEnabled_) {
        for (std::size_t index = 0; index < castActors_.size(); ++index)
            all[index] = {castActors_[index].position +
                          glm::vec3(0.0f, castActors_[index].focusHeight, 0.0f),
                          castActors_[index].focusHeight};
    }
    const std::array<camera::BattleCameraTarget, 2> first{all[0], all[2]};
    const std::array<camera::BattleCameraTarget, 2> second{all[1], all[3]};
    const std::span<const camera::BattleCameraTarget> wide(all.data(), castEnabled_ ? 6u : 4u);
    auto wideShot = shot(.10f, castEnabled_ ? .25f : .38f, 48.0f);
    if (castEnabled_) wideShot.focusOffset.y = -.4f;
    if (usesRules()) {
        const auto rules = rulesState();
        const std::string screen = rules.at("screen").get<std::string>();
        if (screen != "result") {
            auto commandTargets = all;
            for (std::size_t index = 0; index < commandTargets.size(); ++index)
                commandTargets[index].radius = index >= 4 ? .55f : .3f;
            auto subjectTargets = [&](int index) {
                return std::span<const camera::BattleCameraTarget>(&commandTargets[index], 1);
            };
            auto animatedPart = [&](int index) {
                const auto& actor = castActors_[index];
                if (!actor.nativeObject.empty()) {
                    if (actor.cameraTargetOffsetAuthored)
                        return std::optional<glm::vec3>{
                            actor.position + actor.cameraTargetOffset};
                    return std::optional<glm::vec3>{};
                }
                return sampleAnimatedPart(index, rules, tick, extraSeconds);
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
            if (screen == "resolving" && rules["current_action"].is_object()) {
                const auto& action = rules["current_action"];
                const int actor = std::clamp(action.at("actor").get<int>(), 0, 3);
                const int requestedTarget = action.at("target").get<int>();
                const int target = requestedTarget >= 0 && requestedTarget < 4 ? requestedTarget : actor;
                const int delay = rules.at("action_delay").get<int>();
                const bool move = action.value("kind", "") == "move";
                const auto* presentation = battle::findMovePresentation(action.value("vfx_cue", ""));
                const bool bite = action.value("vfx_cue", "") == "bite";
                const bool confusion = action.value("vfx_cue", "") == "confusion";
                const auto foundCamera = moveCameraSequences_.find(
                    action.value("vfx_cue", std::string{}));
                if (move && presentation && castEnabled_ && foundCamera != moveCameraSequences_.end()) {
                    const auto& cues = foundCamera->second;
                    const int cut = cues.size() == 2 ? attackCameraCut(
                        actor, *presentation, cues[1].startTick) : cues[0].startTick;
                    const int phaseIndex = cues.size() == 2 && delay >= cut ? 1 : 0;
                    const auto& cue = cues[phaseIndex];
                    const bool impact = cue.recipient;
                    if (delay >= (phaseIndex == 1 ? cut : cue.startTick) &&
                        (!cue.requiresHit || delay < presentation->damageTick || rules.value("last_move_hit", false)) &&
                        !(cue.simultaneousGroup && action.at("targets").size() > 1)) {
                        const int subject = impact ? target : actor;
                        const auto& subjectActor = castActors_[subject];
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
                                (delay - active->startDelay) * battleFixedDelta +
                                extraSeconds);
                            cameraPose_ = sampleBattleWazaNativeCameraShot(
                                active->shot, age + moveCameraCallbackSeconds,
                                std::max(0.0, age - moveCameraCallbackSeconds),
                                focus, aspect);
                            if (impact && rules["party"][target]["hp"].get<int>() == 0 &&
                                bite && delay > cue.startTick + 50) {
                                const float progress = std::clamp(
                                    static_cast<float>((delay - cue.startTick - 50) /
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
                if (bite && actor == 0 && target == 2 && castEnabled_ &&
                    delay < battle::bite::attackerCameraTick) {
                    cameraSubject_ = actor;
                    phase_ = "attack";
                    cameraRigActive_ = false;
                    cameraIdleTimer_.reset();
                    cameraPose_ = biteAnnouncementPose(
                        delay + extraSeconds * 60.0, aspect);
                    return;
                }
                if (confusion && actor == 1 && target == 2 && castEnabled_ &&
                    !confusionCameraSamples_.empty() &&
                    delay < moveCameraSequences_.at("confusion")[0].startTick) {
                    cameraSubject_ = actor;
                    phase_ = "attack";
                    cameraRigActive_ = false;
                    cameraIdleTimer_.reset();
                    cameraPose_ = confusionCameraPose(
                        delay + extraSeconds * 60.0, aspect);
                    return;
                }
                const bool impact = move && delay >=
                    (presentation ? attackCameraCut(actor, *presentation, presentation->cameraCutTick()) : 24);
                const bool targetEffect = move && delay >=
                    (presentation ? presentation->attackTick : 12);
                int subject = presentation ? (impact ? target : actor) :
                    (targetEffect ? target : actor);
                const std::string phase = impact ? "impact" :
                                          targetEffect ? "effect" : "attack";
                auto activeTargets = subjectTargets(subject);
                const bool group = presentation && impact &&
                    (presentation->behavior == battle::MoveBehavior::Spread ||
                     presentation->behavior == battle::MoveBehavior::SideBarrier) &&
                    action.at("targets").size() > 1;
                if (group) {
                    float radius = 1.0f;
                    for (const auto& recipient : action.at("targets")) {
                        const int slot = recipient.get<int>();
                        cameraGroupSubjects_.push_back(slot);
                        if (castEnabled_) radius = std::max(radius,
                            std::max(castActors_[slot].focusHeight * 1.25f, castActors_[slot].cameraSourceSpan));
                    }
                    require(cameraGroupSubjects_.size() == 2, "Paired camera requires two recipients");
                    for (std::size_t i = 0; i < cameraGroupSubjects_.size(); ++i) {
                        const int slot = cameraGroupSubjects_[i];
                        cameraGroupTargets_[i] = {sampleAnimatedPart(slot, rules, tick, extraSeconds)
                            .value_or(all[slot].position), radius};
                    }
                    // Equal sphere radii make the fitted focus the arithmetic
                    // mean of the two posed centers, regardless of actor size.
                    cameraGroupMean_ = (cameraGroupTargets_[0].position + cameraGroupTargets_[1].position) * .5f;
                    cameraGroupFocus_ = cameraGroupMean_;
                    if (presentation->behavior == battle::MoveBehavior::Spread) {
                        const int turn = rules.at("turn").get<int>();
                        const int actionIndex = rules.at("action_index").get<int>();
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
                    (presentation && phase_ != phase) ||
                    (phase_ != "attack" &&
                    phase_ != "effect" && phase_ != "impact")) {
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
                    if (presentation && !bite && !confusion) {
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
                cameraPose_ = colosseumFloorPose(
                    cameraFloorSeconds_ + extraSeconds, aspect,
                    glm::vec3(center.x, 0.0f, center.z));
                phase_ = "floor";
            }
            if (screen == "command" || screen == "move" || screen == "target" ||
                screen == "item" || screen == "pokemon" || screen == "inspect") {
                if (phase_ == "floor") cameraIdleTimer_.advance(elapsedSeconds);
                while (cameraIdleTimer_.consumeInterval()) {
                    if (battleIdleRandom(cameraRandom_) > .5f) continue;
                    constexpr std::array<int, 6> order{4, 0, 1, 5, 2, 3};
                    std::array<int, 6> candidates{};
                    int count = 0;
                    for (int index : order)
                        if (index < 4 ? rules["party"][index]["hp"].get<int>() > 0 : castEnabled_)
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
                    const glm::vec3 root = castEnabled_ ? castActors_[cameraSubject_].position
                                                        : slots[cameraSubject_ % 4].position;
                    const float yaw = castEnabled_ ? castActors_[cameraSubject_].yawRadians
                                                   : (reverse ? 1.57079637f : -1.57079637f);
                    const float focusHeight = castEnabled_
                        ? castActors_[cameraSubject_].focusHeight : .9f;
                    const float sourceHeightMax = castEnabled_
                        ? castActors_[cameraSubject_].cameraSourceHeightMax : .9f;
                    const float subjectSpan = castEnabled_
                        ? castActors_[cameraSubject_].cameraSourceSpan : focusHeight * 1.4f;
                    cameraIdleShot_ = makeBattleIdleShot(root, yaw, focusHeight,
                        sourceHeightMax, subjectSpan, trainer,
                        castEnabled_ && castActors_[cameraSubject_].cameraSourceFovKeys,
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
    for (int current = 1; current <= (usesRules() ? 0 : tick); ++current) {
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

BattlePreview::CastAttack BattlePreview::castAttack(
    std::size_t index, const battle::MovePresentation& cue) const {
    const auto& actor = castActors_[index];
    const bool physical = cue.motion == battle::AttackMotion::Physical;
    const float duration = physical ? actor.physicalDuration : actor.specialDuration;
    CastAttack result{physical ? &actor.physicalAnimation : &actor.specialAnimation,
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

int BattlePreview::attackCameraCut(std::size_t index, const battle::MovePresentation& cue, int requested) const {
    if (!castEnabled_) return requested;
    const auto attack = castAttack(index, cue);
    const auto& limits = castActors_[index].attackCameraEndSeconds;
    if (const auto found = limits.find(*attack.animation); found != limits.end())
        return std::min(requested, attack.startTick + static_cast<int>(
            std::floor(found->second / attack.playbackRate * 60.0f + 1e-4f)));
    return requested;
}

BattlePreview::CastMotion BattlePreview::castMotion(
    std::size_t index, const nlohmann::json& rules, int tick,
    double extraSeconds) const {
    const auto& actor = castActors_[index];
    CastMotion motion{&actor.idleAnimation, castIdleClips_[index],
                      static_cast<float>(tick * battleFixedDelta + extraSeconds) +
                          static_cast<float>(index) * .17f};
    if (arrival_ && !arriving() && index < 4)
        motion.time=arrival_->idleSeconds(index,arrival_->duration()+tick+extraSeconds*60.0);
    if (!usesRules() || index >= damageReactions_.size()) return motion;

    const auto& action = rules.at("current_action");
    if (action.is_object() && action.value("actor", -1) == static_cast<int>(index)) {
        if (const auto* cue = battle::findMovePresentation(action.value("vfx_cue", ""))) {
            const int delay = rules.at("action_delay").get<int>();
            const auto attack = castAttack(index, *cue);
            const float age = static_cast<float>(
                ((delay - attack.startTick) * battleFixedDelta + extraSeconds) * attack.playbackRate);
            if (delay >= attack.startTick && delay < attack.endTick && age < attack.duration)
                return {attack.animation, attack.clip, age};
        }
    }
    const auto& reaction = damageReactions_[index];
    const int start = reaction.startTick;
    const float age = static_cast<float>(
        (rulesTick_ - start) * battleFixedDelta + extraSeconds);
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

BattlePreview::CastMotion BattlePreview::presentedMotion(std::size_t index,
    const nlohmann::json& rules,int hostTick,double extraSeconds) const {
    const int tick=arrival_ ? std::max(0,hostTick-arrival_->duration()) : hostTick;
    auto motion=castMotion(index,rules,tick,extraSeconds);
    // Trainer idles follow the presentation through the opening and handoff;
    // the rules clock remains stopped until all four Pokemon have arrived.
    if (arrival_ && index >= 4)
        motion.time=static_cast<float>(hostTick*battleFixedDelta+extraSeconds)+
            static_cast<float>(index)*.17f;
    if (!arriving()) return motion;
    const double time=hostTick+extraSeconds*60.0;
    if(index<4) motion.time=arrival_->idleSeconds(index,time);
    else {
        const double age=time-arrival_->throwTick(index);
        if(age>=0 && age<70) {
            motion.clip=2;
            motion.time=static_cast<float>(std::min(age/60.0,
                double(castModels_[index]->animations[2].durationSec)));
        }
    }
    return motion;
}

void BattlePreview::draw(IRenderBackend& renderer, int tick, int width, int height,
                         bool cameraProbeAllowed,
                         double presentationRemainderSeconds) {
    if (tick < 0 || width <= 0 || height <= 0 ||
        !std::isfinite(presentationRemainderSeconds) ||
        presentationRemainderSeconds < 0.0 ||
        presentationRemainderSeconds > battleFixedDelta)
        throw std::runtime_error("Invalid battle preview frame");
    BattlePerformance drawTrace("draw-battle", tick);
    const int hostTick = tick;
    if (arrival_) {
        std::string issue;
        while (arrivalTick_ < std::min(hostTick, arrival_->duration()-1)) {
            ++arrivalTick_;
            arrival_->audioAt(arrivalTick_, mixer_);
            if (!audioOutput_.pump(800u, &issue) && !issue.starts_with("SDL audio queue failed:"))
                throw std::runtime_error(issue);
        }
        lastAudioPeak_ = audioOutput_.lastPeak();
        if (hostTick >= arrival_->duration() && arriving()) {
            arrivalTick_ = arrival_->duration();
            menus_.reset();
        }
        tick = std::max(0,hostTick-arrival_->duration());
    }
    cameraPresentationRemainderSeconds_ = presentationRemainderSeconds;
    ensureScope(renderer);
    if (!usesRules() && sequence_.state().active)
        frameCamera(tick, static_cast<float>(width) / height);
    if (cameraProbe_ && cameraProbeAllowed && !cameraProbeApplied_ &&
        tick >= 5 && width * 9 == height * cameraProbeAspectNumerator_) {
        BattleFreeCameraInput probe;
        probe.look = {.12f, -.03f};
        probe.dolly = .7f;
        freeCamera_.step(cameraPose_, probe, 0.0f);
        cameraProbeApplied_ = true;
    }
    BattleFreeCameraInput navigation;
    if (navigationEnabled_) {
        navigation.move = {static_cast<float>(navigationKeys_[Right]) -
                               static_cast<float>(navigationKeys_[Left]),
                           static_cast<float>(navigationKeys_[Up]) -
                               static_cast<float>(navigationKeys_[Down]),
                           static_cast<float>(navigationKeys_[Forward]) -
                               static_cast<float>(navigationKeys_[Backward])};
        navigation.look = pendingLook_;
        navigation.dolly = pendingDolly_;
        navigation.fast = navigationKeys_[Fast];
    }
    freeCamera_.step(cameraPose_, navigation, navigationSeconds_);
    pendingLook_ = {};
    pendingDolly_ = 0.0f;
    navigationSeconds_ = 0.0f;
    if (freeCamera_.active())
        cameraPose_ = freeCamera_.pose(static_cast<float>(width) / height);
    std::string error;
    require(mixer_.setListener(cameraPose_.position, cameraPose_.right, &error), error);
    while (usesRules() && !arriving() && !departing() && rulesTick_ < tick) {
        const auto intent = menus_.tick();
        using Command = BattleMenus::Command;
        switch (intent.command) {
        case Command::Navigate: menuNavigate(intent.value); break;
        case Command::Confirm: menuConfirm(); break;
        case Command::Back: menuBack(); break;
        case Command::Click: menuClick(intent.x, intent.y, width, height); break;
        case Command::Closed:
            if (intent.value >= 0) rulesApi_.queuePotion(rulesApi_.context, intent.value);
            else rulesApi_.back(rulesApi_.context);
            break;
        default: break;
        }
        if (departing()) break;
        const char* menuIssue = rulesApi_.lastError(rulesApi_.context);
        require(!menuIssue || !*menuIssue, std::string("Battle menu failed: ") + (menuIssue ? menuIssue : ""));
        const auto before = rulesState();
        rulesApi_.step(rulesApi_.context);
        ++rulesTick_;
        const char* issue = rulesApi_.lastError(rulesApi_.context);
        require(!issue || !*issue, std::string("Battle rules failed: ") + issue);
        const auto actionFrame = rulesState();
        const auto& action = actionFrame.at("current_action");
        // A short move can execute and hand off in the same rules step.
        // Attribute HP changes to the action that ran, not its successor.
        const auto& executedAction = before.at("current_action");
        const auto* reactionPresentation = executedAction.is_object() ?
            battle::findMovePresentation(executedAction.value("vfx_cue", "")) : nullptr;
        const auto* presentation = action.is_object() ?
            battle::findMovePresentation(action.value("vfx_cue", "")) : nullptr;
        for (std::size_t index = 0; index < healingDisplay_.size(); ++index) {
            const int oldHp = before["party"][index]["hp"].get<int>();
            const int newHp = actionFrame["party"][index]["hp"].get<int>();
            if (newHp > oldHp && reactionPresentation &&
                reactionPresentation->behavior == battle::MoveBehavior::Heal)
                healingDisplay_[index].begin(oldHp, newHp, rulesTick_ / 60.0);
            else if (newHp != oldHp) healingDisplay_[index] = {};
        }
        const bool biteAction = action.is_object() &&
            action.value("vfx_cue", "") == "bite";
        const bool confusionAction = action.is_object() &&
            action.value("vfx_cue", "") == "confusion";
        for (std::size_t index = 0; index < damageReactions_.size(); ++index)
            if (actionFrame["party"][index]["hp"].get<int>() <
                before["party"][index]["hp"].get<int>()) {
                const bool moveTarget = reactionPresentation &&
                    std::find(executedAction.at("targets").begin(),
                              executedAction.at("targets").end(), index) !=
                              executedAction.at("targets").end();
                const int recoilDelay = moveTarget ?
                    reactionPresentation->recoilTick - reactionPresentation->damageTick : 0;
                const bool fainted = actionFrame["party"][index]["hp"].get<int>() == 0;
                auto& reaction = damageReactions_[index];
                reaction = {rulesTick_ + recoilDelay,
                    moveTarget && !fainted ? reactionPresentation->recoilRate : 1.0f,
                    moveTarget && reactionPresentation->unscaledRecoilRoot};
                if (castEnabled_ && moveTarget &&
                    before.at("turn") == actionFrame.at("turn") &&
                    before.at("action_index") == actionFrame.at("action_index")) {
                    const auto& actor = castActors_[index];
                    const double duration = fainted ? actor.faintDuration : actor.damageDuration;
                    const double endTick = actionFrame.at("action_delay").get<int>() + recoilDelay +
                        std::ceil(duration / reaction.playbackRate / battleFixedDelta) + 1;
                    require(std::isfinite(endTick) && endTick <= 36000,
                            "Invalid battle reaction duration");
                    rulesApi_.deferActionCompletion(rulesApi_.context, static_cast<int>(endTick));
                    const char* holdError = rulesApi_.lastError(rulesApi_.context);
                    require(!holdError || !*holdError, std::string("Battle reaction timing failed: ") +
                            (holdError ? holdError : ""));
                }
            }
        advanceMoveCamera(actionFrame, rulesTick_);
        frameCamera(rulesTick_, static_cast<float>(width) / height);
        if (presentation) {
            const int delay = actionFrame.at("action_delay").get<int>();
            const int attackTick = presentation->attackTick;
            const int damageTick = presentation->damageTick;
            if (delay == damageTick && presentation->packages[1]) {
                if (confusionAction) {
                    // The attack package ends at this cut. Clear its queued
                    // audio so the hit cue starts with the target effect.
                    audioOutput_.stopAll();
                    scheduledMoveAudio_.clear();
                }
                require(vfxPlugin_.stopMove(presentation->id.data(), 0),
                        "Could not end move attack VFX");
            }
            if (castEnabled_) {
                const auto attack = castAttack(action.at("actor").get<int>(), *presentation);
                if (delay == attack.startTick)
                    rulesApi_.deferActionCompletion(rulesApi_.context, attack.endTick + 1);
            }
            for (int phase = 0; phase < 2; ++phase) {
                if (!presentation->packages[phase] ||
                    delay != (phase == 0 ? attackTick : damageTick) ||
                    (phase == 1 && !actionFrame.value("last_move_succeeded", false))) continue;
                const auto recipients = phase == 0 ?
                    nlohmann::json::array({action.at("actor")}) : action.at("targets");
                for (const auto& recipient : recipients) {
                const int slot = recipient.get<int>();
                require(slot >= 0 && slot < 4, "Invalid move effect slot");
                auto position = castEnabled_ ? castActors_[slot].position :
                    slots[slot].position;
                float yaw = 0.0f;
                float scale = 1.0f;
                if (!biteAction && !confusionAction)
                    yaw = std::atan2(cameraPose_.position.x - position.x,
                                     cameraPose_.position.z - position.z);
                if (battle::lowersOpponentStat(presentation->behavior) && castEnabled_) {
                    // Spawn/audio use the posed caster; rendering follows that
                    // attachment as the replacement actor continues its motion.
                    position = sampleAnimatedPart(slot, actionFrame, rulesTick_).value_or(
                        position + glm::vec3(0, castActors_[slot].focusHeight, 0));
                    position.y -= .45f;
                    scale = .5f;
                }
                if (presentation->behavior == battle::MoveBehavior::SideBarrier) {
                    scale = .5f;
                    // Center the source shield's 2.54-unit vertical envelope
                    // around this recipient; spawnMove adds the common .45 lift.
                    const float centerY = castEnabled_ ? castActors_[slot].focusHeight : .8f;
                    position.y += centerY + .2178291f * scale - .45f;
                }
                if (presentation->id == "swift" && castEnabled_) {
                    const auto casterPosition = castActors_[action.at("actor").get<int>()].position;
                    glm::vec3 destination(0);
                    if (phase == 0) {
                        for (const auto& targetSlot : action.at("targets"))
                            destination += castActors_[targetSlot.get<int>()].position;
                        destination /= static_cast<float>(action.at("targets").size());
                    } else destination = position;
                    const auto direction = destination - casterPosition;
                    // Standalone Swift recipes travel along +X and retain their
                    // source/impact anchors. Bind those anchors to real actors.
                    yaw = std::atan2(-direction.z, direction.x);
                    const glm::vec3 anchor = phase == 0 ?
                        glm::vec3(-2.70f, .60f, 0) : glm::vec3(0, .55f, 0);
                    position -= glm::mat3(glm::rotate(glm::mat4(1), yaw,
                        glm::vec3(0,1,0))) * anchor;
                }
                if (biteAction && phase == 0 && castEnabled_) {
                    // The portable jaws face +Z; bind them to the attacker.
                    const auto& actor = castActors_[slot];
                    yaw = actor.yawRadians;
                    const auto binding = actor.moveAnimations.find("bite");
                    const float forward = binding == actor.moveAnimations.end() ? .6f
                        : binding->second.attackVfxForward;
                    position += glm::vec3(std::sin(yaw), 0.0f, std::cos(yaw)) * forward;
                    scale = .4f;
                } else if (biteAction && phase == 1 && castEnabled_) {
                    const auto* active = moveCameraPhase(actionFrame, 1);
                    require(active != nullptr, "Missing cached Bite damage camera");
                    const auto effectCamera = sampleBattleWazaNativeCameraShot(
                        active->shot,
                        (delay - active->startDelay) * battleFixedDelta +
                            moveCameraCallbackSeconds,
                        std::max(0.0, (delay - active->startDelay) *
                            battleFixedDelta - moveCameraCallbackSeconds),
                        position + active->follow.current,
                        static_cast<float>(width) / height);
                    yaw = std::atan2(effectCamera.position.x - position.x,
                                     effectCamera.position.z - position.z);
                } else if (confusionAction && castEnabled_) {
                    const auto* active = moveCameraPhase(actionFrame, phase);
                    require(active != nullptr, "Missing cached Confusion camera");
                    const auto effectCamera = sampleBattleWazaNativeCameraShot(
                        active->shot,
                        (delay - active->startDelay) * battleFixedDelta +
                            moveCameraCallbackSeconds,
                        std::max(0.0, (delay - active->startDelay) *
                            battleFixedDelta - moveCameraCallbackSeconds),
                        position + active->follow.current,
                        static_cast<float>(width) / height);
                    yaw = std::atan2(effectCamera.position.x - position.x,
                                     effectCamera.position.z - position.z);
                    scale = phase == 0 ? 1.05f : .8f;
                }
                require(vfxPlugin_.spawnMove(presentation->id.data(), phase,
                    position.x, position.y + .45f, position.z, yaw, scale),
                    "Portable move VFX could not start");
                // A spread effect has one shared audio cue, not doubled volume.
                if (recipient == recipients.front())
                    startMoveAudio(presentation->id.data(), phase,
                        presentation->id == "swift" && castEnabled_ ? castActors_[slot].position : position);
                }
            }
        }
        tickMoveAudio();
        vfxPlugin_.step(battleFixedDelta);
        if (!audioOutput_.pump(800u, &error)) {
            require(error.starts_with("SDL audio queue failed:"), error);
            std::cerr << "[BattlePreview] Audio device lost; using null sink: " << error << '\n';
        }
        lastAudioPeak_ = audioOutput_.lastPeak();
    }
    while (!usesRules() && sequence_.state().active && sequence_.state().tick < tick) {
        for (const auto cue : sequence_.advance()) dispatch(cue);
        if (sequence_.state().tick == automationActionTick_) {
            if (automationAction_ == "cancel") cancel();
            else skip();
        }
        if (!audioOutput_.pump(800u, &error)) {
            require(error.starts_with("SDL audio queue failed:"), error);
            std::cerr << "[BattlePreview] Audio device lost; using null sink: " << error << '\n';
        }
        lastAudioPeak_ = audioOutput_.lastPeak();
        vfxPlugin_.step(battleFixedDelta);
    }
    if (departing()) {
        if(recallStart_<0) {
            recallStart_=hostTick;
            menus_.reset(); vfxPlugin_.stopAll();
            audioOutput_.stopAll(); mixer_.reset(); scheduledMoveAudio_.clear();
        }
        while(recallTick_<std::min(hostTick-recallStart_,arrival_->recallDuration())) {
            ++recallTick_;
            const auto party=rulesState().at("party");
            if(party[0].at("hp").get<int>()>0 || party[1].at("hp").get<int>()>0)
                arrival_->recallAudioAt(recallTick_,mixer_);
            if(!audioOutput_.pump(800u,&error) && !error.starts_with("SDL audio queue failed:"))
                throw std::runtime_error(error);
        }
        lastAudioPeak_=audioOutput_.lastPeak();
    }
    if (usesRules()) {
        // Fixed-tick updates above own all shot/RNG/follow changes. The final
        // sample can be repeated at any render cadence without advancing them.
        if (arriving()) cameraPose_ = arrival_->camera(hostTick + presentationRemainderSeconds*60.0,
                                                       static_cast<float>(width)/height);
        else if(departing()) cameraPose_=arrival_->camera(arrival_->duration()-1,
                                                        static_cast<float>(width)/height);
        else frameCamera(tick, static_cast<float>(width) / height,
                         presentationRemainderSeconds);
        if (freeCamera_.active() && !departing())
            cameraPose_ = freeCamera_.pose(static_cast<float>(width) / height);
        require(mixer_.setListener(cameraPose_.position, cameraPose_.right, &error), error);
    }
    // Headless camera qualification advances every gameplay and camera tick,
    // then draws the final frames. This avoids rendering thousands of unused
    // intermediate battle frames without changing the captured frame.
    static const int captureFastForwardUntil = [] {
        const auto value = env::get("PHLOSION_BATTLE_CAPTURE_FAST_FORWARD_UNTIL");
        return value ? std::stoi(*value) : -1;
    }();
    if (hostTick < captureFastForwardUntil &&
        (!arrival_ || hostTick > arrival_->transitionEnd())) return;
    drawScene(renderer,hostTick,tick,width,height,presentationRemainderSeconds);
}

void BattlePreview::ensureScope(IRenderBackend& renderer) {
    if (!scope_) {
        scopes_ = dynamic_cast<IWorldResourceScope*>(&renderer);
        require(scopes_ != nullptr, "Managed battle resources required");
        scope_ = scopes_->createWorldResourceScope(256u * 1024u * 1024u);
        require(scope_ != 0, "Could not create battle GPU scope");
    }
    require(dynamic_cast<IWorldResourceScope*>(&renderer) == scopes_,
            "Battle renderer changed without release");
}

void BattlePreview::prewarm(IRenderBackend& renderer) {
    if (prewarmed_) return;
    BattlePerformance trace("prewarm-battle");
    ensureScope(renderer);
    const auto previousCamera=cameraPose_;
    cameraPose_=arrival_ ? arrival_->camera(0,16.0f/9.0f) : colosseumFloorPose(0,16.0f/9.0f,glm::vec3(0));
    drawScene(renderer,0,0,640,360,0,true);
    cameraPose_=previousCamera;
    prewarmed_=true;
}

void BattlePreview::drawScene(IRenderBackend& renderer,int hostTick,int tick,int width,int height,
                              double presentationRemainderSeconds,bool prewarming) {
    std::string error;
    const auto rulesFrame = usesRules() ? rulesState() : nlohmann::json();
    const double arrivalTime = hostTick + presentationRemainderSeconds*60.0;
    const auto arrivalScale = [&](std::size_t index) {
        if(prewarming)return 1.0f;
        if(arriving())return arrival_->scale(index,arrivalTime);
        if(departing() && index<2)return BattleArrival::recallScale(recallTick_+presentationRemainderSeconds*60.0);
        return 1.0f;
    };
    std::array<CastMotion, 6> castMotions{};
    if (castEnabled_)
        for (std::size_t index = 0; index < castMotions.size(); ++index)
            castMotions[index] = presentedMotion(index,rulesFrame,hostTick,presentationRemainderSeconds);
    Camera3D camera(cameraPose_.verticalFovDegrees,
                    static_cast<float>(width) / height,
                    cameraPose_.nearPlane, cameraPose_.farPlane);
    camera.setPosition(cameraPose_.position);
    camera.lookAt(cameraPose_.lookTarget, cameraPose_.up);
    const glm::mat4 viewProjection = camera.getProjectionMatrix() * camera.getViewMatrix();
    GltfSceneDrawOptions options;
    std::copy_n(glm::value_ptr(viewProjection), 16, options.viewProjectionMatrix.begin());
    options.surfaceWidth = width;
    options.surfaceHeight = height;
    options.cameraPosition = {cameraPose_.position.x, cameraPose_.position.y,
                              cameraPose_.position.z};
    options.cameraTarget = {cameraPose_.lookTarget.x, cameraPose_.lookTarget.y,
                            cameraPose_.lookTarget.z};
    options.cameraForward = {cameraPose_.forward.x, cameraPose_.forward.y,
                             cameraPose_.forward.z};
    options.resourceScope = scope_;
    options.prewarmOnly = prewarming;
    options.materialMode = 2;
    int trailActor = -1;
    double trailSeconds = 0.0;
    if (usesRules() && rulesFrame.at("current_action").is_object() &&
        rulesFrame["current_action"].value("vfx_cue", "") == "quick-attack") {
        trailActor = rulesFrame["current_action"].at("actor").get<int>();
        trailSeconds = rulesFrame.at("action_delay").get<int>() * battleFixedDelta +
                       presentationRemainderSeconds;
    }
    const auto trail = battle::quickAttackTrail(trailSeconds);
    const auto* quickAttack = battle::findMovePresentation("quick-attack");
    const auto trailAttack = trailActor >= 0 ? castAttack(trailActor, *quickAttack) : CastAttack{};
    auto forward = [&](const CastActor& actor) {
        return glm::vec3(std::sin(actor.yawRadians), 0.0f, std::cos(actor.yawRadians));
    };
    auto actorPosition = [&](std::size_t index) {
        const auto& actor = castActors_[index];
        return actor.position + (static_cast<int>(index) == trailActor && !trailAttack.usesRootMotion ?
            forward(actor) * battle::quickAttackTravel(trailSeconds) : glm::vec3(0));
    };
    GltfSceneDrawStats stats;
    const auto environment = moveEnvironmentColor(rulesFrame, presentationRemainderSeconds);
    options.tint = {environment.multiplier[0], environment.multiplier[1], environment.multiplier[2], 1};
    if (arriving()) {
        const auto tint=arrival_->arenaTint(arrivalTime);
        options.tint={tint.r,tint.g,tint.b,1};
    }
    { BattlePerformance fieldTrace(prewarming ? "prepare-field" : "draw-field", hostTick);
    const bool drewField = drawGltfSceneAsset(renderer, *field_, fieldPose_,
                                               options, stats, &error);
    require(drewField, error); }
    options.tint={1,1,1,1};
    if (!prewarming && (vfxPlugin_.activeCount() > 0 || arriving())) {
        // Compose actors and effects over the arena color. Actors then write
        // fresh depth, so their bodies still occlude depth-tested particles.
        auto* depth = dynamic_cast<IWorldDepthControl*>(&renderer);
        require(depth && depth->clearWorldDepth(), "Battle VFX needs world depth composition support");
    }
    if (castEnabled_) {
        // Backends may read skin palettes after this call returns.
        auto& actorPoses = castPoses_;
        for (std::size_t index = 0; index < castActors_.size(); ++index) {
            if (!castActors_[index].nativeObject.empty() || arrivalScale(index)<=0) continue;
            BattlePerformance poseTrace(prewarming ? "prepare-actor" : "pose-actor", hostTick, static_cast<int>(index));
            const auto& model = castModels_[index];
            const int idleClip = castIdleClips_[index];
            const float sampleTime = std::fmod(
                static_cast<float>(tick * battleFixedDelta +
                                   presentationRemainderSeconds) + index * .17f,
                                                model->animations[idleClip].durationSec);
            bool sampled = false;
            if (usesRules() && (castMotions[index].clip != idleClip || arriving())) {
                const float time = castMotions[index].clip == idleClip ?
                    std::fmod(castMotions[index].time,model->animations[idleClip].durationSec) : castMotions[index].time;
                sampled = sampleGltfScenePose(model, time,
                                              castMotions[index].clip,
                                              actorPoses[index], &error);
            } else if (!usesRules() && index == 4u && sequence_.state().active && tick >= 110 && tick < 119) {
                render::animation::PoseBlendRequest recovery;
                recovery.baseClipIndex = castGestureClip_;
                recovery.baseTimeSec = std::fmod(static_cast<float>(
                    (tick - 60) * battleFixedDelta + presentationRemainderSeconds),
                    model->animations[castGestureClip_].durationSec);
                recovery.targetClipIndex = idleClip;
                recovery.targetTimeSec = sampleTime;
                recovery.crossfadeWeight = (tick - 109) / 9.0f;
                sampled = sampleGltfSceneBlendedPose(model, recovery, actorPoses[index], &error);
            } else if (!usesRules() && index == 4u && sequence_.state().gestureClip == 8) {
                render::animation::PoseBlendRequest gesture;
                gesture.baseClipIndex = idleClip;
                gesture.baseTimeSec = sampleTime;
                gesture.targetClipIndex = castGestureClip_;
                gesture.targetTimeSec = std::fmod(static_cast<float>(
                    (tick - 60) * battleFixedDelta + presentationRemainderSeconds),
                    model->animations[castGestureClip_].durationSec);
                gesture.crossfadeWeight = std::min(1.0f, (tick - 59) / 9.0f);
                sampled = sampleGltfSceneBlendedPose(model, gesture, actorPoses[index], &error);
            } else {
                const float idleTime = arrival_ ? std::fmod(castMotions[index].time,
                    model->animations[idleClip].durationSec) : sampleTime;
                sampled = sampleGltfScenePose(model, idleTime, idleClip,
                                              actorPoses[index], &error);
            }
            require(sampled, error);
        }
        for (std::size_t index = 0; index < castActors_.size(); ++index) {
            if (!castActors_[index].nativeObject.empty() || arrivalScale(index)<=0) continue;
            if (usesRules() && index < 4 && rulesFrame["party"][index]["hp"].get<int>() == 0 &&
                !castMotions[index].reacting && damageReactions_[index].startTick < rulesTick_) continue;
            const auto& actor = castActors_[index];
            BattlePerformance actorTrace(prewarming ? "prepare-actor" : "draw-actor", hostTick, static_cast<int>(index));
            const bool confusionDamagePose = actor.confusionDamageCameraRootNode >= 0 &&
                castMotions[index].animation == &actor.damageAnimation &&
                index < damageReactions_.size() && damageReactions_[index].unscaledRootTravel;
            const auto rootTravel = confusionDamagePose ?
                glm::vec3(actorPoses[index].global[actor.confusionDamageCameraRootNode][3]) -
                    actor.confusionDamageRootRest : glm::vec3(0.0f);
            const auto modelOffset = actor.modelOffset -
                rootTravel * (1.0f - 1.0f / actor.scale);
            const glm::mat4 placement = glm::translate(glm::mat4(1.0f), actorPosition(index)) *
                glm::rotate(glm::mat4(1.0f), actor.yawRadians,
                            glm::vec3(0.0f, 1.0f, 0.0f)) *
                glm::scale(glm::mat4(1.0f), glm::vec3(actor.scale * arrivalScale(index))) *
                glm::translate(glm::mat4(1.0f), modelOffset);
            std::copy_n(glm::value_ptr(placement), 16, options.instanceTransform.begin());
            require(drawGltfSceneAsset(renderer, *castModels_[index], actorPoses[index],
                                       options, stats, &error), error);
            if (!prewarming && arriving() && index>=4) {
                // Willie retains his skeletal throw. Bone_20 is the terminal
                // right-hand attachment; its ball orientation is a host binding.
                const auto hand=placement * actorPoses[index].global[heldBallNodes_[index-4]];
                arrival_->renderHeldBall(renderer,index,arrivalTime,hand,cameraPose_,
                    glm::value_ptr(viewProjection),width,height);
            }
            if (static_cast<int>(index) == trailActor) {
                for (std::size_t i = 0; i < trail.size(); ++i) {
                    if (trail[i].alpha <= 0) continue;
                    require(sampleGltfScenePose(castModels_[index],
                        (trail[i].seconds - trailAttack.startTick / 60.0f) * trailAttack.playbackRate, trailAttack.clip,
                        trailPoses_[i], &error), error);
                    const auto ghostPlacement = glm::translate(glm::mat4(1),
                        actor.position + forward(actor) * (trailAttack.usesRootMotion ? 0.0f : trail[i].forward)) *
                        glm::rotate(glm::mat4(1), actor.yawRadians, glm::vec3(0,1,0)) *
                        glm::scale(glm::mat4(1), glm::vec3(actor.scale)) *
                        glm::translate(glm::mat4(1), actor.modelOffset);
                    auto ghostOptions = options;
                    std::copy_n(glm::value_ptr(ghostPlacement), 16, ghostOptions.instanceTransform.begin());
                    ghostOptions.materialMode = 255;
                    ghostOptions.translucent = true;
                    ghostOptions.tint = {1,1,1,trail[i].alpha};
                    require(drawGltfSceneAsset(renderer, *castModels_[index], trailPoses_[i],
                        ghostOptions, stats, &error), error);
                }
            }
        }
        for (std::size_t index = 0; index < castActors_.size(); ++index) {
            const auto& actor = castActors_[index];
            if (actor.nativeObject.empty() || arrivalScale(index)<=0) continue;
            if (usesRules() && index < 4 && rulesFrame["party"][index]["hp"].get<int>() == 0 &&
                !castMotions[index].reacting && damageReactions_[index].startTick < rulesTick_) continue;
            BattlePerformance nativeTrace(prewarming ? "prepare-native" : "draw-native", hostTick, static_cast<int>(index));
            render::ModelRenderFrame frame;
            frame.prewarmOnly = prewarming;
            frame.groundPlaneEnabled = true;
            frame.groundClearance = 0.0025f;
            frame.lightingPreset = 1;
            frame.renderer = &renderer;
            frame.assetId = actor.slot.c_str();
            frame.phloPath = actor.nativeObject.c_str();
            frame.animation = castMotions[index].animation->c_str();
            frame.animationTime = castMotions[index].time;
            frame.looping = castMotions[index].animation == &actor.idleAnimation;
            const auto placedPosition = actorPosition(index);
            std::copy_n(glm::value_ptr(placedPosition), 3, frame.position);
            frame.yawRadians = actor.yawRadians;
            frame.scale = actor.scale * arrivalScale(index);
            std::copy_n(glm::value_ptr(cameraPose_.position), 3, frame.cameraPosition);
            std::copy_n(glm::value_ptr(cameraPose_.lookTarget), 3, frame.cameraTarget);
            std::copy_n(glm::value_ptr(cameraPose_.up), 3, frame.cameraUp);
            frame.verticalFovDegrees = cameraPose_.verticalFovDegrees;
            frame.nearPlane = cameraPose_.nearPlane;
            frame.farPlane = cameraPose_.farPlane;
            frame.width = width;
            frame.height = height;
            auto drawModel = [&] {
                if (!battlePokemonApi_.render(battlePokemonApi_.context, &frame))
                    throw std::runtime_error(std::string("Native battle Pokemon render failed: ") +
                        battlePokemonApi_.lastError(battlePokemonApi_.context));
            };
            drawModel();
            if (static_cast<int>(index) == trailActor) {
                frame.translucent = true;
                frame.unlit = true;
                frame.animation = trailAttack.animation->c_str();
                frame.looping = false;
                for (const auto& ghost : trail) {
                    ++frame.poseSlot;
                    if (ghost.alpha <= 0) continue;
                    frame.animationTime = (ghost.seconds - trailAttack.startTick / 60.0f) * trailAttack.playbackRate;
                    const auto ghostPosition = actor.position + forward(actor) * (trailAttack.usesRootMotion ? 0.0f : ghost.forward);
                    std::copy_n(glm::value_ptr(ghostPosition), 3, frame.position);
                    frame.tint[3] = ghost.alpha;
                    drawModel();
                }
            }
        }
    } else {
        const float duration = wes_->animations[1].durationSec;
        auto& actorPoses = standInPoses_;
        for (std::size_t index = 0; index < slots.size(); ++index) {
            const float sampleTime = std::fmod(
                static_cast<float>(tick * battleFixedDelta +
                                   presentationRemainderSeconds) + index * .17f,
                                               duration);
            bool sampled = false;
            if (index == 1 && sequence_.state().active && tick >= 110 && tick < 119) {
                render::animation::PoseBlendRequest recovery;
                recovery.baseClipIndex = 8;
                recovery.baseTimeSec = std::fmod(static_cast<float>(
                    (tick - 60) * battleFixedDelta + presentationRemainderSeconds),
                                                 wes_->animations[8].durationSec);
                recovery.targetClipIndex = 1;
                recovery.targetTimeSec = sampleTime;
                recovery.crossfadeWeight = (tick - 109) / 9.0f;
                sampled = sampleGltfSceneBlendedPose(wes_, recovery, actorPoses[index], &error);
            } else if (index == 1 && sequence_.state().gestureClip == 8) {
                render::animation::PoseBlendRequest gesture;
                gesture.baseClipIndex = 1;
                gesture.baseTimeSec = sampleTime;
                gesture.targetClipIndex = 8;
                gesture.targetTimeSec = std::fmod(static_cast<float>(
                    (tick - 60) * battleFixedDelta + presentationRemainderSeconds),
                                                  wes_->animations[8].durationSec);
                gesture.crossfadeWeight = std::min(1.0f, (tick - 59) / 9.0f);
                sampled = sampleGltfSceneBlendedPose(wes_, gesture, actorPoses[index], &error);
            } else {
                sampled = sampleGltfScenePose(wes_, sampleTime, 1,
                                              actorPoses[index], &error);
            }
            require(sampled, error);
        }
        for (std::size_t index = 0; index < slots.size(); ++index) {
            const glm::mat4 placement = glm::translate(glm::mat4(1.0f), slots[index].position) *
                glm::rotate(glm::mat4(1.0f), index < 2 ? 0.0f : 3.14159265f,
                            glm::vec3(0.0f, 1.0f, 0.0f));
            std::copy_n(glm::value_ptr(placement), 16, options.instanceTransform.begin());
            require(drawGltfSceneAsset(renderer, *wes_, actorPoses[index],
                                       options, stats, &error), error);
        }
    }
    if(prewarming) {
        if(arrival_)arrival_->prewarm(renderer);
        return;
    }
    BattleVfxFrame effectFrame;
    effectFrame.renderer = &renderer;
    effectFrame.viewProjection = glm::value_ptr(viewProjection);
    effectFrame.cameraPosition[0] = cameraPose_.position.x;
    effectFrame.cameraPosition[1] = cameraPose_.position.y;
    effectFrame.cameraPosition[2] = cameraPose_.position.z;
    effectFrame.cameraRight[0] = cameraPose_.right.x;
    effectFrame.cameraRight[1] = cameraPose_.right.y;
    effectFrame.cameraRight[2] = cameraPose_.right.z;
    effectFrame.cameraUp[0] = cameraPose_.up.x;
    effectFrame.cameraUp[1] = cameraPose_.up.y;
    effectFrame.cameraUp[2] = cameraPose_.up.z;
    effectFrame.cameraForward[0] = cameraPose_.forward.x;
    effectFrame.cameraForward[1] = cameraPose_.forward.y;
    effectFrame.cameraForward[2] = cameraPose_.forward.z;
    effectFrame.width = width;
    effectFrame.height = height;
    effectFrame.presentationRemainderSeconds = presentationRemainderSeconds;
    if (castEnabled_ && usesRules() && rulesFrame["current_action"].is_object()) {
        const auto& action = rulesFrame["current_action"];
        const auto* move = battle::findMovePresentation(action.value("vfx_cue", ""));
        if (move && battle::lowersOpponentStat(move->behavior)) {
            const int caster = action.at("actor").get<int>();
            const auto position = sampleAnimatedPart(caster, rulesFrame, tick,
                presentationRemainderSeconds).value_or(castActors_[caster].position +
                    glm::vec3(0, castActors_[caster].focusHeight, 0));
            effectFrame.casterMoveId = move->id.data();
            effectFrame.casterPosition[0] = position.x;
            effectFrame.casterPosition[1] = position.y;
            effectFrame.casterPosition[2] = position.z;
        }
    }
    BattlePerformance effectTrace("draw-effects", hostTick);
    vfxPlugin_.render(effectFrame);
    if (arriving()) arrival_->render(renderer,arrivalTime,cameraPose_,glm::value_ptr(viewProjection),width,height);
    if(departing()) arrival_->renderRecall(renderer,recallTick_+presentationRemainderSeconds*60.0,
        {castActors_[0].position,castActors_[1].position},
        {rulesFrame["party"][0]["hp"].get<int>()>0,rulesFrame["party"][1]["hp"].get<int>()>0},
        cameraPose_,glm::value_ptr(viewProjection),width,height);
    menus_.drawWorld(renderer, width, height);
}

nlohmann::json BattlePreview::displayedRulesState() const {
    auto displayed = rulesState();
    const double seconds = rulesTick_ / 60.0 + cameraPresentationRemainderSeconds_;
    for (std::size_t i = 0; i < healingDisplay_.size(); ++i) {
        auto& member = displayed["party"][i];
        const double hp = healingDisplay_[i].sample(member["hp"].get<int>(), seconds);
        member["display_hp"] = hp;
        member["hp"] = static_cast<int>(std::floor(hp + 1e-7));
    }
    return displayed;
}

void BattlePreview::drawOverlay(IRenderBackend& renderer, int width, int height) const {
    if(departing()) return;
    if (arriving()) {
        if (arrivalTick_ < arrival_->transitionEnd()) return;
        BattleOpeningOverlay opening;
        const auto party = rulesState().at("party");
        auto name = [&](int index) {
            std::string text=party[index].at("name");
            std::transform(text.begin(),text.end(),text.begin(),[](unsigned char c){return static_cast<char>(std::toupper(c));});
            return text;
        };
        if (arrivalTick_ < arrival_->throwTick(5))
            opening.lines={"RIDER WILLIE", "would like to battle!"};
        else if (arrivalTick_ < arrival_->throwTick(4))
            opening.lines={"RIDER WILLIE", "sent out " + name(2) + " and", name(3) + "!"};
        else opening.lines={"Go! " + name(0) + " and", name(1) + "!"};
        for (int index : {2,3,0,1}) if (arrivalTick_ >= arrival_->flightTick(index)) {
            opening.visible.fill(false);opening.visible[static_cast<std::size_t>(index)]=true;
        }
        drawBattleRulesOverlay(renderer,displayedRulesState(),width,height,portraitRoot_,battleFontAtlas_,
            portraitFrameAtlas_,statusDetailAtlas_,commandFrameAtlas_,commandFontAtlas_,moveFontAtlas_,
            messageFontAtlas_,moveTypeAtlas_,&opening);
        return;
    }
    if (menus_.visible()) { menus_.drawOverlay(renderer, width, height); return; }
    if (usesRules()) {
        drawBattleRulesOverlay(renderer, displayedRulesState(), width, height,
                               portraitRoot_, battleFontAtlas_,
                               portraitFrameAtlas_, statusDetailAtlas_,
                               commandFrameAtlas_, commandFontAtlas_, moveFontAtlas_,
                               messageFontAtlas_,
                               moveTypeAtlas_);
        return;
    }
    if (!sequence_.state().hudVisible) return;
    hudAtlas_.draw(renderer, width, height);
    std::array<IRenderBackend::DebugQuad, 10> quads{};
    std::size_t count = 0;
    const float panelWidth = hudAtlas_.available() ? 150.0f : std::min(180.0f, width * .24f);
    for (std::size_t index = 0; index < slots.size(); ++index) {
        const float x = hudAtlas_.available()
            ? (index % 2 == 0 ? 37.0f : width - 187.0f)
            : (index < 2 ? 12.0f : width - panelWidth - 12.0f);
        const float y = hudAtlas_.available()
            ? (index < 2 ? height - 39.0f : 83.0f)
            : height - 50.0f + (index % 2) * 18.0f;
        const float pad = hudAtlas_.available() ? 2.0f : 3.0f;
        quads[count++] = {x, y, panelWidth, hudAtlas_.available() ? 10.0f : 12.0f,
                          .04f, .06f, .09f, 1.0f};
        quads[count++] = {x + pad, y + pad,
                          (panelWidth - pad * 2.0f) * sequence_.state().health[index], 6.0f,
                          index < 2 ? .15f : .8f, index < 2 ? .8f : .55f,
                          .25f, 1.0f};
    }
    if (!vfxPlugin_.available() && activeEffect_ && sequence_.state().effectVisible)
        quads[count++] = {width * .5f + 80.0f, height * .5f - 45.0f,
                          14.0f, 14.0f, 1.0f, .75f, .2f, 1.0f};
    renderer.drawDebugQuads(quads.data(), count, width, height);
}

nlohmann::json BattlePreview::imports() const {
    nlohmann::json result = nlohmann::json::array();
    auto append = [&](const auto& asset) {
        result.push_back({{"identity", asset->sourceIdentity},
                          {"primitives", asset->stats.primitiveCount},
                          {"vertices", asset->stats.vertexCount},
                          {"indices", asset->stats.indexCount},
                          {"materials", asset->stats.materialCount},
                          {"clips", asset->stats.clipCount}});
    };
    append(field_);
    if (castEnabled_) {
        for (std::size_t index = 0; index < castModels_.size(); ++index) {
            if (castModels_[index]) append(castModels_[index]);
            else {
                auto entry = castActors_[index].nativeStats;
                entry["identity"] = "phlo:" + castActors_[index].nativeSha256;
                entry["format"] = "native-phlo";
                result.push_back(std::move(entry));
            }
        }
    } else {
        append(wes_);
    }
    return result;
}

nlohmann::json BattlePreview::state(int tick, std::array<int, 4> viewport) const {
    nlohmann::json actors = nlohmann::json::array();
    const auto rules = usesRules() ? rulesState() : nlohmann::json();
    if (castEnabled_) {
        for (std::size_t index = 0; index < castActors_.size(); ++index) {
            const auto& actor = castActors_[index];
            nlohmann::json entry = {{"slot", actor.slot}, {"display_name", actor.displayName},
                              {"model", actor.model}, {"position", vec(actor.position)},
                              {"presentation", actor.nativeObject.empty()
                                  ? "gltf" : "native-phlo"},
                              {"yaw_radians", actor.yawRadians},
                              {"scale", actor.scale}, {"model_offset", vec(actor.modelOffset)},
                              {"focus_height", actor.focusHeight}};
            entry["arrival_scale"] = arriving() ? arrival_->scale(index,tick) :
                departing() && index<2 ? BattleArrival::recallScale(recallTick_) : 1.0f;
            entry["visible"] = entry["arrival_scale"].get<float>() > 0;
            if (usesRules()) {
                const auto motion = presentedMotion(index, rules, tick);
                entry["animation"] = index>=4 && motion.clip==2 ? "trainer-throw" : *motion.animation;
                entry["animation_clip"] = motion.clip;
                entry["animation_time"] = motion.time;
                entry["damage_reaction"] = motion.reacting;
                if (index < damageReactions_.size()) {
                    entry["reaction_start_tick"] = damageReactions_[index].startTick;
                    entry["reaction_playback_rate"] = damageReactions_[index].playbackRate;
                    entry["damage_duration_seconds"] = actor.damageDuration;
                    entry["faint_duration_seconds"] = actor.faintDuration;
                }
            }
            actors.push_back(std::move(entry));
        }
    } else {
        for (const auto& actor : slots)
            actors.push_back({{"slot", actor.name}, {"position", vec(actor.position)},
                              {"stand_in", "wes"}});
    }
    const auto& encounter = sequence_.state();
    camera::BattleCameraPose rigPose;
    const auto& action = usesRules() ? rules.at("current_action") : rules;
    const bool sourceMoveCamera = action.is_object() && castEnabled_ &&
        moveCameraSequences_.contains(action.value("vfx_cue", std::string{}));
    const bool cameraActive = sourceMoveCamera || camera_.pose(rigPose);
    const auto environment = moveEnvironmentColor(rules, 0);
    nlohmann::json result = {{"tick", tick}, {"phase", phase_}, {"viewport", viewport},
            {"rules", rules}, {"interactive", usesRules()},
            {"move_environment", {{"enabled", moveEnvironmentEnabled_},
                {"active", environment.active}, {"multiplier", environment.multiplier}}},
            {"battle_menu", menus_.state()}, {"battle_menu_audio", menus_.audioState()},
            {"battle_summary_model", menus_.modelState()},
            {"camera_mode", freeCamera_.active() ? "free" : "scripted"},
            {"encounter", {{"tick", encounter.tick}, {"active", encounter.active},
                           {"camera_active", cameraActive},
                           {"cancelled", encounter.cancelled}, {"skipped", encounter.skipped},
                           {"hud_visible", encounter.hudVisible},
                           {"effect_visible", encounter.effectVisible},
                           {"vfx_active", vfxPlugin_.available()
                                               ? vfxPlugin_.activeCount() > 0 : activeEffect_},
                           {"bite_attack_vfx_active", vfxPlugin_.activeBiteCount(0) > 0},
                           {"bite_damage_vfx_active", vfxPlugin_.activeBiteCount(1) > 0},
                           {"confusion_attack_vfx_active", vfxPlugin_.activeConfusionCount(0) > 0},
                           {"confusion_damage_vfx_active", vfxPlugin_.activeConfusionCount(1) > 0},
                           {"vfx_adapter", vfxPlugin_.available()},
                           {"gesture_clip", encounter.gestureClip},
                           {"health", encounter.health},
                           {"audio_voices", mixer_.activeVoices()},
                           {"audio_output_requested", audioOutputRequested_},
                           {"audio_device_ready", audioOutput_.deviceReady()},
                           {"audio_queued_frames", audioOutput_.queuedFrames()},
                           {"audio_peak", lastAudioPeak_}}},
            {"camera", {{"position", vec(cameraPose_.position)},
                         {"target", vec(cameraPose_.lookTarget)},
                         {"forward", vec(cameraPose_.forward)},
                         {"right", vec(cameraPose_.right)},
                         {"up", vec(cameraPose_.up)},
                         {"distance", cameraPose_.distance},
                         {"yaw", cameraPose_.yawRadians},
                         {"aspect", cameraPose_.aspectRatio},
                         {"fov", cameraPose_.verticalFovDegrees},
                         {"blend", cameraPose_.blendProgress},
                         {"shake", vec(cameraPose_.shakeOffset)}}},
            {"actors", actors}};
    if (usesRules()) {
        const auto& activeRules = result["rules"];
        result["phase"] = "interactive";
        result["camera_mode"] = freeCamera_.active() ? "free" : phase_;
        result["camera_subject"] = cameraSubject_;
        result["camera_group"] = nlohmann::json::array();
        if (!cameraGroupSubjects_.empty()) {
            result["camera_group_mean"] = vec(cameraGroupMean_);
            result["camera_group_focus"] = vec(cameraGroupFocus_);
        }
        for (std::size_t i = 0; i < cameraGroupSubjects_.size(); ++i)
            result["camera_group"].push_back({{"slot", cameraGroupSubjects_[i]},
                {"center", vec(cameraGroupTargets_[i].position)}, {"radius", cameraGroupTargets_[i].radius}});
        result["move_effects"] = nlohmann::json::object();
        for (const auto& move : battle::movePresentations)
            result["move_effects"][std::string(move.id)] = {
                vfxPlugin_.activeMoveCount(move.id.data(), 0),
                vfxPlugin_.activeMoveCount(move.id.data(), 1)};
        int afterimages = 0;
        if (action.is_object() && action.value("vfx_cue", "") == "quick-attack")
            for (const auto& ghost : battle::quickAttackTrail(
                rules.at("action_delay").get<int>() * battleFixedDelta + cameraPresentationRemainderSeconds_))
                if (ghost.alpha > 0) ++afterimages;
        result["actor_afterimages"] = afterimages;
        result["camera_motion"] = cameraMotion_;
        result["camera_idle_frames"] =
            static_cast<int>(std::lround(cameraIdleTimer_.elapsedSeconds /
                                         battleCameraSourceTickSeconds));
        result["camera_floor_frames"] =
            static_cast<int>(std::lround(cameraFloorSeconds_ / battleCameraSourceTickSeconds));
        result["camera_presentation_remainder_seconds"] =
            cameraPresentationRemainderSeconds_;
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
                {"start_delay", phase->startDelay},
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
                    {"current", vec(phase->follow.current)},
                    {"start", vec(phase->follow.start)},
                    {"end", vec(phase->follow.end)},
                    {"elapsed_seconds", phase->follow.elapsedSeconds},
                    {"duration_seconds", phase->follow.durationSeconds}}}});
        }
        result["move_camera_phases"] = std::move(phases);
        auto& status = result["encounter"];
        status["tick"] = rulesTick_;
        status["active"] = !activeRules["complete"].get<bool>();
        status["cancelled"] = activeRules["outcome"] == "aborted";
        status["skipped"] = false;
        status["hud_visible"] = !arriving();
        status["effect_visible"] = vfxPlugin_.activeCount() > 0;
        status["vfx_active"] = vfxPlugin_.activeCount() > 0;
        status["gesture_clip"] = 0;
        status["health"] = nlohmann::json::array();
        result["displayed_hp"] = nlohmann::json::array();
        const auto displayed = displayedRulesState();
        for (const auto& member : displayed["party"]) {
            result["displayed_hp"].push_back(member["display_hp"]);
            status["health"].push_back(member["display_hp"].get<float>() /
                                        member["max_hp"].get<int>());
        }
    }
    if (arrival_) result["arrival"] = arrival_->state(tick);
    result["recall"]={{"active",departing()},{"tick",recallTick_},{"start_tick",recallStart_},
        {"scale",BattleArrival::recallScale(recallTick_)},{"duration_ticks",arrival_?arrival_->recallDuration():0}};
    return result;
}

void writeBattleHandshake(const std::string& path, const char* host,
                          const std::string& requested, const BattlePreview& preview,
                          IRenderBackend& renderer, int tick, int width, int height,
                          int renderFrame, std::array<int, 4> viewport) {
    if (path.empty()) return;
    nlohmann::json result{{"schema", "phlosion-battle-preview-v1"},
                          {"host", host}, {"requested_api", requested},
                          {"api", renderer.backendId()},
                          {"gpu", renderer.activeGpuName()},
                          {"gpu_discrete", renderer.activeGpuIsDiscrete()},
                          {"width", width}, {"height", height},
                          {"render_frame", renderFrame},
                          {"state", preview.state(tick, viewport)},
                          {"imports", preview.imports()}};
    std::ofstream output(path);
    if (!output) throw std::runtime_error("Cannot write battle handshake");
    output << result.dump(2);
}

} // namespace cyberpunk::preview
