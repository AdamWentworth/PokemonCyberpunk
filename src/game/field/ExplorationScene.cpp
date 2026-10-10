#include "game/field/ExplorationScene.h"
#include "engine/core/Environment.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <unordered_set>

namespace cyberpunk::field {
namespace {
void require(bool ok, const std::string& error) { if (!ok) throw std::runtime_error(error); }
}
OutskirtEncounterScene loadOutskirtEncounterScene() {
    const auto path = env::get("PHLOSION_OUTSKIRT_ENCOUNTER_JSON");
    require(path && !path->empty(), "Outskirt encounter requires PHLOSION_OUTSKIRT_ENCOUNTER_JSON");
    std::ifstream file(*path);
    require(bool(file), "Cannot read Outskirt encounter scene: " + *path);
    const auto scene = nlohmann::json::parse(file);
    require(scene.at("schema") == "pokemon-cyberpunk-outskirt-encounter-v4", "Unexpected Outskirt encounter schema");
    OutskirtEncounterScene result;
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
    field::WorldMapTravel validateBoundary(result.exitEdges);
    result.willieModel = scene.at("willie_model").get<std::string>();
    result.willieIdleAnimation = scene.at("willie_idle_animation").get<std::string>();
    const auto& camera = scene.at("camera");
    result.camera = cameraSettings();
    result.camera.pivotOffset = position(camera.at("pivot_offset"));
    result.camera.desiredDistance = camera.at("distance").get<float>();
    result.camera.initialPitchRadians = camera.at("pitch_radians").get<float>();
    result.camera.initialYawRadians = camera.at("yaw_radians").get<float>();
    result.camera.followHalfLifeSeconds = camera.at("follow_half_life_seconds").get<float>();
    result.camera.farPlane = camera.at("far_plane").get<float>();
    const auto& locomotion = scene.at("locomotion");
    result.walkSpeed = locomotion.at("walk_speed").get<float>();
    result.runSpeed = locomotion.at("run_speed").get<float>();
    require(std::isfinite(result.walkSpeed) && std::isfinite(result.runSpeed) &&
            result.walkSpeed > 0.0f && result.runSpeed > result.walkSpeed,
            "Invalid Outskirt locomotion speeds");
    require(std::isfinite(result.camera.pivotOffset.x) &&
            std::isfinite(result.camera.pivotOffset.y) &&
            std::isfinite(result.camera.pivotOffset.z), "Invalid Outskirt camera pivot");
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
        box.sensor = value.value("sensor", false);
        require(!box.name.empty() && names.insert(box.name).second,
                "Outskirt collision names must be unique");
        require(std::isfinite(box.center.x) && std::isfinite(box.center.y) &&
                std::isfinite(box.center.z) && std::isfinite(box.half.x) &&
                std::isfinite(box.half.y) && std::isfinite(box.half.z) &&
                std::isfinite(box.pitch) && glm::all(glm::greaterThan(box.half, glm::vec3(0))),
                "Invalid Outskirt collision box");
        result.collisionBoxes.push_back(box);
    }
    require(std::isfinite(result.interactionRadius) && result.interactionRadius > 0.5f && result.interactionRadius < 5.0f,
            "Invalid Outskirt interaction radius");
    require(std::isfinite(result.playerSpawn.x) && std::isfinite(result.playerSpawn.y) && std::isfinite(result.playerSpawn.z) &&
            std::isfinite(result.willieSpawn.x) && std::isfinite(result.willieSpawn.y) && std::isfinite(result.willieSpawn.z) &&
            std::isfinite(result.willieYawRadians), "Invalid Outskirt placement");
    const auto root = env::get("PHLOSION_BATTLE_CAST_ROOT");
    require(root && !root->empty(), "Outskirt encounter requires PHLOSION_BATTLE_CAST_ROOT");
    result.willieModel = *root + "/" + result.willieModel;
    if (const auto story = env::get("PHLOSION_OUTSKIRT_STORY_JSON"); story && !story->empty()) {
        const auto depot = env::get("PHLOSION_OUTSKIRT_STORY_ROOT");
        require(depot && !depot->empty(), "Outskirt story requires PHLOSION_OUTSKIRT_STORY_ROOT");
        result.story = loadOutskirtStory(*story, *depot);
        result.playerSpawn = result.story->wesSpawn;
        result.willieSpawn = result.story->willieSpawn;
        result.willieYawRadians = result.story->willieYaw;
    }
    if (const auto interior = env::get("PHLOSION_OUTSKIRT_INTERIOR_JSON"); interior && !interior->empty()) {
        const auto depot = env::get("PHLOSION_OUTSKIRT_INTERIOR_ROOT");
        require(depot && !depot->empty(), "Outskirt interior requires PHLOSION_OUTSKIRT_INTERIOR_ROOT");
        result.interior = loadOutskirtInterior(*interior,*depot);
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
                                 const std::vector<std::string>& names) {
    using namespace render::gltf::scene;
    const auto path = env::get("PHLOSION_OUTSKIRT_ENVIRONMENT_GLB");
    require(path && !path->empty(), "Outskirt collision requires PHLOSION_OUTSKIRT_ENVIRONMENT_GLB");
    std::shared_ptr<const GltfSceneAsset> asset;
    std::string error;
    const bool loaded = loadGltfSceneAsset(*path, asset, &error);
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
    return settings;
}
} // namespace cyberpunk::field
