#include "game/battle/presentation/BattleAssets.h"
#include "game/battle/presentation/BattlePerformance.h"
#include "engine/core/Environment.h"
#include "game/field/presentation/CharacterLodProfile.h"
#include "engine/assets/phlosion/PhlosionCookedModelPackage.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace cyberpunk::battle::presentation {
using namespace engine;
using namespace render::gltf::scene;
namespace fs = std::filesystem;
namespace {
void require(bool passed, const std::string& error) {
    if (!passed) throw std::runtime_error(error);
}
}

bool BattleConstructionInputs::usesStationCharacter(const nlohmann::json& actor) const {
    // Explicit review profiles stay paired with their own cast model.
    return layout && stationWesRoot && !stationWesRoot->empty() &&
           actor.contains("station_character") && actor.value("slot", "") == "ally-trainer" &&
           !actor.contains("hair_motion_profile") && !actor.contains("character_lod_profile");
}

BattleConstructionInputs BattleConstructionInputs::fromEnvironment() {
    BattleConstructionInputs inputs;
    inputs.outdoorProfile = cyberpunk::environment::loadOutdoorProfile(env::get("PHLOSION_OUTDOOR_PROFILE_JSON").value_or(""));
    const auto layoutPath=cyberpunk::field::stationLayoutPath(env::get("PHLOSION_OUTSKIRT_ENCOUNTER_JSON").value_or(""));
    if(!layoutPath.empty()) inputs.layout=cyberpunk::field::StationLayout::load(layoutPath);
    inputs.fieldPath = env::get("PHLOSION_OUTSKIRT_BATTLE_GLB");
    inputs.wesPath = env::get("PHLOSION_OUTSKIRT_WES_GLB");
    inputs.stationWesRoot = env::get("PHLOSION_OUTSKIRT_STATION_WES_ROOT");
    inputs.castScene = env::get("PHLOSION_BATTLE_SCENE_JSON");
    inputs.castRoot = env::get("PHLOSION_BATTLE_CAST_ROOT");
    inputs.pokemonRoot = env::get("PHLOSION_BATTLE_POKEMON_ROOT");
    inputs.modelPlugin = env::get("PHLOSION_BATTLE_POKEMON_PLUGIN");
    inputs.hudAtlas = env::get("PHLOSION_BATTLE_HUD_PNG");
    inputs.vfxPlugin = env::get("PHLOSION_BATTLE_VFX_PLUGIN");
    inputs.automation = env::get("PHLOSION_EXPLORATION_AUTOMATION");
    inputs.captureWithoutOverlay = env::get("PHLOSION_BATTLE_CAPTURE_WITHOUT_OVERLAY");
    inputs.rulesPlugin = env::get("PHLOSION_BATTLE_RULES_PLUGIN");
    inputs.rulesConfig = env::get("PHLOSION_BATTLE_RULES_JSON");
    inputs.portraitRoot = env::get("PHLOSION_BATTLE_PORTRAIT_DIR");
    inputs.battleFontAtlas = env::get("PHLOSION_BATTLE_FONT_PNG");
    inputs.portraitFrameAtlas = env::get("PHLOSION_BATTLE_PORTRAIT_FRAME_PNG");
    inputs.statusDetailAtlas = env::get("PHLOSION_BATTLE_STATUS_DETAILS_PNG");
    inputs.commandFrameAtlas = env::get("PHLOSION_BATTLE_COMMAND_FRAME_PNG");
    inputs.commandFontAtlas = env::get("PHLOSION_BATTLE_COMMAND_FONT_PNG");
    inputs.moveFontAtlas = env::get("PHLOSION_BATTLE_MOVE_FONT_PNG");
    inputs.messageFontAtlas = env::get("PHLOSION_BATTLE_MESSAGE_FONT_PNG");
    inputs.moveTypeAtlas = env::get("PHLOSION_BATTLE_MOVE_TYPE_PNG");
    inputs.skipArrival = env::get("PHLOSION_BATTLE_SKIP_ARRIVAL");
    inputs.vfxLibraryRoot = env::get("PHLOSION_VFX_LIBRARY_ROOT");
    inputs.cameraProbe = env::get("PHLOSION_BATTLE_CAMERA_PROBE");
    inputs.cameraProbeAspect = env::get("PHLOSION_BATTLE_CAMERA_PROBE_ASPECT");
    inputs.automationAction = env::get("PHLOSION_BATTLE_ACTION");
    inputs.automationActionTick = env::get("PHLOSION_BATTLE_ACTION_TICK");
    inputs.captureFastForwardUntil = env::get("PHLOSION_BATTLE_CAPTURE_FAST_FORWARD_UNTIL");
    return inputs;
}

BattleAssets::BattleAssets(const BattleConstructionInputs& inputs,
    BattlePluginResources& plugins, BattleCameraDirector& cameraDirector) {
    const auto fieldPath = inputs.fieldPath;
    const auto wesPath = inputs.wesPath;
    const auto castScene = inputs.castScene;
    const auto castRoot = inputs.castRoot;
    const auto pokemonRoot = inputs.pokemonRoot;
    require(fieldPath && !fieldPath->empty(),
            "Battle preview requires PHLOSION_OUTSKIRT_BATTLE_GLB");
    require(static_cast<bool>(castScene) == static_cast<bool>(castRoot),
            "Battle cast needs both PHLOSION_BATTLE_SCENE_JSON and PHLOSION_BATTLE_CAST_ROOT");
    std::string error;
    { BattlePerformance trace("load-field");
    const bool loadedField = loadGltfSceneAsset(*fieldPath, field_, &error, cyberpunk::environment::outdoorSceneLoadOptions(*fieldPath,inputs.outdoorProfile?&*inputs.outdoorProfile:nullptr));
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
        cameraDirector.configure(document.at("move_camera_sequences"), cameraDocument);
        constexpr std::array<const char*, 6> expectedSlots{
            "ally-left", "ally-right", "opponent-left", "opponent-right",
            "ally-trainer", "opponent-trainer"};
        for (std::size_t index = 0; index < castActors_.size(); ++index) {
            auto& authored = document["actors"][index];
            const bool stationTrainer = inputs.usesStationCharacter(authored);
            const fs::path actorRoot = stationTrainer ? *inputs.stationWesRoot : *castRoot;
            if (stationTrainer) {
                const auto character = authored.at("station_character");
                authored.update(character);
            }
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
            GltfSceneLoadOptions characterLoad;
            if (authored.contains("hair_motion_profile") || authored.contains("character_lod_profile")) {
                require(index == 4 && actor.nativeObject.empty() &&
                        authored.contains("hair_motion_profile") && authored.contains("character_lod_profile"),
                        "Battle hair motion needs both profiles on the ally trainer");
                const auto profilePath = [&](const char* key) {
                    const fs::path relative(authored.at(key).get<std::string>());
                    require(!relative.empty() && !relative.is_absolute() &&
                            std::find(relative.begin(), relative.end(), fs::path("..")) == relative.end(),
                            std::string("Battle character profile must be relative: ") + key);
                    return actorRoot / relative;
                };
                actor.hairMotionProfile = profilePath("hair_motion_profile").string();
                characterLoad = field::presentation::loadCharacterLodProfile(profilePath("character_lod_profile"));
            }
            actor.displayName = authored.at("display_name").get<std::string>();
            const auto position = authored.at("position").get<std::array<float, 3>>();
            const auto placement = inputs.layout ? inputs.layout->battlePlacement() : BattlePlacement{};
            actor.position = placement.point({position[0], position[1], position[2]});
            const auto offset = authored.value("model_offset", std::array<float, 3>{0.0f, 0.0f, 0.0f});
            actor.modelOffset = {offset[0], offset[1], offset[2]};
            actor.yawRadians = glm::radians(authored.at("yaw_degrees").get<float>() + placement.yawDegrees());
            if(inputs.layout) if(const auto* marker=field::stationMarker(inputs.layout->actors,"battle",static_cast<float>(index))) {
                actor.position=marker->position;
                actor.yawRadians=glm::radians(std::get<engine::scene::ActorComponents>(marker->settings).marker->yaw);
            }
            actor.scale = authored.value("scale", 1.0f);
            actor.focusHeight = authored.at("focus_height").get<float>();
            actor.cameraSourceHeightMax = authored.at("camera_source_height_max").get<float>();
            actor.cameraSourceSpan = authored.at("camera_source_span").get<float>();
            actor.cameraTargetNodeName = authored.value("camera_target_node_name", std::string{});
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
                cameraDirector.validateTemplates(actor.cameraTemplates);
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
            actor.faintRecallNodeName=authored.value("faint_recall_node_name",std::string{});
            if (const auto target = authored.find("camera_target_offset");
                target != authored.end()) {
                require(target->is_array() && target->size() == 3,
                        "Invalid battle camera target offset");
                actor.cameraTargetOffset = placement.direction({(*target)[0].get<float>(),
                    (*target)[1].get<float>(), (*target)[2].get<float>()});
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

            if (authored.contains("cry_file")) {
                const fs::path relative(authored.at("cry_file").get<std::string>());
                require(index<4 && pokemonRoot && !relative.empty() && !relative.is_absolute() &&
                    std::find(relative.begin(),relative.end(),fs::path(".."))==relative.end(),
                    "Pokemon cry must be relative to the prepared project root");
                actor.cryFile=(fs::path(*pokemonRoot)/relative).string();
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
                const auto path = (actorRoot / relative).string();
                require(loadGltfSceneAsset(path, castModels_[index], &error, characterLoad), error);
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
                const bool namedTrainerTarget = index >= 4 && !actor.cameraTargetNodeName.empty();
                const auto& targetName = namedTrainerTarget ? actor.cameraTargetNodeName : partName;
                const auto& nodes = castModels_[index]->nodes;
                const auto part = std::find_if(nodes.begin(), nodes.end(),
                    [&](const auto& node) {
                        return node.name == targetName ||
                               (!namedTrainerTarget && node.name.starts_with(partName + "_"));
                    });
                require(part != nodes.end(), "Missing idle camera target part " + targetName);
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
            const auto pluginPath = inputs.modelPlugin;
            require(pluginPath && !pluginPath->empty(),
                    "Native battle Pokemon need PHLOSION_BATTLE_POKEMON_PLUGIN");
            plugins.loadModel(*pluginPath);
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
}

void BattleAssets::prepareArrivalBindings() {
    for (std::size_t i=0;i<2;++i) {
        const auto& model=*castModels_[i+4];
        const std::string node=i==0?"Bone_44":"Bone_20";
        const auto found=std::find(model.nodeNames.begin(),model.nodeNames.end(),node);
        require(found!=model.nodeNames.end(), "Missing trainer held-ball attachment: " + node);
        require(model.animations.size()>2, "Missing trainer throw clip");
        heldBallNodes_[i]=static_cast<int>(found-model.nodeNames.begin());
    }
}

void BattleAssets::swapPlayerActors() {
    std::swap(castActors_[0], castActors_[1]);
    // Slot transforms belong to the field; model and camera anatomy follow the Pokemon.
    std::swap(castActors_[0].position, castActors_[1].position);
    std::swap(castActors_[0].yawRadians, castActors_[1].yawRadians);
    std::swap(castActors_[0].slot, castActors_[1].slot);
    std::swap(castModels_[0], castModels_[1]);
    std::swap(castIdleClips_[0], castIdleClips_[1]);
}

nlohmann::json BattleAssets::imports() const {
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
} // namespace cyberpunk::battle::presentation
