#pragma once
#include <array>
#include <glm/glm.hpp>

namespace cyberpunk::environment {
// Both scene and shadow matrices use the engine's OpenGL clip convention;
// backend-specific Y/depth conversion happens after the project vertex hook.
struct FoliageViewBounds {
    std::array<glm::vec4,6> planes;
    explicit FoliageViewBounds(const float* matrix) {
        for(int axis=0;axis<3;++axis)for(int side=0;side<2;++side) {
            auto& plane=planes[axis*2+side];const float sign=side?1.f:-1.f;
            for(int column=0;column<4;++column)plane[column]=matrix[column*4+3]+sign*matrix[column*4+axis];
            const float length=glm::length(glm::vec3(plane));
            if(length>1e-8f)plane/=length;
        }
    }
    bool intersects(glm::vec3 center,float radius) const {
        for(const auto& p:planes)if(glm::dot(glm::vec3(p),center)+p.w < -radius)return false;
        return true;
    }
};
}
