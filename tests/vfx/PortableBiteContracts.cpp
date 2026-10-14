#include "engine/vfx/portable/PortableEffect.h"
#include "engine/vfx/portable/PortableAudio.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <algorithm>
#include <filesystem>
#include <stdexcept>

namespace {
void check(bool condition) {
    if (!condition) throw std::runtime_error("Portable Bite contract failed");
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::filesystem::path root(argv[1]);
    const vfx::portable::PortableEffect attack(root / "attack.vfx.json");
    const vfx::portable::PortableEffect damage(root / "damage.vfx.json");
    check(attack.effect().id == "colosseum.bite.attack");
    check(damage.effect().id == "colosseum.bite.damage");
    check(attack.effect().audio.size() == 1u &&
          attack.effect().audio.front().startMs == 0);
    check(damage.effect().audio.size() == 1u &&
          damage.effect().audio.front().startMs == 333);
    const auto attackAudio = vfx::portable::loadAudio(root / "attack.vfx.json");
    const auto damageAudio = vfx::portable::loadAudio(root / "damage.vfx.json");
    const auto fullAttackAudio = vfx::portable::loadAudio(attack.effect());
    const auto fullDamageAudio = vfx::portable::loadAudio(damage.effect());
    for (const auto& pair : {std::pair{&attackAudio, &fullAttackAudio},
                             std::pair{&damageAudio, &fullDamageAudio}}) {
        check(pair.first->size() == pair.second->size());
        for (std::size_t i = 0; i < pair.first->size(); ++i) {
            const auto& fast = pair.first->at(i);
            const auto& full = pair.second->at(i);
            check(fast.startMs == full.startMs && fast.clip->channels() == full.clip->channels());
            check(std::ranges::equal(fast.clip->samples(), full.clip->samples()));
        }
    }
    check(attackAudio.size() == 1u && attackAudio.front().startMs == 0 &&
          attackAudio.front().clip->channels() == 2u &&
          attackAudio.front().clip->frameCount() > 100000u);
    check(damageAudio.size() == 1u && damageAudio.front().startMs == 333 &&
          damageAudio.front().clip->frameCount() > 60000u);
    const glm::vec3 right(1, 0, 0), up(0, 1, 0);
    const glm::mat4 identity(1.0f);
    const auto jaw = attack.sample(600, identity, right, up);
    const auto impact = damage.sample(500, identity, right, up);
    check(!jaw.empty() && !impact.empty());
    check(jaw.size() <= attack.effect().meshes.size());
    check(impact.size() > damage.effect().meshes.size());
    check(attack.sample(attack.effect().durationMs, identity, right, up).empty());
    check(damage.sample(-1, identity, right, up).empty());
    for (const auto& draw : attack.sample(433, identity, right, up)) {
        check(!draw.vertices.empty() && !draw.indices.empty());
        for (const auto index : draw.indices) check(index < draw.vertices.size());
        for (const auto& vertex : draw.vertices)
            check(std::isfinite(vertex.x) && std::isfinite(vertex.y) &&
                  std::isfinite(vertex.z) &&
                  std::abs(vertex.x) < 10.0f && std::abs(vertex.y) < 10.0f &&
                  std::abs(vertex.z) < 10.0f);
    }
    for (const auto& draw : impact) {
        check(!draw.vertices.empty() && !draw.indices.empty());
        for (const auto& vertex : draw.vertices)
            check(std::isfinite(vertex.x) && std::isfinite(vertex.y) &&
                  std::isfinite(vertex.z) && std::isfinite(vertex.a));
        for (const auto index : draw.indices) check(index < draw.vertices.size());
    }
    const auto moved = attack.sample(600,
        glm::translate(identity, glm::vec3(2, 0, 0)), right, up);
    check(moved.size() == jaw.size());
    check(std::abs(moved.front().vertices.front().x -
                   jaw.front().vertices.front().x - 2.0f) < 0.0001f);
}
