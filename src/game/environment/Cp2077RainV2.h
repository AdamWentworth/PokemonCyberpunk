#pragma once
#include "game/environment/Cp2077Rain.h"
#include "game/environment/Cp2077RainMath.h"
#include "engine/render/WorldRainMap.h"
#include "engine/render/IWorldPrecipitationLighting.h"
#include "engine/render/IWorldParticleLighting.h"
#include "engine/render/ParticleEmission.h"

namespace cyberpunk::environment {
class Cp2077RainV2 {
public:
    explicit Cp2077RainV2(const std::filesystem::path&,bool gpuMotion=false,bool retailBindings=false);
    void build(const engine::render::WorldEnvironmentLighting&,glm::vec3,const float*,const engine::render::RainCoverQuery&,
        const engine::render::RainCoverQuery& splashQuery={},std::uint64_t generation=0);
    void prewarm(IRenderBackend&,engine::render::WorldResourceScopeId) const;
    void draw(IRenderBackend&,engine::render::WorldResourceScopeId,const float*,int,int,unsigned) const;
    void useLighting(engine::render::WorldPrecipitationLightingResult value){lighting_=std::move(value);}
    std::span<const IRenderBackend::WorldMeshVertex> splashVertices() const {return splash_.vertices;}
    void useSplashLighting(std::string key,std::span<const std::array<glm::vec2,4>> coordinates) {
        engine::render::applyParticleLightingCoordinates(splash_.vertices,coordinates);particleLighting_=std::move(key);
    }
    nlohmann::json state() const;
    void useRainMap(std::string key,const std::array<engine::render::WorldRainMap::Published,2>& maps);
    std::span<const IRenderBackend::WorldMeshVertex> nearVertices() const { return near_.vertices; }
private:
    using Vertex=IRenderBackend::WorldMeshVertex;
    using Batch=Cp2077Rain::Batch;
    struct HeightMap {
        glm::vec2 origin{};
        float step=0, referenceY=0;
        bool valid=false;
        std::array<float,32*32> encoded{};
    };
    struct PreparedVertex { glm::vec3 position; std::uint32_t card; float opacity; };
    struct Cards {
        std::vector<glm::vec3> anchors;
        std::vector<cp2077::CardFrame> frames;
        std::vector<PreparedVertex> vertices;
    };
    IRenderBackend::WorldTextureData texture(const Batch&,bool depth) const;
    glm::vec4 wind(glm::vec2) const;
    void buildSplashes(glm::vec3,const float*,const engine::render::RainCoverQuery&);
    void updateMap(HeightMap&,glm::vec3,const engine::render::RainCoverQuery&);
    float shelter(glm::vec3) const;
    Cp2077Rain source_;
    Batch near_,far_;
    Cards nearCards_,farCards_;
    std::array<glm::vec4,64*64> wind_{};
    std::array<std::vector<unsigned char>,2> maskBytes_;
    std::array<std::vector<IRenderBackend::WorldTextureMipLevel>,2> maskMips_;
    std::array<HeightMap,2> maps_{};
    glm::vec2 depthCoefficients_{};
    // V3 uses the existing vertex palette as raw floats, bypassing skinning.
    // Two height maps + 32 header floats fit 65 pairs of 4x4 matrices.
    bool gpuMotion_=false;
    bool retailBindings_=false;
    float maskLodBias_=-2.0625f;
    std::array<float,2080> gpuData_{};
    std::string rainMapKey_;
    engine::render::WorldPrecipitationLightingResult lighting_;
    std::array<unsigned char,64*64*4> gpuWind_{};
    IRenderBackend::WorldTextureMipLevel gpuWindMip_{};
    std::string gpuWindKey_;
    struct Splash { std::uint64_t event=~std::uint64_t(0);glm::vec3 position{};double born=0;float lifetime=0;bool valid=false; };
    std::array<Splash,120> splashEvents_{};
    Batch splash_;
    engine::render::ParticleEmission splashEmission_;
    std::string particleLighting_;
    std::uint32_t splashSeed_=0;
    std::uint64_t splashGeneration_=0;
    std::vector<unsigned char> splashBytes_;
    std::vector<IRenderBackend::WorldTextureMipLevel> splashMips_;
    bool splashesEnabled_=true;
    double seconds_=0;
    float intensity_=0;
    std::size_t queries_=0,covered_=0;
};
bool configuredCp2077RainV2();
std::filesystem::path configuredCp2077RainV2Package();
}
