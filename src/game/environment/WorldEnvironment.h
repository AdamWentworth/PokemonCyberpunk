#pragma once
#include "game/environment/WorldEnvironmentSnapshot.h"
#include "engine/render/WorldWind.h"
#include "engine/render/WeatherTimeline.h"
#include "game/environment/RainPresets.h"
#include <cstdint>
#include <optional>
#include <string_view>

namespace cyberpunk::field { struct StationWeather; }

namespace cyberpunk::environment {
class StormSimulation;
class WorldEnvironment;
void applyStationWeather(WorldEnvironment&,const field::StationWeather&);
enum class GameplayWeather { Automatic, Clear, Cloudy, Overcast, LightRain, MediumRain, HeavyRain, Sandstorm };
enum class WeatherPreset { Clear, Cloudy, Overcast, Sandstorm, Cycle };
class WorldEnvironment {
public:
    WorldEnvironment();
    void configure(std::string_view preset, double hour = -1, double cycleSeconds = 120);
    void reset();
    void advance(double acceptedSeconds, bool activePlay);
    void setWeatherObserver(std::array<float,3> position,bool indoors,unsigned quality);

    void scrub(double hours);
    void toggleCycle() { cycling_ = !cycling_; enabled_ = true; }
    void configureWeather(std::string_view preset, std::uint32_t seed = 417,
        double cycleSeconds = 180);
    void transitionWeather(std::string_view preset, double seconds = 12);
    void toggleWeatherCycle();
    void selectGameplayWeather(GameplayWeather);
    GameplayWeather gameplayWeather() const;
    bool mistEnabled() const { return mistEnabled_; }
    void setMistEnabled(bool enabled) { mistEnabled_=enabled; }
    void configureRain(std::string_view preset);
    void transitionRain(std::string_view preset,double seconds=4);
    void configureRainIntensity(double intensity, bool sweep=false);
    void setRainIntensity(double intensity);
    void setRainSweep(bool enabled);
    bool rainControlled() const { return rainControlled_; }
    bool rainSweeping() const { return rainSweeping_; }
    std::string_view rainPreset() const { return rainSelected_; }
    bool rainTransitioning() const { return rainTransitionElapsed_<rainTransitionSeconds_; }
    RainPresentation rainSnapshot(double remainderSeconds=0,bool activePlay=false) const;
    double weatherCoverage() const;
    double sandstormWeight() const;
    const engine::render::WeatherTimeline& sandstormEffect() const {return sandstormEffect_;}
    double rainIntensity() const;
    double precipitationSeconds() const { return precipitationSeconds_; }
    double surfaceWetness() const { return surfaceWetness_; }
    double puddleAmount() const { return puddleAmount_; }
    std::string_view weatherPreset() const;
    bool weatherCycling() const { return weatherCycling_; }
    bool weatherTransitioning() const { return transitionElapsed_ < transitionSeconds_; }
    double weatherCycleSeconds() const { return weatherCycleSeconds_; }
    double weatherCyclePosition() const { return weatherCyclePosition_; }
    std::uint32_t weatherSeed() const { return weatherSeed_; }
    std::array<float, 2> windMetresPerSecond() const { return wind_.velocity; }
    void setWind(std::array<float,2> velocity) { wind_.setVelocity(velocity); }
    float baseWindSpeed() const { return windSpeedOverride_.value_or(initialWind_.speed); }
    void setWindSpeed(float metresPerSecond);
    void configureWind(engine::render::WorldWindSettings settings) { wind_.reset(settings); initialWind_=settings; }
    void transitionWind(engine::render::WorldWindSettings settings,double seconds=12) { wind_.transition(settings,seconds); }
    WorldEnvironmentSnapshot snapshot(double remainderSeconds = 0, bool activePlay = false) const;
    double hour() const { return hour_; }
    bool enabled() const { return enabled_; }
    bool cycling() const { return cycling_; }
private:
    void advanceState(double,bool,bool);
    std::shared_ptr<StormSimulation> storm_;
    double weatherStepRemainder_=0;
    std::array<float,3> weatherObserver_{};
    bool observerIndoors_=false;
    unsigned particleQuality_=1;
    double rainWeight(double offset=0) const;
    double weatherWeight(double offset=0) const;
    double weatherCoverageAt(double offset) const;
    double rainIntensityAt(double offset) const;
    RainProfile resolvedRain(double offset=0) const;
    std::shared_ptr<const RainPresets> rainPresets_;
    RainProfile rainFrom_,rainTo_;
    std::string initialRainSelected_="steady",rainSelected_="steady";
    double rainTransitionSeconds_=0,rainTransitionElapsed_=0;
    engine::render::RainMotion rainMotion_;
    std::uint64_t rainGeneration_=0;
    bool integratedRainMotion_=false;
    bool rainControlled_=false, initialRainControlled_=false;
    bool rainSweeping_=false, initialRainSweeping_=false;
    double manualRain_=0, initialManualRain_=0, rainSweepPosition_=0;
    double hour_ = 12, initialHour_ = 12, cycleSeconds_ = 120;
    bool enabled_ = false, cycling_ = false, initialEnabled_ = false, initialCycling_ = false;
    void resetWeather();
    WeatherPreset initialWeatherPreset_ = WeatherPreset::Clear;
    WeatherPreset weatherPreset_ = WeatherPreset::Clear;
    std::uint32_t weatherSeed_ = 417;
    double weatherCycleSeconds_ = 180, weatherCyclePosition_ = 0;
    double transitionFrom_ = 0, transitionTo_ = 0;
    double sandstormFrom_=0,sandstormTo_=0;
    engine::render::WeatherTimeline sandstormEffect_{{16.3441257,5,7}};
    double weatherRainFrom_ = 0, weatherRainTo_ = 0;
    double transitionSeconds_ = 0, transitionElapsed_ = 0;
    bool weatherCycling_ = false;
    bool mistEnabled_ = true;
    std::array<double, 4> cloudOffsets_{};
    double precipitationSeconds_ = 0;
    double animationSeconds_ = 0;
    engine::render::WorldWindSettings prevailingWind() const;
    engine::render::WorldWindSettings initialWind_;
    std::optional<float> windSpeedOverride_;
    engine::render::WorldWindController wind_;
    double surfaceWetness_ = 0, puddleAmount_ = 0;
};
WorldEnvironment configuredWorldEnvironment();
} // namespace cyberpunk::environment
