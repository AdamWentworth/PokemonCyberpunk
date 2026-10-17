#pragma once
#include "engine/render/WorldDiffuseProbes.h"
#include <optional>
class IRenderBackend;
namespace cyberpunk::environment {
struct OutdoorProfile;
class OutskirtDiffuseBinding {
public:
    void bind(const engine::render::gltf::scene::GltfSceneAsset&,const OutdoorProfile*);
    void apply(IRenderBackend&,const engine::render::WorldEnvironmentLighting&);
    nlohmann::json state() const;
private:
    std::optional<engine::render::DiffuseProbeTransport> transport_;
    engine::render::WorldDiffuseProbeUniforms packet_{};
    std::vector<engine::render::WorldRectLight> lastSources_;
};
}
