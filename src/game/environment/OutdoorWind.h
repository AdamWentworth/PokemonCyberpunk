#pragma once
#include "engine/render/IWorldWindField.h"
#include "engine/render/IRenderBackend.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include <nlohmann/json.hpp>
namespace cyberpunk::environment {
class OutdoorWind {
public:
    static constexpr std::uint64_t resourceBudget=16ull*1024*1024;
    void bind(const engine::render::gltf::scene::GltfSceneAsset&);
    void prepare(IRenderBackend&,std::uint64_t owner,const engine::render::WorldEnvironmentLighting&,
        std::array<float,3> camera,std::array<float,3> forward,
        const glm::vec3* actor=nullptr,const glm::vec3* velocity=nullptr);
    glm::vec2 characterWind(const engine::render::WorldWindSnapshot&, glm::vec3 position) const;
    nlohmann::json state() const;
private:
    std::vector<engine::render::WorldWindShelter> shelters_;
    engine::render::WorldWindSnapshot last_;
    std::size_t impulses_=0;
};
}
