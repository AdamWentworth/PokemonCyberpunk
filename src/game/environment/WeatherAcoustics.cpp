#include "game/environment/WeatherAcoustics.h"
#include "game/environment/OutdoorProfile.h"
#include <cmath>

namespace cyberpunk::environment {
WeatherAcoustics::WeatherAcoustics(const OutdoorRain& cover,bool battle) {
    // Stand and train roof centres, plus their front eaves. Field and battle
    // assets have different placements; each point still needs geometric proof.
    const float z=battle?-29.4f:-5.5f;
    const std::array<glm::vec2,2> roofs{{{battle?-3.5f:-1.5f,z},{battle?5.5f:7.f,z}}};
    const std::array<float,2> groundX{battle?-5.5f:-3.5f,battle?7.f:9.f};
    const std::array<float,2> eaveX{battle?-5.f:-3.05f,battle?6.f:8.1f};
    const auto* profile=configuredOutdoorProfile();
    for (std::size_t i=0;i<2;++i) {
        const auto roofPoint=profile?glm::vec2(profile->acoustics[i].roof[0],profile->acoustics[i].roof[1]):roofs[i];
        const auto groundPoint=profile?glm::vec2(profile->acoustics[i].ground[0],profile->acoustics[i].ground[1]):glm::vec2(groundX[i],z);
        const auto eavePoint=profile?glm::vec2(profile->acoustics[i].eave[0],profile->acoustics[i].eave[1]):glm::vec2(eaveX[i],z);
        const auto roof=cover.query({roofPoint.x,60,roofPoint.y},{0,-120,0});
        if (!roof || roof->point.y<2 || std::abs(roof->normal.y)<.5f) continue;
        const auto offset=battle&&!profile?4:0;
        sources_[i]={static_cast<int>(i+1+offset),RainSound::Roof,roof->point,22};
        const auto ground=cover.query({groundPoint.x,60,groundPoint.y},{0,-120,0});
        const auto eave=cover.query({eavePoint.x,60,eavePoint.y},{0,-120,0});
        if (!ground || !eave || std::abs(ground->point.y)>.5f ||
            std::abs(ground->normal.y)<.9f || eave->point.y<2 ||
            std::abs(eave->point.y-roof->point.y)>1) continue;
        sources_[i+2]={static_cast<int>(i+3+offset),RainSound::Drip,ground->point+glm::vec3(0,.1f,0),12};
    }
}
} // namespace cyberpunk::environment
