#include "game/environment/WeatherAcoustics.h"
#include <cmath>

namespace cyberpunk::environment {
WeatherAcoustics::WeatherAcoustics(const OutdoorRain& cover,bool battle) {
    // Stand and train roof centres, plus their front eaves. Field and battle
    // assets have different placements; each point still needs geometric proof.
    const float z=battle?-29.4f:-5.5f;
    const std::array<glm::vec2,2> roofs{{{battle?-3.5f:-1.5f,z},{battle?5.5f:7.f,z}}};
    const std::array<float,2> groundX{battle?-5.5f:-3.5f,battle?7.f:9.f};
    const std::array<float,2> eaveX{battle?-5.f:-3.05f,battle?6.f:8.1f};
    for (std::size_t i=0;i<2;++i) {
        const auto roof=cover.query({roofs[i].x,60,roofs[i].y},{0,-120,0});
        if (!roof || roof->point.y<2 || std::abs(roof->normal.y)<.5f) continue;
        sources_[i]={static_cast<int>(i+1+(battle?4:0)),RainSound::Roof,roof->point,22};
        const auto ground=cover.query({groundX[i],60,z},{0,-120,0});
        const auto eave=cover.query({eaveX[i],60,z},{0,-120,0});
        if (!ground || !eave || std::abs(ground->point.y)>.5f ||
            std::abs(ground->normal.y)<.9f || eave->point.y<2 ||
            std::abs(eave->point.y-roof->point.y)>1) continue;
        sources_[i+2]={static_cast<int>(i+3+(battle?4:0)),RainSound::Drip,ground->point+glm::vec3(0,.1f,0),12};
    }
}
} // namespace cyberpunk::environment
