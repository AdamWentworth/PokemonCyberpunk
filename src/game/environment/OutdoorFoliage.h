#pragma once
#include "engine/render/WorldMotionHistory.h"
#include "game/environment/FoliageWind.h"
#include "game/environment/DesertVegetation.h"
#include "engine/render/IRenderBackend.h"
#include "engine/render/IWorldResourceScope.h"
#include <filesystem>
#include <nlohmann/json.hpp>

namespace cyberpunk::environment {
struct FoliageAsset {
    FoliageWindModel wind;
    std::vector<FoliageVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<unsigned char> color;
    std::vector<unsigned char> colorMipData;
    float alphaCutoff=.3f;
    std::vector<glm::vec4> noise;
    int colorWidth=0,colorHeight=0,noiseWidth=0,noiseHeight=0;
    glm::vec3 placement{};
    float strength=.35f;
    std::string identity;
};
FoliageAsset loadFoliageAsset(const std::filesystem::path&);
class OutdoorFoliage {
public:
    OutdoorFoliage(const std::string& scenePath,const std::string& profileId);
    const char* scrubSource() const noexcept { return vegetation_?vegetation_->scrubSource():nullptr; }
    std::vector<ScrubPlacement> authoredShrubs() const {
        return !disabled_&&vegetation_?vegetation_->authoredShrubs():std::vector<ScrubPlacement>{};
    }
    auto scrubPreview() const {
        return vegetation_?vegetation_->scrubPreview():std::shared_ptr<const engine::render::gltf::scene::GltfSceneAsset>{};
    }
    void setPlacedScrub(std::span<const ScrubPlacement> placed) { if(vegetation_)vegetation_->setPlacedScrub(placed); }
    void prewarm(IRenderBackend&,engine::render::WorldResourceScopeId) const;
    // CPU-only family collection; complete before any view submits GPU work.
    void collect(const engine::render::WorldEnvironmentLighting&);
    void prepareView(const engine::render::WorldEnvironmentLighting&,glm::vec3 camera,const float* viewProjection);
    void prepareDeformations(IRenderBackend&);
    void draw(IRenderBackend&,engine::render::WorldResourceScopeId,
        const engine::render::WorldEnvironmentLighting&,glm::vec3 camera,glm::vec3 cameraForward,const float* vp,int width,int height,bool shadow,
        engine::render::WorldMotionHistory* motion=nullptr);
    std::uint64_t shadowRevision(const engine::render::WorldEnvironmentLighting&,glm::vec3,const float*);
    nlohmann::json state() const;
    std::uint64_t additionalResourceBudget() const { return vegetation_?40ull*1024*1024:0; }
private:
    std::unique_ptr<DesertVegetation> vegetation_;
    void update(const engine::render::WorldEnvironmentLighting&);
    IRenderBackend::WorldTextureData texture() const;
    FoliageAsset asset_;
    std::vector<IRenderBackend::WorldMeshVertex> vertices_;
    std::vector<IRenderBackend::WorldTextureMipLevel> colorMips_;
    std::vector<glm::vec3> positions_,normals_;
    double lastSeconds_=-1,overrideSeconds_=-1;
    glm::vec3 lastDirection_{};
    float strength_=0,maxTravel_=0;
    std::uint64_t checksum_=0;
    std::uint64_t shadowChecksum_=0,visibleChecksum_=0;
    bool disabled_=false,reference_=false;
    std::string textureKey_;
};
}
