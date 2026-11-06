#pragma once
#include "engine/render/WeatherParticles.h"
#include "engine/render/IWorldParticleLighting.h"
#include "engine/render/IRenderBackend.h"
#include <filesystem>
#include "engine/render/RainVolume.h"
#include <memory>
#include <unordered_map>
namespace cyberpunk::environment {
class OutdoorDust {
public:
    explicit OutdoorDust(const std::filesystem::path&);
    void prewarm(IRenderBackend&,engine::render::WorldResourceScopeId) const;
    void build(const engine::render::WorldEnvironmentLighting&,std::shared_ptr<const engine::render::WeatherParticleFrame>,glm::vec3,const float*,unsigned quality,const engine::render::RainCoverQuery&);
    void appendLighting(std::vector<engine::render::WorldParticleQuad>&)const;
    void useLighting(const std::string&,std::span<const std::array<glm::vec2,4>>);
    void draw(IRenderBackend&,engine::render::WorldResourceScopeId,const float*,int,int);
    bool visible()const{return quads_>0;}
    nlohmann::json state()const;
private:
    using Vertex=engine::render::backend::WorldMeshVertex;
    struct Image {
        std::string key;
        std::vector<unsigned char> bytes;
        std::vector<IRenderBackend::WorldTextureMipLevel> mips;
        int width=0,height=0;bool srgb=true;
    };
    struct Batch {
        std::vector<Vertex> vertices;std::vector<std::uint32_t> indices;
        nlohmann::json material;
        std::string texture,mask;
    };
    IRenderBackend::WorldTextureData texture(const Batch&) const;
    std::vector<engine::render::WeatherParticleEmitter> program_;
    std::shared_ptr<const engine::render::WeatherParticleFrame> frame_;
    std::unordered_map<std::string,Image> images_;
    std::vector<Batch> batches_;
    std::string light_;
    glm::vec4 projection_{};
    double seconds_=0;std::size_t quads_=0;
};
}
