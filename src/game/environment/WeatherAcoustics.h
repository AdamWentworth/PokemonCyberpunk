#pragma once
#include "game/environment/OutdoorRain.h"

namespace cyberpunk::environment {
enum class RainSound { Roof, Drip };
struct RainSoundSource {
    int id=0;
    RainSound kind=RainSound::Roof;
    glm::vec3 position{};
    float radius=18;
};
struct WeatherAudioFrame {
    glm::vec3 position{},right{1,0,0};
    std::span<const RainSoundSource> sources;
    bool indoors=false;
};
// Authored Outskirt candidates, resolved once against the loaded solid scene.
class WeatherAcoustics {
public:
    WeatherAcoustics(const OutdoorRain&,bool battle);
    std::span<const RainSoundSource> sources() const { return sources_; }
private:
    std::array<RainSoundSource,4> sources_{};
};
} // namespace cyberpunk::environment
