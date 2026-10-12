#include "game/environment/OutdoorRain.h"
#include "game/environment/RainArt.h"
#include "game/environment/OutdoorSurfaces.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <stdexcept>

namespace cyberpunk::environment {
OutdoorRain::OutdoorRain(const engine::render::gltf::scene::GltfSceneAsset& asset,
    std::span<const int> excludedNodes) {
    std::vector<glm::vec3> vertices;std::vector<std::uint32_t> indices;
    for (const auto& primitive : asset.primitives) {
        if (primitive.skinIndex>=0 || primitive.nodeIndex<0 ||
            std::find(excludedNodes.begin(),excludedNodes.end(),primitive.nodeIndex)!=excludedNodes.end()) continue;
        // Blended and cutout cards cannot stand in for solid roof geometry.
        if (primitive.materialIndex>=0 && asset.materials.at(primitive.materialIndex).alphaMode!=0) continue;
        const auto& transform=asset.nodes.at(primitive.nodeIndex).defaultGlobal;
        const auto offset=static_cast<std::uint32_t>(vertices.size());
        for (const auto& v : primitive.vertices)
            vertices.push_back(glm::vec3(transform*glm::vec4(v.x,v.y,v.z,1)));
        for (std::size_t i=0;i<primitive.indices.size();i+=3) {
            const auto a=offset+primitive.indices[i],b=offset+primitive.indices[i+1],c=offset+primitive.indices[i+2];
            const glm::vec3 normal=glm::cross(vertices[b]-vertices[a],vertices[c]-vertices[a]);
            if (glm::dot(normal,normal)<=1.e-12f) { ++degenerateTriangles_;continue; }
            indices.insert(indices.end(),{a,b,c});
        }
    }
    triangles_=indices.size()/3;
    if (indices.empty()) throw std::runtime_error("Outdoor rain needs solid scene cover geometry");
    engine::collision::ColliderId id;std::string error;
    if (!cover_.addTriangleMesh({},vertices,indices,id,&error))
        throw std::runtime_error("Outdoor rain cover: "+error);
    prepareRainArt(rain_);
}
std::optional<engine::render::RainHit> OutdoorRain::query(glm::vec3 origin,glm::vec3 displacement) const {
    std::optional<engine::collision::Hit> hit;std::string error;
    if (!cover_.rayCast(origin,displacement,hit,{},&error))
        throw std::runtime_error("Outdoor rain query: "+error);
    if (!hit) return {};
    return engine::render::RainHit{hit->point,hit->normal,hit->fraction};
}
void OutdoorRain::draw(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope,
    const engine::render::WorldEnvironmentLighting& environment,glm::vec3 camera,
    const float* vp,int width,int height,const RainPresentation& settings,const OutdoorSurfaces* surfaces) {
    lastRain_=settings;
    auto visible=environment;
    if (engine::env::flagEnabled("PHLOSION_DISABLE_RAIN")) visible.rainIntensity=0;
    stats_=rain_.build(visible,camera,[this,surfaces,&visible](glm::vec3 p,glm::vec3 d) {
        auto hit=query(p,d);
        if (hit&&surfaces) hit->water=surfaces->impactWater(hit->point,hit->normal,visible);
        return hit;
    },settings.profile.visual,
        settings.motion?&*settings.motion:nullptr,settings.profile.layers?&*settings.profile.layers:nullptr);
    rain_.draw(renderer,scope,vp,width,height);
}
nlohmann::json OutdoorRain::state() const {
    nlohmann::json contacts=nlohmann::json::array();
    for (const auto& hit : rain_.visibleImpacts()) contacts.push_back({{"id",hit.id},{"age",hit.age},{"water",hit.water},
        {"point",{hit.point.x,hit.point.y,hit.point.z}},{"normal",{hit.normal.x,hit.normal.y,hit.normal.z}}});
    return {{"enabled",!engine::env::flagEnabled("PHLOSION_DISABLE_RAIN")},
        {"preset",lastRain_.selected},{"resolved",rainProfileState(lastRain_.profile)},
        {"drops",stats_.drops},{"impacts",stats_.impacts},{"covered",stats_.covered},
        {"solid_impacts",stats_.solidImpacts},{"water_impacts",stats_.waterImpacts},
        {"impact_quads",stats_.impactQuads},{"new_impacts",stats_.newImpacts},
        {"impact_atlas","cyberpunk-rain-impact-atlas-v3"},{"impact_model","drop-contacts/v1"},
        {"contacts",contacts},
        {"band_drops",stats_.bandDrops},{"streak_atlas","cyberpunk-rain-streak-atlas-v2"},
        {"queries",stats_.queries},{"cover_triangles",triangles_},
        {"degenerate_triangles",degenerateTriangles_},
        {"max_drops",engine::render::RainVolume::maxDrops},{"max_impacts",engine::render::RainVolume::maxImpacts},
        {"max_impact_quads",engine::render::RainVolume::maxImpactQuads}};
}
} // namespace cyberpunk::environment
