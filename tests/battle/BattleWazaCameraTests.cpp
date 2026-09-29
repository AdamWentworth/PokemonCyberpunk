#include "BattleWazaCamera.h"

#include <glm/glm.hpp>

#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>

using cyberpunk::preview::BattleWazaCameraSequence;
using cyberpunk::preview::makeBattleWazaCameraShot;
using cyberpunk::preview::battleWazaCameraVariant;
using cyberpunk::preview::sampleBattleWazaCameraShot;

namespace {
void check(bool condition, const char* label) {
    if (!condition) {
        std::fprintf(stderr, "Waza camera source check failed: %s\n", label);
        throw std::runtime_error(label);
    }
}
}

int main() {
    struct SourceShot {
        const char* name;
        BattleWazaCameraSequence sequence;
        glm::vec3 root;
        float yaw;
        float heightMax;
        float span;
        bool reverse;
        glm::vec3 firstEye;
        float firstFov;
    };
    constexpr float rightAngle = 1.57079637f;
    const std::array<SourceShot, 4> source{{
        {"Bite attack", {0x00201048u, 0xdf8cb3e8u, 2, 6, 100, 0},
         {-3.5f, 0, -2.625f}, rightAngle, .9948917f, 1.0943809f, true,
         {1.06602f, .75358f, -.28568f}, 45.2581f},
        {"Bite damage", {0x00200848u, 0x024f1b41u, 3, 5, 377, 0},
         {3.5f, 0, 2.625f}, -rightAngle, .9f, .6139539f, false,
         {.69066f, .62225f, 4.65077f}, 24.4531f},
        {"Confusion attack", {0x00200848u, 0x0b97690du, 3, 5, 144, 0},
         {-3.5f, 0, 2.625f}, rightAngle, .8707726f, .9820458f, true,
         {-.26916f, .60735f, 3.90419f}, 36.6507f},
        {"Confusion damage", {0x00000048u, 0x344942b3u, 2, 1, 190, 45},
         {3.5f, 0, 2.625f}, -rightAngle, .9f, .6139539f, false,
         {-.01705f, .76292f, 4.62367f}, 31.5044f},
    }};
    for (const auto& fixture : source) {
        const auto shot = makeBattleWazaCameraShot(
            fixture.sequence, fixture.root, fixture.yaw,
            fixture.heightMax, fixture.span, fixture.reverse);
        const auto pose = sampleBattleWazaCameraShot(
            shot, 1, fixture.root + glm::vec3(0, .4f, 0), 16.0f / 9.0f);
        check(glm::distance(pose.position, fixture.firstEye) < .02f,
              fixture.name);
        check(std::abs(shot.fovStart - fixture.firstFov) < .01f,
              fixture.name);
    }
    const auto confusionDamage = makeBattleWazaCameraShot(
        source[3].sequence, source[3].root, source[3].yaw,
        source[3].heightMax, source[3].span, source[3].reverse);
    const auto damageEnd = sampleBattleWazaCameraShot(
        confusionDamage, 190, {3.5f, .4f, 2.625f}, 16.0f / 9.0f);
    check(glm::distance(damageEnd.position,
                        glm::vec3{.30515f, .76292f, 5.10638f}) < .02f,
          "Confusion damage orbit end");
    check(std::abs(damageEnd.verticalFovDegrees - 23.405f) < .02f,
          "Confusion damage FOV transition");
    const auto nextTurn = battleWazaCameraVariant(source[0].sequence, 2);
    check(nextTurn.randomState != source[0].sequence.randomState &&
          (nextTurn.motion == 2 || nextTurn.motion == 3) &&
          nextTurn.fovPattern == -1, "Later turns select a source-allowed variant");
}
