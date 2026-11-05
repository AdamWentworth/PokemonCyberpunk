#include "game/environment/OutdoorProfile.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <set>

namespace cyberpunk::environment {
namespace {
void require(bool value,const char* message) {
    if (!value) throw std::runtime_error(std::string("Outdoor profile: ")+message);
}
float number(const nlohmann::json& value,float low,float high) {
    require(value.is_number(),"expected numeric value");
    const float result=value.get<float>();
    require(std::isfinite(result)&&result>=low&&result<=high,"numeric value outside finite supported range");
    return result;
}
template<std::size_t N> std::array<float,N> vector(const nlohmann::json& value,float low=-10000,float high=10000) {
    require(value.is_array()&&value.size()==N,"incorrect vector length");
    std::array<float,N> result{};
    for (std::size_t i=0;i<N;++i) result[i]=number(value[i],low,high);
    return result;
}
engine::render::WorldLocalShadowSettings parseShadow(const nlohmann::json& data) {
    engine::render::WorldLocalShadowSettings out;
    out.angle=number(data.value("angle",out.angle),.01f,172.8f);
    out.fadeDistance=number(data.value("fade_distance",out.fadeDistance),0,100000);
    out.radius=number(data.value("radius",out.radius),0,1000);
    out.fadeRange=number(data.value("fade_range",out.fadeRange),.00001f,100000);
    out.staticOnly=data.value("static_only",false);
    const auto softness=data.value("softness",std::string("default"));
    const std::array names{"extra_sharp","sharp","default","soft","extra_soft"};
    auto it=std::find(names.begin(),names.end(),softness);
    require(it!=names.end(),"unknown shadow softness");
    out.softness=engine::render::WorldShadowSoftness(it-names.begin());
    require(engine::render::validWorldLocalShadowSettings(out),"invalid local shadow");
    return out;
}
engine::render::WorldLocalLightSource parseLightSource(const nlohmann::json& data) {
    engine::render::WorldLocalLightSource source;
    source.axis=vector<3>(data.at("axis"),-1,1);
    source.radius=number(data.value("radius",0.f),0,100);
    source.length=number(data.value("length",0.f),0,200);
    source.roughnessBias=number(data.value("roughness_bias",1.f),0,4);
    source.attenuationCap=number(data.value("attenuation_cap",0.f),0,10000);
    source.innerAngle=number(data.value("inner_angle",0.f),0,360);
    source.outerAngle=number(data.value("outer_angle",180.f),0,360);
    source.softness=number(data.value("softness",1.f),.001f,32);
    source.intensityScale=number(data.value("intensity_scale",1.f),0,65504);
    source.inverseSquare=data.value("inverse_square",true);
    source.cone=data.value("cone",false);
    source.directional=data.value("directional",false);
    require(engine::render::validWorldLocalLightSource(source),"invalid native light source");
    return source;
}
}
OutdoorProfile parseOutdoorProfile(const nlohmann::json& data) {
    require(data.at("schema")=="cyberpunk-outdoor-profile-v1","unsupported schema");
    OutdoorProfile result;
    result.layeredMaterialPackage=data.value("layered_material_package",std::string{});
    result.staticLodPackage=data.value("static_lod_package",std::string{});
    for(const auto& entry:{result.layeredMaterialPackage,result.staticLodPackage})if(!entry.empty()){
        const std::filesystem::path path(entry);
        require(!path.is_absolute()&&!path.has_root_name()&&entry.find(':')==std::string::npos&&
            std::find(path.begin(),path.end(),std::filesystem::path(".."))==path.end(),"layered package must stay inside the prepared scene");
    }
    result.id=data.at("id").get<std::string>();
    require(!result.id.empty()&&result.id.size()<=80,"invalid profile identity");
    result.geometrySha256=data.at("geometry_sha256").get<std::string>();
    require(result.geometrySha256.size()==64&&std::all_of(result.geometrySha256.begin(),result.geometrySha256.end(),
        [](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');}),"invalid geometry SHA256");
    result.daylightLightGain=number(data.at("daylight_light_gain"),0,1);
    result.geometryIdentity=data.at("geometry_identity").get<std::string>();
    require(result.geometryIdentity.size()==16&&std::all_of(result.geometryIdentity.begin(),result.geometryIdentity.end(),
        [](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');}),"invalid native geometry identity");
    const auto& lights=data.at("lights");
    require(lights.is_array()&&lights.size()<=result.lights.size(),"too many lights");
    for (std::size_t i=0;i<lights.size();++i) {
        result.lights[i]={vector<3>(lights[i].at("position")),number(lights[i].at("radius"),.01f,100),
                          vector<3>(lights[i].at("intensity"),0,1000)};
        if(lights[i].contains("source"))result.lights[i].source=parseLightSource(lights[i].at("source"));
        if(lights[i].contains("shadow"))result.lights[i].shadow=parseShadow(lights[i].at("shadow"));
    }
    const auto& shelters=data.at("shelter_bounds");
    require(shelters.is_array()&&shelters.size()<=4,"too many shelters");
    for (const auto& item:shelters) {
        const auto bounds=vector<4>(item);
        require(bounds[0]<bounds[2]&&bounds[1]<bounds[3],"reversed shelter bounds");
        result.shelters.push_back(bounds);
    }
    const auto& puddles=data.at("puddles");
    require(puddles.is_array()&&puddles.size()<=16,"too many puddles");
    for (const auto& item:puddles) {
        const auto p=vector<4>(item);
        require(p[2]>.01f&&p[2]<=10&&p[3]>.01f&&p[3]<=10,"invalid puddle extent");
        result.puddles.push_back(p);
    }
    const auto& acoustics=data.at("acoustics");
    require(acoustics.is_array()&&acoustics.size()==2,"expected two roof/eave acoustic candidates");
    for (std::size_t i=0;i<2;++i) result.acoustics[i]={vector<2>(acoustics[i].at("roof")),
        vector<2>(acoustics[i].at("eave")),vector<2>(acoustics[i].at("ground"))};
    if (data.contains("fixtures")) {
        const auto& fixtures=data.at("fixtures");
        require(fixtures.is_array()&&fixtures.size()<=64,"too many fixtures");
        std::set<std::string> identities, materials;
        std::size_t rectangles=0;
        for (const auto& item:fixtures) {
            OutdoorFixture fixture;
            fixture.id=item.at("id").get<std::string>();
            fixture.node=item.at("node").get<std::string>();
            fixture.material=item.at("material").get<std::string>();
            for (const auto* name:{&fixture.id,&fixture.node,&fixture.material})
                require(!name->empty()&&name->size()<=160,"invalid fixture name");
            require(identities.insert(fixture.id).second&&materials.insert(fixture.material).second,
                    "duplicate fixture identity or material");
            fixture.color=vector<3>(item.at("color"),0,1);
            fixture.emission=number(item.at("emission"),0,64);
            fixture.weight=number(item.at("weight"),0,100);
            require(item.at("group").is_number_integer(),"fixture group must be integer");
            const int group=static_cast<int>(number(item.at("group"),0,static_cast<float>(lights.size())-1));
            fixture.group=static_cast<std::size_t>(group);
            const auto condition=item.at("condition").get<std::string>();
            if (condition=="healthy") fixture.condition=FixtureCondition::Healthy;
            else if (condition=="dim") fixture.condition=FixtureCondition::Dim;
            else if (condition=="dead") fixture.condition=FixtureCondition::Dead;
            else if (condition=="flicker") fixture.condition=FixtureCondition::Flicker;
            else require(false,"invalid fixture condition");
            if (item.contains("rectangle")) {
                const auto& r=item.at("rectangle");
                engine::render::WorldRectLight light;
                light.position=vector<3>(r.at("position"));
                light.range=number(r.at("range"),.01f,100);
                light.halfU=vector<3>(r.at("half_u"));
                light.halfV=vector<3>(r.at("half_v"));
                light.radiance=vector<3>(r.at("radiance"),0,1000);
                if(r.contains("shadow"))light.shadow=parseShadow(r.at("shadow"));
                if(r.contains("source")) {
                    light.source=parseLightSource(r.at("source"));
                    light.response=engine::render::WorldRectLightResponse::FiniteSource;
                    const auto& a=light.source.axis;
                    const auto& u=light.halfU;const auto& v=light.halfV;
                    const std::array<float,3> n{u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};
                    const float norm=std::hypot(n[0],n[1],n[2]);
                    require(norm>0&&std::abs(a[0]*n[0]+a[1]*n[1]+a[2]*n[2])/norm<.001f,
                        "capsule axis is not in its fixture plane");
                    const float hu=std::hypot(u[0],u[1],u[2]),hv=std::hypot(v[0],v[1],v[2]);
                    const float alongU=std::abs(a[0]*u[0]+a[1]*u[1]+a[2]*u[2])/hu;
                    const float alongV=std::abs(a[0]*v[0]+a[1]*v[1]+a[2]*v[2])/hv;
                    require(alongU*light.source.length*.5f+light.source.radius<=hu*1.01f &&
                        alongV*light.source.length*.5f+light.source.radius<=hv*1.01f,
                        "native source exceeds luminous fixture");
                }
                require(engine::render::validWorldRectLight(light),"invalid rectangular emitter");
                require(++rectangles<=engine::render::worldRectLightCapacity,"too many rectangular emitters");
                fixture.rectangle=light;
            }
            result.fixtures.push_back(std::move(fixture));
        }
    }
    if (data.contains("rain_cover_excluded_nodes")) {
        const auto& nodes=data.at("rain_cover_excluded_nodes");
        require(nodes.is_array()&&nodes.size()<=64,"too many rain cover exclusions");
        std::set<std::string> unique;
        for (const auto& item:nodes) {
            const auto name=item.get<std::string>();
            require(!name.empty()&&name.size()<=160&&unique.insert(name).second,"invalid rain cover exclusion");
            result.rainCoverExcludedNodes.push_back(name);
        }
    }
    if (data.contains("rain_cover_min_altitude"))
        result.rainCoverMinAltitude=number(data.at("rain_cover_min_altitude"),0,.01f);
    return result;
}
engine::render::gltf::scene::GltfSceneLoadOptions outdoorSceneLoadOptions(
    const std::string& scene,const OutdoorProfile* profile) {
    engine::render::gltf::scene::GltfSceneLoadOptions options;
    if(profile&&!profile->layeredMaterialPackage.empty()){
        std::string error;
        const auto path=std::filesystem::path(scene).parent_path()/profile->layeredMaterialPackage;
        if(!engine::render::loadWorldLayerMaterialPackage(path.string(),options.layeredMaterials,&error))
            throw std::runtime_error("Outdoor layered materials: "+error);
    }
    if(profile&&!profile->staticLodPackage.empty()){
        const auto path=std::filesystem::path(scene).parent_path()/profile->staticLodPackage;
        std::error_code sizeError;
        const auto size=std::filesystem::file_size(path,sizeError);
        require(!sizeError&&size<=4u*1024u*1024u,"static LOD package exceeds byte budget or is missing");
        std::ifstream file(path);if(!file)throw std::runtime_error("Outdoor static LOD package missing");
        const auto data=nlohmann::json::parse(file);
        require(data.at("version")==1&&data.at("groups").is_array()&&data.at("groups").size()<=2048,"static LOD schema");
        for(const auto& group:data.at("groups"))
            options.lodGroups.push_back({group.at("nodes").get<std::vector<std::string>>(),group.at("distances").get<std::vector<float>>()});
    }
    return options;
}
std::optional<OutdoorProfile> loadOutdoorProfile(const std::string& path) {
        if (path.empty()) return {};
        try {
            std::ifstream stream(path);
            if (!stream) throw std::runtime_error("cannot open file");
            return parseOutdoorProfile(nlohmann::json::parse(stream));
        } catch (const std::exception& error) {
            throw std::runtime_error("Outdoor profile '"+path+"': "+error.what());
        }
}
const OutdoorProfile* configuredOutdoorProfile() {
    static const auto profile=loadOutdoorProfile(engine::env::get("PHLOSION_OUTDOOR_PROFILE_JSON").value_or(""));
    return profile?&*profile:nullptr;
}
void validateOutdoorProfileGeometry(const OutdoorProfile& profile,const std::string& identity) {
    require(profile.geometryIdentity==identity,"profile does not match loaded environment geometry");
}
}
