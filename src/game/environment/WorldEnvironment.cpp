#include "game/environment/WorldEnvironment.h"
#include "game/field/StationLayout.h"
#include "game/environment/SandstormProfile.h"
#include "game/environment/StormSimulation.h"
#include "engine/core/Environment.h"
#include "engine/render/WorldWetSurface.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace cyberpunk::environment {
void applyStationWeather(WorldEnvironment& world,const field::StationWeather& weather) {
    world.configure(weather.cycle?"cycle":"noon",weather.hour);
    world.configureWeather(weather.sky);
    world.configureRainIntensity(weather.rain);
    world.setMistEnabled(weather.mist);
}
namespace {
double wrap(double hour) { return hour-std::floor(hour/24)*24; }

engine::render::WorldWindSettings outskirtWind(float speed, std::uint32_t seed=417) {
    engine::render::WorldWindSettings settings;
    settings.speed=speed;
    // Keep low prevailing winds in the breeze range while retaining the
    // authored strong-wind gusts at Outskirt Stand.
    const float strength = std::min(1.f, speed / 12.f);
    settings.gustStrength = .46f * strength * strength;
    settings.directionVariation=.42f;
    settings.seed=seed;
    return settings;
}
engine::render::WorldWindSettings stormWindSettings(engine::render::WorldWindSettings settings,float hour) {
    const auto& profile=sandstormProfile();
    const auto direction=profile.value("WindAreaSettings","direction",hour);
    settings.speed=profile.value("WindAreaSettings","strength",hour)[0];
    settings.angle=std::atan2(-direction[1],direction[0]);
    settings.gustStrength=settings.directionVariation=0;
    return settings;
}
WeatherPreset parseWeather(std::string_view name) {
    if (name == "clear") return WeatherPreset::Clear;
    if (name == "cloudy") return WeatherPreset::Cloudy;
    if (name == "overcast") return WeatherPreset::Overcast;
    if (name == "sandstorm") return WeatherPreset::Sandstorm;
    if (name == "cycle") return WeatherPreset::Cycle;
    throw std::runtime_error("Unknown world weather preset");
}
double coverage(WeatherPreset preset) {
    return preset == WeatherPreset::Overcast ? .93 : preset == WeatherPreset::Cloudy ? .50 : 0;
}
double smooth(double t) { return t*t*(3-2*t); }
std::uint32_t seedHash(std::uint32_t value) {
    value ^= value >> 16u; value *= 2146121005u;
    value ^= value >> 15u; value *= 2221713035u;
    return value ^ (value >> 16u);
}
struct Profile {
    double hour;
    std::array<float,3> sun, ambient, haze;
    float exposure, density, skyIntensity;
};
// Art direction is game-owned; radiance values use the engine's scene-linear
// scale. Night fill preserves silhouettes alongside the bounded lunar key.
constexpr std::array profiles{
    Profile{0,{0,0,0},{.045f,.060f,.12f},{.015f,.026f,.055f},1.05f,.012f,1},
    Profile{5,{0,0,0},{.050f,.065f,.135f},{.018f,.03f,.06f},1.05f,.012f,1},
    Profile{6.5,{.85f,.28f,.12f},{.15f,.12f,.17f},{.22f,.13f,.12f},1.05f,.009f,1},
    Profile{9,{2.7f,2.5f,2.2f},{.28f,.34f,.43f},{.39f,.48f,.6f},1.05f,.006f,1},
    Profile{12,{3.0f,2.85f,2.6f},{.30f,.36f,.46f},{.4f,.51f,.65f},1.05f,.006f,1},
    Profile{16,{2.5f,1.8f,1.1f},{.26f,.25f,.32f},{.4f,.31f,.26f},1.05f,.008f,1},
    Profile{17.5,{1.8f,.67f,.25f},{.17f,.13f,.20f},{.34f,.18f,.15f},1.10f,.010f,1.15f},
    Profile{18.5,{0,0,0},{.05f,.05f,.11f},{.04f,.035f,.085f},1.0f,.012f,1},
    Profile{20,{0,0,0},{.045f,.060f,.12f},{.015f,.026f,.055f},1.05f,.012f,1},
    Profile{24,{0,0,0},{.045f,.060f,.12f},{.015f,.026f,.055f},1.05f,.012f,1}};
}
WorldEnvironment::WorldEnvironment()
    : rainPresets_(std::make_shared<const RainPresets>(configuredRainPresets())),
      initialWind_(outskirtWind(12.f)), wind_(initialWind_,11.) {
    configureRain("steady");
}
double WorldEnvironment::rainWeight(double offset) const {
    const double t=rainTransitionSeconds_>0?std::min(1.,(rainTransitionElapsed_+offset)/rainTransitionSeconds_):1;
    return smooth(t);
}
RainProfile WorldEnvironment::resolvedRain(double offset) const {
    if (rainSelected_=="cycle") {
        const double strength=rainIntensityAt(offset);
        const auto target=strength<=.5
            ? blendRainProfiles(rainPresets_->at("light"),rainPresets_->at("steady"),smooth(strength*2))
            : blendRainProfiles(rainPresets_->at("steady"),rainPresets_->at("heavy"),smooth((strength-.5)*2));
        return blendRainProfiles(rainFrom_,target,rainWeight(offset));
    }
    return blendRainProfiles(rainFrom_,rainTo_,rainWeight(offset));
}
void WorldEnvironment::configureRain(std::string_view preset) {
    if (preset!="cycle" && !rainPresets_->contains(preset)) throw std::runtime_error("Unknown rain preset: "+std::string(preset));
    initialRainSelected_=preset;rainSelected_=preset;rainFrom_=rainTo_=rainPresets_->at(preset=="cycle"?"light":std::string(preset));
    rainTransitionSeconds_=rainTransitionElapsed_=0;rainMotion_={};
    rainMotion_.generation=++rainGeneration_;
    const auto& v=rainTo_.visual;
    integratedRainMotion_=rainTo_.layers.has_value()||v.fallSpeed!=22||v.windResponse!=.25f||v.impactRateScale!=1;
}
void WorldEnvironment::transitionRain(std::string_view preset,double seconds) {
    if (preset!="cycle" && !rainPresets_->contains(preset)) throw std::runtime_error("Unknown rain preset: "+std::string(preset));
    if (!std::isfinite(seconds)||seconds<0||seconds>86400) throw std::runtime_error("Invalid rain transition duration");
    rainFrom_=resolvedRain();rainTo_=rainPresets_->at(preset=="cycle"?"light":std::string(preset));rainSelected_=preset;
    rainTransitionSeconds_=seconds;rainTransitionElapsed_=0;
    if (!integratedRainMotion_) {
        rainMotion_.travel=glm::dvec3(4.5,-22,1.25)*precipitationSeconds_;
        rainMotion_.impactSeconds=precipitationSeconds_;
        const auto& v=rainTo_.visual;
        integratedRainMotion_=rainTo_.layers.has_value()||v.fallSpeed!=22||v.windResponse!=.25f||v.impactRateScale!=1;
    }
}
RainPresentation WorldEnvironment::rainSnapshot(double remainderSeconds,bool activePlay) const {
    if (remainderSeconds!=0 && activePlay && enabled_) {
        auto interpolated=*this;interpolated.advanceState(remainderSeconds,true,false);return interpolated.rainSnapshot();
    }
    RainPresentation result;result.profile=resolvedRain();result.selected=rainSelected_;
    if (rainControlled_) result.profile.audio.windScale*=static_cast<float>(rainIntensity());
    if (integratedRainMotion_) result.motion=rainMotion_;
    return result;
}
void WorldEnvironment::configure(std::string_view preset, double hour, double cycleSeconds) {
    if (preset!="legacy" && preset!="noon" && preset!="dawn" && preset!="sunset" && preset!="night" && preset!="cycle")
        throw std::runtime_error("Unknown world environment preset");
    if (!std::isfinite(hour) || !std::isfinite(cycleSeconds) || cycleSeconds < 1)
        throw std::runtime_error("World hour and cycle seconds must be finite; cycle must be at least one second");
    initialEnabled_=preset!="legacy";initialCycling_=preset=="cycle";
    initialHour_=wrap(hour==-1 ? (preset=="sunset" ? 17.5 : preset=="dawn" ? 6.5 : preset=="night" ? 0 : 12) : hour);
    cycleSeconds_=cycleSeconds;reset();
}
void WorldEnvironment::reset() {
    storm_.reset();weatherStepRemainder_=0;mistEnabled_=true;
    rainControlled_=initialRainControlled_;rainSweeping_=initialRainSweeping_;manualRain_=initialManualRain_;
    rainSweepPosition_=std::acos(1-2*manualRain_)/6.283185307179586*180;
    hour_=initialHour_;enabled_=initialEnabled_;cycling_=initialCycling_;resetWeather();
}
void WorldEnvironment::configureRainIntensity(double intensity,bool sweep) {
    setRainIntensity(intensity);
    initialRainControlled_=true;initialManualRain_=intensity;initialRainSweeping_=sweep;
    setRainSweep(sweep);
}
void WorldEnvironment::setRainIntensity(double intensity) {
    if (!std::isfinite(intensity) || intensity<0 || intensity>1)
        throw std::runtime_error("Rain intensity must be finite and between zero and one");
    rainControlled_=true;rainSweeping_=false;manualRain_=intensity;
}
void WorldEnvironment::setRainSweep(bool enabled) {
    const double current=rainIntensity();
    if (enabled && !rainSweeping_) rainSweepPosition_=std::acos(1-2*current)/6.283185307179586*180;
    manualRain_=current;rainControlled_=true;rainSweeping_=enabled;
}
void WorldEnvironment::configureWeather(std::string_view preset, std::uint32_t seed, double cycleSeconds) {
    const auto selected = parseWeather(preset);
    if (!std::isfinite(cycleSeconds) || cycleSeconds < 1 || cycleSeconds > 86400)
        throw std::runtime_error("Weather cycle must be finite and between one second and one day");
    if(selected==WeatherPreset::Sandstorm)(void)sandstormProfile();
    initialWeatherPreset_ = selected;weatherSeed_ = seed;weatherCycleSeconds_ = cycleSeconds;
    resetWeather();
}
void WorldEnvironment::resetWeather() {
    configureRain(initialRainSelected_);
    precipitationSeconds_ = 0;
    animationSeconds_ = 0;
    initialWind_.seed=weatherSeed_;
    windSpeedOverride_.reset();
    wind_.reset(initialWind_);
    surfaceWetness_ = puddleAmount_ = 0;
    weatherPreset_ = initialWeatherPreset_;
    weatherCycling_ = weatherPreset_ == WeatherPreset::Cycle;
    sandstormFrom_=sandstormTo_=weatherPreset_==WeatherPreset::Sandstorm?1:0;
    sandstormEffect_.reset();
    if(sandstormTo_>0) {
        (void)sandstormProfile();sandstormEffect_.start();
        wind_.reset(stormWindSettings(initialWind_,float(hour_)));
    }
    weatherCyclePosition_ = 0;
    transitionFrom_ = transitionTo_ = coverage(weatherPreset_);
    weatherRainFrom_ = weatherRainTo_ = weatherPreset_==WeatherPreset::Overcast?1:0;
    transitionSeconds_ = transitionElapsed_ = 0;
    for (std::size_t i = 0; i < cloudOffsets_.size(); ++i)
        cloudOffsets_[i] = static_cast<double>(seedHash(weatherSeed_ + static_cast<std::uint32_t>(i)*17161u) & 65535u)/65536;
}
double WorldEnvironment::weatherWeight(double offset) const {
    return smooth(transitionSeconds_>0?
        std::min(1.,(transitionElapsed_+std::min(offset,transitionSeconds_))/transitionSeconds_):1);
}
double WorldEnvironment::weatherCoverageAt(double offset) const {
    if (weatherCycling_)
        return .93*(.5-.5*std::cos(std::fmod(weatherCyclePosition_+std::fmod(offset,weatherCycleSeconds_),
            weatherCycleSeconds_)/weatherCycleSeconds_*6.283185307179586));
    return transitionFrom_ + (transitionTo_-transitionFrom_)*weatherWeight(offset);
}
double WorldEnvironment::sandstormWeight() const {
    return sandstormFrom_+(sandstormTo_-sandstormFrom_)*weatherWeight();
}
double WorldEnvironment::weatherCoverage() const {
    return weatherCoverageAt(0);
}
std::string_view WorldEnvironment::weatherPreset() const {
    switch (weatherPreset_) {
    case WeatherPreset::Clear:return "clear";
    case WeatherPreset::Cloudy:return "cloudy";
    case WeatherPreset::Overcast:return "overcast";
    case WeatherPreset::Sandstorm:return "sandstorm";
    default:return "cycle";
    }
}
double WorldEnvironment::rainIntensity() const {
    return rainIntensityAt(0);
}
double WorldEnvironment::rainIntensityAt(double offset) const {
    if (rainControlled_) return rainSweeping_ ?
        .5-.5*std::cos(std::fmod(rainSweepPosition_+std::fmod(offset,180.),180.)/180.*6.283185307179586) : manualRain_;
    const double target=weatherCycling_?weatherCoverageAt(offset)/.93:weatherRainTo_;
    return std::clamp(weatherRainFrom_+(target-weatherRainFrom_)*weatherWeight(offset),0.,1.);
}
engine::render::WorldWindSettings WorldEnvironment::prevailingWind() const {
    return windSpeedOverride_ ? outskirtWind(*windSpeedOverride_,weatherSeed_) : initialWind_;
}

void WorldEnvironment::setWindSpeed(float metresPerSecond) {
    if (!std::isfinite(metresPerSecond) || metresPerSecond<0.f || metresPerSecond>40.f)
        throw std::invalid_argument("World wind speed must be between 0 and 40 m/s");
    windSpeedOverride_=metresPerSecond;
    wind_.transition(prevailingWind(),1.5);
}

void WorldEnvironment::transitionWeather(std::string_view preset, double seconds) {
    const auto selected = parseWeather(preset);
    if (selected == WeatherPreset::Cycle || !std::isfinite(seconds) || seconds < 0 || seconds > 86400)
        throw std::runtime_error("Weather transition needs a fixed preset and a finite duration up to one day");
    const double stormBefore=sandstormWeight();
    const bool storm=selected==WeatherPreset::Sandstorm;
    if(storm)(void)sandstormProfile();
    sandstormFrom_=stormBefore;sandstormTo_=storm?1:0;
    if(storm&&!sandstormEffect_.looping())sandstormEffect_.resume();
    if(!storm)sandstormEffect_.finish();
    if(storm||stormBefore>0) {
        auto nextWind=prevailingWind();
        if(storm)nextWind=stormWindSettings(initialWind_,float(hour_));
        wind_.transition(nextWind,seconds);
    }
    weatherRainFrom_ = rainIntensity();weatherRainTo_ = selected==WeatherPreset::Overcast?1:0;
    transitionFrom_ = weatherCoverage();transitionTo_ = coverage(selected);
    transitionSeconds_ = seconds;transitionElapsed_ = 0;
    weatherCycling_ = false;weatherPreset_ = selected;enabled_ = true;
}
void WorldEnvironment::toggleWeatherCycle() {
    const double current = weatherCoverage();
    const double currentRain = rainIntensity();
    const bool resuming = weatherPreset_==WeatherPreset::Cycle;
    const double stormBefore=sandstormWeight();
    sandstormFrom_=stormBefore;sandstormTo_=0;sandstormEffect_.finish();
    if(stormBefore>0)wind_.transition(prevailingWind(),4);
    weatherCycling_ = !weatherCycling_;enabled_ = true;
    transitionFrom_ = transitionTo_ = current;
    weatherRainFrom_ = weatherRainTo_ = currentRain;
    transitionSeconds_ = transitionElapsed_ = 0;
    if (weatherCycling_) {
        weatherPreset_ = WeatherPreset::Cycle;
        if (!resuming)
            weatherCyclePosition_ = std::acos(std::clamp(1-2*current/.93,-1.,1.)) / 6.283185307179586 * weatherCycleSeconds_;
        // A fixed cloudy preset can have no rain at the same cloud coverage.
        if (std::abs(currentRain-current/.93)>1e-12||stormBefore>0) transitionSeconds_=4;
    }
}
GameplayWeather WorldEnvironment::gameplayWeather() const {
    if(weatherCycling_||rainSweeping_)return GameplayWeather::Automatic;
    if(weatherPreset_==WeatherPreset::Sandstorm)return GameplayWeather::Sandstorm;
    const double rain=rainControlled_?manualRain_:weatherRainTo_;
    if(rain>.01)return rain<.35?GameplayWeather::LightRain:rain<.75?GameplayWeather::MediumRain:GameplayWeather::HeavyRain;
    return weatherPreset_==WeatherPreset::Clear?GameplayWeather::Clear:
        weatherPreset_==WeatherPreset::Cloudy?GameplayWeather::Cloudy:GameplayWeather::Overcast;
}
void WorldEnvironment::selectGameplayWeather(GameplayWeather choice) {
    // One coherent weather choice replaces any independent rain-review override.
    if(choice==GameplayWeather::Automatic) {
        const auto clouds=weatherCoverage();
        setRainIntensity(rainIntensity());
        transitionFrom_=transitionTo_=clouds;weatherCycling_=false;
        toggleWeatherCycle();rainControlled_=rainSweeping_=false;
    } else {
        const auto sky=choice==GameplayWeather::Clear?"clear":choice==GameplayWeather::Cloudy?"cloudy":
            choice==GameplayWeather::Sandstorm?"sandstorm":"overcast";
        transitionWeather(sky,4);
        rainControlled_=rainSweeping_=false;
        weatherRainTo_=choice==GameplayWeather::LightRain?.2:choice==GameplayWeather::MediumRain?.55:
            choice==GameplayWeather::HeavyRain?1.:0.;
        // Selecting a dry dust storm must not carry the preceding rain into it.
        if(choice==GameplayWeather::Sandstorm)weatherRainFrom_=0;
    }
    transitionRain("cycle",4);
}
void WorldEnvironment::setWeatherObserver(std::array<float,3> p,bool indoors,unsigned quality) {
    if(!std::all_of(p.begin(),p.end(),[](float v){return std::isfinite(v);})||quality>3)
        throw std::invalid_argument("Storm observer");
    weatherObserver_=p;observerIndoors_=indoors;particleQuality_=quality;
}
void WorldEnvironment::advance(double seconds,bool activePlay) {
    if(!std::isfinite(seconds)||seconds<0)throw std::runtime_error("Weather delta");
    if(activePlay&&enabled_&&(sandstormEffect_.active()||storm_||weatherStepRemainder_>0)&&seconds<=120) {
        // Keep fractional host frames out of the authoritative weather/effect
        // clock as well as the particle integrator; both consume the same ticks.
        weatherStepRemainder_+=seconds;
        constexpr double step=1./60.;
        while(weatherStepRemainder_+1e-10>=step){
            weatherStepRemainder_=std::max(0.,weatherStepRemainder_-step);
            advanceState(step,true,true);
        }
    }else advanceState(seconds,activePlay,true);
}
void WorldEnvironment::advanceState(double seconds,bool activePlay,bool simulate) {
    if (!std::isfinite(seconds) || seconds<0) throw std::runtime_error("Invalid environment update seconds");
    if (enabled_ && cycling_ && activePlay) hour_=wrap(hour_+(std::fmod(seconds,cycleSeconds_)/cycleSeconds_)*24);
    if (!enabled_ || !activePlay) return;
    if (seconds>std::numeric_limits<double>::max()-animationSeconds_)
        throw std::runtime_error("Environment animation clock overflow");
    if(simulate&&(sandstormEffect_.active()||storm_)) {
        if(!storm_)storm_=std::make_shared<StormSimulation>(std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT))/".phlosion/sandstorm/v1/particles.json",
            snapshot(),glm::vec3(weatherObserver_[0],weatherObserver_[1],weatherObserver_[2]),observerIndoors_,particleQuality_);
        else if(storm_.use_count()>1)storm_=std::make_shared<StormSimulation>(*storm_);
    }
    const auto windBefore=wind_.offset;
    wind_.advance(seconds);
    sandstormEffect_.advance(seconds);
    animationSeconds_+=seconds;
    // Integrate changing rain with short midpoint steps. Rates use a 60:1
    // weather-clock adapter; evaporation starts only once precipitation stops.
    const int steps = seconds>60 ? 1 : std::max(1,static_cast<int>(std::ceil(seconds*120)));
    const double step=seconds/steps;
    double cycleFallSpeed=0,cycleWindResponse=0,cycleImpactRate=0;
    for (int i=0;i<steps;++i) {
        const double offset=(i+.5)*step;
        const double rain=rainIntensityAt(offset);
        const auto profile=resolvedRain(offset);
        engine::render::WorldWetRates rates;
        rates.moistureAccumulation*=profile.wettingScale;
        rates.puddleAccumulation*=profile.puddleScale;
        const auto wet=engine::render::advanceWorldWetSurface({surfaceWetness_,puddleAmount_},rain,step,rates);
        surfaceWetness_=wet.moisture;puddleAmount_=wet.puddles;
        if (rainSelected_=="cycle") {
            cycleFallSpeed+=static_cast<double>(profile.visual.fallSpeed)/steps;
            cycleWindResponse+=static_cast<double>(profile.visual.windResponse)/steps;
            cycleImpactRate+=static_cast<double>(profile.visual.impactRateScale)/steps;
        }
    }
    if (integratedRainMotion_ && seconds>0) {
        // Integral of smoothstep over the transition, followed by its endpoint.
        const double start=rainTransitionSeconds_>0?std::min(1.,rainTransitionElapsed_/rainTransitionSeconds_):1;
        const double duration=std::min(seconds,std::max(0.,rainTransitionSeconds_-rainTransitionElapsed_));
        const double end=rainTransitionSeconds_>0?std::min(1.,(rainTransitionElapsed_+duration)/rainTransitionSeconds_):1;
        const auto integral=[](double t) { return t*t*t-.5*t*t*t*t; };
        const double weight=duration>0?(integral(end)-integral(start))*rainTransitionSeconds_/seconds+(seconds-duration)/seconds:1;
        auto v=blendRainProfiles(rainFrom_,rainTo_,weight).visual;
        if (rainSelected_=="cycle") {
            v.fallSpeed=static_cast<float>(cycleFallSpeed);v.windResponse=static_cast<float>(cycleWindResponse);
            v.impactRateScale=static_cast<float>(cycleImpactRate);
        }
        const auto wind=windMetresPerSecond();
        const auto meanWind=seconds>0&&seconds<=3600?
            std::array<double,2>{(wind_.offset[0]-windBefore[0])/seconds,(wind_.offset[1]-windBefore[1])/seconds}:
            std::array<double,2>{wind[0],wind[1]};
        const glm::dvec3 velocity(meanWind[0]*v.windResponse,-v.fallSpeed,meanWind[1]*v.windResponse);
        for (int axis=0;axis<3;++axis) {
            const double period=rainTo_.layers?8192.:2048.;
            const double delta=velocity[axis]==0?0:std::fmod(seconds,period/std::abs(velocity[axis]))*velocity[axis];
            rainMotion_.travel[axis]=std::fmod(rainMotion_.travel[axis]+delta,period);
        }
        rainMotion_.impactSeconds=std::fmod(rainMotion_.impactSeconds+std::fmod(seconds,8192/v.impactRateScale)*v.impactRateScale,8192.);
    }
    rainTransitionElapsed_=std::min(rainTransitionSeconds_,rainTransitionElapsed_+std::min(seconds,rainTransitionSeconds_));
    if (seconds>=8192 || precipitationSeconds_+std::fmod(seconds,8192.)>=8192)
        rainMotion_.generation=++rainGeneration_;
    precipitationSeconds_ = std::fmod(precipitationSeconds_+std::fmod(seconds,8192.),8192.);
    if (rainSweeping_) rainSweepPosition_=std::fmod(rainSweepPosition_+std::fmod(seconds,180.),180.);
    if (weatherCycling_)
        weatherCyclePosition_ = std::fmod(weatherCyclePosition_+std::fmod(seconds,weatherCycleSeconds_),weatherCycleSeconds_);
    transitionElapsed_ = std::min(transitionSeconds_,transitionElapsed_+std::min(seconds,transitionSeconds_));
    const std::array<double,4> scales{.11/600.,.11/600.,.065/1400.,.065/1400.};
    for (std::size_t i=0;i<cloudOffsets_.size();++i) {
        const double initial=static_cast<double>(seedHash(weatherSeed_+static_cast<std::uint32_t>(i)*17161u)&65535u)/65536;
        cloudOffsets_[i]=std::fmod(initial+wind_.offset[i%2]*scales[i],1.);
        if(cloudOffsets_[i]<0)cloudOffsets_[i]+=1;
    }
    if(simulate&&storm_) {
        storm_->advance(snapshot(),glm::vec3(weatherObserver_[0],weatherObserver_[1],weatherObserver_[2]),observerIndoors_,particleQuality_);
        if(!sandstormEffect_.active()&&storm_->frame()->count()==0)storm_.reset();
    }
}
void WorldEnvironment::scrub(double hours) {
    if (!std::isfinite(hours)) throw std::runtime_error("Invalid environment scrub");
    hour_=wrap(hour_+hours);enabled_=true;cycling_=false;
}
WorldEnvironmentSnapshot WorldEnvironment::snapshot(double remainderSeconds, bool activePlay) const {
    if (remainderSeconds!=0 && activePlay && enabled_) {
        auto interpolated=*this;interpolated.advanceState(remainderSeconds,true,false);
        return interpolated.snapshot();
    }
    WorldEnvironmentSnapshot out;out.enabled=enabled_;out.mistEnabled=mistEnabled_;
    if (!enabled_) return out;
    std::size_t next=1;while (profiles[next].hour<hour_) ++next;
    const auto& a=profiles[next-1];const auto& b=profiles[next];
    float weight=static_cast<float>((hour_-a.hour)/(b.hour-a.hour));
    weight=weight*weight*(3-2*weight);
    const auto blend=[weight](float x,float y) {return x+(y-x)*weight;};
    for (std::size_t i=0;i<3;++i) {
        out.sunRadiance[i]=blend(a.sun[i],b.sun[i]);out.ambientRadiance[i]=blend(a.ambient[i],b.ambient[i]);
        out.hazeRadiance[i]=blend(a.haze[i],b.haze[i]);
    }
    const double angle=(hour_-6)/24*6.283185307179586;
    const std::array direction{static_cast<float>(std::cos(angle)),static_cast<float>(.75*std::sin(angle)),static_cast<float>(.35*std::sin(angle))};
    const float length=std::hypot(direction[0],direction[1],direction[2]);
    for (std::size_t i=0;i<3;++i) out.sunDirection[i]=direction[i]/length;
    out.exposure=blend(a.exposure,b.exposure);out.hazeDensity=blend(a.density,b.density);
    out.skyIntensity=blend(a.skyIntensity,b.skyIntensity);out.hazeHeightFalloff=.045f;out.hazeMaxOpacity=.75f;
    out.nightSkyRadiance={.005f,.009f,.020f};
    out.sunAngularRadius=.006975f; // 1.5x the previous disk, about 0.8 degree diameter.
    out.sunHaloStrength=.12f;out.sunHaloWidth=.022f;
    const auto smooth=[](float low,float high,float value) {
        const float t=std::clamp((value-low)/(high-low),0.f,1.f);return t*t*(3-2*t);
    };
    const float sunVisibility=smooth(-.025f,.025f,out.sunDirection[1]);
    for (auto& channel : out.sunRadiance) channel*=sunVisibility;
    // An authored opposite orbit, with a lower culmination than the sun. The
    // lunar calendar is deliberately fixed while the environment is a preview.
    out.moonDirection={-out.sunDirection[0],-out.sunDirection[1]*.55f,-out.sunDirection[2]};
    const float moonLength=std::hypot(out.moonDirection[0],out.moonDirection[1],out.moonDirection[2]);
    for (auto& channel : out.moonDirection) channel/=moonLength;
    const float moonVisibility=smooth(0.f,.10f,out.moonDirection[1]) *
        (1-smooth(-.14f,-.025f,out.sunDirection[1]));
    out.moonRadiance={.13f*moonVisibility,.16f*moonVisibility,.23f*moonVisibility};
    out.moonAngularRadius=.0105f;out.moonPhase=.82f;out.starIntensity=.5f;
    const float cloud = static_cast<float>(weatherCoverage());
    out.cloudCoverage = cloud;
    out.rainIntensity = static_cast<float>(rainIntensity());
    out.surfaceWetness = static_cast<float>(surfaceWetness_);
    out.puddleAmount = static_cast<float>(puddleAmount_);
    out.precipitationSeconds = precipitationSeconds_;
    out.animationSeconds = animationSeconds_;
    out.wind=wind_.snapshot();out.sharedWind=true;
    out.precipitationWind = windMetresPerSecond();
    out.precipitationWindOffset=wind_.offset;
    out.precipitationWindIntegrated=true;
    out.timeOfDayHours=static_cast<float>(hour_);
    out.sky.turbidity=2.5f+cloud*4.5f;
    const float skyDay=smooth(-.14f,.02f,out.sunDirection[1]);
    // The sky shader converts this authored star-map input to radiance with a 1000x scale.
    out.starIntensity=.0005f*(1-skyDay);
    for(unsigned i=0;i<3;++i) {
        // Match the normalized daylight radiance used by this scene's sun and materials.
        // The previous 100x daylight scale pushed the blue sky into the display shoulder.
        constexpr std::array<float,3> clearDome{5.f,8.f,12.f};
        out.sky.domeColor[i]=std::lerp(clearDome[i],12.f,cloud)*skyDay+
            100.f*(1-skyDay)*out.nightSkyRadiance[i];
        out.sky.skylightColor[i]=12.f*skyDay+100.f*(1-skyDay)*out.nightSkyRadiance[i];
    }
    out.sky.cirrusOpacity=.02f+cloud*.51f;
    out.sky.groundReflectance={.18f,.14f,.09f};
    out.clouds.density=.035f+cloud*.08f;
    // Shared integrated wind is continuous across pauses, presets and scenes.
    for(unsigned i=0;i<2;++i) {
        const double offset=wind_.offset[i];
        out.clouds.coverageOffset[i]=float(std::fmod(offset/3500.0,10.0));
        out.clouds.noiseOffset[i]=float(std::fmod(offset/3500.0,10.0));
        out.clouds.detailOffset[i]=float(std::fmod(offset/3500.0,10.0));
    }
    out.precipitationSeed = weatherSeed_;
    if (cloud > 0) {
        out.cloudDensity = 1.15f+cloud*.7f;
        out.cloudTint = {1,.98f,.96f};
        for (std::size_t i = 0; i < cloudOffsets_.size(); ++i)
            out.cloudOffsets[i] = std::min(static_cast<float>(cloudOffsets_[i]),std::nextafter(1.f,0.f));

        const auto luma = [](const auto& c) { return c[0]*.2126f+c[1]*.7152f+c[2]*.0722f; };
        const float ambient = luma(out.ambientRadiance)*1.15f, haze = luma(out.hazeRadiance);
        for (std::size_t i = 0; i < 3; ++i) {
            // Cloud shadows now attenuate direct light spatially in the renderer.
            out.ambientRadiance[i] += (ambient-out.ambientRadiance[i])*cloud*.65f;
            out.hazeRadiance[i] += (haze-out.hazeRadiance[i])*cloud*.65f;
            out.nightSkyRadiance[i] *= 1-cloud*.45f;
        }
        out.hazeDensity *= 1+cloud*.65f;
        out.skyIntensity *= 1-cloud*.25f;
    }
    // Clear weather keeps atmospheric depth, without the thick rain/storm veil.
    out.hazeDensity*=.06f+.94f*std::max(cloud,out.rainIntensity);
    out.blowingDustWeight=static_cast<float>(sandstormWeight());
    out.dustEffectSeconds=sandstormEffect_.seconds();out.dustGeneration=sandstormEffect_.generation();
    out.dustEffectActive=sandstormEffect_.active();
    if(storm_)out.weatherParticles=storm_->frame();

    if(out.blowingDustWeight>0)sandstormProfile().atmosphere(out);
    return out;
}
WorldEnvironment configuredWorldEnvironment() {
    WorldEnvironment state;
    state.configure(engine::env::get("PHLOSION_WORLD_ENVIRONMENT").value_or("cycle"),
        std::stod(engine::env::get("PHLOSION_WORLD_HOUR").value_or("-1")),
        std::stod(engine::env::get("PHLOSION_WORLD_CYCLE_SECONDS").value_or("120")));
    const auto seedText = engine::env::get("PHLOSION_WORLD_WEATHER_SEED").value_or("417");
    std::uint32_t seed = 0;
    const auto result = std::from_chars(seedText.data(),seedText.data()+seedText.size(),seed);
    if (result.ec != std::errc{} || result.ptr != seedText.data()+seedText.size())
        throw std::runtime_error("Weather seed must be an unsigned 32-bit integer");
    if (const auto speed = engine::env::get("PHLOSION_WORLD_WIND_SPEED")) {
        std::size_t end = 0;
        const float value = std::stof(*speed, &end);
        if (end != speed->size() || !std::isfinite(value) || value < 0.f || value > 40.f)
            throw std::invalid_argument("World wind speed must be between 0 and 40 m/s");
        state.configureWind(outskirtWind(value,seed));
    }
    state.configureWeather(engine::env::get("PHLOSION_WORLD_WEATHER").value_or("cycle"),seed,
        std::stod(engine::env::get("PHLOSION_WORLD_WEATHER_CYCLE_SECONDS").value_or("180")));
    state.configureRain(engine::env::get("PHLOSION_RAIN_PRESET").value_or(state.weatherCycling()?"cycle":"steady"));
    if (const auto intensity=engine::env::get("PHLOSION_RAIN_INTENSITY"))
        state.configureRainIntensity(std::stod(*intensity),engine::env::flagEnabled("PHLOSION_RAIN_SWEEP"));
    const double reviewSeconds=std::stod(engine::env::get("PHLOSION_WORLD_WETNESS_REVIEW_SECONDS").value_or("0"));
    if (!std::isfinite(reviewSeconds) || reviewSeconds<0 || reviewSeconds>60)
        throw std::runtime_error("Wetness review conditioning must be between zero and sixty seconds");
    if (reviewSeconds>0) state.advance(reviewSeconds,true);
    return state;
}
} // namespace cyberpunk::environment
