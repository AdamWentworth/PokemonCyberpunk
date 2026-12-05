#pragma once
#include "engine/render/WorldMotionHistory.h"
#include "engine/render/IRenderBackend.h"
#include "engine/render/IWorldResourceScope.h"
#include <filesystem>
#include <memory>
#include <span>
#include <vector>
#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>

namespace engine::render::gltf::scene { struct GltfSceneAsset; }

namespace cyberpunk::environment {
struct ScrubPlacement {
    std::uint64_t identity;
    glm::vec3 position;
    float yaw=0, scale=1;
    bool operator==(const ScrubPlacement&) const = default;
};

class DesertVegetation {
public:
    explicit DesertVegetation(const std::filesystem::path& root);
    ~DesertVegetation();
    const char* scrubSource() const noexcept;
    std::shared_ptr<const engine::render::gltf::scene::GltfSceneAsset> scrubPreview() const;
    std::vector<ScrubPlacement> authoredShrubs() const;
    void setPlacedScrub(std::span<const ScrubPlacement>);
    void prewarm(IRenderBackend&,engine::render::WorldResourceScopeId) const;
    // CPU-only family collection; complete before any view submits GPU work.
    void collect(const engine::render::WorldEnvironmentLighting&);
    void prepareView(const engine::render::WorldEnvironmentLighting&,glm::vec3 camera,const float* viewProjection);
    void prepareDeformations(IRenderBackend&);
    void draw(IRenderBackend&,engine::render::WorldResourceScopeId,
        const engine::render::WorldEnvironmentLighting&,glm::vec3,glm::vec3,const float*,int,int,bool,
        engine::render::WorldMotionHistory* motion=nullptr);
    std::uint64_t shadowRevision(const engine::render::WorldEnvironmentLighting&,glm::vec3,const float*);
    nlohmann::json state() const;
private:
    struct Data;
    std::unique_ptr<Data> data_;
};
}
