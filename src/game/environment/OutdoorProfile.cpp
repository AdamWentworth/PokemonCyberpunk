#include "game/environment/OutdoorProfile.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <optional>
#include <stdexcept>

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
    return result;
}
const OutdoorProfile* configuredOutdoorProfile() {
    static const std::optional<OutdoorProfile> profile=[]()->std::optional<OutdoorProfile> {
        const auto path=engine::env::get("PHLOSION_OUTDOOR_PROFILE_JSON");
        if (!path||path->empty()) return {};
        try {
            std::ifstream stream(*path);
            if (!stream) throw std::runtime_error("cannot open file");
            return parseOutdoorProfile(nlohmann::json::parse(stream));
        } catch (const std::exception& error) {
            throw std::runtime_error("Outdoor profile '"+*path+"': "+error.what());
        }
    }();
    return profile?&*profile:nullptr;
}
void validateOutdoorProfileGeometry(const OutdoorProfile& profile,const std::string& identity) {
    require(profile.geometryIdentity==identity,"profile does not match loaded environment geometry");
}
}
