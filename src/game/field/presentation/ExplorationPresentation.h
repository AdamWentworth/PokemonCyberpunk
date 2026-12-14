#include "engine/render/WorldShadowSchedule.h"
#include "engine/render/WorldPlacedProbes.h"
#pragma once
#include "game/environment/WorldEnvironmentSnapshot.h"
#include "game/environment/OutdoorWind.h"
#include "engine/render/WorldSunShadows.h"
#include "game/environment/OutskirtDiffuse.h"
#include "game/environment/OutskirtShadowCache.h"
#include "game/field/ExplorationSession.h"
#include "game/field/OutskirtLocomotion.h"
#include "game/field/presentation/StationBoundary.h"
#include "game/field/presentation/StationStock.h"
#include "game/field/presentation/StationStaticMeshes.h"
#include "engine/render/AnimationStateMachine.h"
#include "engine/render/AtmosphereSky.h"
#include "game/environment/OutdoorRain.h"
#include "game/environment/OutdoorSurfaces.h"
#include "game/environment/OutdoorFoliage.h"
#include "game/environment/WeatherAcoustics.h"
#include "game/environment/OutskirtLighting.h"
#include "engine/render/gltf/GltfSceneRenderer.h"
#include "engine/render/gltf/GltfSceneLod.h"
#include "engine/render/gltf/GltfSurfacePaint.h"
#include "engine/render/LandscapePalette.h"

#include <tuple>
#include <map>
#include <set>

namespace cyberpunk::battle::presentation { class BattlePresentation; }

namespace cyberpunk::field::presentation {
using namespace engine;
const std::array<glm::vec3, 10>& colors();
glm::mat4 viewProjection(const camera::ExplorationCameraPose& pose, int width, int height);
inline constexpr char stationTerrainFolder[]="Exterior/Road and Forecourt";
struct StationAssemblyPart {
    const char* id;
    const char* label;
    const char* assetId;
    const char* folder;
    const char* parentId;
    glm::vec3 minimum{}, maximum{};
    glm::vec3 origin{};
    std::vector<int> excludedNodes;
};

class OutskirtCloth;
class OutskirtHairWind;

class ExplorationPresentation {
public:
    explicit ExplorationPresentation(bool outskirt = false, const cyberpunk::field::OutskirtEncounterScene* encounter = nullptr,
        cyberpunk::environment::RainStyle rainStyle=cyberpunk::environment::configuredRainStyle(),
        std::shared_ptr<const cyberpunk::environment::OutdoorRainCover> existingRainCover = {},
        const std::filesystem::path& projectRoot = {});
    ~ExplorationPresentation();
    void draw(IRenderBackend& renderer, const cyberpunk::field::ExplorationSession& session, int width, int height,
        const cyberpunk::environment::WorldEnvironmentSnapshot& environment = {},
        const cyberpunk::environment::RainPresentation& rain = {},
        const camera::ExplorationCameraPose* reviewCamera=nullptr,const float* reviewMatrix=nullptr,
        bool captureMotion=true,unsigned motionView=0,const StationLayout* boundaryDraft=nullptr,
        std::optional<std::span<const StationActor>> actorDraft={},
        const std::optional<engine::scene::LandscapeTerrain>* landscapeDraft=nullptr,
        const std::vector<engine::scene::MeshPaintStamp>* paintDraft=nullptr,bool livePaint=false);
    struct MeshSurfacePick {
        render::gltf::scene::PaintSurfaceHit hit;
        glm::mat4 placement;
        std::string target, source;
    };
    render::gltf::scene::PaintMeshView paintTarget(std::string_view target,std::string_view asset,
        std::span<const StationActor>) const;
    struct SurfaceRay {
        glm::vec3 from,to;
        std::string_view ignore;
        std::optional<MeshSurfacePick> picked{};
    };
    void pickMeshSurfaces(std::span<const StationActor>,std::span<SurfaceRay>) const;
    std::optional<MeshSurfacePick> pickMeshSurface(std::span<const StationActor>,glm::vec3 from,glm::vec3 to,
        std::string_view ignore={}) const;
    void prewarmAtmosphere(IRenderBackend& renderer);
    nlohmann::json environmentState() const;
    nlohmann::json rainState() const { return rain_?rain_->state():nlohmann::json(); }
    std::shared_ptr<const cyberpunk::environment::OutdoorRainCover> rainCover() const {
        return rain_ ? rain_->cover() : nullptr;
    }
    nlohmann::json surfaceState() const { return surfaces_?surfaces_->state(lastEnvironment_):nlohmann::json(); }
    float weatherShelter(glm::vec3 camera) const { return rain_ && rain_->query(camera+glm::vec3(0,.05f,0),{0,96,0})?1.f:0.f; }
    cyberpunk::environment::WeatherAudioFrame weatherAudioFrame(const camera::ExplorationCameraPose& pose,bool indoors,glm::vec3 wind={}) const {
        return {pose.position,glm::cross(pose.forward,pose.up),acoustics_?acoustics_->sources():std::span<const cyberpunk::environment::RainSoundSource>{},indoors,indoors?0.f:rain_?rain_->windExposure(pose.position,wind):1.f};
    }
    void invalidateMotionHistory() {nativeMotion_=false;motionHistory_.clear();for(auto& v:motionViews_)v.valid=false;}
    void release();
    nlohmann::json motionState() const {
        const auto s=motionHistory_.stats();
        return {{"objects",s.objects},{"valid_previous",s.valid},{"deformed",s.deformed},
            {"deformation_bytes",s.deformationBytes},{"rendered_views",motionFrame_},
            {"rigid_changed",s.rigidChanged},{"deformation_changed",s.deformationChanged},
            {"stage",nativeMotion_?"native-field-velocity":"pose-producers-only"}};
    }
    nlohmann::json imports() const;
    nlohmann::json animationState(bool includeClothOffsets = false) const;
    const auto& outdoorAsset() const { return outskirt_; }
    const auto& wesAsset() const { return wes_; }
    const auto& willieAsset() const { return willie_; }
    std::span<const int> outdoorBackdropNodes() const { return atmosphereBackdropNodes_; }
    std::span<const StationAssemblyPart> stationAssembly() const { return stationAssembly_; }
    const StationAssemblyPart* stationAssetPart(std::string_view assetId) const;
    bool roomVisible() const { return roomVisible_; }
    const StationImport* stationImport(std::string_view id) const;
    bool hasLandscapeMaterialLibrary() const;
    bool refreshStaticImport(std::string_view id, std::string* error);
    using StationImports = std::map<std::string, StationImport, std::less<>>;
    // Transfer already loaded entries only after the scene commit succeeds.
    // Existing entries keep their current revision until explicit reimport.
    void retireMaterialSources(const std::vector<std::string>& ids);
    void adoptStaticImports(StationImports&& ready) { stationImports_.merge(ready); }
    render::LandscapeSurfaceSource landscapeSurface(std::string_view id) const;
    const render::LandscapePalette& landscapePalette(std::string_view id) const;
    const char* scrubSource() const noexcept { return foliage_?foliage_->scrubSource():nullptr; }
    std::vector<environment::ScrubPlacement> authoredShrubs() const {
        return foliage_?foliage_->authoredShrubs():std::vector<environment::ScrubPlacement>{};
    }
    auto scrubPreview() const {
        return foliage_?foliage_->scrubPreview():std::shared_ptr<const render::gltf::scene::GltfSceneAsset>{};
    }
private:
    std::uint64_t graphicsRevision_=0;
    bool nativeMotion_=false;
    render::WorldMotionHistory motionHistory_;
    std::unordered_map<std::string,std::uint64_t> motionActors_;
    std::uint64_t motionFrame_=0;
    struct MotionViewState {
        int tick=0;
        glm::vec3 camera{},forward{};
        std::uint64_t frame=0;
        bool valid=false;
    };
    std::array<MotionViewState,2> motionViews_;
    std::unique_ptr<render::AtmosphereSky> atmosphere_;
    std::unique_ptr<cyberpunk::environment::OutdoorRain> rain_;
    std::unique_ptr<cyberpunk::environment::OutdoorSurfaces> surfaces_;
    std::unique_ptr<cyberpunk::environment::OutdoorFoliage> foliage_;
    cyberpunk::environment::OutdoorWind wind_;
    std::unique_ptr<cyberpunk::environment::WeatherAcoustics> acoustics_;
    render::WorldEnvironmentLighting lastEnvironment_;
    std::shared_ptr<const render::WeatherParticleFrame> weatherParticles_;
    cyberpunk::environment::OutskirtFixtureBinding fixtures_;
    cyberpunk::environment::OutskirtDiffuseBinding diffuse_;
    std::array<std::shared_ptr<const render::gltf::scene::GltfSceneAsset>,10> assets_;
    std::array<render::gltf::scene::GltfScenePose,10> poses_;
    std::shared_ptr<const render::gltf::scene::GltfSceneAsset> outskirt_, wes_, willie_;
    render::gltf::scene::GltfScenePose outskirtPose_;
    std::vector<StationAssemblyPart> stationAssembly_;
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
    std::unique_ptr<OutskirtCloth> wesCloth_;
    std::unique_ptr<OutskirtHairWind> wesHairWind_;
    OutskirtLocomotionClips wesClips_;
    render::animation::AnimationStateMachine wesMachine_;
    render::animation::AnimationStateFrame wesFrame_;
    int wesLastTick_ = 0;
    int wesLastReset_ = -1;
    float wesFacingRadians_ = 0.0f;
    float wesCyclePhase_ = 0.0f;
    bool faceMovement_ = false;
    std::unique_ptr<StationBoundary> boundary_;
    std::vector<StationLayoutPoint> initialStationProps_;
    std::optional<StationLayout> boundaryDraft_;
    std::unique_ptr<StationBoundary> previewBoundary_;
    render::WorldResourceScopeId previewBoundaryScope_ = 0;
    render::WorldResourceScopeId landscapeScope_ = 0;
    std::optional<engine::scene::LandscapeTerrain> landscapeSnapshot_;
    StationImports stationImports_;
    StationImports stockLods_;
    std::set<std::uint64_t> smallStock_;
    struct StockStats {
        std::size_t full=0, reduced=0, hidden=0, triangles=0, fullTriangles=0, transparentSurfaces=0;
    } stockStats_;
    struct FreezerStock {
        std::vector<glm::mat4> placements;
        FreezerTints tints;
        StationImport combined;
        StationImport transparent;
    };
    // Product, case and source assignments. Retain both levels across camera changes.
    using FreezerKey=std::tuple<std::string,std::string,std::string>;
    std::map<FreezerKey,std::array<FreezerStock,2>> freezerStock_;
    struct BottleLayers { StationImport body, glass; };
    std::map<std::string,BottleLayers,std::less<>> bottleLayers_;
    std::filesystem::path projectRoot_, landscapeLibraryRoot_;
    mutable std::map<std::string,render::LandscapePalette,std::less<>> landscapePalettes_;
    std::uint64_t landscapeGeometryGroup_ = 0;
    std::shared_ptr<const render::gltf::scene::GltfSceneAsset> landscapeAsset_;
    void updateLandscape(const std::optional<engine::scene::LandscapeTerrain>*);
    void releaseLandscape();
    std::optional<std::size_t> landscapeSourceMaterial() const;
    void releasePaint();
    void drawSurfacePaint(IRenderBackend&,const glm::mat4&,int width,int height,const camera::ExplorationCameraPose&,
        std::span<const engine::scene::MeshPaintStamp>,std::span<const StationActor>,bool live);
    std::vector<engine::scene::MeshPaintStamp> paintSnapshot_;
    std::vector<StationActor> paintActors_;
    std::vector<IRenderBackend::WorldMeshVertex> paintVertices_;
    std::vector<std::uint32_t> paintIndices_;
    render::WorldResourceScopeId paintScope_=0;
    std::uint64_t boundaryRevision_ = 0;
    void updateBoundaryPreview(const StationLayout*);
    void releaseImportScope();
    void releaseBoundaryPreviewScope();
    bool outskirtMode_ = false;
    bool authoredOnly_ = false;
    bool calibration_ = false;
    bool calibrationSkyOnly_ = false;
    bool roomVisible_ = false;
    bool interiorPrepared_ = false;
    IWorldResourceScope* scopes_ = nullptr;
    render::WorldResourceScopeId scope_ = 0;
    render::WorldResourceScopeId importsScope_ = 0;
    std::array<std::uint32_t,3> framePreparation_{};
    std::uint64_t playerSurfaceTriangles_ = 0;
    render::gltf::scene::GltfSkinnedLodState fieldPlayerLod_, reviewPlayerLod_;
    render::gltf::scene::GltfSceneCollectionStats frameCollection_{};
    render::gltf::scene::GltfSceneCollectionScheduler collectionScheduler_;
    cyberpunk::environment::OutskirtShadowCache staticShadowKeys_;
    engine::render::WorldShadowSchedule shadowSchedule_;
    engine::render::WorldSunShadowPlanner sunShadows_;
    engine::render::WorldPlacedProbes reflectionProbes_;
};
void writeHandshake(const std::string& path, const char* host, const std::string& requested,
    const cyberpunk::field::ExplorationSession& session, const ExplorationPresentation& presentation, IRenderBackend& renderer,
    int width, int height, int renderFrame, const nlohmann::json& weatherAudio = {});
void writeEncounterHandshake(const std::string& path, const char* host, const std::string& requested,
    const cyberpunk::field::ExplorationSession& session, const ExplorationPresentation& presentation,
    const cyberpunk::battle::presentation::BattlePresentation* battle, int battleTick, int encounterCount, const std::string& lastOutcome,
    IRenderBackend& renderer, int width, int height, int renderFrame, std::array<int,4> viewport, const nlohmann::json& weatherAudio = {});
} // namespace cyberpunk::field::presentation
