#include "engine/vfx/portable/PortableEffect.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}
glm::vec3 point(const IRenderBackend::WorldMeshVertex& v) { return {v.x, v.y, v.z}; }
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        const std::filesystem::path root(argv[1]);
        const glm::mat4 identity(1);
        struct Case { const char* path; int time; int mode; };
        for (const auto& item : {
            Case{"tackle/damage.vfx.json", 500, 250},
            Case{"growl/attack.vfx.json", 500, 250},
            Case{"tail-whip/attack.vfx.json", 700, 255},
            Case{"swift/attack.vfx.json", 1000, 252},
            Case{"swift/damage.vfx.json", 500, 252},
            Case{"moonlight/special.vfx.json", 1917, 253},
            Case{"morning-sun/special.vfx.json", 1817, 250},
            Case{"reflect/special.vfx.json", 1500, 250},
            Case{"helping-hand/attack.vfx.json", 500, 250},
            Case{"helping-hand/special.vfx.json", 500, 250},
            Case{"quick-attack/damage.vfx.json", 300, 252}}) {
            const vfx::portable::PortableEffect effect(root / item.path);
            const auto draws = effect.sample(item.time, identity, {1,0,0}, {0,1,0});
            check(!draws.empty(), "Starter package has no visible geometry");
            check(effect.sample(-1, identity, {1,0,0}, {0,1,0}).empty() &&
                  effect.sample(effect.effect().durationMs, identity, {1,0,0}, {0,1,0}).empty(),
                  "Effect escaped its absolute-time interval");
            const auto moved = effect.sample(item.time,
                glm::translate(identity, {3,2,-1}), {1,0,0}, {0,1,0});
            check(moved.size() == draws.size(), "Placement changed packet population");
            bool material = false;
            for (std::size_t i = 0; i < draws.size(); ++i) {
                const auto& draw = draws[i];
                material |= draw.materialMode == item.mode;
                check(!draw.vertices.empty() && !draw.indices.empty(), "Empty submission");
                for (auto index : draw.indices) check(index < draw.vertices.size(), "Invalid geometry index");
                for (std::size_t n = 0; n < draw.vertices.size(); ++n) {
                    const auto& v = draw.vertices[n];
                    check(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) &&
                          std::isfinite(v.a), "Nonfinite effect vertex");
                    check(glm::length(point(moved[i].vertices[n]) - point(v) - glm::vec3(3,2,-1)) < 1e-4f,
                          "An effect primitive lost its recipient placement");
                }
            }
            check(material, "Required effect material disappeared");
            std::cout << item.path << " " << draws.size() << " draws PASS\n";
        }
        const vfx::portable::PortableEffect moon(root / "moonlight/special.vfx.json");
        const auto moonDraws = moon.sample(1917, identity, {1,0,0}, {0,1,0});
        check(moonDraws.size() == 772, "Moonlight lost the audited particle population");
        for (const auto& draw : moonDraws) {
            check(draw.materialMode == 252 || draw.materialMode == 253,
                  "Moonlight lost byte interpolation");
            check(draw.texture.string().find(":intensity") == std::string::npos,
                  "Dynamic endpoint colors must not allocate new textures");
        }
        const vfx::portable::PortableEffect sun(root / "morning-sun/special.vfx.json");
        const auto front = sun.sample(1000, identity, {1,0,0}, {0,1,0});
        const auto side = sun.sample(1000, identity, {0,0,-1}, {0,1,0});
        check(front.size() == side.size() && !front.empty(), "Sun facing changes draw population");
        const auto sample = sun.effect().sampleMesh(sun.effect().meshes.front(), 1000);
        check(!sample.vertices.empty(), "Sun mesh sample missing");
        const auto pivot = sample.facingPivot;
        const glm::vec3 origin(pivot[0], pivot[1], pivot[2]);
        for (std::size_t i = 0; i < front.front().vertices.size(); ++i) {
            const auto q = point(front.front().vertices[i]) - origin;
            check(glm::length(point(side.front().vertices[i]) - origin - glm::vec3(q.z,q.y,-q.x)) < 1e-4f,
                  "Sun rays must rotate around their shared explicit pivot");
        }
        const vfx::portable::PortableEffect quick(root / "quick-attack/damage.vfx.json");
        bool lines = false;
        for (const auto& draw : quick.sample(300, identity, {1,0,0}, {0,1,0})) {
            check(draw.depthTest, "Quick Attack must respect nearer scene geometry");
            if (draw.texture.empty()) {
                lines = true;
                check(draw.vertices.size() == 8 && draw.blend == vfxlibrary::Blend::Additive,
                      "Gradient lines lost their smoothing or additive blend");
                check(draw.vertices.front().a == 0 && draw.vertices.back().a == 0,
                      "Gradient line fringe must be transparent");
            }
        }
        check(lines, "Quick Attack has no gradient-line operation");
        std::cout << "Starter portable contracts PASS\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
