#pragma once
#include "engine/core/Environment.h"
#include <filesystem>
#include <stdexcept>
#include <string_view>

namespace cyberpunk::environment {
enum class RainStyle { Current, Cp2077, Cp2077V2, Cp2077V3, Cp2077V4, HybridExperiment };
inline RainStyle parseRainStyle(std::string_view name) {
    if (name=="current") return RainStyle::Current;
    if (name=="cp2077") return RainStyle::Cp2077;
    if (name=="cp2077-v2") return RainStyle::Cp2077V2;
    if (name=="cp2077-v3") return RainStyle::Cp2077V3;
    if (name=="cp2077-v4") return RainStyle::Cp2077V4;
    if (name=="hybrid-experiment") return RainStyle::HybridExperiment;
    throw std::runtime_error("Unknown rain style: "+std::string(name));
}
inline RainStyle configuredRainStyle() {
    return parseRainStyle(engine::env::get("PHLOSION_RAIN_STYLE").value_or("current"));
}
enum class WeatherAudioStyle { Current, Cp2077 };
inline WeatherAudioStyle parseWeatherAudioStyle(std::string_view name) {
    if (name=="current") return WeatherAudioStyle::Current;
    if (name=="cp2077") return WeatherAudioStyle::Cp2077;
    throw std::runtime_error("Unknown weather audio style: "+std::string(name));
}
inline WeatherAudioStyle configuredWeatherAudioStyle() {
    return parseWeatherAudioStyle(engine::env::get("PHLOSION_WEATHER_AUDIO_STYLE").value_or("current"));
}
} // namespace cyberpunk::environment
