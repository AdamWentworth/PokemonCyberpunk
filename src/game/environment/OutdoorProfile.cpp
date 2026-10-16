#include "game/environment/OutdoorProfile.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <cmath>
#include <fstream>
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
}
OutdoorProfile parseOutdoorProfile(const nlohmann::json& data) {
    require(data.at("schema")=="cyberpunk-outdoor-profile-v1","unsupported schema");
    OutdoorProfile result;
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
