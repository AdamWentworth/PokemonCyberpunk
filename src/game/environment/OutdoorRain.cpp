#include "engine/render/WorldFog.h"
#include "game/environment/OutskirtReflections.h"
#include "engine/render/RenderPhaseProfile.h"
#include "game/environment/OutdoorRain.h"
#include "game/environment/SandstormProfile.h"
#include "game/environment/RainArt.h"
#include "game/environment/OutdoorSurfaces.h"
#include "game/environment/OutdoorProfile.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <stdexcept>
#include <thread>

#include "game/battle/presentation/BattlePerformance.h"

namespace cyberpunk::environment {
namespace {
struct RainCoverSource {
    std::uint64_t assetGeneration;
    std::thread::id owner;
    float minAltitude;
    std::vector<int> exclusions;
    std::optional<std::set<std::string>> spreadMaterials;

    bool operator==(const RainCoverSource&) const = default;
};

RainCoverSource rainCoverSource(const engine::render::gltf::scene::GltfSceneAsset& asset,
    std::span<const int> excludedNodes, const OutdoorProfile* profile, const RainHybridExperiment* hybrid) {
    if (profile) validateOutdoorProfileGeometry(*profile,asset.sourceIdentity);
    std::vector<int> coverExclusions(excludedNodes.begin(),excludedNodes.end());
    // Alternate visual LODs are not extra physical surfaces. Keep the base
    // geometry for stable shelter, impact and puddle queries at every distance.
    for(const auto& group:asset.lodGroups)
        for(std::size_t level=1;level<group.nodes.size();++level)
            coverExclusions.push_back(group.nodes[level]);
    if (profile) for (const auto& name:profile->rainCoverExcludedNodes) {
        const auto node=std::find_if(asset.nodes.begin(),asset.nodes.end(),[&](const auto& n){return n.name==name;});
        if (node==asset.nodes.end()) throw std::runtime_error("Rain cover exclusion node missing: "+name);
        coverExclusions.push_back(static_cast<int>(node-asset.nodes.begin()));
    }
    std::sort(coverExclusions.begin(),coverExclusions.end());
    coverExclusions.erase(std::unique(coverExclusions.begin(),coverExclusions.end()),coverExclusions.end());
    return {asset.generation,std::this_thread::get_id(),profile?profile->rainCoverMinAltitude:0,
        std::move(coverExclusions),hybrid?std::optional(hybrid->spreadMaterials):std::nullopt};
}
}

struct OutdoorRainCover {
    explicit OutdoorRainCover(RainCoverSource input) : source(std::move(input)) {}

    RainCoverSource source;
    engine::collision::CollisionWorld world;
    nlohmann::json surfaceRules=nlohmann::json::object();
    std::size_t triangles=0;
    std::size_t degenerateTriangles=0;
};

namespace {
std::shared_ptr<const OutdoorRainCover> buildRainCover(const engine::render::gltf::scene::GltfSceneAsset& asset,
    RainCoverSource source) {
    auto cover=std::make_shared<OutdoorRainCover>(std::move(source));
    const auto& exclusions=cover->source.exclusions;
    const auto& spreadMaterials=cover->source.spreadMaterials;
    const float minAltitude=cover->source.minAltitude;
    std::array<std::vector<glm::vec3>,2> surfaceVertices;
    std::array<std::vector<std::uint32_t>,2> surfaceIndices;
    for (const auto& primitive : asset.primitives) {
        if (primitive.skinIndex>=0 || primitive.nodeIndex<0 ||
            std::binary_search(exclusions.begin(),exclusions.end(),primitive.nodeIndex)) continue;
        // Blended and cutout cards cannot stand in for solid roof geometry.
        if (primitive.materialIndex>=0 && asset.materials.at(primitive.materialIndex).alphaMode!=0) continue;
        const auto material=primitive.materialIndex>=0?asset.materials.at(primitive.materialIndex).name:std::string{};
        const unsigned response=spreadMaterials&&spreadMaterials->contains(material)?1:0;
        auto& vertices=surfaceVertices[response];auto& indices=surfaceIndices[response];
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
                ++cover->degenerateTriangles;continue;
            }
            indices.insert(indices.end(),{a,b,c});
            if(spreadMaterials) {
                auto& record=cover->surfaceRules[material.empty()?"<unnamed>":material];
                if(record.is_null()) record={{"response",response?"spread":"cp2077"},{"triangles",0}};
                record["triangles"]=record["triangles"].get<std::size_t>()+1;
            }
        }
    }
    cover->triangles=(surfaceIndices[0].size()+surfaceIndices[1].size())/3;
    if (!cover->triangles) throw std::runtime_error("Outdoor rain needs solid scene cover geometry");
    for(unsigned response=0;response<2;++response) if(!surfaceIndices[response].empty()) {
        engine::collision::ColliderId id;std::string error;
        engine::collision::StaticColliderDesc desc;desc.userData=response;
        if (!cover->world.addTriangleMesh(desc,surfaceVertices[response],surfaceIndices[response],id,&error))
            throw std::runtime_error("Outdoor rain cover: "+error);
    }
    return cover;
}
}

OutdoorRain::OutdoorRain(const engine::render::gltf::scene::GltfSceneAsset& asset,
    std::span<const int> excludedNodes, const OutdoorProfile* inputProfile, RainStyle style,
    std::shared_ptr<const OutdoorRainCover> existingCover)
    : style_(style), profile_(inputProfile ? std::optional<OutdoorProfile>(*inputProfile) : std::nullopt) {
    if(style==RainStyle::HybridExperiment) hybrid_=RainHybridExperiment::load(
        std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT))/"config/environment/rain_hybrid_experiment.json");
    auto source=rainCoverSource(asset,excludedNodes,profile(),hybrid_?&*hybrid_:nullptr);
    // A shared decoded generation covers sidecar buffers as well as the glTF
    // document. Plain assets without a published generation always build cover.
    if (existingCover && source.assetGeneration && source==existingCover->source &&
        !engine::env::flagEnabled("PHLOSION_FORCE_SEPARATE_RAIN_COVER")) {
        cover_=std::move(existingCover);
    } else {
        cover_=buildRainCover(asset,std::move(source));
    }
    if(style==RainStyle::Cp2077V2 || style==RainStyle::Cp2077V3 || style==RainStyle::Cp2077V4 || hybrid_) {
        const auto package=style==configuredRainStyle()&&!hybrid_ ? configuredCp2077RainV2Package() :
            std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT))/".phlosion/cp2077-rain"/
                (style==RainStyle::Cp2077V4||hybrid_?"v4":style==RainStyle::Cp2077V3?"v3":"v2");
        if ((style==RainStyle::Cp2077V4||hybrid_) && !std::filesystem::is_regular_file(package/"v2.json"))
            throw std::runtime_error("CP2077-v4 rain package is missing. Run tools/Prepare-Cp2077-RainV4.ps1 before selecting this scene.");
        cp2077v2_=std::make_unique<Cp2077RainV2>(package,style!=RainStyle::Cp2077V2,style==RainStyle::Cp2077V4||hybrid_.has_value());
    }
    else if(style==RainStyle::Cp2077) cp2077_=std::make_unique<Cp2077Rain>(configuredCp2077RainPackage());
    else prepareRainArt(rain_);
    if(hybrid_) {
        prepareRainArt(rain_,{},true);waterRain_=std::make_unique<engine::render::RainVolume>();
        prepareRainArt(*waterRain_,{},true);
    }
    if (const auto layer=engine::env::get("PHLOSION_RAIN_REVIEW_LAYER")) {
        if (*layer=="mist") reviewMask_=4;
        else if (*layer=="impacts") reviewMask_=2;
        else if (*layer=="streaks") reviewMask_=1;
        else if (*layer!="all") throw std::runtime_error("PHLOSION_RAIN_REVIEW_LAYER: expected all, mist, impacts or streaks");
    }
}
void OutdoorRain::prepareDust(){
    if(!dust_)dust_=std::make_unique<OutdoorDust>(
        std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT))/".phlosion/sandstorm/v1");
}
std::optional<engine::render::RainHit> OutdoorRain::query(glm::vec3 origin,glm::vec3 displacement) const {
    std::optional<engine::collision::Hit> hit;std::string error;
    if (!cover_->world.rayCast(origin,displacement,hit,{},&error))
        throw std::runtime_error("Outdoor rain query: "+error);
    if (!hit) return {};
    return engine::render::RainHit{hit->point,hit->normal,hit->fraction,0,!hybrid_||hit->collider.userData==1};
}
void OutdoorRain::prepareSceneFog(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope,
    const engine::render::WorldEnvironmentLighting& environment,const engine::render::WorldTemporalView& view,
    std::span<const engine::render::WorldFogParticle> actorParticles,std::span<const engine::render::WorldFogBox> actorFog) {
    sceneFogLighting_={};sceneFogFrame_=~std::uint64_t{0};sceneFogView_=0;sceneFogParticles_=sceneFogBoxes_=0;
    if(!environment.enabled||!environment.volumetricFogDeferred) {
        if(auto* fog=dynamic_cast<engine::render::IWorldPrecipitationLighting*>(&renderer))fog->bindWorldFog(nullptr);
        return;
    }
    engine::render::WorldPrecipitationLightingView update;
    update.owner=scope;update.view=view;update.environment=environment;update.usePreparedSurfaceDepth=true;
    update.quality=settings::graphicsSettings().fog?settings::graphicsSettings().fog-1:0;
    // Outskirt authoring: a shallow moisture layer around each sheltered apron,
    // plus sparse drifting spray. The engine consumes these as density in 3D.
    const float wet=engine::env::flagEnabled("PHLOSION_DISABLE_RAIN")?0.f:std::clamp(environment.rainIntensity,0.f,1.f);
    if(profile_&&wet>.001f) {
        for(const auto& bounds:profile_->shelters) {
            engine::render::WorldFogBox box;
            box.position={(bounds[0]+bounds[2])*.5f,.3f,(bounds[1]+bounds[3])*.5f};
            box.halfRight={(bounds[2]-bounds[0])*.5f+2,0,0};
            box.halfUp={0,.6f,0};box.halfForward={0,0,(bounds[3]-bounds[1])*.5f+2};
            box.density=environment.hazeDensity+.002f*wet*wet;box.albedo={.55f,.55f,.55f};
            box.blendRange=.5f;box.densityFalloff=.5f;box.priority=1;update.medium.boxes.push_back(box);
            for(unsigned i=0;i<4;++i) {
                const float angle=float(i)*1.57079632679f;
                const double phase=environment.animationSeconds*.045+double(i);
                engine::render::WorldFogParticle particle;
                particle.position={box.position[0]+std::cos(angle)*box.halfRight[0]+float(std::sin(phase))*.5f,
                    .35f,box.position[2]+std::sin(angle)*box.halfForward[2]+float(std::cos(phase))*.5f};
                particle.radius=1.8f;particle.density=.002f*wet*wet;particle.falloff=2;particle.albedo={.55f,.55f,.55f};
                update.medium.particles.push_back(particle);
            }
        }
    }
    // Fixture intensity is authored for surface lighting; fog has its own
    // source-supported light gain, shared by scene scattering and falling rain.
    update.medium.localLightScale=.08f;
    update.medium.distantGroundIrradiance=environment.ambientRadiance;
    update.medium.distantGroundScale=.25f;
    if(environment.blowingDustWeight>0)sandstormProfile().fog(update);
    update.medium.particles.insert(update.medium.particles.begin(),actorParticles.begin(),actorParticles.end());
    update.medium.boxes.insert(update.medium.boxes.begin(),actorFog.begin(),actorFog.end());
    sceneFogParticles_=update.medium.particles.size();sceneFogBoxes_=update.medium.boxes.size();
    if(!settings::graphicsSettings().fog) {
        dynamic_cast<engine::render::IWorldPrecipitationLighting&>(renderer).bindWorldFog(&update);
        return;
    }
    const auto fog=engine::render::prepareWorldFog(renderer,update);
    sceneFogLighting_=fog.nearVolume;sceneFogFrame_=view.frame;sceneFogView_=view.identity;

}
void OutdoorRain::draw(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope,
    const engine::render::WorldEnvironmentLighting& environment,glm::vec3 camera,
    const float* vp,int width,int height,const RainPresentation& settings,const OutdoorSurfaces* surfaces,const engine::render::WorldTemporalView* view,std::shared_ptr<const engine::render::WeatherParticleFrame> weatherParticles) {
    lastRain_=settings;
    if(weatherParticles)prepareDust();
    if(dust_)dust_->build(environment,weatherParticles,camera,vp,settings::graphicsSettings().particleLighting,[this](auto p,auto d){return query(p,d);});
    const auto dustOnly=[&]{
        if(!dust_||!dust_->visible())return;
        auto* lighting=dynamic_cast<engine::render::IWorldParticleLighting*>(&renderer);
        if(!lighting||!view)throw std::runtime_error("Storm lighting requires an owned view");
        std::vector<engine::render::WorldParticleQuad> q;dust_->appendLighting(q);
        const auto result=lighting->updateWorldParticleLighting({scope,*view,environment,settings::graphicsSettings().particleLighting,q});
        dust_->useLighting(result.texture,result.coordinates);dust_->draw(renderer,scope,vp,width,height);
    };

    auto visible=environment;
    if (engine::env::flagEnabled("PHLOSION_DISABLE_RAIN")) visible.rainIntensity=0;
    const auto waterQuery=surfaces ? surfaces->impactWaterQuery(visible) :
        RainSurfaceImpacts::WaterQuery([](glm::vec3,glm::vec3){return 0.f;});
    const auto contactQuery=[this,&waterQuery](glm::vec3 p,glm::vec3 d) {
        auto hit=query(p,d);
        if(hit) hit->water=waterQuery(hit->point,hit->normal);
        if(hit&&hybrid_) hit->spawnImpact=RainHybridExperiment::spreadAt(hit->spawnImpact,hit->water);
        return hit;
    };
    if(cp2077v2_) {
        engine::render::RainCoverQuery smallSplashes;
        if(hybrid_) smallSplashes=[&](glm::vec3 p,glm::vec3 d) {
            auto hit=contactQuery(p,d);
            if(hit&&hit->spawnImpact) hit.reset();
            return hit;
        };
        if(rasterRainMaps()&&visible.rainIntensity>.001f){
            auto* lighting=dynamic_cast<engine::render::IWorldPrecipitationLighting*>(&renderer);
            if(!lighting||!view||!view->cameraValid)throw std::runtime_error("Falling rain requires an owned lighting view");
            if(sceneFogFrame_==view->frame&&sceneFogView_==view->identity&&!sceneFogLighting_.texture.empty())
                cp2077v2_->useLighting(sceneFogLighting_);
            else {
                engine::render::WorldPrecipitationLightingView update;
                update.owner=scope;update.view=*view;update.environment=visible;
                update.quality=settings::graphicsSettings().particleLighting;
                cp2077v2_->useLighting(lighting->updateWorldPrecipitationLighting(update));
            }
        }
        auto source=visible;
        // At t=1/(1.4*speed), the recovered phase loses its per-card hash term.
        // Offset presentation only, leaving gameplay/wetness/audio clocks intact.
        if(hybrid_) source.precipitationSeconds+=hybrid_->phaseSeconds;
        { engine::render::RenderCpuPhaseScope phase(renderer,"rain-source-prepare");
          cp2077v2_->build(source,camera,vp,[this](glm::vec3 p,glm::vec3 d){return query(p,d);},smallSplashes,
            settings.motion?settings.motion->generation:0); }
        if(!hybrid_) {
            if(!cp2077v2_->splashVertices().empty()||(dust_&&dust_->visible())) {
                if(!view)throw std::runtime_error("Splash lighting needs its owned view");
                auto* lighting=dynamic_cast<engine::render::IWorldParticleLighting*>(&renderer);
                if(!lighting)throw std::runtime_error("Splash lighting backend unavailable");
                std::vector<engine::render::WorldParticleQuad> quads;
                engine::render::appendParticleLightingQuads(quads,cp2077v2_->splashVertices(),true);
                const auto sourceCount=quads.size();if(dust_)dust_->appendLighting(quads);
                const auto result=lighting->updateWorldParticleLighting({scope,*view,visible,settings::graphicsSettings().particleLighting,quads});
                cp2077v2_->useSplashLighting(result.texture,std::span(result.coordinates).first(sourceCount));
                if(dust_)dust_->useLighting(result.texture,std::span(result.coordinates).subspan(sourceCount));
            }
            cp2077v2_->draw(renderer,scope,vp,width,height,reviewMask_);if(dust_)dust_->draw(renderer,scope,vp,width,height);return;
        }
    }
    if(cp2077_) {
        cp2077_->build(visible,camera,vp,[this](glm::vec3 p,glm::vec3 d){return query(p,d);});
        cp2077_->draw(renderer,scope,vp,width,height,reviewMask_);dustOnly();return;
    }
    if(hybrid_) {
        { engine::render::RenderCpuPhaseScope phase(renderer,"rain-surface-prepare");
          battle::presentation::BattlePerformance trace("rain-surface-placement",view?int(view->frame):-1);
        surfaceFrame_=surfaceImpacts_.build(visible,camera,settings.motion?settings.motion->generation:0,
            [this](glm::vec3 p,glm::vec3 d){return query(p,d);},
            surfaces?surfaces->rainTargets():std::span<const RainImpactRegion>{},
            waterQuery,*hybrid_); }
        stats_=rain_.buildImpacts(visible,camera,surfaceFrame_.solid,hybrid_->visual(settings.profile.visual,visible.rainIntensity));
        waterStats_=waterRain_->buildImpacts(visible,camera,surfaceFrame_.water,
            hybrid_->waterVisual(settings.profile.visual,visible.rainIntensity),hybrid_->lifetime);
        std::vector<engine::render::WorldParticleQuad> quads;
        engine::render::appendParticleLightingQuads(quads,cp2077v2_->splashVertices(),true);
        const auto sourceCount=quads.size();
        engine::render::appendParticleLightingQuads(quads,rain_.impactVertices(),false);
        const auto solidEnd=quads.size();
        engine::render::appendParticleLightingQuads(quads,waterRain_->impactVertices(),false);
        const auto waterEnd=quads.size();if(dust_)dust_->appendLighting(quads);
        if(!quads.empty()) {
            auto* lighting=dynamic_cast<engine::render::IWorldParticleLighting*>(&renderer);
            if(!lighting||!view)throw std::runtime_error("Hybrid impact lighting requires the owned particle-light view");
            { engine::render::RenderCpuPhaseScope phase(renderer,"rain-light-prepare");
              impactLighting_=lighting->updateWorldParticleLighting({scope,*view,visible,settings::graphicsSettings().particleLighting,quads}); }
            const std::span coordinates(impactLighting_.coordinates);
            cp2077v2_->useSplashLighting(impactLighting_.texture,coordinates.first(sourceCount));
            rain_.useImpactLighting(impactLighting_.texture,coordinates.subspan(sourceCount,solidEnd-sourceCount));
            waterRain_->useImpactLighting(impactLighting_.texture,coordinates.subspan(solidEnd,waterEnd-solidEnd));
            if(dust_)dust_->useLighting(impactLighting_.texture,coordinates.subspan(waterEnd));
        } else impactLighting_={};
        cp2077v2_->draw(renderer,scope,vp,width,height,reviewMask_);
        { engine::render::RenderPhaseScope phase(renderer,"rain-solid-impacts");
          rain_.draw(renderer,scope,vp,width,height,reviewMask_&2); }
        { engine::render::RenderPhaseScope phase(renderer,"rain-water-impacts");
          waterRain_->draw(renderer,scope,vp,width,height,reviewMask_&2); }
        if(dust_)dust_->draw(renderer,scope,vp,width,height);
        return;
    }
    stats_=rain_.build(visible,camera,contactQuery,settings.profile.visual,
        settings.motion?&*settings.motion:nullptr,settings.profile.layers?&*settings.profile.layers:nullptr);
    rain_.draw(renderer,scope,vp,width,height,hybrid_?(reviewMask_&2):reviewMask_);
    dustOnly();
}
engine::render::WorldEnvironmentLighting OutdoorRain::presentationEnvironment(engine::render::WorldEnvironmentLighting e,bool mistEnabled) const {
    if(!mistEnabled) {
        e.hazeDensity=e.hazeMaxOpacity=e.localHazeAlbedo=0;
        e.distantHazeDensity=e.distantHazeMaxOpacity=0;
        e.localHazeDeferred=e.volumetricFogDeferred=false;
        return e;
    }
    if(hybrid_ && e.enabled && !engine::env::flagEnabled("PHLOSION_DISABLE_RAIN") &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_HYBRID_DISTANT_HAZE")) {
        e.distantHazeStart=hybrid_->hazeStart;
        const float intensity=std::clamp(e.rainIntensity,0.f,1.f);
        // Keep light rain clear while concentrating the extra atmosphere toward heavy rain.
        e.distantHazeDensity=hybrid_->hazeDensity*intensity*intensity*intensity;
        e.distantHazeMaxOpacity=hybrid_->hazeMaxOpacity;
    }
    return e;
}
nlohmann::json OutdoorRain::state() const {
    if(cp2077_||cp2077v2_) {
        auto result=cp2077v2_?cp2077v2_->state():cp2077_->state();const auto* profile=this->profile();
        result["sandstorm_dust"]=dust_?dust_->state():nlohmann::json{{"particles",0},{"quads",0}};
        result["scene_fog"]={{"prepared",!sceneFogLighting_.texture.empty()},{"frame",sceneFogFrame_},{"view",sceneFogView_},
            {"boxes",sceneFogBoxes_},{"particles",sceneFogParticles_},{"near_and_distant",true},{"legacy_local_haze",false}};
        result["environment_profile"]=profile?profile->id:"legacy";
        result["enabled"]=!engine::env::flagEnabled("PHLOSION_DISABLE_RAIN");
        result["cover_triangles"]=cover_->triangles;result["review_layer_mask"]=reviewMask_;
        if(hybrid_) {
            result["style"]="hybrid-experiment";
            result["falling_rain"]="cp2077-v4";
            result["presentation_phase_seconds"]=hybrid_->phaseSeconds;
            result["cp2077_impacts"]=result["impacts"];
            result["impacts"]=result["impacts"].get<std::size_t>()+stats_.impacts+waterStats_.impacts;
            result["impact_quads"]=result["impact_quads"].get<std::size_t>()+stats_.impactQuads+waterStats_.impactQuads;
            result["total_contact_quads"]=result["impact_quads"];
            result["solid_impacts"]=stats_.solidImpacts;result["water_impacts"]=waterStats_.waterImpacts;
            result["spray_quads"]=stats_.sprayQuads;result["glow_quads"]=stats_.glowQuads;result["mist_quads"]=stats_.mistQuads;
            result["r7_streaks_drawn"]=false;
            result["surface_rules"]=cover_->surfaceRules;
            result["impact_atlas"]="cyberpunk-hybrid-contact-v1";
            result["impact_model"]="sampled-surface-contacts/v3";
            result["impact_lighting"]={{"prepared",!impactLighting_.texture.empty()},{"tiles",impactLighting_.tiles},{"texels",impactLighting_.texels},{"joined_batches",3},{"shared_opaque_depth",impactLighting_.sharedDepth},{"particle_light_filter",true}};
            result["water_placement"]="actual wet mask across world cells";
            result["secondary_queries"]=surfaceFrame_.queries;result["secondary_water_queries"]=surfaceFrame_.waterQueries;
            result["contact_cache_entries"]=surfaceFrame_.cached;
            result["secondary_drops_simulated"]=stats_.drops+waterStats_.drops;
            result["solid_rate_per_m2_second"]=hybrid_->solidRate;
            result["water_rate_per_m2_second"]=hybrid_->waterRate;
            result["water_lifetime"]=hybrid_->waterLifetime;
            result["distant_haze"]={{"start_metres",hybrid_->hazeStart},{"density_at_heavy",hybrid_->hazeDensity},
                {"max_opacity",hybrid_->hazeMaxOpacity},{"intensity_curve","cubic"}};
            result["contacts"]=nlohmann::json::array();
            for(const auto& hit:rain_.visibleImpacts()) result["contacts"].push_back({{"id",hit.id},{"age",hit.age},{"water",hit.water},
                {"point",{hit.point.x,hit.point.y,hit.point.z}},{"normal",{hit.normal.x,hit.normal.y,hit.normal.z}}});
            for(const auto& hit:waterRain_->visibleImpacts()) result["contacts"].push_back({{"id",hit.id},{"age",hit.age},{"water",hit.water},
                {"point",{hit.point.x,hit.point.y,hit.point.z}},{"normal",{hit.normal.x,hit.normal.y,hit.normal.z}}});
        }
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
        {"queries",stats_.queries},{"cover_triangles",cover_->triangles},
        {"degenerate_triangles",cover_->degenerateTriangles},
        {"max_drops",engine::render::RainVolume::maxDrops},{"max_impacts",engine::render::RainVolume::maxImpacts},
        {"max_impact_quads",engine::render::RainVolume::maxImpactQuads},
        {"max_spray_quads",engine::render::RainVolume::maxSprayQuads},
        {"max_glow_quads",engine::render::RainVolume::maxGlowQuads},
        {"max_mist_quads",engine::render::RainVolume::maxMistQuads},
        {"max_queries",engine::render::RainVolume::maxQueries},
        {"max_contact_quads",engine::render::RainVolume::maxContactQuads}};
}
} // namespace cyberpunk::environment
