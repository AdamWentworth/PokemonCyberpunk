#pragma once
#include <cassert>
#include "game/field/ExplorationScene.h"
#include "game/field/ExplorationCourse.h"
#include "game/field/StationActorRuntime.h"
#include "game/field/FieldMenu.h"
#include "game/field/WorldMapTravel.h"
#include "game/field/presentation/FieldMenuAudio.h"
#include "game/field/presentation/FieldSummaryModel.h"
#include "game/field/presentation/FieldUiAssets.h"
#include "game/field/OutskirtStory.h"
#include "game/field/OutskirtInterior.h"
#include "engine/input/SdlGameInput.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <optional>

class IRenderBackend;

namespace cyberpunk::field {
using namespace engine;
class ExplorationSession {
public:
    explicit ExplorationSession(std::string caseName = "walk", bool automation = false,
                                camera::ExplorationCameraSettings settings = cameraSettings());
    explicit ExplorationSession(OutskirtEncounterScene scene, bool automation = false);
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
    const StationActorRuntime& placedActors() const { return placedActors_; }
    bool sensorActive() const { return sensorActive_; }
    int ticks() const { return ticks_; }
    int resets() const { return resets_; }
    const std::string& caseName() const { return case_; }
    const camera::ExplorationCameraSettings& settings() const { return rig_.settings(); }
    const OutskirtEncounterScene* encounterScene() const { return encounterScene_ ? &*encounterScene_ : nullptr; }
    void setStationProps(std::vector<StationLayoutPoint> posts) noexcept;
    struct WalkthroughStart { glm::vec3 center; float yaw; };
    std::optional<WalkthroughStart> walkthroughStart(glm::vec3 origin, glm::vec3 end, std::string* error) const;
    bool startWalkthroughAt(WalkthroughStart start, std::string* error);
    bool playerSpawnHasGround() const;
    bool prepareLandscape(const std::optional<engine::scene::LandscapeTerrain>&, collision::ColliderId&, std::string*);
    void discardLandscape(collision::ColliderId);
    void replaceLandscape(std::optional<engine::scene::LandscapeTerrain>, collision::ColliderId, std::string folder);
    void setStationActors(std::vector<StationActor>) noexcept;
    void setStationMeshPaint(std::vector<engine::scene::MeshPaintStamp> paint) noexcept {
        assert(encounterScene_&&encounterScene_->layout);
        encounterScene_->layout->meshPaint=std::move(paint);
    }
    bool prepareBlockout(std::span<const StationActor> actors,std::vector<engine::collision::ColliderId>& out,
                         std::string* error) {
        return StationActorRuntime::prepareBlockout(actors,world_,out,error);
    }
    void discardBlockout(std::span<const engine::collision::ColliderId> colliders) {
        StationActorRuntime::discardBlockout(world_,colliders);
    }
    void replaceBlockout(std::vector<engine::collision::ColliderId> colliders) {
        placedActors_.replaceBlockout(world_,std::move(colliders));
    }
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
    void drawFieldOverlay(IRenderBackend& renderer, int width, int height) const;
    void drawFieldMenuWorld(IRenderBackend& renderer, int width, int height) const;
private:
    ExplorationSession(std::string name, bool automation,
        camera::ExplorationCameraSettings settings, std::optional<OutskirtEncounterScene> scene);
    bool tickInteriorModal();
    bool tickTravel();
    bool tickStory();
    bool tickFieldMenu();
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
    float playerFacing_ = outskirtPlayerStartYawRadians;
    std::unique_ptr<field::WorldMapTravel> travel_;
    std::unique_ptr<field::FieldMenu> fieldMenu_;
    cyberpunk::field::presentation::FieldMenuAudio fieldAudio_;
    mutable cyberpunk::field::presentation::FieldSummaryModel fieldSummaryModel_;
    mutable cyberpunk::field::presentation::FieldUiResources fieldUi_;
    input::InputActions actions_{{128, 32, 32}};
    std::unique_ptr<input::SdlGameInput> input_;
    collision::CollisionWorld world_;
    collision::ColliderId landscapeCollider_;
    StationActorRuntime placedActors_;
    collision::CharacterId playerId_, npcId_;
    collision::CharacterState playerState_, npcState_;
    camera::ExplorationCameraRig rig_;
    struct FollowBlend {
        float outdoorDistance=0, pivot=0, pitch=0, extraFov=0, tilt=0;
    } follow_;
    void stepFollowCamera(camera::ExplorationCameraFrame frame);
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
} // namespace cyberpunk::field
