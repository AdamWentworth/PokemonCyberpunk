#include "engine/render/WorldShadowSchedule.h"
#include "engine/render/WorldPlacedProbes.h"
#pragma once
#include "game/environment/WorldEnvironmentSnapshot.h"
#include "game/environment/OutdoorWind.h"
#include "engine/render/WorldSunShadows.h"
#include "game/field/presentation/StationBoundary.h"
#include "game/environment/OutskirtLighting.h"
#include "game/environment/OutskirtDiffuse.h"
#include "game/environment/OutskirtShadowCache.h"

#include "game/battle/BattleSequence.h"
#include "game/battle/presentation/BattleArrival.h"
#include "game/battle/presentation/BattleCameraDirector.h"
#include "game/battle/presentation/BattleHudAtlas.h"
#include "game/battle/presentation/BattleFreeCamera.h"
#include "game/battle/presentation/BattleVfxPlugin.h"
#include "game/battle/presentation/BattleAnimation.h"
#include "game/battle/presentation/BattleAudio.h"
#include "game/battle/presentation/BattleDisplay.h"
#include "game/battle/presentation/BattleMenus.h"
#include "game/battle/MovePresentation.h"
#include "engine/render/ModelRenderPlugin.h"
#include "engine/render/AtmosphereSky.h"
#include "game/environment/OutdoorRain.h"
#include "game/environment/OutdoorSurfaces.h"
#include "game/environment/OutdoorFoliage.h"
#include "game/environment/WeatherAcoustics.h"
#include "engine/camera/BattleCamera.h"
#include "engine/render/gltf/GltfSceneRenderer.h"
#include "engine/render/gltf/GltfSceneLod.h"

#include <array>
#include <cstdint>
#include <optional>
#include <SDL.h>
#include <nlohmann/json.hpp>
#include <vector>

namespace cyberpunk::battle::presentation {
using namespace engine;

class BattlePresentation {
public:
    explicit BattlePresentation(bool audioOutput = false);
    BattlePresentation(const BattleConstructionInputs& inputs, bool audioOutput = false);
    ~BattlePresentation();
    BattlePresentation(const BattlePresentation&) = delete;
    BattlePresentation& operator=(const BattlePresentation&) = delete;

    void prewarm(IRenderBackend& renderer);
    bool prewarmView(IRenderBackend&, int width, int height,
        const cyberpunk::environment::WorldEnvironmentSnapshot&,
        const cyberpunk::environment::RainPresentation&);
    void draw(IRenderBackend& renderer, int tick, int width, int height,
              bool cameraProbeAllowed = true,
              double presentationRemainderSeconds = 0.0,
              const cyberpunk::environment::WorldEnvironmentSnapshot& environment = {},
              const cyberpunk::environment::RainPresentation& rain = {}, unsigned motionView = 0);
    void drawOverlay(IRenderBackend& renderer, int width, int height) const;
    void replaceStationBoundary(std::unique_ptr<field::presentation::StationBoundary> boundary) noexcept;
    void replaceStationActors(std::vector<field::StationActor> actors) noexcept { stationActors_=std::move(actors); }
    void reset();
    void setFieldState(const nlohmann::json& state);
    void cancel();
    void requestExit();
    void skip();
    bool needsSceneSnapshot() const { return arrival_ && arrival_->needsSnapshot(); }
    void seedSceneSnapshot(IRenderBackend& renderer) { arrival_->seed(renderer); }
    void finishScenePass(IRenderBackend& renderer, int tick) {
        if (arrival_) arrival_->finish(renderer,tick); else renderer.endWorldSceneColorPass();
    }
    bool arriving() const noexcept { return arrival_ && arrivalTick_ < arrival_->duration(); }
    bool departing() const noexcept { return arrival_ && !cancelled_ && usesRules() && plugins_.rules().complete(plugins_.rules().context); }
    bool usesRules() const noexcept { return plugins_.rules().context != nullptr; }
    void menuNavigate(int delta);
    void menuConfirm();
    void menuBack();
    void menuSelect(int index);
    void menuClick(int x, int y, int width, int height);
    void inheritMenuController(std::optional<SDL_JoystickID> instance) { menus_.inheritController(instance); }
    void beginMenuInput(const engine::editor::EditorSdlGameInputContext& c) { if (usesRules() && !arriving() && !departing()) menus_.begin(c); }
    void menuInputEvent(const engine::editor::EditorSdlGameInputContext& c, const SDL_Event& e) { if (usesRules() && !arriving() && !departing()) menus_.event(c,e); }
    void endMenuInput(const engine::editor::EditorSdlGameInputContext& c) { if (usesRules() && !arriving() && !departing()) menus_.end(c); }
    void release();
    void setNavigationEnabled(bool enabled);
    void navigationEvent(const SDL_Event& event, Uint32 windowId, bool pointerInside);
    void navigationFrame(float deltaSeconds);
    bool usesAuthoredCast() const noexcept { return assets_->authoredCast(); }
    bool complete() const noexcept { return usesRules() ? plugins_.rules().complete(plugins_.rules().context) &&
        (!arrival_ || cancelled_ || recallTick_ >= BattleRecall::durationTicks)
                                                         : !sequence_.state().active; }
    nlohmann::json environmentState() const;
    nlohmann::json rainState() const { return rain_->state(); }
    nlohmann::json surfaceState() const { return surfaces_->state(environment_); }
    float weatherShelter() const { return rain_->query(cameraPose_.position+glm::vec3(0,.05f,0),{0,96,0})?1.f:0.f; }
    cyberpunk::environment::WeatherAudioFrame weatherAudioFrame(glm::vec3 wind={}) const {
        return {cameraPose_.position,cameraPose_.right,acoustics_->sources(),false,rain_->windExposure(cameraPose_.position,wind)};
    }
    nlohmann::json imports() const;
    nlohmann::json motionState() const;
    void invalidateMotionHistory();

    nlohmann::json state(int tick, std::array<int, 4> viewport) const;

private:
    std::uint64_t graphicsRevision_=0;
    render::WorldMotionHistory motionHistory_;
    struct MotionView {
        int tick=0;
        std::uint64_t frame=0;
        glm::vec3 camera{},forward{};
        std::string shot;
        render::gltf::scene::GltfSkinnedLodState trainerLod;
        bool valid=false;
    };
    std::array<MotionView,2> motionViews_{};
    std::uint64_t motionFrames_=0;
    unsigned motionView_=0;
    bool nativeMotion_=false;
    bool captureWithoutOverlay_ = false;
    int captureFastForwardUntil_ = -1;
    void ensureScope(IRenderBackend& renderer);
    void releaseBoundaryScope() noexcept;
    void drawScene(IRenderBackend& renderer, int hostTick, int tick, int width, int height,
                   double presentationRemainderSeconds, bool prewarming = false);
    bool prewarmed_ = false;
    std::size_t prewarmedViews_ = 0;
    std::unique_ptr<render::AtmosphereSky> atmosphere_;
    std::unique_ptr<cyberpunk::environment::OutdoorRain> rain_;
    std::unique_ptr<cyberpunk::environment::OutdoorSurfaces> surfaces_;
    std::unique_ptr<cyberpunk::environment::OutdoorFoliage> foliage_;
    cyberpunk::environment::OutdoorWind wind_;
    render::WorldWindSnapshot characterWind_;
    render::WorldEnvironmentLighting environment_;
    std::shared_ptr<const render::WeatherParticleFrame> weatherParticles_;
    cyberpunk::environment::OutskirtFixtureBinding fixtures_;
    cyberpunk::environment::OutskirtDiffuseBinding diffuse_;
    cyberpunk::environment::RainPresentation rainPresentation_;
    std::vector<int> atmosphereBackdropNodes_;
    BattleAnimationClock animationClock(const BattleRulesView& rules, int hostTick,
        int battleTick, double remainder = 0.0) const;
    void frameCamera(int tick, float aspect, double extraSeconds = 0.0);
    BattleCameraScene cameraScene(const BattleRulesView& rules) const;
    engine::camera::BattleCameraPose placeCamera(engine::camera::BattleCameraPose pose) const;
    void dispatch(cyberpunk::battle::BattleCue cue);
    int advanceArrival(int hostTick);
    void applyCameraNavigation(int tick, int width, int height, bool cameraProbeAllowed);
    bool consumeMenuIntent(int width, int height);
    void advanceRules(int tick, int width, int height);
    void dispatchMovePresentation(const BattleRulesView& rules,
        const battle::MovePresentation& move, int width, int height);
    void dispatchUtilityEffect(const BattleRulesView& rules);
    void stopMovePhase(const battle::MovePresentation& move, int phase);
    void advanceScriptedSequence(int tick);
    void advanceRecall(int hostTick);
    void sampleFrameCamera(int hostTick, int tick, int width, int height, double remainder);
    void openBattleMenu();
    nlohmann::json rulesState() const;
    nlohmann::json displayedRulesState() const;
    BattleEnvironmentColor moveEnvironmentColor(const BattleRulesView& rules, double remainder) const;

    // Consumers and persistent pose data must die before provider code unloads.
    BattlePluginResources plugins_;
    std::unique_ptr<BattleAssets> assets_;
    std::unique_ptr<BattleAnimation> animation_;
    BattleDisplay display_;
    camera::BattleCameraPose cameraPose_;
    std::unique_ptr<cyberpunk::environment::WeatherAcoustics> acoustics_;
    BattleFreeCamera freeCamera_;
    std::array<bool, 7> navigationKeys_{};
    glm::vec2 pendingLook_{0.0f};
    float pendingDolly_ = 0.0f;
    float navigationSeconds_ = 0.0f;
    bool navigationEnabled_ = false;
    BattleMenus menus_;
    bool rightMouseDown_ = false;
    bool cameraProbe_ = false;
    bool cameraProbeApplied_ = false;
    int cameraProbeAspectNumerator_ = 0;
    BattleCameraDirector cameraDirector_;
    double cameraPresentationRemainderSeconds_ = 0.0;
    cyberpunk::battle::BattleSequence sequence_;
    BattleHudAtlas hudAtlas_;
    BattleVfxPlugin vfxPlugin_;
    BattleAudio audio_;
    int rulesTick_ = 0;
    BattlePlacement placement_;
    std::unique_ptr<cyberpunk::field::presentation::StationBoundary> boundary_;
    std::vector<field::StationActor> stationActors_;
    std::unique_ptr<BattleArrival> arrival_;
    std::unique_ptr<BattleRecall> recall_;
    int arrivalTick_ = -1;
    int recallStart_ = -1, recallTick_ = -1;
    bool cancelled_ = false;
    bool knockoutCamera_ = false;
    bool activeEffect_ = false;
    std::string automationAction_;
    int automationActionTick_ = -1;
    IWorldResourceScope* scopes_ = nullptr;
    render::WorldResourceScopeId scope_ = 0;
    render::WorldResourceScopeId boundaryScope_ = 0;
    std::uint64_t boundaryRevision_ = 0;
    std::array<std::uint32_t,3> framePreparation_{};
    std::array<std::uint32_t,4> frameSpecialized_{}; // native records/draws, trail records/draws
    render::gltf::scene::GltfSceneCollectionStats frameCollection_{};
    render::gltf::scene::GltfSceneCollectionScheduler collectionScheduler_;
    cyberpunk::environment::OutskirtShadowCache staticShadowKeys_;
    engine::render::WorldShadowSchedule shadowSchedule_;
    engine::render::WorldSunShadowPlanner sunShadows_;
    engine::render::WorldPlacedProbes reflectionProbes_;
};

void writeBattleHandshake(const std::string& path, const char* host,
                          const std::string& requested, const BattlePresentation& preview,
                          IRenderBackend& renderer, int tick, int width, int height,
                          int renderFrame, std::array<int, 4> viewport,const nlohmann::json& weatherAudio = {});

} // namespace cyberpunk::battle::presentation
