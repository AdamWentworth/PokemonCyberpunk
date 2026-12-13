#pragma once
#include "engine/render/WorldIndirectLighting.h"
#include <nlohmann/json_fwd.hpp>
class IRenderBackend;
namespace cyberpunk::environment {
struct OutdoorProfile;
class OutskirtDiffuseBinding {
public:
    void bind(const engine::render::gltf::scene::GltfSceneAsset&,const OutdoorProfile*);
    void clear(IRenderBackend&);
    void apply(IRenderBackend&,const engine::render::WorldEnvironmentLighting&,
        const std::array<float,3>& camera,const std::array<float,16>& viewProjection,const std::array<std::array<float,4>,32>& emission,
        std::uint64_t identity,std::uint64_t revision,const engine::render::WorldEnvironmentLighting* street=nullptr);
    nlohmann::json state() const;
private:
    std::shared_ptr<const engine::render::IndirectTransport> transport_;
    std::shared_ptr<const engine::render::PreparedIndirectTransport> prepared_;
    std::array<std::array<float,3>,32> emissionScale_{};
    std::size_t immutableBytes_=0,workingBytes_=0;
    bool enabled_=false;
};
}
