#include "game/environment/OutdoorProfile.h"
#include "game/environment/OutdoorRain.h"
#include "game/environment/OutdoorSurfaces.h"
#include "game/environment/WeatherAcoustics.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace cyberpunk::environment;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__)+": " #x); } while(false)
int main(int argc,char** argv) try {
    nlohmann::json data={{"schema","cyberpunk-outdoor-profile-v1"},{"id","test"},
        {"geometry_sha256",std::string(64,'a')},{"geometry_identity",std::string(16,'a')},{"daylight_light_gain",.3},
        {"lights",{{{"position",{-16,4.45,-21}},{"radius",7},{"intensity",{2,7,24}}}}},
        {"shelter_bounds",{{-25,-26,-7,-18}}},{"puddles",{{0,3,1,.7}}},
        {"acoustics",{{{"roof",{-16,-22}},{"eave",{-16,-18.2}},{"ground",{-16,-17.3}}},
                       {{"roof",{3,-25}},{"eave",{3,-20.9}},{"ground",{3,-19.1}}}}}};
    const auto profile=parseOutdoorProfile(data);
    CHECK(profile.lights[0].position[2]==-21&&profile.shelters.size()==1&&profile.puddles.size()==1);
    validateOutdoorProfileGeometry(profile,std::string(16,'a'));
    bool rejected=false;
    try { validateOutdoorProfileGeometry(profile,std::string(16,'b')); } catch (const std::exception&) { rejected=true; }
    CHECK(rejected);
    auto reject=[](const nlohmann::json& invalid) {
        bool failed=false;
        try { (void)parseOutdoorProfile(invalid); } catch (const std::exception&) { failed=true; }
        CHECK(failed);
    };
    auto invalid=data;invalid["schema"]="unknown";reject(invalid);
    invalid=data;invalid["lights"][0]["radius"]=-1;reject(invalid);
    invalid=data;invalid["lights"][0]["position"][0]=std::numeric_limits<double>::infinity();reject(invalid);
    invalid=data;invalid["lights"]=nlohmann::json::array();for(int i=0;i<5;++i)invalid["lights"].push_back(data["lights"][0]);reject(invalid);
    invalid=data;invalid["shelter_bounds"][0]={3,2,1,4};reject(invalid);
    invalid=data;invalid["puddles"][0][2]=0;reject(invalid);
    invalid=data;invalid["acoustics"].erase(1);reject(invalid);
    invalid=data;invalid["geometry_sha256"]="";reject(invalid);
    const bool configured=argc==4&&std::string(argv[3])=="--configured";
    CHECK((configuredOutdoorProfile()!=nullptr)==configured);
    if (argc>=3) {
        std::ifstream file(argv[1]);CHECK(file.good());
        const auto authored=parseOutdoorProfile(nlohmann::json::parse(file));
        std::shared_ptr<const engine::render::gltf::scene::GltfSceneAsset> asset;
        std::string error;
        if (!engine::render::gltf::scene::loadGltfSceneAsset(argv[2],asset,&error)) throw std::runtime_error(error);
        validateOutdoorProfileGeometry(authored,asset->sourceIdentity);
        CHECK(asset->stats.nodeCount>50&&asset->stats.vertexCount>1000&&asset->animations.empty());
        bool normal=false,emission=false;
        for (const auto& mat:asset->materials) {
            normal=normal||mat.hasNormalMap;
            emission=emission||mat.emissiveFactor[0]>0||mat.emissiveFactor[1]>0||mat.emissiveFactor[2]>0;
        }
        CHECK(normal&&emission);
        for (const auto& node:asset->nodes) CHECK(node.name.find("proxy")==std::string::npos&&node.name.find("BATTLE")==std::string::npos);
        if (configured) {
            OutdoorRain cover(*asset,{});
            OutdoorSurfaces surfaces(cover,asset->sourceIdentity);
            CHECK(surfaces.state().at("shelters")==2&&surfaces.state().at("puddles")==6);
            WeatherAcoustics field(cover,false),battle(cover,true);
            for (std::size_t i=0;i<4;++i) {
                const auto& source=field.sources()[i];
                CHECK(source.id==static_cast<int>(i+1));
                CHECK(source.id==battle.sources()[i].id&&source.position==battle.sources()[i].position);
            }
            const auto roof=cover.query({-18.5f,3.5f,-23},{0,20,0});
            CHECK(roof&&roof->point.y>4.7f&&roof->point.y<5.6f);
            CHECK(!cover.query({-18.5f,3.5f,-16},{0,20,0}));
            std::cout<<"PASS authored roof occlusion, surfaces, all four roof/drip sources and field/battle source identity\n";
        }
        std::cout<<nlohmann::json{{"identity",asset->sourceIdentity},{"nodes",asset->stats.nodeCount},
            {"vertices",asset->stats.vertexCount},{"triangles",asset->stats.indexCount/3},{"materials",asset->stats.materialCount},
            {"texture_bytes",asset->stats.retainedTextureBytes},{"normal_map",normal},{"emission",emission}}.dump()<<'\n';
    }
    std::cout<<"PASS outdoor profile bounds, geometry binding, absent default and optional native asset import\n";
    return 0;
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }
