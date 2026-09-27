#include "BattleIdleCamera.h"

#include <glm/glm.hpp>

#include <cmath>
#include <stdexcept>

using cyberpunk::preview::makeBattleIdleShot;
using cyberpunk::preview::aimBattleIdlePose;
using cyberpunk::preview::sampleBattleIdleShot;

namespace {
void check(bool condition) {
    if (!condition) throw std::runtime_error("Colosseum idle camera contract failed");
}
bool near(glm::vec3 left, glm::vec3 right, float tolerance = .0001f) {
    return glm::length(left - right) < tolerance;
}
} // namespace

int main() {
    const glm::vec3 opponent{4.0f, 0.0f, 3.0f};
    const glm::vec3 ally{-4.0f, 0.0f, -3.0f};
    constexpr float rightAngle = 1.57079637f;
    constexpr float aspect = 16.0f / 9.0f;

    std::uint32_t holdSeed = 17u;
    const auto hold = makeBattleIdleShot(opponent, -rightAngle, .55f, .77f,
                                         false, false, false, 118, 3, holdSeed);
    check(hold.durationTicks == 118 && near(hold.eyeStart, hold.eyeEnd));
    const auto holdStart = sampleBattleIdleShot(hold, 0, 2, aspect);
    const auto holdMiddle = sampleBattleIdleShot(hold, 59, 2, aspect);
    check(near(holdStart.position, holdMiddle.position));
    check(!near(holdStart.lookTarget, holdMiddle.lookTarget));
    const glm::vec3 movedPart = holdMiddle.lookTarget + glm::vec3(.03f, 0.0f, 0.0f);
    const auto retargeted = aimBattleIdlePose(holdMiddle, movedPart);
    check(near(retargeted.position, holdMiddle.position) &&
          near(retargeted.lookTarget, movedPart));
    check(holdStart.verticalFovDegrees >= 15.0f && holdStart.verticalFovDegrees <= 85.0f);

    std::uint32_t trackSeed = 27u;
    const auto track = makeBattleIdleShot(ally, rightAngle, .55f, .77f,
                                          false, false, true, 180, 1, trackSeed);
    check(track.durationTicks == 180);
    check(track.eyeEnd.x > track.eyeStart.x + 1.0f);
    check(std::abs(track.eyeEnd.z - track.eyeStart.z) < .0001f);
    check(near(sampleBattleIdleShot(track, 0, 1, aspect).position, track.eyeStart));
    check(near(sampleBattleIdleShot(track, 180, 1, aspect).position, track.eyeEnd));

    std::uint32_t dollySeed = 37u;
    const auto dolly = makeBattleIdleShot(opponent, -rightAngle, .55f, .77f,
                                          false, false, false, 118, 0, dollySeed);
    check(dolly.durationTicks >= 59 && dolly.durationTicks <= 118);
    check(!near(dolly.eyeStart, dolly.eyeEnd));
    const auto dollyMid = sampleBattleIdleShot(dolly, dolly.durationTicks / 2, 2, aspect);
    check(glm::length(dollyMid.position - dolly.eyeStart) <
          glm::length(dolly.eyeEnd - dolly.eyeStart));

    std::uint32_t orbitSeed = 47u;
    const auto orbit = makeBattleIdleShot(ally, rightAngle, .55f, .77f,
                                          false, false, true, 180, 2, orbitSeed);
    check(orbit.durationTicks == 180 && orbit.yawStart < orbit.yawEnd);
    const auto orbitMid = sampleBattleIdleShot(orbit, 90, 1, aspect);
    const glm::vec3 horizontal{orbitMid.position.x - ally.x, 0.0f,
                               orbitMid.position.z - ally.z};
    check(std::abs(glm::length(horizontal) - orbit.orbitDistance) < .0001f);

    std::uint32_t trainerSeed = 57u;
    const auto trainer = makeBattleIdleShot({-6.5f, 0.0f, 0.0f}, rightAngle,
                                            .9f, 1.8136784f,
                                            true, true, true, 60, 2, trainerSeed);
    check(trainer.durationTicks == 120);
    check(trainer.yawStart > 1.0f && trainer.yawEnd < 1.6f);
    check(trainer.fovRampStartTick == 42 && trainer.fovRampEndTick == 82);
    check(sampleBattleIdleShot(trainer, 42, 4, aspect).verticalFovDegrees == trainer.fovDegrees);
    check(sampleBattleIdleShot(trainer, 82, 4, aspect).verticalFovDegrees == trainer.fovEndDegrees);
    return 0;
}
