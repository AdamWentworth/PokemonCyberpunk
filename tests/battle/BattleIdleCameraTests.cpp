#include "BattleIdleCamera.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <source_location>
#include <stdexcept>

using cyberpunk::preview::makeBattleIdleShot;
using cyberpunk::preview::aimBattleIdlePose;
using cyberpunk::preview::sampleBattleIdleShot;
using cyberpunk::preview::battleCameraSeconds;
using cyberpunk::preview::battleIdleIntervalSeconds;
using cyberpunk::preview::BattleIdleCountdown;
using cyberpunk::preview::battleIdleRandom;
using cyberpunk::preview::battleIdleRandomIndex;

namespace {
void check(bool condition,
           const std::source_location& where = std::source_location::current()) {
    if (!condition) {
        std::fprintf(stderr, "Colosseum idle camera contract failed at line %u\n", where.line());
        throw std::runtime_error("Colosseum idle camera contract failed");
    }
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
    const auto hold = makeBattleIdleShot(opponent, -rightAngle, .55f, .9f, .77f,
                                         false, false, false, 118, 3, holdSeed);
    check(hold.durationTicks == 118 && near(hold.eyeStart, hold.eyeEnd));
    const auto holdStart = sampleBattleIdleShot(hold, 0, 2, aspect);
    const auto holdMiddle = sampleBattleIdleShot(hold, battleCameraSeconds(59), 2, aspect);
    check(near(holdStart.position, holdMiddle.position));
    check(!near(holdStart.lookTarget, holdMiddle.lookTarget));
    const glm::vec3 movedPart = holdMiddle.lookTarget + glm::vec3(.03f, 0.0f, 0.0f);
    const auto retargeted = aimBattleIdlePose(holdMiddle, movedPart);
    check(near(retargeted.position, holdMiddle.position) &&
          near(retargeted.lookTarget, movedPart));
    check(holdStart.verticalFovDegrees >= 15.0f && holdStart.verticalFovDegrees <= 85.0f);

    std::uint32_t trackSeed = 27u;
    const auto track = makeBattleIdleShot(ally, rightAngle, .55f, .9f, .77f,
                                          false, false, true, 180, 1, trackSeed);
    check(track.durationTicks == 180);
    check(track.eyeEnd.x > track.eyeStart.x + 1.0f);
    check(std::abs(track.eyeEnd.z - track.eyeStart.z) < .0001f);
    check(near(sampleBattleIdleShot(track, 0, 1, aspect).position, track.eyeStart));
    check(near(sampleBattleIdleShot(track, battleCameraSeconds(180), 1, aspect).position,
               track.eyeEnd));

    std::uint32_t dollySeed = 37u;
    const auto dolly = makeBattleIdleShot(opponent, -rightAngle, .55f, .9f, .77f,
                                          false, false, false, 118, 0, dollySeed);
    check(dolly.durationTicks >= 59 && dolly.durationTicks <= 118);
    check(!near(dolly.eyeStart, dolly.eyeEnd));
    check(dolly.fovPatternIndex == -1 && dolly.fovKeyCount == 0 &&
          dolly.fovDegrees == dolly.fovEndDegrees);
    const auto dollyMid = sampleBattleIdleShot(dolly,
        battleCameraSeconds(dolly.durationTicks) * .5, 2, aspect);
    check(glm::length(dollyMid.position - dolly.eyeStart) <
          glm::length(dolly.eyeEnd - dolly.eyeStart));

    std::uint32_t orbitSeed = 47u;
    const auto orbit = makeBattleIdleShot(ally, rightAngle, .55f, .9f, .77f,
                                          false, false, true, 180, 2, orbitSeed);
    check(orbit.durationTicks == 180 && orbit.yawStart < orbit.yawEnd);
    const auto orbitMid = sampleBattleIdleShot(orbit, battleCameraSeconds(90), 1, aspect);
    const glm::vec3 horizontal{orbitMid.position.x - ally.x, 0.0f,
                               orbitMid.position.z - ally.z};
    check(std::abs(glm::length(horizontal) - orbit.orbitDistance) < .0001f);

    std::uint32_t trainerSeed = 57u;
    const auto trainer = makeBattleIdleShot({-6.5f, 0.0f, 0.0f}, rightAngle,
                                            .9f, 1.5081402f, 1.8136784f,
                                            true, true, true, 60, 2, trainerSeed);
    check(trainer.durationTicks == 120);
    check(trainer.yawStart > 1.0f && trainer.yawEnd < 1.6f);
    check(trainer.fovKeyCount == 2 && trainer.fovPatternIndex >= 0 &&
          trainer.fovPatternIndex < 8);
    check(trainer.fovKeys[0].endTick <= 84 && trainer.fovKeys[1].endTick <= 120);
    check(std::abs(sampleBattleIdleShot(trainer, battleCameraSeconds(120), 4, aspect)
                       .verticalFovDegrees - trainer.fovEndDegrees) < .0001f);

    // Willie's active idle PKX entry has count 2 ([0, 60]); only Wes's
    // count-4 entry executes the two subsequent FOV keys.
    std::uint32_t willieSeed = 57u;
    const auto willie = makeBattleIdleShot({5.6875f, 0.0f, 0.0f}, -rightAngle,
        .9f, 1.7317545f, 2.0819790f, true, false, false, 60, 1,
        willieSeed);
    check(willie.durationTicks == 120 && willie.fovKeyCount == 0 &&
          willie.fovDegrees == willie.fovEndDegrees);
    const auto willieStart = sampleBattleIdleShot(willie, 0.0, 5, aspect);
    const auto willieMiddle = sampleBattleIdleShot(willie, 1.0, 5, aspect);
    const float willieEyeTravel = glm::distance(willieStart.position, willieMiddle.position);
    check(willieEyeTravel > .1f &&
          willieStart.verticalFovDegrees == willieMiddle.verticalFovDegrees);

    // A natural Willie mode-1 shot gives consecutive height/depth draws.
    // Recovering the preceding offset draw predicts the source lateral path
    // and its 41.403717-degree opening FOV independently.
    std::uint32_t tracedWillieSeed = 0x80B71303u;
    const auto tracedWillie = makeBattleIdleShot({5.6875f, 0.0f, 0.0f},
        -rightAngle, .9f, 1.7317545f, 2.0819790f, true, false, false,
        60, 1, tracedWillieSeed);
    check(near(tracedWillie.eyeStart,
               {4.6875f, .7407776f, 3.1280672f}, .0001f));
    check(near(tracedWillie.eyeEnd,
               {1.8433990f, .7407776f, 3.1280672f}, .0001f));
    check(std::abs(tracedWillie.fovDegrees - 41.403717f) < .005f);

    std::uint32_t trainerDollySeed = 58u;
    const auto trainerDolly = makeBattleIdleShot({-6.5f, 0.0f, 0.0f}, rightAngle,
        .9f, 1.5081402f, 1.8136784f, true, true, true, 60, 0, trainerDollySeed);
    check(trainerDolly.fovPatternIndex == -1 && trainerDolly.fovKeyCount == 0 &&
          trainerDolly.fovDegrees == trainerDolly.fovEndDegrees);

    // GC6E01 live Wes mode-2 shot. The RNG state was recovered from its
    // consecutive distance/height samples; its next draw selects FOV pattern
    // 7. These values come from the isolated F1 battle trace, not this helper.
    std::uint32_t tracedSeed = 0xE546E02Eu;
    const auto traced = makeBattleIdleShot({-5.6875f, 0.0f, 0.0f}, rightAngle,
        .9f, 1.5081402f, 1.8136784f, true, true, true, 60, 2, tracedSeed);
    check(traced.fovPatternIndex == 7 && traced.fovKeys[0].startTick == 44 &&
          traced.fovKeys[0].endTick == 84);
    // The live camera eye also includes the animated target-part offset;
    // comparing its radial shot origin is therefore a centimetre-scale check.
    check(near(traced.eyeStart, {-0.9935692f, .6141897f, 1.9131727f}, .02f));
    check(std::abs(traced.fovDegrees - 20.438452f) < .0002f);
    check(std::abs(traced.fovEndDegrees - 49.732609f) < .001f);

    // A natural Espeon mode-1 interlude in the same F1 state gives an
    // independent check of the lateral track's starting-eye-relative end.
    std::uint32_t tracedTrackSeed = 0x93175E30u;
    const auto tracedTrack = makeBattleIdleShot({-3.5f, 0.0f, 2.625f},
        rightAngle, .55f, .8707726f, .9820458f, false, false, true, 180, 1,
        tracedTrackSeed);
    check(tracedTrack.fovPatternIndex == 0);
    check(near(tracedTrack.eyeStart,
               {-2.5f, .266951f, 7.1701202f}, .0001f));
    check(near(tracedTrack.eyeEnd,
               {.5877228f, .266951f, 7.1701202f}, .0001f));
    check(std::abs(tracedTrack.fovDegrees - 41.919033f) < .01f);

    // The natural opponent-side mode-3 hold also recovers a unique LCG state
    // from distance and height, then predicts its yaw and FOV.
    std::uint32_t tracedHoldSeed = 0x3425C7E3u;
    const auto tracedHold = makeBattleIdleShot({3.5f, 0.0f, 2.625f},
        -rightAngle, .55f, .9f, .3473792f, false, false, false, 118, 3,
        tracedHoldSeed);
    check(tracedHold.fovPatternIndex == 1);
    check(near(tracedHold.eyeStart,
               {.0039665f, .8755508f, 5.4489998f}, .0001f));
    check(std::abs(tracedHold.fovDegrees - 16.81991f) < .005f);

    // Two reverse-side Espeon holds from the user's Willie state. Their
    // distance/height pairs recover the LCG state independently; the next
    // draw predicts both retail yaw angles to six decimal places.
    std::uint32_t willieEspeonSeedA = 0x04A88AF8u;
    const auto willieEspeonA = makeBattleIdleShot({-3.5f, 0.0f, 2.625f},
        rightAngle, .55f, .8707726f, .9820458f, false, false, true, 180, 3,
        willieEspeonSeedA);
    check(near(willieEspeonA.eyeStart,
               {-1.4490406f, .6726222f, 4.9722977f}, .0001f));
    check(std::abs(willieEspeonA.fovDegrees - 22.748806f) < .01f);
    std::uint32_t willieEspeonSeedB = 0x0A591CF0u;
    const auto willieEspeonB = makeBattleIdleShot({-3.5f, 0.0f, 2.625f},
        rightAngle, .55f, .8707726f, .9820458f, false, false, true, 180, 3,
        willieEspeonSeedB);
    check(near(willieEspeonB.eyeStart,
               {.1227554f, .7642542f, 5.9087589f}, .0001f));
    check(std::abs(willieEspeonB.fovDegrees - 28.502392f) < .01f);

    // Umbreon's Willie-battle reverse orbit supplies an independent mode-2
    // check. Consecutive distance/height draws recover the pre-shot LCG state;
    // the following two draws predict the observed .70496..74246-radian arc.
    std::uint32_t willieUmbreonOrbitSeed = 0xA0EFCE8Au;
    const auto willieUmbreonOrbit = makeBattleIdleShot({-3.5f, 0.0f, -2.625f},
        rightAngle, .55f, .9948917f, 1.0943809f, false, false, true, 118, 2,
        willieUmbreonOrbitSeed);
    check(near(willieUmbreonOrbit.eyeStart,
               {-1.7166871f, .8411493f, -.5192893f}, .0002f));
    check(near(willieUmbreonOrbit.eyeEnd,
               {-1.6243916f, .8411493f, -.6010644f}, .0002f));
    check(std::abs(willieUmbreonOrbit.fovDegrees - 24.695202f) < .005f);

    // The natural opponent-side dolly recovers a third LCG state. Its model
    // height ceiling is inferred from the trace's height sample, so this
    // guards draw order and the start/end trajectory rather than bounds.
    std::uint32_t tracedDollySeed = 0x334AE0BBu;
    const auto tracedDolly = makeBattleIdleShot({3.5f, 0.0f, -2.625f},
        -rightAngle, .55f, .6553474f, .7230972f, false, false, false, 240, 0,
        tracedDollySeed);
    check(tracedDolly.durationTicks == 240 && tracedDolly.fovPatternIndex == -1);
    check(near(tracedDolly.eyeStart,
               {1.5042776f, .6230237f, -.6113066f}, .0001f));
    check(near(tracedDolly.eyeEnd,
               {-.0857769f, .6230237f, .993066f}, .0001f));

    std::uint32_t retailSeed = 1u;
    check(battleIdleRandom(retailSeed) == 41.0f / 65536.0f);
    retailSeed = 1u;
    check(battleIdleRandomIndex(retailSeed, 6) == 3);

    // The fixed game-local stream makes the long move-selection replay cover
    // track, orbit, dolly, and hold without altering the retail draw order.
    std::uint32_t replaySeed = 64u;
    int previousSubject = -1;
    int previousMotion = -1;
    constexpr std::array<int, 6> order{4, 0, 1, 5, 2, 3};
    constexpr std::array<int, 4> motionOrder{3, 0, 1, 2};
    constexpr std::array<int, 5> expectedSubjects{0, 2, 1, 4, 5};
    constexpr std::array<int, 5> expectedMotions{1, 2, 0, 3, 1};
    constexpr std::array<int, 5> expectedPatterns{2, 3, -1, 0, 2};
    constexpr std::array<int, 6> durations{118, 180, 98, 118, 60, 60};
    constexpr std::array<float, 6> heights{.9948917f, .8707726f, .9f, .9f,
                                            1.5081402f, 1.7317545f};
    constexpr std::array<float, 6> spans{1.0943809f, .9820458f, .6139539f,
                                          .5751364f, 1.8136784f, 2.0819790f};
    for (int shotIndex = 0; shotIndex < 5; ++shotIndex) {
        while (battleIdleRandom(replaySeed) > .5f) {}
        int subject;
        do {
            subject = order[battleIdleRandomIndex(replaySeed, 6)];
        } while (subject == previousSubject);
        previousSubject = subject;
        int motion;
        do {
            motion = motionOrder[std::min(3, static_cast<int>(
                battleIdleRandom(replaySeed) * 4.0f))];
        } while (motion == previousMotion);
        previousMotion = motion;
        const bool trainer = subject >= 4;
        const bool reverse = subject == 0 || subject == 1 || subject == 4;
        const auto shot = makeBattleIdleShot({}, reverse ? rightAngle : -rightAngle,
            trainer ? .9f : .55f, heights[subject], spans[subject], trainer,
            subject == 4, reverse, durations[subject], motion, replaySeed);
        check(subject == expectedSubjects[shotIndex] &&
              motion == expectedMotions[shotIndex] &&
              shot.fovPatternIndex == expectedPatterns[shotIndex]);
        if (subject == 5) check(shot.fovKeyCount == 0);
    }

    // The same source 200-unit interval is 3 1/3 seconds at any render/update
    // cadence. Sampling the shot at the same time must also produce the same
    // pose; no caller's frame count enters either calculation.
    check(std::abs(battleIdleIntervalSeconds - 10.0 / 3.0) < 1e-12);
    const auto atOneSecond = sampleBattleIdleShot(orbit, 1.0, 1, aspect);
    for (int rate : {15, 30, 60, 120}) {
        BattleIdleCountdown timer;
        for (int frame = 0; frame < rate * 3; ++frame) {
            timer.advance(1.0 / rate);
            check(!timer.consumeInterval());
        }
        const int remaining = rate / 3;
        for (int frame = 1; frame < remaining; ++frame) {
            timer.advance(1.0 / rate);
            check(!timer.consumeInterval());
        }
        timer.advance(1.0 / rate);
        check(timer.consumeInterval() && !timer.consumeInterval());
        check(std::abs(timer.elapsedSeconds) < 1e-9);
        double seconds = 0.0;
        for (int frame = 0; frame < rate; ++frame) seconds += 1.0 / rate;
        const auto atCadence = sampleBattleIdleShot(orbit, seconds, 1, aspect);
        check(near(atCadence.position, atOneSecond.position));
        check(std::abs(atCadence.verticalFovDegrees -
                       atOneSecond.verticalFovDegrees) < .0001f);
    }
    BattleIdleCountdown irregular;
    for (double step : {.01, .73, .5, 2.2}) irregular.advance(step);
    irregular.advance(-1.0);
    check(irregular.consumeInterval() && !irregular.consumeInterval());
    check(std::abs(irregular.elapsedSeconds - (3.44 - battleIdleIntervalSeconds)) < 1e-9);
    irregular.advance(2 * battleIdleIntervalSeconds);
    check(irregular.consumeInterval() && irregular.consumeInterval() &&
          !irregular.consumeInterval());
    return 0;
}
