#pragma once
#include "game/field/ExplorationSession.h"
#include "engine/render/AnimationStateMachine.h"
#include "engine/render/AtmosphereSky.h"
#include "game/environment/OutdoorRain.h"
#include "engine/render/gltf/GltfSceneRenderer.h"

namespace cyberpunk::battle::presentation { class BattlePresentation; }

namespace cyberpunk::field::presentation {
using namespace engine;
const std::array<glm::vec3, 10>& colors();
glm::mat4 viewProjection(const camera::ExplorationCameraPose& pose, int width, int height);
class ExplorationPresentation {
public:
    explicit ExplorationPresentation(bool outskirt = false, const cyberpunk::field::OutskirtEncounterScene* encounter = nullptr);
    ~ExplorationPresentation();
    void draw(IRenderBackend& renderer, const cyberpunk::field::ExplorationSession& session, int width, int height,
        const engine::render::WorldEnvironmentLighting& environment = {});
    void prewarmAtmosphere(IRenderBackend& renderer);
    nlohmann::json environmentState() const;
    nlohmann::json rainState() const { return rain_?rain_->state():nlohmann::json(); }
    void release();
    nlohmann::json imports() const;
    nlohmann::json animationState() const;
private:
    std::unique_ptr<render::AtmosphereSky> atmosphere_;
    std::unique_ptr<cyberpunk::environment::OutdoorRain> rain_;
    render::WorldEnvironmentLighting lastEnvironment_;
    std::array<std::shared_ptr<const render::gltf::scene::GltfSceneAsset>,10> assets_;
    std::array<render::gltf::scene::GltfScenePose,10> poses_;
    std::shared_ptr<const render::gltf::scene::GltfSceneAsset> outskirt_, wes_, willie_;
    render::gltf::scene::GltfScenePose outskirtPose_;
    std::vector<int> atmosphereBackdropNodes_;
    std::shared_ptr<const render::gltf::scene::GltfSceneAsset> interiorAsset_;
    render::gltf::scene::GltfScenePose interiorPose_;
    std::vector<std::shared_ptr<const render::gltf::scene::GltfSceneAsset>> residents_;
    nlohmann::json residentFrame_ = nlohmann::json::array();
    std::unordered_map<std::string, std::shared_ptr<const render::gltf::scene::GltfSceneAsset>> storyAssets_;
    int truckMotionNode_ = -1;
    glm::mat4 truckBindInverse_{1};
    nlohmann::json storyFrame_ = nlohmann::json::array();
    int willieIdleClip_ = -1;
    float willieYawRadians_ = 0.0f;
    render::animation::AnimationStateMachine wesMachine_;
    render::animation::AnimationStateFrame wesFrame_;
    int wesLastTick_ = 0;
    int wesLastReset_ = -1;
    float wesFacingRadians_ = 0.0f;
    float wesCyclePhase_ = 0.0f;
    bool faceMovement_ = false;
    bool outskirtMode_ = false;
    bool calibration_ = false;
    bool calibrationSkyOnly_ = false;
    bool interiorPrepared_ = false;
    IWorldResourceScope* scopes_ = nullptr;
    render::WorldResourceScopeId scope_ = 0;
};
void writeHandshake(const std::string& path, const char* host, const std::string& requested,
    const cyberpunk::field::ExplorationSession& session, const ExplorationPresentation& presentation, IRenderBackend& renderer,
    int width, int height, int renderFrame);
void writeEncounterHandshake(const std::string& path, const char* host, const std::string& requested,
    const cyberpunk::field::ExplorationSession& session, const ExplorationPresentation& presentation,
    const cyberpunk::battle::presentation::BattlePresentation* battle, int battleTick, int encounterCount, const std::string& lastOutcome,
    IRenderBackend& renderer, int width, int height, int renderFrame, std::array<int,4> viewport);
} // namespace cyberpunk::field::presentation
