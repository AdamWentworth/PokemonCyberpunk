#pragma once
#include "game/environment/Cp2077RainMath.h"
#include <array>
#include <cstdint>

namespace cyberpunk::environment::cp2077 {
// Compiled sixteen-sample emitter curves; size includes the authored 0.5 scale.
inline constexpr std::array<float,16> splashAlphaSamples{0.991670012f,0.99335289f,0.995035648f,0.996718526f,0.998401284f,1.f,1.f,1.f,1.f,1.f,0.980392158f,0.784313738f,0.588235319f,0.392156899f,0.19607842f,0.f};
inline constexpr std::array<glm::vec2,16> splashSizeSamples{{{0.203664497f,0.213921502f},{0.345186055f,0.440081447f},{0.486707598f,0.666241407f},{0.48776567f,0.673350453f},{0.474263072f,0.657752395f},{0.460760534f,0.642154396f},{0.447257966f,0.626556337f},{0.426173627f,0.568503678f},{0.403808385f,0.503278732f},{0.381443143f,0.438053727f},{0.35907793f,0.372828752f},{0.336712718f,0.307603776f},{0.283549607f,0.256048501f},{0.22243543f,0.208022296f},{0.161321297f,0.159996092f},{0.102486998f,0.1137615f}}};
template<class T> inline T splashCurve(const std::array<T,16>& values,float life) {
    const float t=saturate(life)*15.f;const auto index=std::min(14u,unsigned(t));
    return glm::mix(values[index],values[index+1],t-float(index));
}
inline float splashAlpha(float life){return splashCurve(splashAlphaSamples,life);}
inline glm::vec2 splashSize(float life){return splashCurve(splashSizeSamples,life);}
// Deterministic Phlosion RNG adapter, not REDengine's unrecovered RNG.
inline float splashRandom(std::uint64_t event,std::uint32_t lane) {
    std::uint32_t x=static_cast<std::uint32_t>(event)^static_cast<std::uint32_t>(event>>32)^(lane*0x9e3779b9u);
    x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;
    return static_cast<float>(x>>8)*(1.f/16777216.f);
}
inline float splashCoverage(float textureAlpha,float particleAlpha) {
    return std::max(0.f,saturate(textureAlpha*particleAlpha*.600000024f)-.001f);
}
}
