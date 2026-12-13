#include "game/field/ExplorationScene.h"
#include "engine/core/Environment.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <unordered_set>

namespace cyberpunk::field {
namespace {
void require(bool ok, const std::string& error) { if (!ok) throw std::runtime_error(error); }

void loadCharacterPrefab(CharacterPrefab& prefab, const std::filesystem::path& path,
    bool player, const CharacterPrefabEdit* edit) {
    std::ifstream file(path, std::ios::binary);
    require(bool(file), "Cannot read character prefab: " + path.string());
    const std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    prefab.path = path;
    prefab.bytes = edit && edit->original.path == path ? edit->replacement : bytes;
    const auto json = nlohmann::json::parse(prefab.bytes);
    require(json.at("schema") == "phlosion-character-prefab-v1", "Unexpected character prefab schema");
    prefab.name = json.at("name").get<std::string>();
    require(!prefab.name.empty(), "Character prefab needs a name");
    if (!player) {
        prefab.model = json.at("model").get<std::string>();
        prefab.idleAnimation = json.at("idle_animation").get<std::string>();
        const std::filesystem::path model(prefab.model);
        require(!model.empty() && !model.has_root_path() && !prefab.idleAnimation.empty() &&
            std::ranges::find(model, std::filesystem::path("..")) == model.end(),
            "Character prefab needs a cast-relative model and idle animation");
    }
    const auto& overrides = json.at("defaults");
    require(overrides.is_object(), "Character prefab defaults must be an object");
    applyCharacterOverrides(prefab.defaults, prefab.interactionRadius, overrides.get<CharacterOverrides>(), player);
}
}
OutskirtSceneInputs OutskirtSceneInputs::fromEnvironment() {
    return {env::get("PHLOSION_OUTSKIRT_ENCOUNTER_JSON").value_or(""),
        env::get("PHLOSION_OUTSKIRT_ENVIRONMENT_GLB").value_or(""),
        env::get("PHLOSION_BATTLE_CAST_ROOT").value_or(""),
        env::get("PHLOSION_OUTDOOR_PROFILE_JSON").value_or(""),
        env::get("PHLOSION_OUTSKIRT_STORY_JSON").value_or(""),
        env::get("PHLOSION_OUTSKIRT_STORY_ROOT").value_or(""),
        env::get("PHLOSION_OUTSKIRT_INTERIOR_JSON").value_or(""),
        env::get("PHLOSION_OUTSKIRT_INTERIOR_ROOT").value_or(""),
        env::get("PHLOSION_OUTSKIRT_CHARACTER_PREFAB_ROOT").value_or(""), {}};
}
OutskirtEncounterScene loadOutskirtEncounterScene(const OutskirtSceneInputs& inputs,const StationLayout* unsavedLayout,
    const CharacterPrefabEdit* unsavedPrefab) {
    require(!inputs.encounter.empty(), "Outskirt encounter requires a scene path");
    std::ifstream file(inputs.encounter);
    require(bool(file), "Cannot read Outskirt encounter scene: " + inputs.encounter);
    const auto scene = nlohmann::json::parse(file);
    require(scene.at("schema") == "pokemon-cyberpunk-outskirt-encounter-v4", "Unexpected Outskirt encounter schema");
    OutskirtEncounterScene result;
    result.environmentPath = inputs.environment;
    result.outdoorProfile = cyberpunk::environment::loadOutdoorProfile(inputs.profile);
    auto position = [](const nlohmann::json& value) {
        require(value.is_array() && value.size() == 3, "Encounter position needs three coordinates");
        return glm::vec3(value[0].get<float>(), value[1].get<float>(), value[2].get<float>());
    };
    result.playerSpawn = position(scene.at("wes_spawn"));
    result.willieSpawn = position(scene.at("willie_spawn"));
    result.willieYawRadians = glm::radians(scene.at("willie_yaw_degrees").get<float>());
    result.interactionRadius = scene.at("interaction_radius").get<float>();
    const auto& boundary = scene.at("exit_boundary");
    require(boundary.at("edges").is_array(), "Outskirt exit edges must be an array");
    for (const auto& edge : boundary.at("edges")) {
        require(edge.is_array() && edge.size()==2 && edge[0].is_array() && edge[0].size()==2 &&
                edge[1].is_array() && edge[1].size()==2, "Outskirt exit edge needs two X/Z points");
        result.exitEdges.push_back({{edge[0][0].get<float>(),edge[0][1].get<float>()},
                                   {edge[1][0].get<float>(),edge[1][1].get<float>()}});
    }
    const auto layoutPath=inputs.layoutOverride.empty() ? stationLayoutPath(inputs.encounter) : inputs.layoutOverride;
    require(!unsavedLayout||!layoutPath.empty(), "The active location no longer has a station layout");
    if(!layoutPath.empty()) {
        if(unsavedLayout) unsavedLayout->validate();
        result.layout=unsavedLayout?*unsavedLayout:StationLayout::load(layoutPath);
        result.layoutPath=layoutPath.string();
        result.playerSpawn=result.layout->playerSpawn();result.willieSpawn=result.layout->willieSpawn();
        result.playerYawRadians=glm::radians(result.layout->playerStart.yawDegrees);
        result.exitEdges=result.layout->exits();
    }
    if(!result.authoredOnly()) field::WorldMapTravel validateBoundary(result.exitEdges);
    result.willieModel = scene.at("willie_model").get<std::string>();
    result.willieIdleAnimation = scene.at("willie_idle_animation").get<std::string>();
    const auto& camera = scene.at("camera");
    auto& view = result.player.camera;
    view = cameraSettings();
    view.pivotOffset = position(camera.at("pivot_offset"));
    view.desiredDistance = camera.at("distance").get<float>();
    view.initialPitchRadians = camera.at("pitch_radians").get<float>();
    view.initialYawRadians = camera.at("yaw_radians").get<float>();
    view.followHalfLifeSeconds = camera.at("follow_half_life_seconds").get<float>();
    view.farPlane = camera.at("far_plane").get<float>();
    const auto& locomotion = scene.at("locomotion");
    auto& movement=result.player.controller;
    movement.walkSpeed = locomotion.at("walk_speed").get<float>();
    movement.runSpeed = locomotion.at("run_speed").get<float>();
    result.playerPrefab.defaults = result.player;
    result.playerPrefab.interactionRadius = result.interactionRadius;
    if (!inputs.characterPrefabs.empty()) {
        const std::filesystem::path prefabs(inputs.characterPrefabs);
        loadCharacterPrefab(result.playerPrefab, prefabs / "wes.character.json", true, unsavedPrefab);
        loadCharacterPrefab(result.williePrefab, prefabs / "willie.character.json", false, unsavedPrefab);
        result.willieModel = result.williePrefab.model;
        result.willieIdleAnimation = result.williePrefab.idleAnimation;
    }

    if(result.authoredOnly()) {
        result.player={};
        result.player.camera=cameraSettings();
    } else result.player=result.playerPrefab.defaults;
    result.player.camera = configuredCameraSettings(result.player.camera);
    result.interactionRadius = result.playerPrefab.interactionRadius;
    result.willie = result.williePrefab.defaults;
    const CharacterOverrides noOverrides;
    applyCharacterOverrides(result.player, result.interactionRadius,
        result.layout ? result.layout->wesOverrides : noOverrides, true);
    applyCharacterOverrides(result.willie, result.interactionRadius,
        result.layout ? result.layout->willieOverrides : noOverrides, false);
    const float heightChange = result.player.capsuleHalfHeight - .9f;
    const float willieHeightChange = result.willie.capsuleHalfHeight - .9f;
    result.playerSpawn.y += heightChange;
    result.willieSpawn.y += willieHeightChange;
    if(!result.authoredOnly()) {
        const auto& collision = scene.at("collision");
        const auto& meshNodes = collision.at("mesh_nodes");
        require(meshNodes.is_array() && !meshNodes.empty(), "Outskirt collision needs mesh nodes");
        std::unordered_set<std::string> names;
        for (const auto& value : meshNodes) {
            const auto name = value.get<std::string>();
            require(!name.empty() && names.insert(name).second,
                    "Outskirt collision mesh names must be unique");
            result.collisionMeshNodes.push_back(name);
        }
        const auto& boxes = collision.at("boxes");
        require(boxes.is_array(), "Outskirt collision boxes must be an array");
        for (const auto& value : boxes) {
            CourseBox box;
            box.name = value.at("name").get<std::string>();
            box.center = position(value.at("center"));
            box.half = position(value.at("half_extents"));
            box.pitch = glm::radians(value.value("pitch_degrees", 0.0f));
            box.yaw = glm::radians(value.value("yaw_degrees", 0.0f));
            box.sensor = value.value("sensor", false);
            require(!box.name.empty() && names.insert(box.name).second,
                    "Outskirt collision names must be unique");
            require(std::isfinite(box.center.x) && std::isfinite(box.center.y) &&
                    std::isfinite(box.center.z) && std::isfinite(box.half.x) &&
                    std::isfinite(box.half.y) && std::isfinite(box.half.z) &&
                    std::isfinite(box.pitch) && std::isfinite(box.yaw) && glm::all(glm::greaterThan(box.half, glm::vec3(0))),
                    "Invalid Outskirt collision box");
            result.collisionBoxes.push_back(box);
        }
    }
    require(std::isfinite(result.interactionRadius) && result.interactionRadius > 0.5f && result.interactionRadius < 5.0f,
            "Invalid Outskirt interaction radius");
    require(std::isfinite(result.playerSpawn.x) && std::isfinite(result.playerSpawn.y) && std::isfinite(result.playerSpawn.z) &&
            std::isfinite(result.willieSpawn.x) && std::isfinite(result.willieSpawn.y) && std::isfinite(result.willieSpawn.z) &&
            std::isfinite(result.willieYawRadians), "Invalid Outskirt placement");
    require(!inputs.castRoot.empty(), "Outskirt encounter requires a cast root");
    result.willieModel = inputs.castRoot + "/" + result.willieModel;
    if (!inputs.story.empty()) {
        require(!inputs.storyRoot.empty(), "Outskirt story requires a content root");
        result.story = loadOutskirtStory(inputs.story, inputs.storyRoot);
        result.playerSpawn = result.story->wesSpawn + glm::vec3(0,heightChange,0);
        result.playerYawRadians = outskirtPlayerStartYawRadians;
        result.willieSpawn = result.story->willieSpawn + glm::vec3(0,willieHeightChange,0);
        result.willieYawRadians = result.story->willieYaw;
    }
    if(result.layout&&!result.story) {
        const auto& actors=result.layout->actors;
        if(const auto* start=stationMarker(actors,"player")) {
            result.playerSpawn=start->position+glm::vec3(0,heightChange,0);
            result.playerYawRadians=glm::radians(std::get<engine::scene::ActorComponents>(start->settings).marker->yaw);
        }
        if(const auto* start=stationMarker(actors,"npc")) {
            result.willieSpawn=start->position+glm::vec3(0,willieHeightChange,0);
            result.willieYawRadians=glm::radians(std::get<engine::scene::ActorComponents>(start->settings).marker->yaw);
        }
        const auto pawn=std::ranges::find_if(actors,[](const StationActor& actor) {
            const auto* c=std::get_if<engine::scene::ActorComponents>(&actor.settings);
            return actor.enabled&&c&&c->character&&c->character->autoPossess;
        });
        if(pawn!=actors.end()) {
            const auto& character=*std::get<engine::scene::ActorComponents>(pawn->settings).character;
            result.placedPlayerPawn=pawn->id;
            result.player.capsuleHalfHeight=character.capsuleHalfHeight;
            result.player.controller.radius=character.capsuleRadius;
            result.player.controller.cylinderHalfHeight=character.capsuleHalfHeight-character.capsuleRadius;
            result.player.controller.walkSpeed=character.walkSpeed;
            result.player.controller.runSpeed=character.runSpeed;
            result.playerSpawn=pawn->position+glm::vec3(0,character.capsuleHalfHeight,0);
            result.playerYawRadians=glm::radians(character.yaw);
        }
    }
    if (!inputs.interior.empty()) {
        require(!inputs.interiorRoot.empty(), "Outskirt interior requires a content root");
        result.interior = loadOutskirtInterior(inputs.interior,inputs.interiorRoot);
    } else if (result.layout && !result.authoredOnly()) {
        result.standResidents = loadStandResidents(result.layout->actors,
            engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT));
    }
    for (const auto& edge : result.exitEdges) {
        const auto delta = edge.to-edge.from;
        const glm::vec2 spawn(result.playerSpawn.x,result.playerSpawn.z);
        const float t = std::clamp(glm::dot(spawn-edge.from,delta)/glm::dot(delta,delta),0.0f,1.0f);
        require(glm::length(spawn-(edge.from+t*delta)) > .5f, "Outskirt spawn too close to an exit");
    }
    return result;
}
void addOutskirtSurfaceCollision(collision::CollisionWorld& world,
                                 const std::vector<std::string>& names, const std::string& environmentPath, const environment::OutdoorProfile* profile) {
    using namespace render::gltf::scene;
    const auto path = environmentPath.empty() ? env::get("PHLOSION_OUTSKIRT_ENVIRONMENT_GLB") : std::optional<std::string>(environmentPath);
    require(path && !path->empty(), "Outskirt collision requires PHLOSION_OUTSKIRT_ENVIRONMENT_GLB");
    std::shared_ptr<const GltfSceneAsset> asset;
    std::string error;
    const bool loaded = loadGltfSceneAsset(*path, asset, &error,environment::outdoorSceneLoadOptions(*path,profile));
    require(loaded, error);
    GltfScenePose pose;
    const bool sampled = sampleGltfScenePose(asset, 0, kBindPoseClip, pose, &error);
    require(sampled, error);
    for (std::size_t meshIndex = 0; meshIndex < names.size(); ++meshIndex) {
        const GltfScenePrimitive* selected = nullptr;
        for (const auto& primitive : asset->primitives) {
            if (asset->nodes.at(static_cast<std::size_t>(primitive.nodeIndex)).name == names[meshIndex]) {
                require(selected == nullptr, "duplicate Outskirt collision node: " + names[meshIndex]);
                selected = &primitive;
            }
        }
        require(selected != nullptr, "missing Outskirt collision node: " + names[meshIndex]);
        const glm::mat4& transform = pose.global.at(static_cast<std::size_t>(selected->nodeIndex));
        std::vector<glm::vec3> vertices;
        vertices.reserve(selected->vertices.size());
        for (const auto& vertex : selected->vertices)
            vertices.emplace_back(transform * glm::vec4(vertex.x, vertex.y, vertex.z, 1.0f));
        std::vector<std::uint32_t> indices;
        indices.reserve(selected->indices.size());
        std::size_t degenerate = 0;
        for (std::size_t index = 0; index < selected->indices.size(); index += 3) {
            const auto a = selected->indices[index];
            const auto b = selected->indices[index + 1];
            const auto c = selected->indices[index + 2];
            const glm::vec3 cross = glm::cross(vertices[b] - vertices[a], vertices[c] - vertices[a]);
            if (glm::dot(cross, cross) <= 1.0e-12f) {
                ++degenerate;
                continue;
            }
            indices.insert(indices.end(), {a, b, c});
        }
        require(!indices.empty() && degenerate * 10 <= selected->indices.size() / 3,
                names[meshIndex] + ": excessive degenerate collision triangles (" +
                std::to_string(degenerate) + ")");
        collision::StaticColliderDesc desc;
        desc.userData = meshIndex + 1;
        collision::ColliderId collider;
        const bool added = world.addTriangleMesh(desc, vertices, indices, collider, &error);
        require(added, names[meshIndex] + ": " + error);
    }
}
camera::ExplorationCameraSettings cameraSettings() {
    camera::ExplorationCameraSettings s; s.pivotOffset = {0,.45f,0}; s.desiredDistance = 7;
    s.initialPitchRadians = .48f; s.followHalfLifeSeconds = .08f; s.farPlane = 100; return s;
}
camera::ExplorationCameraSettings configuredCameraSettings(camera::ExplorationCameraSettings settings) {
    auto read=[](const char* name,float& out){if(const auto value=env::get(name);value&&!value->empty()){
        std::size_t consumed=0;out=std::stof(*value,&consumed);if(consumed!=value->size()||!std::isfinite(out))throw std::runtime_error(std::string("Invalid camera setting: ")+name);
    }};
    read("PHLOSION_EXPLORATION_CAMERA_DISTANCE",settings.desiredDistance);
    read("PHLOSION_EXPLORATION_CAMERA_PITCH",settings.initialPitchRadians);
    read("PHLOSION_EXPLORATION_CAMERA_YAW",settings.initialYawRadians);
    read("PHLOSION_EXPLORATION_CAMERA_FOV",settings.verticalFovDegrees);
    return settings;
}
} // namespace cyberpunk::field
