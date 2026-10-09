#include "game/battle/QuickAttackTrail.h"
#include "game/battle/presentation/BattlePresentation.h"
#include "game/battle/presentation/BattlePerformance.h"
#include "engine/render/IWorldDepthControl.h"
#include "game/battle/MovePresentation.h"
#include "game/battle/MoveEnvironment.h"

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
      vfxLibraryRoot_(inputs.vfxLibraryRoot),
      audioOutput_(mixer_),
      audioOutputRequested_(audioOutput) {
    BattlePerformance loadTrace("load-battle");
    captureFastForwardUntil_ = inputs.captureFastForwardUntil ?
        std::stoi(*inputs.captureFastForwardUntil) : -1;
    captureWithoutOverlay_ = inputs.automation.value_or("0") == "1" &&
        inputs.captureWithoutOverlay.value_or("0") == "1";
    std::string error;
    assets_ = std::make_unique<BattleAssets>(inputs, plugins_, cameraDirector_);
    animation_ = std::make_unique<BattleAnimation>(*assets_);
    std::array<float, 9600> tone{};
    for (std::size_t index = 0; index < tone.size(); ++index) {
        const float time = static_cast<float>(index) / audio::sampleRate;
        const float falloff = 1.0f - static_cast<float>(index) / tone.size();
        tone[index] = .2f * falloff * std::sin(2.0f * 3.14159265f * 330.0f * time);
    }
    require(audio::AudioClip::create(audio::sampleRate, 1u, tone, impactClip_, &error), error);
    if (audioOutput && !audioOutput_.start(&error))
        std::cerr << "[BattlePreview] Audio device unavailable; using null sink: " << error << '\n';
    const auto rulesPath = inputs.rulesPlugin;
    const auto rulesConfig = inputs.rulesConfig;
    require(static_cast<bool>(rulesPath) == static_cast<bool>(rulesConfig),
            "Battle rules need both plugin and JSON config");
    if (rulesPath) {
        plugins_.loadRules(*rulesPath, *rulesConfig);
        portraitRoot_ = inputs.portraitRoot.value_or("");
        require(!portraitRoot_.empty(), "Battle rules need PHLOSION_BATTLE_PORTRAIT_DIR");
        battleFontAtlas_ = inputs.battleFontAtlas.value_or("");
        require(!battleFontAtlas_.empty() && fs::exists(battleFontAtlas_),
                "Battle rules need PHLOSION_BATTLE_FONT_PNG");
        portraitFrameAtlas_ = inputs.portraitFrameAtlas.value_or("");
        require(!portraitFrameAtlas_.empty() && fs::is_regular_file(portraitFrameAtlas_),
                "Battle rules need PHLOSION_BATTLE_PORTRAIT_FRAME_PNG");
        statusDetailAtlas_ = inputs.statusDetailAtlas.value_or("");
        require(!statusDetailAtlas_.empty() && fs::is_regular_file(statusDetailAtlas_),
                "Battle rules need PHLOSION_BATTLE_STATUS_DETAILS_PNG");
        commandFrameAtlas_ = inputs.commandFrameAtlas.value_or("");
        require(!commandFrameAtlas_.empty() && fs::is_regular_file(commandFrameAtlas_),
                "Battle rules need PHLOSION_BATTLE_COMMAND_FRAME_PNG");
        commandFontAtlas_ = inputs.commandFontAtlas.value_or("");
        require(!commandFontAtlas_.empty() && fs::is_regular_file(commandFontAtlas_),
                "Battle rules need PHLOSION_BATTLE_COMMAND_FONT_PNG");
        moveFontAtlas_ = inputs.moveFontAtlas.value_or("");
        require(!moveFontAtlas_.empty() && fs::is_regular_file(moveFontAtlas_),
                "Battle rules need PHLOSION_BATTLE_MOVE_FONT_PNG");
        messageFontAtlas_ = inputs.messageFontAtlas.value_or("");
        require(!messageFontAtlas_.empty() && fs::is_regular_file(messageFontAtlas_),
                "Battle rules need PHLOSION_BATTLE_MESSAGE_FONT_PNG");
        moveTypeAtlas_ = inputs.moveTypeAtlas.value_or("");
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
    const bool skipArrival = inputs.automation.value_or("0") == "1" &&
        inputs.skipArrival.value_or("0") == "1";
    if (usesRules() && assets_->authoredCast() && !skipArrival) {
        const auto library = inputs.vfxLibraryRoot;
        require(library.has_value(), "Battle opening requires VFXLibrary");
        BattlePerformance arrivalTrace("load-arrival");
        arrival_ = std::make_unique<BattleArrival>(
            fs::path(*inputs.castScene).parent_path() / "outskirt_battle_opening.json", *library);
        assets_->prepareArrivalBindings();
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
        options.emitterPosition = assets_->authoredCast() ? assets_->actors()[3].position : slots[3].position;
        std::string error;
        require(mixer_.play(impactClip_, options, voice, &error), error);
    } else if (cue == cyberpunk::battle::BattleCue::ImpactEffect) {
        activeEffect_ = true;
        const auto target = assets_->authoredCast() ? assets_->actors()[3].position : slots[3].position;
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
    if (!assets_->moveEnvironmentEnabled() || !usesRules() || cancelled_ || arriving() || departing() ||
        rules.value("screen", "") != "resolving") return {};
    const auto& action = rules.at("current_action");
    if (!action.is_object()) return {};
    const auto* move = battle::findMovePresentation(action.value("vfx_cue", ""));
    const auto phase = battle::moveEnvironmentPhase(move,
        rules.at("action_delay").get<int>() + remainder * 60.0,
        rules.value("last_move_succeeded", false), assets_->moveEnvironmentEnabled());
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
        const auto& root = vfxLibraryRoot_;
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
    if (assets_->authoredCast() && before["party"][0]["name"] != state["party"][0]["name"]) {
        assets_->swapPlayerActors();
        animation_->swapPlayerPoses();
    }
}

void BattlePresentation::reset() {
    arrivalTick_ = -1;
    recallStart_ = recallTick_ = -1; cancelled_ = false;
    if (arrival_) arrival_->reset();
    menus_.reset();
    if (usesRules()) { plugins_.rules().reset(plugins_.rules().context); rulesTick_ = 0; }
    animation_->reset();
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
    if (animation_) animation_->reset();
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

BattleAnimationClock BattlePresentation::animationClock(const nlohmann::json& rules,
    int hostTick, int battleTick, double remainder) const {
    return {hostTick, battleTick, rulesTick_, usesRules() ? rules.at("action_delay").get<int>() : 0,
            remainder, usesRules()};
}

BattleCameraScene BattlePresentation::cameraScene(const nlohmann::json& rules) const {
    BattleCameraScene scene;
    scene.authored = assets_->authoredCast();
    for (std::size_t i = 0; i < scene.actors.size(); ++i) {
        auto& target = scene.actors[i];
        if (!assets_->authoredCast()) {
            if (i < slots.size()) target.position = slots[i].position;
            continue;
        }
        const auto& actor = assets_->actors()[i];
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
        return animation_->sampleAnimatedPart(index, rules, animationClock(rules, tick, tick, remainder),
            arrival_.get(), arriving(), plugins_.model());
    };
    scene.attackCut = [this](std::size_t index, const battle::MovePresentation& cue, int requested) {
        return animation_->attackCameraCut(index, cue, requested);
    };
    return scene;
}

void BattlePresentation::frameCamera(int tick, float aspect, double remainder) {
    const auto rules = rulesState();
    cameraDirector_.frame(rules, tick, aspect, remainder, cameraScene(rules));
    cameraPose_ = cameraDirector_.pose();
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
        for (const int completion : animation_->captureReactions(before, actionFrame, rulesTick_)) {
            plugins_.rules().deferActionCompletion(plugins_.rules().context, completion);
            const char* holdError = plugins_.rules().lastError(plugins_.rules().context);
            require(!holdError || !*holdError, std::string("Battle reaction timing failed: ") +
                    (holdError ? holdError : ""));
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
            if (const auto completion = animation_->attackCompletion(action.at("actor").get<int>(), *presentation, delay))
                plugins_.rules().deferActionCompletion(plugins_.rules().context, *completion);
            for (int phase = 0; phase < 2; ++phase) {
                if (!presentation->packages[phase] ||
                    delay != (phase == 0 ? attackTick : damageTick) ||
                    (phase == 1 && !actionFrame.value("last_move_succeeded", false))) continue;
                const auto recipients = phase == 0 ?
                    nlohmann::json::array({action.at("actor")}) : action.at("targets");
                for (const auto& recipient : recipients) {
                const int slot = recipient.get<int>();
                require(slot >= 0 && slot < 4, "Invalid move effect slot");
                auto position = assets_->authoredCast() ? assets_->actors()[slot].position :
                    slots[slot].position;
                float yaw = 0.0f;
                float scale = 1.0f;
                if (!biteAction && !confusionAction)
                    yaw = std::atan2(cameraPose_.position.x - position.x,
                                     cameraPose_.position.z - position.z);
                if (battle::lowersOpponentStat(presentation->behavior) && assets_->authoredCast()) {
                    // Spawn/audio use the posed caster; rendering follows that
                    // attachment as the replacement actor continues its motion.
                    position = animation_->sampleAnimatedPart(slot, actionFrame, animationClock(actionFrame, rulesTick_, rulesTick_), arrival_.get(), arriving(), plugins_.model()).value_or(
                        position + glm::vec3(0, assets_->actors()[slot].focusHeight, 0));
                    position.y -= .45f;
                    scale = .5f;
                }
                if (presentation->behavior == battle::MoveBehavior::SideBarrier) {
                    scale = .5f;
                    // Center the source shield's 2.54-unit vertical envelope
                    // around this recipient; spawnMove adds the common .45 lift.
                    const float centerY = assets_->authoredCast() ? assets_->actors()[slot].focusHeight : .8f;
                    position.y += centerY + .2178291f * scale - .45f;
                }
                if (presentation->id == "swift" && assets_->authoredCast()) {
                    const auto casterPosition = assets_->actors()[action.at("actor").get<int>()].position;
                    glm::vec3 destination(0);
                    if (phase == 0) {
                        for (const auto& targetSlot : action.at("targets"))
                            destination += assets_->actors()[targetSlot.get<int>()].position;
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
                if (biteAction && phase == 0 && assets_->authoredCast()) {
                    // The portable jaws face +Z; bind them to the attacker.
                    const auto& actor = assets_->actors()[slot];
                    yaw = actor.yawRadians;
                    const auto binding = actor.moveAnimations.find("bite");
                    const float forward = binding == actor.moveAnimations.end() ? .6f
                        : binding->second.attackVfxForward;
                    position += glm::vec3(std::sin(yaw), 0.0f, std::cos(yaw)) * forward;
                    scale = .4f;
                } else if (biteAction && phase == 1 && assets_->authoredCast()) {
                    const auto effectCamera = cameraDirector_.effectPose(
                        actionFrame, 1, position, static_cast<float>(width) / height);
                    require(effectCamera.has_value(), "Missing cached Bite damage camera");
                    yaw = std::atan2(effectCamera->position.x - position.x,
                                     effectCamera->position.z - position.z);
                } else if (confusionAction && assets_->authoredCast()) {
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
                        presentation->id == "swift" && assets_->authoredCast() ? assets_->actors()[slot].position : position);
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
    if (hostTick < captureFastForwardUntil_ &&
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
    const auto trail = animation_->trail(rulesFrame, clock);
    GltfSceneDrawStats stats;
    const auto environment = moveEnvironmentColor(rulesFrame, presentationRemainderSeconds);
    options.tint = {environment.multiplier[0], environment.multiplier[1], environment.multiplier[2], 1};
    if (arriving()) {
        const auto tint=arrival_->arenaTint(arrivalTime);
        options.tint={tint.r,tint.g,tint.b,1};
    }
    { BattlePerformance fieldTrace(prewarming ? "prepare-field" : "draw-field", hostTick);
    const bool drewField = drawGltfSceneAsset(renderer, *assets_->field(), assets_->fieldPose(),
                                               options, stats, &error);
    require(drewField, error); }
    options.tint={1,1,1,1};
    if (!prewarming && (vfxPlugin_.activeCount() > 0 || arriving())) {
        // Compose actors and effects over the arena color. Actors then write
        // fresh depth, so their bodies still occlude depth-tested particles.
        auto* depth = dynamic_cast<IWorldDepthControl*>(&renderer);
        require(depth && depth->clearWorldDepth(), "Battle VFX needs world depth composition support");
    }
    if (assets_->authoredCast()) {
        for (std::size_t index = 0; index < assets_->actors().size(); ++index) {
            if (!assets_->actors()[index].nativeObject.empty() || arrivalScale(index)<=0) continue;
            BattlePerformance poseTrace(prewarming ? "prepare-actor" : "pose-actor", hostTick, static_cast<int>(index));
            animation_->sampleCastPose(index, castMotions[index], clock, arrival_ != nullptr,
                                       arriving(), sequence_.state());
        }
        for (std::size_t index = 0; index < assets_->actors().size(); ++index) {
            if (!assets_->actors()[index].nativeObject.empty() || arrivalScale(index)<=0) continue;
            if (animation_->hidden(index, rulesFrame, castMotions[index], clock)) continue;
            const auto& actor = assets_->actors()[index];
            BattlePerformance actorTrace(prewarming ? "prepare-actor" : "draw-actor", hostTick, static_cast<int>(index));
            const auto& pose = animation_->castPose(index);
            const auto modelOffset = animation_->modelOffset(index, castMotions[index], pose);
            const glm::mat4 placement = glm::translate(glm::mat4(1.0f), animation_->actorPosition(index, trail)) *
                glm::rotate(glm::mat4(1.0f), actor.yawRadians,
                            glm::vec3(0.0f, 1.0f, 0.0f)) *
                glm::scale(glm::mat4(1.0f), glm::vec3(actor.scale * arrivalScale(index))) *
                glm::translate(glm::mat4(1.0f), modelOffset);
            std::copy_n(glm::value_ptr(placement), 16, options.instanceTransform.begin());
            require(drawGltfSceneAsset(renderer, *assets_->models()[index], pose,
                                       options, stats, &error), error);
            if (!prewarming && arriving() && index>=4) {
                // Willie retains his skeletal throw. Bone_20 is the terminal
                // right-hand attachment; its ball orientation is a host binding.
                const auto hand=placement * pose.global[assets_->heldBallNodes()[index-4]];
                arrival_->renderHeldBall(renderer,index,arrivalTime,hand,cameraPose_,
                    glm::value_ptr(viewProjection),width,height);
            }
            if (static_cast<int>(index) == trail.actor) {
                for (std::size_t i = 0; i < trail.ghosts.size(); ++i) {
                    if (trail.ghosts[i].alpha <= 0) continue;
                    const auto& ghostPose = animation_->sampleTrailPose(trail, i);
                    const auto ghostPlacement = glm::translate(glm::mat4(1),
                        animation_->ghostPosition(index, trail, i)) *
                        glm::rotate(glm::mat4(1), actor.yawRadians, glm::vec3(0,1,0)) *
                        glm::scale(glm::mat4(1), glm::vec3(actor.scale)) *
                        glm::translate(glm::mat4(1), actor.modelOffset);
                    auto ghostOptions = options;
                    std::copy_n(glm::value_ptr(ghostPlacement), 16, ghostOptions.instanceTransform.begin());
                    ghostOptions.materialMode = 255;
                    ghostOptions.translucent = true;
                    ghostOptions.tint = {1,1,1,trail.ghosts[i].alpha};
                    require(drawGltfSceneAsset(renderer, *assets_->models()[index], ghostPose,
                        ghostOptions, stats, &error), error);
                }
            }
        }
        for (std::size_t index = 0; index < assets_->actors().size(); ++index) {
            const auto& actor = assets_->actors()[index];
            if (actor.nativeObject.empty() || arrivalScale(index)<=0) continue;
            if (animation_->hidden(index, rulesFrame, castMotions[index], clock)) continue;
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
            const auto placedPosition = animation_->actorPosition(index, trail);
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
            if (static_cast<int>(index) == trail.actor) {
                frame.translucent = true;
                frame.unlit = true;
                frame.animation = trail.attack.animation->c_str();
                frame.looping = false;
                for (std::size_t i = 0; i < trail.ghosts.size(); ++i) {
                    const auto& ghost = trail.ghosts[i];
                    ++frame.poseSlot;
                    if (ghost.alpha <= 0) continue;
                    frame.animationTime = animation_->ghostTime(trail, i);
                    const auto ghostPosition = animation_->ghostPosition(index, trail, i);
                    std::copy_n(glm::value_ptr(ghostPosition), 3, frame.position);
                    frame.tint[3] = ghost.alpha;
                    drawModel();
                }
            }
        }
    } else {
        for (std::size_t index = 0; index < slots.size(); ++index) {
            animation_->sampleStandInPose(index, clock, sequence_.state());
        }
        for (std::size_t index = 0; index < slots.size(); ++index) {
            const glm::mat4 placement = glm::translate(glm::mat4(1.0f), slots[index].position) *
                glm::rotate(glm::mat4(1.0f), index < 2 ? 0.0f : 3.14159265f,
                            glm::vec3(0.0f, 1.0f, 0.0f));
            std::copy_n(glm::value_ptr(placement), 16, options.instanceTransform.begin());
            require(drawGltfSceneAsset(renderer, *assets_->wes(), animation_->standInPose(index),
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
    if (assets_->authoredCast() && usesRules() && rulesFrame["current_action"].is_object()) {
        const auto& action = rulesFrame["current_action"];
        const auto* move = battle::findMovePresentation(action.value("vfx_cue", ""));
        if (move && battle::lowersOpponentStat(move->behavior)) {
            const int caster = action.at("actor").get<int>();
            const auto position = animation_->sampleAnimatedPart(caster, rulesFrame, animationClock(rulesFrame, hostTick, tick, presentationRemainderSeconds),
                arrival_.get(), arriving(), plugins_.model()).value_or(assets_->actors()[caster].position +
                    glm::vec3(0, assets_->actors()[caster].focusHeight, 0));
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
        {assets_->actors()[0].position,assets_->actors()[1].position},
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
    return assets_->imports();
}

nlohmann::json BattlePresentation::state(int tick, std::array<int, 4> viewport) const {
    nlohmann::json actors = nlohmann::json::array();
    const auto rules = usesRules() ? rulesState() : nlohmann::json();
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
                departing() && index<2 ? BattleArrival::recallScale(recallTick_) : 1.0f;
            entry["visible"] = entry["arrival_scale"].get<float>() > 0;
            if (usesRules()) {
                const auto motion = animation_->presentedMotion(index, rules, animationClock(rules, tick, tick), arrival_.get(), arriving());
                entry["animation"] = index>=4 && motion.clip==2 ? "trainer-throw" : *motion.animation;
                entry["animation_clip"] = motion.clip;
                entry["animation_time"] = motion.time;
                entry["damage_reaction"] = motion.reacting;
                if (index < animation_->reactions().size()) {
                    entry["reaction_start_tick"] = animation_->reactions()[index].startTick;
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
    const auto& action = usesRules() ? rules.at("current_action") : rules;
    const bool cameraActive = cameraDirector_.active(rules, assets_->authoredCast());
    const auto environment = moveEnvironmentColor(rules, 0);
    nlohmann::json result = {{"tick", tick}, {"phase", cameraDirector_.phase()}, {"viewport", viewport},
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
