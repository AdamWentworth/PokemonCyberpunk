#include "game/environment/OutdoorRain.h"
#include "game/environment/RainArt.h"
#include "game/environment/OutdoorSurfaces.h"
#include "game/environment/OutdoorProfile.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <stdexcept>

namespace cyberpunk::environment {
OutdoorRain::OutdoorRain(const engine::render::gltf::scene::GltfSceneAsset& asset,
    std::span<const int> excludedNodes, const OutdoorProfile* inputProfile)
    : profile_(inputProfile ? std::optional<OutdoorProfile>(*inputProfile) : std::nullopt) {
    if (const auto* profile=this->profile()) validateOutdoorProfileGeometry(*profile,asset.sourceIdentity);
    std::vector<int> coverExclusions(excludedNodes.begin(),excludedNodes.end());
    const auto* coverProfile=profile();
    const float minAltitude=coverProfile?coverProfile->rainCoverMinAltitude:0;
    if (const auto* profile=this->profile()) for (const auto& name:profile->rainCoverExcludedNodes) {
        const auto node=std::find_if(asset.nodes.begin(),asset.nodes.end(),[&](const auto& n){return n.name==name;});
        if (node==asset.nodes.end()) throw std::runtime_error("Rain cover exclusion node missing: "+name);
        coverExclusions.push_back(static_cast<int>(node-asset.nodes.begin()));
    }
    std::vector<glm::vec3> vertices;std::vector<std::uint32_t> indices;
    for (const auto& primitive : asset.primitives) {
        if (primitive.skinIndex>=0 || primitive.nodeIndex<0 ||
            std::find(coverExclusions.begin(),coverExclusions.end(),primitive.nodeIndex)!=coverExclusions.end()) continue;
        // Blended and cutout cards cannot stand in for solid roof geometry.
        if (primitive.materialIndex>=0 && asset.materials.at(primitive.materialIndex).alphaMode!=0) continue;
        const auto& transform=asset.nodes.at(primitive.nodeIndex).defaultGlobal;
        const auto offset=static_cast<std::uint32_t>(vertices.size());
        for (const auto& v : primitive.vertices)
            vertices.push_back(glm::vec3(transform*glm::vec4(v.x,v.y,v.z,1)));
        for (std::size_t i=0;i<primitive.indices.size();i+=3) {
            const auto a=offset+primitive.indices[i],b=offset+primitive.indices[i+1],c=offset+primitive.indices[i+2];
            const glm::vec3 normal=glm::cross(vertices[b]-vertices[a],vertices[c]-vertices[a]);
            const float longestEdgeSquared=std::max({glm::dot(vertices[b]-vertices[a],vertices[b]-vertices[a]),
                glm::dot(vertices[c]-vertices[a],vertices[c]-vertices[a]),
                glm::dot(vertices[c]-vertices[b],vertices[c]-vertices[b])});
            // Generated bevels can contain sub-millimetre slivers which collapse
            // in the collision codec. They remain rendered, but cannot form a
            // reliable rain-catching surface at this world's metre scale.
            if (glm::dot(normal,normal)<=std::max(1.e-12f,longestEdgeSquared*minAltitude*minAltitude)) {
                ++degenerateTriangles_;continue;
            }
            indices.insert(indices.end(),{a,b,c});
        }
    }
    triangles_=indices.size()/3;
    if (indices.empty()) throw std::runtime_error("Outdoor rain needs solid scene cover geometry");
    engine::collision::ColliderId id;std::string error;
    if (!cover_.addTriangleMesh({},vertices,indices,id,&error))
        throw std::runtime_error("Outdoor rain cover: "+error);
    if(configuredCp2077RainV2()) cp2077v2_=std::make_unique<Cp2077RainV2>(configuredCp2077RainV2Package(),engine::env::get("PHLOSION_RAIN_STYLE").value_or("")=="cp2077-v3");
    else if(configuredCp2077Rain()) cp2077_=std::make_unique<Cp2077Rain>(configuredCp2077RainPackage());
    else prepareRainArt(rain_);
    if (const auto layer=engine::env::get("PHLOSION_RAIN_REVIEW_LAYER")) {
        if (*layer=="mist") reviewMask_=4;
        else if (*layer=="impacts") reviewMask_=2;
        else if (*layer=="streaks") reviewMask_=1;
        else if (*layer!="all") throw std::runtime_error("PHLOSION_RAIN_REVIEW_LAYER: expected all, mist, impacts or streaks");
    }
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
    if(cp2077v2_) {
        cp2077v2_->build(visible,camera,vp,[this](glm::vec3 p,glm::vec3 d){return query(p,d);});
        cp2077v2_->draw(renderer,scope,vp,width,height,reviewMask_);return;
    }
    if(cp2077_) {
        cp2077_->build(visible,camera,vp,[this](glm::vec3 p,glm::vec3 d){return query(p,d);});
        cp2077_->draw(renderer,scope,vp,width,height,reviewMask_);return;
    }
    stats_=rain_.build(visible,camera,[this,surfaces,&visible](glm::vec3 p,glm::vec3 d) {
        auto hit=query(p,d);
        if (hit&&surfaces) hit->water=surfaces->impactWater(hit->point,hit->normal,visible);
        return hit;
    },settings.profile.visual,
        settings.motion?&*settings.motion:nullptr,settings.profile.layers?&*settings.profile.layers:nullptr);
    rain_.draw(renderer,scope,vp,width,height,reviewMask_);
}
nlohmann::json OutdoorRain::state() const {
    if(cp2077_||cp2077v2_) {
        auto result=cp2077v2_?cp2077v2_->state():cp2077_->state();const auto* profile=this->profile();
        result["environment_profile"]=profile?profile->id:"legacy";
        result["enabled"]=!engine::env::flagEnabled("PHLOSION_DISABLE_RAIN");
        result["cover_triangles"]=triangles_;result["review_layer_mask"]=reviewMask_;
        return result;
    }
    nlohmann::json contacts=nlohmann::json::array();
    for (const auto& hit : rain_.visibleImpacts()) contacts.push_back({{"id",hit.id},{"age",hit.age},{"water",hit.water},
        {"point",{hit.point.x,hit.point.y,hit.point.z}},{"normal",{hit.normal.x,hit.normal.y,hit.normal.z}}});
    const auto* profile=this->profile();
    return {{"environment_profile",profile?profile->id:"legacy"},
        {"enabled",!engine::env::flagEnabled("PHLOSION_DISABLE_RAIN")},
        {"preset",lastRain_.selected},{"resolved",rainProfileState(lastRain_.profile)},
        {"drops",stats_.drops},{"impacts",stats_.impacts},{"covered",stats_.covered},
        {"solid_impacts",stats_.solidImpacts},{"water_impacts",stats_.waterImpacts},
        {"impact_quads",stats_.impactQuads},{"new_impacts",stats_.newImpacts},
        {"spray_quads",stats_.sprayQuads},{"glow_quads",stats_.glowQuads},{"mist_quads",stats_.mistQuads},
        {"total_contact_quads",stats_.impactQuads+stats_.sprayQuads+stats_.glowQuads},
        {"impact_atlas","cyberpunk-rain-dance-contact-v1"},{"impact_model","drop-contacts/v1"},
        {"mist_texture","cyberpunk-rain-dance-mist-v1"},{"review_layer_mask",reviewMask_},
        {"mist_model","density-slices/v1"},{"contact_geometry","ballistic-crowns/v1"},
        {"mist_slices_per_volume",16},{"spray_slices_per_volume",8},{"mist_wind_fraction",1./64},
        {"contacts",contacts},
        {"band_drops",stats_.bandDrops},{"streak_atlas","cyberpunk-rain-dance-streak-v1"},
        {"queries",stats_.queries},{"cover_triangles",triangles_},
        {"degenerate_triangles",degenerateTriangles_},
        {"max_drops",engine::render::RainVolume::maxDrops},{"max_impacts",engine::render::RainVolume::maxImpacts},
        {"max_impact_quads",engine::render::RainVolume::maxImpactQuads},
        {"max_spray_quads",engine::render::RainVolume::maxSprayQuads},
        {"max_glow_quads",engine::render::RainVolume::maxGlowQuads},
        {"max_mist_quads",engine::render::RainVolume::maxMistQuads},
        {"max_queries",engine::render::RainVolume::maxQueries},
        {"max_contact_quads",engine::render::RainVolume::maxContactQuads}};
}
} // namespace cyberpunk::environment
