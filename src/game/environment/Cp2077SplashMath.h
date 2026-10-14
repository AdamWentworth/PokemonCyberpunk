#pragma once
#include "game/environment/Cp2077RainMath.h"
#include <array>
#include <cstdint>

namespace cyberpunk::environment::cp2077 {
// Authored rain_ground_splash curves. The runtime evaluator is an adapter;
// REDengine's exact 16-sample curve baking convention remains unresolved.
inline float splashAlpha(float life) {
    if(life<=.33f) return .991670012f+(1-.991670012f)*saturate(life/.33f);
    return life<=.66f?1.f:saturate((1-life)/.34f);
}
inline glm::vec2 splashSize(float life) {
    constexpr std::array<float,5> t{0,.139595f,.409635f,.747013f,.997513f};
    const std::array<glm::vec2,5> v{{{.407328993f,.427843004f},{1,1.37496698f},
        {.890613019f,1.24860406f},{.664246976f,.588440001f},{.204973996f,.227522999f}}};
    for(std::size_t i=1;i<t.size();++i) if(life<t[i]) return glm::mix(v[i-1],v[i],saturate((life-t[i-1])/(t[i]-t[i-1])))*.5f;
    return v.back()*.5f;
}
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
