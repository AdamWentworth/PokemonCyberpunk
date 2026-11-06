#define SDL_MAIN_HANDLED
#include "game/environment/WorldEnvironmentInput.h"
#include "game/environment/OutskirtLighting.h"
#include "game/environment/OutdoorProfile.h"
#include <chrono>
#include <filesystem>
#include "game/environment/OutskirtShadowCache.h"
#include "game/environment/OutskirtReflections.h"
#include "game/environment/OutdoorRain.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include "engine/render/AtmosphereSky.h"
#include "engine/render/vulkan/VulkanWorldViewState.h"
#include <cmath>
#include "engine/render/WorldDirectionalShadowPolicy.h"
#include <glm/gtc/type_ptr.hpp>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejected(F action) { bool failed=false;try { action(); } catch (const std::runtime_error&) { failed=true; } check(failed,"Invalid input accepted"); }
}
int main() {
    try {
    const auto preferencesPath=std::filesystem::temp_directory_path()/("cyberpunk-environment-settings-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".json");
    struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code ignored;std::filesystem::remove(path,ignored);}} cleanup{preferencesPath};
    SDL_setenv("CYBERPUNK_GRAPHICS_SETTINGS_PATH",preferencesPath.string().c_str(),1);
    cyberpunk::settings::initializeGraphicsSettings("medium");
    using Q=engine::render::WorldTemporalReflectionQuality;
    for(const auto& [name,tier]:std::array<std::pair<const char*,Q>,4>{{
            {"low",Q::Low},{"MEDIUM",Q::Medium},{"high",Q::High},{"ultra",Q::Ultra}}})
        check(cyberpunk::environment::outskirtGraphicsQuality(name)==tier,"Quality parsing failed");
    for(const char* name:{"medum","reference",""}) {
        bool invalid=false;
        try{(void)cyberpunk::environment::outskirtGraphicsQuality(name);}
        catch(const std::invalid_argument&){invalid=true;}
        check(invalid,"Unknown quality silently changed the requested renderer");
    }
    const auto medium=cyberpunk::settings::presetSettings(cyberpunk::settings::GraphicsPreset::Medium);
    check(medium.reflections==2&&medium.ambientOcclusion==1,"Medium reflection/contact budget");
    const auto probes=cyberpunk::environment::outskirtPlacedProbes();
    check(probes[0].position!=probes[1].position,"Placed probes share a capture position");
    for(const auto& probe:probes) {
        check(probe.sampling==engine::render::WorldLocalReflectionSampling::PreparedRadiance && probe.resolution==128,
            "Placed probes must retain prepared radiance at the qualified size");
        const int count=engine::render::worldLocalReflectionCaptureViewCount(probe);
        check(count==6,"Placed probes require all six cube faces");
        for(int face=0;face<count;++face) {
            const auto view=engine::render::makeWorldLocalReflectionFace(probe,face);
            engine::render::ModelRenderFrame model;
            cyberpunk::environment::applyOutskirtReflectionView(model,view);
            const auto actual=glm::perspective(glm::radians(model.verticalFovDegrees),float(model.width)/model.height,model.nearPlane,model.farPlane)*
                glm::lookAt(glm::make_vec3(model.cameraPosition),glm::make_vec3(model.cameraTarget),glm::make_vec3(model.cameraUp));
            for(int i=0;i<16;++i)check(std::abs(glm::value_ptr(actual)[i]-view.viewProjection[i])<.00001f,"Native actor reflection camera differs from field camera");
        }
    }
    {
        using namespace engine::render::gltf::scene;
        GltfSceneAsset asset;asset.sourceIdentity="cache-field";asset.generation=1;asset.nodes.resize(1);
        GltfScenePose pose;pose.assetIdentity=asset.sourceIdentity;pose.assetGeneration=1;pose.global={glm::mat4(1)};
        const auto key=cyberpunk::environment::outskirtShadowCacheKey(1,asset,pose,{});
        check(key.scene==1 && key.revision!=0,"Rigid field cache not eligible");
        pose.global[0][3].x=2;
        check(cyberpunk::environment::outskirtShadowCacheKey(1,asset,pose,{})!=key,"Moved field node retained cache identity");
        pose.global[0]=glm::mat4(1);
        const std::array excluded{0};
        check(cyberpunk::environment::outskirtShadowCacheKey(1,asset,pose,excluded)!=key,"Removed field node retained cache identity");
        check(cyberpunk::environment::outskirtShadowCacheKey(2,asset,pose,{})!=key,"Scene replacement retained cache identity");
        asset.generation=pose.assetGeneration=2;
        check(cyberpunk::environment::outskirtShadowCacheKey(1,asset,pose,{})!=key,"Reimported geometry/alpha retained cache identity");
        asset.skins.resize(1);
        check(!cyberpunk::environment::outskirtShadowCacheKey(1,asset,pose,{}).scene,"Skinned field entered static cache");
        asset.skins.clear();asset.animations.resize(1);
        check(!cyberpunk::environment::outskirtShadowCacheKey(1,asset,pose,{}).scene,"Animated field entered static cache");
    }
    using cyberpunk::environment::WorldEnvironment;
    WorldEnvironment legacy;legacy.configure("legacy");
    check(engine::render::packWorldEnvironment(legacy.snapshot())==engine::render::WorldEnvironmentUniforms{},"Legacy is not disabled");
    for (int rate : {15,30,60,144}) {
        WorldEnvironment world;world.configure("cycle",23,120);
        for (int i=0;i<rate*10;++i) world.advance(1.0/rate,true);
        check(std::abs(world.hour()-1)<1e-9,"Environment rate dependence or midnight discontinuity");
        const auto before=world.hour();world.advance(90,false);check(world.hour()==before,"Inactive environment advanced");
        const auto first=world.snapshot();
        check(world.snapshot(.01,true).sunDirection!=first.sunDirection && world.hour()==before,"Presentation interpolation mutated world time");for (int i=0;i<10;++i) world.snapshot();
        check(world.hour()==before && world.snapshot().sunDirection==first.sunDirection,"Draw advanced environment");
        world.scrub(-2);check(std::abs(world.hour()-23)<1e-9 && !world.cycling(),"Scrub failed");
        world.reset();check(world.hour()==23 && world.cycling(),"Stop did not restore configured state");
    }
    WorldEnvironment noon,sunset,night;
    noon.configure("noon");sunset.configure("sunset");night.configure("night");
    WorldEnvironment cloudy,overcast;
    cloudy.configure("noon");cloudy.configureWeather("cloudy");
    overcast.configure("noon");overcast.configureWeather("overcast");
    check(noon.weatherCoverage()==0 && cloudy.weatherCoverage()==.5 && overcast.weatherCoverage()==.93,
        "Weather presets do not provide distinct coverage");
    check(overcast.snapshot().sunRadiance==cloudy.snapshot().sunRadiance &&
        cloudy.snapshot().sunRadiance==noon.snapshot().sunRadiance,"Cloud sunlight was attenuated twice");
    check(overcast.snapshot().clouds.density>cloudy.snapshot().clouds.density &&
        cloudy.snapshot().sky.turbidity>noon.snapshot().sky.turbidity,"Weather omitted cloud density or atmospheric turbidity");
    check(overcast.snapshot().hazeDensity > noon.snapshot().hazeDensity &&
        overcast.snapshot().sunDirection == noon.snapshot().sunDirection,"Weather changed solar position or omitted haze");
    const auto clearPacket = engine::render::packWorldEnvironment(noon.snapshot());
    for (int i = 9; i < 12; ++i) check(clearPacket[i]==std::array<float,4>{},"Clear sky retained cloud uniforms");
    // Daylight sky must retain chroma in this scene's normalized radiance range.
    for(double hour:{9.3,12.0,16.0}) {
        WorldEnvironment clear;clear.configure("noon",hour);clear.configureWeather("clear");
        const auto env=clear.snapshot();
        const auto model=engine::render::prepareSkyModel(env.sky.turbidity,env.sky.groundReflectance,std::asin(env.sunDirection[1]));
        const auto rgb=engine::render::evaluateSkyModel(model,.5f,-.2f);
        const float red=rgb[0]*env.sky.domeColor[0],blue=rgb[2]*env.sky.domeColor[2];
        check(env.hazeDensity<.001f,"Clear weather retained dense fog");
        check(blue>red*1.5f&&blue<1.5f,"Clear daytime sky is washed out or lost blue scattering");
    }
    const auto seededInitial = cloudy.snapshot();
    {
        WorldEnvironment wind;wind.configure("noon");wind.configureWeather("clear");wind.setWind({18,5});
        wind.advance(10,true);wind.setWind({-8,12});wind.advance(5,true);
        const auto live=wind.snapshot();
        check(live.precipitationWindIntegrated &&
              live.precipitationWindOffset==std::array<double,2>{140,110},
              "Wind must integrate previous velocities, including dry weather");
        wind.advance(50,false);
        check(wind.snapshot().precipitationWindOffset==live.precipitationWindOffset,"Paused wind moved");
        check(wind.snapshot(.5,true).precipitationWindOffset==std::array<double,2>{136,116} &&
              wind.snapshot().precipitationWindOffset==live.precipitationWindOffset,"Wind interpolation mutated simulation");
        wind.scrub(3);
        check(wind.snapshot().precipitationWindOffset==live.precipitationWindOffset,"Day scrub changed wind history");
        wind.advance(8192,true);
        check(wind.snapshot().precipitationWindOffset==std::array<double,2>{140-8.*8192,110+12.*8192},
              "Rain texture clock wrap reset wind integration");
        wind.reset();wind.setWind({18,5});
        check(wind.snapshot().precipitationWindOffset==std::array<double,2>{} &&
              wind.windMetresPerSecond()==std::array<float,2>{18,5},"Reset did not reset wind state");
        bool invalid=false;try {wind.setWind({0,std::numeric_limits<float>::infinity()});}
        catch(const std::invalid_argument&){invalid=true;}check(invalid,"Invalid wind accepted");
        check(wind.windMetresPerSecond()==std::array<float,2>{18,5},"Invalid wind mutated state");
    }
    cloudy.advance(10,false);
    check(cloudy.snapshot().cloudOffsets==seededInitial.cloudOffsets,"Inactive wind advanced");
    cloudy.advance(10,true);
    check(cloudy.hour()==12 && cloudy.snapshot().cloudOffsets!=seededInitial.cloudOffsets,
        "Wind depends on the day/night cycle");
    const auto beforeInterpolation = cloudy.snapshot();
    check(cloudy.snapshot(.5,true).cloudOffsets!=beforeInterpolation.cloudOffsets &&
        cloudy.snapshot().cloudOffsets==beforeInterpolation.cloudOffsets,"Weather interpolation mutated state or froze at fixed hour");
    cloudy.reset();
    check(cloudy.snapshot().cloudOffsets==seededInitial.cloudOffsets && cloudy.weatherCoverage()==.5,
        "Stop did not restore weather and wind seed");
    WorldEnvironment differentlySeeded;differentlySeeded.configure("noon");differentlySeeded.configureWeather("cloudy",418);
    check(differentlySeeded.snapshot().cloudOffsets!=seededInitial.cloudOffsets,"Weather seed did not change cloud placement");
    WorldEnvironment nearWindWrap;nearWindWrap.configure("noon");nearWindWrap.configureWeather("cloudy");nearWindWrap.setWind({18,5});
    const double untilWindWrap=(1-nearWindWrap.snapshot().cloudOffsets[0])/(18*.11/600);
    nearWindWrap.advance(untilWindWrap-1e-6,true);
    const auto nearWrap=nearWindWrap.snapshot();
    check(nearWrap.cloudOffsets[0]<1 && engine::render::packWorldEnvironment(nearWrap)[10]==nearWrap.cloudOffsets,
        "Float rounding broke the periodic wind packet at wrap");
    WorldEnvironment cycleReference;cycleReference.configure("noon");cycleReference.configureWeather("cycle",417,180);
    cycleReference.advance(17,true);
    for (int rate : {15,30,60,144}) {
        WorldEnvironment weather;weather.configure("noon");weather.configureWeather("cycle",417,180);
        for (int i = 0; i < rate*17; ++i) weather.advance(1./rate,true);
        check(std::abs(weather.weatherCoverage()-cycleReference.weatherCoverage())<1e-9,
            "Weather cycle is update-rate dependent");
        const auto expected = cycleReference.snapshot(),actual = weather.snapshot();
        for (int i = 0; i < 4; ++i) check(std::abs(actual.cloudOffsets[i]-expected.cloudOffsets[i])<1e-6f,
            "Wind is update-rate dependent");
        const double beforePause = weather.weatherCoverage();weather.advance(120,false);
        check(weather.weatherCoverage()==beforePause,"Inactive weather cycle advanced");
        weather.toggleWeatherCycle();check(!weather.weatherCycling() && std::abs(weather.weatherCoverage()-beforePause)<1e-12,
            "Freezing weather jumped coverage");
        weather.advance(10,true);check(weather.weatherCoverage()==beforePause,"Frozen weather coverage changed");
        weather.toggleWeatherCycle();check(std::abs(weather.weatherCoverage()-beforePause)<1e-12,
            "Resuming weather jumped coverage");
    }
    WorldEnvironment transition;transition.configure("noon");transition.configureWeather("clear");
    transition.transitionWeather("overcast",12);transition.advance(6,true);
    check(std::abs(transition.weatherCoverage()-.465)<1e-12 && transition.weatherTransitioning(),
        "Weather transition midpoint is discontinuous");
    const double interrupted = transition.weatherCoverage();transition.transitionWeather("clear",12);
    check(transition.weatherCoverage()==interrupted,"Interrupting weather jumped coverage");
    transition.advance(6,false);check(transition.weatherCoverage()==interrupted,"Paused weather transition advanced");
    transition.advance(12,true);check(transition.weatherCoverage()==0 && !transition.weatherTransitioning(),
        "Weather transition did not settle");
    transition.transitionWeather("overcast",0);check(transition.weatherCoverage()==.93,"Immediate authored weather failed");
    transition.reset();check(transition.weatherCoverage()==0 && !transition.weatherCycling(),"Stop retained a weather override");
    WorldEnvironment weatherLoop;weatherLoop.configure("cycle",12);weatherLoop.configureWeather("cycle");
    const double initialCoverage = weatherLoop.weatherCoverage();weatherLoop.advance(180,true);
    check(std::abs(weatherLoop.weatherCoverage()-initialCoverage)<1e-12,"Weather cycle does not loop");
    weatherLoop.advance(std::numeric_limits<double>::max(),true);
    check(std::isfinite(weatherLoop.weatherCoverage()),"Large accepted time overflowed weather");
    auto cloudInput = overcast.snapshot();cloudInput.cloudOffsets={-.25f,1.25f,2.5f,0};
    cloudInput.cloudCoverage=2;cloudInput.cloudDensity=20;cloudInput.cloudLightResponse=20;
    const auto cloudBounds=engine::render::packWorldEnvironment(cloudInput);
    check(cloudBounds[9]==std::array<float,4>{1,4,0,0} &&
        cloudBounds[10]==std::array<float,4>{.75f,.25f,.5f,0} && cloudBounds[11][3]==2,
        "Cloud packet bounds or periodic displacement failed");
    IRenderBackend::WorldTextureData cloudTexture;cloudTexture.environment=cloudInput;
    check(engine::render::vulkan_backend::makeWorldViewState(&cloudTexture).environment==cloudBounds,
        "Vulkan cloud packet differs");
    cloudInput.cloudOffsets[0]=std::numeric_limits<float>::quiet_NaN();
    check(engine::render::packWorldEnvironment(cloudInput)==engine::render::WorldEnvironmentUniforms{},"NaN wind reached the GPU");
    cloudInput=overcast.snapshot();cloudInput.cloudDensity=-1;
    check(engine::render::packWorldEnvironment(cloudInput)==engine::render::WorldEnvironmentUniforms{},"Negative cloud thickness reached the GPU");
    rejected([&]{transition.configureWeather("rain");});rejected([&]{transition.configureWeather("cycle",417,0);});
    rejected([&]{transition.configureWeather("cycle",417,std::numeric_limits<double>::infinity());});
    rejected([&]{transition.transitionWeather("cycle");});rejected([&]{transition.transitionWeather("clear",-1);});
    const auto cloudReference = engine::render::AtmosphereSky::referenceCloudDensity(.125f,.375f);
    check(cloudReference==engine::render::AtmosphereSky::referenceCloudDensity(1.125f,-.625f),
        "Cloud density is not periodic");
    check(cloudReference!=engine::render::AtmosphereSky::referenceCloudDensity(.625f,.875f),"Cloud density is flat");
    for (float value : cloudReference) check(std::isfinite(value) && value>=0 && value<=1,"Invalid reference cloud density");
    for (float value : engine::render::AtmosphereSky::referenceCloudDensity(
        std::numeric_limits<float>::max(),std::numeric_limits<float>::max()))
        check(std::isfinite(value) && value>=0 && value<=1,"Finite cloud coordinates overflowed the atlas reference");
    check(engine::render::AtmosphereSky::referenceCloudDensity(std::numeric_limits<float>::infinity(),0)==std::array<float,2>{},
        "Non-finite cloud atlas input accepted");
    check(noon.snapshot().sunDirection[1]>.8f,"Noon sun is below the scene");
    check(sunset.snapshot().sunDirection[1]>0 && sunset.snapshot().sunDirection[1]<.15f,"Sunset elevation failed");
    check(night.snapshot().sunDirection[1]<0 && night.snapshot().sunRadiance[0]==0,"Night sun remains lit");
    check(noon.snapshot().ambientRadiance[0]>night.snapshot().ambientRadiance[0]*5,"Night is daytime bright");
    engine::render::WorldPointLightUniforms emptyEnabledPoints{};
    for(unsigned i=0;i<4;++i)emptyEnabledPoints[2*i+1][3]=
        engine::render::packWorldLightParticipation(255,engine::render::WorldLightAll,i==0?255:0);
    const auto naturalNight=cyberpunk::environment::outskirtLighting(night.snapshot());
    check(engine::render::packWorldPointLights(naturalNight)==emptyEnabledPoints,"Unplaced fixtures enabled by default");
    check(naturalNight.moonRadiance==night.snapshot().moonRadiance && naturalNight.ambientRadiance==night.snapshot().ambientRadiance,
        "Shelving local fixtures changed moonlight or sky fill");
    const auto nightFixtures=cyberpunk::environment::outskirtLighting(night.snapshot(),true);
    const auto pointPacket=engine::render::packWorldPointLights(nightFixtures);
    check(pointPacket[0]==std::array<float,4>{-1,3.8f,-1.8f,11} && pointPacket[1]==std::array<float,4>{22,11,4,engine::render::packWorldLightParticipation(255,engine::render::WorldLightAll,255)},"Authored fixture packing failed");
    check(pointPacket[6]==std::array<float,4>{} && pointPacket[7]==emptyEnabledPoints[7],"Unused fixture slot was not reset");
    check(engine::render::packWorldPointLights(cyberpunk::environment::outskirtLighting(legacy.snapshot(),true))==engine::render::WorldPointLightUniforms{},"Legacy received fixtures");
    check(engine::render::packWorldPointLights(cyberpunk::environment::outskirtLighting(night.snapshot(),false))==emptyEnabledPoints,"Disabled fixtures remained lit");
    const auto dayFixtures=cyberpunk::environment::outskirtLighting(noon.snapshot(),true);
    for (const auto& light : dayFixtures.pointLights) check(light.intensity==std::array<float,3>{},"Daytime fixtures remained lit");
    auto invalidFixtures=nightFixtures;
    invalidFixtures.pointLights[1].radius=-1;
    check(engine::render::packWorldPointLights(invalidFixtures)==engine::render::WorldPointLightUniforms{},"Negative fixture radius reached GPU");
    invalidFixtures=nightFixtures;invalidFixtures.pointLights[0].position[0]=std::numeric_limits<float>::infinity();
    check(engine::render::packWorldPointLights(invalidFixtures)==engine::render::WorldPointLightUniforms{},"Infinite fixture position reached GPU");
    invalidFixtures=nightFixtures;invalidFixtures.pointLights[2].intensity[0]=std::numeric_limits<float>::quiet_NaN();
    check(engine::render::packWorldPointLights(invalidFixtures)==engine::render::WorldPointLightUniforms{},"NaN fixture intensity reached GPU");
    IRenderBackend::WorldTextureData fixtureTexture;fixtureTexture.environment=nightFixtures;
    auto rectEnvironment=night.snapshot();
    rectEnvironment.rectLights[0]={{1,4,2},14,{1,0,0},{0,0,.2f},{18,2,6}};
    const auto rectPacket=engine::render::packWorldRectLights(rectEnvironment);
    check(rectPacket[0]==std::array<float,4>{1,4,2,14}&&rectPacket[3]==std::array<float,4>{18,2,6,engine::render::packWorldLightParticipation(255,engine::render::WorldLightAll,0)},"Rectangle packing failed");
    fixtureTexture.environment=rectEnvironment;
    check(engine::render::vulkan_backend::makeWorldViewState(&fixtureTexture).rectLights==rectPacket,"Rectangle GPU layout differs");
    rectEnvironment.rectLights[0].halfV={1,0,0};
    check(engine::render::packWorldRectLights(rectEnvironment)==engine::render::WorldRectLightUniforms{},"Parallel axes accepted");
    rectEnvironment.rectLights[0].halfV={0,0,.2f};
    rectEnvironment.rectLights[0].range=std::numeric_limits<float>::quiet_NaN();
    check(engine::render::packWorldRectLights(rectEnvironment)==engine::render::WorldRectLightUniforms{},"Nonfinite rectangle accepted");
    fixtureTexture.environment=nightFixtures;
    check(engine::render::vulkan_backend::makeWorldViewState(&fixtureTexture).pointLights==pointPacket,"Vulkan point-light layout differs");
    const auto solarShadow=cyberpunk::environment::outskirtDirectionalShadow(noon.snapshot());
    {
        engine::render::gltf::scene::GltfSceneAsset scene;
        for (const auto* name : {"S1_out_mesh_00", "S1_out_mesh_01", "S1_out_mesh_04", "S1_out_mesh_32",
                "S1_out_bf_mesh_00.001", "S1_out_bf_mesh_01.001", "S1_out_bf_mesh_30.001",
                "S1_out_bf_mesh_31.001", "S1_out_bf_mesh_01", "S1_out_mesh_01.001", "Wes", "S1_out_mesh_33"}) {
            engine::render::gltf::scene::GltfSceneNode node;node.name=name;scene.nodes.push_back(node);
        }
        check(cyberpunk::environment::outskirtAtmosphereBackdropNodes(scene)==std::vector<int>{1,2,3,5,6},
            "Atmosphere backdrop selection hid ground/actors or missed recovered sky/billboards");
    }
    const auto lunarShadow=cyberpunk::environment::outskirtDirectionalShadow(night.snapshot());
    check(solarShadow.enabled && lunarShadow.enabled && solarShadow.resolution==2048,"Sun/moon shadow source unavailable");
    check(!cyberpunk::environment::outskirtDirectionalShadow(legacy.snapshot()).enabled &&
        !cyberpunk::environment::outskirtDirectionalShadow(noon.snapshot(),false).enabled,"Disabled scene retained shadow source");
    const auto solarMatrix=glm::make_mat4(solarShadow.viewProjection.data());
    const glm::vec3 sun(noon.snapshot().sunDirection[0],noon.snapshot().sunDirection[1],noon.snapshot().sunDirection[2]);
    const auto ground=solarMatrix*glm::vec4(0,2,-3,1);
    const auto caster=solarMatrix*glm::vec4(glm::vec3(0,2,-3)+sun*2.f,1);
    check(std::abs(caster.x-ground.x)<1e-5 && std::abs(caster.y-ground.y)<1e-5 && caster.z<ground.z,"Shadow matrix does not project toward its key");
    const auto packedShadow=engine::render::packWorldDirectionalShadow(solarShadow);
    check(packedShadow.parameters[3]==1.f/2048 && packedShadow.viewProjection==solarShadow.viewProjection,"Shadow uniform packing failed");
    auto badShadow=solarShadow;badShadow.viewProjection[4]=std::numeric_limits<float>::quiet_NaN();
    check(engine::render::packWorldDirectionalShadow(badShadow).parameters==std::array<float,4>{},"NaN shadow matrix reached GPU");
    badShadow=solarShadow;badShadow.resolution=1000;
    check(!engine::render::validWorldDirectionalShadowView(badShadow),"Non-power-of-two shadow target accepted");
    badShadow=solarShadow;badShadow.depthBias=-1;
    check(!engine::render::validWorldDirectionalShadowView(badShadow),"Negative shadow bias accepted");
    IRenderBackend::WorldTextureData casterMaterial;casterMaterial.materialMode=2;
    check(engine::render::worldDirectionalShadowCaster(&casterMaterial),"Opaque surface lost shadow casting");
    casterMaterial.alphaMode=1;check(engine::render::worldDirectionalShadowCaster(&casterMaterial),"Masked surface lost shadow casting");
    casterMaterial.alphaMode=2;check(!engine::render::worldDirectionalShadowCaster(&casterMaterial),"Blended surface became a solid caster");
    casterMaterial.alphaMode=0;casterMaterial.directionalShadowCaster=0;
    check(!engine::render::worldDirectionalShadowCaster(&casterMaterial),"Disabled caster flag ignored");
    casterMaterial.directionalShadowCaster=1;casterMaterial.materialMode=27;
    check(!engine::render::worldDirectionalShadowCaster(&casterMaterial),"Unlit source effect became a caster");
    IRenderBackend::WorldSceneMaterial source;
    using namespace engine::render::backend;
    check(engine::render::worldSceneShadowSwitch(source,WorldSceneSourceMaterialSwitchCastShadow),"Absent source switch disabled casting");
    source.sourceSwitchMask=WorldSceneSourceMaterialSwitchCastShadow | WorldSceneSourceMaterialSwitchReceiveShadow;
    source.sourceEnabledSwitchMask=WorldSceneSourceMaterialSwitchReceiveShadow;
    check(!engine::render::worldSceneShadowSwitch(source,WorldSceneSourceMaterialSwitchCastShadow) &&
        engine::render::worldSceneShadowSwitch(source,WorldSceneSourceMaterialSwitchReceiveShadow),"Source shadow switches conflated");
    WorldEnvironment dawn;dawn.configure("dawn");
    check(dawn.hour()==6.5 && dawn.snapshot().sunDirection[1]>0,"Named dawn preview failed");
    check(std::abs(noon.snapshot().sunAngularRadius/.00465f-1.5f)<1e-5,"Authored sun size changed");
    check(noon.snapshot().moonRadiance[2]==0 && night.snapshot().moonRadiance[2]>.1f && night.snapshot().moonDirection[1]>0,"Moon daylight fade/night lighting failed");
    for (double boundary : {0.,5.,6.,6.5,9.,12.,16.,17.5,18.,18.5,20.,24.}) {
        WorldEnvironment left,right;left.configure("noon",boundary-.0001);right.configure("noon",boundary+.0001);
        const auto a=engine::render::packWorldEnvironment(left.snapshot()),b=engine::render::packWorldEnvironment(right.snapshot());
        for (std::size_t i=0;i<a.size();++i) for (int j=0;j<4;++j)
            check(std::abs(a[i][j]-b[i][j])<.002f,"Celestial/profile loop discontinuity");
        const auto pa=engine::render::packWorldPointLights(cyberpunk::environment::outskirtLighting(left.snapshot(),true));
        const auto pb=engine::render::packWorldPointLights(cyberpunk::environment::outskirtLighting(right.snapshot(),true));
        for (std::size_t i=0;i<pa.size();++i) for (int j=0;j<4;++j)
            check(std::abs(pa[i][j]-pb[i][j]) < .002f * (i%2 ? 22.f : 1.f),
                "Fixture dusk/dawn fade discontinuity");
    }
    engine::render::WorldEnvironmentLighting defaults;defaults.enabled=true;
    const auto defaultPacket=engine::render::packWorldEnvironment(defaults);
    check(defaultPacket[8][0]==.00465f && defaultPacket[6][3]==0 && defaultPacket[8][3]==0,"Generic celestial defaults changed existing appearance");
    auto celestial=night.snapshot();celestial.moonDirection={0,10,0};celestial.moonPhase=2;
    celestial.sunAngularRadius=1;celestial.moonAngularRadius=1;celestial.starIntensity=4;celestial.sunHaloStrength=4;
    const auto bounded=engine::render::packWorldEnvironment(celestial);
    check(bounded[6][1]==1 && bounded[6][3]==.04f && bounded[7][3]==1 && bounded[8][0]==.04f && bounded[8][1]==1 && bounded[8][3]==1,"Celestial bounds failed");
    celestial.moonDirection={0,0,0};check(engine::render::packWorldEnvironment(celestial)==engine::render::WorldEnvironmentUniforms{},"Invalid lunar direction reached GPU");
    celestial=night.snapshot();celestial.starIntensity=std::numeric_limits<float>::infinity();
    check(engine::render::packWorldEnvironment(celestial)==engine::render::WorldEnvironmentUniforms{},"Non-finite celestial input reached GPU");
    auto e=noon.snapshot();e.sunDirection={0,10,0};auto packed=engine::render::packWorldEnvironment(e);
    check(packed[0][1]==1 && packed[0][3]==1,"World sun direction not normalized");
    IRenderBackend::WorldTextureData t;t.environment=e;
    check(engine::render::vulkan_backend::makeWorldViewState(&t).environment==packed,"Vulkan environment layout differs");
    e.sunRadiance[0]=std::numeric_limits<float>::max();
    check(engine::render::packWorldEnvironment(e)[1][0]==65504.f,"Radiance overflow was not bounded");
    e.sunDirection={std::numeric_limits<float>::max(),std::numeric_limits<float>::max(),std::numeric_limits<float>::max()};
    check(engine::render::packWorldEnvironment(e)==engine::render::WorldEnvironmentUniforms{},"Overflowing sun direction accepted");
    e=noon.snapshot();
    e.exposure=std::numeric_limits<float>::quiet_NaN();check(engine::render::packWorldEnvironment(e)==engine::render::WorldEnvironmentUniforms{},"Non-finite environment reached GPU");
    rejected([&]{noon.configure("storm");});rejected([&]{noon.configure("cycle",12,0);});
    rejected([&]{noon.advance(-1,true);});rejected([&]{noon.scrub(std::numeric_limits<double>::infinity());});
    engine::editor::EditorSdlGameInputContext c;c.windowId=3;c.windowFocused=c.viewportFocused=c.activeGameViewport=true;
    SDL_Event event{};event.type=SDL_KEYDOWN;event.key.windowID=3;event.key.keysym.sym=SDLK_PAGEUP;event.key.keysym.mod=KMOD_CTRL;
    check(cyberpunk::environment::environmentEvent(noon,c,event) && noon.hour()==12.25,"Paused authoring scrub failed");
    c.textEditing=true;check(!cyberpunk::environment::environmentEvent(noon,c,event),"Authoring stole text input");
    c.textEditing=false;c.windowFocused=false;check(!cyberpunk::environment::environmentEvent(noon,c,event),"Unfocused authoring input accepted");
    c.windowFocused=true;event.key.keysym.sym=SDLK_END;
    check(cyberpunk::environment::environmentEvent(noon,c,event) && noon.weatherPreset()=="cloudy" &&
        noon.weatherTransitioning(),"Weather authoring selection failed");
    noon.advance(6,true);const double selectedCoverage=noon.weatherCoverage();event.key.keysym.sym=SDLK_INSERT;
    check(cyberpunk::environment::environmentEvent(noon,c,event) && noon.weatherCycling() &&
        std::abs(noon.weatherCoverage()-selectedCoverage)<1e-12,"Weather authoring cycle jumped coverage");
    for (float elevation : {0.f,.1f,.5f,1.5f}) {
        const auto radiance=engine::render::AtmosphereSky::referenceRadiance(.8f,elevation,1.f);
        for (float channel : radiance) check(std::isfinite(channel) && channel>=0,"Atmosphere reference is non-finite");
    }
    const auto blue=engine::render::AtmosphereSky::referenceRadiance(.8f,1.5f,1.f);
    check(blue[2]>blue[0],"Day zenith lacks Rayleigh blue");
    const auto warm=engine::render::AtmosphereSky::referenceRadiance(.02f,.03f,0.f);
    check(warm[0]>warm[2],"Sunset horizon lacks attenuation");
    std::cout<<"PASS world environment ownership, time, authoring, GPU packing and atmosphere reference\n";
    WorldEnvironment rain;rain.configure("noon");rain.configureWeather("clear");
    check(rain.rainIntensity()==0&&rain.snapshot().rainIntensity==0,"Clear weather rains");
    rain.configureWeather("cloudy");check(rain.rainIntensity()==0,"Light cloud rains");
    rain.configureWeather("overcast");check(rain.rainIntensity()==1&&rain.snapshot().rainIntensity==1,"Dense overcast is dry");
    rain.advance(12,true);const auto frozenRain=rain.snapshot();
    rain.advance(10,false);check(rain.snapshot().precipitationSeconds==frozenRain.precipitationSeconds,"Paused rain moved");
    check(rain.snapshot(.25,false).precipitationSeconds==frozenRain.precipitationSeconds,"Inactive interpolation moved rain");
    check(rain.snapshot(.25,true).precipitationSeconds==12.25&&rain.precipitationSeconds()==12,"Rain remainder mutated owner");
    rain.transitionWeather("clear",12);
    double lastRain=1;
    for (int i=0;i<720;++i) { rain.advance(1./60,true);check(rain.rainIntensity()<=lastRain,"Clearing clouds increased rain");lastRain=rain.rainIntensity(); }
    check(rain.rainIntensity()==0,"Clear transition retained rain");
    rain.reset();check(rain.precipitationSeconds()==0&&rain.rainIntensity()==1,"Rain reset lost initial profile");
    for (int rate : {15,30,60,144}) {
        WorldEnvironment cycle;cycle.configure("noon");cycle.configureWeather("cycle",417,12);
        double minimum=1,maximum=0;
        for (int i=0;i<rate*12;++i) {
            cycle.advance(1./rate,true);const double coverage=cycle.weatherCoverage(),amount=cycle.rainIntensity();
            check(amount>=0&&amount<=1&&std::isfinite(amount),"Rain intensity is unbounded");
            check(std::abs(amount-coverage/.93)<1e-12,"Cycling rain does not follow the full weather envelope");
            check(coverage<.90||amount>=.90/.93,"Dense cloud without rain");
            minimum=std::min(minimum,amount);maximum=std::max(maximum,amount);
        }
        check(minimum==0&&maximum>.99&&std::abs(cycle.precipitationSeconds()-12)<1e-9,"Rain cycle/rate contract failed");
    }
    rain.advance(8192,true);check(rain.precipitationSeconds()==0,"Rain clock did not loop");
    rain.advance(std::numeric_limits<double>::max(),true);
    check(std::isfinite(rain.snapshot().precipitationSeconds),"Rain clock overflowed");
    std::cout<<"PASS cloud-correlated rain, transition, pause/reset/interpolation and rate independence\n";
    engine::render::gltf::scene::GltfSceneAsset cover;
    cover.nodes.resize(5);cover.materials.resize(2);cover.materials[1].alphaMode=1;
    for (int i=0;i<5;++i) {
        engine::render::gltf::scene::GltfScenePrimitive primitive;
        primitive.nodeIndex=i;primitive.materialIndex=i==3?1:0;primitive.skinIndex=i==4?0:-1;
        for (const auto& point : {glm::vec3(-20,0,-20),glm::vec3(20,0,-20),glm::vec3(20,0,20),glm::vec3(-20,0,20)}) {
            IRenderBackend::WorldMeshVertex vertex;vertex.x=point.x;vertex.z=point.z;primitive.vertices.push_back(vertex);
        }
        primitive.indices={0,2,1,0,3,2,0,0,1};cover.primitives.push_back(primitive);
        cover.nodes[i].defaultGlobal=glm::translate(glm::mat4(1),glm::vec3(0,i*4,0));
    }
    const std::array excludedRoof{2};
    cyberpunk::environment::OutdoorRain coveredRain(cover,excludedRoof);
    const auto roof=coveredRain.query({0,30,0},{0,-40,0});
    check(roof&&std::abs(roof->point.y-4)<.001f&&coveredRain.state()["cover_triangles"]==4&&
        coveredRain.state()["degenerate_triangles"]==2,
        "Rain cover ignored transforms or included backdrop/cutout/skinned geometry");
    check(coveredRain.windExposure({0,3,0},{20,0,0})==1,"Roof incorrectly blocks horizontal dust");
    const auto wall=[](glm::vec3 p,glm::vec3 d)->std::optional<engine::render::RainHit>{
        if(d.x==0)return {};
        const float t=(-2-p.x)/d.x;
        if(t<0||t>1)return {};
        engine::render::RainHit h;h.fraction=t;return h;
    };
    check(engine::render::windExposure({0,2,0},{20,0,0},wall)==0,"Upwind wall failed to shelter");
    check(engine::render::windExposure({0,2,0},{-20,0,0},wall)==1,"Downwind wall incorrectly shelters");
    const auto groundHit=coveredRain.query({0,3,0},{0,-5,0});
    check(groundHit&&std::abs(groundHit->point.y)<.001f,"Rain cover omitted terrain");
    cyberpunk::environment::OutdoorProfile lightingProfile;
    check(cyberpunk::settings::graphicsPreferences().apply(cyberpunk::settings::presetSettings(cyberpunk::settings::GraphicsPreset::Low)),"Could not apply Low");
    const auto lowLit=cyberpunk::environment::outskirtLighting(night.snapshot(),true,&lightingProfile);
    check(lowLit.localHazeAlbedo>.5f&&lowLit.volumetricFogDeferred,"Fog Off removed the independent rain lighting medium");
    const auto lowPacket=engine::render::packWorldEnvironment(lowLit);
    check(lowPacket[18][2]==0.f&&lowPacket[3][3]<0.f,"Fog Off restored analytic haze");
    check(lowLit.localShadowMapResolution==0,"Low still admits local shadows");
    check(cyberpunk::settings::graphicsPreferences().apply(medium),"Could not restore Medium");
    return 0;
    } catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
