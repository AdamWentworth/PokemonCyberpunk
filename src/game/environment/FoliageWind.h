#pragma once
#include "engine/render/WorldWindController.h"
#include <array>
#include <span>
#include <glm/glm.hpp>

namespace cyberpunk::environment {
// Source coordinates are Z-up. Keep these weights out of the ordinary GLB path.
struct FoliageVertex {
    glm::vec3 position{}, normal{}, tangent{};
    glm::vec2 uv{};
    std::array<glm::vec4,3> extra{};
};
using FoliageWindState = std::array<glm::vec4,13>;
struct FoliageWindCurve {
    std::array<float,20> speed{},bend{},turbulence{},flex{};
};
struct FoliageWindModel {
    FoliageWindState initial{};
    std::array<FoliageWindCurve,3> curves;
    FoliageWindState state(float strength,double seconds,glm::vec3 direction) const;
    FoliageWindState state(const engine::render::WorldWindSnapshot&) const;
};
float foliageCurve(const std::array<float,20>& curve,float strength);
glm::vec4 foliageNoise(std::span<const glm::vec4> pixels,int width,int height,glm::vec2 uv);
struct FoliageDeformation {
    glm::vec3 position{}, normal{}, tangent{};
};
FoliageDeformation deformFoliageFrame(const FoliageVertex&,const FoliageWindState&,glm::vec2 world,
    std::span<const glm::vec4> noise,int noiseWidth,int noiseHeight);
glm::vec3 deformFoliage(const FoliageVertex&,const FoliageWindState&,glm::vec2 world,
    std::span<const glm::vec4> noise,int noiseWidth,int noiseHeight);
}
