#include "game/environment/OutskirtDiffuse.h"
#include "game/environment/OutdoorProfile.h"
#include "game/environment/OutskirtReflections.h"
#include "engine/core/Environment.h"
#include "engine/render/IRenderBackend.h"
#include "engine/render/WorldDiffuseProbes.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include <nlohmann/json.hpp>
#include <filesystem>
#include <algorithm>
#include <stdexcept>
namespace cyberpunk::environment {
using namespace engine::render;
void OutskirtDiffuseBinding::bind(const gltf::scene::GltfSceneAsset& asset,const OutdoorProfile* profile) {
    transport_.reset();prepared_.reset();enabled_=false;immutableBytes_=workingBytes_=0;emissionScale_={};
    if(!profile||profile->fixtures.empty())return;
    const auto path=std::filesystem::path(asset.sourcePath).parent_path()/"indirect-transport.gi";
    if(!std::filesystem::exists(path))throw std::runtime_error("Missing station indirect transport; run Prepare-Outskirt-Bounce.ps1");
    auto transport=acquireIndirectTransport(path);
    if(transport->sceneIdentity!=indirectSceneIdentity(asset))
        throw std::runtime_error("Station indirect transport is stale; run Prepare-Outskirt-Bounce.ps1");
    if(profile->fixtures.size()>emissionScale_.size())throw std::runtime_error("Indirect fixture capacity");
    std::vector<int> channels(asset.materials.size(),-1);
    std::vector<glm::vec3> factors;for(const auto& m:asset.materials)factors.emplace_back(m.emissiveFactor[0],m.emissiveFactor[1],m.emissiveFactor[2]);
    for(std::size_t i=0;i<profile->fixtures.size();++i) {
        const auto& f=profile->fixtures[i];
        auto m=std::find_if(asset.materials.begin(),asset.materials.end(),[&](const auto& v){return v.name==f.material;});
        if(m==asset.materials.end())throw std::runtime_error("Indirect fixture material missing");
        channels[std::size_t(m-asset.materials.begin())]=int(i);
        factors[std::size_t(m-asset.materials.begin())]=glm::vec3(f.rectangle?0.f:1.f);
        for(unsigned c=0;c<3;++c)emissionScale_[i][c]=f.rectangle?0.f:f.color[c]*f.emission;
    }
    if(transport->settings.materialEmissionChannels!=channels||transport->settings.materialEmissionFactors!=factors)throw std::runtime_error("Indirect fixture bindings changed; rebake required");
    prepared_=std::make_shared<PreparedIndirectTransport>(transport);
    const auto& packed=prepared_->dataFor(transport);
    immutableBytes_=packed.rows.size()*16;workingBytes_=packed.outputRows*32;
    transport_=std::move(transport);
}
void OutskirtDiffuseBinding::clear(IRenderBackend& renderer) {
    if(auto* p=dynamic_cast<IWorldDiffuseProbes*>(&renderer))p->setWorldDiffuseProbes({});
    if(auto* p=dynamic_cast<IWorldIndirectLighting*>(&renderer))p->clearWorldIndirectLighting();
    enabled_=false;
}
void OutskirtDiffuseBinding::apply(IRenderBackend& renderer,const WorldEnvironmentLighting& environment,
    const std::array<float,3>& camera,const std::array<float,16>& viewProjection,const std::array<std::array<float,4>,32>& emission,
    std::uint64_t identity,std::uint64_t revision,const WorldEnvironmentLighting* street) {
    auto* gi=dynamic_cast<IWorldIndirectLighting*>(&renderer);
    if(!gi)throw std::runtime_error("Indirect transport renderer required");
    if(!transport_||!environment.enabled||engine::env::flagEnabled("PHLOSION_DISABLE_DIFFUSE_BOUNCE")){clear(renderer);return;}
    WorldIndirectLightingUpdate update;update.identity=identity;update.revision=revision;update.resourceScope=identity;
    update.transport=transport_;update.preparedTransport=prepared_;update.environment=environment;update.camera=camera;update.viewProjection=viewProjection;
    update.quality=settings::graphicsSettings().indirectLighting;update.environmentProbes={1,2,0,0};
    if(street) {
        // The room uses the full direct budget, but its short accents have
        // no bounce. Reuse just those slots in the transport copy so the
        // forecourt still contributes through the windows.
        auto& rectangles=update.environment.rectLights;
        auto next=rectangles.begin();
        const auto insert=[&](const WorldRectLight& light) {
            while(next!=rectangles.end() && next->range>0 && next->affectsDiffuseProbes) ++next;
            if(next!=rectangles.end()) *next++=light;
        };
        for(const auto& light:street->rectLights)
            if(light.range>0 && light.affectsDiffuseProbes && (light.participation&WorldLightProbes)) insert(light);
        for(const auto& lamp:street->pointLights) {
            if(lamp.radius<=0 || !(lamp.participation&WorldLightProbes) || lamp.intensity==std::array<float,3>{}) continue;
            // Diffuse transport integrates area to energy before splatting a
            // point. Unit area preserves the original point intensity.
            WorldRectLight proxy{.position=lamp.position,.range=lamp.radius,.halfU={.5f,0,0},.halfV={0,.5f,0},
                .radiance=lamp.intensity,.channels=lamp.channels,.participation=WorldLightProbes};
            if(lamp.source.native) for(auto& value:proxy.radiance) value*=lamp.source.intensityScale;
            insert(proxy);
        }
        // Only one probe layer lies inside the stand. Picking a new best
        // visibility score at its upper face draws a seam across the walls.
        // Interpolate the baked radiance continuously across that plane.
        update.controls.shadowDistanceWeight=0;
        update.controls.normalWeight=0;
    }
    for(unsigned i=0;i<32;++i)for(unsigned c=0;c<3;++c)update.emission[i][c]=emission[i][c]*emissionScale_[i][c];
    if(!gi->prepareWorldIndirectLighting(std::span(&update,1),identity))throw std::runtime_error("Station indirect update rejected");
    enabled_=true;
}
nlohmann::json OutskirtDiffuseBinding::state() const {
    return {{"enabled",enabled_},{"method","prepared-surface-six-axis-tetra"},
        {"probes",transport_?transport_->probes.size():0},{"bricks",transport_?transport_->bricks.size():0},
        {"surfels",transport_?transport_->surfels.size():0},{"terrain_cells",transport_?transport_->terrain.size():0},
        {"immutable_bytes",immutableBytes_},{"working_bytes",workingBytes_},
        {"scene_identity",transport_?transport_->sceneIdentity:""}};
}
}
