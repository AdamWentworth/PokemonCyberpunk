#pragma once
#include "engine/camera/ExplorationCamera.h"
#include "engine/collision/CollisionWorld.h"
#include "game/field/WorldMapTravel.h"
#include "game/field/OutskirtStory.h"
#include "game/field/OutskirtInterior.h"
#include <memory>
#include <string>
#include <vector>

namespace cyberpunk::field {
using namespace engine;
struct CourseBox {
    std::string name;
    glm::vec3 center, half;
    float pitch = 0;
    int color = 0;
    bool sensor = false;
};
struct OutskirtEncounterScene {
    glm::vec3 playerSpawn{-2.0f, 0.9f, 3.0f};
    glm::vec3 willieSpawn{-5.0f, 0.9f, 3.0f};
    float willieYawRadians = 0.0f;
    float interactionRadius = 2.0f;
    std::string willieModel;
    std::string willieIdleAnimation;
    std::vector<std::string> collisionMeshNodes;
    std::vector<CourseBox> collisionBoxes;
    camera::ExplorationCameraSettings camera;
    float walkSpeed = 2.0f;
    float runSpeed = 4.5f;
    std::vector<field::WorldMapTravel::ExitEdge> exitEdges;
    std::shared_ptr<const OutskirtStoryDefinition> story;
    std::shared_ptr<const OutskirtInteriorDefinition> interior;
};

camera::ExplorationCameraSettings cameraSettings();
camera::ExplorationCameraSettings configuredCameraSettings(
    camera::ExplorationCameraSettings settings = cameraSettings());
OutskirtEncounterScene loadOutskirtEncounterScene();
void addOutskirtSurfaceCollision(collision::CollisionWorld& world,
                                const std::vector<std::string>& names);
inline constexpr float fixedDelta = 1.0f / 60;
} // namespace cyberpunk::field
