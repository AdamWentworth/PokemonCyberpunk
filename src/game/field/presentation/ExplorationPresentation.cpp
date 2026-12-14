#include <charconv>
#include "engine/render/gltf/PrimitiveSceneAssets.h"
#include "engine/render/gltf/LandscapeSceneAsset.h"
#include "engine/render/gltf/GltfSceneDrawPlan.h"
#include "game/field/LandscapeSurfaceLibrary.h"
#include "game/environment/WorldEnvironmentDiagnostics.h"
#include "engine/render/gltf/GltfSceneLod.h"
#include "engine/render/WorldDiffuseProbes.h"
#include "engine/render/IWorldDeformationPreparation.h"
#include "engine/render/WorldViewSubmission.h"
#include <tuple>
#include "engine/render/WorldSurfaceComposition.h"
#include "engine/render/IWorldSurfaceBuffer.h"
#include "engine/render/RenderPhaseProfile.h"
#include "engine/render/IWorldLocalShadow.h"
#include "game/environment/OutskirtShadowCache.h"
#include "game/environment/OutskirtReflections.h"
#include "game/field/presentation/ExplorationPresentation.h"
#include "game/field/presentation/StationStock.h"
#include "game/field/presentation/OutskirtCloth.h"
#include "game/field/presentation/OutskirtHairWind.h"
#include "game/field/presentation/CharacterLodProfile.h"
#include "engine/render/IWorldPlanarReflection.h"
#include "engine/render/IWorldContactVisibility.h"
#include "engine/render/IWorldScreenReflection.h"
#include "engine/render/IWorldLocalHaze.h"
#include "game/environment/OutskirtLighting.h"
#include "game/battle/presentation/BattlePresentation.h"
#include "game/battle/presentation/BattlePerformance.h"
#include "engine/core/IAssetStore.h"
#include "engine/core/Environment.h"
#include "engine/render/Camera3D.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <unordered_map>

namespace cyberpunk::field::presentation {
using namespace render::gltf::scene;
namespace {
class BoxStore final : public IAssetStore {
public:
    std::map<std::string,std::vector<std::uint8_t>> files;
    bool readText(const std::string& path,std::string& out,std::string*) const override {
        auto f=files.find(path); if(f==files.end()) return false; out.assign(f->second.begin(),f->second.end()); return true;
    }
    bool readBytes(const std::string& path,std::vector<std::uint8_t>& out,std::string*) const override {
        auto f=files.find(path); if(f==files.end()) return false; out=f->second; return true;
    }
    bool exists(const std::string& path) const override { return files.contains(path); }
};
constexpr std::string_view sodaPath="/stand-soda-pop.phlo";
void require(bool ok, const std::string& error) { if (!ok) throw std::runtime_error(error); }

// Keep one selectable bottle and pivot. Masked parts blend after opaque
// depth. Remedy liquid is opaque, unlike Soda Pop's liquid and bubbles.
StationImport bottleLayer(const StationImport& bottle,bool transparent,bool remedy) {
    auto asset=std::make_shared<GltfSceneAsset>(*bottle.asset);
    asset->sourceIdentity+=transparent?"/glass":"/body";
    asset->generation=render::gltf::scene::detail::nextGltfSceneAssetGeneration();
    std::erase_if(asset->primitives,[&](const auto& part) {
        const bool clear=asset->materials.at(part.materialIndex).alphaMode==1u;
        return clear!=transparent;
    });
    require(!asset->primitives.empty(),"Missing bottle material layer: "+asset->sourcePath);
    auto& stats=asset->stats;
    // Keep the original material indices without retaining the sprayer maps
    // in the glass pass. Cooked static slots own their decoded texture data.
    for(auto& material:asset->materials) {
        if((material.alphaMode==1u)==transparent) {
            // The remedy shell was authored with one visible face.
            if(transparent && remedy) material.doubleSided=false;
            continue;
        }
        for(const auto* map:{&material.baseColor,&material.normal,&material.metallicRoughness,
                            &material.occlusion,&material.emissive}) {
            if(!map->authored) continue;
            stats.retainedTextureBytes-=map->rgba.size();
            --stats.textureCount;
        }
        material={};
    }
    stats.primitiveCount=asset->primitives.size();
    stats.vertexCount=stats.indexCount=0;
    for(const auto& part:asset->primitives) {
        stats.vertexCount+=part.vertices.size();
        stats.indexCount+=part.indices.size();
    }
    stats.retainedGeometryBytes=stats.vertexCount*sizeof(WorldMeshVertex)+stats.indexCount*sizeof(std::uint32_t);
    stats.retainedAssetBytes=stats.retainedTextureBytes+stats.retainedGeometryBytes;
    std::string error;
    require(render::gltf::scene::detail::publishGltfSceneDrawPlan(*asset,&error),error);
    return {std::move(asset),bottle.minimum,bottle.maximum};
}

// The three beverage imports account for over 300 placements in the display
// cases. In Play batch each product by pass, retaining its materials.
// Forge static imports have a single identity node and a positive uniform scale.
StationImport prepareFreezerStock(const StationImport& drink,std::span<const glm::mat4> placements,
                                  const FreezerTints& tints) {
    auto asset=std::make_shared<GltfSceneAsset>(*drink.asset);
    render::WorldShadowContent hash;
    for(const auto& transform:placements) hash.bytes(glm::value_ptr(transform),16*sizeof(float));
    if(!tints.empty()) {
        hash.add(placements.size());
        for(const auto& [key,color]:tints) {
            hash.add(key.first);
            hash.add(key.second);
            hash.bytes(glm::value_ptr(color),3*sizeof(float));
        }
    }
    const auto suffix="/freezer/"+std::to_string(hash.value);
    asset->sourceIdentity+=suffix;
    asset->generation=render::gltf::scene::detail::nextGltfSceneAssetGeneration();
    glm::vec3 low(std::numeric_limits<float>::max()),high(-low);
    for(auto& part:asset->primitives) {
        auto vertices=std::move(part.vertices);
        auto indices=std::move(part.indices);
        part.vertices.clear();
        part.indices.clear();
        part.vertices.reserve(vertices.size()*placements.size());
        part.indices.reserve(indices.size()*placements.size());
        glm::vec3 minimum(std::numeric_limits<float>::max()),maximum(-minimum);
        for(std::size_t i=0;i<placements.size();++i) {
            const auto& transform=placements[i];
            const auto tint=tints.find({i,static_cast<std::uint32_t>(part.materialIndex)});
            const auto rgb=tint==tints.end()?glm::vec3(1):tint->second;
            const auto offset=static_cast<std::uint32_t>(part.vertices.size());
            const auto rotation=glm::mat3(transform)/glm::length(glm::vec3(transform[0]));
            for(auto v:vertices) {
                const auto p=glm::vec3(transform*glm::vec4(v.x,v.y,v.z,1));
                const auto n=rotation*glm::vec3(v.nx,v.ny,v.nz);
                const auto t=rotation*glm::vec3(v.tx,v.ty,v.tz);
                v.x=p.x;v.y=p.y;v.z=p.z;
                v.nx=n.x;v.ny=n.y;v.nz=n.z;
                v.tx=t.x;v.ty=t.y;v.tz=t.z;
                // Match the per-slot base color multiply without splitting the
                // case into separate submissions. Alpha stays with the material.
                v.r*=rgb.r;v.g*=rgb.g;v.b*=rgb.b;
                minimum=glm::min(minimum,p);
                maximum=glm::max(maximum,p);
                part.vertices.push_back(v);
            }
            for(auto index:indices) part.indices.push_back(offset+index);
        }
        part.boundsMin={minimum.x,minimum.y,minimum.z};
        part.boundsMax={maximum.x,maximum.y,maximum.z};
        part.triangleCount=part.indices.size()/3;
        part.geometryKey+=suffix;
        low=glm::min(low,minimum);
        high=glm::max(high,maximum);
    }
    auto& stats=asset->stats;
    stats.vertexCount*=placements.size();
    stats.indexCount*=placements.size();
    stats.retainedGeometryBytes*=placements.size();
    stats.retainedAssetBytes=stats.retainedTextureBytes+stats.retainedGeometryBytes;
    std::string error;
    require(render::gltf::scene::detail::publishGltfSceneDrawPlan(*asset,&error),error);
    return {std::move(asset),low,high};
}

struct FieldCharacter {
    std::optional<std::string> model, lod, cloth, hair;
};

FieldCharacter fieldCharacter(bool station) {
    // The editor can switch locations without restarting the process.
    const auto root = engine::env::get("PHLOSION_OUTSKIRT_STATION_WES_ROOT");
    const auto lod = engine::env::get("PHLOSION_OUTSKIRT_WES_LOD_JSON");
    if (station && root && !root->empty() && !lod) {
        const std::filesystem::path folder(*root);
        return {(folder / "wes.glb").string(), (folder / "lod.json").string(),
                (folder / "cloth.json").string(), (folder / "hair-wind.json").string()};
    }
    return {engine::env::get("PHLOSION_OUTSKIRT_WES_GLB"), lod,
            engine::env::get("PHLOSION_OUTSKIRT_WES_CLOTH_JSON"),
            engine::env::get("PHLOSION_OUTSKIRT_WES_HAIR_WIND_JSON")};
}

int resolveStationMaterial(const GltfSceneAsset& asset,std::string_view id) {
    if(id.empty()) return -1;
    constexpr std::string_view prefix="station/material/";
    int index=-1;
    if(id.starts_with(prefix)) {
        const auto digits=id.substr(prefix.size());
        const auto result=std::from_chars(digits.data(),digits.data()+digits.size(),index);
        if(result.ec==std::errc{}&&result.ptr==digits.data()+digits.size()&&index>=0&&
            static_cast<std::size_t>(index)<asset.materials.size()&&asset.materials[index].alphaMode==0) return index;
    }
    throw std::runtime_error("Unknown opaque station material: "+std::string(id));
}

std::vector<StationAssemblyPart> findStationAssembly(const GltfSceneAsset& asset) {
    struct SourcePart {
        const char* id;
        const char* label;
        const char* assetId;
        const char* node;
        const char* folder = "Fuel Station";
        const char* parent = "outskirt/fuel-canopy";
        std::string_view prefix{};
    };
    static constexpr char building[]="Exterior/Outskirt Stand";
    static constexpr auto terrain=stationTerrainFolder;
    static constexpr char fixtures[]="Fuel Station/Canopy Fixtures";
    static constexpr char structure[]="Fuel Station/Canopy Structure";
    static constexpr char bar[]="outskirt/stand-shell";
    static constexpr char canopy[]="outskirt/fuel-canopy";
    static constexpr char canopyFixtures[]="outskirt/canopy-fixtures";
    static constexpr char canopyStructure[]="outskirt/canopy-structure";
    static constexpr SourcePart sources[]{
        {canopy,"Fuel Canopy",stationFuelCanopyAssetId,"FRAME_ROOT | bottom center on island","Fuel Station",nullptr,"canopy-"},
        {"outskirt/fuel-pump-1","Fuel Pump 1",stationFuelPumpAssetId,"Pump_P1 | default idle - configurable"},
        {"outskirt/fuel-pump-2","Fuel Pump 2",stationFuelPumpAssetId,"Pump_P2 | default idle - configurable"},
        {"outskirt/fuel-pump-3","Fuel Pump 3",stationFuelPumpAssetId,"Pump_P3 | default idle - configurable"},
        {"outskirt/fuel-pump-4","Fuel Pump 4",stationFuelPumpAssetId,"Pump_P4 | default idle - configurable"},
        {"outskirt/pump-island-1","Pump Island 1",stationPumpIslandAssetId,"Island | layout concrete"},
        {"outskirt/pump-island-2","Pump Island 2",stationPumpIslandAssetId,"Island | layout concrete.001"},
        {bar,"Outskirt Stand Exterior","station/stand-shell","Generated shell | preserved topology",building,nullptr},
        {"outskirt/stand-apron","Foundation and Apron","station/stand-apron","Bar foundation | repaired continuous apron",building,bar},
        {"outskirt/front-door","Front Door","station/front-door",nullptr,building,bar,"Front door | "},
        {"outskirt/rear-door","Rear Door","station/rear-door",nullptr,building,bar,"Rear door | "},
        {"outskirt/main-sign","Outskirt Stand Sign","station/main-sign","Main sign | separate letters",building,bar},
        {"outskirt/booze-sign","Booze Sign","station/booze-sign","Booze sign | separate letters",building,bar},
        {"outskirt/open-sign","Open Sign","station/open-sign","Open sign | separate letters",building,bar,"OPEN | "},
        {"outskirt/window-1","Storefront Frame 1","station/window-1","Storefront frame 1",building,bar},
        {"outskirt/window-2","Storefront Frame 2","station/window-2","Storefront frame 2",building,bar},
        {"outskirt/window-3","Storefront Frame 3","station/window-3","Storefront frame 3",building,bar},
        {"outskirt/window-4","Storefront Frame 4","station/window-4","Storefront frame 4",building,bar},
        {"outskirt/porch-light-1","Porch Light 1","station/porch-light-1",nullptr,building,bar,"Porch 1 | "},
        {"outskirt/porch-light-2","Porch Light 2","station/porch-light-2",nullptr,building,bar,"Porch 2 | "},
        {"outskirt/road","Worn Asphalt Road","station/road","Terrain | worn asphalt road",terrain,nullptr},
        {"outskirt/road-markings","Faded Road Markings","station/road-markings","Terrain | faded road markings",terrain,"outskirt/road"},
        {"outskirt/road-shoulders","Sandy Road Shoulders","station/road-shoulders","Terrain | layered sandy shoulders",terrain,nullptr},
        {"outskirt/forecourt-ground","Compacted Forecourt","station/forecourt-ground","Terrain | worn compacted forecourt",terrain,nullptr},
        {"outskirt/shoulder-drifts","Shoulder Drifts","station/shoulder-drifts","Terrain | shallow shoulder drifts",terrain,"outskirt/road-shoulders"},
        {"outskirt/ground-gravel","Scattered Gravel","station/ground-gravel","Terrain | scattered ground gravel",terrain,nullptr},
        {canopyFixtures,"Canopy Fixtures","station/canopy-fixtures",nullptr,fixtures,canopy,"canopy-"},
        {"outskirt/canopy-pink-south","Pink Fixture South","station/canopy-pink-south",nullptr,fixtures,canopyFixtures,"canopy-pink-south | "},
        {"outskirt/canopy-pink-north","Pink Fixture North","station/canopy-pink-north",nullptr,fixtures,canopyFixtures,"canopy-pink-north | "},
        {"outskirt/canopy-pink-west","Pink Fixture West","station/canopy-pink-west",nullptr,fixtures,canopyFixtures,"canopy-pink-west | "},
        {"outskirt/canopy-pink-east","Pink Fixture East","station/canopy-pink-east",nullptr,fixtures,canopyFixtures,"canopy-pink-east | "},
        {"outskirt/canopy-blue-front","Blue Fixture Front","station/canopy-blue-front",nullptr,fixtures,canopyFixtures,"canopy-blue-front | "},
        {"outskirt/canopy-blue-rear","Blue Fixture Rear","station/canopy-blue-rear",nullptr,fixtures,canopyFixtures,"canopy-blue-rear | "},
        {canopyStructure,"Canopy Structure","station/canopy-structure","FRAME_ROOT | bottom center on island",structure,canopy},
        {"outskirt/canopy-column-1","Canopy Column 1","station/canopy-column-1","Column_C1",structure,canopyStructure},
        {"outskirt/canopy-column-2","Canopy Column 2","station/canopy-column-2","Column_C2",structure,canopyStructure},
        {"outskirt/canopy-column-3","Canopy Column 3","station/canopy-column-3","Column_C3",structure,canopyStructure},
        {"outskirt/canopy-column-4","Canopy Column 4","station/canopy-column-4","Column_C4",structure,canopyStructure},
        {"outskirt/canopy-roof","Canopy Roof Panels","station/canopy-roof","Roof | upper structural deck",structure,canopyStructure,"Roof_panel_"},
        {"outskirt/canopy-conduits","Canopy Service Conduits","station/canopy-conduits","Service | soffit conduits",structure,canopyStructure},
        {"outskirt/desert-stone","Desert Stone",stationDesertStoneAssetId,"Terrain rock 033 LOD0","Exterior/Road and Forecourt/Dressing",nullptr},
    };
    std::vector<StationAssemblyPart> parts;
    for(const auto& source:sources) {
        const auto root=source.node?std::ranges::find(asset.nodes,std::string_view(source.node),&GltfSceneNode::name):asset.nodes.end();
        if(root==asset.nodes.end()&&source.prefix.empty()) continue;
        const int rootIndex=root==asset.nodes.end()?-1:static_cast<int>(root-asset.nodes.begin());
        StationAssemblyPart part{.id=source.id,.label=source.label,.assetId=source.assetId,
            .folder=source.folder,.parentId=source.parent,
            .excludedNodes={}};
        for(int i=0;i<static_cast<int>(asset.nodes.size());++i) {
            auto node=i;
            while(rootIndex>=0&&node>=0&&node!=rootIndex) node=asset.nodes[node].parent;
            const std::string_view name=asset.nodes[i].name;
            const bool prefixMatch=!source.prefix.empty()&&name.starts_with(source.prefix);
            if(node!=rootIndex&&!prefixMatch) part.excludedNodes.push_back(i);
        }
        glm::vec3 low(std::numeric_limits<float>::max()),high(-std::numeric_limits<float>::max());
        for(const auto& primitive:asset.primitives) {
            if(!primitive.boundsValid||std::ranges::binary_search(part.excludedNodes,primitive.nodeIndex)) continue;
            const auto& transform=asset.nodes[primitive.nodeIndex].defaultGlobal;
            for(unsigned corner=0;corner<8;++corner) {
                glm::vec3 point;
                for(unsigned axis=0;axis<3;++axis)
                    point[axis]=(corner&(1u<<axis))?primitive.boundsMax[axis]:primitive.boundsMin[axis];
                const auto at=glm::vec3(transform*glm::vec4(point,1));
                low=glm::min(low,at);
                high=glm::max(high,at);
            }
        }
        if(low.x>high.x) continue;
        part.minimum=low;
        part.maximum=high;
        part.origin={(low.x+high.x)*.5f,low.y,(low.z+high.z)*.5f};
        parts.push_back(std::move(part));
    }
    return parts;
}
}
const StationAssemblyPart* ExplorationPresentation::stationAssetPart(std::string_view assetId) const {
    const auto result=std::ranges::find_if(stationAssembly_,[assetId](const auto& part){return part.assetId==assetId;});
    return result==stationAssembly_.end()?nullptr:&*result;
}
const std::array<glm::vec3,10>& colors() {
    static const std::array<glm::vec3,10> value{{{.16f,.20f,.26f},{.85f,.28f,.12f},{.24f,.34f,.52f},
        {.12f,.68f,.82f},{.68f,.18f,.75f},{.85f,.64f,.15f},{.12f,.32f,.22f},{.10f,.95f,.22f},
        {.95f,.12f,.48f},{.8f,.9f,.95f}}}; return value;
}
glm::mat4 viewProjection(const camera::ExplorationCameraPose& p,int width,int height) {
    Camera3D camera(p.verticalFovDegrees,static_cast<float>(width)/static_cast<float>(height),p.nearPlane,p.farPlane);
    camera.setPosition(p.position); camera.lookAt(p.lookTarget,p.up); return camera.getProjectionMatrix()*camera.getViewMatrix();
}
ExplorationPresentation::ExplorationPresentation(bool outskirt, const cyberpunk::field::OutskirtEncounterScene* encounter,
    cyberpunk::environment::RainStyle rainStyle,std::shared_ptr<const cyberpunk::environment::OutdoorRainCover> existingRainCover,
    const std::filesystem::path& projectRoot)
    : faceMovement_(encounter != nullptr), outskirtMode_(outskirt), authoredOnly_(encounter&&encounter->authoredOnly()) {
    cyberpunk::battle::presentation::BattlePerformance loadTrace("load-exploration");
    projectRoot_ = projectRoot.empty() ? std::filesystem::path(env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(".")) : projectRoot;
    landscapeLibraryRoot_ = projectRoot_/"config/landscape-materials";
    const auto calibration=env::get("PHLOSION_ENVIRONMENT_CALIBRATION").value_or("0");
    calibration_=calibration=="1" || calibration=="sky";
    calibrationSkyOnly_=calibration=="sky";
    if(encounter && encounter->layout) {
        if(!encounter->layout->boxes().empty()) boundary_=std::make_unique<StationBoundary>(*encounter->layout);
        initialStationProps_=encounter->layout->props;
    }
    if (!outskirtMode_ && calibration_) atmosphere_=std::make_unique<render::AtmosphereSky>();
    if (outskirtMode_) {
        const auto environment = encounter ? std::optional<std::string>(encounter->environmentPath) : engine::env::get("PHLOSION_OUTSKIRT_ENVIRONMENT_GLB");
        const auto player = fieldCharacter(encounter && encounter->layout);
        const auto& character = player.model;
        require(environment && !environment->empty() && character && !character->empty(),
                "Outskirt preview requires PHLOSION_OUTSKIRT_ENVIRONMENT_GLB and PHLOSION_OUTSKIRT_WES_GLB");
        std::string error;
        const auto* profile = encounter ? (encounter->outdoorProfile ? &*encounter->outdoorProfile : nullptr) : cyberpunk::environment::configuredOutdoorProfile();
        const auto characterOptions = player.lod ? loadCharacterLodProfile(*player.lod) : GltfSceneLoadOptions{};
        auto* bank = engine::assets::currentResourceBank();
        engine::assets::ResourceRequest outdoor, playerModel;
        if(bank) playerModel=requestGltfSceneAsset(*bank,*character,characterOptions);
        atmosphere_=std::make_unique<render::AtmosphereSky>();
        const auto outdoorOptions = cyberpunk::environment::outdoorSceneLoadOptions(*environment, profile);
        std::unordered_map<std::string,engine::assets::ResourceRequest> cast;
        if(bank) {
            // Keep the exact requests for this load. Asking the bank for
            // the same key again would reread and verify every dependency.
            outdoor=requestGltfSceneAsset(*bank,*environment,outdoorOptions);
            if(encounter) {
                const auto enqueue=[&](const std::string& path) {
                    if(!cast.contains(path)) cast.emplace(path,requestGltfSceneAsset(*bank,path));
                };
                enqueue(encounter->willieModel);
                if(encounter->interior) enqueue(encounter->interior->environment);
                if(const auto* room=encounter->residentScene())
                    for(const auto& actor:room->residents) enqueue(actor.model);
                if(encounter->story) for(const auto& actor:encounter->story->actors) enqueue(actor.model);
            }
        }
        const auto loadCast=[&](const std::string& path) {
            if(bank) return cast.at(path).get<GltfSceneAsset>();
            std::shared_ptr<const GltfSceneAsset> asset;
            require(loadGltfSceneAsset(path,asset,&error),error);
            return asset;
        };
        if(bank) outskirt_=outdoor.get<GltfSceneAsset>();
        else require(loadGltfSceneAsset(*environment,outskirt_,&error,outdoorOptions),error);
        if(encounter&&encounter->layout) {
            stationAssembly_=findStationAssembly(*outskirt_);
            for(const auto& actor:encounter->layout->actors) {
                const auto* c=std::get_if<engine::scene::ActorComponents>(&actor.settings);
                if(c&&c->mesh) {
                    const auto& id = c->mesh->asset;
                    if (isStationImport(id)) {
                        require(c->mesh->material.empty(), "Imported meshes use their cooked materials.");
                        stationImports_.try_emplace(id);
                        for(const auto& [_,binding]:actor.materialOverrides) stationImports_.try_emplace(binding.source);
                    } else {
                        require(stationAssetPart(id) || primitiveSceneAsset(id), "Missing actor mesh: " + id);
                        if (!engine::scene::isPrimitiveMesh(*c->mesh)) (void)resolveStationMaterial(*outskirt_,c->mesh->material);
                    }
                }
                if(c&&c->emitter&&!c->emitter->effect.empty())
                    require(c->emitter->effect=="steam","Unknown actor effect: "+c->emitter->effect);
                if(c&&c->trigger&&(c->trigger->action=="camera"||c->trigger->action=="door"||c->trigger->action=="emitter")&&
                   !c->trigger->target.empty()) {
                    const auto target=std::ranges::find(encounter->layout->actors,c->trigger->target,&StationActor::id);
                    const auto* parts=target==encounter->layout->actors.end()?nullptr:
                        std::get_if<engine::scene::ActorComponents>(&target->settings);
                    require(target!=encounter->layout->actors.end()&&
                        (c->trigger->action=="camera"?std::holds_alternative<StationCamera>(target->settings):
                        c->trigger->action=="door"?parts&&parts->hinge:parts&&parts->emitter),
                        "Trigger action needs a compatible scene actor");
                }
            }
            for(const auto& prop:encounter->layout->props) {
                if(prop.propKind!=StationPropKind::MarkerPost&&prop.propKind!=StationPropKind::DesertScrub) {
                    const auto* id=stationPropAssetId(prop.propKind);
                    require(stationAssetPart(id),"The station layout uses an asset missing from the prepared environment: "+std::string(id));
                }
            }
        }
        const auto prepareOutdoors=[&] {
            atmosphereBackdropNodes_ = cyberpunk::environment::outskirtAtmosphereBackdropNodes(*outskirt_);
            if(!authoredOnly_) {
                {
                    cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("load-field-rain");
                    rain_=std::make_unique<cyberpunk::environment::OutdoorRain>(
                        *outskirt_,atmosphereBackdropNodes_,profile,rainStyle,std::move(existingRainCover));
                }
                fixtures_.bind(*outskirt_,rain_->profile());
                wind_.bind(*outskirt_);
                { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("load-field-diffuse"); diffuse_.bind(*outskirt_,rain_->profile()); }
                { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("load-field-foliage"); foliage_=std::make_unique<cyberpunk::environment::OutdoorFoliage>(outskirt_->sourcePath,profile?profile->id:""); }
                { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("load-field-wet-surfaces"); surfaces_=std::make_unique<cyberpunk::environment::OutdoorSurfaces>(*rain_,outskirt_->sourceIdentity); }
                { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("load-field-weather-audio"); acoustics_=std::make_unique<cyberpunk::environment::WeatherAcoustics>(*rain_,false); }
            }
        };
        // Decode each published fixture once while the owner prepares
        // weather and lighting. The worker only writes the two import maps.
        const auto loadImports=[&] {
            std::string problem;
            for(auto& [id,entry]:stationImports_) {
                require(loadStationImport(projectRoot_,id,entry,&problem),problem);
                if(isStandStock(id)) {
                    StationImport small;
                    require(loadStockLod(entry,small,&problem),problem);
                    if(small.asset) stockLods_.emplace(id,std::move(small));
                }
            }
        };
        if(stationImports_.empty()) prepareOutdoors();
        else collectionScheduler_.collectIndependent(prepareOutdoors,loadImports);
        // Keep the fixed jambs and lintels. Only the field's moving actors
        // replace the baked leaves. The battle still sees closed doors.
        if(encounter && encounter->layout) {
            const auto& actors=encounter->layout->actors;
            for(const auto& [id,root]:{std::pair{"actor/stand-front-door","Front door | HINGE"},
                                      std::pair{"actor/stand-rear-door","Rear door | HINGE"}}) {
                const auto door=std::ranges::find(actors,id,&StationActor::id);
                if(door==actors.end()) continue;
                const auto& nodes=outskirt_->nodes;
                for(int i=0;i<static_cast<int>(nodes.size());++i) {
                    const auto parent=nodes[i].parent;
                    if(parent>=0 && nodes[parent].name==root) atmosphereBackdropNodes_.push_back(i);
                }
            }
            std::ranges::sort(atmosphereBackdropNodes_);
        }
        require(sampleGltfScenePose(outskirt_, 0, kBindPoseClip, outskirtPose_, &error), error);
        if(bank) wes_=playerModel.get<GltfSceneAsset>();
        else require(loadGltfSceneAsset(*character,wes_,&error,characterOptions),error);
        if (player.cloth && !player.cloth->empty())
            wesCloth_ = std::make_unique<OutskirtCloth>(*wes_, *player.cloth);
        if (player.hair && !player.hair->empty())
            wesHairWind_ = std::make_unique<OutskirtHairWind>(*wes_, *player.hair);
        if (encounter) {
            if (encounter->interior) {
                interiorAsset_=loadCast(encounter->interior->environment);
                require(sampleGltfScenePose(interiorAsset_,0,kBindPoseClip,interiorPose_,&error),error);
            }
            if (const auto* room = encounter->residentScene()) {
                for (const auto& actor : room->residents) {
                    auto asset=loadCast(actor.model);
                    require(actor.clip < static_cast<int>(asset->animations.size()) &&
                            asset->animations[actor.clip].name == actor.animation &&
                            asset->animations[actor.clip].durationSec > 0,
                            actor.id + ": missing or changed interior animation");
                    residents_.push_back(std::move(asset));
                }
            }
            willie_=loadCast(encounter->willieModel);
            for (std::size_t i = 0; i < willie_->animations.size(); ++i)
                if (willie_->animations[i].name == encounter->willieIdleAnimation)
                    willieIdleClip_ = static_cast<int>(i);
            require(willieIdleClip_ >= 0, "Willie idle animation missing from encounter model");
            willieYawRadians_ = encounter->willieYawRadians;
            if (encounter->story) {
                for (const auto& actor : encounter->story->actors) {
                    auto& asset = storyAssets_[actor.id];
                    asset=loadCast(actor.model);
                    for (const auto& step : encounter->story->steps)
                        for (const auto& track : step.actors) if (track.actor == actor.id)
                            for (const auto& key : track.keys)
                                require(key.clip < static_cast<int>(asset->animations.size()),
                                    actor.id + ": missing story animation " + std::to_string(key.clip));
                }
                const auto& truck = storyAssets_.at("truck");
                for (std::size_t i = 0; i < truck->nodes.size(); ++i)
                    if (truck->nodes[i].name == "Bone_01") truckMotionNode_ = static_cast<int>(i);
                require(truckMotionNode_ >= 0, "Truck departure motion node missing");
                GltfScenePose bind;
                require(sampleGltfScenePose(truck, 0, kBindPoseClip, bind, &error), error);
                truckBindInverse_ = glm::inverse(bind.global[truckMotionNode_]);
            }
        }
        const auto locomotion = outskirtLocomotionClips(wes_->animations);
        require(locomotion.has_value(), "Wes requires one valid Idle, Walk and Run clip, or the original indexed loops");
        wesClips_ = *locomotion;
        using namespace render::animation;
        const PoseSource source{wes_->nodesDefault, wes_->nodeChildren,
                                wes_->sceneRoots, wes_->skins, wes_->animations,
                                wes_->nodeNames};
        AnimationStateGraph graph;
        graph.initialState = "idle";
        graph.parameters = {{"speed", AnimationParameterType::Number, false, 0.0f}};
        graph.states = {{"idle", wesClips_.idle, true, {}}, {"walk", wesClips_.walk, true, {}},
                        {"run", wesClips_.run, true, {}}};
        graph.transitions = {
            {"idle", "run", "speed", AnimationConditionKind::AtLeast, 3.0f, .15f},
            {"idle", "walk", "speed", AnimationConditionKind::AtLeast, .1f, .15f},
            {"walk", "run", "speed", AnimationConditionKind::AtLeast, 3.0f, .15f},
            {"walk", "idle", "speed", AnimationConditionKind::Below, .1f, .15f},
            {"run", "idle", "speed", AnimationConditionKind::Below, .1f, .15f},
            {"run", "walk", "speed", AnimationConditionKind::Below, 3.0f, .15f}};
        const bool configured = wesMachine_.configure(source, graph, &error);
        require(configured, error);
        return;
    }
    BoxStore store;
    std::vector<float> positions, normals;
    std::vector<std::uint32_t> indices;
    // Face-local bases give six outward CCW faces of the same unit cube.
    for (int face=0;face<6;++face) {
        const int axis=face/2; glm::vec3 n(0),u(0),v(0); n[axis]=(face%2==0)?1.0f:-1.0f;
        u[(axis+1)%3]=1; v=glm::cross(n,u);
        for(const glm::vec2 corner : {glm::vec2(-1,-1),glm::vec2(1,-1),glm::vec2(1,1),glm::vec2(-1,1)}) {
            const auto p=n+corner.x*u+corner.y*v; for(int a=0;a<3;++a) {positions.push_back(p[a]);normals.push_back(n[a]);}
        }
        for(std::uint32_t i : {0u,1u,2u,0u,2u,3u}) indices.push_back(static_cast<std::uint32_t>(face)*4+i);
    }
    auto& bytes=store.files["cube.bin"]; const auto posBytes=positions.size()*sizeof(float); const auto indexBytes=indices.size()*sizeof(std::uint32_t);
    bytes.resize(posBytes*2+indexBytes); std::memcpy(bytes.data(),positions.data(),posBytes);
    std::memcpy(bytes.data()+posBytes,normals.data(),posBytes);std::memcpy(bytes.data()+posBytes*2,indices.data(),indexBytes);
    for(std::size_t color=0;color<assets_.size();++color) {
        const auto c=calibration_ ? glm::vec3(.45f) : colors()[color];
        nlohmann::json j={{"asset",{{"version","2.0"}}},{"scene",0},{"scenes",{{{"nodes",{0}}}}},
            {"nodes",{{{"mesh",0}}}},{"buffers",{{{"uri","cube.bin"},{"byteLength",bytes.size()}}}},
            {"bufferViews",{{{"buffer",0},{"byteOffset",0},{"byteLength",posBytes}},{{"buffer",0},{"byteOffset",posBytes},{"byteLength",posBytes}},{{"buffer",0},{"byteOffset",posBytes*2},{"byteLength",indexBytes}}}},
            {"accessors",{{{"bufferView",0},{"componentType",5126},{"count",24},{"type","VEC3"},{"min",{-1,-1,-1}},{"max",{1,1,1}}},
                {{"bufferView",1},{"componentType",5126},{"count",24},{"type","VEC3"}},{{"bufferView",2},{"componentType",5125},{"count",36},{"type","SCALAR"}}}},
            {"materials",{{{"pbrMetallicRoughness",{{"baseColorFactor",{c.x,c.y,c.z,1.0f}},{"metallicFactor",0},{"roughnessFactor",1}}}}}},
            {"meshes",{{{"primitives",{{{"attributes",{{"POSITION",0},{"NORMAL",1}}},{"indices",2},{"material",0}}}}}}}};
        const std::string path="cube-"+std::to_string(color)+".gltf",text=j.dump(); store.files[path]={text.begin(),text.end()};
        std::string error; require(loadGltfSceneAsset(store,path,assets_[color],&error),error);
        require(sampleGltfScenePose(assets_[color],0,kBindPoseClip,poses_[color],&error),error);
    }
}
ExplorationPresentation::~ExplorationPresentation() { release(); }
void ExplorationPresentation::releaseBoundaryPreviewScope() {
    if (previewBoundaryScope_) {
        if (!scopes_->requestWorldResourceScopeRelease(previewBoundaryScope_)) std::terminate();
        previewBoundaryScope_=0;
    }
}

void ExplorationPresentation::updateBoundaryPreview(const StationLayout* draft) {
    if (!draft && !boundaryDraft_) return;
    if (draft && boundaryDraft_ && *draft==*boundaryDraft_) return;

    std::optional<StationLayout> candidate;
    std::unique_ptr<StationBoundary> boundary;
    if (draft) {
        candidate=*draft;
        bool valid=true;
        try {
            draft->validate();
        } catch (const std::runtime_error&) {
            // The guides keep following the gizmo while a drag crosses an invalid layout.
            valid=false;
        }
        if(valid&&!draft->boxes().empty()) boundary=std::make_unique<StationBoundary>(*draft);
    }
    releaseBoundaryPreviewScope();
    boundaryDraft_=std::move(candidate);
    if (previewBoundary_ || boundary) {
        ++boundaryRevision_;
        invalidateMotionHistory();
    }
    previewBoundary_=std::move(boundary);
}

void ExplorationPresentation::releaseLandscape() {
    if(landscapeScope_&&!scopes_->requestWorldResourceScopeRelease(landscapeScope_)) std::terminate();
    landscapeScope_=0;
    landscapeGeometryGroup_=0;
    landscapeAsset_.reset();
    landscapeSnapshot_.reset();
}
std::optional<std::size_t> ExplorationPresentation::landscapeSourceMaterial() const {
    if (!outskirt_ || !outskirt_->layeredMaterials) return {};
    for (const auto& material : outskirt_->materials) {
        if (material.name != "Ground | ochre hardpan sand and gravel" || !material.layeredMaterialIndex) continue;
        const auto index = static_cast<std::size_t>(material.layeredMaterialIndex - 1);
        const auto& source = outskirt_->layeredMaterials->materials.at(index);
        if (source.terrain && source.layers.size() >= stationLandscapeMaterials.size()) return index;
    }
    return {};
}

bool ExplorationPresentation::hasLandscapeMaterialLibrary() const {
    return landscapeSourceMaterial().has_value();
}

const StationImport* ExplorationPresentation::stationImport(std::string_view id) const {
    const auto found = stationImports_.find(id);
    return found == stationImports_.end() ? nullptr : &found->second;
}

void ExplorationPresentation::releaseImportScope() {
    if(importsScope_ && !scopes_->requestWorldResourceScopeRelease(importsScope_)) std::terminate();
    importsScope_=0;
}

void ExplorationPresentation::retireMaterialSources(const std::vector<std::string>& ids) {
    if(ids.empty()) return;
    // These imports had no geometry placements. The common room scope can
    // still own their previous material maps until in-flight frames finish.
    for(const auto& id:ids) {
        stationImports_.erase(id);
        stockLods_.erase(id);
    }
    releaseImportScope();
}

bool ExplorationPresentation::refreshStaticImport(std::string_view id, std::string* error) {
    const auto found = stationImports_.find(id);
    if (found == stationImports_.end()) return true;
    StationImport full,small;
    if(!loadStationImport(projectRoot_,id,full,error) || (isStandStock(id) && !loadStockLod(full,small,error))) return false;
    std::erase_if(freezerStock_,[&](const auto& batch){return std::get<0>(batch.first)==id;});
    bottleLayers_.erase(found->second.asset->sourceIdentity);
    if(const auto prior=stockLods_.find(id);prior!=stockLods_.end()) {
        bottleLayers_.erase(prior->second.asset->sourceIdentity);
        stockLods_.erase(prior);
    }
    releaseImportScope();
    found->second=std::move(full);
    if(small.asset) stockLods_.emplace(id,std::move(small));
    return true;
}

const render::LandscapePalette& ExplorationPresentation::landscapePalette(std::string_view id) const {
    if (const auto found = landscapePalettes_.find(id); found != landscapePalettes_.end())
        return found->second;
    require(render::landscapePaletteId("palette/"+std::string(id)+"/0")==id && !id.empty(),
        "Invalid Landscape palette identifier.");
    auto palette = render::readLandscapePalette(landscapeLibraryRoot_/
        (std::string(id)+std::string(render::kLandscapePaletteExtension)));
    require(palette.id==id, "Landscape palette does not match its project asset identifier.");
    return landscapePalettes_.emplace(std::string(id),std::move(palette)).first->second;
}

render::LandscapeSurfaceSource ExplorationPresentation::landscapeSurface(std::string_view id) const {
    if (id.empty()) return {};
    if (const auto index=stationLandscapeMaterialIndex(id); index>=0) {
        const auto material = landscapeSourceMaterial();
        require(material.has_value(), "The station's prepared landscape materials are unavailable.");
        return {outskirt_->layeredMaterials,*material,static_cast<std::size_t>(index)};
    }
    const auto paletteId = render::landscapePaletteId(id);
    require(!paletteId.empty(), "Unknown Landscape surface: "+std::string(id));
    const auto& palette = landscapePalette(paletteId);
    const auto index = render::landscapePaletteLayer(id);
    require(index<palette.paint.layers.size(), "Landscape palette surface is out of range.");
    return {palette.surfaces,0,index};
}

void ExplorationPresentation::updateLandscape(const std::optional<engine::scene::LandscapeTerrain>* terrain) {
    if(!terrain||!*terrain) {
        if(landscapeAsset_) releaseLandscape();
        return;
    }
    if(*terrain==landscapeSnapshot_) return;
    std::optional<render::gltf::scene::LandscapeProjectMaterialSource> source;
    const auto& grid=**terrain;
    if (grid.paintsProjectMaterials() && !grid.projectPaint->layers.front().material.empty()) {
        std::vector<render::LandscapeSurfaceSource> layers;
        for (const auto& slot : grid.projectPaint->layers)
            layers.push_back(landscapeSurface(slot.material));
        // Coverage resolution changes the mesh UVs at its outer edges.
        const bool sameGeometry=landscapeGeometryGroup_&&landscapeSnapshot_&&landscapeSnapshot_->projectPaint&&
            grid.columns==landscapeSnapshot_->columns&&grid.rows==landscapeSnapshot_->rows&&
            grid.spacing==landscapeSnapshot_->spacing&&grid.origin==landscapeSnapshot_->origin&&
            grid.heights==landscapeSnapshot_->heights&&grid.projectPaint->columns==landscapeSnapshot_->projectPaint->columns&&
            grid.projectPaint->rows==landscapeSnapshot_->projectPaint->rows;
        const auto group=sameGeometry?landscapeGeometryGroup_:render::gltf::scene::detail::nextGltfSceneAssetGeneration();
        source.emplace(std::move(layers),group);
    }
    auto next=render::gltf::scene::makeLandscapeSceneAsset(**terrain, source ? &*source : nullptr);
    auto snapshot=**terrain;
    const auto scope=scopes_->createWorldResourceScope((source ? 64u : 16u)*1024u*1024u);
    require(scope!=0,"Could not allocate the landscape geometry scope");
    if(source && !scopes_->bindWorldResourceAssetGroup(scope,source->geometryGroup,256ull*1024ull*1024ull)) {
        if(!scopes_->requestWorldResourceScopeRelease(scope)) std::terminate();
        throw std::runtime_error("Could not retain Landscape material textures.");
    }
    releaseLandscape();
    landscapeScope_=scope;
    landscapeGeometryGroup_=source?source->geometryGroup:0;
    landscapeAsset_=std::move(next);
    landscapeSnapshot_=std::move(snapshot);
}
void ExplorationPresentation::release() {
    if(auto* surface=dynamic_cast<render::IWorldSurfaceBuffer*>(scopes_))
        for(std::uint64_t view=1;view<=motionViews_.size();++view)
            surface->releaseWorldTemporalView(std::uint64_t(scope_)*8+view);
    releaseBoundaryPreviewScope();
    releaseLandscape();
    releasePaint();
    releaseImportScope();
    if (scopes_ && scope_) { if (!scopes_->requestWorldResourceScopeRelease(scope_)) std::terminate(); scope_=0; scopes_=nullptr; }
    interiorPrepared_ = false;
    motionHistory_.clear();motionActors_.clear();motionFrame_=0;motionViews_={};
}
nlohmann::json ExplorationPresentation::imports() const {
    nlohmann::json j=nlohmann::json::array();
    if (outskirtMode_) {
        auto environments = residents_;
        environments.insert(environments.end(),{outskirt_,wes_,willie_,interiorAsset_});
        for (const auto& a : environments) {
            if (!a) continue;
            j.push_back({{"identity", a->sourceIdentity}, {"primitives", a->stats.primitiveCount},
                         {"vertices", a->stats.vertexCount}, {"indices", a->stats.indexCount},
                         {"materials", a->stats.materialCount},
                         {"geometry_bytes", a->stats.retainedGeometryBytes},
                         {"clips", a->stats.clipCount}});
        }
        for (const auto& [id, asset] : storyAssets_)
            j.push_back({{"actor", id}, {"identity", asset->sourceIdentity},
                {"primitives", asset->stats.primitiveCount}, {"clips", asset->stats.clipCount},
                {"vertices", asset->stats.vertexCount}, {"indices", asset->stats.indexCount},
                {"materials", asset->stats.materialCount}, {"geometry_bytes", asset->stats.retainedGeometryBytes}});
    } else {
        for(const auto& a:assets_) j.push_back({{"identity",a->sourceIdentity},{"primitives",a->primitives.size()},{"vertices",a->primitives.front().vertices.size()},{"geometry_bytes",a->stats.retainedGeometryBytes}});
    }
    return j;
}
nlohmann::json ExplorationPresentation::animationState(bool includeClothOffsets) const {
    if (!outskirtMode_) return {};
    const auto clipName = [&](int clip) -> std::string_view {
        if (!wes_ || clip < 0 || static_cast<std::size_t>(clip) >= wes_->animations.size()) return {};
        return wes_->animations[clip].name;
    };
    nlohmann::json state{{"interior_residents",residentFrame_},{"story_actors", storyFrame_}, {"state", wesFrame_.state}, {"transitioning", wesFrame_.transitioning},
            {"model", wes_ ? std::filesystem::path(wes_->sourcePath).filename().string() : ""},
            {"base_clip_name", clipName(wesFrame_.pose.baseClipIndex)},
            {"target_clip_name", clipName(wesFrame_.pose.targetClipIndex)},
            {"base_clip", wesFrame_.pose.baseClipIndex},
            {"target_clip", wesFrame_.pose.targetClipIndex},
            {"base_seconds", wesFrame_.pose.baseTimeSec}, {"target_seconds", wesFrame_.pose.targetTimeSec},
            {"pose_layers", wesFrame_.pose.layers.size()},
            {"weight", wesFrame_.pose.crossfadeWeight}, {"tick", wesLastTick_},
            {"reset", wesLastReset_}};
    if (wesCloth_) state["cloth"] = wesCloth_->state(includeClothOffsets);
    if (wesHairWind_) state["hair_wind"] = wesHairWind_->state();
    return state;
}
void ExplorationPresentation::prewarmAtmosphere(IRenderBackend& renderer) {
    if (!atmosphere_) return;
    if (!scope_) {
        scopes_=dynamic_cast<IWorldResourceScope*>(&renderer);
        require(scopes_!=nullptr,"Managed world resources required");
        scope_=scopes_->createWorldResourceScope(rain_ ?
            rain_->resourceBudget()+cyberpunk::environment::OutdoorWind::resourceBudget+(foliage_?foliage_->additionalResourceBudget():0) : authoredOnly_?cyberpunk::environment::outdoorResourceBudget():16u*1024u*1024u);
        require(scope_!=0,"Could not create exploration GPU scope");
        if(outskirt_)require(scopes_->bindWorldResourceAssetGroup(scope_,outskirt_->generation,1024ull*1024ull*1024ull),
            "Could not bind exploration immutable asset group");
    }
    require(dynamic_cast<IWorldResourceScope*>(&renderer)==scopes_,"Exploration renderer changed without release");
    if (outskirtMode_ || calibration_) {
        auto* shadows = dynamic_cast<IWorldDirectionalShadow*>(&renderer);
        require(shadows != nullptr, "Directional-shadow renderer required");
        shadows->prewarmWorldDirectionalShadow(2048);
        auto* localShadows = dynamic_cast<IWorldLocalShadow*>(&renderer);
        require(localShadows != nullptr, "Local-shadow renderer required");
        localShadows->prewarmWorldLocalShadows();
    shadows->prewarmWorldSunShadows(cyberpunk::settings::graphicsSettings().sunShadows);
    }
    { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("prepare-field-atmosphere"); atmosphere_->prewarm(renderer,scope_); }
    if (rain_) { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("prepare-field-rain"); rain_->prewarm(renderer,scope_); }
    if (surfaces_) { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("prepare-field-surfaces"); surfaces_->prewarm(renderer,scope_); }
    if (foliage_) { cyberpunk::battle::presentation::BattlePerformance startupPhaseTrace("prepare-field-foliage"); foliage_->prewarm(renderer,scope_); }
}
nlohmann::json ExplorationPresentation::environmentState() const {
    const auto shadow=render::packWorldDirectionalShadow(cyberpunk::environment::outskirtDirectionalShadow(lastEnvironment_,
        !engine::env::flagEnabled("PHLOSION_DISABLE_DIRECTIONAL_SHADOWS")));
    std::array<std::uint32_t,16> filters{};
    for(std::size_t i=0;i<filters.size();++i) filters[i]=static_cast<std::uint32_t>(lastEnvironment_.rectLights[i].shadowFilter);
    const auto shadowWork=shadowSchedule_.stats();
    const auto probeWork=reflectionProbes_.stats();
    return {{"graphics",cyberpunk::settings::graphicsPreferences().state()},
        {"local_shadow_resolution",lastEnvironment_.localShadowMapResolution},{"shadow_schedule",{{"admitted",shadowWork.admitted},{"refreshed",shadowWork.refreshed},
        {"reused",shadowWork.reused},{"deferred",shadowWork.deferred},{"unready",shadowWork.unready}}},
        {"probe_schedule",{{"captures",probeWork.captures},{"faces",probeWork.faces},
        {"filter_frames",probeWork.filterFrames},{"published",probeWork.published},{"waiting_for_blend",probeWork.waitingForBlend},
        {"global_faces",probeWork.globalFaces},{"global_filter_frames",probeWork.globalFilterFrames},{"global_published",probeWork.globalPublished}}},
        {"scene_preparation",{{"static_revision_preparations",framePreparation_[0]},
        {"gltf_pose_samples",framePreparation_[1]},{"gltf_pose_draws",framePreparation_[2]},
        {"player_surface_triangles",playerSurfaceTriangles_}}},
        {"stand_stock",{{"full",stockStats_.full},{"reduced",stockStats_.reduced},{"panel_hidden",stockStats_.hidden},
            {"triangles",stockStats_.triangles},{"full_detail_triangles",stockStats_.fullTriangles},{"transparent_surfaces",stockStats_.transparentSurfaces}}},
        {"scene_collection",{{"objects",frameCollection_.objects},{"views",frameCollection_.views},
            {"requests",frameCollection_.requests},{"selection_builds",frameCollection_.selectionBuilds},
            {"selection_reuses",frameCollection_.selectionReuses},{"parallel_batches",frameCollection_.parallelBatches}}},
        {"screen_reflection_algorithm",cyberpunk::environment::outskirtScreenReflectionsEnabled()?"temporal-stochastic-v1":"disabled-by-low-quality"},
        {"screen_reflection_base_rays",cyberpunk::environment::outskirtReflectionRays()},
        {"screen_reflection_max_steps",cyberpunk::environment::outskirtReflectionSteps()},
        {"screen_reflection_roughness_cutoff",cyberpunk::environment::outskirtReflectionRoughness()},
        {"enabled",lastEnvironment_.enabled},{"sun_direction",lastEnvironment_.sunDirection},
        {"sun_radiance",lastEnvironment_.sunRadiance},{"ambient",lastEnvironment_.ambientRadiance},
        {"exposure",lastEnvironment_.exposure},{"haze_density",lastEnvironment_.hazeDensity},
        {"local_haze_albedo",lastEnvironment_.localHazeAlbedo},{"local_haze_deferred",lastEnvironment_.localHazeDeferred},
        {"sun_angular_radius",lastEnvironment_.sunAngularRadius},{"moon_direction",lastEnvironment_.moonDirection},
        {"moon_radiance",lastEnvironment_.moonRadiance},{"moon_angular_radius",lastEnvironment_.moonAngularRadius},
        {"moon_phase",lastEnvironment_.moonPhase},{"star_intensity",lastEnvironment_.starIntensity},
        {"cloud_coverage",lastEnvironment_.cloudCoverage},{"cloud_density",lastEnvironment_.cloudDensity},
        {"cloud_offsets",lastEnvironment_.cloudOffsets},{"cloud_tint",lastEnvironment_.cloudTint},
        {"rain_intensity",lastEnvironment_.rainIntensity},{"precipitation_seconds",lastEnvironment_.precipitationSeconds},
        {"surface_wetness",lastEnvironment_.surfaceWetness},{"puddle_amount",lastEnvironment_.puddleAmount},
        {"precipitation_wind",lastEnvironment_.precipitationWind},{"precipitation_seed",lastEnvironment_.precipitationSeed},
        {"cloud_layers_enabled",!engine::env::flagEnabled("PHLOSION_DISABLE_CLOUD_LAYERS")},
        {"uniforms",render::packWorldEnvironment(lastEnvironment_)},
        {"point_lights",render::packWorldPointLights(lastEnvironment_)},
        {"local_shadow_filters",filters},
        {"rect_lights",render::packWorldRectLights(lastEnvironment_)},
        {"fixtures",fixtures_.state()},
        {"diffuse_bounce",diffuse_.state()},
        {"foliage",foliage_?foliage_->state():nlohmann::json()},
        {"mesh_paint",{{"dabs",paintSnapshot_.size()},{"triangles",paintIndices_.size()/3}}},
        {"wind",wind_.state()},
        {"animation_seconds",lastEnvironment_.animationSeconds},
        {"directional_shadow",{{"matrix",shadow.viewProjection},{"parameters",shadow.parameters}}}};
}
void ExplorationPresentation::draw(IRenderBackend& renderer,const cyberpunk::field::ExplorationSession& s,int width,int height,
    const cyberpunk::environment::WorldEnvironmentSnapshot& environment,const cyberpunk::environment::RainPresentation& rain,
    const camera::ExplorationCameraPose* reviewCamera,const float* reviewMatrix,bool captureMotion,unsigned motionView,
    const StationLayout* boundaryDraft,std::optional<std::span<const StationActor>> actorDraft,
    const std::optional<engine::scene::LandscapeTerrain>* landscapeDraft,
    const std::vector<engine::scene::MeshPaintStamp>* paintDraft,bool livePaint) {
    engine::render::RenderPhaseScope viewPhase(renderer,"field-view");
    framePreparation_={};frameCollection_={};playerSurfaceTriangles_=0;stockStats_={};
    const auto settingsRevision=cyberpunk::settings::graphicsPreferences().revision();
    if(graphicsRevision_!=settingsRevision) {invalidateMotionHistory();graphicsRevision_=settingsRevision;}
    const auto& activeCamera=reviewCamera?*reviewCamera:s.cameraPose();
    storyFrame_ = nlohmann::json::array();
    residentFrame_ = nlohmann::json::array();
    if(!scope_) { scopes_=dynamic_cast<IWorldResourceScope*>(&renderer); require(scopes_!=nullptr,"Managed world resources required"); scope_=scopes_->createWorldResourceScope(rain_ ? (rain_->resourceBudget()+cyberpunk::environment::OutdoorWind::resourceBudget+(foliage_?foliage_->additionalResourceBudget():0)) : authoredOnly_?cyberpunk::environment::outdoorResourceBudget():16u*1024u*1024u); require(scope_!=0,"Could not create exploration GPU scope");
        if(outskirt_)require(scopes_->bindWorldResourceAssetGroup(scope_,outskirt_->generation,1024ull*1024ull*1024ull),
            "Could not bind exploration immutable asset group"); }
    require(dynamic_cast<IWorldResourceScope*>(&renderer)==scopes_,"Exploration renderer changed without release");
    const auto* stationScene=s.encounterScene();
    const auto* stationLayout=boundaryDraft ? boundaryDraft :
        stationScene&&stationScene->layout ? &*stationScene->layout : nullptr;
    updateLandscape(s.indoors()?nullptr:landscapeDraft?landscapeDraft:stationLayout?&stationLayout->landscape:nullptr);
    if(!boundaryDraft && stationScene && stationScene->layout && stationScene->layout->props!=initialStationProps_)
        boundaryDraft=&*stationScene->layout;
    updateBoundaryPreview(boundaryDraft);
    if (previewBoundary_ && !previewBoundaryScope_) {
        // The bounded draft mesh has its own lifetime, so successive drags do
        // not accumulate immutable uploads in the station's resident scope.
        previewBoundaryScope_=scopes_->createWorldResourceScope(1024ull*1024ull);
        require(previewBoundaryScope_!=0,"Could not create station boundary preview scope");
    }
    const auto* visibleBoundary=previewBoundary_ ? previewBoundary_.get() : boundary_.get();
    weatherParticles_=s.indoors()?nullptr:environment.weatherParticles;
    lastEnvironment_ = (outskirtMode_ || calibration_) && !s.indoors() ? static_cast<const render::WorldEnvironmentLighting&>(environment) : render::WorldEnvironmentLighting{};
    if ((outskirtMode_&&!authoredOnly_) || (calibration_ && engine::env::flagEnabled("PHLOSION_NIGHT_LIGHT_CALIBRATION")))
        lastEnvironment_ = cyberpunk::environment::outskirtLighting(lastEnvironment_,
            cyberpunk::environment::outskirtFixturePreviewEnabled(rain_ ? rain_->profile() : nullptr), rain_ ? rain_->profile() : nullptr);
    const std::span<const StationActor> authoredActors=actorDraft?*actorDraft:
        stationLayout?std::span<const StationActor>(stationLayout->actors):std::span<const StationActor>{};
    auto vp=reviewMatrix?glm::make_mat4(reviewMatrix):viewProjection(activeCamera,width,height);
    const auto eye=activeCamera.position;
    const float outsideDistance=std::max(9.778f-eye.x,eye.x-17.85f);
    const auto roomEye=reviewMatrix && actorDraft?stationReviewPoint(eye,vp):eye;
    const bool inStand=insideStandRoom(roomEye);
    const bool storefrontVisible=!authoredOnly_ && !s.indoors() && eye.x<9.8f &&
        stationDetailVisible(StationImport{.minimum={9.6f,.89f,-4.68f},.maximum={10.04f,2.63f,2.6f}},vp);
    const bool doorOpen=s.placedActors().hingeAngle("actor/stand-front-door")!=0 ||
        s.placedActors().hingeAngle("actor/stand-rear-door")!=0;
    const bool showRoom=inStand || storefrontVisible || doorOpen;
    roomVisible_=showRoom;
    const bool windowOnly=storefrontVisible && !inStand && !doorOpen && eye.x<9.6f;
    const auto windowClip=stationWindowClip(eye);
    const bool interiorLights=!s.indoors() && inStand && !authoredOnly_ &&
        std::ranges::any_of(authoredActors,&StationActor::insideStand);
    const bool doorway=doorOpen && !inStand && !s.indoors() && !authoredOnly_ &&
        eye.z>2.6f && eye.z<5.5f && eye.y>.15f && eye.y<3.1f;
    const float streetGain=glm::smoothstep(0.f,1.5f,outsideDistance);
    std::optional<render::WorldEnvironmentLighting> street,doorBounce;
    if(interiorLights || (doorway && streetGain<1.f)) street=lastEnvironment_;
    if(!s.indoors()) {
        cyberpunk::environment::applyStationLights(lastEnvironment_,authoredActors,
            interiorLights?std::optional(roomEye+activeCamera.forward*2.f):std::nullopt);
        if(doorway && street) {
            // Through the doorway keep the same indoor bounce on both sides
            // while the direct spill from the forecourt fades at the jamb.
            doorBounce=lastEnvironment_;
            cyberpunk::environment::applyStationLights(*doorBounce,authoredActors,eye+activeCamera.forward*2.f);
            for(auto& lamp:lastEnvironment_.pointLights) for(auto& c:lamp.intensity) c*=streetGain;
            for(auto& lamp:lastEnvironment_.rectLights) for(auto& c:lamp.radiance) c*=streetGain;
        }
        if((storefrontVisible || doorway) && !interiorLights)
            cyberpunk::environment::applyStorefrontLights(lastEnvironment_,authoredActors,eye,doorway);
    }
    if(rain_) lastEnvironment_=rain_->presentationEnvironment(lastEnvironment_,environment.mistEnabled);
    if(!s.indoors()) {
        lastEnvironment_.exposure*=std::exp2(stationExposureAt(authoredActors,roomEye));
        if(std::ranges::any_of(authoredActors,[](const StationActor& actor) {
            const auto* c=std::get_if<engine::scene::ActorComponents>(&actor.settings);
            return actor.enabled&&c&&c->fog&&c->fog->density>0;
        })) lastEnvironment_.volumetricFogDeferred=true;
    }
    const auto rectControl=calibration_?env::get("PHLOSION_RECT_LIGHT_CALIBRATION").value_or(""):std::string();
    if (!rectControl.empty()) {
        require(rectControl=="diffuse" || rectControl=="specular" || rectControl=="rotated" ||
            rectControl=="back" || rectControl=="off" || rectControl=="shadow", "Unknown rectangle calibration");
        lastEnvironment_={}; lastEnvironment_.enabled=true;
        auto& light=lastEnvironment_.rectLights[0];
        light={{4,4,-3},30,{1.8f,0,0},{0,0,.25f},{4,4,4}};
        if(rectControl=="shadow") light={{4,6,4},30,{.6f,0,0},{0,0,.25f},{120,120,120}};
        if(rectControl=="rotated") {light.halfU={0,0,-1.8f};light.halfV={.25f,0,0};}
        if(rectControl=="back") light.halfV[2]=-.25f;
        if(rectControl=="off") light.radiance={};
    }
    const auto diffuseControl=calibration_?env::get("PHLOSION_DIFFUSE_PROBE_CALIBRATION").value_or(""):std::string();
    if(!diffuseControl.empty()) {lastEnvironment_={};lastEnvironment_.enabled=true;}
    cyberpunk::environment::configureOutskirtPost(renderer,rain_?rain_->profile():nullptr,lastEnvironment_);
    diffuse_.clear(renderer);
    if(!diffuseControl.empty()) {
        require(diffuseControl=="pink"||diffuseControl=="blue"||diffuseControl=="both"||diffuseControl=="off"||
            diffuseControl=="metal"||diffuseControl=="metal-off"||diffuseControl=="blocked"||diffuseControl=="outside","Unknown diffuse calibration");
        render::WorldDiffuseProbeUniforms probe{};
        if(diffuseControl!="off"&&diffuseControl!="metal-off") {
            probe[0]={diffuseControl=="outside"?200.f:-20.f,-1,-20,1};probe[1]={40,20,40,2};probe[2]={2,2,2,0};
            const std::array<float,3> pink{1,.015f,.2f},blue{.012f,.16f,1};
            for(std::size_t i=0;i<8;++i) {
                const auto offset=3+i*render::kDiffuseProbeStride;probe[offset][3]=1;
                for(std::size_t c=0;c<3;++c) probe[offset][c]=
                    ((diffuseControl!="blue"?pink[c]:0)+(diffuseControl!="pink"?blue[c]:0))/.282094792f;
                for(std::size_t face=0;face<6;++face) probe[offset+9+face]=
                    diffuseControl=="blocked"?std::array<float,4>{0,0,0,0}:std::array<float,4>{100,10000,0,0};
            }
        }
        dynamic_cast<render::IWorldDiffuseProbes&>(renderer).setWorldDiffuseProbes(probe);
    }
    // Opaque sky covers the whole offscreen surface, also on reset/resize.
    std::array<IRenderBackend::WorldMeshVertex,4> sky{};
    for(std::size_t i=0;i<4;++i) {
        auto& v=sky[i];v.x=(i==0||i==3)?-1.0f:1.0f;v.y=i<2?-1.0f:1.0f;v.z=1;
        v.r=.035f;v.g=.05f;v.b=.085f;v.a=1;v.nz=1;v.tx=1;
        if (s.indoors()) v.r=v.g=v.b=0;
    }
    static const std::array<std::uint32_t,6> indices{0,1,2,0,2,3};
    static const std::array<unsigned char,4> white{255,255,255,255};
    IRenderBackend::WorldTextureData texture;texture.key="exploration-sky";texture.cacheKey=texture.key;
    texture.rgba=white.data();texture.width=1;texture.height=1;texture.materialMode=0;texture.depthTestEnabled=0;
    const glm::mat4 identity(1);

    if (lastEnvironment_.enabled && atmosphere_) {
        const auto& pose=activeCamera;
        const auto skyVp=reviewMatrix?glm::make_mat4(reviewMatrix):viewProjection(pose,width,height);
        if (!outskirtMode_ || calibrationSkyOnly_) atmosphere_->draw(renderer,scope_,lastEnvironment_,{pose.position.x,pose.position.y,pose.position.z},glm::value_ptr(skyVp),width,height);
    } else {
    require(scopes_->beginWorldResourceScope(scope_),"Sky scope admission failed");
    renderer.drawWorldIndexedMeshTexturedCached("exploration-sky",sky.data(),sky.size(),indices.data(),indices.size(),&texture,glm::value_ptr(identity),width,height);
    require(scopes_->endWorldResourceScope(),"Sky scope close failed");
    }
    if (calibrationSkyOnly_) return;
    GltfSceneDrawOptions options;
    // The editor's overhead layout camera has no perspective depth. Its authoring
    // view must not enter perspective-only temporal/contact/reflection reconstruction.
    const bool perspectiveView=glm::length(glm::vec3(vp[0][3],vp[1][3],vp[2][3]))>1e-6f;
    if(!perspectiveView) { captureMotion=false;invalidateMotionHistory(); }
    if(!captureMotion)lastEnvironment_.volumetricFogDeferred=false;
    const auto sunProjection=vp;
    const bool temporalScene=outskirtMode_ && captureMotion;
    if(temporalScene)render::jitterWorldTemporalProjection(glm::value_ptr(vp),width,height,motionViews_.at(motionView).frame+1);
    std::copy_n(glm::value_ptr(vp),16,options.viewProjectionMatrix.begin()); options.surfaceWidth=width;options.surfaceHeight=height;
    const auto& p=activeCamera;options.cameraPosition={p.position.x,p.position.y,p.position.z};options.cameraTarget={p.lookTarget.x,p.lookTarget.y,p.lookTarget.z};options.cameraForward={p.forward.x,p.forward.y,p.forward.z};options.resourceScope=scope_;
    auto sceneExcluded=atmosphereBackdropNodes_;
    if(outskirt_)appendGltfSceneLodExclusions(*outskirt_,outskirtPose_,options.cameraPosition,
        std::array{.75f,1.f,1.25f,1.5f}.at(cyberpunk::settings::graphicsSettings().geometry),sceneExcluded);
    options.environment=lastEnvironment_;
    // Public color-coded course, using the existing unlit material mode.
    options.materialMode=calibration_ ? 2 : 0;
    if (outskirtMode_) {
        const auto motionObject = [&](const std::string& name) {
            auto [it,inserted]=motionActors_.try_emplace(name,motionActors_.size()+1);
            return it->second;
        };
        if(foliage_&&foliage_->scrubSource()) {
            std::array<cyberpunk::environment::ScrubPlacement,StationLayout::maxProps+StationLayout::maxFoliage> placements;
            std::size_t count=0;
            if(stationLayout) for(const auto& prop:stationLayout->props) {
                if(prop.propKind==StationPropKind::DesertScrub) {
                    placements[count++]={motionObject(prop.id),
                        {prop.position.x,stationLayout->propHeight(prop),prop.position.y},
                        prop.foliage?glm::radians(prop.foliage->yaw):0.f,prop.foliage?prop.foliage->scale:1.f};
                }
            }
            foliage_->setPlacedScrub(std::span(placements).first(count));
        }
        const auto cachedExcluded=cyberpunk::environment::outskirtCachedSceneExclusions(
            *outskirt_,outskirtPose_,atmosphereBackdropNodes_,cyberpunk::settings::graphicsSettings().geometry);
        auto sceneRevision=prepareGltfSceneContentRevision(*outskirt_,outskirtPose_,cachedExcluded);
        if(boundaryRevision_) {
            render::WorldShadowContent hash;
            hash.add(sceneRevision.generation);
            hash.add(boundaryRevision_);
            sceneRevision.generation=hash.value;
        }
        ++framePreparation_[0];
        struct PreparedActor {
            std::shared_ptr<const GltfSceneAsset> asset;
            GltfScenePose pose;
            glm::mat4 placement;
            std::string identity;
            bool player=false,npc=false;
            std::size_t collected=0;
            std::optional<std::size_t> residentSample;
        };
        std::vector<PreparedActor> preparedActors;
        {
            engine::render::RenderPhaseScope preparePhase(renderer,"actor-prepare");
            std::string error;
            if(!authoredOnly_||!actorDraft) {
                const glm::vec3 center = s.player().center;
                const glm::vec3 velocity = s.player().velocity;
                const float speed = glm::length(glm::vec2(velocity.x, velocity.z));
                if (wesLastReset_ < 0) {
                    wesLastReset_ = s.resets();
                } else if (wesLastReset_ != s.resets() || s.ticks() < wesLastTick_) {
                    wesMachine_.reset();
                    wesFrame_ = {};
                    wesFacingRadians_ = 0.0f;
                    wesCyclePhase_ = 0.0f;
                    wesLastReset_ = s.resets();
                    wesLastTick_ = s.ticks();
                }
                if (wesFrame_.state.empty() || s.ticks() != wesLastTick_) {
                    const int elapsedTicks = std::max(0, s.ticks() - wesLastTick_);
                    if (faceMovement_) {
                        const auto* encounter = s.encounterScene();
                        const float amount = cyberpunk::field::outskirtAnimationAmount(speed, s.requestedMotionAmount(),
                            encounter->player.controller.walkSpeed, encounter->player.controller.runSpeed);
                        const float walkDuration = wes_->animations[wesClips_.walk].durationSec;
                        const float runDuration = wes_->animations[wesClips_.run].durationSec;
                        const float runWeight = std::clamp(amount - 1.0f, 0.0f, 1.0f);
                        wesCyclePhase_ += elapsedTicks * cyberpunk::field::fixedDelta *
                            ((1.0f - runWeight) / walkDuration + runWeight / runDuration);
                        wesFrame_.pose = cyberpunk::field::outskirtLocomotionPose(amount, wesCyclePhase_,
                            wes_->animations[wesClips_.idle].durationSec, walkDuration, runDuration, wesClips_);
                        wesFrame_.state = amount < .4f ? "idle" : amount <= 1.0f ? "walk" : "run";
                        wesFrame_.transitioning = wesFrame_.pose.targetClipIndex >= 0 &&
                            wesFrame_.pose.crossfadeWeight > 0.0f && wesFrame_.pose.crossfadeWeight < 1.0f;
                    } else {
                        require(wesMachine_.setNumber("speed", speed, &error), error);
                        require(wesMachine_.advance(elapsedTicks * cyberpunk::field::fixedDelta, wesFrame_, &error), error);
                    }
                    wesLastTick_ = s.ticks();
                }
                GltfScenePose pose;
                require(sampleGltfSceneBlendedPose(wes_, wesFrame_.pose, pose, &error), error);
                ++framePreparation_[1];
                if (faceMovement_) wesFacingRadians_ = s.playerFacing();
                const auto* encounter=s.encounterScene();
                const float capsuleHalfHeight=encounter?encounter->player.capsuleHalfHeight:.9f;
                const glm::mat4 placement = glm::translate(glm::mat4(1),
                    glm::vec3(center.x, center.y - capsuleHalfHeight, center.z)) *
                    glm::rotate(glm::mat4(1), faceMovement_ ? wesFacingRadians_ : 0.0f,
                                glm::vec3(0, 1, 0));
                if (wesCloth_ || wesHairWind_) {
                    const auto air = s.indoors() || !lastEnvironment_.sharedWind ? glm::vec2(0.f) :
                        wind_.characterWind(lastEnvironment_.wind, center + glm::vec3(0.f, .35f, 0.f));
                    if (wesCloth_) {
                        cyberpunk::battle::presentation::BattlePerformance trace("field-cloth", s.ticks());
                        wesCloth_->apply(pose, placement, s.ticks(), s.resets(), s.indoors(), air);
                    }
                    if (wesHairWind_) {
                        cyberpunk::battle::presentation::BattlePerformance trace("field-hair-wind", s.ticks());
                        wesHairWind_->apply(pose, placement, s.ticks(), s.resets(), s.indoors(),
                                            air, lastEnvironment_.wind.seconds);
                    }
                }
                preparedActors.push_back({wes_,std::move(pose),placement,"wes",true,false});
                if (s.indoors() || (showRoom && s.encounterScene() && s.encounterScene()->standResidents)) {
                    const auto& residents = s.interior()->definition().residents;
                    const float seconds = s.ticks()*cyberpunk::field::fixedDelta;
                    std::map<std::tuple<std::shared_ptr<const GltfSceneAsset>,int,float>,std::size_t> samples;
                    for (std::size_t i=0; i<residents.size(); ++i) {
                        const auto& actor = residents[i];
                        auto position = actor.position;
                        float offset = 0;
                        float yaw = actor.yaw;
                        if (!s.indoors()) {
                            const auto* residentPlacement = actor.stationPlacement(authoredActors);
                            if (!residentPlacement || !residentPlacement->enabled) continue;
                            offset = residentPlacement->idleOffsetSeconds;
                            position = residentPlacement->position;
                            const auto* c = std::get_if<engine::scene::ActorComponents>(&residentPlacement->settings);
                            if (c && c->marker) yaw = glm::radians(c->marker->yaw);
                        }
                        const auto transform = glm::translate(glm::mat4(1),position) *
                            glm::rotate(glm::mat4(1),yaw,glm::vec3(0,1,0)) * glm::scale(glm::mat4(1),glm::vec3(actor.scale));
                        // Only equal animation times can share an unplaced pose.
                        // Placement, culling and motion history stay per actor.
                        const float sampleTime = seconds + offset;
                        const auto [sample, first]=samples.try_emplace(
                            std::tuple{residents_[i],actor.clip,sampleTime},preparedActors.size());
                        GltfScenePose actorPose;
                        if(first) {
                            require(sampleGltfScenePose(residents_[i],sampleTime,actor.clip,actorPose,&error),error);
                            ++framePreparation_[1];
                        }
                        preparedActors.push_back({residents_[i],std::move(actorPose),transform,"resident/"+actor.id});
                        preparedActors.back().residentSample=sample->second;
                        residentFrame_.push_back({{"id",actor.id},{"clip",actor.clip},{"animation",actor.animation},
                            {"sample_seconds",sampleTime},{"position",{position.x,position.y,position.z}}});
                    }
                }
            }
            if (willie_ && !s.indoors() && !authoredOnly_) {
                GltfScenePose williePose;
                require(sampleGltfScenePose(willie_, s.ticks() * cyberpunk::field::fixedDelta,
                                            willieIdleClip_, williePose, &error), error);
                ++framePreparation_[1];
                const glm::vec3 npc = s.npc().center;
                const glm::mat4 williePlacement = glm::translate(glm::mat4(1),
                    glm::vec3(npc.x, npc.y - s.encounterScene()->willie.capsuleHalfHeight, npc.z)) *
                    glm::rotate(glm::mat4(1), willieYawRadians_, glm::vec3(0, 1, 0));
                preparedActors.push_back({willie_,std::move(williePose),williePlacement,"willie",false,true});
            }
            if(!s.indoors()) for(const auto& actor:authoredActors) {
                const auto* c=std::get_if<engine::scene::ActorComponents>(&actor.settings);
                if(!actor.enabled||!c||!c->character||((!authoredOnly_||!actorDraft)&&s.encounterScene()&&actor.id==s.encounterScene()->placedPlayerPawn)) continue;
                const auto& character=*c->character;
                const bool willie=character.model=="willie";
                const auto& asset=willie?willie_:wes_;
                if(!asset) continue;
                const auto clip=willie?willieIdleClip_:wesClips_.idle;
                GltfScenePose idlePose;
                require(sampleGltfScenePose(asset,s.ticks()*cyberpunk::field::fixedDelta,clip,idlePose,&error),error);
                ++framePreparation_[1];
                const auto characterPlacement=glm::translate(glm::mat4(1),actor.position)*
                    glm::rotate(glm::mat4(1),glm::radians(character.yaw),glm::vec3(0,1,0));
                preparedActors.push_back({asset,std::move(idlePose),characterPlacement,actor.id,false,true});
            }
            if (s.story() && !s.indoors()) {
                const auto frames = s.story()->actors();
                glm::mat4 truckMotion(1);
                // The authored actor order is validated here: attach both seated
                // characters to the same animated truck root that moves its sack.
                const auto prepareActor = [&](const cyberpunk::field::StoryActorFrame& actor) {
                    const auto& asset = storyAssets_.at(actor.actor);
                    const float duration = asset->animations[actor.clip].durationSec;
                    const float seconds = actor.loop ? actor.clipSeconds :
                        std::min(actor.clipSeconds, std::max(0.0f, duration - .00001f));
                    GltfScenePose actorPose;
                    require(sampleGltfScenePose(asset, seconds, actor.clip, actorPose, &error), error);
                    ++framePreparation_[1];
                    glm::mat4 transform = glm::translate(glm::mat4(1), actor.position) *
                        glm::rotate(glm::mat4(1), actor.yaw, glm::vec3(0,1,0));
                    if (actor.attached) transform = truckMotion * transform;
                    if (actor.actor == "truck")
                        truckMotion = transform * actorPose.global[truckMotionNode_] * truckBindInverse_;
                    const glm::vec3 anchor(actor.actor == "truck" ? truckMotion[3] : transform[3]);
                    storyFrame_.push_back({{"id", actor.actor}, {"clip", actor.clip},
                        {"sample_seconds", seconds}, {"anchor", {anchor.x, anchor.y, anchor.z}},
                        {"visible", actor.visible}, {"attached", actor.attached}});
                    if (!actor.visible) return;
                    preparedActors.push_back({asset,std::move(actorPose),transform,"story/"+actor.actor});
                };
                for (const auto& actor : frames) if (actor.actor == "truck") prepareActor(actor);
                for (const auto& actor : frames) if (actor.actor != "truck") prepareActor(actor);
            }
        }
        GltfSceneViewFamily family(&collectionScheduler_);
        std::size_t collectedField=0;
        std::optional<std::size_t> collectedLandscape;
        // Own the factor arrays until both the opaque requests and sorted glass
        // have been submitted. Only placements with slot overrides allocate.
        std::vector<std::vector<std::array<float,4>>> materialColors;
        struct PreparedStationProp {
            std::size_t collected=0;
            std::uint64_t motion=0;
            std::string_view instanceAsset;
            const StationImport* imported=nullptr;
            bool smallDetail=false;
            bool pendant=false;
            const StationAssemblyPart* asset=nullptr;
            std::array<float,16> placement{};
            std::array<float,4> tint{1,1,1,1};
            int material=-1;
            std::array<std::array<float,3>,3> emission{};
            std::span<const std::array<float,4>> colors{};
            std::size_t emissionCount=0;
            std::vector<GltfMaterialOverride> overrides;
        };
        const auto bindMaterials=[&](PreparedStationProp& prop,std::string_view id,const StationActor& actor) {
            const auto* target=stationImport(id);
            if(!target) return;
            for(const auto& [slot,binding]:actor.materialOverrides) {
                const auto* source=stationImport(binding.source);
                if(!stationMaterialActive(id,*target,slot,binding,source) ||
                   !stationMaterialEditable(id,*prop.imported,slot)) continue;
                prop.overrides.push_back({slot,source->asset,binding.sourceSlot,
                    binding.baseColorOnly?GltfMaterialPart::BaseColorMap:GltfMaterialPart::Material});
            }
        };
        struct ClearSurface {
            const StationImport* model;
            std::array<float,16> placement;
            std::array<float,4> tint;
            float depth;
            std::span<const std::array<float,4>> colors;
        };
        // Both sides of the thin glass are visible through the case.
        constexpr float sodaOpacity=.58f;
        auto bottleParts=[&](std::string_view id,const StationImport& bottle) -> const BottleLayers& {
            const auto& key=bottle.asset->sourceIdentity;
            const auto found=bottleLayers_.find(key);
            if(found!=bottleLayers_.end()) return found->second;
            const bool remedy=isStandRemedy(id);
            BottleLayers parts{bottleLayer(bottle,false,remedy),bottleLayer(bottle,true,remedy)};
            return bottleLayers_.emplace(key,std::move(parts)).first->second;
        };
        std::vector<ClearSurface> glass;
        auto addGlass=[&](const StationImport& model,const PreparedStationProp& prop,float opacity=1.f) {
            const auto center=glm::vec3(glm::make_mat4(prop.placement.data())*glm::vec4((model.minimum+model.maximum)*.5f,1));
            glass.push_back({&model,prop.placement,prop.tint,glm::dot(center-eye,activeCamera.forward),prop.colors});
            glass.back().tint[3]*=opacity;
        };
        std::vector<PreparedStationProp> preparedProps;
        std::unordered_map<std::string_view,glm::vec4> fixtureGlow;
        if(showRoom && !s.indoors()) for(const auto& light:authoredActors) {
            // Some stock shelves share a lens across both doors.
            if(const auto rgb=cyberpunk::environment::standLampEmission(light))
                fixtureGlow.try_emplace(light.attachedTo,glm::vec4(0)).first->second+=glm::vec4(*rgb,1);
        }
        preparedProps.reserve(authoredActors.size());
        {
            engine::render::RenderPhaseScope phase(renderer,"scene-collect");
            collectionScheduler_.collectIndependent([&] {
            std::string error;
            if(!authoredOnly_) require(family.collect(s.indoors()?interiorAsset_:outskirt_,
                s.indoors()?interiorPose_:outskirtPose_,options.instanceTransform,collectedField,&error),error);
            if(landscapeAsset_) {
                GltfScenePose pose;
                require(sampleGltfScenePose(landscapeAsset_,0,kBindPoseClip,pose,&error),error);
                collectedLandscape.emplace();
                require(family.collect(landscapeAsset_,pose,options.instanceTransform,*collectedLandscape,&error),error);
            }
            for(auto& actor:preparedActors) {
                std::array<float,16> placement;
                std::copy_n(glm::value_ptr(actor.placement),16,placement.begin());
                const auto& pose=actor.residentSample ? preparedActors[*actor.residentSample].pose : actor.pose;
                require(family.collect(actor.asset,pose,placement,actor.collected,&error),error);
            }
            if(!s.indoors()&&stationLayout) {
                for(const auto& prop:stationLayout->props) {
                    if(prop.propKind==StationPropKind::MarkerPost) continue;
                    const auto* asset=stationAssetPart(stationPropAssetId(prop.propKind));
                    if(!asset) continue;
                    PreparedStationProp prepared{.motion=motionObject(prop.id),.asset=asset};
                    auto placement=glm::translate(glm::mat4(1),
                        glm::vec3(prop.position.x,stationLayout->propHeight(prop),prop.position.y));
                    if(prop.foliage) {
                        placement=glm::rotate(placement,glm::radians(prop.foliage->yaw),glm::vec3(0,1,0));
                        placement=glm::scale(placement,glm::vec3(prop.foliage->scale));
                    }
                    placement=glm::translate(placement,-asset->origin);
                    std::copy_n(glm::value_ptr(placement),16,prepared.placement.begin());
                    require(family.collect(outskirt_,outskirtPose_,prepared.placement,prepared.collected,&error),error);
                    preparedProps.push_back(std::move(prepared));
                }
            }
            // All placements of a static asset sample the same immutable bind pose.
            std::unordered_map<const GltfSceneAsset*,GltfScenePose> bindPoses;
            const bool playStock=!actorDraft && !reviewCamera && !boundaryDraft;
            struct CaseGroup {
                std::vector<glm::mat4> placements;
                FreezerTints tints;
                const StationActor* first=nullptr;
                float pixels=0;
            };
            std::map<std::tuple<std::string_view,std::string_view,std::string>,CaseGroup> drinks;
            std::size_t drinkBytes=0;
            std::set<std::uint64_t> nextSmall;
            auto selectStock=[&](std::uint64_t motion,const StationImport& full,const StationImport* small,
                                 float pixels,std::size_t count) {
                const bool reduced=small && useSmallStock(pixels,smallStock_.contains(motion));
                if(reduced) nextSmall.insert(motion);
                (reduced?stockStats_.reduced:stockStats_.full)+=count;
                stockStats_.fullTriangles+=count*(full.asset->stats.indexCount/3);
                stockStats_.triangles+=count*((reduced?small:&full)->asset->stats.indexCount/3);
                return reduced;
            };
            std::optional<glm::mat4> panel;
            if(playStock && showRoom) {
                const auto island=std::ranges::find(authoredActors,"actor/stand-market-island",&StationActor::id);
                if(island!=authoredActors.end() && island->enabled && isStationStaticGeometry(*island)) {
                    const auto& mesh=*std::get<engine::scene::ActorComponents>(island->settings).mesh;
                    const auto* model=stationImport(mesh.asset);
                    // Only this cooked revision has the verified continuous backing.
                    if(model && model->asset->sourceIdentity==marketPanelRevision) {
                        panel=glm::inverse(glm::translate(glm::mat4(1),island->position)*
                            glm::mat4_cast(engine::scene::staticMeshRotation(mesh,0.f))*
                            glm::scale(glm::mat4(1),glm::vec3(mesh.scale))*
                            glm::translate(glm::mat4(1),-stationImportOrigin(*model)));
                    }
                }
            }
            if(!s.indoors()) for(const auto& actor:authoredActors) {
                const auto* components=std::get_if<engine::scene::ActorComponents>(&actor.settings);
                if(!actor.enabled||!components||!components->mesh) continue;
                if(actor.insideStand && !showRoom) continue;
                const auto& mesh=*components->mesh;
                const auto* imported=stationImport(mesh.asset);
                const auto* asset=imported?nullptr:stationAssetPart(mesh.asset);
                const auto primitive=imported?nullptr:primitiveSceneAsset(mesh.asset);
                const auto& standalone = imported ? imported->asset : primitive;
                if (!asset && !standalone) continue;
                PreparedStationProp prepared{.motion=motionObject(actor.id),.asset=asset,.tint={mesh.tint.r,mesh.tint.g,mesh.tint.b,1},
                    .material=standalone?-1:resolveStationMaterial(*outskirt_,mesh.material)};
                if(imported) {
                    prepared.imported=imported;
                    if(!mesh.solid && isStationStaticGeometry(actor)) prepared.instanceAsset=mesh.asset;
                }
                auto origin=asset?asset->origin:glm::vec3(0);
                if (imported) origin = stationImportOrigin(*imported, components->hinge.has_value());
                if(asset&&components->hinge) origin={asset->minimum.x,asset->minimum.y,asset->origin.z};
                const auto hinge=components->hinge?s.placedActors().hingeAngle(actor.id):0.f;
                const auto placement=glm::translate(glm::mat4(1),actor.position)*
                    glm::mat4_cast(engine::scene::staticMeshRotation(mesh,hinge))*
                    glm::scale(glm::mat4(1),primitive?engine::scene::primitiveMeshDimensions(mesh):glm::vec3(mesh.scale))*
                    glm::translate(glm::mat4(1),-origin);
                // Small, non-solid shelf stock uses the shelf's shadow. Only collect
                // visible items for the primary view. Probe captures use the shell.
                if(actor.insideStand && imported && !prepared.instanceAsset.empty() &&
                   glm::length(imported->maximum-imported->minimum)*mesh.scale<=.5f) {
                    const auto lod=stockLods_.find(mesh.asset);
                    const auto* small=playStock && lod!=stockLods_.end()?&lod->second:nullptr;
                    const bool visible=stationDetailVisible(*imported,vp*placement) &&
                        (!windowOnly || stationDetailVisible(*imported,windowClip*placement));
                    // Keep complete case membership stable. Cull and select a single
                    // level for the group using its largest visible bottle.
                    const auto bytes=standalone->stats.retainedGeometryBytes+
                        (small?small->asset->stats.retainedGeometryBytes:0);
                    if(playStock && bytes<=freezerGeometryBudget-drinkBytes && isFreezerDrink(mesh.asset)) {
                        auto& group=drinks[{mesh.asset,actor.attachedTo,stationMaterialKey(actor)}];
                        if(!group.first) group.first=&actor;
                        collectFreezerTints(group.tints,group.placements.size(),*imported,mesh.tint,actor);
                        group.placements.push_back(placement);
                        if(visible) group.pixels=std::max(group.pixels,stockPixels(*imported,sunProjection*placement,width,height));
                        drinkBytes+=bytes;
                        continue;
                    }
                    if(!visible) continue;
                    if(isStandStock(mesh.asset)) {
                        if(panel && actor.attachedTo=="actor/stand-market-island" &&
                           behindMarketPanel(glm::vec3(*panel*glm::vec4(eye,1)),*imported,*panel*placement)) {
                            ++stockStats_.hidden;
                            continue;
                        }
                        if(selectStock(prepared.motion,*imported,small,
                            stockPixels(*imported,sunProjection*placement,width,height),1)) {
                            imported=small;
                            prepared.imported=small;
                        }
                    }
                    prepared.smallDetail=true;
                }
                std::copy_n(glm::value_ptr(placement),16,prepared.placement.begin());
                if(imported) {
                    if(!actor.materialOverrides.empty()) bindMaterials(prepared,mesh.asset,actor);
                    if(!actor.slotTints.empty())
                        prepared.colors=materialColors.emplace_back(stationMaterialColors(*imported,actor));
                    const bool window=mesh.asset.ends_with("/stand-window-glass.phlo");
                    const bool fridge=mesh.asset.ends_with("/stand-freezer-glazing.phlo");
                    const bool film=mesh.asset.ends_with("-six-pack-wrap.phlo");
                    const bool smudge=mesh.asset.ends_with("/stand-glass-smudges.phlo");
                    if(window || fridge || film || smudge) {
                        if(!stationDetailVisible(*imported,vp*placement)) continue;
                        const auto center=glm::vec3(placement*glm::vec4((imported->minimum+imported->maximum)*.5f,1));
                        const auto normal=glm::normalize(glm::vec3(placement[fridge?2:0]));
                        const float facing=std::abs(glm::dot(eye-center,normal))/std::max(.001f,glm::distance(eye,center));
                        const float edge=std::pow(std::max(0.f,1.f-facing),4.f);
                        // The frost and fingerprints carry their own opacity maps.
                        if(window) prepared.tint[3]=.13f+.38f*edge;
                        else if(fridge) prepared.tint[3]=.51f+.43f*edge;
                        else prepared.tint[3]=film?.16f:.2f;
                        addGlass(*imported,prepared);
                        continue;
                    }
                }
                if(imported && actor.insideStand) {
                    const bool soda=mesh.asset.ends_with(sodaPath);
                    if(soda || isStandRemedy(mesh.asset)) {
                        const auto& parts=bottleParts(mesh.asset,*imported);
                        addGlass(parts.glass,prepared,soda?sodaOpacity:1.f);
                        prepared.imported=&parts.body;
                    }
                    const auto glow=fixtureGlow.find(actor.id);
                    prepared.pendant=mesh.asset.find("/stand-bar-pendant")!=std::string::npos;
                    // Keep the housing dark. The lens or bulb is the last slot.
                    if(glow!=fixtureGlow.end() &&
                       (prepared.pendant || mesh.asset.find("/stand-cooler-light-strip-")!=std::string::npos ||
                        mesh.asset.ends_with("/stand-freezer-corner-lamp.phlo"))) {
                        prepared.emissionCount=standalone->materials.size();
                        require(prepared.emissionCount>0 && prepared.emissionCount<=prepared.emission.size(),
                            "Unexpected lamp material layout");
                        const auto rgb=glm::vec3(glow->second)/glow->second.w;
                        prepared.emission[prepared.emissionCount-1]={rgb.x,rgb.y,rgb.z};
                        if(prepared.pendant && prepared.emissionCount==3) {
                            // The inner brass reflector catches some of the bulb light.
                            prepared.emission[1]={rgb.x*.046f,rgb.y*.037f,rgb.z*.024f};
                        }
                    } else if(mesh.asset.ends_with("/counter1m.phlo") || mesh.asset.ends_with("/counter2m.phlo")) {
                        // Warm the emissive rail without tinting the painted counter.
                        prepared.emissionCount=1;
                        const auto rgb=glow==fixtureGlow.end()?glm::vec3(1.15f,.39f,.14f):
                            glm::vec3(glow->second)/glow->second.w;
                        prepared.emission[0]={rgb.x,rgb.y,rgb.z};
                    }
                }
                if (standalone) {
                    const auto& visible=prepared.imported?prepared.imported->asset:standalone;
                    auto [entry,added]=bindPoses.try_emplace(visible.get());
                    if(added) require(sampleGltfScenePose(visible,0,kBindPoseClip,entry->second,&error),error);
                    require(family.collect(visible,entry->second,prepared.placement,prepared.collected,&error),error);
                } else {
                    require(family.collect(outskirt_,outskirtPose_,prepared.placement,prepared.collected,&error),error);
                }
                preparedProps.push_back(std::move(prepared));
            }
            // Drop obsolete partitions after an edit. A hidden case alone
            // must not evict its two cached levels.
            if(playStock && showRoom && !s.indoors())
                std::erase_if(freezerStock_,[&](const auto& old){return !drinks.contains(old.first);});
            for(auto& [key,group]:drinks) {
                if(group.pixels<=0.f) continue;
                const auto& [id,caseName,materials]=key;
                const auto& full=*stationImport(id);
                const auto lod=stockLods_.find(id);
                const auto* small=lod!=stockLods_.end()?&lod->second:nullptr;
                auto& levels=freezerStock_[FreezerKey(id,caseName,materials)];
                const auto motion=motionObject(std::string(id)+"#"+std::string(caseName)+materials);
                const bool reduced=selectStock(motion,full,small,group.pixels,group.placements.size());
                auto& stock=levels[reduced];
                if(stock.placements!=group.placements||stock.tints!=group.tints) {
                    const auto& drink=reduced?*small:full;
                    if(id.ends_with(sodaPath)) {
                        const auto& parts=bottleParts(id,drink);
                        stock.combined=prepareFreezerStock(parts.body,group.placements,group.tints);
                        stock.transparent=prepareFreezerStock(parts.glass,group.placements,group.tints);
                    } else stock.combined=prepareFreezerStock(drink,group.placements,group.tints);
                    stock.tints=std::move(group.tints);
                    stock.placements=std::move(group.placements);
                }
                const auto& batch=stock.combined;
                PreparedStationProp prepared{.motion=motion,.imported=&batch,.smallDetail=true};
                if(!materials.empty()) bindMaterials(prepared,id,*group.first);
                prepared.placement=options.instanceTransform;
                if(stock.transparent.asset) addGlass(stock.transparent,prepared,sodaOpacity);
                GltfScenePose pose;
                require(sampleGltfScenePose(batch.asset,0,kBindPoseClip,pose,&error),error);
                require(family.collect(batch.asset,pose,prepared.placement,prepared.collected,&error),error);
                preparedProps.push_back(std::move(prepared));
            }
            if(playStock) smallStock_=std::move(nextSmall);
            // Group consecutive imported decorations for rendering only. Preserve
            // actor IDs, the saved scene order and all other submission boundaries.
            for (auto first=preparedProps.begin();first!=preparedProps.end();) {
                if (first->instanceAsset.empty()) { ++first; continue; }
                auto last=std::find_if(first,preparedProps.end(),[](const auto& p){return p.instanceAsset.empty();});
                std::stable_sort(first,last,[](const auto& a,const auto& b){return a.instanceAsset<b.instanceAsset;});
                first=last;
            }
            }, !s.indoors() && foliage_ ? std::function<void()>([&]{foliage_->collect(lastEnvironment_);}) :
                std::function<void()>{});
        }
        const auto baseOptions = options;
        std::span<const std::uint8_t> playerLodLevels;
        const auto player = std::ranges::find_if(preparedActors, [](const auto& actor) { return actor.player; });
        if (player != preparedActors.end() && !player->asset->lodGroups.empty()) {
            auto& lod = reviewCamera ? reviewPlayerLod_ : fieldPlayerLod_;
            playerLodLevels = lod.updateForView(*player->asset, player->pose, player->placement, baseOptions);
        }
        { GltfSceneDrawStats stats;std::string error;
        if (interiorAsset_ && !interiorPrepared_) {
            auto prepare = baseOptions;
            prepare.prewarmOnly = true;
            prepare.environment = {};
            prepare.materialMode = 240;
            require(drawGltfSceneAsset(renderer,*interiorAsset_,interiorPose_,prepare,stats,&error),error);
            prepare.materialMode = 2;
            for (const auto& resident : residents_) {
                GltfScenePose bind;
                require(sampleGltfScenePose(resident,0,kBindPoseClip,bind,&error),error);
                require(drawGltfSceneAsset(renderer,*resident,bind,prepare,stats,&error),error);
            }
            interiorPrepared_ = true;
        }
        }
    using GeometryKey=std::tuple<int,render::WorldShadowCasters,bool,bool,std::array<float,16>>;
    struct PlannedGeometry { GeometryKey key;GltfSceneDrawOptions options;std::size_t view;
        std::vector<std::array<float,3>> emission;
        std::optional<std::size_t> playerRequest; };
    std::vector<PlannedGeometry> plannedGeometry;
    const auto geometryKey=[&](bool shadow,const float* matrix,const render::WorldPlanarReflectionView* reflection,
        render::WorldShadowCasters casters,bool screen,const render::WorldLocalReflectionFace* local,bool probe) {
        auto projection=baseOptions.viewProjectionMatrix;
        if(matrix)std::copy_n(matrix,16,projection.begin());
        else if(reflection)projection=reflection->viewProjection;
        else if(local)projection=local->viewProjection;
        return GeometryKey{shadow?1:reflection?2:local?3:0,casters,screen,probe,projection};
    };
        auto importScope=[&] {
            if(!importsScope_) {
                // Allow for repeated material bindings and mip chains across objects.
                importsScope_=scopes_->createWorldResourceScope(384ull*1024*1024);
                require(importsScope_!=0,"Could not create the imported mesh scope");
            }
            return importsScope_;
        };
        std::vector<GltfSceneViewRequest> requests;
        requests.reserve(preparedProps.size()+preparedActors.size()+2);
        auto planGeometry = [&](bool shadowPass, const float* shadowMatrix = nullptr, const render::WorldPlanarReflectionView* reflection = nullptr,
                                render::WorldShadowCasters casters = render::WorldShadowCasters::All, bool screenSource=false, const render::WorldLocalReflectionFace* localFace=nullptr, render::WorldMotionHistory* motion=nullptr,bool probeCapture=false) {
        (void)motion;
    auto options = baseOptions;
        options.motionHistory=nullptr;
        options.motionObject=motionObject(s.indoors()?"interior":"outskirt");
        if(localFace)cyberpunk::environment::applyOutskirtReflectionView(options,*localFace);
        if (reflection) {
            options.viewProjectionMatrix=reflection->viewProjection;
            options.cullingViewProjection=reflection->viewProjection;
            options.cameraPosition=reflection->cameraPosition;
            options.cameraTarget[1]=2*reflection->height-options.cameraTarget[1];
            options.cameraForward[1]=-options.cameraForward[1];
            options.surfaceWidth=reflection->width; options.surfaceHeight=reflection->heightPixels;
        }
        std::string error;
        options.materialMode = s.indoors() ? 240 : 2;
        if (shadowMatrix && !engine::env::flagEnabled("PHLOSION_DISABLE_SHADOW_CULLING")) {
            options.cullingViewProjection.emplace();
            std::copy_n(shadowMatrix,16,options.cullingViewProjection->begin());
        }
        if (lastEnvironment_.enabled) options.excludedNodes = (shadowPass || localFace) ? cachedExcluded : sceneExcluded;
        if (surfaces_) options.environment=surfaces_->materialEnvironment(lastEnvironment_);
        if (!s.indoors()) options.emissiveFactors=fixtures_.update(lastEnvironment_,
            cyberpunk::environment::outskirtFixturePreviewEnabled(rain_ ? rain_->profile() : nullptr),reflection!=nullptr || screenSource || localFace);
        if(probeCapture){options.emissiveFactors=fixtures_.probeEmission();options.probeEmissionChannels=fixtures_.probeChannels();}
        const bool hasStatic=casters!=render::WorldShadowCasters::Dynamic;
        requests.clear();
        std::optional<std::size_t> playerRequest;
        if (hasStatic && !authoredOnly_) {
            auto fieldOptions = options;
            if (!s.indoors() && !shadowPass && !reflection && !localFace && !screenSource) {
                fieldOptions.cullingViewProjection = fieldOptions.viewProjectionMatrix;
                fieldOptions.retainCulledMotion = true;
            }
            requests.push_back({collectedField, fieldOptions});
        }
        if(casters!=render::WorldShadowCasters::Static) {
            if(collectedLandscape) {
                auto landscapeOptions=options;
                landscapeOptions.resourceScope=landscapeScope_;
                landscapeOptions.excludedNodes={};
                landscapeOptions.emissiveFactors={};
                landscapeOptions.baseColorFactors={};
                landscapeOptions.probeEmissionChannels={};
                landscapeOptions.motionObject=motionObject("authored-landscape");
                requests.push_back({*collectedLandscape,landscapeOptions});
            }
            // Reject complete rigid imports before allocating per-view draw options.
            // Keep potential off-screen casters for the relevant light frustum.
            const auto clip=shadowPass ? options.cullingViewProjection :
                std::optional(options.viewProjectionMatrix);
            for(const auto& prop:preparedProps) {
                // Pendant lights sit inside their bulb mesh. The combined fixture
                // must not occlude its own cone when assigned a shadow map.
                if(shadowPass && (prop.smallDetail || prop.pendant)) continue;
                if(!prop.smallDetail && clip && prop.imported &&
                    !stationDetailVisible(*prop.imported,glm::make_mat4(clip->data())*glm::make_mat4(prop.placement.data()))) continue;
                auto& propOptions=requests.emplace_back(prop.collected,options,!prop.instanceAsset.empty()).options;
                if(prop.imported) {
                    // The authored room streams in separately from the exterior and weather.
                    propOptions.resourceScope=importScope();
                }
                if(prop.asset) propOptions.excludedNodes=prop.asset->excludedNodes;
                else {
                    propOptions.excludedNodes={};
                    propOptions.emissiveFactors=std::span(prop.emission).first(prop.emissionCount);
                    propOptions.baseColorFactors=prop.colors;
                    propOptions.probeEmissionChannels={};
                }
                propOptions.materialOverrides=prop.overrides;
                propOptions.motionObject=prop.motion;
                propOptions.tint=prop.tint;
                propOptions.opaqueMaterialOverride=prop.material;
                propOptions.instanceTransform=prop.placement;
            }
            auto actorOptions=options;
            actorOptions.temporalMaterial=render::WorldTemporalMaterial::Character;
            actorOptions.cullSkinnedShadow=shadowPass && shadowMatrix;
            if(!actorOptions.cullSkinnedShadow)actorOptions.cullingViewProjection.reset();
            actorOptions.excludedNodes={};actorOptions.emissiveFactors={};
            actorOptions.environment=lastEnvironment_;actorOptions.materialMode=2;
            for(const auto& actor:preparedActors) {
                if(actor.npc && localFace && env::flagEnabled("PHLOSION_EXPLORATION_AUTOMATION") &&
                   env::flagEnabled("PHLOSION_DISABLE_LOCAL_REFLECTED_NPC"))continue;
                if(actor.player && reflection && env::flagEnabled("PHLOSION_EXPLORATION_AUTOMATION") &&
                   env::flagEnabled("PHLOSION_DISABLE_REFLECTED_PLAYER"))continue;
                actorOptions.motionObject=motionObject(actor.identity);
                // A single primary-camera choice feeds color, motion and auxiliary passes.
                actorOptions.skinnedLodCamera=actor.asset->lodGroups.empty() ? std::nullopt :
                    std::optional{baseOptions.cameraPosition};
                actorOptions.skinnedLodLevels = actor.player ? playerLodLevels : std::span<const std::uint8_t>{};
                if (actor.player) playerRequest = requests.size();
                std::copy_n(glm::value_ptr(actor.placement),16,actorOptions.instanceTransform.begin());
                auto& request=requests.emplace_back(actor.collected,actorOptions);
                if(actor.residentSample && !shadowPass && !reflection && !localFace && !screenSource && !probeCapture) {
                    request.options.cullToViewWithMotion();
                }
            }
        }
        std::size_t id;
    require(family.planView(requests,id,&error),error);
    PlannedGeometry planned{geometryKey(shadowPass,shadowMatrix,reflection,casters,screenSource,localFace,probeCapture),
        options,id,{},playerRequest};
    planned.emission.assign(options.emissiveFactors.begin(),options.emissiveFactors.end());
    planned.options.emissiveFactors={};
    plannedGeometry.push_back(std::move(planned));
    };
    auto drawGeometry = [&](bool shadowPass, const float* shadowMatrix = nullptr,
                            const render::WorldPlanarReflectionView* reflection = nullptr,
                            render::WorldShadowCasters casters = render::WorldShadowCasters::All,
                            bool screenSource=false, const render::WorldLocalReflectionFace* localFace=nullptr,
                            render::WorldMotionHistory* motion=nullptr, bool probeCapture=false) {
        engine::render::WorldViewSubmission submission(renderer);
        const auto key=geometryKey(shadowPass,shadowMatrix,reflection,casters,screenSource,localFace,probeCapture);
        const auto found=std::find_if(plannedGeometry.begin(),plannedGeometry.end(),[&](const auto& p){return p.key==key;});
        require(found!=plannedGeometry.end(),"Unplanned scene geometry view");
        auto options=found->options;
        options.emissiveFactors=found->emission;
        options.motionHistory=motion;
        const bool drawStatic=casters!=render::WorldShadowCasters::Dynamic && !authoredOnly_;
        const auto collectedView=family.plannedView(found->view);
        GltfSceneDrawStats stats;
        std::string error;
        const auto drawEnvironment=[&] {
            if(!drawStatic) return;
            engine::render::RenderCpuPhaseScope phase(renderer,"static-geometry");
            require(collectedView.drawWithMotion(renderer,0,motion,stats,&error),error);
        };

        // Write foreground depth first in the primary opaque pass. Keep the
        // shell ahead of props outside, where reordering changes the doorway trim.
        const bool playerFirst=motion && temporalScene && found->playerRequest && !authoredOnly_ && !s.indoors();
        const bool roomLast=playerFirst && interiorLights;
        if(playerFirst) {
            engine::render::RenderCpuPhaseScope phase(renderer,"actors");
            require(collectedView.drawWithMotion(renderer,*found->playerRequest,motion,stats,&error),error);
            playerSurfaceTriangles_=stats.triangles;
            ++framePreparation_[2];
        }
        if(!roomLast) drawEnvironment();
        if(casters==render::WorldShadowCasters::Static && !localFace) return;
        options.cullingViewProjection.reset();
        {
            engine::render::RenderCpuPhaseScope phase(renderer,"foliage");
            if(!s.indoors()&&foliage_) foliage_->draw(renderer,scope_,lastEnvironment_,
                glm::make_vec3(options.cameraPosition.data()),glm::make_vec3(options.cameraForward.data()),
                shadowMatrix?shadowMatrix:options.viewProjectionMatrix.data(),options.surfaceWidth,options.surfaceHeight,
                shadowPass,motion);
        }
        if(casters==render::WorldShadowCasters::Static) return;
        if(!s.indoors() && visibleBoundary) {
            if(motion) options.motionObject=motionObject("boundary");
            if(previewBoundary_) options.resourceScope=previewBoundaryScope_;
            visibleBoundary->draw(renderer,options);
        }
        {
            engine::render::RenderCpuPhaseScope phase(renderer,"actors");
            for(std::size_t i=drawStatic?1:0;i<collectedView.size();) {
                // Only props opt into rigid runs. The player is always a separate request.
                if(playerFirst && i==*found->playerRequest) { ++i;continue; }
                const auto first=i;
                require(collectedView.drawNextWithMotion(renderer,i,motion,stats,&error),error);
                if(motion && found->playerRequest==first) playerSurfaceTriangles_=stats.triangles;
                framePreparation_[2]+=static_cast<unsigned>(i-first);
            }
        }
        if(roomLast) drawEnvironment();
    };
    const auto rainMapJobs=!s.indoors() && rain_
        ?rain_->planRainMaps(lastEnvironment_,baseOptions.cameraPosition,cyberpunk::environment::outskirtProbeRevision(scope_,sceneRevision)):std::vector<render::WorldRainMap::Job>{};
    render::WorldRectShadowPlan localShadowPlan;
    if(!engine::env::flagEnabled("PHLOSION_DISABLE_LOCAL_SHADOWS")) {
        auto* local=dynamic_cast<IWorldLocalShadow*>(&renderer);require(local!=nullptr,"Local-shadow renderer required");
        const auto contents=s.indoors()?render::WorldShadowCacheKey{}:cyberpunk::environment::outskirtShadowCacheKey(scope_,sceneRevision);
        localShadowPlan=render::planWorldRectShadowsCachedByLight(*local,lastEnvironment_,[&](auto light,const auto& view) {
            if(!contents.scene)return render::WorldShadowCacheKey{};
            return staticShadowKeys_.key(light,contents,*outskirt_,outskirtPose_,cachedExcluded,view);
        },engine::env::flagEnabled("PHLOSION_REFRESH_STATIC_SHADOW_CACHE"),baseOptions.cameraPosition);
    }
    render::WorldShadowSchedule::Plan scheduledShadows;
    if(!engine::env::flagEnabled("PHLOSION_DISABLE_LOCAL_SHADOWS")) {
        auto* local=dynamic_cast<IWorldLocalShadow*>(&renderer);
        std::vector<std::size_t> dynamicObjects;
        for(const auto& actor:preparedActors)dynamicObjects.push_back(actor.collected);
        scheduledShadows=shadowSchedule_.prepare(*local,std::move(localShadowPlan),scope_,
            cyberpunk::environment::outskirtShadowUpdateBudget(),[&](auto,const auto& view) {
            render::WorldShadowContent hash;
            hash.add(family.shadowContentRevision(dynamicObjects,render::worldShadowCasterProjection(view)));
            if(foliage_)hash.add(foliage_->shadowRevision(lastEnvironment_,glm::make_vec3(baseOptions.cameraPosition.data()),render::worldShadowCasterProjection(view).data()));
            hash.add(scope_);
            if(boundaryRevision_) hash.add(boundaryRevision_);
            return hash.value;
        });
    }
    auto sunInput=cyberpunk::environment::outskirtSunShadowInput(lastEnvironment_,baseOptions.cameraPosition,
        baseOptions.cameraForward,sunProjection,cyberpunk::settings::graphicsSettings().sunShadows,
        perspectiveView && !s.indoors() && !engine::env::flagEnabled("PHLOSION_DISABLE_DIRECTIONAL_SHADOWS"));
    sunInput.view=std::uint64_t(scope_)*8+motionView+1;sunInput.sceneRevision=cyberpunk::environment::outskirtProbeRevision(scope_,sceneRevision);
    sunInput.deltaSeconds=std::min(1.f,float(std::max(0,s.ticks()-motionViews_[motionView].tick))/60.f);
    const auto* sunRenderer=dynamic_cast<IWorldDirectionalShadow*>(&renderer);
    sunInput.cut=!motionViews_[motionView].valid || !sunRenderer || sunRenderer->worldSunShadowIdentity()!=sunInput.view;
    sunInput.frame=motionViews_[motionView].frame+1;sunInput.width=unsigned(width);sunInput.height=unsigned(height);
    const auto sunPlan=sunShadows_.prepare(sunInput);
    {
        engine::render::RenderPhaseScope phase(renderer,"view-plan");
        planGeometry(false);
        for(const auto& job:rainMapJobs) {
            planGeometry(true,job.view.viewProjection.data(),nullptr,render::WorldShadowCasters::Static);
            planGeometry(true,job.view.viewProjection.data(),nullptr,render::WorldShadowCasters::Dynamic);
        }
        for(unsigned tile=0;tile<9;++tile)if(sunPlan.drawMask&(1u<<tile)) {
            const auto& direction=sunPlan.draws[tile];
            planGeometry(true,direction.viewProjection.data(),nullptr,direction.staticOnly?render::WorldShadowCasters::Static:render::WorldShadowCasters::All);
        }
        for(unsigned shadowIndex=0;shadowIndex<scheduledShadows.shadows.entries.size();++shadowIndex) {
            if(!scheduledShadows.refresh[shadowIndex])continue;
            const auto& entry=scheduledShadows.shadows.entries[shadowIndex];
            if(entry.admission==render::WorldShadowCacheResult::Draw)
                planGeometry(true,render::worldShadowCasterProjection(entry.view).data(),nullptr,render::WorldShadowCasters::Static);
            planGeometry(true,render::worldShadowCasterProjection(entry.view).data(),nullptr,
                entry.view.staticOnly?render::WorldShadowCasters::Static:entry.admission==render::WorldShadowCacheResult::Unavailable?render::WorldShadowCasters::All:render::WorldShadowCasters::Dynamic);
        }

    if (width>=128 && height>=128 && lastEnvironment_.enabled && !s.indoors() && rain_ && rain_->profile() &&
            !engine::env::flagEnabled("PHLOSION_DISABLE_LOCAL_REFLECTIONS") &&
            !engine::env::flagEnabled("PHLOSION_DISABLE_SCENE_RADIANCE")) {

            const auto probes=cyberpunk::environment::outskirtPlacedProbes();
            constexpr std::array<std::uint64_t,2> ids{1,2};
            const auto revision=cyberpunk::environment::outskirtProbeRevision(scope_,sceneRevision);
            for(const auto& face:reflectionProbes_.captureViews(renderer,ids,probes,revision,baseOptions.cameraPosition,lastEnvironment_.animationSeconds))
            planGeometry(false,nullptr,nullptr,render::WorldShadowCasters::Static,true,&face,nullptr,true);
    }
        std::string planError;
        const auto prepareFoliage=[&] {
            if(!s.indoors() && foliage_)for(const auto& planned:plannedGeometry) {
                const auto kind=std::get<0>(planned.key);
                if(kind!=3 && std::get<1>(planned.key)==render::WorldShadowCasters::Static)continue;
                const auto& options=planned.options;
                const auto& matrix=kind==1?std::get<4>(planned.key):options.viewProjectionMatrix;
                foliage_->prepareView(lastEnvironment_,glm::make_vec3(options.cameraPosition.data()),matrix.data());
            }
        };
        require(family.preparePlannedViews(&planError,prepareFoliage),planError);
        render::WorldDeformationBatch deformations(renderer);
        family.prepareDeformations(renderer);
        if(foliage_)foliage_->prepareDeformations(renderer);
        render::prepareWorldDeformations(renderer,motionHistory_.deformationPalettes());
        deformations.commit();
        frameCollection_=family.stats();
    }
    for(const auto& job:rainMapJobs) {
        render::RenderPhaseScope phase(renderer,"rain-map");
        const auto key=geometryKey(true,job.view.viewProjection.data(),nullptr,render::WorldShadowCasters::Static,false,nullptr,false);
        const auto found=std::find_if(plannedGeometry.begin(),plannedGeometry.end(),[&](const auto& p){return p.key==key;});
        require(found!=plannedGeometry.end(),"Unplanned rain-map geometry");
        const auto view=family.plannedView(found->view);
        rain_->renderRainMap(renderer,scope_,job,[&](std::size_t& cursor,std::size_t proxies,std::uint64_t triangles,bool& complete) {
            GltfSceneDrawStats stats;std::string error;
            require(view.drawBudgeted(renderer,0,cursor,proxies,triangles,complete,stats,&error),error);
        },[&] {drawGeometry(true,job.view.viewProjection.data(),nullptr,render::WorldShadowCasters::Dynamic);});
    }
    if(!s.indoors() && surfaces_) {
        render::WorldTemporalView wetView{std::uint64_t(scope_)*8+motionView+1,1,motionViews_[motionView].frame+1,width,height,false};
        wetView.cameraValid=true;wetView.viewProjection=baseOptions.viewProjectionMatrix;wetView.cameraPosition=baseOptions.cameraPosition;
        surfaces_->bind(renderer,scope_,lastEnvironment_,wetView);
    }
        const bool nativeMotion=captureMotion && (temporalScene || env::flagEnabled("PHLOSION_NATIVE_MOTION"));
        std::unique_ptr<render::WorldMotionCapture> motionCapture;
        render::WorldTemporalView temporalView;
        require(motionView<motionViews_.size(),"Invalid field motion view");
        auto& motionState=motionViews_[motionView];
        if(captureMotion && (nativeMotion || env::flagEnabled("PHLOSION_CAPTURE_MOTION_HISTORY"))) {
            render::WorldMotionView view;
            view.identity=motionView+1;
            view.generation=2*(static_cast<std::uint64_t>(s.resets())+1)+(s.indoors()?1:0);
            ++motionFrame_;view.frame=++motionState.frame;view.width=width;view.height=height;
            view.viewProjection=baseOptions.viewProjectionMatrix;
            view.reset=!motionState.valid || glm::distance(motionState.camera,p.position)>3.f ||
                glm::dot(motionState.forward,p.forward)<.5f;
            motionCapture=std::make_unique<render::WorldMotionCapture>(motionHistory_,view);
            temporalView={std::uint64_t(scope_)*8+view.identity,view.generation,view.frame,width,height,!motionHistory_.validView()};
            temporalView.cameraValid=true;temporalView.viewProjection=view.viewProjection;
            if(temporalScene)temporalView.jitterPixels=render::worldTemporalJitter(view.frame);
            temporalView.cameraPosition=options.cameraPosition;
            temporalView.deltaSeconds=motionState.valid?float(std::max(0,s.ticks()-motionState.tick))/60.f:0.f;
            motionState.tick=s.ticks();
        } else {
            // Authoring/snapshot views still own particle lighting, even when
            // perspective motion reconstruction is unavailable.
            temporalView={std::uint64_t(scope_)*8+motionView+1,
                2*(static_cast<std::uint64_t>(s.resets())+1)+(s.indoors()?1:0),
                ++motionState.frame,width,height,true};
            temporalView.cameraValid=true;temporalView.viewProjection=baseOptions.viewProjectionMatrix;
            temporalView.cameraPosition=options.cameraPosition;
        }
    if(!s.indoors())wind_.prepare(renderer,scope_,lastEnvironment_,baseOptions.cameraPosition,baseOptions.cameraForward,&s.player().center,&s.player().velocity);
    else if(auto* wind=dynamic_cast<render::IWorldWindField*>(&renderer))wind->clearWorldWindField();
    render::WorldCloudView cloudView;
    const bool renderClouds=nativeMotion && lastEnvironment_.enabled && !s.indoors();
    if(renderClouds) {
        cloudView=atmosphere_->cloudView(scope_,lastEnvironment_,temporalView,cyberpunk::settings::graphicsSettings().clouds);
        atmosphere_->prepareClouds(renderer,cloudView);
    }
    auto* shadows=dynamic_cast<IWorldDirectionalShadow*>(&renderer);
    if(shadows) {
        require(shadows->setWorldSunShadowPlan(sunPlan),"Sun shadow plan admission");
        engine::render::RenderPhaseScope phase(renderer,"shadow");
        for(unsigned tile=0;tile<9;++tile)if(sunPlan.drawMask&(1u<<tile)) {
            const auto& view=sunPlan.draws[tile];
            require(shadows->beginWorldDirectionalShadow(view),"Sun cascade admission");
            drawGeometry(true,view.viewProjection.data(),nullptr,view.staticOnly?render::WorldShadowCasters::Static:render::WorldShadowCasters::All);
            require(shadows->endWorldDirectionalShadow(),"Sun cascade close");
        }
    }
        if (!engine::env::flagEnabled("PHLOSION_DISABLE_LOCAL_SHADOWS")) {
            auto* localShadows = dynamic_cast<IWorldLocalShadow*>(&renderer);
            require(localShadows != nullptr, "Local-shadow renderer required");
            cyberpunk::battle::presentation::BattlePerformance trace("field-local-shadows",s.ticks()); engine::render::RenderPhaseScope gpuPhase(renderer,"local-shadows");
            scheduledShadows.execute(*localShadows,[&](std::size_t,const auto& view,auto casters) {
            drawGeometry(true,render::worldShadowCasterProjection(view).data(),nullptr,casters);
        });
        }
        if(!s.indoors())diffuse_.apply(renderer,doorBounce?*doorBounce:lastEnvironment_,baseOptions.cameraPosition,baseOptions.viewProjectionMatrix,
            fixtures_.probeGains(lastEnvironment_,cyberpunk::environment::outskirtFixturePreviewEnabled(rain_?rain_->profile():nullptr)),
            scope_,cyberpunk::environment::outskirtProbeRevision(scope_,sceneRevision),street?&*street:nullptr);
        if (width>=128 && height>=128 && lastEnvironment_.enabled && !s.indoors() && rain_ && rain_->profile() &&
            !engine::env::flagEnabled("PHLOSION_DISABLE_LOCAL_REFLECTIONS") &&
            !engine::env::flagEnabled("PHLOSION_DISABLE_SCENE_RADIANCE")) {

            const auto probes=cyberpunk::environment::outskirtPlacedProbes();
            constexpr std::array<std::uint64_t,2> ids{1,2};
            const auto revision=cyberpunk::environment::outskirtProbeRevision(scope_,sceneRevision);
            reflectionProbes_.update(renderer,ids,probes,revision,surfaces_->materialEnvironment(lastEnvironment_),
                fixtures_.probeGains(lastEnvironment_,cyberpunk::environment::outskirtFixturePreviewEnabled(rain_->profile())),
                cyberpunk::environment::outskirtProbeFaceBudget(),
                [&](const auto& view){drawGeometry(false,nullptr,nullptr,render::WorldShadowCasters::Static,true,&view,nullptr,true);},
                [&](const auto& view,const auto& lighting){
                    atmosphere_->draw(renderer,scope_,lighting,view.position,view.viewProjection.data(),view.resolution,view.resolution);
                });
        }


        if (nativeMotion || (perspectiveView && lastEnvironment_.enabled && !s.indoors() &&
            rain_ && rain_->profile() &&
            !env::flagEnabled("PHLOSION_DISABLE_CONTACT_VISIBILITY"))) {
            cyberpunk::battle::presentation::BattlePerformance trace("field-contact-depth",s.ticks()); engine::render::RenderPhaseScope gpuPhase(renderer,"contact-depth");
            if(nativeMotion) {
                auto* surface=dynamic_cast<render::IWorldSurfaceBuffer*>(&renderer);
                render::WorldClusteredLightingView lights;
                lights.environment=surfaces_?surfaces_->materialEnvironment(lastEnvironment_):lastEnvironment_;lights.camera=baseOptions.cameraPosition;lights.forward=baseOptions.cameraForward;
                require(surface && surface->beginWorldSurfaceCompositionCapture(glm::value_ptr(vp),width,height,lights),"Native motion surface unavailable");
                try {
                    drawGeometry(false,nullptr,nullptr,render::WorldShadowCasters::All,false,nullptr,&motionHistory_);
                    require(surface->endWorldSurfaceBuffer(),"Native motion capture failed");
                    {
                        engine::render::RenderPhaseScope phase(renderer,"clustered-lighting");
                        // Same view/profile as the evaluated primary surfaces.
                        require(surface->resolveWorldClusteredLighting(lights),"Clustered lighting failed");
                    }
                    if(temporalScene)require(surface->beginWorldTemporalScene(temporalView),"Temporal field begin failed");
                    if(cyberpunk::environment::outskirtContactVisibilityEnabled() && !env::flagEnabled("PHLOSION_DISABLE_CONTACT_VISIBILITY"))
                        require(surface->resolveWorldSurfaceContact(render::packWorldContactVisibility(glm::value_ptr(vp),width,height,.8f,.015f,cyberpunk::environment::outskirtContactVisibilityQuality())),
                            "Native motion contact resolve failed");
                } catch(...) {surface->clearWorldSurfaceBuffer();throw;}
            } else if(env::flagEnabled("PHLOSION_SHARED_SURFACE_CONTACT") || env::flagEnabled("PHLOSION_SHARED_SURFACE_REFLECTIONS"))
                render::drawWorldSurfaceContact(renderer,glm::value_ptr(vp),width,height,[&]{drawGeometry(false);});
            else
                render::drawWorldContactVisibility(renderer,glm::value_ptr(vp),width,height,[&]{drawGeometry(false);});
        }
        if (perspectiveView && lastEnvironment_.enabled && !s.indoors() && rain_ && rain_->profile() &&
            !env::flagEnabled("PHLOSION_DISABLE_SCREEN_REFLECTIONS") &&
            !env::flagEnabled("PHLOSION_DISABLE_SCENE_RADIANCE")) {
            if(temporalScene && cyberpunk::environment::outskirtScreenReflectionsEnabled()) {
                engine::render::RenderPhaseScope phase(renderer,"temporal-reflection");
                render::WorldTemporalReflectionView reflection;
                reflection.camera=baseOptions.cameraPosition;
                const auto reflectionView=glm::lookAt(p.position,p.lookTarget,p.up);
                std::copy_n(glm::value_ptr(reflectionView),16,reflection.worldToView.begin());
                reflection.quality=cyberpunk::environment::outskirtTemporalReflectionQuality();
                auto* surface=dynamic_cast<render::IWorldSurfaceBuffer*>(&renderer);
                require(surface && surface->resolveWorldTemporalReflection(reflection),"Temporal reflection trace failed");
            }
        }
        if(rain_ && !s.indoors() && lastEnvironment_.volumetricFogDeferred) {
            auto* surface=dynamic_cast<render::IWorldSurfaceBuffer*>(&renderer);
            require(surface && nativeMotion,"Fog requires the prepared primary opaque depth");
            engine::render::RenderPhaseScope phase(renderer,"fog");
            std::vector<render::WorldFogParticle> puffs;
            std::vector<render::WorldFogBox> fogBoxes;
            for(const auto& actor:authoredActors) {
                const auto* c=std::get_if<engine::scene::ActorComponents>(&actor.settings);
                if(!actor.enabled||!c) continue;
                if(c->fog&&c->fog->density>0) {
                    const auto& fog=*c->fog;
                    fogBoxes.push_back({.position={actor.position.x,actor.position.y,actor.position.z},
                        .halfRight={fog.half.x,0,0},.halfUp={0,fog.half.y,0},.halfForward={0,0,fog.half.z},
                        .albedo={fog.color.r,fog.color.g,fog.color.b},.density=fog.density,
                        .blendRange=fog.blend,.densityFalloff=fog.blend,.priority=static_cast<int>(fog.priority)});
                }
                if(!c->emitter||!c->emitter->effectEnabled||c->emitter->effect!="steam"||
                   c->emitter->rate<=0||(!actorDraft&&!s.placedActors().emitting(actor.id))) continue;
                for(unsigned i=0;i<5&&puffs.size()<48;++i) {
                    const auto age=float(std::fmod(lastEnvironment_.animationSeconds*c->emitter->rate*.45+i*.2,1.0));
                    const auto angle=age*5.f+2.f*i;
                    const auto position=actor.position+glm::vec3(std::sin(angle)*age*.35f,.25f+age*1.9f,
                        std::cos(angle)*age*.35f);
                    puffs.push_back({{position.x,position.y,position.z},{.8f,.82f,.84f},
                        .24f+.5f*age,.27f*(1.f-age),1.6f});
                }
            }
            rain_->prepareSceneFog(renderer,scope_,lastEnvironment_,temporalView,puffs,fogBoxes);
        }
            if(renderClouds)atmosphere_->resolveClouds(renderer,cloudView);
{ engine::render::RenderPhaseScope phase(renderer,"sky");
        if (lastEnvironment_.enabled)
            atmosphere_->draw(renderer,scope_,lastEnvironment_,baseOptions.cameraPosition,glm::value_ptr(vp),width,height);
        }
        {
            render::WorldClusteredLightingView lighting;
            lighting.environment=surfaces_?surfaces_->materialEnvironment(lastEnvironment_):lastEnvironment_;lighting.camera=baseOptions.cameraPosition;lighting.forward=baseOptions.cameraForward;
            render::WorldSurfaceComposition composition(renderer,nativeMotion && lighting.environment.enabled,
                render::packWorldContactVisibility(glm::value_ptr(vp),width,height,.8f,.015f),lighting);
            { cyberpunk::battle::presentation::BattlePerformance trace("field-geometry",s.ticks()); engine::render::RenderPhaseScope gpuPhase(renderer,"geometry");
              drawGeometry(false,nullptr,nullptr,render::WorldShadowCasters::All,false,nullptr,
                  motionCapture && !nativeMotion?&motionHistory_:nullptr); }
        }
        // A view from the road can cross the storefront, a fridge door, then
        // a wrapper. Composite back to front against opaque depth, after shadows.
        if(!glass.empty()) {
            std::ranges::stable_sort(glass,std::greater{},&ClearSurface::depth);
            auto surface=baseOptions;
            surface.resourceScope=importScope();
            surface.materialMode=2;
            surface.translucent=true;
            surface.environment=lastEnvironment_;
            cyberpunk::environment::applyStandGlassLighting(surface.environment);
            surface.environment.surfaceWeatherEnabled=false;
            render::WorldViewSubmission submission(renderer);
            std::unordered_map<const GltfSceneAsset*,GltfScenePose> glassPoses;
            stockStats_.transparentSurfaces=glass.size();
            for(const auto& pane:glass) {
                surface.instanceTransform=pane.placement;
                surface.baseColorFactors=pane.colors;
                surface.tint=pane.tint;
                auto [pose,added]=glassPoses.try_emplace(pane.model->asset.get());
                GltfSceneDrawStats stats;
                std::string error;
                if(added) require(sampleGltfScenePose(pane.model->asset,0,kBindPoseClip,pose->second,&error),error);
                require(drawGltfSceneAsset(renderer,*pane.model->asset,pose->second,surface,stats,&error),error);
            }
        }
        if(!s.indoors()&&(paintDraft||stationLayout)) {
            const auto& paint=paintDraft?*paintDraft:stationLayout->meshPaint;
            if(!paint.empty()||!paintSnapshot_.empty())
                drawSurfacePaint(renderer,vp,width,height,activeCamera,paint,authoredActors,livePaint);
        }
        if(temporalScene)cyberpunk::environment::resolveOutskirtHeatHaze(renderer);
        if (rain_) {
            cyberpunk::battle::presentation::BattlePerformance trace("field-rain",s.ticks()); engine::render::RenderPhaseScope gpuPhase(renderer,"rain");
            rain_->draw(renderer,scope_,lastEnvironment_,p.position,glm::value_ptr(vp),width,height,rain,surfaces_.get(),&temporalView,weatherParticles_);
        }
        if(motionCapture) {
            motionCapture->commit();nativeMotion_=nativeMotion;
            motionState.camera=p.position;motionState.forward=p.forward;motionState.valid=true;
        } else if(captureMotion) {invalidateMotionHistory();}
        return;
    }
    auto draw=[&](glm::vec3 center,glm::vec3 half,float pitch,int color) {
        const glm::mat4 transform=glm::translate(glm::mat4(1),center)*glm::rotate(glm::mat4(1),pitch,glm::vec3(1,0,0))*glm::scale(glm::mat4(1),half);
        std::copy_n(glm::value_ptr(transform),16,options.instanceTransform.begin()); GltfSceneDrawStats stats;std::string error;
        const auto shadowControl = calibration_ ? env::get("PHLOSION_SHADOW_CALIBRATION").value_or("") : std::string();
        if (!shadowControl.empty() || !rectControl.empty() || !diffuseControl.empty()) {
            require(!rectControl.empty() || !diffuseControl.empty() || shadowControl=="opaque" || shadowControl=="caster-off" || shadowControl=="receiver-off" ||
                shadowControl=="masked" || shadowControl=="skinned" || shadowControl=="blend" || shadowControl=="unlit",
                "Unknown public shadow calibration");
            const bool ground = half.y < .5f;
            const bool player = !ground && std::abs(center.x-s.player().center.x)<.01f &&
                std::abs(center.z-s.player().center.z)<.01f;
            std::array<unsigned char,8*8*4> mask{};
            for (int y=0;y<8;++y) for (int x=0;x<8;++x) {
                const auto i=static_cast<std::size_t>((y*8+x)*4);
                mask[i]=mask[i+1]=mask[i+2]=255;
                mask[i+3]=((x/2+y/2)%2)==0 ? 255 : 0;
            }
            static const std::array<unsigned char,4> calibrationWhite{255,255,255,255};
            IRenderBackend::WorldTextureData material;
            material.key=material.cacheKey=player && shadowControl=="masked" ? "shadow-calibration-mask" : "shadow-calibration-white";
            material.rgba=player && shadowControl=="masked" ? mask.data() : calibrationWhite.data();
            material.width=material.height=player && shadowControl=="masked" ? 8 : 1;
            material.wrapS=material.wrapT=33071;
            material.materialMode=player && shadowControl=="unlit" ? 255 : 2;
            material.alphaMode=player && shadowControl=="masked" ? 1 : player && shadowControl=="blend" ? 2 : 0;
            material.alphaCutoff=.5f; material.metallicFactor=0; material.roughnessFactor=1;
            if (!rectControl.empty() && rectControl!="diffuse" && rectControl!="shadow") {
                material.metallicFactor=1;material.roughnessFactor=.08f;
            }
            material.vertexColorMulR=material.vertexColorMulG=material.vertexColorMulB=.45f;
            if(diffuseControl=="metal"||diffuseControl=="metal-off") material.metallicFactor=1;
            material.environment=lastEnvironment_;
            material.cameraPosX=p.position.x;material.cameraPosY=p.position.y;material.cameraPosZ=p.position.z;
            material.cameraForwardX=p.forward.x;material.cameraForwardY=p.forward.y;material.cameraForwardZ=p.forward.z;
            material.cameraTargetX=p.lookTarget.x;material.cameraTargetY=p.lookTarget.y;material.cameraTargetZ=p.lookTarget.z;
            material.directionalShadowCaster=!(player && shadowControl=="caster-off");
            material.directionalShadowReceiver=!(ground && shadowControl=="receiver-off");
            std::copy_n(glm::value_ptr(transform),16,material.modelMatrix.begin());
            const glm::mat4 skin=glm::translate(glm::mat4(1),glm::vec3(1.5f,0,0));
            if (player && shadowControl=="skinned") {
                material.gpuSkinning=1;material.skinMatrixCount=1;material.skinMatrices=glm::value_ptr(skin);
            }
            require(scopes_->beginWorldResourceScope(scope_),"Shadow calibration scope admission failed");
            for (const auto& primitive : assets_[color]->primitives) {
                auto vertices=primitive.vertices;
                for (std::size_t i=0;i<vertices.size();++i) {
                    vertices[i].u=(i%4==1 || i%4==2) ? 1.f : 0.f;
                    vertices[i].v=i%4>=2 ? 1.f : 0.f;
                    if (material.gpuSkinning) {vertices[i].joint0=0;vertices[i].weight0=1;}
                }
                const auto key=primitive.geometryKey+"/public-shadow-uv"+(material.gpuSkinning ? "/skin" : "/static");
                renderer.drawWorldIndexedMeshTexturedCached(key.c_str(),vertices.data(),vertices.size(),
                    primitive.indices.data(),primitive.indices.size(),&material,glm::value_ptr(vp),width,height);
            }
            require(scopes_->endWorldResourceScope(),"Shadow calibration scope close failed");
        } else {
            require(drawGltfSceneAsset(renderer,*assets_[color],poses_[color],options,stats,&error),error);
        }
    };
    if (calibration_) {
        const auto baseOptions = options;
        auto drawGeometry = [&] {
        options = baseOptions;
        // Public neutral probes: known face normals, distances and albedo.
        draw({0,-.25f,0},{25,.25f,25},0,0);
        const auto player=s.player().center;
        draw({player.x,1.25f,player.z},{.9f,1.25f,.9f},0,0);
        draw({-4,1.25f,-8},{.9f,1.25f,.9f},0,0);
        draw({4,1.25f,-20},{.9f,1.25f,.9f},0,0);
        };
        auto* shadows = dynamic_cast<IWorldDirectionalShadow*>(&renderer);
        const auto shadowView = cyberpunk::environment::outskirtDirectionalShadow(lastEnvironment_,
            !engine::env::flagEnabled("PHLOSION_DISABLE_DIRECTIONAL_SHADOWS"));
        if (shadows && shadows->beginWorldDirectionalShadow(shadowView)) {
            drawGeometry();
            require(shadows->endWorldDirectionalShadow(), "Calibration shadow pass close failed");
        }
        if (!engine::env::flagEnabled("PHLOSION_DISABLE_LOCAL_SHADOWS")) {
            auto* localShadows = dynamic_cast<IWorldLocalShadow*>(&renderer);
            require(localShadows != nullptr, "Local-shadow renderer required");
            render::drawWorldRectShadows(*localShadows,lastEnvironment_,[&](const auto&) { drawGeometry(); });
        }
        drawGeometry();
        return;
    }
    for(const auto& box:cyberpunk::field::course()) {
        // Sensor volume is authored in course(); its floor projection is the visible membership indicator.
        if(box.sensor) draw({box.center.x,.012f,box.center.z},{box.half.x,.012f,box.half.z},0,s.sensorActive()?7:6);
        else draw(box.center,box.half,box.pitch,box.color);
    }
    draw(s.npc().center,{.3f,.9f,.3f},0,9);
    draw(s.player().center,{.3f,.9f,.3f},0,s.sensorActive()?7:8);
}
void writeHandshake(const std::string& path,const char* host,const std::string& requested,const cyberpunk::field::ExplorationSession& s,
    const ExplorationPresentation& presentation,IRenderBackend& renderer,int width,int height,int renderFrame,const nlohmann::json& weatherAudio) {
    if(path.empty())return;
    nlohmann::json j={{"schema","phlosion-exploration-v1"},{"host",host},{"requested_api",requested},{"api",renderer.backendId()},
        {"gpu",renderer.activeGpuName()},{"gpu_discrete",renderer.activeGpuIsDiscrete()},
        {"width",width},{"height",height},{"render_frame",renderFrame},{"frozen",s.ticks()==cyberpunk::field::targetTick},
        {"state",s.state()},{"imports",presentation.imports()}};
    const auto animation = presentation.animationState();
    if (!animation.is_null()) j["animation"] = animation;
    if (presentation.environmentState()["enabled"].get<bool>()) j["environment"]=presentation.environmentState();
    j["motion_history"]=presentation.motionState();
    j["precipitation"]=presentation.rainState();
    j["surfaces"]=presentation.surfaceState();
    j["asset_loading"]=cyberpunk::environment::assetLoadingState(engine::assets::currentResourceBank());
    j["weather_audio"]=weatherAudio;
    std::ofstream out(path); if(!out)throw std::runtime_error("Cannot write exploration handshake");out<<j.dump(2);
}
void writeEncounterHandshake(const std::string& path, const char* host, const std::string& requested,
    const cyberpunk::field::ExplorationSession& session, const ExplorationPresentation& presentation,
    const cyberpunk::battle::presentation::BattlePresentation* battle, int battleTick, int encounterCount, const std::string& lastOutcome,
    IRenderBackend& renderer, int width, int height, int renderFrame, std::array<int,4> viewport,const nlohmann::json& weatherAudio) {
    if (path.empty()) return;
    nlohmann::json result{{"schema", "phlosion-outskirt-encounter-v1"}, {"host", host},
        {"requested_api", requested}, {"api", renderer.backendId()},
        {"gpu", renderer.activeGpuName()}, {"gpu_discrete", renderer.activeGpuIsDiscrete()},
        {"width", width}, {"height", height}, {"render_frame", renderFrame},
        {"mode", battle ? "battle" : "overworld"}, {"encounter_count", encounterCount},
        {"last_outcome", lastOutcome}, {"exploration", session.state()},
        {"animation", presentation.animationState()},
        {"imports", battle ? battle->imports() : presentation.imports()}};
    result["motion_history"]=battle ? battle->motionState() : presentation.motionState();
    const auto environment = battle ? battle->environmentState() : presentation.environmentState();
    result["precipitation"]=battle?battle->rainState():presentation.rainState();
    result["surfaces"]=battle?battle->surfaceState():presentation.surfaceState();
    result["asset_loading"]=cyberpunk::environment::assetLoadingState(engine::assets::currentResourceBank());
    result["weather_audio"]=weatherAudio;
    if (environment["enabled"].get<bool>()) result["environment"]=environment;
    if (battle) result["battle"] = battle->state(battleTick, viewport);
    std::ofstream out(path);
    if (!out) throw std::runtime_error("Cannot write Outskirt encounter handshake");
    out << result.dump(2);
}
} // namespace cyberpunk::field::presentation
