#include "game/field/ExplorationSession.h"
#include "game/field/OutskirtLocomotion.h"
#include "game/field/presentation/FieldMenuOverlay.h"
#include "game/field/presentation/DialogueOverlay.h"
#include "game/field/presentation/WorldMapOverlay.h"
#include "engine/core/Environment.h"
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <array>
#include <cassert>
#include <fstream>
#include <stdexcept>
#include <unordered_set>

namespace cyberpunk::field {
namespace {
void require(bool ok, const std::string& error) { if (!ok) throw std::runtime_error(error); }
nlohmann::json vec(glm::vec3 v) { return {v.x, v.y, v.z}; }
}
ExplorationSession::ExplorationSession(std::string name, bool automation, camera::ExplorationCameraSettings settings)
    : ExplorationSession(name, automation, settings, name == "outskirt-encounter" ?
        std::optional<OutskirtEncounterScene>(loadOutskirtEncounterScene()) : std::nullopt) {}

ExplorationSession::ExplorationSession(OutskirtEncounterScene scene, bool automation)
    : ExplorationSession("outskirt-encounter", automation, cameraSettings(), std::move(scene)) {}

ExplorationSession::ExplorationSession(std::string name, bool automation,
    camera::ExplorationCameraSettings settings, std::optional<OutskirtEncounterScene> scene)
    : case_(std::move(name)), automation_(automation), encounterScene_(std::move(scene)),
      rig_(encounterScene_ ? encounterScene_->player.camera : settings) {
    using namespace input;
    std::string error;
    require(actions_.define({"move", ActionKind::Axis2D, {KeyBinding{InputEvent::Key::W,{0,-1}},
        KeyBinding{InputEvent::Key::S,{0,1}},KeyBinding{InputEvent::Key::A,{-1,0}},KeyBinding{InputEvent::Key::D,{1,0}},StickBinding{GamepadStick::Left}}}, &error),error);
    require(actions_.define({"keyboard_move", ActionKind::Axis2D, {KeyBinding{InputEvent::Key::W,{0,-1}},
        KeyBinding{InputEvent::Key::S,{0,1}},KeyBinding{InputEvent::Key::A,{-1,0}},KeyBinding{InputEvent::Key::D,{1,0}}}}, &error),error);
    require(actions_.define({"stick_move", ActionKind::Axis2D, {StickBinding{GamepadStick::Left}}}, &error),error);
    require(actions_.define({"run", ActionKind::Button, {KeyBinding{InputEvent::Key::LShift},ButtonBinding{GamepadButton::LeftStick}}},&error),error);
    require(actions_.define({"reset", ActionKind::Button,{KeyBinding{InputEvent::Key::R},ButtonBinding{GamepadButton::Back}}},&error),error);
    require(actions_.define({"interact", ActionKind::Button,{KeyBinding{InputEvent::Key::E},ButtonBinding{GamepadButton::South}}},&error),error);
    require(actions_.define({"look", ActionKind::Axis2D,{StickBinding{GamepadStick::Right}}},&error),error);
    require(actions_.define({"zoom", ActionKind::Axis1D,{ButtonBinding{GamepadButton::LeftShoulder,{-1,0}},ButtonBinding{GamepadButton::RightShoulder,{1,0}}}},&error),error);
    require(actions_.define({"ui.move", ActionKind::Axis2D, {
        KeyBinding{InputEvent::Key::Up,{0,-1}}, KeyBinding{InputEvent::Key::Down,{0,1}},
        KeyBinding{InputEvent::Key::Left,{-1,0}}, KeyBinding{InputEvent::Key::Right,{1,0}},
        ButtonBinding{GamepadButton::DpadUp,{0,-1}}, ButtonBinding{GamepadButton::DpadDown,{0,1}},
        ButtonBinding{GamepadButton::DpadLeft,{-1,0}}, ButtonBinding{GamepadButton::DpadRight,{1,0}},
        ButtonBinding{GamepadButton::LeftShoulder,{-1,0}}, ButtonBinding{GamepadButton::RightShoulder,{1,0}},
        StickBinding{GamepadStick::Left}}}, &error),error);
    require(actions_.define({"ui.accept", ActionKind::Button, {
        KeyBinding{InputEvent::Key::Enter}, ButtonBinding{GamepadButton::South}}}, &error),error);
    require(actions_.define({"ui.cancel", ActionKind::Button, {
        KeyBinding{InputEvent::Key::Escape}, ButtonBinding{GamepadButton::East}}}, &error),error);
    if(encounterScene_&&!encounterScene_->authoredOnly()) {
        const auto profile = env::get("PHLOSION_FIELD_PROFILE_JSON");
        const auto rules = env::get("PHLOSION_BATTLE_RULES_JSON");
        if (profile && rules) {
            std::ifstream p(*profile), r(*rules);
            require(bool(p) && bool(r), "Cannot read field session configuration");
            fieldMenu_ = std::make_unique<field::FieldMenu>(nlohmann::json::parse(r), nlohmann::json::parse(p));
        }
    }
    actions_.setEnabled(false);
    const bool outskirt = case_ == "outskirt" || encounterScene_.has_value();
    if(outskirt&&(!encounterScene_||!encounterScene_->authoredOnly())) {
        static const std::vector<std::string> fallbackMeshNodes{
            "S1_out_mesh_1.001", "S1_out_mesh_007",
            "S1_out_mesh_0.002", "S1_out_mesh_094"};
        addOutskirtSurfaceCollision(world_, encounterScene_ ?
                                    encounterScene_->collisionMeshNodes : fallbackMeshNodes,
                                    encounterScene_ ? encounterScene_->environmentPath : "",
                                    encounterScene_ && encounterScene_->outdoorProfile ? &*encounterScene_->outdoorProfile : nullptr);
    }
    std::uint64_t id = outskirt ? 100 : 1;
    const auto& boxes = encounterScene_ ? encounterScene_->collisionBoxes :
                        outskirt ? outskirtCourse() : course();
    for (const auto& box : boxes) {
        collision::StaticColliderDesc d;
        d.position = box.center;
        d.rotation = glm::angleAxis(box.yaw,glm::vec3(0,1,0))*glm::angleAxis(box.pitch,glm::vec3(1,0,0));
        d.sensor = box.sensor; d.userData = id++;
        collision::ColliderId collider; require(world_.addBox(d,box.half,collider,&error),error);
    }
    if(encounterScene_ && encounterScene_->layout) {
        for(const auto& box:encounterScene_->layout->boxes()) if(box.solid) {
            collision::StaticColliderDesc d;d.position=box.center;d.rotation=glm::angleAxis(box.yaw,glm::vec3(0,1,0));
            d.userData=id++;collision::ColliderId collider;
            require(world_.addBox(d,box.half,collider,&error),error);
        }
    }
    auto playerSettings=encounterScene_ ? encounterScene_->player.controller : collision::CharacterSettings{};
    playerSettings.collideWithCharacters = outskirt;
    require(world_.createCharacter(playerSettings,encounterScene_ ? encounterScene_->playerSpawn : caseSpawn(case_),playerId_,&error),error);
    auto npcSettings=encounterScene_ ? encounterScene_->willie.controller : collision::CharacterSettings{};
    npcSettings.collideWithCharacters = outskirt&&(!encounterScene_||!encounterScene_->authoredOnly());
    require(world_.createCharacter(npcSettings, encounterScene_ ? encounterScene_->willieSpawn :
        case_ == "outskirt" ? glm::vec3(-5,.9f,3) : glm::vec3(-1,.9f,3),npcId_,&error),error);
    if(encounterScene_&&encounterScene_->layout) {
        require(prepareLandscape(encounterScene_->layout->landscape,landscapeCollider_,&error),error);
        placedActors_.bind(encounterScene_->layout->actors,world_,encounterScene_->placedPlayerPawn);
    }
    reset(false); resets_ = 0;
    if(encounterScene_&&!encounterScene_->authoredOnly())
        travel_ = std::make_unique<field::WorldMapTravel>(encounterScene_->exitEdges);
    if (encounterScene_ && encounterScene_->story) {
        story_ = std::make_unique<OutskirtStory>(encounterScene_->story);
    }
    if (encounterScene_ && encounterScene_->interior) {
        const auto& room = *encounterScene_->interior;
        interior_ = std::make_unique<OutskirtInterior>(encounterScene_->interior);
        interiorWorld_ = std::make_unique<collision::CollisionWorld>();
        interiorRig_ = std::make_unique<camera::ExplorationCameraRig>(room.camera);
        collision::ColliderId collider;
        require(interiorWorld_->addTriangleMesh({},room.vertices,room.indices,collider,&error),error);
        for (const auto& actor : room.residents) {
            collision::StaticColliderDesc d; d.position = actor.position + glm::vec3(0,.55f,0);
            require(interiorWorld_->addBox(d,{.3f,.55f,.3f},collider,&error),error);
        }
        require(interiorWorld_->createCharacter(playerSettings,room.insideSpawn,interiorPlayerId_,&error),error);
    } else if (encounterScene_ && encounterScene_->standResidents) {
        interior_ = std::make_unique<OutskirtInterior>(encounterScene_->standResidents);
        for (const auto& actor : encounterScene_->standResidents->residents) {
            collision::StaticColliderDesc desc;
            desc.position = actor.position + glm::vec3(0,.65f,0);
            collision::ColliderId collider;
            require(world_.addBox(desc,{.25f,.65f,.25f},collider,&error),error);
        }
    }
}
std::optional<ExplorationSession::WalkthroughStart> ExplorationSession::walkthroughStart(
    glm::vec3 origin,glm::vec3 end,std::string* error) const {
    const auto blocked=[&](const char* message) {
        if(error) *error=message;
        return std::nullopt;
    };
    if(indoors()) return blocked("Return to the main station first.");
    const auto player=encounterScene_?encounterScene_->player.controller:collision::CharacterSettings{};
    const collision::QueryFilter filter{player.layerMask,collision::SensorPolicy::Exclude,player.ignore};
    const auto delta=end-origin;
    std::optional<collision::Hit> hit;
    const auto slope=std::cos(glm::radians(player.maxSlopeDegrees));
    // A point ray can pass through a shared edge in the ground mesh.
    // Pick with a 2 mm radius, then test the full character below.
    if(delta.y>=0||!world_.sweepCapsule({origin,.002f,0},delta,hit,filter)||
       !hit||hit->initialOverlap||hit->normal.y<slope)
        return blocked("Choose a walkable floor or ground surface.");
    // Check the entire player volume above the visible contact. A clear
    // ray by itself can still leave a shoulder inside a wall or fridge.
    const float lift=player.radius*.5f;
    const glm::vec3 up(0,1,0);
    const collision::Capsule shape{hit->point+up*(player.radius+player.cylinderHalfHeight+lift),
                                   player.radius,player.cylinderHalfHeight};
    const auto down=-up*(lift+.05f);
    std::optional<collision::Hit> floor;
    if(!world_.sweepCapsule(shape,down,floor,filter)||!floor||floor->initialOverlap||floor->normal.y<slope)
        return blocked("The player needs more room. Choose a spot away from obstacles.");
    const auto center=shape.center+down*floor->fraction+up*.006f;
    const auto npc=encounterScene_?encounterScene_->willie.controller:collision::CharacterSettings{};
    auto distance=center-npcState_.center;
    distance.y=std::max(0.f,std::abs(distance.y)-player.cylinderHalfHeight-npc.cylinderHalfHeight);
    if(glm::length(distance)<player.radius+npc.radius)
        return blocked("Another character is standing here.");
    if(error) error->clear();
    const auto flat=glm::vec2(delta.x,delta.z);
    const float yaw=glm::length(flat)>.001f?std::atan2(-delta.x,-delta.z):rig_.settings().initialYawRadians;
    return WalkthroughStart{center,yaw};
}

bool ExplorationSession::startWalkthroughAt(WalkthroughStart start,std::string* error) {
    const auto settings=encounterScene_?encounterScene_->player.controller:collision::CharacterSettings{};
    const auto below=start.center-glm::vec3(0,settings.radius+settings.cylinderHalfHeight+.3f,0);
    const auto check=walkthroughStart(start.center,below,error);
    if(!check) return false;
    if(!std::isfinite(start.yaw)||glm::distance(check->center,start.center)>.01f) {
        if(error) *error="The floor changed. Choose the starting point again.";
        return false;
    }
    if(!world_.teleportCharacter(playerId_,check->center,error)||
       !world_.characterState(playerId_,playerState_,error)) return false;
    if(!rig_.reset(playerState_.center,aspect_,pose_,&world_,error)) return false;
    camera::ExplorationCameraFrame view{playerState_.center,aspect_};
    view.lookDeltaRadians.x=start.yaw-pose_.yawRadians;
    if(!rig_.step(view,pose_,&world_,error)) return false;
    playerFacing_=std::atan2(-std::sin(start.yaw),-std::cos(start.yaw));
    requestedMotionAmount_=0;
    appliedMove_={};
    appliedRun_=false;
    suspendInput();
    record("walkthrough-start");
    return true;
}

bool ExplorationSession::playerSpawnHasGround() const {
    if(!encounterScene_) return false;
    const auto& scene=*encounterScene_;
    std::optional<collision::Hit> ground;
    return world_.rayCast(scene.playerSpawn,{0,-scene.player.capsuleHalfHeight-1,0},ground)&&
        ground&&ground->normal.y>=.5f;
}
bool ExplorationSession::prepareLandscape(const std::optional<engine::scene::LandscapeTerrain>& terrain,
    collision::ColliderId& collider,std::string* error) {
    collider={};
    if(!terrain) {
        if(error) error->clear();
        return true;
    }
    std::vector<glm::vec3> positions;
    positions.reserve(terrain->heights.size());
    for(int z=0;z<terrain->rows;++z) for(int x=0;x<terrain->columns;++x)
        positions.push_back(terrain->vertex(x,z));
    const auto triangles=terrain->indices();
    return world_.addTriangleMesh({},positions,triangles,collider,error);
}
void ExplorationSession::discardLandscape(collision::ColliderId collider) {
    if(collider) world_.remove(collider);
}
void ExplorationSession::replaceLandscape(std::optional<engine::scene::LandscapeTerrain> terrain,
    collision::ColliderId collider,std::string folder) {
    assert(encounterScene_&&encounterScene_->layout);
    discardLandscape(landscapeCollider_);
    landscapeCollider_=collider;
    encounterScene_->layout->landscape=std::move(terrain);
    encounterScene_->layout->landscapeFolder=std::move(folder);
}

void ExplorationSession::setStationProps(std::vector<StationLayoutPoint> posts) noexcept {
    assert(encounterScene_ && encounterScene_->layout);
    encounterScene_->layout->props=std::move(posts);
}
void ExplorationSession::setStationActors(std::vector<StationActor> actors) noexcept {
    assert(encounterScene_&&encounterScene_->layout);
    placedActors_.refreshHinges(actors);
    encounterScene_->layout->actors=std::move(actors);
}

void ExplorationSession::setTrace(const std::string& path) {
    if (!path.empty()) { trace_.open(path); if (!trace_) throw std::runtime_error("Cannot write exploration trace"); record("open"); }
}
std::optional<SDL_JoystickID> ExplorationSession::selectedControllerInstance() const {
    if (input_) for (const auto& device : input_->devices())
        if (actions_.selectedController() == device.id) return device.instanceId;
    return std::nullopt;
}
void ExplorationSession::begin(const engine::editor::EditorSdlGameInputContext& c) {
    ++inputFrames_;
    if (!input_) input_ = std::make_unique<input::SdlGameInput>(actions_,c.windowId,!automation_&&!c.synthetic);
    context_ = c;
    if (c.viewport.width > 0 && c.viewport.height > 0) aspect_ = static_cast<float>(c.viewport.width) / static_cast<float>(c.viewport.height);
    input_->begin(c);
    if (fieldMenu_ && !engine::editor::gameInputEnabled(c)) {
        fieldMenu_->update({}, 0.0f, false); fieldMenu_->takeSounds(); fieldAudio_.suspend();
    }
}
void ExplorationSession::event(const engine::editor::EditorSdlGameInputContext& c, const SDL_Event& e) {
    context_ = c;
    if (input_) input_->event(c,e);
    if (travel_ && travel_->active()) return;
    if (interior_ && interior_->modal()) return;
    if (story_ && engine::editor::gameInputEnabled(c)) {
        const bool replay = e.type == SDL_KEYDOWN && e.key.windowID == c.windowId &&
            !e.key.repeat && e.key.keysym.sym == SDLK_F6;
        const bool skip = e.type == SDL_KEYDOWN && e.key.windowID == c.windowId &&
            !e.key.repeat && e.key.keysym.sym == SDLK_F7;
        if (replay && (!fieldMenu_ || !fieldMenu_->visible())) {
            resetOpening(); suspendInput();
        } else if (skip && story_->active()) {
            story_->skip(); std::string error;
            require(rig_.reset(playerState_.center, aspect_, pose_, &world_, &error), error);
            suspendInput();
        }
        if (story_->active() || replay || skip) return;
    }
    if (!fieldMenu_ || !engine::editor::gameInputEnabled(c)) return;
    const bool keyboard = e.type == SDL_KEYDOWN && e.key.windowID == c.windowId && !e.key.repeat &&
                          e.key.keysym.sym == SDLK_ESCAPE;
    bool start = false;
    if (input_ && e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_START)
        for (const auto& device : input_->devices())
            start |= device.instanceId == e.cbutton.which && actions_.selectedController() == device.id;
    if (!fieldMenu_->visible() && (keyboard || start)) {
        fieldMenu_->open();
        requestedMotionAmount_ = 0; appliedMove_ = {}; appliedRun_ = false;
        input_->takeLookDelta(); input_->takeZoomDelta();
    }
}
void ExplorationSession::end(const engine::editor::EditorSdlGameInputContext& c) { context_ = c; if (input_) input_->end(c); record("input-frame"); }
input::ActionState ExplorationSession::action(const char* name) const { input::ActionState s; std::string e; require(actions_.state(name,s,&e),e); return s; }
void ExplorationSession::reset(bool safe) {
    if (indoors()) {
        interior_->reset(); placeAtDoor(); record("reset"); return;
    }
    if (travel_) travel_->reset();
    fieldAudio_.suspend();
    placedActors_.reset(world_);
    follow_={};
    std::string error;
    actions_.setEnabled(false);
    if (input_) { input_->takeLookDelta(); input_->takeZoomDelta(); }
    // Recreate characters to clear their trigger history; immutable authored rig settings survive.
    world_.removeCharacter(playerId_); world_.removeCharacter(npcId_);
    auto playerSettings=encounterScene_ ? encounterScene_->player.controller : collision::CharacterSettings{};
    playerSettings.collideWithCharacters = case_ == "outskirt" || encounterScene_.has_value();
    require(world_.createCharacter(playerSettings,encounterScene_ ? encounterScene_->playerSpawn :
        safe && case_ != "outskirt" ? caseSpawn("walk") : caseSpawn(case_),playerId_,&error),error);
    auto npcSettings=encounterScene_ ? encounterScene_->willie.controller : collision::CharacterSettings{};
    npcSettings.collideWithCharacters = playerSettings.collideWithCharacters&&(!encounterScene_||!encounterScene_->authoredOnly());
    require(world_.createCharacter(npcSettings, encounterScene_ ? encounterScene_->willieSpawn :
        case_ == "outskirt" ? glm::vec3(-5,.9f,3) : glm::vec3(-1,.9f,3),npcId_,&error),error);
    require(world_.characterState(playerId_,playerState_,&error),error);
    require(world_.characterState(npcId_,npcState_,&error),error);
    require(rig_.reset(playerState_.center,aspect_,pose_,&world_,&error),error);
    sensorActive_ = false; encounterRequested_ = false; npcStall_ = 0; npcWait_ = 0; ++resets_;
    playerFacing_ = encounterScene_ ? encounterScene_->playerYawRadians : outskirtPlayerStartYawRadians;
    requestedMotionAmount_ = 0.0f; appliedMove_ = {}; appliedRun_ = false;
    record("reset");
}
void ExplorationSession::npcTick() {
    if (case_ == "outskirt" || encounterScene_) return;
    std::string error;
    if (npcWait_ > 0) {
        if (--npcWait_ == 0) { require(world_.teleportCharacter(npcId_,{-1,.9f,3},&error),error); ++npcRetries_; }
        require(world_.stepCharacter(npcId_,{},npcState_,&error),error); return;
    }
    const auto before = npcState_.center;
    const glm::vec2 waypoint(-1,-4);
    const glm::vec2 toWaypoint=waypoint-glm::vec2(npcState_.center.x,npcState_.center.z);
    const auto intent=glm::length(toWaypoint)>.1f?glm::normalize(toWaypoint):glm::vec2(0);
    require(world_.stepCharacter(npcId_,{intent,true},npcState_,&error),error);
    if (glm::length(glm::vec2(npcState_.center.x-before.x,npcState_.center.z-before.z)) < .005f) ++npcStall_; else npcStall_ = 0;
    if (npcStall_ == 10) { ++npcBlocked_; npcWait_ = 25; npcStall_ = 0; }
}
void ExplorationSession::resetOpening() {
    if (interior_) interior_->reset(true);
    reset();
    if (story_) story_->reset();
}
bool ExplorationSession::tickInteriorModal() {
    if (!interior_ || !interior_->modal()) return false;
    const bool enabled = engine::editor::gameInputEnabled(context_);
    const bool changed = interior_->tick(action("ui.accept").down || action("interact").down,
        action("ui.cancel").down,action("ui.move").value,enabled);
    requestedMotionAmount_ = 0; appliedMove_ = {}; appliedRun_ = false;
    input_->takeLookDelta(); input_->takeZoomDelta();
    if (enabled) { ++ticks_; if (fieldMenu_) fieldMenu_->advancePlayTime(); fieldAudio_.tick({}); }
    if (changed) placeAtDoor();
    if (!interior_->modal()) suspendInput();
    record("interior-modal"); return true;
}

bool ExplorationSession::tickTravel() {
    if (!travel_ || !travel_->active()) return false;
    const bool enabled = engine::editor::gameInputEnabled(context_);
    const auto before = travel_->phase();
    const bool arrive = travel_->tick(action("ui.accept").down || action("interact").down,
                                     action("ui.cancel").down, enabled);
    requestedMotionAmount_ = 0; appliedMove_ = {}; appliedRun_ = false;
    input_->takeLookDelta(); input_->takeZoomDelta();
    if (enabled) {
        ++ticks_;
        if (fieldMenu_) fieldMenu_->advancePlayTime();
        fieldAudio_.tick(before != field::WorldMapTravel::Phase::Returning &&
                        travel_->phase() == field::WorldMapTravel::Phase::Returning ?
                        std::vector<std::string>{"confirm"} : std::vector<std::string>{});
    }
    if (arrive) {
        std::string error;
        require(world_.teleportCharacter(playerId_,encounterScene_->playerSpawn,&error),error);
        require(world_.characterState(playerId_,playerState_,&error),error);
        require(rig_.reset(playerState_.center,aspect_,pose_,&world_,&error),error);
        sensorActive_ = false; encounterRequested_ = false;
    }
    if (!travel_->active()) suspendInput();
    record("travel-tick"); return true;
}

bool ExplorationSession::tickStory() {
    if (!story_ || !story_->active()) return false;
    const bool enabled = engine::editor::gameInputEnabled(context_);
    story_->tick(action("ui.accept").down || action("interact").down, enabled);
    requestedMotionAmount_ = 0; appliedMove_ = {}; appliedRun_ = false;
    input_->takeLookDelta(); input_->takeZoomDelta();
    if (enabled) { ++ticks_; if (fieldMenu_) fieldMenu_->advancePlayTime(); }
    if (story_->active()) {
        if (story_->returningCamera()) {
            camera::ExplorationCameraPose follow;
            std::string error;
            require(rig_.reset(playerState_.center,aspect_,follow,&world_,&error),error);
            pose_ = story_->camera(aspect_,&follow);
        } else pose_ = story_->camera(aspect_);
    }
    else {
        std::string error;
        require(rig_.reset(playerState_.center, aspect_, pose_, &world_, &error), error);
        suspendInput();
    }
    record("story-tick"); return true;
}

bool ExplorationSession::tickFieldMenu() {
    if (!fieldMenu_) return false;
    fieldMenu_->advancePlayTime();
    if (!fieldMenu_->visible()) return false;
    const auto accept = action("ui.accept"), cancel = action("ui.cancel");
    fieldMenu_->update({action("ui.move").value, accept.down, accept.pressed,
                       cancel.down, cancel.pressed}, fixedDelta, engine::editor::gameInputEnabled(context_));
    if (engine::editor::gameInputEnabled(context_)) fieldAudio_.tick(fieldMenu_->takeSounds());
    else { fieldMenu_->takeSounds(); fieldAudio_.suspend(); }
    input_->takeLookDelta(); input_->takeZoomDelta();
    if (!fieldMenu_->visible()) suspendInput();
    record("menu-tick"); return true;
}

void ExplorationSession::tick() {
    if (!input_) return;
    if (automation_ && !encounterScene_ && ticks_ >= targetTick) return;
    actions_.advanceFrame();
    if (tickInteriorModal()) return;
    if (tickTravel()) return;
    if (tickStory()) return;
    if (tickFieldMenu()) return;
    if (engine::editor::gameInputEnabled(context_)) fieldAudio_.tick({});
    ++ticks_;
    if (action("reset").pressed) { reset(); record("tick"); return; }
    glm::vec2 movement; std::string error;
    glm::vec2 inputMove = action("move").value;
    bool run = action("run").down;
    if (encounterScene_) {
        const auto keyboard = action("keyboard_move").value;
        const auto stick = action("stick_move").value;
        if (glm::dot(keyboard, keyboard) > 0.0f) {
            inputMove = keyboard;
            requestedMotionAmount_ = run ? 2.0f : 1.0f;
        } else {
            const float magnitude = std::min(glm::length(stick), 1.0f);
            requestedMotionAmount_ = outskirtMotionAmount(magnitude);
            run = requestedMotionAmount_ > 1.0f;
            const float speed = outskirtDesiredSpeed(requestedMotionAmount_,
                encounterScene_->player.controller.walkSpeed, encounterScene_->player.controller.runSpeed);
            inputMove = magnitude > 0.0f ? stick / magnitude *
                (speed / (run ? encounterScene_->player.controller.runSpeed : encounterScene_->player.controller.walkSpeed)) : glm::vec2(0.0f);
        }
    }
    require(camera::cameraRelativeMove(inputMove,pose_.yawRadians,movement,&error),error);
    appliedMove_ = inputMove; appliedRun_ = run;
    const auto previousCenter = playerState_.center;
    const glm::vec2 previousPosition(previousCenter.x,previousCenter.z);
    require(activeWorld().stepCharacter(activePlayer(),{movement,run},playerState_,&error),error);
    if (glm::length(movement) > .01f) playerFacing_ = std::atan2(movement.x,movement.y);
    if (!indoors() && story_ && engine::editor::gameInputEnabled(context_) && story_->tryStart(playerState_.center)) {
        require(world_.teleportCharacter(playerId_,playerState_.center,&error),error);
        require(world_.characterState(playerId_,playerState_,&error),error);
        requestedMotionAmount_ = 0; appliedMove_ = {}; appliedRun_ = false;
        pose_ = story_->camera(aspect_);
        suspendInput(); record("story-trigger"); return;
    }
    if (interior_ && engine::editor::gameInputEnabled(context_)) {
        if (interior_->tryDoor(previousCenter,playerState_.center) ||
            (action("interact").pressed && interior_->interact(playerState_.center,playerFacing_))) {
            require(activeWorld().teleportCharacter(activePlayer(),playerState_.center,&error),error);
            require(activeWorld().characterState(activePlayer(),playerState_,&error),error);
            requestedMotionAmount_ = 0; appliedMove_ = {}; appliedRun_ = false;
            encounterRequested_ = false;
            suspendInput(); record("interior-trigger"); return;
        }
    }
    if (!indoors() && encounterScene_ && action("interact").pressed && canInteract()) encounterRequested_ = true;
    if (!indoors() && travel_ && engine::editor::gameInputEnabled(context_) &&
        travel_->tryLeave(previousPosition,{playerState_.center.x,playerState_.center.z})) {
        require(world_.teleportCharacter(playerId_,playerState_.center,&error),error);
        require(world_.characterState(playerId_,playerState_,&error),error);
        requestedMotionAmount_ = 0; appliedMove_ = {}; appliedRun_ = false;
        encounterRequested_ = false;
        suspendInput(); fieldAudio_.tick({"open"}); record("travel-exit"); return;
    }
    if (playerState_.center.y < -8) {reset();record("tick");return;}
    collision::CharacterTriggerSample sample; require(activeWorld().sampleCharacterTriggers(activePlayer(),sample,{},&error),error);
    sensorActive_ = !sample.overlaps.empty();
    for (const auto& e : sample.events) {
        if (e.kind == collision::TriggerEventKind::Enter) ++enters_;
        if (e.kind == collision::TriggerEventKind::Stay) ++stays_;
        if (e.kind == collision::TriggerEventKind::Exit) ++exits_;
    }
    if(!indoors()) encounterRequested_|=placedActors_.step(world_,sample,playerState_.center,action("interact").pressed,fixedDelta);
    else placedActors_.suspend();
    npcTick();
    camera::ExplorationCameraFrame frame; frame.targetPosition = playerState_.center; frame.aspectRatio = aspect_; frame.deltaSeconds = fixedDelta;
    frame.lookRateRadiansPerSecond = action("look").value * glm::vec2(-1.6f,1.3f); frame.zoomRate = action("zoom").value.x * 3;
    if (input_) { frame.lookDeltaRadians = input_->takeLookDelta(); frame.zoomDelta = input_->takeZoomDelta(); }
    if (indoors()) {
        frame.lookRateRadiansPerSecond = {}; frame.lookDeltaRadians = {};
        frame.zoomDelta = frame.zoomRate = 0;
        require(interiorRig_->step(frame,pose_,nullptr,&error),error);
    } else {
        stepFollowCamera(frame);
        if(const auto active=placedActors_.camera()) {
            pose_.position=active->position;
            pose_.forward=active->forward;
            pose_.lookTarget=pose_.position+pose_.forward;
            pose_.up=active->up;
            pose_.verticalFovDegrees=active->fieldOfView;
        }
        const auto* env=encounterScene_&&encounterScene_->layout?
            stationEnvironmentAt(encounterScene_->layout->actors,playerState_.center,engine::scene::EnvironmentVolumeMode::Audio):nullptr;
        placedActors_.listen(pose_.position,glm::normalize(glm::cross(pose_.forward,pose_.up)),env?env->ambientGain:1.f);
    }
    record("tick");
}
void ExplorationSession::stepFollowCamera(camera::ExplorationCameraFrame frame) {
    std::string error;
    const auto* actor=placedActors_.followZone();
    if(!actor && !follow_.outdoorDistance) {
        require(rig_.step(frame,pose_,&world_,&error),error);
        return;
    }
    // Keep the user's orbit and zoom. Move the collision probe above the
    // furniture, then tilt the lens independently of the collision sweep.
    const auto& settings=rig_.settings();
    if(!follow_.outdoorDistance) follow_.outdoorDistance=pose_.desiredDistance;
    const auto* zone=actor?&*actor->followZone:nullptr;
    const float dt=frame.deltaSeconds;
    const float rate=std::min(1.f,7.f*dt);
    const auto blend=[rate](float from,float to) {
        return std::abs(to-from)<.0005f?to:glm::mix(from,to,rate);
    };
    follow_.outdoorDistance=std::clamp(follow_.outdoorDistance+frame.zoomDelta+frame.zoomRate*dt,
        settings.minDistance,settings.maxDistance);
    const float distance=zone?zone->distance:follow_.outdoorDistance;
    frame.zoomRate=0;
    frame.zoomDelta=blend(pose_.desiredDistance,distance)-pose_.desiredDistance;
    follow_.pivot=blend(follow_.pivot,zone?zone->pivotHeight-settings.pivotOffset.y:0.f);
    frame.targetPosition.y+=follow_.pivot;
    const float angle=zone?std::atan2(zone->eyeHeight-zone->pivotHeight,distance):0.f;
    const float pitch=blend(follow_.pitch,angle);
    frame.lookDeltaRadians.y+=pitch-follow_.pitch;
    follow_.pitch=pitch;
    follow_.extraFov=blend(follow_.extraFov,zone?zone->extraFov:0.f);
    follow_.tilt=blend(follow_.tilt,zone?glm::radians(zone->downwardTilt):0.f);
    require(rig_.step(frame,pose_,&world_,&error),error);
    const auto forward=pose_.forward;
    pose_.forward=std::cos(follow_.tilt)*forward-std::sin(follow_.tilt)*pose_.up;
    pose_.up=std::cos(follow_.tilt)*pose_.up+std::sin(follow_.tilt)*forward;
    pose_.lookTarget=pose_.position+pose_.forward;
    pose_.pitchRadians+=follow_.tilt;
    pose_.verticalFovDegrees=std::clamp(pose_.verticalFovDegrees+follow_.extraFov,15.f,120.f);
    if(!zone && !follow_.pivot && !follow_.pitch && !follow_.extraFov && !follow_.tilt &&
       std::abs(pose_.desiredDistance-distance)<.0001f) follow_={};
}

void ExplorationSession::placeAtDoor() {
    std::string error;
    const auto& room = interior_->definition();
    auto spawn = indoors() ? room.insideSpawn : room.outsideSpawn;
    // Retail stores a point at Wes's feet. Settle our finite-width capsule on
    // the local ramp/floor instead of embedding its edge in a sloped surface.
    const glm::vec3 down(0,-1,0);
    const collision::Capsule arrival{spawn+glm::vec3(0,.5f,0),.35f,.55f};
    std::optional<collision::Hit> floor;
    require(activeWorld().sweepCapsule(arrival,down,floor,{},&error),error);
    require(floor && !floor->initialOverlap && floor->normal.y > .7f,
            "Outskirt doorway arrival has no safe floor");
    spawn = arrival.center + down*floor->fraction + glm::vec3(0,.006f,0);
    const bool placed = activeWorld().teleportCharacter(activePlayer(),spawn,&error);
    require(placed,std::string(indoors() ? "Interior arrival: " : "Exterior return: ")+error);
    require(activeWorld().characterState(activePlayer(),playerState_,&error),error);
    if (indoors()) require(interiorRig_->reset(spawn,aspect_,pose_,nullptr,&error),error);
    else require(rig_.reset(spawn,aspect_,pose_,&world_,&error),error);
    playerFacing_ = indoors() ? glm::pi<float>() : 0;
    sensorActive_ = false; encounterRequested_ = false; ++resets_;
    requestedMotionAmount_ = 0; appliedMove_ = {}; appliedRun_ = false;
    suspendInput();
}
nlohmann::json ExplorationSession::state() const {
    nlohmann::json devices = nlohmann::json::array(); bool selected = false;
    if (input_) for (const auto& d : input_->devices()) {
        const bool active = actions_.selectedController() == d.id; selected |= active;
        devices.push_back({{"name",d.name},{"selected",active}});
    }
    const auto move = action("move");
    return {{"collider_count",world_.colliderCount()},{"actor_runtime",placedActors_.state()},{"layout",encounterScene_ && encounterScene_->layout?encounterScene_->layout->json():nlohmann::json(nullptr)},
        {"interior",interior_ && !interior_->definition().sharedWorld ? interior_->state() : nlohmann::json(nullptr)},
        {"stand_dialogue",interior_ && interior_->definition().sharedWorld ? interior_->state() : nlohmann::json(nullptr)},
        {"facing",playerFacing_},{"world_map", travel_ ? travel_->state() : nlohmann::json(nullptr)}, {"story", story_ ? story_->state() : nlohmann::json(nullptr)}, {"field_summary_model", fieldSummaryModel_.state()}, {"field_audio", fieldAudio_.state()}, {"field_menu", fieldMenu_ ? fieldMenu_->state() : nlohmann::json(nullptr)}, {"tick",ticks_},{"input_frame",inputFrames_},{"case",case_},{"player",vec(playerState_.center)},{"velocity",vec(playerState_.velocity)},
        {"ground",static_cast<int>(playerState_.groundState)},{"support",playerState_.support ? playerState_.support->userData : 0},
        {"npc",vec(npcState_.center)},{"npc_blocked",npcBlocked_},{"npc_retries",npcRetries_},
        {"sensor",sensorActive_},{"can_interact",canInteract()},{"encounter_requested",encounterRequested_},
        {"enter",enters_},{"stay",stays_},{"exit",exits_},{"resets",resets_},
        {"camera",{{"position",vec(pose_.position)},{"pivot",vec(pose_.pivot)},{"yaw",pose_.yawRadians},{"pitch",pose_.pitchRadians},
            {"desired",pose_.desiredDistance},{"distance",pose_.actualDistance},{"obstructed",pose_.obstructed},{"aspect",pose_.aspectRatio}}},
        {"viewport",{context_.viewport.x,context_.viewport.y,context_.viewport.width,context_.viewport.height}},
        {"input",{{"move",{move.value.x,move.value.y}},{"applied_move",{appliedMove_.x,appliedMove_.y}},
            {"motion_amount",requestedMotionAmount_},{"run",appliedRun_},{"enabled",actions_.enabled()},
            {"focus",context_.windowFocused},{"active",context_.activeGameViewport},{"playing",context_.playing},{"paused",context_.paused},
            {"viewport_focus",context_.viewportFocused},{"hover",context_.viewportHovered},{"text",context_.textEditing},
            {"synthetic",context_.synthetic},{"background_controller_input",SDL_GetHintBoolean(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,SDL_FALSE)==SDL_TRUE},
            {"selected",selected},{"devices",devices}}}};
}
bool ExplorationSession::canInteract() const {
    if (interior_ && interior_->modal()) return false;
    if (indoors()) return (!fieldMenu_ || !fieldMenu_->visible()) && interior_->nearby(playerState_.center,playerFacing_) >= 0;
    if (!encounterScene_ || encounterScene_->authoredOnly() || (travel_ && travel_->active()) || (story_ && story_->active()) || (fieldMenu_ && fieldMenu_->visible())) return false;
    if (interior_ && interior_->nearby(playerState_.center,playerFacing_) >= 0) return true;
    if (fieldMenu_) {
        const auto party = fieldMenu_->battleState().at("party");
        if (party[0].at("hp") == 0 && party[1].at("hp") == 0) return false;
    }
    const glm::vec2 delta(playerState_.center.x - npcState_.center.x,
                          playerState_.center.z - npcState_.center.z);
    return glm::dot(delta, delta) <= encounterScene_->interactionRadius * encounterScene_->interactionRadius;
}
bool ExplorationSession::takeEncounterRequest() {
    const bool requested = encounterRequested_;
    encounterRequested_ = false;
    return requested;
}
void ExplorationSession::drawFieldOverlay(IRenderBackend& renderer, int width, int height) const {
    if (interior_ && interior_->modal()) {
        cyberpunk::field::presentation::drawInteriorOverlay(renderer,interior_->text(),interior_->waiting(),interior_->choice(),interior_->fade(),width,height,fieldUi_);
        return;
    }
    if (travel_ && travel_->active()) { cyberpunk::field::presentation::drawWorldMap(renderer, travel_->state(), width, height,fieldUi_); return; }
    if (story_ && story_->active()) cyberpunk::field::presentation::drawStoryDialogue(renderer, story_->text(), story_->waiting(), width, height,fieldUi_);
    if (fieldMenu_ && fieldMenu_->visible()) cyberpunk::field::presentation::drawFieldMenuOverlay(renderer, fieldMenu_->state(), width, height,fieldUi_);
}
void ExplorationSession::drawFieldMenuWorld(IRenderBackend& renderer, int width, int height) const {
    if (fieldMenu_ && fieldMenu_->visible())
        cyberpunk::field::presentation::drawFieldMenuWorld(renderer, fieldMenu_->state(), width, height, fieldSummaryModel_,fieldUi_);
}
void ExplorationSession::suspendInput() {
    placedActors_.suspend();
    fieldAudio_.suspend();
    actions_.setEnabled(false);
    if (input_) {
        auto inactive = context_;
        inactive.activeGameViewport = false;
        input_->begin(inactive); // Also release a mouse drag held across a modal screen.
    }
}
void ExplorationSession::record(const char* kind) { if (trace_) { auto s = state(); s["kind"] = kind; trace_ << s.dump() << '\n'; trace_.flush(); } }

} // namespace cyberpunk::field
