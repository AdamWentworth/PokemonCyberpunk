#include "engine/vfx/portable/PortableEffect.h"
#include "engine/vfx/portable/PortableAudio.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <filesystem>
#include <stdexcept>

namespace {
void check(bool condition) {
    if (!condition) throw std::runtime_error("Portable Confusion contract failed");
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::filesystem::path root(argv[1]);
    const vfx::portable::PortableEffect attack(root / "attack-3d.vfx.json");
    const vfx::portable::PortableEffect damage(root / "damage.vfx.json");
    check(attack.effect().id == "colosseum.confusion.attack-3d");
    check(damage.effect().id == "colosseum.confusion.damage");
    check(attack.effect().durationMs == 2876 && damage.effect().durationMs == 3128);
    check(!attack.effect().cardSpans.empty() && !damage.effect().frames.empty());
    check(vfx::portable::loadAudio(root / "attack-3d.vfx.json").front().startMs == 0);
    check(vfx::portable::loadAudio(root / "damage.vfx.json").front().startMs == 0);

    const glm::mat4 identity(1.0f);
    const auto attackFront = attack.sample(433, identity, {1, 0, 0}, {0, 1, 0});
    const auto attackSide = attack.sample(433, identity, {0, 0, -1}, {0, 1, 0});
    const auto impact = damage.sample(433, identity, {1, 0, 0}, {0, 1, 0});
    check(!attackFront.empty() && attackFront.size() == attackSide.size());
    check(impact.size() == damage.effect().sample(433).size());
    for (std::size_t i = 0; i < attackFront.size(); ++i) {
        check(!attackFront[i].texture.empty());
        check(attackFront[i].vertices.size() == 4 && attackFront[i].indices.size() == 6);
        for (std::size_t n = 0; n < 4; ++n) {
            const auto& a = attackFront[i].vertices[n];
            const auto& b = attackSide[i].vertices[n];
            check(std::abs(a.x - b.x) < 1e-5f && std::abs(a.y - b.y) < 1e-5f &&
                  std::abs(a.z - b.z) < 1e-5f);
        }
    }
    for (const auto& draw : impact) {
        check(draw.vertices.size() == 4 && draw.indices.size() == 6);
        for (const auto& vertex : draw.vertices)
            check(std::isfinite(vertex.x) && std::isfinite(vertex.y) &&
                  std::isfinite(vertex.z) && std::isfinite(vertex.a));
    }
    const auto moved = attack.sample(433,
        glm::translate(identity, glm::vec3(2, 0, 0)), {1, 0, 0}, {0, 1, 0});
    check(std::abs(moved.front().vertices.front().x -
                   attackFront.front().vertices.front().x - 2.0f) < 1e-4f);
    check(attack.sample(2876, identity, {1, 0, 0}, {0, 1, 0}).empty());
    check(damage.sample(-1, identity, {1, 0, 0}, {0, 1, 0}).empty());
}
