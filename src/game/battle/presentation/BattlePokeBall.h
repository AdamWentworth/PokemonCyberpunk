#pragma once

#include "engine/camera/BattleCamera.h"
#include "engine/render/gltf/GltfSceneRenderer.h"
#include "vfxlibrary/Effect.h"
#include <array>

namespace cyberpunk::battle::presentation {

// Game-selected prop, registered onto the library's retained ball samples.
class BattlePokeBall {
public:
    explicit BattlePokeBall(const std::filesystem::path& manifest);
    vfxlibrary::Effect replace(vfxlibrary::Effect effect, std::size_t group);
    std::vector<glm::mat4> placements(std::size_t group, std::int64_t ms,
                                    bool centered = false) const;
    void prewarm(IRenderBackend&) const;
    struct Collected { std::size_t object;std::uint64_t motionObject;std::array<float,16> placement; };
    void collect(engine::render::gltf::scene::GltfSceneViewFamily&, std::size_t group,
        std::int64_t ms,const glm::mat4& world,std::uint64_t motionBase,
        std::vector<Collected>&,bool centered=false) const;
    void render(IRenderBackend&, std::size_t group, std::int64_t ms,
                const glm::mat4& world, const engine::camera::BattleCameraPose&,
                const float* viewProjection, int width, int height,
                bool centered = false,
                const engine::render::WorldEnvironmentLighting& environment = {}) const;
    const engine::render::gltf::scene::GltfSceneAsset& model() const { return *model_; }

private:
    struct Track {
        vfxlibrary::Mesh mesh;
        glm::mat4 localFromFrame{1};
    };
    std::array<std::vector<Track>,3> tracks_;
    std::array<vfxlibrary::Effect,3> clocks_;
    std::shared_ptr<const engine::render::gltf::scene::GltfSceneAsset> model_;
    engine::render::gltf::scene::GltfScenePose pose_;
};
}
