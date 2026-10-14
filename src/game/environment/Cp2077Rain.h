#pragma once
#include "engine/render/RainVolume.h"
#include <filesystem>
#include <nlohmann/json.hpp>

namespace cyberpunk::environment {
// Source-specific interpretation; generic mesh submission remains engine-owned.
class Cp2077Rain {
public:
    explicit Cp2077Rain(const std::filesystem::path& package);
    void build(const engine::render::WorldEnvironmentLighting&,glm::vec3 camera,const float* vp,
        const engine::render::RainCoverQuery&);
    void prewarm(IRenderBackend&,engine::render::WorldResourceScopeId) const;
    void draw(IRenderBackend&,engine::render::WorldResourceScopeId,const float* vp,int width,int height,unsigned mask) const;
    nlohmann::json state() const;
    std::span<const IRenderBackend::WorldMeshVertex> nearVertices() const { return near_.vertices; }
    std::span<const IRenderBackend::WorldMeshVertex> splashVertices() const { return splash_.vertices; }
private:
    friend class Cp2077RainV2;
    using Vertex=IRenderBackend::WorldMeshVertex;
    struct SourceVertex { glm::vec3 position;glm::vec2 uv; };
    struct SourceMesh { std::vector<SourceVertex> vertices;std::vector<std::uint32_t> indices; };
    struct Image { std::string key;int width=0,height=0;std::vector<unsigned char> pixels; };
    struct Batch { Image image;std::vector<Vertex> vertices;std::vector<std::uint32_t> indices; };
    struct Column { int x=0,z=0;bool used=false,hit=false;float height=0; };
    IRenderBackend::WorldTextureData texture(const Batch&,bool normal=false) const;
    float roof(glm::vec3,float,const engine::render::RainCoverQuery&);
    SourceMesh nearSource_,farSource_;
    Batch near_,far_,splash_;
    Image splashNormal_;
    std::array<Column,2048> columns_{};
    float density_=0,width_=0,length_=0,speed_=0,nearOpacity_=0,farOpacity_=0,splashOpacity_=0;
    std::size_t queries_=0,covered_=0,splashes_=0;
    double seconds_=0;
    float intensity_=0;
};
bool configuredCp2077Rain();
std::filesystem::path configuredCp2077RainPackage();
}
