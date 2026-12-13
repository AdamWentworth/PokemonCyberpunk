#include "engine/render/IWorldPrecipitationLighting.h"
#include "game/environment/SandstormProfile.h"
#include "game/environment/OutskirtLighting.h"
#include "game/field/StationLayout.h"
#include <glm/gtc/matrix_transform.hpp>
#include "game/settings/GraphicsSettings.h"
#include "game/environment/OutdoorProfile.h"
#include "engine/core/Environment.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include "engine/render/IRenderBackend.h"
#include "engine/render/IWorldBloom.h"
#include "engine/render/IWorldSceneRadiance.h"
#include "engine/render/IWorldSurfaceBuffer.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace cyberpunk::environment {
void resolveOutskirtHeatHaze(IRenderBackend& renderer) {
    const auto* radiance=dynamic_cast<engine::render::IWorldSceneRadiance*>(&renderer);
    if(!radiance||radiance->worldDisplaySettings().heatHaze.strength==0)return;
    auto* surface=dynamic_cast<engine::render::IWorldSurfaceBuffer*>(&renderer);
    if(!surface||!surface->resolveWorldHeatHaze())throw std::runtime_error("Heat haze needs primary surface depth");
}
void configureOutskirtPost(IRenderBackend& renderer,const OutdoorProfile* profile,
    const engine::render::WorldEnvironmentLighting& environment) {
    const bool enabled=engine::render::packWorldEnvironment(environment)[0][3]>0;
    if(!settings::graphicsSettings().fog||!environment.volumetricFogDeferred)
        if(auto* fog=dynamic_cast<engine::render::IWorldPrecipitationLighting*>(&renderer))fog->bindWorldFog(nullptr);
    auto* radiance=dynamic_cast<engine::render::IWorldSceneRadiance*>(&renderer);
    if (!radiance) throw std::runtime_error("Scene radiance renderer required");
    engine::render::WorldDisplaySettings display;
    // This scene uses normalized radiance. Keep its authored night exposure as
    // the upper adaptation limit; looking into bright sources can still stop down.
    display.minEV=.75f;display.maxEV=8.f;
    if(environment.blowingDustWeight>0){
        sandstormProfile().display(display,environment.timeOfDayHours,environment.blowingDustWeight);
        display.heatHaze.seconds=static_cast<float>(environment.animationSeconds);
        radiance->setWorldHeatHazeNoise(sandstormProfile().heatNoise());
    }
    radiance->setWorldDisplaySettings(display);
    radiance->setWorldSceneRadianceExposure(enabled&&!engine::env::flagEnabled("PHLOSION_DISABLE_SCENE_RADIANCE")
        ? environment.exposure : 0.f);
    if(auto* bloom=dynamic_cast<engine::render::IWorldBloom*>(&renderer))
        bloom->setWorldBloomStrength(profile&&enabled&&settings::graphicsSettings().bloom&&!engine::env::flagEnabled("PHLOSION_DISABLE_BLOOM")?1.f:0.f);
}
namespace {
float daylightGain(const engine::render::WorldEnvironmentLighting& atmosphere,float dayGain) {
    const auto packet=engine::render::packWorldEnvironment(atmosphere);
    if (packet[0][3]==0) return 0;
    float daylight=std::clamp((packet[0][1]+.12f)/.24f,0.f,1.f);
    daylight=daylight*daylight*(3.f-2.f*daylight);
    return 1.f-daylight*(1.f-dayGain);
}
}
float outskirtFixtureGain(const OutdoorProfile& profile,const OutdoorFixture& fixture,
    const engine::render::WorldEnvironmentLighting& atmosphere,bool enabled) {
    if (!enabled||!atmosphere.enabled) return 0;
    float condition=1;
    switch (fixture.condition) {
    case FixtureCondition::Healthy: break;
    case FixtureCondition::Dead: return 0;
    case FixtureCondition::Dim: condition=.35f; break;
    case FixtureCondition::Flicker: {
        // Period divides the environment's 8192s clock wrap. Brief voltage dips
        // leave long steady intervals and never restart at battle/focus changes.
        std::uint32_t seed=2166136261u;
        for (unsigned char c:fixture.id) seed=(seed^c)*16777619u;
        const double time=std::fmod(std::max(0.,atmosphere.precipitationSeconds)+seed%31,128.);
        auto dip=[&](double center,double width) {
            const float x=std::clamp(static_cast<float>(1-std::abs(time-center)/width),0.f,1.f);
            return x*x*(3-2*x);
        };
        condition=.8f-.68f*std::max({dip(37,.12),dip(37.35,.07),dip(93,.18)});
        break;
    }
    }
    return condition*daylightGain(atmosphere,profile.daylightLightGain);
}
void OutskirtFixtureBinding::bind(const engine::render::gltf::scene::GltfSceneAsset& asset,
    const OutdoorProfile* profile) {
    profile_=nullptr;probeChannels_.assign(asset.materials.size(),-1.f);probeFactors_.clear();
    for(const auto& m:asset.materials)probeFactors_.push_back(m.emissiveFactor);
    materials_.clear(); factors_.clear(); reflectionFactors_.clear(); gains_.clear();
    if (!profile||profile->fixtures.empty()) return;
    validateOutdoorProfileGeometry(*profile,asset.sourceIdentity);
    std::vector<std::size_t> bindings;
    for (const auto& fixture:profile->fixtures) {
        const auto material=std::find_if(asset.materials.begin(),asset.materials.end(),
            [&](const auto& m){return m.name==fixture.material;});
        const auto node=std::find_if(asset.nodes.begin(),asset.nodes.end(),
            [&](const auto& n){return n.name==fixture.node;});
        if (material==asset.materials.end()||node==asset.nodes.end())
            throw std::runtime_error("Outdoor fixture target missing: "+fixture.id);
        const auto index=static_cast<std::size_t>(material-asset.materials.begin());
        const auto nodeIndex=static_cast<int>(node-asset.nodes.begin());
        if (std::none_of(asset.primitives.begin(),asset.primitives.end(),[&](const auto& p) {
            return p.nodeIndex==nodeIndex&&p.materialIndex==static_cast<int>(index); }))
            throw std::runtime_error("Outdoor fixture material is not on its node: "+fixture.id);
        bindings.push_back(index);
    }
    for (const auto& material:asset.materials) factors_.push_back(material.emissiveFactor);
    materials_=std::move(bindings); gains_.resize(materials_.size()); profile_=profile;
    if(materials_.size()>32)throw std::runtime_error("Probe emitter channel capacity exceeded");
    for(std::size_t i=0;i<materials_.size();++i) {
        const auto& f=profile_->fixtures[i];probeChannels_[materials_[i]]=float(i);
        for(unsigned c=0;c<3;++c)probeFactors_[materials_[i]][c]=f.rectangle?0.f:f.color[c]*f.emission;
    }
}
std::span<const std::array<float,3>> OutskirtFixtureBinding::update(
    const engine::render::WorldEnvironmentLighting& atmosphere,bool enabled,bool reflectionCapture) {
    if (!profile_) return {};
    for (std::size_t i=0;i<materials_.size();++i) {
        const auto& fixture=profile_->fixtures[i];
        gains_[i]=outskirtFixtureGain(*profile_,fixture,atmosphere,enabled);
        for (std::size_t c=0;c<3;++c)
            factors_[materials_[i]][c]=fixture.color[c]*fixture.emission*gains_[i];
    }
    if (!reflectionCapture) return factors_;
    reflectionFactors_=factors_;
    // The direct area-light BRDF already reflects these luminous rectangles.
    // Keep signs/screens and other emission in the live scene reflection.
    for (std::size_t i=0;i<materials_.size();++i)
        if (profile_->fixtures[i].rectangle) reflectionFactors_[materials_[i]]={};
    return reflectionFactors_;
}
nlohmann::json OutskirtFixtureBinding::state() const {
    auto result=nlohmann::json::array();
    if (profile_) for (std::size_t i=0;i<materials_.size();++i)
        result.push_back({{"id",profile_->fixtures[i].id},{"gain",gains_[i]},
            {"emission",factors_[materials_[i]]},{"group",profile_->fixtures[i].group}});
    return result;
}
bool outskirtFixturePreviewEnabled(const OutdoorProfile* profile) {
    return (profile||engine::env::flagEnabled("PHLOSION_ENABLE_NIGHT_LIGHTS")) &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_NIGHT_LIGHTS");
}
std::vector<int> outskirtAtmosphereBackdropNodes(
    const engine::render::gltf::scene::GltfSceneAsset& asset) {
    std::vector<int> result;
    for (std::size_t node = 0; node < asset.nodes.size(); ++node) {
        const auto& name = asset.nodes[node].name;
        for (int part = 1; part <= 32; ++part) {
            const auto suffix = (part < 10 ? "0" : "") + std::to_string(part);
            // Exact recovered identities: outdoor 01..04 are sky shells and
            // 05..32 are painted ridges; battle 01..02 / 03..30 respectively.
            // The 00 ground plane and nearby arena/building meshes stay drawn.
            if (name == "S1_out_mesh_" + suffix ||
                (part <= 30 && name == "S1_out_bf_mesh_" + suffix + ".001")) {
                result.push_back(static_cast<int>(node));
                break;
            }
        }
    }
    return result;
}
engine::render::WorldEnvironmentLighting outskirtLighting(
    const engine::render::WorldEnvironmentLighting& atmosphere, bool fixturesEnabled, const OutdoorProfile* profile) {
    auto result = atmosphere;
    result.pointLights = {};
    result.rectLights = {};
    result.localHazeAlbedo = profile && !engine::env::flagEnabled("PHLOSION_DISABLE_LOCAL_HAZE") &&
        !engine::env::flagEnabled("PHLOSION_DISABLE_SCENE_RADIANCE") ? .55f : 0.f;
    result.localHazeAnisotropy = .25f;
    result.localHazeAlbedo = std::lerp(result.localHazeAlbedo,1.f,atmosphere.blowingDustWeight);
    result.localHazeDeferred = true;
    // Scene fog can be disabled independently of the light volume sampled by rain.
    // Keep analytic fog deferred so Off does not silently fall back to inline haze.
    result.volumetricFogDeferred = result.localHazeAlbedo>0;
    result.localShadowMapResolution=std::array<unsigned,4>{0,512,512,1024}.at(settings::graphicsSettings().localShadows);
    const auto packet = engine::render::packWorldEnvironment(atmosphere);
    if (!fixturesEnabled || packet[0][3] == 0) return result;
    const float gain = daylightGain(atmosphere,profile?profile->daylightLightGain:0.f);
    // Warm train/platform pools and a restrained cyan utility accent. World
    // positions are shared by the field and the Outskirt battle environment.
    result.pointLights[0] = {{-1.f, 3.8f, -1.8f}, 11.f, {22.f, 11.f, 4.f}};
    result.pointLights[1] = {{-8.f, 4.2f, 2.5f}, 10.f, {16.f, 8.f, 3.f}};
    result.pointLights[2] = {{6.5f, 3.3f, -4.f}, 9.f, {2.f, 10.f, 15.f}};
    if (profile) result.pointLights=profile->lights;
    std::array<float,4> groupGains{gain,gain,gain,gain};
    if (profile&&!profile->fixtures.empty()) {
        std::array<float,4> weights{},values{};
        std::size_t rectangle=0;
        for (const auto& fixture:profile->fixtures) {
            if (fixture.rectangle) {
                auto light=*fixture.rectangle;
                std::uint64_t owner=14695981039346656037ull;
                for(unsigned char c:fixture.id){owner^=c;owner*=1099511628211ull;}
                light.identity=(owner&0x7fffffffffffffffull)|1ull;
                light.response=engine::env::flagEnabled("PHLOSION_USE_LTC_RECT_LIGHTS")
                    ? engine::render::WorldRectLightResponse::Ltc : (light.response==engine::render::WorldRectLightResponse::FiniteSource
                        ?light.response:engine::render::WorldRectLightResponse::FiniteLine);
                light.shadowFilter=engine::env::flagEnabled("PHLOSION_USE_PCF_LOCAL_SHADOWS")
                    ? engine::render::WorldLocalShadowFilter::Pcf : engine::render::WorldLocalShadowFilter::DistanceMoments;
                const float fixtureGain=outskirtFixtureGain(*profile,fixture,atmosphere,true);
                for (auto& channel:light.radiance) channel*=fixtureGain;
                result.rectLights.at(rectangle++)=light;
                continue;
            }
            values[fixture.group]+=outskirtFixtureGain(*profile,fixture,atmosphere,true)*fixture.weight;
            weights[fixture.group]+=fixture.weight;
        }
        for (std::size_t i=0;i<4;++i) if (weights[i]>0) groupGains[i]=values[i]/weights[i];
    }
    for (std::size_t i=0;i<result.pointLights.size();++i)
        for (auto& channel : result.pointLights[i].intensity) channel *= groupGains[i];
    return result;
}
namespace {
using engine::render::WorldRectLight;
using engine::render::WorldRectLightResponse;

enum class Fixture { Ceiling, Cabinet, Rack, Rail, Other };
Fixture fixture(std::string_view id) {
    if(id.starts_with("actor/stand-display-freezer-")) return Fixture::Cabinet;
    if(id.starts_with("actor/stand-backbar-")) return Fixture::Rack;
    if(id.starts_with("actor/stand-counter-rail-")) return Fixture::Rail;
    if(id.starts_with("actor/stand-aisle-light-") || id=="actor/stand-entrance-aisle-light" ||
       id=="actor/stand-freezer-aisle-light" || id=="actor/stand-stockroom-utility-light") return Fixture::Ceiling;
    return Fixture::Other;
}

// The source uses the physical face for its aim and area. Apply this once,
// after fitting the complete run, so gaps and dimmed segments conserve flux.
void tube(WorldRectLight& light,Fixture kind) {
    using namespace engine::render;
    const auto u=glm::make_vec3(light.halfU.data()),v=glm::make_vec3(light.halfV.data());
    const float width=2*glm::length(u),height=2*glm::length(v);
    const auto axis=glm::normalize(width>=height?u:v);
    light.response=WorldRectLightResponse::FiniteSource;
    auto& source=light.source;
    source.axis={axis.x,axis.y,axis.z};
    source.length=std::abs(width-height);
    source.radius=.5f*std::min(width,height);
    source.intensityScale=width*height;
    source.cone=true;
    if(kind==Fixture::Ceiling) {
        source.innerAngle=74;
        source.outerAngle=155;
        source.softness=1.35f;
        source.attenuationCap=1.6f;
        light.shadowFilter=WorldLocalShadowFilter::DistanceMoments;
        light.shadow.softness=WorldShadowSoftness::Soft;
        return;
    }
    // Keep close accents out of probes, fog and shadow maps spanning
    // partitions. Only the cabinet lights also reach clear surfaces.
    light.participation=WorldLightDiffuse|WorldLightSpecular|WorldLightSurfaces;
    light.affectsDiffuseProbes=false;
    if(kind==Fixture::Cabinet) {
        source.innerAngle=30;
        source.outerAngle=172;
        light.participation|=WorldLightTransparent;
        source.roughnessBias=1.27f;
        source.attenuationCap=2.25f;
    } else if(kind==Fixture::Rack) {
        source.innerAngle=70;
        source.outerAngle=142;
        source.roughnessBias=1.15f;
        source.attenuationCap=102;
    } else {
        source.innerAngle=68;
        source.outerAngle=175;
        source.roughnessBias=1.5f;
        source.attenuationCap=8;
    }
}

// Adjacent strips share one source. Integrate radiance over
// the emitting area, including the non-emitting gaps between doors.
bool extendStrip(WorldRectLight& row,const WorldRectLight& next,float maxGap) {
    if(row.response!=next.response || row.participation!=next.participation || row.range!=next.range ||
       row.halfV!=next.halfV) return false;
    const auto u=glm::make_vec3(row.halfU.data()),v=glm::make_vec3(next.halfU.data());
    const float a=glm::length(u),b=glm::length(v);
    const auto axis=u/a;
    if(glm::distance(axis,v/b)>.001f) return false;
    const auto delta=glm::make_vec3(next.position.data())-glm::make_vec3(row.position.data());
    const float offset=glm::dot(axis,delta);
    const float gap=std::abs(offset)-a-b;
    if(glm::length(delta-axis*offset)>.005f || gap<-.01f || gap>maxGap) return false;
    const float half=(std::abs(offset)+a+b)*.5f;
    for(int i=0;i<3;++i) {
        row.position[i]+=axis[i]*std::copysign(half-a,offset);
        row.halfU[i]=axis[i]*half;
        row.radiance[i]=(row.radiance[i]*a+next.radiance[i]*b)/half;
    }
    return true;
}

// Two co-aimed shelves share a key at their area-weighted center. The
// individual lenses still track their own controls. A tilted or displaced
// shelf stays independent and follows the usual overflow policy.
bool pairShelves(WorldRectLight& row,const WorldRectLight& next) {
    const auto delta=glm::make_vec3(next.position.data())-glm::make_vec3(row.position.data());
    if(row.range!=next.range || std::abs(delta.y)<.4f || std::abs(delta.y)>.55f ||
       glm::length(glm::vec2(delta.x,delta.z))>.005f) return false;
    const auto u=glm::make_vec3(row.halfU.data()),v=glm::make_vec3(row.halfV.data());
    const auto x=glm::make_vec3(next.halfU.data()),y=glm::make_vec3(next.halfV.data());
    if(glm::distance(glm::normalize(u),glm::normalize(x))>.001f ||
       glm::distance(glm::normalize(v),glm::normalize(y))>.001f) return false;
    const float h=glm::length(v),k=glm::length(y);
    const float a=glm::length(u)*h,b=glm::length(x)*k;
    for(unsigned i=0;i<3;++i) {
        row.position[i]+=delta[i]*b/(a+b);
        row.halfU[i]=(u[i]*h+x[i]*k)/(h+k);
        row.halfV[i]+=y[i];
        row.radiance[i]=(row.radiance[i]*a+next.radiance[i]*b)/(a+b);
    }
    return true;
}
}
std::optional<glm::vec3> standLampEmission(const field::StationActor& actor) {
    if(!actor.insideStand || actor.attachedTo.empty()) return std::nullopt;
    if(const auto* area=std::get_if<field::StationAreaLight>(&actor.settings)) {
        const auto kind=fixture(actor.id);
        float gain=.064f;
        switch(kind) {
        case Fixture::Cabinet: gain=.125f; break;
        case Fixture::Rack: gain=.065f; break;
        case Fixture::Rail: gain=.083f; break;
        default: break;
        }
        return area->color*(actor.enabled?area->intensity*gain:0.f);
    }
    const auto* c=std::get_if<engine::scene::ActorComponents>(&actor.settings);
    if(!c || !c->pointLight || !c->pointLight->cone) return std::nullopt;
    const float gain=actor.id=="actor/stand-freezer-corner-light"?.65f:.58f;
    return c->pointLight->color*(actor.enabled?c->pointLight->intensity*gain:0.f);
}
namespace {
void collectStationLights(engine::render::WorldEnvironmentLighting& world,std::span<const field::StationActor> actors,
    std::optional<glm::vec3> roomFocus,bool storefront,bool doorway=false) {
    const auto array=[](glm::vec3 value){return std::array{value.x,value.y,value.z};};
    auto pointSlot=world.pointLights.end();
    const auto findIdentity=[&](std::string_view id) {
        std::uint64_t identity=14695981039346656037ull;
        for(unsigned char c:id){identity^=c;identity*=1099511628211ull;}
        constexpr auto authoredMask=0x7fffffffffffffffull;
        identity=(identity&authoredMask)|1ull;
        const auto sameIdentity=[&](const auto& light){return light.identity==identity;};
        while(std::ranges::any_of(world.rectLights,sameIdentity)||std::ranges::any_of(world.pointLights,sameIdentity))
            identity=((identity+2)&authoredMask)|1ull;
        return identity;
    };
    std::vector<WorldRectLight> room, cabinets, rack, rails;
    if(roomFocus) {
        world.rectLights={};
        world.pointLights={};
        room.reserve(world.rectLights.size());
    }
    for(const auto& actor:actors) {
        if(actor.insideStand!=roomFocus.has_value()) continue;
        const auto* settings=std::get_if<field::StationAreaLight>(&actor.settings);
        const auto kind=roomFocus && settings?fixture(actor.id):Fixture::Other;
        // Through an open door the stockroom and two entrance lamps
        // are visible before the camera clears the jamb.
        if(doorway && (kind==Fixture::Rail || actor.id.starts_with("actor/stand-bar-pendant-light-"))) continue;
        auto* strip=kind==Fixture::Cabinet?&cabinets:kind==Fixture::Rack?&rack:kind==Fixture::Rail?&rails:nullptr;
        // A switched-off segment still defines the length and gaps of its row.
        if(!actor.enabled && !strip) continue;
        const auto* components=std::get_if<engine::scene::ActorComponents>(&actor.settings);
        if(components&&components->pointLight&&components->pointLight->intensity>0) {
            const auto& light=*components->pointLight;
            engine::render::WorldPointLight slot{.position=array(actor.position),.radius=light.range,
                .intensity=array(light.color*light.intensity),.identity=findIdentity(actor.id)};
            if(light.cone) {
                const auto& cone=*light.cone;
                slot.source.axis=array(field::stationCameraForward({cone.yaw,cone.pitch}));
                slot.source.cone=true;
                slot.source.innerAngle=cone.innerAngle;
                slot.source.outerAngle=cone.outerAngle;
                if(roomFocus && actor.id.starts_with("actor/stand-")) {
                    slot.source.attenuationCap=1.8f;
                    slot.source.softness=1.65f;
                    slot.shadow.softness=engine::render::WorldShadowSoftness::Soft;
                    if(actor.id=="actor/stand-freezer-corner-light") {
                        // The caged lamp sits inside its own metal shade.
                        slot.participation&=~engine::render::WorldLightShadows;
                        slot.source.attenuationCap=2.25f;
                    }
                }
            }
            if(pointSlot!=world.pointLights.begin()) *--pointSlot=slot;
            else if(roomFocus && !storefront) {
                // FiniteSource also supports spot cones. Its luminous face
                // supplies the direction, so keep a valid orthonormal frame.
                const auto dir=glm::make_vec3(slot.source.axis.data());
                const auto up=std::abs(dir.y)<.99f?glm::vec3(0,1,0):glm::vec3(0,0,1);
                const auto u=glm::normalize(glm::cross(up,dir));
                room.push_back({.position=slot.position,.range=slot.radius,
                    .halfU=array(u*.02f),.halfV=array(glm::cross(dir,u)*.02f),.radiance=slot.intensity,
                    .response=WorldRectLightResponse::FiniteSource,.participation=slot.participation,
                    .identity=slot.identity,.source=slot.source,.shadow=slot.shadow});
            }
        }
        if(components&&components->directionalLight) {
            const auto& sun=*components->directionalLight;
            world.sunDirection=array(field::stationCameraForward({sun.yaw,sun.elevation}));
            world.sunRadiance=array(sun.color*sun.intensity);
        }
        if(components&&components->skyLight) {
            const auto& sky=*components->skyLight;
            world.ambientRadiance=array(sky.color*sky.intensity);
        }
        if(!settings||(!strip && settings->intensity==0)) continue;
        WorldRectLight light;
        const auto angles=glm::radians(settings->rotation);
        auto transform=glm::rotate(glm::mat4(1),angles.y,glm::vec3(0,1,0));
        transform=glm::rotate(transform,angles.x,glm::vec3(1,0,0));
        const glm::mat3 rotation(glm::rotate(transform,angles.z,glm::vec3(0,0,1)));
        light.position=array(actor.position);
        light.range=settings->range;
        light.halfU=array(rotation*glm::vec3(settings->width*.5f,0,0));
        light.halfV=array(rotation*glm::vec3(0,settings->height*.5f,0));
        if(actor.enabled) light.radiance=array(settings->color*settings->intensity);
        light.identity=findIdentity(actor.id);
        if(!roomFocus) {
            auto out=std::ranges::find(world.rectLights,0.f,&WorldRectLight::range);
            if(out!=world.rectLights.end()) *out=light;
            continue;
        }
        if(strip) {
            // Seen through the windows, adjacent cabinets can share the
            // same upper and lower keys. Keep each case separate indoors.
            const float gap=(kind==Fixture::Cabinet && !storefront) ? .2f : .55f;
            bool merged=false;
            for(auto& row:*strip) {
                if(!extendStrip(row,light,gap)) continue;
                merged=true;
                break;
            }
            if(!merged) strip->push_back(light);
            continue;
        }
        if(kind==Fixture::Ceiling) {
            if(storefront && !doorway && actor.id=="actor/stand-stockroom-utility-light") continue;
            tube(light,kind);
            if(actor.id=="actor/stand-aisle-light-2") {
                // A broad fill reaches under the open merchandise shelves.
                light.participation&=~engine::render::WorldLightShadows;
                light.source.attenuationCap=.85f;
            }
        }
        room.push_back(light);
    }
    if(!roomFocus) return;
    for(auto& row:cabinets) {
        if(!row.range) continue;
        for(auto& other:cabinets) {
            if(&row==&other || !other.range || !pairShelves(row,other)) continue;
            other.range=0;
            break;
        }
        tube(row,Fixture::Cabinet);
        room.push_back(row);
    }
    for(auto& row:rack) { tube(row,Fixture::Rack); room.push_back(row); }
    for(auto& row:rails) { tube(row,Fixture::Rail); room.push_back(row); }
    std::erase_if(room,[](const auto& row){return row.radiance==std::array<float,3>{};});
    // Use stable slots in the authored room. Rank only after edits exceed capacity.
    if(room.size()>world.rectLights.size()) {
        std::stable_sort(room.begin(),room.end(),[&](const auto& a,const auto& b) {
            const auto score=[&](const auto& l) {
                return glm::distance(*roomFocus,glm::make_vec3(l.position.data()))/l.range;
            };
            return score(a)<score(b);
        });
    }
    std::copy_n(room.begin(),std::min(room.size(),world.rectLights.size()),world.rectLights.begin());
}
}
void applyStationLights(engine::render::WorldEnvironmentLighting& world,std::span<const field::StationActor> actors,
    std::optional<glm::vec3> roomFocus) {
    collectStationLights(world,actors,roomFocus,false);
}
void applyStorefrontLights(engine::render::WorldEnvironmentLighting& world,
    std::span<const field::StationActor> actors,glm::vec3 eye,bool doorway) {
    // The window view fits four overheads, two case rows, three backbar
    // rows and a rail beside six canopy emitters. A doorway trades the
    // rail for the stockroom tube and uses the two nearer spots.
    engine::render::WorldEnvironmentLighting shop;
    collectStationLights(shop,actors,eye,true,doorway);
    auto point=world.pointLights.begin();
    for(auto it=shop.pointLights.rbegin();it!=shop.pointLights.rend();++it) {
        if(it->radius<=0) continue;
        while(point!=world.pointLights.end() && point->radius>0 && point->intensity!=std::array<float,3>{}) ++point;
        if(point==world.pointLights.end()) break;
        *point++=*it;
    }
    auto slot=world.rectLights.begin();
    for(const auto& light:shop.rectLights) {
        if(light.range<=0) continue;
        while(slot!=world.rectLights.end() && slot->range>0) ++slot;
        if(slot==world.rectLights.end()) break;
        *slot++=light;
    }
}
void applyStandGlassLighting(engine::render::WorldEnvironmentLighting& glass) {
    // The small lights inside each case can hit several nested transparent
    // layers. Full stock irradiance makes the film and bottles look opaque.
    for(auto& light:glass.rectLights)
        if(!light.affectsDiffuseProbes && (light.participation&engine::render::WorldLightTransparent))
            for(auto& channel:light.radiance) channel*=.19f;
}
engine::render::WorldSunShadowInput outskirtSunShadowInput(
    const engine::render::WorldEnvironmentLighting& atmosphere,const std::array<float,3>& camera,
    const std::array<float,3>& forward,const glm::mat4& projection,unsigned quality,bool enabled) {
    engine::render::WorldSunShadowInput result;result.camera=glm::make_vec3(camera.data());
    result.forward=glm::make_vec3(forward.data());result.viewProjection=projection;result.quality=quality;
    result.enabled=false;const auto packet=engine::render::packWorldEnvironment(atmosphere);
    if(!enabled||packet[0][3]==0)return result;
    const auto brightness=[](const auto& v){return std::max({v[0],v[1],v[2]});};
    const bool moon=brightness(packet[7])>brightness(packet[1]);const auto& direction=packet[moon?6:0];
    if(brightness(packet[moon?7:1])<=0||direction[1]<=.01f)return result;
    result.light={direction[0],direction[1],direction[2]};result.enabled=true;return result;
}
engine::render::WorldDirectionalShadowView outskirtDirectionalShadow(
    const engine::render::WorldEnvironmentLighting& atmosphere, bool enabled) {
    engine::render::WorldDirectionalShadowView result;
    const auto packet = engine::render::packWorldEnvironment(atmosphere);
    if (!enabled || packet[0][3] == 0) return result;
    const auto brightness = [](const auto& v) { return std::max({v[0],v[1],v[2]}); };
    const bool moon = brightness(packet[7]) > brightness(packet[1]);
    const auto& direction = packet[moon ? 6 : 0];
    if (brightness(packet[moon ? 7 : 1]) <= 0 || direction[1] <= .01f) return result;
    const glm::vec3 light(direction[0],direction[1],direction[2]);
    const glm::vec3 centre(0,2,-3);
    const glm::vec3 up = std::abs(light.z) > .98f ? glm::vec3(1,0,0) : glm::vec3(0,0,1);
    // A fixed 64 m outdoor volume is independent of the player and battle camera.
    const glm::mat4 matrix = glm::ortho(-32.f,32.f,-32.f,32.f,.1f,160.f) *
        glm::lookAt(centre + light*80.f, centre, up);
    std::copy_n(glm::value_ptr(matrix),16,result.viewProjection.begin());
    result.enabled = true;
    result.resolution = 2048;
    result.strength = .8f;
    result.depthBias = .00015f;
    result.normalOffset = .018f;
    return result;
}
}

namespace cyberpunk::environment {
std::array<std::array<float,4>,32> OutskirtFixtureBinding::probeGains(
    const engine::render::WorldEnvironmentLighting& environment,bool enabled) const {
    std::array<std::array<float,4>,32> result;
    result.fill({1,1,1,1});
    if(profile_)for(std::size_t i=0;i<materials_.size();++i) {
        const float gain=outskirtFixtureGain(*profile_,profile_->fixtures[i],environment,enabled);
        result[i]={gain,gain,gain,1};
    }
    return result;
}
}
