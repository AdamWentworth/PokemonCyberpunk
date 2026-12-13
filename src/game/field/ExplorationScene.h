#pragma once
#include "engine/camera/ExplorationCamera.h"
#include "engine/collision/CollisionWorld.h"
#include "game/field/CharacterPrefab.h"
#include "game/field/WorldMapTravel.h"
#include "game/field/StationLayout.h"
#include "game/field/OutskirtStory.h"
#include "game/field/OutskirtInterior.h"
#include "game/environment/OutdoorProfile.h"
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
    float yaw = 0;
};
struct OutskirtEncounterScene {
    std::string environmentPath;
    std::optional<StationLayout> layout;
    std::string layoutPath;
    bool authoredOnly() const { return layout && layout->authoredOnly; }
    std::optional<cyberpunk::environment::OutdoorProfile> outdoorProfile;
    glm::vec3 playerSpawn{-2.0f, 0.9f, 3.0f};
    glm::vec3 willieSpawn{-5.0f, 0.9f, 3.0f};
    float playerYawRadians = 0.0f;
    float willieYawRadians = 0.0f;
    float interactionRadius = 2.0f;
    std::string placedPlayerPawn;
    std::string willieModel;
    std::string willieIdleAnimation;
    std::vector<std::string> collisionMeshNodes;
    std::vector<CourseBox> collisionBoxes;
    engine::character::CharacterTuning player, willie;
    CharacterPrefab playerPrefab, williePrefab;
    std::vector<field::WorldMapTravel::ExitEdge> exitEdges;
    std::shared_ptr<const OutskirtStoryDefinition> story;
    std::shared_ptr<const OutskirtInteriorDefinition> interior;
    std::shared_ptr<const OutskirtInteriorDefinition> standResidents;
    const OutskirtInteriorDefinition* residentScene() const {
        return interior ? interior.get() : standResidents.get();
    }
};

camera::ExplorationCameraSettings cameraSettings();
camera::ExplorationCameraSettings configuredCameraSettings(
    camera::ExplorationCameraSettings settings = cameraSettings());
struct OutskirtSceneInputs {
    std::string encounter, environment, castRoot, profile, story, storyRoot, interior, interiorRoot, characterPrefabs;
    std::filesystem::path layoutOverride;
    static OutskirtSceneInputs fromEnvironment();
};
OutskirtEncounterScene loadOutskirtEncounterScene(const OutskirtSceneInputs& = OutskirtSceneInputs::fromEnvironment(),
                                                const StationLayout* unsavedLayout = nullptr, const CharacterPrefabEdit* unsavedPrefab = nullptr);
void addOutskirtSurfaceCollision(collision::CollisionWorld& world,
                                const std::vector<std::string>& names, const std::string& environmentPath = {}, const environment::OutdoorProfile* profile = nullptr);
inline constexpr float outskirtPlayerStartYawRadians = 0.0f;
inline constexpr double fixedDeltaSeconds = 1.0 / 60.0;
inline constexpr float fixedDelta = static_cast<float>(fixedDeltaSeconds);
} // namespace cyberpunk::field
