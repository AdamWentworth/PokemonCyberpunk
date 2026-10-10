#include "game/environment/WorldEnvironment.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace cyberpunk::environment {
namespace {
double wrap(double hour) { return hour-std::floor(hour/24)*24; }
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
void WorldEnvironment::configure(std::string_view preset, double hour, double cycleSeconds) {
    if (preset!="legacy" && preset!="noon" && preset!="dawn" && preset!="sunset" && preset!="night" && preset!="cycle")
        throw std::runtime_error("Unknown world environment preset");
    if (!std::isfinite(hour) || !std::isfinite(cycleSeconds) || cycleSeconds < 1)
        throw std::runtime_error("World hour and cycle seconds must be finite; cycle must be at least one second");
    initialEnabled_=preset!="legacy";initialCycling_=preset=="cycle";
    initialHour_=wrap(hour==-1 ? (preset=="sunset" ? 17.5 : preset=="dawn" ? 6.5 : preset=="night" ? 0 : 12) : hour);
    cycleSeconds_=cycleSeconds;reset();
}
void WorldEnvironment::reset() { hour_=initialHour_;enabled_=initialEnabled_;cycling_=initialCycling_; }
void WorldEnvironment::advance(double seconds, bool activePlay) {
    if (!std::isfinite(seconds) || seconds<0) throw std::runtime_error("Invalid environment update seconds");
    if (enabled_ && cycling_ && activePlay) hour_=wrap(hour_+(std::fmod(seconds,cycleSeconds_)/cycleSeconds_)*24);
}
void WorldEnvironment::scrub(double hours) {
    if (!std::isfinite(hours)) throw std::runtime_error("Invalid environment scrub");
    hour_=wrap(hour_+hours);enabled_=true;cycling_=false;
}
engine::render::WorldEnvironmentLighting WorldEnvironment::snapshot(double remainderSeconds, bool activePlay) const {
    if (remainderSeconds!=0 && activePlay && enabled_ && cycling_) {
        auto interpolated=*this;interpolated.advance(remainderSeconds,true);
        return interpolated.snapshot();
    }
    engine::render::WorldEnvironmentLighting out;out.enabled=enabled_;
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
    return out;
}
WorldEnvironment configuredWorldEnvironment() {
    WorldEnvironment state;
    state.configure(engine::env::get("PHLOSION_WORLD_ENVIRONMENT").value_or("legacy"),
        std::stod(engine::env::get("PHLOSION_WORLD_HOUR").value_or("-1")),
        std::stod(engine::env::get("PHLOSION_WORLD_CYCLE_SECONDS").value_or("120")));
    return state;
}
} // namespace cyberpunk::environment
