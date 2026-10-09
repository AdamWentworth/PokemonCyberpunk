#include "game/battle/QuickAttackTrail.h"
#include "game/battle/presentation/BattlePresentation.h"
#include "game/battle/presentation/BattlePerformance.h"
#include "engine/render/IWorldDepthControl.h"
#include "game/battle/MovePresentation.h"
#include "game/battle/MoveEnvironment.h"

#include "engine/core/Environment.h"
#include "engine/assets/phlosion/PhlosionCookedModelPackage.h"
#include "engine/render/Camera3D.h"
#include "game/battle/presentation/BattleRulesOverlay.h"
#include "game/battle/BiteTimeline.h"
#include "game/battle/ConfusionTimeline.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace cyberpunk::battle::presentation {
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

enum NavigationKey : std::size_t {
    Forward, Backward, Left, Right, Down, Up, Fast
};

void require(bool passed, const std::string& error) {
    if (!passed) throw std::runtime_error(error);
}

nlohmann::json vec(glm::vec3 value) {
    return {value.x, value.y, value.z};
}

} // namespace

BattlePresentation::BattlePresentation(bool audioOutput)
    : hudAtlas_(env::get("PHLOSION_BATTLE_HUD_PNG").value_or("")),
      vfxPlugin_(env::get("PHLOSION_BATTLE_VFX_PLUGIN").value_or("")),
      audioOutput_(mixer_),
      audioOutputRequested_(audioOutput) {
    BattlePerformance loadTrace("load-battle");
    captureWithoutOverlay_ = env::get("PHLOSION_EXPLORATION_AUTOMATION").value_or("0") == "1" &&
        env::get("PHLOSION_BATTLE_CAPTURE_WITHOUT_OVERLAY").value_or("0") == "1";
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
        cameraDirector_.configure(document.at("move_camera_sequences"), cameraDocument);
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
                cameraDirector_.validateTemplates(actor.cameraTemplates);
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
            plugins_.loadModel(*pluginPath);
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
        plugins_.loadRules(*rulesPath, *rulesConfig);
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

BattlePresentation::~BattlePresentation() {
    cancel();
    release();
    plugins_.clear();
}

void BattlePresentation::release() {
    prewarmed_=false;
    menus_.reset();
    if (scopes_ && scope_) {
        if (!scopes_->requestWorldResourceScopeRelease(scope_)) std::terminate();
        scope_ = 0;
        scopes_ = nullptr;
    }
}

void BattlePresentation::dispatch(cyberpunk::battle::BattleCue cue) {
    if (cue == cyberpunk::battle::BattleCue::ImpactSound) {
        audio::AudioVoiceId voice = 0;
        audio::AudioPlayOptions options;
        options.bus = audio::AudioBus::Sfx;
        options.spatial = true;
        options.emitterPosition = castEnabled_ ? castActors_[3].position : slots[3].position;
        std::string error;
        require(mixer_.play(impactClip_, options, voice, &error), error);
    } else if (cue == cyberpunk::battle::BattleCue::ImpactEffect) {
        activeEffect_ = true;
        const auto target = castEnabled_ ? castActors_[3].position : slots[3].position;
        vfxPlugin_.spawnImpact(target.x, target.y + .9f, target.z);
    } else if (cue == cyberpunk::battle::BattleCue::EffectStop) {
        activeEffect_ = false;
        vfxPlugin_.stopAll();
    } else if (cue == cyberpunk::battle::BattleCue::Cleanup) {
        audioOutput_.stopAll();
        vfxPlugin_.stopAll();
        lastAudioPeak_ = 0.0f;
        cameraDirector_.stop();
        activeEffect_ = false;
    }
}

BattleEnvironmentColor BattlePresentation::moveEnvironmentColor(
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

void BattlePresentation::loadMoveAudio(const char* id, int phase) {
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

void BattlePresentation::startMoveAudio(const char* id, int phase, const glm::vec3& position) {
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

void BattlePresentation::tickMoveAudio() {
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

void BattlePresentation::setFieldState(const nlohmann::json& state) {
    if (!usesRules()) return;
    require(rulesTick_ == 0, "Field state must be applied before battle playback");
    const auto before = rulesState();
    const auto encoded = state.dump();
    plugins_.rules().setPlayerState(plugins_.rules().context, encoded.c_str());
    const char* error = plugins_.rules().lastError(plugins_.rules().context);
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

void BattlePresentation::reset() {
    arrivalTick_ = -1;
    recallStart_ = recallTick_ = -1; cancelled_ = false;
    if (arrival_) arrival_->reset();
    menus_.reset();
    if (usesRules()) { plugins_.rules().reset(plugins_.rules().context); rulesTick_ = 0; }
    damageReactions_ = {};
    healingDisplay_ = {};
    cameraDirector_.reset();
    sequence_.reset();
    audioOutput_.stopAll();
    scheduledMoveAudio_.clear();
    vfxPlugin_.stopAll();
    mixer_.reset();
    freeCamera_.reset();
    navigationKeys_.fill(false);
    pendingLook_ = {};
    pendingDolly_ = 0.0f;
    navigationSeconds_ = 0.0f;
    rightMouseDown_ = false;
    cameraProbeApplied_ = false;
    cameraPresentationRemainderSeconds_ = 0.0;
    activeEffect_ = false;
    lastAudioPeak_ = 0.0f;
}

void BattlePresentation::setNavigationEnabled(bool enabled) {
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

void BattlePresentation::navigationEvent(const SDL_Event& event, Uint32 windowId,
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

void BattlePresentation::navigationFrame(float deltaSeconds) {
    if (navigationEnabled_)
        navigationSeconds_ = glm::clamp(deltaSeconds, 0.0f, 0.05f);
}

void BattlePresentation::cancel() {
    cancelled_ = true;
    if (arrival_) arrivalTick_ = arrival_->duration();
    menus_.reset();
    if (usesRules()) {
        healingDisplay_ = {};
        cameraDirector_.clearGroupFollow();
        plugins_.rules().abort(plugins_.rules().context);
        vfxPlugin_.stopAll();
        audioOutput_.stopAll();
        scheduledMoveAudio_.clear();
        mixer_.reset();
        lastAudioPeak_ = 0.0f;
        return;
    }
    for (const auto cue : sequence_.cancel()) dispatch(cue);
}

void BattlePresentation::requestExit() {
    if (!arrival_ || arriving()) { cancel(); return; }
    menus_.reset();
    plugins_.rules().abort(plugins_.rules().context);
    vfxPlugin_.stopAll();
    audioOutput_.stopAll(); scheduledMoveAudio_.clear(); mixer_.reset();
}

void BattlePresentation::skip() {
    if (usesRules()) { menuConfirm(); return; }
    for (const auto cue : sequence_.skip()) dispatch(cue);
}

void BattlePresentation::menuNavigate(int delta) {
    if (arriving() || departing()) return;
    if (usesRules() && !menus_.visible()) plugins_.rules().navigate(plugins_.rules().context, delta);
}
void BattlePresentation::menuConfirm() {
    if (arriving() || departing()) return;
    if (usesRules() && !menus_.visible()) { plugins_.rules().confirm(plugins_.rules().context); openBattleMenu(); }
}
void BattlePresentation::menuBack() {
    if (arriving() || departing()) return;
    if (usesRules() && !menus_.visible() && !plugins_.rules().back(plugins_.rules().context)) requestExit();
}
void BattlePresentation::menuSelect(int index) {
    if (arriving() || departing()) return;
    if (usesRules() && !menus_.visible()) { plugins_.rules().select(plugins_.rules().context, index); openBattleMenu(); }
}
void BattlePresentation::menuClick(int x, int y, int width, int height) {
    if (arriving() || departing()) return;
    if (!usesRules() || menus_.visible() || width <= 0 || height <= 0) return;
    const int option = battleRulesOptionAt(rulesState(), x, y, width, height);
    if (option >= 0) menuSelect(option);
}
void BattlePresentation::openBattleMenu() {
    menus_.open(rulesState());
    if (menus_.visible()) {
        navigationKeys_.fill(false); rightMouseDown_ = false;
        pendingLook_ = {}; pendingDolly_ = navigationSeconds_ = 0;
    }
}
nlohmann::json BattlePresentation::rulesState() const {
    if (!usesRules()) return nullptr;
    const char* value = plugins_.rules().stateJson(plugins_.rules().context);
    require(value != nullptr, std::string("Battle rules state failed: ") +
            plugins_.rules().lastError(plugins_.rules().context));
    return nlohmann::json::parse(value);
}

std::optional<glm::vec3> BattlePresentation::sampleAnimatedPart(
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
        require(plugins_.model().sampleNodePose(
            plugins_.model().context, &request, &result),
            std::string("Native camera target pose failed: ") +
                plugins_.model().lastError(plugins_.model().context));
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

BattleCameraScene BattlePresentation::cameraScene(const nlohmann::json& rules) const {
    BattleCameraScene scene;
    scene.authored = castEnabled_;
    for (std::size_t i = 0; i < scene.actors.size(); ++i) {
        auto& target = scene.actors[i];
        if (!castEnabled_) {
            if (i < slots.size()) target.position = slots[i].position;
            continue;
        }
        const auto& actor = castActors_[i];
        target.position = actor.position;
        target.focusHeight = actor.focusHeight;
        target.yawRadians = actor.yawRadians;
        target.cameraSourceHeightMax = actor.cameraSourceHeightMax;
        target.cameraSourceSpan = actor.cameraSourceSpan;
        target.cameraTargetOffsetAuthored = actor.cameraTargetOffsetAuthored;
        target.cameraTargetOffset = actor.cameraTargetOffset;
        target.cameraSourceFovKeys = actor.cameraSourceFovKeys;
        target.cameraModelId = actor.cameraModelId;
        target.cameraClassifier = actor.cameraClassifier;
        target.cameraBoundMinY = actor.cameraBoundMinY;
        target.cameraBoundMaxY = actor.cameraBoundMaxY;
        target.cameraBoundExtent = actor.cameraBoundExtent;
        target.nativeModel = !actor.nativeObject.empty();
        target.cameraTemplates = &actor.cameraTemplates;
    }
    scene.animatedPart = [this, &rules](int index, int tick, double remainder) {
        return sampleAnimatedPart(index, rules, tick, remainder);
    };
    scene.attackCut = [this](std::size_t index, const battle::MovePresentation& cue, int requested) {
        return attackCameraCut(index, cue, requested);
    };
    return scene;
}

void BattlePresentation::frameCamera(int tick, float aspect, double remainder) {
    const auto rules = rulesState();
    cameraDirector_.frame(rules, tick, aspect, remainder, cameraScene(rules));
    cameraPose_ = cameraDirector_.pose();
}

BattlePresentation::CastAttack BattlePresentation::castAttack(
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

int BattlePresentation::attackCameraCut(std::size_t index, const battle::MovePresentation& cue, int requested) const {
    if (!castEnabled_) return requested;
    const auto attack = castAttack(index, cue);
    const auto& limits = castActors_[index].attackCameraEndSeconds;
    if (const auto found = limits.find(*attack.animation); found != limits.end())
        return std::min(requested, attack.startTick + static_cast<int>(
            std::floor(found->second / attack.playbackRate * 60.0f + 1e-4f)));
    return requested;
}

BattlePresentation::CastMotion BattlePresentation::castMotion(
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

BattlePresentation::CastMotion BattlePresentation::presentedMotion(std::size_t index,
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

void BattlePresentation::draw(IRenderBackend& renderer, int tick, int width, int height,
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
            if (intent.value >= 0) plugins_.rules().queuePotion(plugins_.rules().context, intent.value);
            else plugins_.rules().back(plugins_.rules().context);
            break;
        default: break;
        }
        if (departing()) break;
        const char* menuIssue = plugins_.rules().lastError(plugins_.rules().context);
        require(!menuIssue || !*menuIssue, std::string("Battle menu failed: ") + (menuIssue ? menuIssue : ""));
        const auto before = rulesState();
        plugins_.rules().step(plugins_.rules().context);
        ++rulesTick_;
        const char* issue = plugins_.rules().lastError(plugins_.rules().context);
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
                    plugins_.rules().deferActionCompletion(plugins_.rules().context, static_cast<int>(endTick));
                    const char* holdError = plugins_.rules().lastError(plugins_.rules().context);
                    require(!holdError || !*holdError, std::string("Battle reaction timing failed: ") +
                            (holdError ? holdError : ""));
                }
            }
        cameraDirector_.advance(actionFrame, rulesTick_, cameraScene(actionFrame));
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
                    plugins_.rules().deferActionCompletion(plugins_.rules().context, attack.endTick + 1);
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
                    const auto effectCamera = cameraDirector_.effectPose(
                        actionFrame, 1, position, static_cast<float>(width) / height);
                    require(effectCamera.has_value(), "Missing cached Bite damage camera");
                    yaw = std::atan2(effectCamera->position.x - position.x,
                                     effectCamera->position.z - position.z);
                } else if (confusionAction && castEnabled_) {
                    const auto effectCamera = cameraDirector_.effectPose(
                        actionFrame, phase, position, static_cast<float>(width) / height);
                    require(effectCamera.has_value(), "Missing cached Confusion camera");
                    yaw = std::atan2(effectCamera->position.x - position.x,
                                     effectCamera->position.z - position.z);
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

void BattlePresentation::ensureScope(IRenderBackend& renderer) {
    if (!scope_) {
        scopes_ = dynamic_cast<IWorldResourceScope*>(&renderer);
        require(scopes_ != nullptr, "Managed battle resources required");
        scope_ = scopes_->createWorldResourceScope(256u * 1024u * 1024u);
        require(scope_ != 0, "Could not create battle GPU scope");
    }
    require(dynamic_cast<IWorldResourceScope*>(&renderer) == scopes_,
            "Battle renderer changed without release");
}

void BattlePresentation::prewarm(IRenderBackend& renderer) {
    if (prewarmed_) return;
    BattlePerformance trace("prewarm-battle");
    ensureScope(renderer);
    const auto previousCamera=cameraPose_;
    cameraPose_=arrival_ ? arrival_->camera(0,16.0f/9.0f) : battleFloorCameraPose(0,16.0f/9.0f,glm::vec3(0));
    drawScene(renderer,0,0,640,360,0,true);
    cameraPose_=previousCamera;
    prewarmed_=true;
}

void BattlePresentation::drawScene(IRenderBackend& renderer,int hostTick,int tick,int width,int height,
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
                if (!plugins_.model().render(plugins_.model().context, &frame))
                    throw std::runtime_error(std::string("Native battle Pokemon render failed: ") +
                        plugins_.model().lastError(plugins_.model().context));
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

nlohmann::json BattlePresentation::displayedRulesState() const {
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

void BattlePresentation::drawOverlay(IRenderBackend& renderer, int width, int height) const {
    if (captureWithoutOverlay_) return;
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

nlohmann::json BattlePresentation::imports() const {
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

nlohmann::json BattlePresentation::state(int tick, std::array<int, 4> viewport) const {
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
    const auto& action = usesRules() ? rules.at("current_action") : rules;
    const bool cameraActive = cameraDirector_.active(rules, castEnabled_);
    const auto environment = moveEnvironmentColor(rules, 0);
    nlohmann::json result = {{"tick", tick}, {"phase", cameraDirector_.phase()}, {"viewport", viewport},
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
        result["camera_mode"] = freeCamera_.active() ? "free" : cameraDirector_.phase();
        cameraDirector_.writeState(result);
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
        result["camera_presentation_remainder_seconds"] = cameraPresentationRemainderSeconds_;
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
                          const std::string& requested, const BattlePresentation& preview,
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

} // namespace cyberpunk::battle::presentation
