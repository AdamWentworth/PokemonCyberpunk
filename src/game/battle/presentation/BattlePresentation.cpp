#include "game/environment/WorldEnvironmentDiagnostics.h"
#include "engine/render/gltf/GltfSceneLod.h"
#include <optional>
#include "engine/render/IWorldDeformationPreparation.h"
#include "engine/render/WorldViewSubmission.h"
#include <tuple>
#include "engine/render/ModelRenderCollection.h"
#include "engine/render/WorldSurfaceComposition.h"
#include "engine/render/IWorldSurfaceBuffer.h"
#include "engine/render/RenderPhaseProfile.h"
#include "engine/render/IWorldPlanarReflection.h"
#include "engine/render/IWorldContactVisibility.h"
#include "engine/render/IWorldScreenReflection.h"
#include "engine/render/IWorldLocalHaze.h"
#include "engine/render/IWorldLocalShadow.h"
#include "game/environment/OutskirtShadowCache.h"
#include "game/environment/OutskirtReflections.h"
#include "game/battle/QuickAttackTrail.h"
#include "game/battle/presentation/BattlePresentation.h"
#include "game/battle/BattleUtilityEffects.h"
#include "game/battle/presentation/BattlePerformance.h"
#include "engine/render/IWorldDepthControl.h"
#include "game/battle/MovePresentation.h"
#include "game/battle/MoveEnvironment.h"
#include "game/environment/OutskirtLighting.h"
#include "game/battle/presentation/BattleMoveEffects.h"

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
    : BattlePresentation(BattleConstructionInputs::fromEnvironment(), audioOutput) {}

BattlePresentation::BattlePresentation(const BattleConstructionInputs& inputs, bool audioOutput)
    : hudAtlas_(inputs.hudAtlas.value_or("")),
      vfxPlugin_(inputs.vfxPlugin.value_or("")),
      audio_(inputs.vfxLibraryRoot, audioOutput) {
    BattlePerformance loadTrace("load-battle");
    captureFastForwardUntil_ = inputs.captureFastForwardUntil ?
        std::stoi(*inputs.captureFastForwardUntil) : -1;
    captureWithoutOverlay_ = inputs.automation.value_or("0") == "1" &&
        inputs.captureWithoutOverlay.value_or("0") == "1";
    if(inputs.layout) {
        // The four legacy stand-ins use fixed world positions without a cast scene.
        if (inputs.castScene) placement_ = inputs.layout->battlePlacement();
        boundary_=std::make_unique<cyberpunk::field::presentation::StationBoundary>(*inputs.layout);
        stationActors_=inputs.layout->actors;
    }
    assets_ = std::make_unique<BattleAssets>(inputs, plugins_, cameraDirector_);
    const auto& rulesPath = inputs.rulesPlugin;
    const auto& rulesConfig = inputs.rulesConfig;
    require(static_cast<bool>(rulesPath) == static_cast<bool>(rulesConfig),
            "Battle rules need both plugin and JSON config");
    std::vector<const char*> moveIds;
    bool movesLoading = false;
    if (rulesPath) {
        plugins_.loadRules(*rulesPath, *rulesConfig);
        const auto initialRules = rulesState();
        display_.prepare(inputs, initialRules);
        moveIds.assign(battle::utilityEffectIds.begin(), battle::utilityEffectIds.end());
        for (const auto& member : initialRules.at("party"))
            for (const auto& entry : member.at("moves"))
                if (const auto* move = battle::findMovePresentation(entry.at("id").get<std::string>());
                    move && std::none_of(moveIds.begin(), moveIds.end(),
                        [&](std::string_view id) { return id == move->id; }))
                    moveIds.push_back(move->id.data());
        movesLoading = vfxPlugin_.beginPrewarmMoves(moveIds);
    }
    atmosphereBackdropNodes_ = cyberpunk::environment::outskirtAtmosphereBackdropNodes(*assets_->field());
    { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("load-battle-rain"); rain_=std::make_unique<cyberpunk::environment::OutdoorRain>(*assets_->field(),atmosphereBackdropNodes_,
        inputs.outdoorProfile ? &*inputs.outdoorProfile : nullptr,inputs.rainStyle,inputs.rainCover); }
    fixtures_.bind(*assets_->field(),rain_->profile());
    wind_.bind(*assets_->field());
    { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("load-battle-diffuse"); diffuse_.bind(*assets_->field(),rain_->profile()); }
    { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("load-battle-foliage"); foliage_=std::make_unique<cyberpunk::environment::OutdoorFoliage>(assets_->field()->sourcePath,
        inputs.outdoorProfile?inputs.outdoorProfile->id:""); }
    { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("load-battle-wet-surfaces"); surfaces_=std::make_unique<cyberpunk::environment::OutdoorSurfaces>(*rain_,assets_->field()->sourceIdentity); }
    { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("load-battle-weather-audio"); acoustics_=std::make_unique<cyberpunk::environment::WeatherAcoustics>(*rain_,true); }
    animation_ = std::make_unique<BattleAnimation>(*assets_);
    audio_.prepare();
    for (const auto& actor:assets_->actors()) audio_.preloadCry(actor.cryFile);
    if (rulesPath) {
        BattlePerformance moveTrace("load-moves");
        {
            BattlePerformance vfxTrace(movesLoading ? "finish-move-vfx" : "load-move-vfx");
            const auto loaded = movesLoading ? vfxPlugin_.finishPrewarmMoves() : vfxPlugin_.prewarmMoves(moveIds);
            if (loaded != moveIds.size())
                throw std::runtime_error("Could not prewarm move VFX: " + std::string(moveIds.at(loaded)));
        }
        BattlePerformance audioTrace("load-move-audio");
        for (const auto* id : moveIds) {
            const auto packages = battle::battleEffectPackages(id);
            for (int phase = 0; phase < 2; ++phase)
                if ((*packages)[phase]) audio_.preloadMove(id, phase, vfxPlugin_.moveAudio(id, phase));
        }
    }
    if (usesRules() && assets_->authoredCast()) {
        require(inputs.vfxLibraryRoot.has_value(), "Battle recall requires VFXLibrary");
        recall_ = std::make_unique<BattleRecall>(*inputs.vfxLibraryRoot);
    }
    const bool skipArrival = inputs.automation.value_or("0") == "1" &&
        inputs.skipArrival.value_or("0") == "1";
    if (usesRules() && assets_->authoredCast() && !skipArrival) {
        const auto library = inputs.vfxLibraryRoot;
        require(library.has_value(), "Battle opening requires VFXLibrary");
        BattlePerformance arrivalTrace("load-arrival");
        {
            BattlePerformance sequenceTrace("load-arrival-sequence");
            arrival_ = std::make_unique<BattleArrival>(
                fs::path(*inputs.castScene).parent_path() / "outskirt_battle_opening.json", *library, placement_);
        }
        {
            BattlePerformance bindingsTrace("prepare-arrival-bindings");
            assets_->prepareArrivalBindings();
        }
    }
    if (inputs.automation.value_or("0") == "1") {
        cameraProbe_ = inputs.cameraProbe.value_or("0") == "1";
        if (cameraProbe_) {
            const auto aspect = inputs.cameraProbeAspect.value_or("");
            require(aspect == "16x9" || aspect == "21x9",
                    "Battle camera probe needs a 16x9 or 21x9 aspect");
            cameraProbeAspectNumerator_ = aspect == "16x9" ? 16 : 21;
        }
        automationAction_ = inputs.automationAction.value_or("");
        if (!automationAction_.empty()) {
            require(automationAction_ == "cancel" || automationAction_ == "skip",
                    "Invalid battle automation action");
            automationActionTick_ = std::stoi(inputs.automationActionTick.value_or("-1"));
            require(automationActionTick_ > 0 && automationActionTick_ < 150,
                    "Invalid battle automation action tick");
        }
    }
}

BattlePresentation::~BattlePresentation() {
    cancel();
    release();
}

void BattlePresentation::releaseBoundaryScope() noexcept {
    if(boundaryScope_) {
        if(!scopes_->requestWorldResourceScopeRelease(boundaryScope_)) std::terminate();
        boundaryScope_=0;
    }
}

void BattlePresentation::replaceStationBoundary(std::unique_ptr<field::presentation::StationBoundary> boundary) noexcept {
    releaseBoundaryScope();
    boundary_=std::move(boundary);
    ++boundaryRevision_;
    invalidateMotionHistory();
}

void BattlePresentation::release() {
    if(auto* surface=dynamic_cast<render::IWorldSurfaceBuffer*>(scopes_))
        for(std::uint64_t view=1;view<=motionViews_.size();++view)
            surface->releaseWorldTemporalView(std::uint64_t(scope_)*8+view);
    prewarmed_=false;prewarmedViews_=0;
    menus_.reset();
    releaseBoundaryScope();
    if (scopes_ && scope_) {
        if (!scopes_->requestWorldResourceScopeRelease(scope_)) std::terminate();
        scope_ = 0;
        scopes_ = nullptr;
    }
}

void BattlePresentation::dispatch(cyberpunk::battle::BattleCue cue) {
    if (cue == cyberpunk::battle::BattleCue::ImpactSound) {
        audio_.playImpact(assets_->authoredCast() ? assets_->actors()[3].position : slots[3].position);
    } else if (cue == cyberpunk::battle::BattleCue::ImpactEffect) {
        activeEffect_ = true;
        const auto target = assets_->authoredCast() ? assets_->actors()[3].position : slots[3].position;
        vfxPlugin_.spawnImpact(target.x, target.y + .9f, target.z);
    } else if (cue == cyberpunk::battle::BattleCue::EffectStop) {
        activeEffect_ = false;
        vfxPlugin_.stopAll();
    } else if (cue == cyberpunk::battle::BattleCue::Cleanup) {
        audio_.stopOutput();
        vfxPlugin_.stopAll();
        audio_.clearPeak();
        cameraDirector_.stop();
        activeEffect_ = false;
    }
}

BattleEnvironmentColor BattlePresentation::moveEnvironmentColor(
    const BattleRulesView& rules, double remainder) const {
    if (!assets_->moveEnvironmentEnabled() || !usesRules() || cancelled_ || arriving() || departing() ||
        rules.screen != BattleScreen::Resolving) return {};
    if (!rules.hasAction) return {};
    const auto& move = rules.move;
    const auto phase = battle::moveEnvironmentPhase(move ? &*move : nullptr,
        rules.actionTick + remainder * 60.0,
        rules.succeeded, assets_->moveEnvironmentEnabled());
    if (!phase) return {};
    return vfxPlugin_.sampleMoveEnvironment(move->id.data(), phase->phase, phase->timeMs, true);
}

void BattlePresentation::setFieldState(const nlohmann::json& state) {
    if (!usesRules()) return;
    require(rulesTick_ == 0, "Field state must be applied before battle playback");
    const auto before = rulesState();
    const auto encoded = state.dump();
    plugins_.rules().setPlayerState(plugins_.rules().context, encoded.c_str());
    const char* error = plugins_.rules().lastError(plugins_.rules().context);
    require(!error || !*error, error ? error : "Field state failed");
    if (assets_->authoredCast() && before["party"][0]["name"] != state["party"][0]["name"]) {
        assets_->swapPlayerActors();
        animation_->swapPlayerPoses();
    }
}

void BattlePresentation::reset() {
    invalidateMotionHistory();
    for (auto& view : motionViews_) view.trainerLod.reset();
    arrivalTick_ = -1;
    recallStart_ = recallTick_ = -1; cancelled_ = false; knockoutCamera_ = false;
    if (arrival_) arrival_->reset();
    if (recall_) recall_->reset();
    menus_.reset();
    if (usesRules()) { plugins_.rules().reset(plugins_.rules().context); rulesTick_ = 0; }
    animation_->reset();
    display_.reset();
    cameraDirector_.reset();
    sequence_.reset();
    audio_.stopOutput();
    audio_.clearScheduled();
    vfxPlugin_.stopAll();
    audio_.resetMixer();
    freeCamera_.reset();
    navigationKeys_.fill(false);
    pendingLook_ = {};
    pendingDolly_ = 0.0f;
    navigationSeconds_ = 0.0f;
    rightMouseDown_ = false;
    cameraProbeApplied_ = false;
    cameraPresentationRemainderSeconds_ = 0.0;
    activeEffect_ = false;
    audio_.clearPeak();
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
    invalidateMotionHistory();
    cancelled_ = true;
    if (animation_) animation_->reset();
    if (arrival_) arrivalTick_ = arrival_->duration();
    menus_.reset();
    if (usesRules()) {
        display_.reset();
        cameraDirector_.clearGroupFollow();
        plugins_.rules().abort(plugins_.rules().context);
        vfxPlugin_.stopAll();
        audio_.stopOutput();
        audio_.clearScheduled();
        audio_.resetMixer();
        audio_.clearPeak();
        return;
    }
    for (const auto cue : sequence_.cancel()) dispatch(cue);
}

void BattlePresentation::requestExit() {
    if (!arrival_ || arriving()) { cancel(); return; }
    menus_.reset();
    plugins_.rules().abort(plugins_.rules().context);
    vfxPlugin_.stopAll();
    audio_.stopOutput(); audio_.clearScheduled(); audio_.resetMixer();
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

BattleAnimationClock BattlePresentation::animationClock(const BattleRulesView& rules,
    int hostTick, int battleTick, double remainder) const {
    return {.presentationTick = hostTick, .battlePresentationTick = battleTick,
            .rulesTick = rulesTick_, .actionTick = usesRules() ? rules.actionTick : 0,
            .presentationRemainderSeconds = remainder, .rulesEnabled = usesRules()};
}

// The director samples the original choreography in battle coordinates.
// Convert once at the camera boundary, including the basis used by audio and VFX.
camera::BattleCameraPose BattlePresentation::placeCamera(camera::BattleCameraPose pose) const {
    pose.position = placement_.point(pose.position);
    pose.lookTarget = placement_.point(pose.lookTarget);
    pose.forward = placement_.direction(pose.forward);
    pose.right = placement_.direction(pose.right);
    pose.up = placement_.direction(pose.up);
    pose.shakeOffset = placement_.direction(pose.shakeOffset);
    pose.yawRadians += glm::radians(placement_.yawDegrees());
    return pose;
}

BattleCameraScene BattlePresentation::cameraScene(const BattleRulesView& rules) const {
    BattleCameraScene scene;
    scene.authored = assets_->authoredCast();
    for (std::size_t i = 0; i < scene.actors.size(); ++i) {
        auto& target = scene.actors[i];
        if (!assets_->authoredCast()) {
            if (i < slots.size()) target.position = slots[i].position;
            continue;
        }
        const auto& actor = assets_->actors()[i];
        target.position = placement_.localPoint(actor.position);
        target.focusHeight = actor.focusHeight;
        target.yawRadians = actor.yawRadians - glm::radians(placement_.yawDegrees());
        target.cameraSourceHeightMax = actor.cameraSourceHeightMax;
        target.cameraSourceSpan = actor.cameraSourceSpan;
        target.cameraTargetOffsetAuthored = actor.cameraTargetOffsetAuthored;
        target.cameraTargetOffset = placement_.localDirection(actor.cameraTargetOffset);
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
        auto part = animation_->sampleAnimatedPart(index, rules, animationClock(rules, tick, tick, remainder),
            arrival_.get(), arriving(), plugins_.model());
        if (part) *part = placement_.localPoint(*part);
        return part;
    };
    scene.attackCut = [this](std::size_t index, const battle::MovePresentation& cue, int requested) {
        return animation_->attackCameraCut(index, cue, requested);
    };
    return scene;
}

void BattlePresentation::frameCamera(int tick, float aspect, double remainder) {
    const auto document = rulesState();
    const BattleRulesView rules(document);
    cameraDirector_.frame(rules, tick, aspect, remainder, cameraScene(rules));
    cameraPose_ = cameraDirector_.pose();
    knockoutCamera_ = false;
    if (assets_->authoredCast() && rules.hasAction) {
        std::vector<camera::BattleCameraTarget> targets;
        for (std::size_t i = 0; i < animation_->reactions().size(); ++i) {
            const auto& reaction = animation_->reactions()[i];
            if (!reaction.knockout || reaction.turn != rules.turn ||
                reaction.actionIndex != rules.actionIndex ||
                rules.document["party"][i]["hp"].get<int>() != 0) continue;
            const auto& actor = assets_->actors()[i];
            targets.push_back({placement_.localPoint(actor.position) + glm::vec3(0,actor.focusHeight*.5f,0),
                               std::max(1.4f,actor.focusHeight)});
        }
        if (!targets.empty()) {
            // Our KO sequence keeps the fallen body and recall in one stable shot.
            camera::BattleCameraShot shot;
            shot.yawRadians = 0; shot.pitchRadians = .48f;
            shot.verticalFovDegrees = 45; shot.minDistance = 6; shot.maxDistance = 30;
            shot.nearPlane = .05f; shot.farPlane = 3276.8f;
            std::string error;
            require(camera::frameBattleTargets(shot,targets,aspect,cameraPose_,&error),error);
            knockoutCamera_ = true;
        }
    }
    cameraPose_ = placeCamera(cameraPose_);
}

int BattlePresentation::advanceArrival(int hostTick) {
    int tick = hostTick;
    if (arrival_) {
        while (arrivalTick_ < std::min(hostTick, arrival_->duration()-1)) {
            ++arrivalTick_;
            arrival_->audioAt(arrivalTick_, audio_.mixer());
            audio_.pumpOpening();
        }
        audio_.capturePeak();
        if (hostTick >= arrival_->duration() && arriving()) {
            arrivalTick_ = arrival_->duration();
            menus_.reset();
        }
        tick = std::max(0,hostTick-arrival_->duration());
    }
    return tick;
}

void BattlePresentation::applyCameraNavigation(int tick, int width, int height, bool cameraProbeAllowed) {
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
    audio_.setListener(cameraPose_.position, cameraPose_.right);
}

bool BattlePresentation::consumeMenuIntent(int width, int height) {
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
    if (departing()) return false;
    const char* menuIssue = plugins_.rules().lastError(plugins_.rules().context);
    require(!menuIssue || !*menuIssue, std::string("Battle menu failed: ") + (menuIssue ? menuIssue : ""));
    return true;
}

void BattlePresentation::advanceRules(int tick, int width, int height) {
    while (usesRules() && !arriving() && !departing() && rulesTick_ < tick) {
        if (!consumeMenuIntent(width, height)) break;
        const auto beforeDocument = rulesState();
        const BattleRulesView before(beforeDocument);
        const auto& utility=before.utilityEffect;
        const bool utilityPending=utility &&
            (vfxPlugin_.activeMoveCount(utility->id.c_str(),0)>0 ||
             audio_.movePending(utility->id.c_str(),0));
        const bool effectPending=before.move && before.move->waitForEffectCompletion &&
            (vfxPlugin_.activeMoveCount(before.move->id.data(),0)>0 ||
             vfxPlugin_.activeMoveCount(before.move->id.data(),1)>0);
        if (utilityPending || effectPending || animation_->actionAnimationPending(before, rulesTick_)) {
            plugins_.rules().deferActionCompletion(plugins_.rules().context, before.actionTick + 2);
            const char* issue = plugins_.rules().lastError(plugins_.rules().context);
            require(!issue || !*issue, std::string("Battle animation wait failed: ") +
                    (issue ? issue : ""));
        }
        plugins_.rules().step(plugins_.rules().context);
        ++rulesTick_;
        const char* issue = plugins_.rules().lastError(plugins_.rules().context);
        require(!issue || !*issue, std::string("Battle rules failed: ") + issue);
        const auto afterDocument = rulesState();
        const BattleRulesView actionFrame(afterDocument);
        const auto& presentation = actionFrame.move;
        if (before.move && (!actionFrame.hasAction ||
            before.turn != actionFrame.turn || before.actionIndex != actionFrame.actionIndex)) {
            stopMovePhase(*before.move, 0);
            stopMovePhase(*before.move, 1);
        }
        if (utility && (!actionFrame.hasAction ||
            before.turn!=actionFrame.turn || before.actionIndex!=actionFrame.actionIndex)) {
            const auto& id=utility->id;
            vfxPlugin_.stopMove(id.c_str(),0);
            audio_.stopMove(id.c_str(),0);
        }
        display_.captureHpChanges(before, actionFrame, rulesTick_);
        animation_->captureReactions(before, actionFrame, rulesTick_);
        cameraDirector_.advance(actionFrame, rulesTick_, cameraScene(actionFrame));
        frameCamera(rulesTick_, static_cast<float>(width) / height);

        if (presentation) dispatchMovePresentation(actionFrame, *presentation, width, height);
        dispatchUtilityEffect(actionFrame);
        if (actionFrame.screen==BattleScreen::Resolving &&
            actionFrame.actionTick==afterDocument.value("faint_message_start",-1))
            for (const int slot:afterDocument.at("fainted_recipients"))
                audio_.playCry(assets_->actors().at(static_cast<std::size_t>(slot)).cryFile);
        if (recall_) {
            std::array<int,4> played{-1,-1,-1,-1};
            for (std::size_t i = 0; i < played.size(); ++i) {
                const int recallTick = static_cast<int>(animation_->faintRecallTick(i, actionFrame, rulesTick_));
                // Simultaneous group KOs share audio, not doubled volume.
                const auto& plan=animation_->reactions()[i].faint;
                const bool shared=std::find(played.begin(),played.end(),recallTick)!=played.end();
                recall_->faintAudioAt(i,recallTick,plan ? &*plan:nullptr,audio_.mixer(),shared);
                if(recallTick>=0 && recallTick<animation_->faintRecallDuration(i)) played[i]=recallTick;
            }
        }
        audio_.tickMoves();
        vfxPlugin_.step(battleFixedDelta);
        audio_.pumpBattle();
        audio_.capturePeak();
    }
}

void BattlePresentation::dispatchMovePresentation(const BattleRulesView& actionFrame,
    const battle::MovePresentation& presentation, int width, int height) {
    if(!presentation.playsSuccessSequence()) return;
    const int delay = actionFrame.actionTick;
    const int attackTick = presentation.attackTick;
    const int damageTick = presentation.damageTick;
    if (delay==presentation.recoilTick && actionFrame.hit &&
        !presentation.packages[0] && !presentation.packages[1]) {
        for (int slot : actionFrame.impactTargets()) {
            const auto position=assets_->authoredCast()?assets_->actors()[slot].position:slots[slot].position;
            const float impactHeight=assets_->authoredCast()?assets_->actors()[slot].focusHeight:.9f;
            vfxPlugin_.spawnImpact(position.x,position.y+impactHeight,position.z);
        }
    }
    if (delay == damageTick && presentation.packages[1])
        stopMovePhase(presentation, 0);
    for (int phase = 0; phase < 2; ++phase) {
        if (!presentation.packages[phase] ||
            delay != (phase == 0 ? attackTick : damageTick) ||
            (phase == 1 && !actionFrame.succeeded)) continue;
        const auto recipients = phase == 0 ?
            std::vector<int>{actionFrame.actor} : actionFrame.impactTargets();
        for (const auto& recipient : recipients) {
            const int slot = recipient;
            const BattleMoveEffectScene scene{*assets_, actionFrame, cameraPose_,
                {slots[0].position, slots[1].position, slots[2].position, slots[3].position},
                [this, &actionFrame](int index) {
                    return animation_->sampleAnimatedPart(index, actionFrame,
                        animationClock(actionFrame, rulesTick_, rulesTick_),
                        arrival_.get(), arriving(), plugins_.model());
                },
                [this, &actionFrame, width, height](int effectPhase, glm::vec3 position) {
                    auto pose = cameraDirector_.effectPose(actionFrame, effectPhase,
                        placement_.localPoint(position), static_cast<float>(width) / height);
                    if (pose) *pose = placeCamera(*pose);
                    return pose;
                }};
            const auto binding = bindMoveEffect(scene, presentation, phase, slot);
            require(vfxPlugin_.spawnMove(presentation.id.data(), phase,
                binding.effectPosition.x, binding.effectPosition.y, binding.effectPosition.z, binding.yaw, binding.scale),
                "Portable move VFX could not start");
            // A spread effect has one shared audio cue, not doubled volume.
            if (recipient == recipients.front())
                audio_.startMove(presentation.id.data(), phase,
                    binding.audioPosition);
        }
    }
}

void BattlePresentation::dispatchUtilityEffect(const BattleRulesView& rules) {
    const auto& effect=rules.utilityEffect;
    if(rules.screen!=BattleScreen::Resolving || !effect ||
        rules.actionTick!=effect->startTick) return;
    const auto& id=effect->id;
    const auto& recipients=effect->recipients;
    for(const int slot:recipients) {
        require(slot>=0 && slot<4,"Invalid utility effect recipient");
        const auto& actor=assets_->actors()[slot];
        const auto position=assets_->authoredCast()?actor.position:slots[slot].position;
        const float height=assets_->authoredCast()?actor.focusHeight:.8f;
        // Shared resources use a fixed recipient root; camera changes cannot drag them.
        const float yaw=assets_->authoredCast()?actor.yawRadians:0.0f;
        require(vfxPlugin_.spawnMove(id.c_str(),0,position.x,position.y+height,
            position.z,yaw,.5f),"Shared recipient VFX could not start");
        if(slot==recipients.front()) audio_.startMove(id.c_str(),0,position);
    }
}

void BattlePresentation::stopMovePhase(const battle::MovePresentation& move, int phase) {
    if (!move.packages[phase]) return;
    // Sequence completion releases its own entries (Colosseum 0x801DBB10 /
    // 0x801D7E58). Keep unrelated voices and the other phase intact.
    require(vfxPlugin_.stopMove(move.id.data(), phase), "Could not end move VFX phase");
    audio_.stopMove(move.id.data(), phase);
}

void BattlePresentation::advanceScriptedSequence(int tick) {
    while (!usesRules() && sequence_.state().active && sequence_.state().tick < tick) {
        for (const auto cue : sequence_.advance()) dispatch(cue);
        if (sequence_.state().tick == automationActionTick_) {
            if (automationAction_ == "cancel") cancel();
            else skip();
        }
        audio_.pumpBattle();
        audio_.capturePeak();
        vfxPlugin_.step(battleFixedDelta);
    }
}

void BattlePresentation::advanceRecall(int hostTick) {
    if (departing()) {
        if(recallStart_<0) {
            recallStart_=hostTick;
            menus_.reset(); vfxPlugin_.stopAll();
            audio_.stopOutput(); audio_.resetMixer(); audio_.clearScheduled();
        }
        while(recallTick_<std::min(hostTick-recallStart_,BattleRecall::durationTicks)) {
            ++recallTick_;
            const auto party=rulesState().at("party");
            if(party[0].at("hp").get<int>()>0 || party[1].at("hp").get<int>()>0)
                recall_->audioAt(recallTick_,audio_.mixer());
            audio_.pumpOpening();
        }
        audio_.capturePeak();
    }
}

void BattlePresentation::sampleFrameCamera(int hostTick, int tick, int width, int height,
    double presentationRemainderSeconds) {
    knockoutCamera_ = false;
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
        audio_.setListener(cameraPose_.position, cameraPose_.right);
    }
}

void BattlePresentation::draw(IRenderBackend& renderer, int tick, int width, int height,
                         bool cameraProbeAllowed,
                         double presentationRemainderSeconds,
                         const cyberpunk::environment::WorldEnvironmentSnapshot& environment,const cyberpunk::environment::RainPresentation& rain,unsigned motionView) {
    require(motionView<motionViews_.size(),"Invalid battle motion view");
    motionView_=motionView;
    rainPresentation_=rain;
    characterWind_=environment.wind;
    if (tick < 0 || width <= 0 || height <= 0 ||
        !std::isfinite(presentationRemainderSeconds) ||
        presentationRemainderSeconds < 0.0 ||
        presentationRemainderSeconds > battleFixedDelta)
        throw std::runtime_error("Invalid battle preview frame");
    weatherParticles_=environment.weatherParticles;
    environment_ = cyberpunk::environment::outskirtLighting(environment,
        cyberpunk::environment::outskirtFixturePreviewEnabled(rain_ ? rain_->profile() : nullptr), rain_ ? rain_->profile() : nullptr);
    cyberpunk::environment::applyStationLights(environment_,stationActors_);
    if(rain_) environment_=rain_->presentationEnvironment(environment_,environment.mistEnabled);
    cyberpunk::environment::configureOutskirtPost(renderer,rain_?rain_->profile():nullptr,environment_);
    diffuse_.clear(renderer);
    BattlePerformance drawTrace("draw-battle", tick);
    const int hostTick = tick;
    tick = advanceArrival(hostTick);
    cameraPresentationRemainderSeconds_ = presentationRemainderSeconds;
    ensureScope(renderer);
    applyCameraNavigation(tick, width, height, cameraProbeAllowed);
    advanceRules(tick, width, height);
    advanceScriptedSequence(tick);
    advanceRecall(hostTick);
    sampleFrameCamera(hostTick, tick, width, height, presentationRemainderSeconds);
    // Headless camera qualification advances every gameplay and camera tick,
    // then draws the final frames. This avoids rendering thousands of unused
    // intermediate battle frames without changing the captured frame.
    if (hostTick < captureFastForwardUntil_ &&
        (!arrival_ || hostTick > arrival_->transitionEnd())) return;
    drawScene(renderer,hostTick,tick,width,height,presentationRemainderSeconds);
}

void BattlePresentation::ensureScope(IRenderBackend& renderer) {
    if (!scope_) {
        scopes_ = dynamic_cast<IWorldResourceScope*>(&renderer);
        require(scopes_ != nullptr, "Managed battle resources required");
        // Native cast resources previously escaped scene accounting. Reserve a
        // bounded allowance alongside the environment; this is a limit, not an allocation.
        const bool nativeCast=std::any_of(assets_->actors().begin(),assets_->actors().end(),
            [](const auto& actor){return !actor.nativeObject.empty();});
        const std::uint64_t actorBudget=nativeCast?256ull*1024ull*1024ull:0;
        scope_ = scopes_->createWorldResourceScope(rain_->resourceBudget()+cyberpunk::environment::OutdoorWind::resourceBudget+
            (foliage_?foliage_->additionalResourceBudget():0)+actorBudget);
        require(scope_ != 0, "Could not create battle GPU scope");
        require(scopes_->bindWorldResourceAssetGroup(scope_,assets_->field()->generation,1024ull*1024ull*1024ull),
            "Could not bind battle immutable asset group");
    }
    require(dynamic_cast<IWorldResourceScope*>(&renderer) == scopes_,
            "Battle renderer changed without release");
}

void BattlePresentation::prewarm(IRenderBackend& renderer) {
    if (prewarmed_) return;
    BattlePerformance trace("prewarm-battle");
    ensureScope(renderer);
    if (!atmosphere_) atmosphere_ = std::make_unique<render::AtmosphereSky>();
    { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("prepare-battle-atmosphere"); atmosphere_->prewarm(renderer,scope_); }
    { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("prepare-battle-rain"); rain_->prewarm(renderer,scope_); }
    { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("prepare-battle-surfaces"); surfaces_->prewarm(renderer,scope_); }
    { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("prepare-battle-foliage"); foliage_->prewarm(renderer,scope_); }
    {
        BattlePerformance shadowTrace("prepare-battle-shadows");
        auto* shadows = dynamic_cast<IWorldDirectionalShadow*>(&renderer);
        require(shadows != nullptr, "Directional-shadow renderer required");
        shadows->prewarmWorldDirectionalShadow(2048);
        auto* localShadows = dynamic_cast<IWorldLocalShadow*>(&renderer);
        require(localShadows != nullptr, "Local-shadow renderer required");
        localShadows->prewarmWorldLocalShadows();
        shadows->prewarmWorldSunShadows(cyberpunk::settings::graphicsSettings().sunShadows);
    }
    {
        BattlePerformance openingTrace("prepare-battle-opening-draw");
        const auto previousCamera = cameraPose_;
        cameraPose_ = arrival_ ? arrival_->camera(0, 16.0f / 9.0f) : placeCamera(battleFloorCameraPose(0, 16.0f / 9.0f, {}));
        drawScene(renderer, 0, 0, 640, 360, 0, true);
        cameraPose_ = previousCamera;
    }
    prewarmed_=true;
}

bool BattlePresentation::prewarmView(IRenderBackend& renderer,int width,int height,
    const cyberpunk::environment::WorldEnvironmentSnapshot& environment,
    const cyberpunk::environment::RainPresentation& rain) {
    // Each connected view prepares one of the station's placed probes.
    if(prewarmedViews_>=cyberpunk::environment::outskirtPlacedProbes().size())return false;
    BattlePerformance trace("prepare-battle-view");
    ensureScope(renderer);
    const auto previousCamera=cameraPose_;
    rainPresentation_=rain;weatherParticles_=environment.weatherParticles;
    environment_=cyberpunk::environment::outskirtLighting(environment,
        cyberpunk::environment::outskirtFixturePreviewEnabled(rain_->profile()),rain_->profile());
    cyberpunk::environment::applyStationLights(environment_,stationActors_);
    environment_=rain_->presentationEnvironment(environment_,environment.mistEnabled);
    cyberpunk::environment::configureOutskirtPost(renderer,rain_->profile(),environment_);
    diffuse_.clear(renderer);
    cameraPose_=arrival_?arrival_->camera(0,static_cast<float>(width)/height):
        placeCamera(battleFloorCameraPose(0,static_cast<float>(width)/height,{}));
    // Exercise the real connected view before the first playable field frame.
    // No arrival/rules/audio clocks or camera decisions advance here.
    drawScene(renderer,0,0,width,height,0);
    cameraPose_=previousCamera;
    invalidateMotionHistory();
    ++prewarmedViews_;
    return true;
}

void BattlePresentation::drawScene(IRenderBackend& renderer,int hostTick,int tick,int width,int height,
                              double presentationRemainderSeconds,bool prewarming) {
    engine::render::RenderPhaseScope viewPhase(renderer,"battle-view");
    if(boundary_ && boundaryRevision_ && !boundaryScope_) {
        boundaryScope_=scopes_->createWorldResourceScope(1024ull*1024ull);
        require(boundaryScope_!=0,"Could not create the updated station boundary scope");
    }
    framePreparation_={};frameCollection_={};
    const auto settingsRevision=cyberpunk::settings::graphicsPreferences().revision();
    if(graphicsRevision_!=settingsRevision) {invalidateMotionHistory();graphicsRevision_=settingsRevision;}
    frameSpecialized_={};
    std::string error;
    const auto rulesDocument = usesRules() ? rulesState() : nlohmann::json();
    const BattleRulesView rulesFrame(rulesDocument);
    const double arrivalTime = hostTick + presentationRemainderSeconds*60.0;
    const auto arrivalScale = [&](std::size_t index) {
        if(prewarming)return 1.0f;
        if(arriving())return arrival_->scale(index,arrivalTime);
        if(departing() && index<2)return BattleRecall::scale(recallTick_+presentationRemainderSeconds*60.0);
        if (recall_ && usesRules()) {
            const double recallTick = animation_->faintRecallTick(index, rulesFrame,
                rulesTick_ + presentationRemainderSeconds * 60.0);
            if (recallTick >= 0) return animation_->faintScale(index,rulesFrame,
                rulesTick_+presentationRemainderSeconds*60.0);
        }
        return 1.0f;
    };
    std::array<FaintVisualState,4> faintVisuals{};
    std::array<float,4> floorTint{1,1,1,1};
    if(recall_ && usesRules() && !prewarming && !arriving() && !departing())
        for(std::size_t i=0;i<4;++i) {
            const auto& plan=animation_->reactions()[i].faint;
            faintVisuals[i]=recall_->faintVisual(animation_->faintAge(i,rulesFrame,
                rulesTick_+presentationRemainderSeconds*60.0),plan?&*plan:nullptr);
            // Shared scene filter: simultaneous KOs must not darken it repeatedly.
            for(std::size_t c=0;c<4;++c)floorTint[c]=std::min(floorTint[c],faintVisuals[i].floor[c]);
        }
    const auto clock = animationClock(rulesFrame, hostTick, tick, presentationRemainderSeconds);
    std::array<BattleAnimation::Motion, 6> castMotions{};
    if (assets_->authoredCast())
        for (std::size_t index = 0; index < castMotions.size(); ++index)
            castMotions[index] = animation_->presentedMotion(index,rulesFrame,clock,arrival_.get(),arriving());
    Camera3D camera(cameraPose_.verticalFovDegrees,
                    static_cast<float>(width) / height,
                    cameraPose_.nearPlane, cameraPose_.farPlane);
    camera.setPosition(cameraPose_.position);
    camera.lookAt(cameraPose_.lookTarget, cameraPose_.up);
    glm::mat4 viewProjection = camera.getProjectionMatrix() * camera.getViewMatrix();
    const auto sunProjection=viewProjection;
    const bool temporalScene=!prewarming;
    if(temporalScene)render::jitterWorldTemporalProjection(glm::value_ptr(viewProjection),width,height,motionViews_[motionView_].frame+1);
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
    auto sceneExcluded=atmosphereBackdropNodes_;
    appendGltfSceneLodExclusions(*assets_->field(),assets_->fieldPose(),options.cameraPosition,
        std::array{.75f,1.f,1.25f,1.5f}.at(cyberpunk::settings::graphicsSettings().geometry),sceneExcluded);
    options.environment = environment_;

    if (!prewarming && environment_.enabled) {
        require(atmosphere_ != nullptr,"Battle atmosphere must be prewarmed");
    }
    const auto trail = animation_->trail(rulesFrame, clock);
    GltfSceneDrawStats stats;
    const auto environment = moveEnvironmentColor(rulesFrame, presentationRemainderSeconds);
    options.tint = {environment.multiplier[0], environment.multiplier[1], environment.multiplier[2], 1};
    if (arriving()) {
        const auto tint=arrival_->arenaTint(arrivalTime);
        options.tint={tint.r,tint.g,tint.b,1};
    }
    const auto baseOptions = options;
    std::span<const std::uint8_t> trainerLodLevels;
    const auto cachedExcluded=cyberpunk::environment::outskirtCachedSceneExclusions(
        *assets_->field(),assets_->fieldPose(),atmosphereBackdropNodes_,cyberpunk::settings::graphicsSettings().geometry);
    auto sceneRevision=prepareGltfSceneContentRevision(*assets_->field(),assets_->fieldPose(),cachedExcluded);
    if(boundaryRevision_) {
        render::WorldShadowContent hash;
        hash.add(sceneRevision.generation);
        hash.add(boundaryRevision_);
        sceneRevision.generation=hash.value;
    }
    ++framePreparation_[0];
    GltfSceneViewFamily family(&collectionScheduler_);
    std::size_t collectedField=0;
    const auto actorCount=assets_->authoredCast()?assets_->actors().size():slots.size();
    std::vector<std::size_t> collectedActors(actorCount),visibleCast;
    std::vector<glm::mat4> placements(actorCount);
    {
        engine::render::RenderPhaseScope phase(renderer,"scene-collect");
        require(family.collect(assets_->field(),assets_->fieldPose(),
            baseOptions.instanceTransform,collectedField,&error),error);
        if(assets_->authoredCast()) {
            for(std::size_t index=0;index<assets_->actors().size();++index) {
                if(!assets_->actors()[index].nativeObject.empty() || arrivalScale(index)<=0 ||
                    animation_->hidden(index,rulesFrame,castMotions[index],clock))continue;
                {
                    engine::render::RenderPhaseScope preparePhase(renderer,"actor-prepare");
                    BattlePerformance poseTrace(prewarming?"prepare-actor":"pose-actor",hostTick,static_cast<int>(index));
                    animation_->sampleCastPose(index,castMotions[index],clock,arrival_!=nullptr,
                        arriving(),sequence_.state());
                    ++framePreparation_[1];
                }
                if(animation_->hidden(index,rulesFrame,castMotions[index],clock))continue;
                const auto& actor=assets_->actors()[index];
                const auto& pose=animation_->castPose(index);
                placements[index]=glm::translate(glm::mat4(1),animation_->actorPosition(index,trail)) *
                    glm::rotate(glm::mat4(1),actor.yawRadians,glm::vec3(0,1,0)) *
                    glm::scale(glm::mat4(1),glm::vec3(actor.scale*arrivalScale(index))) *
                    glm::translate(glm::mat4(1),animation_->modelOffset(index,castMotions[index],pose));
                if (index == 4 && actor.hairMotionProfile && !prewarming) {
                    const auto head = glm::vec3(placements[index][3]) + glm::vec3(0.f, 1.65f * actor.scale, 0.f);
                    animation_->applyTrainerHair(placements[index], hostTick,
                        wind_.characterWind(characterWind_, head), characterWind_.seconds);
                    trainerLodLevels = motionViews_[motionView_].trainerLod.updateForView(
                        *assets_->models()[index], pose, placements[index], baseOptions);
                }
                std::array<float,16> transform;
                std::copy_n(glm::value_ptr(placements[index]),16,transform.begin());
                require(family.collect(assets_->models()[index],pose,transform,collectedActors[index],&error),error);
                visibleCast.push_back(index);
            }
        } else {
            for(std::size_t index=0;index<slots.size();++index) {
                {
                    engine::render::RenderPhaseScope preparePhase(renderer,"actor-prepare");
                    animation_->sampleStandInPose(index,clock,sequence_.state());++framePreparation_[1];
                }
                placements[index]=glm::translate(glm::mat4(1),slots[index].position) *
                    glm::rotate(glm::mat4(1),index<2?0.f:3.14159265f,glm::vec3(0,1,0));
                std::array<float,16> transform;
                std::copy_n(glm::value_ptr(placements[index]),16,transform.begin());
                require(family.collect(assets_->wes(),animation_->standInPose(index),transform,
                    collectedActors[index],&error),error);
                visibleCast.push_back(index);
            }
        }
    }
    BattleArrival::Effects arrivalEffects;
    std::vector<BattlePokeBall::Collected> collectedBalls;
    if(!prewarming && arriving()) {
        arrivalEffects=arrival_->sampleEffects(arrivalTime,cameraPose_,viewProjection,height);
        arrival_->collectBalls(family,arrivalTime,collectedBalls);
        if(assets_->authoredCast())for(auto index:visibleCast)if(index>=4) {
            const auto& pose=animation_->castPose(index);
            const auto hand=placements[index]*pose.global[assets_->heldBallNodes()[index-4]];
            arrival_->collectHeldBall(family,index,arrivalTime,hand,collectedBalls);
        }
    }
    struct CollectedGhost { std::size_t object;std::array<float,16> placement;float alpha; };
    std::vector<std::vector<CollectedGhost>> collectedGhosts(actorCount);
    struct NativeActor {
        std::size_t index;
        render::ModelRenderFrame frame;
        std::uint64_t object,resourceRevision;
        std::vector<std::uint64_t> ghosts;
    };
    std::unique_ptr<render::ModelRenderCollection> nativeFamily;
    std::vector<NativeActor> nativeActors;
    {
        engine::render::RenderPhaseScope phase(renderer,"specialized-collect");
        collectionScheduler_.collectIndependent([&] {
        if(assets_->authoredCast()) {
            for(auto index:visibleCast) {
                if(static_cast<int>(index)!=trail.actor)continue;
                const auto& actor=assets_->actors()[index];
                for(std::size_t i=0;i<trail.ghosts.size();++i) {
                    if(trail.ghosts[i].alpha<=0)continue;
                    const auto& pose=animation_->sampleTrailPose(trail,i);
                    const auto placement=glm::translate(glm::mat4(1),animation_->ghostPosition(index,trail,i)) *
                        glm::rotate(glm::mat4(1),actor.yawRadians,glm::vec3(0,1,0)) *
                        glm::scale(glm::mat4(1),glm::vec3(actor.scale)) *
                        glm::translate(glm::mat4(1),actor.modelOffset);
                    CollectedGhost ghost{};ghost.alpha=trail.ghosts[i].alpha;
                    std::copy_n(glm::value_ptr(placement),16,ghost.placement.begin());
                    require(family.collect(assets_->models()[index],pose,ghost.placement,ghost.object,&error),error);
                    collectedGhosts[index].push_back(ghost);++frameSpecialized_[2];
                }
            }
            for(std::size_t index=0;index<assets_->actors().size();++index) {
                const auto& actor=assets_->actors()[index];
                if(actor.nativeObject.empty() || arrivalScale(index)<=0 ||
                    animation_->hidden(index,rulesFrame,castMotions[index],clock))continue;
                if(!nativeFamily)nativeFamily=std::make_unique<render::ModelRenderCollection>(plugins_.model());
                NativeActor collected{};collected.index=index;
                auto& frame=collected.frame;
                frame.prewarmOnly=prewarming;frame.environment=environment_;frame.resourceScope=scope_;
                frame.temporalMaterial=render::WorldTemporalMaterial::Character;
                frame.groundPlaneEnabled=true;frame.groundClearance=0.0025f;frame.lightingPreset=1;
                frame.renderer=&renderer;frame.assetId=actor.slot.c_str();frame.phloPath=actor.nativeObject.c_str();
                frame.animation=castMotions[index].animation->c_str();frame.animationTime=castMotions[index].time;
                frame.looping=castMotions[index].animation==&actor.idleAnimation;
                const auto position=animation_->actorPosition(index,trail);
                std::copy_n(glm::value_ptr(position),3,frame.position);
                frame.yawRadians=actor.yawRadians;frame.scale=actor.scale*arrivalScale(index);
                if(index<4)std::copy_n(faintVisuals[index].actor.data(),4,frame.tint);
                std::copy_n(baseOptions.cameraPosition.data(),3,frame.cameraPosition);
                std::copy_n(baseOptions.cameraTarget.data(),3,frame.cameraTarget);
                std::copy_n(glm::value_ptr(cameraPose_.up),3,frame.cameraUp);
                frame.verticalFovDegrees=cameraPose_.verticalFovDegrees;
                frame.nearPlane=cameraPose_.nearPlane;frame.farPlane=cameraPose_.farPlane;
                frame.width=baseOptions.surfaceWidth;frame.height=baseOptions.surfaceHeight;
                if(temporalScene) {
                    const auto jitter=render::worldTemporalJitter(motionViews_[motionView_].frame+1);
                    frame.projectionOffset[0]=2*jitter[0]/width;
                    frame.projectionOffset[1]=-2*jitter[1]/height;
                }

                collected.object=nativeFamily->collect(frame);
                collected.resourceRevision=nativeFamily->resourceRevision(collected.object);++frameSpecialized_[0];
                if(static_cast<int>(index)==trail.actor) {
                    auto ghost=frame;ghost.translucent=true;ghost.unlit=true;
                    ghost.animation=trail.attack.animation->c_str();ghost.looping=false;
                    for(std::size_t i=0;i<trail.ghosts.size();++i) {
                        ++ghost.poseSlot;
                        if(trail.ghosts[i].alpha<=0)continue;
                        ghost.animationTime=animation_->ghostTime(trail,i);
                        const auto ghostPosition=animation_->ghostPosition(index,trail,i);
                        std::copy_n(glm::value_ptr(ghostPosition),3,ghost.position);ghost.tint[3]=trail.ghosts[i].alpha;
                        collected.ghosts.push_back(nativeFamily->collect(ghost));++frameSpecialized_[2];
                    }
                }
                nativeActors.push_back(std::move(collected));
            }
        }
        }, !prewarming ? std::function<void()>([&]{foliage_->collect(environment_);}) :
            std::function<void()>{});
    }
    using GeometryKey=std::tuple<int,render::WorldShadowCasters,bool,bool,std::array<float,16>>;
    struct PlannedGeometry { GeometryKey key;GltfSceneDrawOptions options;std::size_t view;
        std::vector<std::array<float,3>> emission; };
    std::vector<PlannedGeometry> plannedGeometry;
    const auto geometryKey=[&](bool shadow,const float* matrix,const render::WorldPlanarReflectionView* reflection,
        render::WorldShadowCasters casters,bool screen,const render::WorldLocalReflectionFace* local,bool probe) {
        auto projection=baseOptions.viewProjectionMatrix;
        if(matrix)std::copy_n(matrix,16,projection.begin());
        else if(reflection)projection=reflection->viewProjection;
        else if(local)projection=local->viewProjection;
        return GeometryKey{shadow?1:reflection?2:local?3:0,casters,screen,probe,projection};
    };
    auto planGeometry = [&](bool shadowPass, const float* shadowMatrix = nullptr, const render::WorldPlanarReflectionView* reflection = nullptr,
                            render::WorldShadowCasters casters = render::WorldShadowCasters::All, bool contactDepth = false, bool screenSource=false, const render::WorldLocalReflectionFace* localFace=nullptr, render::WorldMotionHistory* motion=nullptr,bool probeCapture=false) {
    (void)contactDepth;
    (void)motion;
    auto options = baseOptions;
    options.motionHistory=nullptr;options.motionObject=1;
    if(localFace)cyberpunk::environment::applyOutskirtReflectionView(options,*localFace);
    if (reflection) {
        options.viewProjectionMatrix=reflection->viewProjection;
        options.cullingViewProjection=reflection->viewProjection;
        options.cameraPosition=reflection->cameraPosition;
        options.cameraTarget[1]=2*reflection->height-options.cameraTarget[1];
        options.cameraForward[1]=-options.cameraForward[1];
        options.surfaceWidth=reflection->width; options.surfaceHeight=reflection->heightPixels;
    }
    if (shadowMatrix && !engine::env::flagEnabled("PHLOSION_DISABLE_SHADOW_CULLING")) {
        options.cullingViewProjection.emplace();
        std::copy_n(shadowMatrix,16,options.cullingViewProjection->begin());
    }
    if (environment_.enabled) options.excludedNodes = (shadowPass || localFace) ? cachedExcluded : sceneExcluded;
    options.environment=surfaces_->materialEnvironment(environment_);
    options.emissiveFactors=fixtures_.update(environment_,
        cyberpunk::environment::outskirtFixturePreviewEnabled(rain_ ? rain_->profile() : nullptr),reflection!=nullptr || screenSource || localFace);
        if(probeCapture){options.emissiveFactors=fixtures_.probeEmission();options.probeEmissionChannels=fixtures_.probeChannels();}
    const bool hasStatic=casters!=render::WorldShadowCasters::Dynamic;
    const bool drawGhosts=!shadowPass && !reflection && !localFace;
    std::vector<GltfSceneViewRequest> requests;
    if(hasStatic) {
        auto fieldOptions=options;
        if (!shadowPass && !reflection && !localFace && !screenSource && !prewarming) {
            fieldOptions.cullingViewProjection = fieldOptions.viewProjectionMatrix;
            fieldOptions.retainCulledMotion = true;
        }
        if(!shadowPass && !probeCapture)fieldOptions.tint=floorTint;
        requests.push_back({collectedField,fieldOptions});
    }
    if(casters!=render::WorldShadowCasters::Static) {
        auto actorOptions=options;
        actorOptions.temporalMaterial=render::WorldTemporalMaterial::Character;
        actorOptions.cullSkinnedShadow=shadowPass && shadowMatrix;
            if(!actorOptions.cullSkinnedShadow)actorOptions.cullingViewProjection.reset();
        actorOptions.excludedNodes={};actorOptions.emissiveFactors={};
        actorOptions.environment=environment_;actorOptions.tint={1,1,1,1};
        for(auto index:visibleCast) {
            if (index == 4 && assets_->authoredCast() && assets_->actors()[index].hairMotionProfile) {
                actorOptions.skinnedLodCamera = baseOptions.cameraPosition;
                actorOptions.skinnedLodLevels = trainerLodLevels;
            } else {
                actorOptions.skinnedLodCamera.reset();
                actorOptions.skinnedLodLevels = {};
            }
            std::copy_n(glm::value_ptr(placements[index]),16,actorOptions.instanceTransform.begin());
            actorOptions.motionObject=16+index;
            actorOptions.tint=index<4?faintVisuals[index].actor:std::array<float,4>{1,1,1,1};
            requests.push_back({collectedActors[index],actorOptions});
            if(drawGhosts)for(const auto& ghost:collectedGhosts[index]) {
                auto ghostOptions=actorOptions;ghostOptions.instanceTransform=ghost.placement;
                ghostOptions.materialMode=255;ghostOptions.translucent=true;
                ghostOptions.tint={1,1,1,ghost.alpha};
                requests.push_back({ghost.object,ghostOptions});
            }
        }
    }
    if(casters!=render::WorldShadowCasters::Static)for(const auto& ball:collectedBalls) {
        auto ballOptions=options;
        ballOptions.excludedNodes={};ballOptions.emissiveFactors={};
        ballOptions.temporalMaterial=render::WorldTemporalMaterial::Geometry;
        ballOptions.environment=environment_;ballOptions.tint={1,1,1,1};
        ballOptions.motionObject=ball.motionObject;ballOptions.instanceTransform=ball.placement;
        requests.push_back({ball.object,ballOptions});
    }
    if(casters!=render::WorldShadowCasters::Static && nativeFamily)for(const auto& actor:nativeActors) {
        auto frame=actor.frame;
        if(shadowPass || reflection || localFace)frame.projectionOffset[0]=frame.projectionOffset[1]=0;
        frame.motionHistory=nullptr;frame.motionObject=16+actor.index;
        std::copy_n(options.cameraPosition.data(),3,frame.cameraPosition);
        std::copy_n(options.cameraTarget.data(),3,frame.cameraTarget);
        frame.width=options.surfaceWidth;frame.height=options.surfaceHeight;
        if(localFace)cyberpunk::environment::applyOutskirtReflectionView(frame,*localFace);
        nativeFamily->plan(actor.object,frame);
        if(drawGhosts)for(auto ghost:actor.ghosts)nativeFamily->plan(ghost,frame);
    }
    std::size_t id;
    require(family.planView(requests,id,&error),error);
    PlannedGeometry planned{geometryKey(shadowPass,shadowMatrix,reflection,casters,screenSource,localFace,probeCapture),options,id,{}};
    planned.emission.assign(options.emissiveFactors.begin(),options.emissiveFactors.end());
    planned.options.emissiveFactors={};
    plannedGeometry.push_back(std::move(planned));
    };
    auto drawGeometry = [&](bool shadowPass, const float* shadowMatrix = nullptr, const render::WorldPlanarReflectionView* reflection = nullptr,
                            render::WorldShadowCasters casters = render::WorldShadowCasters::All, bool contactDepth = false, bool screenSource=false, const render::WorldLocalReflectionFace* localFace=nullptr, render::WorldMotionHistory* motion=nullptr,bool probeCapture=false) {
    engine::render::WorldViewSubmission submission(renderer,!prewarming);
    const auto key=geometryKey(shadowPass,shadowMatrix,reflection,casters,screenSource,localFace,probeCapture);
    const auto found=std::find_if(plannedGeometry.begin(),plannedGeometry.end(),[&](const auto& p){return p.key==key;});
    require(found!=plannedGeometry.end(),"Unplanned scene geometry view");
    auto options=found->options;options.emissiveFactors=found->emission;options.motionHistory=motion;
    const bool hasStatic=casters!=render::WorldShadowCasters::Dynamic;
    const bool drawGhosts=!shadowPass && !reflection && !localFace;
    const auto collectedView=family.plannedView(found->view);
    {
        BattlePerformance fieldTrace(prewarming?"prepare-field":shadowPass?"shadow-field":"draw-field",hostTick);
        engine::render::RenderCpuPhaseScope phase(renderer,"static-geometry");
        if(hasStatic)require(collectedView.drawWithMotion(renderer,0,motion,stats,&error),error);
    }
    if(casters==render::WorldShadowCasters::Static && !localFace)return;
    std::size_t actorRequest=hasStatic?1:0;
    options.cullingViewProjection.reset();
    { engine::render::RenderCpuPhaseScope phase(renderer,"foliage");
    if (!prewarming) foliage_->draw(renderer,scope_,environment_,glm::make_vec3(options.cameraPosition.data()),glm::make_vec3(options.cameraForward.data()),shadowMatrix ? shadowMatrix : options.viewProjectionMatrix.data(),options.surfaceWidth,options.surfaceHeight,shadowPass,motion);
    }
    if(casters==render::WorldShadowCasters::Static)return;
    if(boundary_) {
        auto boundaryOptions=options;
        boundaryOptions.motionObject=2;
        if(boundaryScope_) boundaryOptions.resourceScope=boundaryScope_;
        boundary_->draw(renderer,boundaryOptions);
    }
    engine::render::RenderCpuPhaseScope actorPhase(renderer,"actors");
    options.excludedNodes = {};
    options.emissiveFactors = {};
    options.environment=environment_;
    options.tint={1,1,1,1};
    if (!prewarming && !shadowPass && !reflection && !contactDepth && !screenSource && (vfxPlugin_.activeCount() > 0 || !arrivalEffects.empty())) {
        // Clearing depth forces an actor redraw. Keep composed depth through
        // the camera and throw shots until particles need actor-only occlusion.
        auto* depth = dynamic_cast<IWorldDepthControl*>(&renderer);
        require(depth && depth->clearWorldDepth(), "Battle VFX needs world depth composition support");
    }
    if (assets_->authoredCast()) {
        for (auto index:visibleCast) {
            BattlePerformance actorTrace(prewarming ? "prepare-actor" : shadowPass ? "shadow-actor" : "draw-actor", hostTick, static_cast<int>(index));
            const auto& placement=placements[index];
            std::copy_n(glm::value_ptr(placement),16,options.instanceTransform.begin());
            options.motionObject=16+index;
            options.temporalMaterial=render::WorldTemporalMaterial::Character;
            require(collectedView.drawWithMotion(renderer,actorRequest++,motion,stats,&error),error);
            ++framePreparation_[2];
            if(drawGhosts)for(std::size_t i=0;i<collectedGhosts[index].size();++i) {
                require(collectedView.drawWithMotion(renderer,actorRequest++,motion,stats,&error),error);++frameSpecialized_[3];
            }
        }
        for(const auto& actor:nativeActors) {
            BattlePerformance nativeTrace(prewarming?"prepare-native":shadowPass?"shadow-native":"draw-native",
                hostTick,static_cast<int>(actor.index));
            auto frame=actor.frame;
        if(shadowPass || reflection || localFace)frame.projectionOffset[0]=frame.projectionOffset[1]=0;
            frame.motionHistory=motion;frame.motionObject=16+actor.index;
            std::copy_n(options.cameraPosition.data(),3,frame.cameraPosition);
            std::copy_n(options.cameraTarget.data(),3,frame.cameraTarget);
            frame.width=options.surfaceWidth;frame.height=options.surfaceHeight;
            if(localFace)cyberpunk::environment::applyOutskirtReflectionView(frame,*localFace);
            nativeFamily->draw(actor.object,frame);++frameSpecialized_[1];
            if(drawGhosts)for(auto ghost:actor.ghosts){nativeFamily->draw(ghost,frame);++frameSpecialized_[3];}
        }
    } else {
        for (std::size_t i=0;i<visibleCast.size();++i) {
            require(collectedView.drawWithMotion(renderer,actorRequest++,motion,stats,&error),error);
            ++framePreparation_[2];
        }
    }
    for(std::size_t i=0;i<collectedBalls.size();++i)
        require(collectedView.drawWithMotion(renderer,actorRequest++,motion,stats,&error),error);
    };
    const auto rainMapJobs=!prewarming && rain_
        ?rain_->planRainMaps(environment_,baseOptions.cameraPosition,cyberpunk::environment::outskirtProbeRevision(scope_,sceneRevision)):std::vector<render::WorldRainMap::Job>{};
    render::WorldRectShadowPlan localShadowPlan;
    if(!prewarming && !engine::env::flagEnabled("PHLOSION_DISABLE_LOCAL_SHADOWS")) {
        auto* local=dynamic_cast<IWorldLocalShadow*>(&renderer);require(local!=nullptr,"Local-shadow renderer required");
        const auto contents=cyberpunk::environment::outskirtShadowCacheKey(scope_,sceneRevision);
        localShadowPlan=render::planWorldRectShadowsCachedByLight(*local,environment_,[&](auto light,const auto& view) {
            if(!contents.scene)return render::WorldShadowCacheKey{};
            return staticShadowKeys_.key(light,contents,*assets_->field(),assets_->fieldPose(),cachedExcluded,view);
        },engine::env::flagEnabled("PHLOSION_REFRESH_STATIC_SHADOW_CACHE"),baseOptions.cameraPosition);
    }
    render::WorldShadowSchedule::Plan scheduledShadows;
    if(!prewarming && !engine::env::flagEnabled("PHLOSION_DISABLE_LOCAL_SHADOWS")) {
        auto* local=dynamic_cast<IWorldLocalShadow*>(&renderer);
        std::vector<std::size_t> dynamicObjects;
        for(auto index:visibleCast)dynamicObjects.push_back(collectedActors[index]);
        for(const auto& ball:collectedBalls)dynamicObjects.push_back(ball.object);
        scheduledShadows=shadowSchedule_.prepare(*local,std::move(localShadowPlan),scope_,
            cyberpunk::environment::outskirtShadowUpdateBudget(),[&](auto,const auto& view) {
            render::WorldShadowContent hash;
            hash.add(family.shadowContentRevision(dynamicObjects,render::worldShadowCasterProjection(view)));
            if(foliage_)hash.add(foliage_->shadowRevision(environment_,glm::make_vec3(baseOptions.cameraPosition.data()),render::worldShadowCasterProjection(view).data()));
            // Track replacements of the station mesh separately from its owning scene.
            hash.add(scope_);
            if(boundaryRevision_) hash.add(boundaryRevision_);
            for(const auto& actor:nativeActors) {
                const auto& f=actor.frame;hash.add(actor.resourceRevision);
                hash.bytes(f.phloPath,std::strlen(f.phloPath));hash.bytes(f.animation,std::strlen(f.animation));
                hash.add(f.animationTime);hash.add(f.looping);hash.add(f.position);hash.add(f.yawRadians);hash.add(f.scale);
                hash.add(f.groundPlaneEnabled);hash.add(f.groundPlaneY);hash.add(f.groundClearance);
            }
            return hash.value;
        });
    }
    auto sunInput=cyberpunk::environment::outskirtSunShadowInput(environment_,baseOptions.cameraPosition,
        baseOptions.cameraForward,sunProjection,cyberpunk::settings::graphicsSettings().sunShadows,
        !prewarming && !engine::env::flagEnabled("PHLOSION_DISABLE_DIRECTIONAL_SHADOWS"));
    sunInput.view=std::uint64_t(scope_)*8+motionView_+1;sunInput.sceneRevision=cyberpunk::environment::outskirtProbeRevision(scope_,sceneRevision);
    sunInput.deltaSeconds=std::min(1.f,float(std::max(0,hostTick-motionViews_[motionView_].tick))/60.f);
    const auto* sunRenderer=dynamic_cast<IWorldDirectionalShadow*>(&renderer);
    sunInput.cut=!motionViews_[motionView_].valid || !sunRenderer || sunRenderer->worldSunShadowIdentity()!=sunInput.view;
    sunInput.frame=motionViews_[motionView_].frame+1;sunInput.width=unsigned(width);sunInput.height=unsigned(height);
    const auto sunPlan=sunShadows_.prepare(sunInput);
    {
        engine::render::RenderPhaseScope phase(renderer,"view-plan");
        planGeometry(false);
        for(const auto& job:rainMapJobs) {
            planGeometry(true,job.view.viewProjection.data(),nullptr,render::WorldShadowCasters::Static);
            planGeometry(true,job.view.viewProjection.data(),nullptr,render::WorldShadowCasters::Dynamic);
        }
        for(unsigned tile=0;tile<9;++tile)if(sunPlan.drawMask&(1u<<tile)) {
            const auto& direction=sunPlan.draws[tile];
            planGeometry(true,direction.viewProjection.data(),nullptr,direction.staticOnly?render::WorldShadowCasters::Static:render::WorldShadowCasters::All);
        }
        for(unsigned shadowIndex=0;shadowIndex<scheduledShadows.shadows.entries.size();++shadowIndex) {
            if(!scheduledShadows.refresh[shadowIndex])continue;
            const auto& entry=scheduledShadows.shadows.entries[shadowIndex];
            if(entry.admission==render::WorldShadowCacheResult::Draw)
                planGeometry(true,render::worldShadowCasterProjection(entry.view).data(),nullptr,render::WorldShadowCasters::Static);
            planGeometry(true,render::worldShadowCasterProjection(entry.view).data(),nullptr,
                entry.view.staticOnly?render::WorldShadowCasters::Static:entry.admission==render::WorldShadowCacheResult::Unavailable?render::WorldShadowCasters::All:render::WorldShadowCasters::Dynamic);
        }

    if (width>=128 && height>=128 && !prewarming && environment_.enabled && rain_ && rain_->profile() &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_LOCAL_REFLECTIONS") &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_SCENE_RADIANCE")) {
        BattlePerformance trace("battle-placed-probes",hostTick);
        const auto probes=cyberpunk::environment::outskirtPlacedProbes();
        constexpr std::array<std::uint64_t,2> ids{3,4};
        const auto revision=cyberpunk::environment::outskirtProbeRevision(scope_,sceneRevision);
        for(const auto& face:reflectionProbes_.captureViews(renderer,ids,probes,revision,baseOptions.cameraPosition,environment_.animationSeconds))
            planGeometry(false,nullptr,nullptr,render::WorldShadowCasters::Static,false,true,&face,nullptr,true);
    }
        std::string planError;
        const auto prepareFoliage=[&] {
            if(!prewarming)for(const auto& planned:plannedGeometry) {
                const auto kind=std::get<0>(planned.key);
                if(kind!=3 && std::get<1>(planned.key)==render::WorldShadowCasters::Static)continue;
                const auto& options=planned.options;
                const auto& matrix=kind==1?std::get<4>(planned.key):options.viewProjectionMatrix;
                foliage_->prepareView(environment_,glm::make_vec3(options.cameraPosition.data()),matrix.data());
            }
        };
        require(family.preparePlannedViews(&planError,prepareFoliage),planError);
        std::optional<render::WorldDeformationBatch> deformations;
        if(!prewarming)deformations.emplace(renderer);
        if(!prewarming) {
            family.prepareDeformations(renderer);
            if(foliage_)foliage_->prepareDeformations(renderer);
            render::prepareWorldDeformations(renderer,motionHistory_.deformationPalettes());
        }
        if(nativeFamily)nativeFamily->prepare();
        if(deformations)deformations->commit();
        frameCollection_=family.stats();
    }
    for(const auto& job:rainMapJobs) {
        render::RenderPhaseScope phase(renderer,"rain-map");
        const auto key=geometryKey(true,job.view.viewProjection.data(),nullptr,render::WorldShadowCasters::Static,false,nullptr,false);
        const auto found=std::find_if(plannedGeometry.begin(),plannedGeometry.end(),[&](const auto& p){return p.key==key;});
        require(found!=plannedGeometry.end(),"Unplanned rain-map geometry");
        const auto view=family.plannedView(found->view);
        rain_->renderRainMap(renderer,scope_,job,[&](std::size_t& cursor,std::size_t proxies,std::uint64_t triangles,bool& complete) {
            GltfSceneDrawStats stats;std::string error;
            require(view.drawBudgeted(renderer,0,cursor,proxies,triangles,complete,stats,&error),error);
        },[&] {drawGeometry(true,job.view.viewProjection.data(),nullptr,render::WorldShadowCasters::Dynamic);});
    }
    if(!prewarming && surfaces_) {
        render::WorldTemporalView wetView{std::uint64_t(scope_)*8+motionView_+1,1,motionViews_[motionView_].frame+1,width,height,false};
        wetView.cameraValid=true;wetView.viewProjection=baseOptions.viewProjectionMatrix;wetView.cameraPosition=baseOptions.cameraPosition;
        surfaces_->bind(renderer,scope_,environment_,wetView);
    }
    const bool nativeMotion=!prewarming && (temporalScene || env::flagEnabled("PHLOSION_NATIVE_MOTION"));
    std::unique_ptr<render::WorldMotionCapture> motionCapture;
    render::WorldTemporalView temporalView;
    auto& motionState=motionViews_[motionView_];
    std::string motionShot;
    if(!prewarming && (nativeMotion || env::flagEnabled("PHLOSION_CAPTURE_MOTION_HISTORY"))) {
        motionShot=freeCamera_.active() ? "free" : departing() ? "recall" : knockoutCamera_ ? "knockout" : arriving() ?
            "arrival/"+std::to_string(arrival_->cameraShot(arrivalTime)) : cameraDirector_.motionShot();
        render::WorldMotionView view;
        view.identity=motionView_+1;view.generation=1;view.frame=++motionState.frame;
        ++motionFrames_;view.width=width;view.height=height;
        view.viewProjection=baseOptions.viewProjectionMatrix;
        view.reset=!motionState.valid || motionState.shot!=motionShot ||
            glm::distance(motionState.camera,cameraPose_.position)>3.f ||
            glm::dot(motionState.forward,cameraPose_.forward)<.5f;
        motionCapture=std::make_unique<render::WorldMotionCapture>(motionHistory_,view);
        temporalView={std::uint64_t(scope_)*8+view.identity,view.generation,view.frame,width,height,!motionHistory_.validView()};
            temporalView.cameraValid=true;temporalView.viewProjection=view.viewProjection;
            if(temporalScene)temporalView.jitterPixels=render::worldTemporalJitter(view.frame);
            temporalView.cameraPosition=baseOptions.cameraPosition;
            temporalView.deltaSeconds=motionState.valid?float(std::max(0,hostTick-motionState.tick))/60.f:0.f;
            motionState.tick=hostTick;
    }
    if(!prewarming)wind_.prepare(renderer,scope_,environment_,baseOptions.cameraPosition,baseOptions.cameraForward);
    render::WorldCloudView cloudView;
    const bool renderClouds=nativeMotion && environment_.enabled;
    if(renderClouds) {
        cloudView=atmosphere_->cloudView(scope_,environment_,temporalView,cyberpunk::settings::graphicsSettings().clouds);
        atmosphere_->prepareClouds(renderer,cloudView);
    }
    auto* shadows=dynamic_cast<IWorldDirectionalShadow*>(&renderer);
    if(shadows && !prewarming) {
        require(shadows->setWorldSunShadowPlan(sunPlan),"Sun shadow plan admission");
        engine::render::RenderPhaseScope phase(renderer,"shadow");
        for(unsigned tile=0;tile<9;++tile)if(sunPlan.drawMask&(1u<<tile)) {
            const auto& view=sunPlan.draws[tile];
            require(shadows->beginWorldDirectionalShadow(view),"Sun cascade admission");
            drawGeometry(true,view.viewProjection.data(),nullptr,view.staticOnly?render::WorldShadowCasters::Static:render::WorldShadowCasters::All);
            require(shadows->endWorldDirectionalShadow(),"Sun cascade close");
        }
    }
    if (!prewarming && !engine::env::flagEnabled("PHLOSION_DISABLE_LOCAL_SHADOWS")) {
        engine::render::RenderPhaseScope phase(renderer,"local-shadows");
        auto* localShadows = dynamic_cast<IWorldLocalShadow*>(&renderer);
        require(localShadows != nullptr, "Local-shadow renderer required");
        scheduledShadows.execute(*localShadows,[&](std::size_t,const auto& view,auto casters) {
            drawGeometry(true,render::worldShadowCasterProjection(view).data(),nullptr,casters);
        });
    }
    if(!prewarming) {
        BattlePerformance trace("battle-indirect-lighting",hostTick);
        diffuse_.apply(renderer,environment_,baseOptions.cameraPosition,baseOptions.viewProjectionMatrix,
            fixtures_.probeGains(environment_,cyberpunk::environment::outskirtFixturePreviewEnabled(rain_?rain_->profile():nullptr)),
            scope_,cyberpunk::environment::outskirtProbeRevision(scope_,sceneRevision));
    }
    if (width>=128 && height>=128 && !prewarming && environment_.enabled && rain_ && rain_->profile() &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_LOCAL_REFLECTIONS") &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_SCENE_RADIANCE")) {
        BattlePerformance trace("battle-placed-probes",hostTick);
        const auto probes=cyberpunk::environment::outskirtPlacedProbes();
        constexpr std::array<std::uint64_t,2> ids{3,4};
        const auto revision=cyberpunk::environment::outskirtProbeRevision(scope_,sceneRevision);
        reflectionProbes_.update(renderer,ids,probes,revision,surfaces_->materialEnvironment(environment_),
            fixtures_.probeGains(environment_,cyberpunk::environment::outskirtFixturePreviewEnabled(rain_->profile())),
            cyberpunk::environment::outskirtProbeFaceBudget(),
            [&](const auto& view){drawGeometry(false,nullptr,nullptr,render::WorldShadowCasters::Static,false,true,&view,nullptr,true);},
            [&](const auto& view,const auto& lighting){
                atmosphere_->draw(renderer,scope_,lighting,view.position,view.viewProjection.data(),view.resolution,view.resolution);
            });
    }


    if (nativeMotion || (!prewarming && environment_.enabled &&
        rain_ && rain_->profile() &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_CONTACT_VISIBILITY"))) {
        BattlePerformance trace("battle-contact-depth",tick); engine::render::RenderPhaseScope gpuPhase(renderer,"contact-depth");
        const auto contactGeometry=[&]{
            drawGeometry(false,nullptr,nullptr,render::WorldShadowCasters::All,true);
        };
        if(nativeMotion) {
            auto* surface=dynamic_cast<render::IWorldSurfaceBuffer*>(&renderer);
            render::WorldClusteredLightingView lights;
            lights.environment=surfaces_->materialEnvironment(environment_);lights.camera=baseOptions.cameraPosition;lights.forward=baseOptions.cameraForward;
            require(surface && surface->beginWorldSurfaceCompositionCapture(glm::value_ptr(viewProjection),width,height,lights),
                "Native battle motion surface unavailable");
            try {
                drawGeometry(false,nullptr,nullptr,render::WorldShadowCasters::All,true,false,nullptr,&motionHistory_);
                require(surface->endWorldSurfaceBuffer(),"Native battle motion capture failed");
                {
                    engine::render::RenderPhaseScope phase(renderer,"clustered-lighting");
                    // Same view/profile as the evaluated primary surfaces.
                    require(surface->resolveWorldClusteredLighting(lights),"Clustered lighting failed");
                }
                if(temporalScene)require(surface->beginWorldTemporalScene(temporalView),"Temporal battle begin failed");
                if(cyberpunk::environment::outskirtContactVisibilityEnabled() && !env::flagEnabled("PHLOSION_DISABLE_CONTACT_VISIBILITY"))
                    require(surface->resolveWorldSurfaceContact(render::packWorldContactVisibility(glm::value_ptr(viewProjection),width,height,.8f,.015f,cyberpunk::environment::outskirtContactVisibilityQuality())),
                        "Native battle motion contact resolve failed");
            } catch(...) {surface->clearWorldSurfaceBuffer();throw;}
        } else if(engine::env::flagEnabled("PHLOSION_SHARED_SURFACE_CONTACT") || engine::env::flagEnabled("PHLOSION_SHARED_SURFACE_REFLECTIONS"))
            render::drawWorldSurfaceContact(renderer,glm::value_ptr(viewProjection),width,height,contactGeometry);
        else
            render::drawWorldContactVisibility(renderer,glm::value_ptr(viewProjection),width,height,contactGeometry);
    }
    if (!prewarming && environment_.enabled && rain_ && rain_->profile() &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_SCREEN_REFLECTIONS") &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_SCENE_RADIANCE")) {
        if(temporalScene && cyberpunk::environment::outskirtScreenReflectionsEnabled()) {
            engine::render::RenderPhaseScope phase(renderer,"temporal-reflection");
            render::WorldTemporalReflectionView reflection;
            reflection.camera=baseOptions.cameraPosition;
            const auto reflectionView=camera.getViewMatrix();
            std::copy_n(glm::value_ptr(reflectionView),16,reflection.worldToView.begin());
            reflection.quality=cyberpunk::environment::outskirtTemporalReflectionQuality();
            auto* surface=dynamic_cast<render::IWorldSurfaceBuffer*>(&renderer);
            require(surface && surface->resolveWorldTemporalReflection(reflection),"Temporal reflection trace failed");
        }
    }
    if(!prewarming && environment_.volumetricFogDeferred) {
        auto* surface=dynamic_cast<render::IWorldSurfaceBuffer*>(&renderer);
        require(surface && nativeMotion,"Fog requires the prepared battle opaque depth");
        engine::render::RenderPhaseScope phase(renderer,"fog");
        rain_->prepareSceneFog(renderer,scope_,environment_,temporalView);
    }
        if(renderClouds)atmosphere_->resolveClouds(renderer,cloudView);
{ engine::render::RenderPhaseScope phase(renderer,"sky");
    if (!prewarming && environment_.enabled)
        atmosphere_->draw(renderer,scope_,environment_,baseOptions.cameraPosition,glm::value_ptr(viewProjection),width,height);
    }
    {
        render::WorldClusteredLightingView lighting;
        lighting.environment=surfaces_->materialEnvironment(environment_);lighting.camera=baseOptions.cameraPosition;lighting.forward=baseOptions.cameraForward;
        render::WorldSurfaceComposition composition(renderer,nativeMotion && lighting.environment.enabled,
            render::packWorldContactVisibility(glm::value_ptr(viewProjection),width,height,.8f,.015f),lighting);
        { engine::render::RenderPhaseScope phase(renderer,"geometry");
          drawGeometry(false,nullptr,nullptr,render::WorldShadowCasters::All,false,false,nullptr,
              motionCapture && !nativeMotion ? &motionHistory_ : nullptr); }
    }
    if(prewarming) {
        if(arrival_)arrival_->prewarm(renderer);
        if(recall_)recall_->prewarm(renderer);
        return;
    }
    cyberpunk::environment::resolveOutskirtHeatHaze(renderer);
    BattleVfxFrame effectFrame;
    { engine::render::RenderPhaseScope phase(renderer,"rain");
    rain_->draw(renderer,scope_,environment_,cameraPose_.position,glm::value_ptr(viewProjection),width,height,rainPresentation_,surfaces_.get(),&temporalView,weatherParticles_);
    }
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
    if (assets_->authoredCast() && usesRules() && rulesFrame.hasAction) {
        const auto& move = rulesFrame.move;
        if (move && battle::lowersOpponentStat(move->behavior)) {
            const int caster = rulesFrame.actor;
            const BattleMoveEffectScene scene{*assets_, rulesFrame, cameraPose_, {},
                [this, &rulesFrame, hostTick, tick, presentationRemainderSeconds](int index) {
                    return animation_->sampleAnimatedPart(index, rulesFrame,
                        animationClock(rulesFrame, hostTick, tick, presentationRemainderSeconds),
                        arrival_.get(), arriving(), plugins_.model());
                }, {}};
            const auto position = statCasterPosition(scene, caster);
            effectFrame.casterMoveId = move->id.data();
            effectFrame.casterPosition[0] = position.x;
            effectFrame.casterPosition[1] = position.y;
            effectFrame.casterPosition[2] = position.z;
        }
    }
    BattlePerformance effectTrace("draw-effects", hostTick);
    vfxPlugin_.render(effectFrame);
    if (!arrivalEffects.empty()) arrival_->render(renderer,arrivalEffects,glm::value_ptr(viewProjection),width,height);
    if (recall_) for (std::size_t i = 0; i < 4; ++i) {
        const double recallTick = departing() && i < 2 &&
            rulesFrame.document["party"][i]["hp"].get<int>() > 0 ?
            recallTick_ + presentationRemainderSeconds * 60.0 :
            animation_->faintRecallTick(i, rulesFrame, rulesTick_ + presentationRemainderSeconds * 60.0);
        const bool ordinary=departing() && i<2 && rulesFrame.document["party"][i]["hp"].get<int>()>0;
        if(!ordinary && recallTick>=animation_->faintRecallDuration(i)) continue;
        const auto& plan=animation_->reactions()[i].faint;
        if(!ordinary && plan && recallTick>=0)
            recall_->renderFaint(renderer,recallTick,animation_->faintAttachment(i,plugins_.model()),
                *plan,cameraPose_,glm::value_ptr(viewProjection),width,height);
        else {
            const auto anchor = placement_.localPoint(assets_->actors()[i].position);
            recall_->render(renderer,recallTick,placement_.transform(anchor),
                cameraPose_,glm::value_ptr(viewProjection),width,height);
        }
    }
    menus_.drawWorld(renderer, width, height);
    if(motionCapture) {
        motionCapture->commit();nativeMotion_=nativeMotion;
        motionState.camera=cameraPose_.position;motionState.forward=cameraPose_.forward;
        motionState.shot=std::move(motionShot);motionState.valid=true;
    } else invalidateMotionHistory();
}

nlohmann::json BattlePresentation::environmentState() const {
    const auto shadow=render::packWorldDirectionalShadow(cyberpunk::environment::outskirtDirectionalShadow(environment_,
        !engine::env::flagEnabled("PHLOSION_DISABLE_DIRECTIONAL_SHADOWS")));
    std::array<std::uint32_t,16> filters{};
    for(std::size_t i=0;i<filters.size();++i) filters[i]=static_cast<std::uint32_t>(environment_.rectLights[i].shadowFilter);
    const auto shadowWork=shadowSchedule_.stats();
    const auto probeWork=reflectionProbes_.stats();
    return {{"shadow_schedule",{{"admitted",shadowWork.admitted},{"refreshed",shadowWork.refreshed},
        {"reused",shadowWork.reused},{"deferred",shadowWork.deferred},{"unready",shadowWork.unready}}},
        {"probe_schedule",{{"captures",probeWork.captures},{"faces",probeWork.faces},
        {"filter_frames",probeWork.filterFrames},{"published",probeWork.published},{"waiting_for_blend",probeWork.waitingForBlend},
        {"global_faces",probeWork.globalFaces},{"global_filter_frames",probeWork.globalFilterFrames},{"global_published",probeWork.globalPublished}}},
        {"scene_preparation",{{"static_revision_preparations",framePreparation_[0]},
        {"gltf_pose_samples",framePreparation_[1]},{"gltf_pose_draws",framePreparation_[2]}}},
        {"specialized_collection",{{"native_records",frameSpecialized_[0]},{"native_draws",frameSpecialized_[1]},
            {"trail_records",frameSpecialized_[2]},{"trail_draws",frameSpecialized_[3]}}},
        {"scene_collection",{{"objects",frameCollection_.objects},{"views",frameCollection_.views},
            {"requests",frameCollection_.requests},{"selection_builds",frameCollection_.selectionBuilds},
            {"selection_reuses",frameCollection_.selectionReuses},{"parallel_batches",frameCollection_.parallelBatches}}},
        {"screen_reflection_algorithm",cyberpunk::environment::outskirtScreenReflectionsEnabled()?"temporal-stochastic-v1":"disabled-by-low-quality"},
        {"screen_reflection_base_rays",cyberpunk::environment::outskirtReflectionRays()},
        {"screen_reflection_max_steps",cyberpunk::environment::outskirtReflectionSteps()},
        {"screen_reflection_roughness_cutoff",cyberpunk::environment::outskirtReflectionRoughness()},
        {"enabled",environment_.enabled},{"sun_direction",environment_.sunDirection},
        {"sun_radiance",environment_.sunRadiance},{"ambient",environment_.ambientRadiance},
        {"exposure",environment_.exposure},{"haze_density",environment_.hazeDensity},
        {"sun_angular_radius",environment_.sunAngularRadius},{"moon_direction",environment_.moonDirection},
        {"moon_radiance",environment_.moonRadiance},{"moon_angular_radius",environment_.moonAngularRadius},
        {"moon_phase",environment_.moonPhase},{"star_intensity",environment_.starIntensity},
        {"cloud_coverage",environment_.cloudCoverage},{"cloud_density",environment_.cloudDensity},
        {"cloud_offsets",environment_.cloudOffsets},{"cloud_tint",environment_.cloudTint},
        {"rain_intensity",environment_.rainIntensity},{"precipitation_seconds",environment_.precipitationSeconds},
        {"surface_wetness",environment_.surfaceWetness},{"puddle_amount",environment_.puddleAmount},
        {"precipitation_wind",environment_.precipitationWind},{"precipitation_seed",environment_.precipitationSeed},
        {"cloud_layers_enabled",!engine::env::flagEnabled("PHLOSION_DISABLE_CLOUD_LAYERS")},
        {"uniforms",render::packWorldEnvironment(environment_)},
        {"point_lights",render::packWorldPointLights(environment_)},
        {"local_shadow_filters",filters},
        {"fixtures",fixtures_.state()},
        {"diffuse_bounce",diffuse_.state()},
        {"foliage",foliage_->state()},{"animation_seconds",environment_.animationSeconds},
        {"directional_shadow",{{"matrix",shadow.viewProjection},{"parameters",shadow.parameters}}}};
}

nlohmann::json BattlePresentation::displayedRulesState() const {
    auto displayed=display_.snapshot(rulesState(), rulesTick_ / 60.0 + cameraPresentationRemainderSeconds_);
    const BattleRulesView view(displayed);
    for (std::size_t i=0;i<4;++i)
        displayed["party"][i]["status_visible"]=animation_->statusVisible(i,view,rulesTick_) &&
            displayed["party"][i].value("status_requested",true);
    return displayed;
}

void BattlePresentation::drawOverlay(IRenderBackend& renderer, int width, int height) const {
    // Source screen filter is presentation, underneath the battle HUD.
    if(recall_ && usesRules() && !arriving() && !departing()) {
        const auto document=rulesState();const BattleRulesView view(document);
        float alpha=0;
        for(std::size_t i=0;i<4;++i) {
            const auto& plan=animation_->reactions()[i].faint;
            alpha=std::max(alpha,recall_->faintVisual(animation_->faintAge(i,view,rulesTick_+
                cameraPresentationRemainderSeconds_*60),plan?&*plan:nullptr).screen[3]);
        }
        if(alpha>0) {
            const IRenderBackend::DebugQuad fade{0,0,static_cast<float>(width),static_cast<float>(height),0,0,0,alpha};
            renderer.drawDebugQuads(&fade,1,width,height);
        }
    }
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
        drawBattleRulesOverlay(renderer,displayedRulesState(),width,height,display_.uiAssets(),&opening);
        return;
    }
    if (menus_.visible()) { menus_.drawOverlay(renderer, width, height); return; }
    if (usesRules()) {
        drawBattleRulesOverlay(renderer, displayedRulesState(), width, height,display_.uiAssets());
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

void BattlePresentation::invalidateMotionHistory() {
    nativeMotion_=false;motionHistory_.clear();
    for(auto& view:motionViews_) view.valid=false;
}
nlohmann::json BattlePresentation::motionState() const {
    const auto s=motionHistory_.stats();
    nlohmann::json actorIds=nlohmann::json::object();
    if(assets_->authoredCast())for(std::size_t i=0;i<assets_->actors().size();++i)
        actorIds[assets_->actors()[i].slot]=motionHistory_.imageIdentities(motionView_+1,16+i);
    return {{"actor_identities",actorIds},{"objects",s.objects},{"valid_previous",s.valid},{"deformed",s.deformed},
        {"deformation_changed",s.deformationChanged},{"rigid_changed",s.rigidChanged},
        {"deformation_bytes",s.deformationBytes},{"rendered_views",motionFrames_},
        {"stage",nativeMotion_ ? "native-battle-velocity" : "pose-producers-only"}};
}
nlohmann::json BattlePresentation::imports() const {
    return assets_->imports();
}

nlohmann::json BattlePresentation::state(int tick, std::array<int, 4> viewport) const {
    nlohmann::json actors = nlohmann::json::array();
    const auto rules = usesRules() ? rulesState() : nlohmann::json();
    const BattleRulesView rulesView(rules);
    if (assets_->authoredCast()) {
        for (std::size_t index = 0; index < assets_->actors().size(); ++index) {
            const auto& actor = assets_->actors()[index];
            nlohmann::json entry = {{"slot", actor.slot}, {"display_name", actor.displayName},
                              {"model", actor.model}, {"position", vec(actor.position)},
                              {"presentation", actor.nativeObject.empty()
                                  ? "gltf" : "native-phlo"},
                              {"yaw_radians", actor.yawRadians},
                              {"scale", actor.scale}, {"model_offset", vec(actor.modelOffset)},
                              {"focus_height", actor.focusHeight}};
            entry["arrival_scale"] = arriving() ? arrival_->scale(index,tick) :
                departing() && index<2 ? BattleRecall::scale(recallTick_) : 1.0f;
            entry["visible"] = entry["arrival_scale"].get<float>() > 0;
            if (usesRules()) {
                const auto motion = animation_->presentedMotion(index, rulesView, animationClock(rulesView, tick, tick), arrival_.get(), arriving());
                entry["animation"] = index>=4 && motion.clip==2 ? "trainer-throw" : *motion.animation;
                entry["animation_clip"] = motion.clip;
                entry["animation_time"] = motion.time;
                entry["damage_reaction"] = motion.reacting;
                const auto clock = animationClock(rulesView, tick, tick);
                const double faintRecall = animation_->faintRecallTick(index, rulesView, rulesTick_);
                entry["faint_recall_tick"] = faintRecall;
                if(recall_ && index<4) {
                    const auto& plan=animation_->reactions()[index].faint;
                    const auto visual=recall_->faintVisual(animation_->faintAge(index,rulesView,rulesTick_),
                        plan?&*plan:nullptr);
                    entry["faint_actor_tint"]=visual.actor;entry["faint_floor_tint"]=visual.floor;
                    entry["faint_screen_alpha"]=visual.screen[3];
                }
                entry["faint_recall_active"] = faintRecall >= 0 && faintRecall < animation_->faintRecallDuration(index);
                if (faintRecall >= 0) entry["arrival_scale"] = animation_->faintScale(index,rulesView,rulesTick_);
                if(index<animation_->reactions().size() && animation_->reactions()[index].faint)
                    entry["faint_presentation"]=faintPresentationJson(*animation_->reactions()[index].faint);
                entry["visible"] = entry["arrival_scale"].get<float>() > 0 &&
                    !animation_->hidden(index, rulesView, motion, clock);
                if (index < animation_->reactions().size()) {
                    entry["knockout_reaction"] = animation_->reactions()[index].knockout;
                    entry["reaction_start_tick"] = animation_->reactions()[index].startRulesTick;
                    entry["reaction_playback_rate"] = animation_->reactions()[index].playbackRate;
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
    const bool cameraActive = cameraDirector_.active(rulesView, assets_->authoredCast());
    const auto environment = moveEnvironmentColor(rulesView, 0);
    nlohmann::json result = {{"motion_history",motionState()},{"tick", tick}, {"phase", cameraDirector_.phase()}, {"viewport", viewport},
            {"rules", rules}, {"interactive", usesRules()},
            {"move_environment", {{"enabled", assets_->moveEnvironmentEnabled()},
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
                           {"audio_voices", audio_.activeVoices()},
                           {"cries_played", audio_.criesPlayed()},
                           {"audio_output_requested", audio_.outputRequested()},
                           {"audio_device_ready", audio_.deviceReady()},
                           {"audio_queued_frames", audio_.queuedFrames()},
                           {"audio_peak", audio_.lastPeak()}}},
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
        result["camera_mode"] = freeCamera_.active() ? "free" : knockoutCamera_ ? "knockout" : cameraDirector_.phase();
        cameraDirector_.writeState(result, placement_);
        result["move_effects"] = nlohmann::json::object();
        result["utility_effects"]=nlohmann::json::object();
        result["utility_audio_pending"]=nlohmann::json::object();
        for(const auto* id:battle::utilityEffectIds) {
            result["utility_effects"][id]=vfxPlugin_.activeMoveCount(id,0);
            result["utility_audio_pending"][id]=audio_.movePending(id,0);
        }
        for (const auto& move : battle::movePresentations)
            result["move_effects"][std::string(move.id)] = {
                vfxPlugin_.activeMoveCount(move.id.data(), 0),
                vfxPlugin_.activeMoveCount(move.id.data(), 1)};
        int afterimages = 0;
        const BattleRulesView currentView(rules);
        if (currentView.move && currentView.cue=="quick-attack")
            for (const auto& ghost : battle::quickAttackTrail(
                rules.at("action_delay").get<int>() * battleFixedDelta + cameraPresentationRemainderSeconds_,*currentView.move))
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
        result["status_visible"] = nlohmann::json::array();
        const auto displayed = displayedRulesState();
        for (const auto& member : displayed["party"]) {
            result["displayed_hp"].push_back(member["display_hp"]);
            result["status_visible"].push_back(member["status_visible"]);
            status["health"].push_back(member["display_hp"].get<float>() /
                                        member["max_hp"].get<int>());
        }
    }
    if (arrival_) result["arrival"] = arrival_->state(tick);
    if (auto hair = animation_->trainerHairState(); !hair.is_null()) result["trainer_hair"] = std::move(hair);
    result["recall"]={{"active",departing()},{"tick",recallTick_},{"start_tick",recallStart_},
        {"scale",BattleRecall::scale(recallTick_)},{"duration_ticks",arrival_?BattleRecall::durationTicks:0}};
    return result;
}

void writeBattleHandshake(const std::string& path, const char* host,
                          const std::string& requested, const BattlePresentation& preview,
                          IRenderBackend& renderer, int tick, int width, int height,
                          int renderFrame, std::array<int, 4> viewport,const nlohmann::json& weatherAudio) {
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
    result["asset_loading"]=cyberpunk::environment::assetLoadingState(engine::assets::currentResourceBank());
    result["weather_audio"]=weatherAudio;
    result["surfaces"]=preview.surfaceState();
    std::ofstream output(path);
    if (!output) throw std::runtime_error("Cannot write battle handshake");
    output << result.dump(2);
}

} // namespace cyberpunk::battle::presentation
