#include "game/environment/OutdoorRain.h"
#include "game/environment/RainArt.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <iostream>
#include <chrono>
#include "engine/core/Environment.h"

using namespace cyberpunk::environment;
using namespace engine::render;
#define CHECK(x) do { if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+": " #x); } while(false)
template<class F> void rejects(F f) {bool failed=false;try{f();}catch(const std::exception&){failed=true;}CHECK(failed);}
RainCoverQuery plane(float slope,bool admitted=true) {
    return [=](glm::vec3 p,glm::vec3 d)->std::optional<RainHit> {
        const float t=(slope*p.x-p.y)/(d.y-slope*d.x);
        if(t<0||t>1) return {};
        return RainHit{p+d*t,glm::normalize(glm::vec3(-slope,1,0)),t,0,admitted};
    };
}
int main(int argc,char** argv) try {
    CHECK(argc==2);const std::filesystem::path root(argv[1]);
    const auto config=RainHybridExperiment::load(root/"config/environment/rain_hybrid_experiment.json");
    CHECK(parseRainStyle("hybrid-experiment")==RainStyle::HybridExperiment);
    CHECK(config.phaseSeconds==60);
    for(float speed:{cp2077::near.speed,cp2077::far.speed}) {
        const float convergence=1/(1.4f*speed);
        float earlyMin=1,earlyMax=0,warmMin=1,warmMax=0;
        for(int i=0;i<1000;++i) {
            const float h=(i+.5f)/1000;
            const float early=cp2077::phase(convergence,h,speed),warm=cp2077::phase(convergence+config.phaseSeconds,h,speed);
            earlyMin=std::min(earlyMin,early);earlyMax=std::max(earlyMax,early);
            warmMin=std::min(warmMin,warm);warmMax=std::max(warmMax,warm);
        }
        CHECK(earlyMax-earlyMin<.00001f && warmMax-warmMin>.95f);
    }
    CHECK(config.spread("Desert rock") && config.spread("Station fittings"));
    CHECK(!config.spread("Ground | ochre hardpan sand and gravel") && !config.spread("unknown"));
    CHECK(!config.spreadAt(false,0) && config.spreadAt(false,.001f) && config.spreadAt(true,0));
    std::ifstream configFile(root/"config/environment/rain_hybrid_experiment.json");
    auto valid=nlohmann::json::parse(configFile);
    auto bad=valid;bad["spread_materials"]={"rock","rock"};rejects([&]{RainHybridExperiment::parse(bad);});
    bad=valid;bad["impact_radius_heavy"]=-1;rejects([&]{RainHybridExperiment::parse(bad);});
    bad=valid;bad["solid_impacts_per_square_metre_second"]=100000;rejects([&]{RainHybridExperiment::parse(bad);});
    bad=valid;bad["distant_haze_start_metres"]=0;rejects([&]{RainHybridExperiment::parse(bad);});
    float previous=0;
    for(int i=0;i<=1000;++i) {
        const auto v=config.visual({},i/1000.f);
        CHECK(v.sprayOpacity==0 && v.glowOpacity==0 && v.mistOpacity==0);
        CHECK(v.impactRadius>=previous && invalidRainSetting(v).empty());previous=v.impactRadius;
        CHECK(invalidRainSetting(config.waterVisual({},i/1000.f)).empty());
    }
    // Real game collision path: a hard roof must remain the first hit over soft soil.
    gltf::scene::GltfSceneAsset asset;
    for(const auto* name:{"Ground | ochre hardpan sand and gravel","Station fittings"}) {
        gltf::scene::GltfSceneMaterial m;m.name=name;asset.materials.push_back(m);
    }
    asset.nodes.emplace_back();
    const auto add=[&](float extent,float height,int material) {
        gltf::scene::GltfScenePrimitive p;p.nodeIndex=0;p.materialIndex=material;
        for(const auto pos:{glm::vec3(-extent,height,-extent),glm::vec3(-extent,height,extent),glm::vec3(extent,height,extent),glm::vec3(extent,height,-extent)}) {
            IRenderBackend::WorldMeshVertex v;v.x=pos.x;v.y=pos.y;v.z=pos.z;p.vertices.push_back(v);
        }
        p.indices={0,1,2,0,2,3};asset.primitives.push_back(p);
    };
    add(20,0,0);add(2,3,1);
    // A relocated project must not silently read the build machine's rain inputs.
    const auto input=[](const char* name,const std::string& value) {
#ifdef _WIN32
        CHECK(_putenv_s(name,value.c_str())==0);
#else
        CHECK((value.empty()?unsetenv(name):setenv(name,value.c_str(),1))==0);
#endif
    };
    const auto oldRainRoot=engine::env::get("PHLOSION_CP2077_RAIN_ROOT").value_or("");
    const auto oldStyle=engine::env::get("PHLOSION_RAIN_STYLE").value_or("");
    const auto relocated=std::filesystem::temp_directory_path()/
        ("cyberpunk-rain-root-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    CHECK(!std::filesystem::exists(relocated));
    input("PHLOSION_BATTLE_POKEMON_ROOT",relocated.string());
    input("PHLOSION_CP2077_RAIN_ROOT","");
    CHECK(configuredCp2077RainPackage()==relocated/".phlosion/cp2077-rain/v1");
    for(const auto* version:{"v2","v3","v4"}) {
        input("PHLOSION_RAIN_STYLE",std::string("cp2077-")+version);
        CHECK(configuredCp2077RainV2Package()==relocated/".phlosion/cp2077-rain"/version);
    }
    const auto relocatedConfig=relocated/"config/environment/rain_hybrid_experiment.json";
    const auto missingInput=[&](const std::string& expected) {
        bool matched=false;
        try { OutdoorRain wrongRoot(asset,{},nullptr,RainStyle::HybridExperiment); }
        catch(const std::exception& error) { matched=std::string(error.what()).find(expected)!=std::string::npos; }
        CHECK(matched);
    };
    missingInput(relocatedConfig.string());
    std::filesystem::create_directories(relocatedConfig.parent_path());
    std::filesystem::copy_file(root/"config/environment/rain_hybrid_experiment.json",relocatedConfig);
    missingInput("CP2077-v4 rain package is missing");
    std::filesystem::remove(relocatedConfig);
    std::filesystem::remove(relocated/"config/environment");
    std::filesystem::remove(relocated/"config");
    std::filesystem::remove(relocated);
    input("PHLOSION_BATTLE_POKEMON_ROOT",root.string());
    input("PHLOSION_CP2077_RAIN_ROOT",oldRainRoot);
    input("PHLOSION_RAIN_STYLE",oldStyle);
    asset.generation=1;
    OutdoorRain outdoor(asset,{},nullptr,RainStyle::HybridExperiment);
    auto hit=outdoor.query({0,10,0},{0,-20,0});CHECK(hit && hit->spawnImpact && std::abs(hit->point.y-3)<.001f);
    hit=outdoor.query({5,10,0},{0,-20,0});CHECK(hit && !hit->spawnImpact && std::abs(hit->point.y)<.001f);
    CHECK(outdoor.state()["surface_rules"].size()==2);
    OutdoorRain sameRules(asset,{},nullptr,RainStyle::HybridExperiment,outdoor.cover());
    OutdoorRain differentRules(asset,{},nullptr,RainStyle::Current,outdoor.cover());
    CHECK(sameRules.cover()==outdoor.cover() && differentRules.cover()!=outdoor.cover());
    CHECK(sameRules.state()["surface_rules"]==outdoor.state()["surface_rules"]);
    hit=sameRules.query({5,10,0},{0,-20,0});CHECK(hit && !hit->spawnImpact);
    hit=differentRules.query({5,10,0},{0,-20,0});CHECK(hit && hit->spawnImpact);

    WorldEnvironmentLighting e;e.enabled=true;e.rainIntensity=1;e.ambientRadiance={.3f,.3f,.3f};e.precipitationSeed=417;
    const auto haze=outdoor.presentationEnvironment(e);
    CHECK(haze.distantHazeStart==60 && haze.distantHazeDensity>0 && haze.distantHazeMaxOpacity<=.3f);
    CHECK(haze.hazeDensity==e.hazeDensity && haze.precipitationSeconds==e.precipitationSeconds);
    const auto packed=packWorldEnvironment(haze);
    CHECK(packed[5][3]==haze.distantHazeDensity && packed[9][2]==60 && packed[9][3]==haze.distantHazeMaxOpacity);
    {
        auto strength=e;strength.rainIntensity=0;
        CHECK(outdoor.presentationEnvironment(strength).distantHazeDensity==0);
        strength.rainIntensity=.2f;const auto light=outdoor.presentationEnvironment(strength);
        strength.rainIntensity=.5f;const auto medium=outdoor.presentationEnvironment(strength);
        CHECK(light.distantHazeDensity>0 && light.distantHazeDensity<medium.distantHazeDensity*.1f);
        CHECK(haze.distantHazeDensity>medium.distantHazeDensity*3);
        CHECK(light.distantHazeStart==haze.distantHazeStart && medium.distantHazeStart==haze.distantHazeStart);
    }
    {
        // A one-square-metre rock gets regular events, independent of hidden R7 drops.
        const auto smallRock=[ground=plane(0)](glm::vec3 p,glm::vec3 d) {
            auto h=ground(p,d);if(h) h->spawnImpact=std::abs(h->point.x)<.5f&&std::abs(h->point.z)<.5f;return h;
        };
        const auto noWater=[](auto,auto){return 0.f;};
        std::array<std::size_t,3> totals{};
        for(std::size_t strength=0;strength<3;++strength) {
            e.rainIntensity=std::array{.2f,.5f,1.f}[strength];RainSurfaceImpacts emitter;std::set<std::uint32_t> ids;
            for(int tick=0;tick<300;++tick) {
                e.precipitationSeconds=tick/30.;
                const auto frame=emitter.build(e,{0,2,0},1,smallRock,{},noWater,config);
                CHECK(frame.queries<=RainSurfaceImpacts::maxQueries && frame.cached<=RainSurfaceImpacts::maxCache);
                CHECK(frame.solid.size()<=RainSurfaceImpacts::maxSolid && frame.water.empty());
                for(const auto& h:frame.solid) ids.insert(h.id);
            }
            totals[strength]=ids.size();
        }
        CHECK(totals[2]>50 && totals[2]<110 && totals[0]<totals[1] && totals[1]<totals[2]);
        std::cout<<"1m2 rock events in 10s at 20/50/100%: "<<totals[0]<<'/'<<totals[1]<<'/'<<totals[2]<<'\n';
        e.rainIntensity=1;e.precipitationSeconds=1;
        RainSurfaceImpacts emitter;
        // Actual water well outside all legacy authored rectangles.
        const std::array puddles{RainImpactRegion{{-100,-100},{.6f,.6f}}};
        const auto puddle=[](glm::vec3 p,glm::vec3){return std::abs(p.y)<.01f&&glm::length(glm::vec2(p.x-8,p.z))<.8f?1.f:0.f;};
        const auto ground=plane(0);
        auto first=emitter.build(e,{8,2,0},1,ground,puddles,puddle,config);
        for(unsigned frame=0;first.water.empty()&&frame<60;++frame) {
            e.precipitationSeconds+=1./60;first=emitter.build(e,{8,2,0},1,ground,puddles,puddle,config);
        }
        CHECK(!first.water.empty());const auto accepted=e.precipitationSeconds;
        for(const auto& hit:first.water) CHECK(glm::length(glm::vec2(hit.point.x-8,hit.point.z))+
            config.waterRadius*1.2f+config.waterLifetime*config.waterGrowth+.009f<.8f);
        const auto frozen=emitter.build(e,{8.02f,2,0},1,ground,puddles,puddle,config);
        CHECK(frozen.queries==0 && frozen.water.size()==first.water.size());
        for(const auto& a:first.water) {
            const auto b=std::find_if(frozen.water.begin(),frozen.water.end(),[&](const auto& h){return h.id==a.id;});
            CHECK(b!=frozen.water.end() && b->age==a.age && b->point==a.point);
        }
        e.precipitationSeconds=.5;
        const auto older=emitter.build(e,{8,2,0},1,ground,puddles,puddle,config);
        CHECK(older.water.size()==first.water.size() && older.water.front().age==first.water.front().age);
        CHECK(emitter.build(e,{8,2,0},1,ground,puddles,noWater,config).water.empty());
        e.rainIntensity=0;
        CHECK(emitter.build(e,{8,2,0},1,ground,puddles,puddle,config).water.size()==first.water.size());
        e.precipitationSeconds=accepted+2;
        CHECK(emitter.build(e,{8,2,0},1,ground,puddles,puddle,config).water.empty());
        e.rainIntensity=1;e.precipitationSeconds=accepted;
        const auto reset=emitter.build(e,{8,2,0},2,ground,puddles,puddle,config);
        CHECK(reset.water.size()==first.water.size());
        e.precipitationSeconds=8191;
        CHECK(emitter.build(e,{8,2,0},1,ground,puddles,puddle,config).water.front().age==first.water.front().age);
        RainSurfaceImpacts roof;
        const auto roofQuery=[&](auto p,auto d){return outdoor.query(p,d);};
        e.precipitationSeconds=1;
        const auto underRoof=[](glm::vec3 p,glm::vec3){return std::abs(p.y)<.01f&&glm::length(glm::vec2(p.x,p.z))<.8f?1.f:0.f;};
        CHECK(roof.build(e,{0,2,0},1,roofQuery,puddles,underRoof,config).water.empty());
    }
    e.rainIntensity=1;e.precipitationSeconds=0;
    RainLayerSettings bands{{RainBandSettings{1,.45f,.65f,.9f,.75f,0,1,8,2,2},
        RainBandSettings{1,.75f,1,.85f,1,4,2,16,4,4},RainBandSettings{1,.45f,1.4f,.65f,1.25f,10,6,32,8,8}}};
    RainMotion motion{};motion.generation=1;
    for(float slope:{0.f,.4f,-.4f}) {
        RainVolume rain;prepareRainArt(rain,{},true);
        const auto v=config.visual({},1);
        const auto counts=rain.build(e,{0,3,0},plane(slope),v,&motion,&bands);
        CHECK(counts.impacts>0 && counts.sprayQuads==0 && counts.glowQuads==0 && counts.mistQuads==0);
        const auto vertices=std::vector(rain.impactVertices().begin(),rain.impactVertices().end());
        for(const auto& p:vertices) CHECK((p.y-slope*p.x)/std::sqrt(1+slope*slope)>-.001f);
        rain.build(e,{.1f,3,.1f},plane(slope),v,&motion,&bands);
        CHECK(vertices.size()==rain.impactVertices().size());
        for(std::size_t i=0;i<vertices.size();++i) {
            const auto& a=vertices[i];const auto& b=rain.impactVertices()[i];
            CHECK(a.x==b.x&&a.y==b.y&&a.z==b.z&&a.u==b.u&&a.v==b.v);
        }
        e.rainIntensity=0;CHECK(rain.build(e,{0,3,0},plane(slope),v,&motion,&bands).impacts==0);
        e.rainIntensity=1;++motion.generation;
        CHECK(rain.build(e,{0,3,0},plane(slope),v,&motion,&bands).impacts==counts.impacts);
    }
    // Filtering CP splashes must never erase the cover/depth inputs for falling rain.
    const auto package=root/".phlosion/cp2077-rain/v4";
    Cp2077RainV2 cp(package,true,true), filtered(package,true,true);
    const glm::vec3 camera(0,1.6f,0);
    const auto vp=glm::perspective(glm::radians(60.f),16.f/9,.1f,200.f)*glm::lookAt(camera,camera+glm::vec3(0,0,-1),{0,1,0});
    e.precipitationSeconds=1;
    cp.build(e,camera,glm::value_ptr(vp),plane(0));
    filtered.build(e,camera,glm::value_ptr(vp),plane(0),[](auto,auto)->std::optional<RainHit>{return {};});
    CHECK(cp.state()["impacts"]==0);
    CHECK(filtered.state()["queries"].get<int>()>=2048);
    e.precipitationSeconds+=.1;
    cp.build(e,camera,glm::value_ptr(vp),plane(0));
    filtered.build(e,camera,glm::value_ptr(vp),plane(0),[](auto,auto)->std::optional<RainHit>{return {};});
    CHECK(cp.state()["impacts"]>0 && filtered.state()["impacts"]==0);
    CHECK(cp.state()["drops"]==filtered.state()["drops"] && cp.state()["far_triangles"]==filtered.state()["far_triangles"]);
    const auto living=cp.state()["impacts"];
    e.rainIntensity=0;cp.build(e,camera,glm::value_ptr(vp),plane(0));
    CHECK(cp.state()["impacts"]==living);
    e.enabled=false;cp.build(e,camera,glm::value_ptr(vp),plane(0));
    CHECK(cp.state()["impacts"]==0 && cp.state()["drops"]==0);
    e.enabled=true;cp.build(e,camera,glm::value_ptr(vp),plane(0));
    CHECK(cp.state()["impacts"]==living);
    e.precipitationSeconds+=.2;cp.build(e,camera,glm::value_ptr(vp),plane(0));CHECK(cp.state()["impacts"]==0);
    e.rainIntensity=1;cp.build(e,camera,glm::value_ptr(vp),plane(0),{},4);
    e.precipitationSeconds+=.1;cp.build(e,camera,glm::value_ptr(vp),plane(0),{},4);
    const auto current=std::vector(cp.splashVertices().begin(),cp.splashVertices().end());CHECK(!current.empty());
    e.precipitationSeconds-=.05;cp.build(e,camera,glm::value_ptr(vp),plane(0),{},4);
    CHECK(cp.splashVertices().size()==current.size());
    for(unsigned i=0;i<current.size();++i)CHECK(current[i].x==cp.splashVertices()[i].x&&current[i].a==cp.splashVertices()[i].a);
    std::cout<<"Hybrid: material/roof routing, water precedence, continuous settings, dry/reset, slope/orbit geometry and independent CP splash filter passed\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
