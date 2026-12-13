#pragma once
#include <glm/glm.hpp>

namespace cyberpunk::battle {

// The shared battle assets face along X. In the main station, Wes stands
// north of the center and faces +Z. Rebuild markers are already world-space.
struct BattlePlacement {
    glm::vec3 center{0};
    bool playerAtNorth = false;

    float yawDegrees() const { return playerAtNorth ? -90.f : 0.f; }
    glm::vec3 direction(glm::vec3 v) const {
        return playerAtNorth ? glm::vec3(-v.z, v.y, v.x) : v;
    }
    glm::vec3 point(glm::vec3 v) const { return center + direction(v); }
    glm::vec3 localDirection(glm::vec3 v) const {
        return playerAtNorth ? glm::vec3(v.z, v.y, -v.x) : v;
    }
    glm::vec3 localPoint(glm::vec3 v) const { return localDirection(v - center); }
    glm::mat4 transform(glm::vec3 offset) const {
        return {glm::vec4(direction({1,0,0}),0), glm::vec4(0,1,0,0),
                glm::vec4(direction({0,0,1}),0), glm::vec4(point(offset),1)};
    }
};

} // namespace cyberpunk::battle
