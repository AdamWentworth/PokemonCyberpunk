#pragma once
#include "engine/camera/ExplorationCamera.h"
#include "game/field/FieldMenu.h"
#include "game/field/WorldMapTravel.h"
#include "game/field/presentation/FieldMenuAudio.h"
#include "game/field/presentation/FieldSummaryModel.h"
#include "game/field/OutskirtStory.h"
#include "game/field/OutskirtInterior.h"
#include "engine/input/SdlGameInput.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <optional>

class IRenderBackend;

namespace cyberpunk::field {
using namespace engine;
struct CourseBox {
    std::string name;
    glm::vec3 center, half;
    float pitch = 0;
    int color = 0;
    bool sensor = false;
};
const std::vector<CourseBox>& course();
const std::vector<std::string>& cases();
const std::vector<std::string>& supplementalCases();
glm::vec3 caseSpawn(const std::string& name);
camera::ExplorationCameraSettings cameraSettings();
camera::ExplorationCameraSettings configuredCameraSettings(
    camera::ExplorationCameraSettings settings = cameraSettings());
inline constexpr int targetTick = 120;
inline constexpr float fixedDelta = 1.0f / 60;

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

class ExplorationSession {
public:
    explicit ExplorationSession(std::string caseName = "walk", bool automation = false,
                                camera::ExplorationCameraSettings settings = cameraSettings());
    void begin(const engine::editor::EditorSdlGameInputContext& context);
    void event(const engine::editor::EditorSdlGameInputContext& context, const SDL_Event& event);
    void end(const engine::editor::EditorSdlGameInputContext& context);
    void tick();
    void reset(bool safe = true);
    void resetOpening();
    nlohmann::json state() const;
    void setTrace(const std::string& path);
    const collision::CharacterState& player() const { return playerState_; }
    const collision::CharacterState& npc() const { return npcState_; }
    const camera::ExplorationCameraPose& cameraPose() const { return pose_; }
    bool sensorActive() const { return sensorActive_; }
    int ticks() const { return ticks_; }
    int resets() const { return resets_; }
    const std::string& caseName() const { return case_; }
    const camera::ExplorationCameraSettings& settings() const { return rig_.settings(); }
    const OutskirtEncounterScene* encounterScene() const { return encounterScene_ ? &*encounterScene_ : nullptr; }
    float requestedMotionAmount() const { return requestedMotionAmount_; }
    bool canInteract() const;
    bool takeEncounterRequest();
    void suspendInput();
    std::optional<SDL_JoystickID> selectedControllerInstance() const;
    field::FieldMenu* fieldMenu() const { return fieldMenu_.get(); }
    const OutskirtStory* story() const { return story_.get(); }
    const OutskirtInterior* interior() const { return interior_.get(); }
    bool indoors() const { return interior_ && interior_->inside(); }
    float playerFacing() const { return playerFacing_; }
    void drawFieldMenu(IRenderBackend& renderer, int width, int height) const;
    void drawFieldMenuWorld(IRenderBackend& renderer, int width, int height) const;
private:
    void record(const char* kind);
    void npcTick();
    void placeAtDoor();
    collision::CollisionWorld& activeWorld() { return indoors() ? *interiorWorld_ : world_; }
    collision::CharacterId activePlayer() const { return indoors() ? interiorPlayerId_ : playerId_; }
    input::ActionState action(const char* name) const;
    std::string case_;
    bool automation_;
    std::optional<OutskirtEncounterScene> encounterScene_;
    std::unique_ptr<OutskirtStory> story_;
    std::unique_ptr<OutskirtInterior> interior_;
    std::unique_ptr<collision::CollisionWorld> interiorWorld_;
    std::unique_ptr<camera::ExplorationCameraRig> interiorRig_;
    collision::CharacterId interiorPlayerId_;
    float playerFacing_ = 0;
    std::unique_ptr<field::WorldMapTravel> travel_;
    std::unique_ptr<field::FieldMenu> fieldMenu_;
    cyberpunk::field::presentation::FieldMenuAudio fieldAudio_;
    mutable cyberpunk::field::presentation::FieldSummaryModel fieldSummaryModel_;
    input::InputActions actions_{{128, 32, 32}};
    std::unique_ptr<input::SdlGameInput> input_;
    collision::CollisionWorld world_;
    collision::CharacterId playerId_, npcId_;
    collision::CharacterState playerState_, npcState_;
    camera::ExplorationCameraRig rig_;
    camera::ExplorationCameraPose pose_;
    engine::editor::EditorSdlGameInputContext context_;
    int ticks_ = 0, resets_ = 0, npcBlocked_ = 0, npcRetries_ = 0, npcStall_ = 0, npcWait_ = 0;
    int inputFrames_ = 0;
    int enters_ = 0, stays_ = 0, exits_ = 0;
    bool sensorActive_ = false;
    bool encounterRequested_ = false;
    float requestedMotionAmount_ = 0.0f;
    glm::vec2 appliedMove_{0.0f};
    bool appliedRun_ = false;
    float aspect_ = 16.0f / 9;
    std::ofstream trace_;
};
nlohmann::json replayScript(const std::string& name);
} // namespace cyberpunk::field
