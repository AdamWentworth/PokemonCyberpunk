#include "game/environment/SandstormProfile.h"
#include "engine/core/Environment.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <cmath>
#include <stdexcept>

namespace cyberpunk::environment {
namespace {
using namespace engine::render;
constexpr auto atmosphereArea="AtmosphereAreaSettings";
constexpr auto lightArea="LightAreaSettings";
constexpr auto fogArea="VolumetricFogAreaSettings";
constexpr auto exposureArea="ExposureAreaSettings";
// The playable scene uses normalized radiance (noon sun ~3), not the source
// weather's HDR units. Match the 100x reduction already used by the clear sky.
constexpr float sceneRadianceScale=.01f;
std::array<float,3> hdr(std::array<float,4> v,float scale=1) {
    return {v[0]*v[3]*scale,v[1]*v[3]*scale,v[2]*v[3]*scale};
}
void checkSample(float hour,float weight) {
    if(!std::isfinite(hour)||hour<0||hour>24||!std::isfinite(weight)||weight<0||weight>1)
        throw std::invalid_argument("Invalid sandstorm sample");
}
void blend(std::array<float,3>& a,const std::array<float,3>& b,float w) {
    for(unsigned i=0;i<3;++i)a[i]=std::lerp(a[i],b[i],w);
}
}
SandstormProfile::SandstormProfile(const std::filesystem::path& path) {
    if(!std::filesystem::is_regular_file(path)||std::filesystem::file_size(path)>4*1024*1024)
        throw std::runtime_error("Missing or oversized prepared sandstorm environment: "+path.string());
    std::ifstream input(path);nlohmann::json j;input>>j;
    if(j.at("schema")!="cyberpunk.sandstorm-environment/v1"||!j.at("curves").is_object()||
       j.at("curves").size()>256)throw std::runtime_error("Invalid sandstorm environment schema");
    for(auto it=j.at("curves").begin();it!=j.at("curves").end();++it) {
        const auto& curve=it.value();const auto rawMode=curve.at("mode").get<std::int64_t>();
        if(rawMode<0||rawMode>3||!curve.at("knots").is_array()||
           curve.at("knots").empty()||curve.at("knots").size()>4096)
            throw std::runtime_error("Invalid prepared weather curve");
        const auto mode=static_cast<WeatherInterpolation>(rawMode);
        std::vector<WeatherKnot> knots;
        for(const auto& row:curve.at("knots")) {
            if(!row.is_array()||row.size()!=5)throw std::runtime_error("Invalid weather knot");
            knots.push_back({row[0].get<float>(),{row[1].get<float>(),row[2].get<float>(),row[3].get<float>(),row[4].get<float>()}});
        }
        curves_.emplace(it.key(),WeatherCurve(std::move(knots),mode));
    }
    if(!j.at("constants").is_object()||j.at("constants").size()>256)
        throw std::runtime_error("Invalid weather constants");
    for(auto it=j.at("constants").begin();it!=j.at("constants").end();++it) {
        const float v=it.value().get<float>();
        if(!curves_.emplace(it.key(),WeatherCurve({{0,{v,0,0,0}}},WeatherInterpolation::Constant)).second)
            throw std::runtime_error("Duplicate weather property");
    }
    const auto noisePath=path.parent_path()/"heat-noise.json";
    if(!std::filesystem::is_regular_file(noisePath)||std::filesystem::file_size(noisePath)>16384)
        throw std::runtime_error("Missing prepared heat-haze manifest");
    std::ifstream noiseInput(noisePath);nlohmann::json noise;noiseInput>>noise;
    if(noise.at("schema")!="cyberpunk.heat-haze-noise/v1"||noise.at("srgb")!=false||
       noise.at("file")!="heat-noise.rgba")throw std::runtime_error("Invalid heat-haze manifest");
    heatNoise_.width=noise.at("width");heatNoise_.height=noise.at("height");heatNoise_.layers=noise.at("layers");
    heatNoise_.key="weather-heat/"+noise.at("sha256").get<std::string>();
    const auto dataPath=path.parent_path()/"heat-noise.rgba";
    if(!std::filesystem::is_regular_file(dataPath)||std::filesystem::file_size(dataPath)>8*1024*1024)
        throw std::runtime_error("Missing/oversized heat-haze noise");
    std::ifstream data(dataPath,std::ios::binary);
    heatNoise_.rgba.assign(std::istreambuf_iterator<char>(data),{});
    heatNoise_.validate();
    std::uint64_t fnv=14695981039346656037ull;
    for(auto byte:heatNoise_.rgba){fnv^=byte;fnv*=1099511628211ull;}
    std::ostringstream hash;hash<<std::hex<<std::setw(16)<<std::setfill('0')<<fnv;
    if(hash.str()!=noise.at("fnv64").get<std::string>())throw std::runtime_error("Heat-haze noise fingerprint");
    // Reject an incomplete or invalid package at load, before changing live weather.
    for(unsigned sample=0;sample<=96;++sample) {
        const float hour=sample*.25f;
        WorldEnvironmentLighting environment;environment.enabled=true;
        environment.timeOfDayHours=hour;environment.blowingDustWeight=1;
        atmosphere(environment);
        validateSkySettings(environment.sky);validateCloudSettings(environment.clouds);
        (void)packWorldEnvironment(environment);
        WorldDisplaySettings displaySettings;display(displaySettings,hour,1);
        WorldPrecipitationLightingView fogView;fogView.environment=environment;fog(fogView);
    }
}
std::array<float,4> SandstormProfile::value(const std::string& area,const std::string& name,float hour) const {
    checkSample(hour,0);
    return curves_.at(area+"/"+name).sample(hour);
}
void SandstormProfile::atmosphere(WorldEnvironmentLighting& out) const {
    const float w=out.blowingDustWeight,h=out.timeOfDayHours;
    checkSample(h,w);
    if(w==0)return;
    const auto scalar=[&](float& target,const char* area,const char* field) {
        target=std::lerp(target,value(area,field,h)[0],w);
    };
    const auto color=[&](auto& target,const char* area,const char* field,float scale=1.f) {
        blend(target,hdr(value(area,field,h),scale),w);
    };
    scalar(out.sky.turbidity,atmosphereArea,"turbidity");
    scalar(out.sky.horizonMinimum,atmosphereArea,"horizonMinZ");
    scalar(out.sky.horizonFalloff,atmosphereArea,"horizonFalloff");
    // Source FinalizeBaseSet converts sky authoring by SUN_COLOR_SCALE / 100.
    color(out.sky.domeColor,atmosphereArea,"skydomeColor",1000*sceneRadianceScale);
    color(out.sky.skylightColor,atmosphereArea,"skylightColor",1000*sceneRadianceScale);
    color(out.sky.groundReflectance,atmosphereArea,"groundReflectance");
    scalar(out.sky.moonGlow,atmosphereArea,"moonGlowIntensity");
    scalar(out.sky.moonGlowFalloff,atmosphereArea,"moonGlowFalloff");
    scalar(out.sky.dimStars,atmosphereArea,"starMapDimScale");
    scalar(out.sky.brightStars,atmosphereArea,"starMapBrightScale");
    scalar(out.sky.galaxyIntensity,atmosphereArea,"galaxyIntensity");
    scalar(out.starIntensity,atmosphereArea,"starMapIntensity");
    scalar(out.sky.latitude,lightArea,"latitude");
    scalar(out.cloudCoverage,atmosphereArea,"volCoverage");
    scalar(out.clouds.inVsOut,atmosphereArea,"inVsOutScatter");
    for(unsigned axis=0;axis<2;++axis) {
        out.clouds.coverageOffset[axis]*=std::lerp(1.f,value(atmosphereArea,"volCoverageWindInfluence",h)[0],w);
        out.clouds.noiseOffset[axis]*=std::lerp(1.f,value(atmosphereArea,"volNoiseWindInfluence",h)[0],w);
        out.clouds.detailOffset[axis]*=std::lerp(1.f,value(atmosphereArea,"volDetailWindInfluence",h)[0],w);
    }
    scalar(out.sky.cirrusOpacity,atmosphereArea,"cloudCirrusOpacity");
    scalar(out.sky.cirrusAmbient,atmosphereArea,"cloudAmbientIntensity");
    scalar(out.sky.cirrusSunScatter,atmosphereArea,"cloudSunScattering");
    scalar(out.sky.cirrusShadowFalloff,atmosphereArea,"cloudSunShadowFaloff");
    out.sky.solarDiskColor=hdr(value(atmosphereArea,"sunColor",h),1000*sceneRadianceScale);
    out.sky.lunarDiskColor=hdr(value(atmosphereArea,"moonColor",h));
    out.sky.celestialColorWeight=w;
    // The source sunlight authoring unit is 100,000; moon authoring is unscaled.
    color(out.sunRadiance,lightArea,"sunColor",100000*sceneRadianceScale);
    color(out.moonRadiance,lightArea,"moonColor");
    color(out.globalSpecularTint,lightArea,"specularTint");
    scalar(out.moonAngularRadius,lightArea,"moonSize");
    scalar(out.hazeDensity,fogArea,"density");
    scalar(out.hazeBaseHeight,fogArea,"fogHeight");
    scalar(out.hazeHeightFalloff,fogArea,"fogHeightFalloff");

    out.volumetricFogDeferred=true;out.localHazeDeferred=true;
}
void SandstormProfile::display(WorldDisplaySettings& out,float hour,float w) const {
    checkSample(hour,w);if(w==0)return;
    const auto set=[&](float& v,const char* field){v=std::lerp(v,value(exposureArea,field,hour)[0],w);};
    set(out.speedUp,"exposureAdaptationSpeedUp");set(out.speedDown,"exposureAdaptationSpeedDown");
    set(out.lowPercentile,"exposurePercentageThresholdLow");
    // Authoring excludes the top fraction; the engine accepts the retained upper percentile.
    out.highPercentile=std::lerp(out.highPercentile,1-value(exposureArea,"exposurePercentageThresholdHigh",hour)[0],w);
    // Exposure limits/compensation belong to the shared normalized scene.
    // Importing source EVs here made legacy battle effects black in Sandstorm.
    set(out.skyWeight,"exposureSkyImpact");set(out.centerWeight,"exposureCenterImportance");
    set(out.velocityDamping,"cameraVelocityFaloff");

    constexpr auto heat="HeatHazeAreaSettings";
    out.heatHaze.strength=std::lerp(out.heatHaze.strength,value(heat,"effectStrength",hour)[0],w);
    out.heatHaze.startDistance=std::lerp(out.heatHaze.startDistance,value(heat,"startDistance",hour)[0],w);
    out.heatHaze.maxDistance=std::lerp(out.heatHaze.maxDistance,value(heat,"maxDistance",hour)[0],w);
    validateWorldDisplay(out);
}
void SandstormProfile::fog(WorldPrecipitationLightingView& out) const {
    const float w=out.environment.blowingDustWeight,h=out.environment.timeOfDayHours;
    checkSample(h,w);if(w==0)return;
    out.range=std::lerp(out.range,value(fogArea,"range",h)[0],w);
    out.absorption=std::lerp(out.absorption,value(fogArea,"absorption",h)[0],w);
    // This view's phase is the global volumetric phase; local lights are isotropic.
    // Keep the low desert sun readable through dense dust instead of washing out
    // the whole forward view. This is game tuning; the prepared profile stays intact.
    const float sunPhase=std::min(value(fogArea,"globalLightAnisotropy",h)[0],.35f);
    out.environment.localHazeAnisotropy=std::lerp(out.environment.localHazeAnisotropy,sunPhase,w);
    blend(out.medium.albedoTint,hdr(value(fogArea,"albedo",h)),w);
    blend(out.medium.distantAlbedoTint,hdr(value(fogArea,"distantAlbedo",h)),w);
    out.medium.globalLightScale=std::lerp(out.medium.globalLightScale,value(fogArea,"globalLightScale",h)[0],w);
    out.medium.ambientScale=std::lerp(out.medium.ambientScale,value(fogArea,"ambientScale",h)[0],w);
    out.medium.distantGlobalLightScale=std::lerp(out.medium.distantGlobalLightScale,value(fogArea,"distantGlobalLightScale",h)[0],w);
    out.medium.distantSkyScale=std::lerp(out.medium.distantSkyScale,value(fogArea,"distantSkyIrradiance",h)[0],w);
    out.medium.distantGroundScale=std::lerp(out.medium.distantGroundScale,value(fogArea,"distantGroundIrradiance",h)[0],w);
    auto& distant=out.distantFog;distant.weight=w;
    constexpr auto area="DistantFogAreaSettings";
    distant.nearAlbedo=hdr(value(area,"albedoNear",h));
    distant.farAlbedo=hdr(value(area,"albedoFar",h));
    distant.density={value(area,"density",h)[0]*.001f,value(area,"densitySecond",h)[0]*.001f};
    distant.falloff={value(area,"heightFallof",h)[0]*.01f,value(area,"heightFallofSecond",h)[0]*.01f};
    distant.height={0,0};
    distant.start=value(area,"range",h)[0];
    distant.nearDistance=value(area,"nearDistance",h)[0];distant.farDistance=value(area,"farDistance",h)[0];
    (void)packDistantFog(distant,1);
    validateFogMedium(out.medium);
}
const SandstormProfile& sandstormProfile() {
    static const SandstormProfile profile(std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT")
        .value_or(CYBERPUNK_PROJECT_ROOT))/".phlosion/sandstorm/v1/environment.json");
    return profile;
}
}
