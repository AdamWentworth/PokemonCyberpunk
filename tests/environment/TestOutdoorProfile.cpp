#include "game/environment/OutdoorProfile.h"
#include "game/environment/OutdoorRain.h"
#include "game/environment/OutdoorSurfaces.h"
#include "game/environment/OutskirtLighting.h"
#include "game/environment/WorldEnvironment.h"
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
    auto shadowData=data;
    shadowData["lights"][0]["shadow"]={{"angle",120},{"radius",3},{"fade_distance",12},{"fade_range",4},{"softness","extra_soft"},{"static_only",true}};
    const auto shadowProfile=parseOutdoorProfile(shadowData);
    const auto& shadow=shadowProfile.lights[0].shadow;
    CHECK(shadow.angle==120&&shadow.radius==3&&shadow.fadeDistance==12&&shadow.fadeRange==4&&shadow.staticOnly);
    CHECK(shadow.softness==engine::render::WorldShadowSoftness::ExtraSoft);
    for(const auto& bad:{nlohmann::json("unknown"),nlohmann::json(99)}) {
        auto invalidShadow=shadowData;invalidShadow["lights"][0]["shadow"]["softness"]=bad;reject(invalidShadow);
    }
    auto invalidShadow=shadowData;invalidShadow["lights"][0]["shadow"]["radius"]=-1;reject(invalidShadow);
    invalidShadow=shadowData;invalidShadow["lights"][0]["shadow"]["fade_range"]=0;reject(invalidShadow);
    auto invalid=data;invalid["schema"]="unknown";reject(invalid);
    invalid=data;invalid["lights"][0]["radius"]=-1;reject(invalid);
    invalid=data;invalid["lights"][0]["position"][0]=std::numeric_limits<double>::infinity();reject(invalid);
    invalid=data;invalid["lights"]=nlohmann::json::array();for(int i=0;i<5;++i)invalid["lights"].push_back(data["lights"][0]);reject(invalid);
    invalid=data;invalid["shelter_bounds"][0]={3,2,1,4};reject(invalid);
    invalid=data;invalid["puddles"][0][2]=0;reject(invalid);
    invalid=data;invalid["acoustics"].erase(1);reject(invalid);
    invalid=data;invalid["geometry_sha256"]="";reject(invalid);
    invalid=data;invalid["rain_cover_min_altitude"]=-.1;reject(invalid);
    invalid=data;invalid["rain_cover_excluded_nodes"]={"missing","missing"};reject(invalid);
    auto fixtureData=data;
    fixtureData["fixtures"]={{{"id","canopy-10"},{"node","Lamp"},{"material","Lens"},
        {"color",{.1,.3,1.}},{"emission",8.},{"weight",1},{"group",0},{"condition","flicker"}}};
    auto fixtureProfile=parseOutdoorProfile(fixtureData);
    CHECK(profile.fixtures.empty()&&fixtureProfile.fixtures.size()==1);
    CHECK(fixtureProfile.fixtures[0].emission==8.f);
    invalid=fixtureData; invalid["fixtures"][0]["emission"]=65; reject(invalid);
    invalid=fixtureData; invalid["fixtures"][0]["emission"]=-1; reject(invalid);
    invalid=fixtureData; invalid["fixtures"].push_back(invalid["fixtures"][0]); reject(invalid);
    for (const auto& bad:{nlohmann::json(-1),nlohmann::json(1),nlohmann::json(.5),nlohmann::json(4294967296ULL)}) {
        invalid=fixtureData; invalid["fixtures"][0]["group"]=bad; reject(invalid);
    }
    invalid=fixtureData; invalid["fixtures"][0]["color"][0]=1.01; reject(invalid);
    invalid=fixtureData; invalid["fixtures"][0]["condition"]="strobe"; reject(invalid);
    invalid=fixtureData; invalid["fixtures"][0]["weight"]=-1; reject(invalid);
    WorldEnvironment clock; clock.configure("night"); clock.configureWeather("clear");
    auto rectData=fixtureData;
    rectData["fixtures"][0]["condition"]="healthy";
    rectData["fixtures"][0]["rectangle"]={{"position",{0,4,0}}, {"half_u",{1,0,0}},
        {"half_v",{0,0,.2}}, {"range",14}, {"radiance",{18,2,6}}};
    auto second=rectData["fixtures"][0];second["id"]="other";second["material"]="Other lens";
    second["condition"]="dead";rectData["fixtures"].push_back(second);
    const auto rectProfile=parseOutdoorProfile(rectData);
    const auto rects=outskirtLighting(clock.snapshot(),true,&rectProfile);
    CHECK(rects.rectLights[0].radiance[0]==18&&rects.rectLights[1].radiance[0]==0);
    CHECK(rects.rectLights[0].halfV[2]==.2f);
    CHECK(rects.rectLights[0].response==engine::render::WorldRectLightResponse::FiniteLine);
    CHECK(rects.rectLights[0].shadowFilter==engine::render::WorldLocalShadowFilter::DistanceMoments);
    CHECK(engine::render::packWorldRectLights(rects)[1][3]==1);
    CHECK(engine::render::packWorldRectLights(outskirtLighting(clock.snapshot(),false,&rectProfile))==
          engine::render::WorldRectLightUniforms{});
    auto nativeData=rectData;
    nativeData["fixtures"][0]["rectangle"]["source"]={{"axis",{1,0,0}},{"radius",.2},{"length",1.6},
        {"intensity_scale",.8},{"cone",true},{"inner_angle",0},{"outer_angle",180}};
    const auto nativeProfile=parseOutdoorProfile(nativeData);
    const auto nativeLights=outskirtLighting(clock.snapshot(),true,&nativeProfile);
    CHECK(nativeLights.rectLights[0].response==engine::render::WorldRectLightResponse::FiniteSource);
    CHECK(nativeLights.rectLights[0].source.length==1.6f && nativeLights.rectLights[0].radiance[0]==18);
    CHECK(engine::render::packWorldRectLights(nativeLights)[66][3]==.8f);
    invalid=nativeData;invalid["fixtures"][0]["rectangle"]["source"]["axis"]={0,1,0};reject(invalid);
    invalid=nativeData;invalid["fixtures"][0]["rectangle"]["source"]["radius"]=.3;reject(invalid);
    invalid=nativeData;invalid["fixtures"][0]["rectangle"]["source"]["axis"]={.70710678,0,.70710678};reject(invalid);
    invalid=nativeData;invalid["fixtures"][0]["rectangle"]["source"]["length"]=2;reject(invalid);
    invalid=nativeData;invalid["fixtures"][0]["rectangle"]["source"]["softness"]=0;reject(invalid);
    invalid=rectData;invalid["fixtures"][0]["rectangle"]["half_v"]={1,0,0};reject(invalid);
    invalid=rectData;invalid["fixtures"][0]["rectangle"]["half_u"]={0,0,0};reject(invalid);
    invalid=rectData;invalid["fixtures"][0]["rectangle"]["radiance"][0]=-1;reject(invalid);
    invalid=rectData;invalid["fixtures"][0]["rectangle"]["position"][0]=std::numeric_limits<float>::infinity();reject(invalid);
    invalid=rectData;
    for(int i=2;i<17;++i) {
        auto extra=second;extra["id"]="extra-"+std::to_string(i);extra["material"]="extra-"+std::to_string(i);
        invalid["fixtures"].push_back(extra);
    }
    reject(invalid);
    const auto authoredLights=outskirtLighting(clock.snapshot(),true,&profile);
    const auto legacyLights=outskirtLighting(clock.snapshot(),true,nullptr);
    CHECK(authoredLights.localHazeAlbedo==.55f && authoredLights.localHazeAnisotropy==.25f);
    CHECK(authoredLights.localHazeDeferred && engine::render::packWorldEnvironment(authoredLights)[18][2]==0);
    CHECK(legacyLights.localHazeAlbedo==0);
    CHECK(authoredLights.hazeDensity==clock.snapshot().hazeDensity);
    CHECK(authoredLights.pointLights[0].position==profile.lights[0].position);
    CHECK(legacyLights.pointLights[0].position!=profile.lights[0].position);
    CHECK(outskirtLighting(clock.snapshot(),true,&profile).pointLights[0].position==authoredLights.pointLights[0].position);
    CHECK(!loadOutdoorProfile(""));
    auto atmosphere=clock.snapshot();
    auto fixture=fixtureProfile.fixtures[0];
    float minimum=1,maximum=0; int diminished=0;
    for(int i=0;i<12800;++i) {
        atmosphere.precipitationSeconds=i*.01;
        const float gain=outskirtFixtureGain(fixtureProfile,fixture,atmosphere,true);
        minimum=std::min(minimum,gain); maximum=std::max(maximum,gain);
        diminished+=gain<.7f;
        atmosphere.precipitationSeconds+=8192;
        CHECK(std::abs(gain-outskirtFixtureGain(fixtureProfile,fixture,atmosphere,true))<.0001f);
    }
    CHECK(minimum<.2f&&maximum==.8f&&diminished>0&&diminished<100);
    fixture.condition=FixtureCondition::Healthy;
    CHECK(outskirtFixtureGain(fixtureProfile,fixture,clock.snapshot(),true)==1);
    CHECK(outskirtFixtureGain(fixtureProfile,fixture,clock.snapshot(),false)==0);
    clock.advance(4,true); const auto paused=clock.snapshot(); clock.advance(5,false);
    CHECK(clock.snapshot().precipitationSeconds==paused.precipitationSeconds);
    CHECK(outskirtFixtureGain(fixtureProfile,fixture,clock.snapshot(),true)==
          outskirtFixtureGain(fixtureProfile,fixture,paused,true));
    clock.configure("noon");
    CHECK(outskirtFixtureGain(fixtureProfile,fixture,clock.snapshot(),true)==fixtureProfile.daylightLightGain);
    fixture.condition=FixtureCondition::Dead;
    CHECK(outskirtFixtureGain(fixtureProfile,fixture,clock.snapshot(),true)==0);
    engine::render::gltf::scene::GltfSceneAsset fixtureAsset;
    fixtureAsset.sourceIdentity=fixtureProfile.geometryIdentity;
    fixtureAsset.nodes.resize(1);fixtureAsset.nodes[0].name="Lamp";
    fixtureAsset.materials.resize(1);fixtureAsset.materials[0].name="Lens";
    fixtureAsset.primitives.resize(1);fixtureAsset.primitives[0].nodeIndex=0;fixtureAsset.primitives[0].materialIndex=0;
    OutskirtFixtureBinding binding, battleBinding;
    binding.bind(fixtureAsset,&fixtureProfile);battleBinding.bind(fixtureAsset,&fixtureProfile);
    binding.update(paused,true);battleBinding.update(paused,true);
    CHECK(binding.state()==battleBinding.state());
    CHECK(binding.update(paused,true)[0][2]>1.f);
    CHECK((binding.update(paused,false)[0]==std::array<float,3>{}));
    // Capture must retain signs/screens, suppress analytic rectangles only, and
    // leave normal emission/state intact across field and battle passes.
    auto captureProfile=fixtureProfile;
    captureProfile.fixtures[0].rectangle=rectProfile.fixtures[0].rectangle;
    auto signFixture=fixtureProfile.fixtures[0];
    signFixture.id="sign";signFixture.material="Sign";
    captureProfile.fixtures.push_back(signFixture);
    auto captureAsset=fixtureAsset;
    captureAsset.materials.resize(3);captureAsset.materials[1].name="Sign";
    captureAsset.materials[2].emissiveFactor={.2f,.4f,.6f};
    captureAsset.primitives.push_back(captureAsset.primitives[0]);
    captureAsset.primitives[1].materialIndex=1;
    OutskirtFixtureBinding captureBinding;
    captureBinding.bind(captureAsset,&captureProfile);
    for(auto condition:{FixtureCondition::Healthy,FixtureCondition::Dim,FixtureCondition::Flicker,FixtureCondition::Dead}) {
        captureProfile.fixtures[0].condition=captureProfile.fixtures[1].condition=condition;
        const auto mainSpan=captureBinding.update(paused,true);
        const std::vector<std::array<float,3>> main(mainSpan.begin(),mainSpan.end());
        const auto mainState=captureBinding.state();
        const auto reflected=captureBinding.update(paused,true,true);
        CHECK((reflected[0]==std::array<float,3>{}));
        CHECK(reflected[1]==main[1]&&reflected[2]==main[2]);
        CHECK(captureBinding.state()==mainState);
        CHECK(captureBinding.update(paused,true)[0]==main[0]);
        const auto disabled=captureBinding.update(paused,false,true);
        CHECK((disabled[0]==std::array<float,3>{}&&disabled[1]==std::array<float,3>{}));
    }
    captureBinding.bind(captureAsset,nullptr);
    CHECK(captureBinding.update(paused,true,true).empty());
    fixtureAsset.nodes[0].name="Wrong target"; rejected=false;
    try { binding.bind(fixtureAsset,&fixtureProfile); } catch(const std::exception&) { rejected=true; }
    CHECK(rejected);
    const bool configured=argc==4&&std::string(argv[3])=="--configured";
    CHECK((configuredOutdoorProfile()!=nullptr)==configured);
    if (argc>=3) {
        std::ifstream file(argv[1]);CHECK(file.good());
        const auto authored=parseOutdoorProfile(nlohmann::json::parse(file));
        std::shared_ptr<const engine::render::gltf::scene::GltfSceneAsset> asset;
        std::string error;
        if (!engine::render::gltf::scene::loadGltfSceneAsset(argv[2],asset,&error)) throw std::runtime_error(error);
        validateOutdoorProfileGeometry(authored,asset->sourceIdentity);
        OutskirtFixtureBinding nativeFixtures; nativeFixtures.bind(*asset,&authored);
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
            if (surfaces.state().at("shelters")!=2||surfaces.state().at("puddles")!=authored.puddles.size())
                throw std::runtime_error("Authored surfaces: "+surfaces.state().dump());
            WeatherAcoustics field(cover,false),battle(cover,true);
            for (std::size_t i=0;i<4;++i) {
                const auto& source=field.sources()[i];
                CHECK(source.id==static_cast<int>(i+1));
                CHECK(source.id==battle.sources()[i].id&&source.position==battle.sources()[i].position);
            }
            const auto roof=cover.query({-18.5f,3.5f,-23},{0,20,0});
            CHECK(roof&&roof->point.y>4.7f&&roof->point.y<5.6f);
            const auto& uncovered=authored.acoustics[0].ground;
            CHECK(!cover.query({uncovered[0],3.5f,uncovered[1]},{0,20,0}));
            std::cout<<"PASS authored roof occlusion, surfaces, all four roof/drip sources and field/battle source identity\n";
        }
        std::cout<<nlohmann::json{{"identity",asset->sourceIdentity},{"nodes",asset->stats.nodeCount},
            {"vertices",asset->stats.vertexCount},{"triangles",asset->stats.indexCount/3},{"materials",asset->stats.materialCount},
            {"texture_bytes",asset->stats.retainedTextureBytes},{"normal_map",normal},{"emission",emission}}.dump()<<'\n';
    }
    std::cout<<"PASS outdoor profile bounds, geometry binding, absent default and optional native asset import\n";
    return 0;
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }
