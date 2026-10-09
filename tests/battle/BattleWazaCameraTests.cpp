#include "game/battle/presentation/BattleWazaCamera.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>

using cyberpunk::battle::presentation::BattleWazaCameraSequence;
using cyberpunk::battle::presentation::BattleWazaCameraRandom;
using cyberpunk::battle::presentation::BattleWazaTargetFollow;
using cyberpunk::battle::presentation::BattleWazaNativeCameraInput;
using cyberpunk::battle::presentation::BattleWazaNativeCameraParams;
using cyberpunk::battle::presentation::BattleWazaNativeCameraShot;
using cyberpunk::battle::presentation::BattleWazaNativeFovKey;
using cyberpunk::battle::presentation::makeBattleWazaNativeCameraShotForMotion;
using cyberpunk::battle::presentation::makeBattleWazaNativeCameraShot;
using cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot;
using cyberpunk::battle::presentation::makeBattleWazaCameraShot;
using cyberpunk::battle::presentation::battleWazaCameraVariant;
using cyberpunk::battle::presentation::sampleBattleWazaCameraShot;

namespace {
void check(bool condition, const char* label) {
    if (!condition) {
        std::fprintf(stderr, "Waza camera source check failed: %s\n", label);
        throw std::runtime_error(label);
    }
}

void checkNear(glm::vec3 actual, glm::vec3 expected, float tolerance,
               const char* label) {
    check(glm::all(glm::lessThanEqual(glm::abs(actual - expected),
                                     glm::vec3(tolerance))), label);
}

void checkBits(float actual, float expected, const char* label) {
    if (std::bit_cast<std::uint32_t>(actual) !=
        std::bit_cast<std::uint32_t>(expected)) {
        std::fprintf(stderr, "%s: actual=%08x expected=%08x\n", label,
            std::bit_cast<std::uint32_t>(actual),
            std::bit_cast<std::uint32_t>(expected));
        check(false, label);
    }
}

template<class Action>
void checkInvalid(Action action, const char* label) {
    try {
        action();
    } catch (const std::invalid_argument&) {
        return;
    }
    check(false, label);
}

void checkRandom() {
    cyberpunk::battle::presentation::BattleWazaCameraRandom random;
    check(random.state == 64 && random.previousMotion == -1 &&
          random.drawCount == 0, "Selector default state");
    random.reset(0xffffffffu);
    check(random.nextFloat() == 35.0f / 65536.0f &&
          random.state == 0x00235ac6u && random.drawCount == 1,
          "LCG wraps at 32 bits and returns high 16 bits");
    check(random.nextFloat() == 29739.0f / 65536.0f &&
          random.state == 0x742b2671u && random.drawCount == 2,
          "LCG second draw");

    random.reset(1);
    random.previousMotion = 3;
    check(random.selectMotion(0) == 0 && random.drawCount == 1 &&
          random.state == 2745024u, "Idle repeat falls through using the same draw");

    random.reset(0x12345678u);
    check(random.nextIndex(7) == 4 && random.state == 0x5b3f58b2u &&
          random.drawCount == 2, "Integer helper uses two ordered draws");
    random.reset(0xffffffffu);
    check(random.nextIndex(65537) == 35833 && random.drawCount == 2,
          "Integer helper retains both high words");
    checkInvalid([&] { random.nextIndex(0); }, "Invalid integer bound");
    check(random.drawCount == 2, "Invalid bound consumes no draws");

    random.reset(0x12345678u);
    random.previousMotion = 2;
    check(random.selectMotion(0x49u, 0x13Au) == 4 &&
          random.selectMotion(0x49u) == 5 && random.previousMotion == 2 &&
          random.state == 0x12345678u && random.drawCount == 0,
          "Forced modes preserve history and RNG, model takes priority");
    check(random.selectMotion(0x08u) == 3 &&
          random.selectMotion(0x08u) == 3 && random.previousMotion == 3 &&
          random.drawCount == 0, "Singleton updates history without RNG");

    random.reset(0xffffffffu);
    constexpr std::array<int, 5> defaultMotions{3, 0, 1, 3, 0};
    constexpr std::array<std::uint32_t, 5> defaultStates{
        0x00235ac6u, 0x742b2671u, 0x8d2e2f70u, 0x2b85d073u, 0x7a4cb96au};
    for (std::size_t index = 0; index < defaultMotions.size(); ++index) {
        check(random.selectMotion(0) == defaultMotions[index] &&
              random.state == defaultStates[index] &&
              random.drawCount == index + 1,
              "Empty mask enables all four ordered modes");
    }

    random.reset(0x12345678u);
    constexpr std::array<int, 8> alternating{2, 3, 2, 3, 2, 3, 2, 3};
    constexpr std::array<std::uint64_t, 8> alternatingDraws{1, 2, 3, 5, 6, 7, 8, 9};
    for (std::size_t index = 0; index < alternating.size(); ++index)
        check(random.selectMotion(0x48u) == alternating[index] &&
              random.drawCount == alternatingDraws[index],
              "Hold/orbit alternation and repeated final-bin redraw");
    check(random.state == 0x7d491603u, "Alternation final RNG state");

    // Seeds and expected states were frozen from inspect_move_camera.py. Each
    // seed's first draw lands exactly on a float32 cumulative boundary.
    struct Boundary { std::uint32_t seed, after; int motion; };
    constexpr std::array<Boundary, 4> boundaries{{
        {0xa170f641u, 0x00000000u, 0},
        {0xe170f641u, 0x40000000u, 0},
        {0x2170f641u, 0x80000000u, 1},
        {0x6170f641u, 0xc0000000u, 2},
    }};
    for (const auto& boundary : boundaries) {
        random.reset(boundary.seed);
        random.previousMotion = 3;
        check(random.selectMotion(0x78u) == boundary.motion &&
              random.state == boundary.after && random.drawCount == 1,
              "Strict float32 thresholds and nonuniform fallthrough");
    }
    random.reset(0x2170f641u);
    check(random.selectMotion(0x48u) == 2 && random.drawCount == 1,
          "Two-choice threshold equality belongs to upper bin");
    random.reset(0x12345678u);
    random.previousMotion = 2;
    check(random.selectMotion(0x48u) == 3 &&
          random.state == 0x5b3f58b2u && random.drawCount == 2,
          "Repeated final bin redraws; accepted draw updates history");
}

void checkTargetFollow() {
    cyberpunk::battle::presentation::BattleWazaTargetFollow follow;
    follow.reset({2.0f, -1.0f, 4.0f});
    follow.retarget({6.0f, 3.0f, -2.0f});
    check(follow.elapsedSeconds == 0.0 && follow.durationSeconds == 0.2,
          "Retail follow duration and reset time");
    checkNear(follow.sample(0.05), {3.0f, 0.0f, 2.5f}, 1e-6f,
              "Subframe follow sampling");
    checkNear(follow.current, {2.0f, -1.0f, 4.0f}, 0.0f,
              "Sampling does not advance tween");
    follow.advance(0.075);
    checkNear(follow.current, {3.5f, 0.5f, 1.75f}, 1e-6f,
              "Follow advances linearly");
    follow.retarget({-2.0f, 4.0f, 7.0f});
    checkNear(follow.start, {3.5f, 0.5f, 1.75f}, 1e-6f,
              "Retarget begins at actual interpolated current");
    check(follow.elapsedSeconds == 0.0, "Retarget resets elapsed time");
    follow.advance(0.1);
    checkNear(follow.current, {0.75f, 2.25f, 4.375f}, 1e-6f,
              "Retarget midpoint");
    follow.advance(1000.0);
    checkNear(follow.current, follow.end, 0.0f, "Follow clamps to end");
    check(follow.elapsedSeconds == follow.durationSeconds,
          "Follow clock clamps to duration");
    follow.retarget({1.0f, 2.0f, 3.0f}, 0.0);
    checkNear(follow.current, {1.0f, 2.0f, 3.0f}, 0.0f,
              "Zero-duration retarget is immediate");
    checkInvalid([&] { follow.retarget(glm::vec3{0.0f}, -0.1); },
                 "Negative duration rejected");
    checkInvalid([&] { follow.advance(std::numeric_limits<double>::infinity()); },
                 "Infinite advance rejected");
    checkInvalid([&] { follow.sample(-0.01); },
                 "Negative sample time rejected");
    checkInvalid([&] { follow.retarget({0, std::numeric_limits<float>::infinity(), 0}); },
                 "Nonfinite retarget rejected");
    checkInvalid([&] { follow.reset({std::numeric_limits<float>::quiet_NaN(), 0, 0}); },
                 "Nonfinite offset rejected");

    constexpr std::array<double, 6> times{0.05, 0.11, 0.13, 0.32, 0.37, 0.8};
    constexpr std::array<glm::vec3, 3> targets{{
        {1.0f, 2.0f, -3.0f}, {-2.0f, 0.0f, 4.0f}, {3.0f, 1.0f, -1.0f}}};
    cyberpunk::battle::presentation::BattleWazaTargetFollow reference;
    reference.reset(glm::vec3{0.0f});
    reference.retarget(targets[0]);
    std::array<glm::vec3, times.size()> expected{};
    double previous = 0.0;
    for (std::size_t index = 0; index < times.size(); ++index) {
        reference.advance(times[index] - previous);
        expected[index] = reference.current;
        if (times[index] == 0.11) reference.retarget(targets[1]);
        if (times[index] == 0.37) reference.retarget(targets[2]);
        previous = times[index];
    }
    constexpr std::array<double, 7> rates{15, 30, 60, 120, 144, 240, 0};
    constexpr std::array<double, 5> unevenSteps{0.003, 0.019, 0.011, 0.047, 0.005};
    for (double rate : rates) {
        cyberpunk::battle::presentation::BattleWazaTargetFollow partitioned;
        partitioned.reset(glm::vec3{0.0f});
        partitioned.retarget(targets[0]);
        double time = 0.0;
        std::size_t stepIndex = 0;
        for (std::size_t index = 0; index < times.size(); ++index) {
            while (time < times[index]) {
                const double step = std::min(rate == 0 ?
                    unevenSteps[stepIndex++ % unevenSteps.size()] :
                    1.0 / rate, times[index] - time);
                partitioned.advance(step);
                time = std::min(times[index], time + step);
            }
            checkNear(partitioned.current, expected[index], 2e-6f,
                      "Equal follow pose across time partitions");
            if (times[index] == 0.11) partitioned.retarget(targets[1]);
            if (times[index] == 0.37) partitioned.retarget(targets[2]);
        }
    }
    // The stored retail traces match start+(end-start)*time/duration to
    // roughly 1e-6 source units; check that precision with a source-scale offset.
    follow.reset({-0.411243f, 1.118807f, 0.553126f});
    follow.retarget({0.337819f, 0.798251f, -1.003741f});
    checkNear(follow.sample(0.073),
              {-0.13783537f, 1.00180406f, -0.015130455f}, 1e-6f,
              "Target offset interpolation precision");
}

void checkNativeFixtures() {
    // Native fields and pre-eye seeds recovered from two independent battle
    // traces; these seeds begin after the selector, before position setup.
    struct Fixture {
        const char* name;
        cyberpunk::battle::presentation::BattleWazaNativeCameraInput input;
        int motion;
        std::uint32_t seed, finalState;
        std::uint64_t draws;
        float radius, height, yawStart, yawEnd, fovDistance;
        float fovInitial, fovEnd;
        int pattern, firstEndFrame, secondStartFrame, secondEndFrame;
    };
    cyberpunk::battle::presentation::BattleWazaNativeCameraInput umbreon;
    umbreon.sequenceFlags = 0x201048u;
    umbreon.ownerSignedByte76 = -1;
    umbreon.classifier = -1;
    umbreon.cameraTemplate = {2, 4, {0, 72, 100}, 100};
    umbreon.sourceParams = cyberpunk::battle::presentation::BattleWazaNativeCameraParams{
        9.141630172729492f, 10.943809509277344f,
        .3141592741012573f, .6283185482025146f, 1.5707963705062866f,
        6.0f, 9.948917388916016f, 43.75f, 52.5f};
    cyberpunk::battle::presentation::BattleWazaNativeCameraInput zigzagoon = umbreon;
    zigzagoon.sequenceFlags = 0x200848u;
    zigzagoon.ownerSignedByte76 = 1;
    zigzagoon.cameraTemplate = {8, 3, {0, 190, 358}, 190};
    zigzagoon.sourceParams = cyberpunk::battle::presentation::BattleWazaNativeCameraParams{
        7.701956748962402f, 6.13922643661499f,
        .3141592741012573f, .6283185482025146f, -1.5707963705062866f,
        6.0f, 9.0f, 30.625f, 43.75f};
    cyberpunk::battle::presentation::BattleWazaNativeCameraInput espeon = umbreon;
    espeon.sequenceFlags = 0x200848u;
    espeon.cameraTemplate = {1, 4, {0, 130, 210}, 210};
    espeon.sourceParams = cyberpunk::battle::presentation::BattleWazaNativeCameraParams{
        8.835877418518066f, 9.82045841217041f,
        .3141592741012573f, .6283185482025146f, 1.5707963705062866f,
        6.0f, 8.707725524902344f, 30.625f, 43.75f};
    cyberpunk::battle::presentation::BattleWazaNativeCameraInput confusionZigzagoon = zigzagoon;
    confusionZigzagoon.sequenceFlags = 0x48u;
    confusionZigzagoon.sourceParams->maxYaw = 1.0995573997497559f;
    confusionZigzagoon.sourceParams->minDistance = 20.0f;
    confusionZigzagoon.sourceParams->maxDistance = 52.5f;
    const std::array<Fixture, 6> fixtures{{
        {"Bite attack", umbreon, 2, 0xdf8cb3e8u, 0xef006506u, 6,
         51.303977966308594f, 7.535797119140625f,
         1.095516324043274f, 1.1862561702728271f,
         51.85447311401367f, 45.25811767578125f, 45.25811767578125f,
         6, 72, 72, 100},
        {"Bite damage", zigzagoon, 3, 0x024f1b41u, 0x360c01c4u, 5,
         34.63543701171875f, 6.2225189208984375f,
         -.9460586905479431f, -.9460586905479431f,
         35.18996047973633f, 24.45313835144043f, 24.45313835144043f,
         10, 190, 190, 358},
        {"Confusion attack", espeon, 3, 0x0b97690du, 0x905c1920u, 5,
         34.748592376708984f, 6.073502063751221f,
         1.1938014030456543f, 1.1938014030456543f,
         35.27537536621094f, 36.65070343017578f, 36.65070343017578f,
         5, 130, 130, 210},
        {"Confusion damage", confusionZigzagoon, 2,
         0x344942b3u, 0x72140c5bu, 8,
         40.452842712402344f, 7.6292266845703125f,
         -1.0555537939071655f, -.9104368090629578f,
         41.165977478027344f, 31.504413604736328f,
         23.405040740966797f, 5, 45, 190, 358},
        {"Confusion variant attack", espeon, 3,
         0x277db279u, 0x506ed79cu, 5,
         30.855712890625f, 6.3615617752075195f,
         1.1597998142242432f, 1.1597998142242432f,
         31.504674911499023f, 37.50062561035156f,
         37.50062561035156f, 5, 130, 130, 210},
        {"Confusion variant damage", confusionZigzagoon, 2,
         0x8b079ec5u, 0x8274f5adu, 8,
         28.320884704589844f, 7.3223876953125f,
         -.7800244688987732f, -.7664583325386047f,
         29.252178192138672f, 29.09127426147461f,
         18.112525939941406f, 6, 190, 190, 358},
    }};
    for (const auto& fixture : fixtures) {
        cyberpunk::battle::presentation::BattleWazaCameraRandom random;
        random.reset(fixture.seed);
        const auto shot = cyberpunk::battle::presentation::makeBattleWazaNativeCameraShotForMotion(
            fixture.input, fixture.motion, random);
        check(random.state == fixture.finalState &&
              random.drawCount == fixture.draws,
              "Native fixture final RNG state and draw order");
        check(shot.motion == fixture.motion &&
              shot.durationFrames == fixture.input.cameraTemplate.movementFrames &&
              shot.fovPattern == fixture.pattern &&
              shot.longFovTable == (fixture.input.cameraTemplate.index == 8),
              "Native fixture program choice and duration");
        checkBits(shot.startRadius, fixture.radius, fixture.name);
        checkBits(shot.height, fixture.height, fixture.name);
        checkBits(shot.startYaw, fixture.yawStart, fixture.name);
        checkBits(shot.endYaw, fixture.yawEnd, fixture.name);
        for (float distance : shot.fovDistances)
            checkBits(distance, fixture.fovDistance, fixture.name);
        checkBits(shot.initialFov, fixture.fovInitial, fixture.name);
        checkBits(shot.fovKeys[0].start, fixture.fovInitial, fixture.name);
        checkBits(shot.fovKeys[1].end, fixture.fovEnd, fixture.name);
        check(shot.fovKeys[0].endFrame == fixture.firstEndFrame &&
              shot.fovKeys[1].startFrame == fixture.secondStartFrame &&
              shot.fovKeys[1].endFrame == fixture.secondEndFrame,
              "Native FOV key boundaries");
        checkBits(shot.fovKeys[0].end,
                  fixture.firstEndFrame == 45 ?
                      fixture.fovEnd : fixture.fovInitial, fixture.name);
        checkBits(shot.fovKeys[1].start,
                  fixture.firstEndFrame == 45 ?
                      fixture.fovEnd : fixture.fovInitial, fixture.name);
        if (fixture.seed == 0x344942b3u) {
            const auto atZero = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
                shot, 0, {0, 0, 0}, 16.0f / 9);
            const auto subframe = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
                shot, 1.0 / 144.0, {0, 0, 0}, 16.0f / 9);
            const auto atSixty = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
                shot, 1.0 / 60.0, {0, 0, 0}, 16.0f / 9);
            const auto publishedAtStart = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
                shot, 2.0 / 60.0, 0.0, {0, 0, 0}, 16.0f / 9);
            const auto eyeAtTwo = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
                shot, 2.0 / 60.0, {0, 0, 0}, 16.0f / 9);
            checkNear(publishedAtStart.position, eyeAtTwo.position, 0,
                      "Native startup advances the eye before publication");
            checkBits(publishedAtStart.verticalFovDegrees, fixture.fovInitial,
                      "Native startup publishes the initial FOV");
            check(publishedAtStart.verticalFovDegrees >
                      eyeAtTwo.verticalFovDegrees,
                  "Native FOV update lags the published eye");
            const auto firstCallback = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
                shot, 4.0 / 60.0, 0.0, {0, 0, 0}, 16.0f / 9);
            const auto secondCallback = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
                shot, 6.0 / 60.0, 2.0 / 60.0,
                {0, 0, 0}, 16.0f / 9);
            checkBits(firstCallback.verticalFovDegrees, fixture.fovInitial,
                      "First callback still publishes initial FOV");
            checkBits(secondCallback.verticalFovDegrees,
                      eyeAtTwo.verticalFovDegrees,
                      "Second callback publishes previous FOV update");
            check(glm::distance(publishedAtStart.position,
                                firstCallback.position) > 1e-5f &&
                  glm::distance(firstCallback.position,
                                secondCallback.position) > 1e-5f,
                  "Native callback eye continues on each publish");
            check(glm::distance(atZero.position, subframe.position) > 1e-5f &&
                  glm::distance(subframe.position, atSixty.position) > 1e-5f &&
                  atZero.verticalFovDegrees > subframe.verticalFovDegrees &&
                  subframe.verticalFovDegrees > atSixty.verticalFovDegrees,
                  "Native orbit and FOV move at intermediate render times");
            const auto transitionEnd = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
                shot, 45.0 / 60.0, {0, 0, 0}, 16.0f / 9);
            const auto hold = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
                shot, 190.0 / 60.0, {0, 0, 0}, 16.0f / 9);
            checkBits(transitionEnd.verticalFovDegrees, fixture.fovEnd,
                      "Native first FOV transition endpoint");
            checkBits(hold.verticalFovDegrees, fixture.fovEnd,
                      "Native FOV holds across marker gap");
            const auto repeat = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
                shot, 45.0 / 60.0, {0, 0, 0}, 16.0f / 9);
            checkNear(repeat.position, transitionEnd.position, 0,
                      "Repeated rendering has no eye side effects");
            check(random.state == fixture.finalState &&
                  random.drawCount == fixture.draws,
                  "Rendering never consumes native RNG");
        }
        if (fixture.seed == 0x8b079ec5u) {
            const auto before = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
                shot, 3.0, {0, 0, 0}, 16.0f / 9);
            const auto during = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
                shot, 4.0, {0, 0, 0}, 16.0f / 9);
            const auto after = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
                shot, 358.0 / 60.0, {0, 0, 0}, 16.0f / 9);
            checkBits(before.verticalFovDegrees, fixture.fovInitial,
                      "Second-section native FOV holds before marker");
            check(during.verticalFovDegrees < before.verticalFovDegrees &&
                  during.verticalFovDegrees > after.verticalFovDegrees,
                  "Second FOV section continues after eye movement ends");
            checkBits(after.verticalFovDegrees, fixture.fovEnd,
                      "Second-section native FOV endpoint");
        }
    }

    // Bounds were recovered separately from the armed Confusion savestate.
    // Recalculate source framing rather than relying on fixture parameters.
    struct Bounds { float minY, maxY; glm::vec3 extent; float yaw; };
    constexpr std::array<Bounds, 3> nativeBounds{{
        {1.7775892047211528e-7f, 9.948917388916016f,
         {4.795790672302246f, 9.948917388916016f, 9.231264114379883f},
         1.5707963705062866f},
        {.0044467393308877945f, 5.585561275482178f,
         {4.799437999725342f, 5.581114768981934f, 9.638012886047363f},
         -1.5707963705062866f},
        {-.21996361017227173f, 8.707725524902344f,
         {9.245992660522461f, 8.927689552307129f, 5.3269853591918945f},
         1.5707963705062866f},
    }};
    for (std::size_t index = 0; index < fixtures.size(); ++index) {
        const auto& fixture = fixtures[index];
        const auto& bounds = nativeBounds[index == 0 ? 0 :
                                          index == 2 || index == 4 ? 2 : 1];
        auto input = fixture.input;
        input.sourceParams.reset();
        input.boundMinY = bounds.minY;
        input.boundMaxY = bounds.maxY;
        input.boundExtent = bounds.extent;
        input.modelYaw = bounds.yaw;
        cyberpunk::battle::presentation::BattleWazaCameraRandom random;
        random.reset(fixture.seed);
        const auto shot = cyberpunk::battle::presentation::makeBattleWazaNativeCameraShotForMotion(
            input, fixture.motion, random);
        check(random.state == fixture.finalState &&
              random.drawCount == fixture.draws,
              "Raw native bounds preserve draw stream");
        checkBits(shot.startRadius, fixture.radius, fixture.name);
        checkBits(shot.height, fixture.height, fixture.name);
        checkBits(shot.startYaw, fixture.yawStart, fixture.name);
        checkBits(shot.endYaw, fixture.yawEnd, fixture.name);
        check(std::abs(shot.initialFov - fixture.fovInitial) < 2e-5f &&
              std::abs(shot.fovKeys[1].end - fixture.fovEnd) < 2e-5f,
              "Recovered raw bounds reproduce native FOV");
    }
}

void checkNativeFovRecords() {
    // Frozen from camera_program_spec.py using one synthetic source parameter
    // set. Includes every ordinarily reachable record in both tables.
    struct Record {
        int templateIndex;
        std::uint32_t flags, seed;
        int pattern;
        std::uint32_t finalState;
        std::uint64_t draws;
        std::uint32_t initialBits, firstEndBits, secondEndBits;
        int firstStart, firstEnd, secondStart, secondEnd;
    };
    constexpr std::array<Record, 23> records{{
        {0, 0x08u, 0u, 0, 0xa8d2826bu, 9, 0x428e5211u, 0x41e118c8u, 0x4262c3a8u, 0, 12, 60, 72},
        {0, 0x08u, 5u, 1, 0x5d77d7f2u, 7, 0x4298e6bau, 0x424fc224u, 0x424fc224u, 0, 60, 60, 120},
        {0, 0x08u, 3u, 2, 0x4526f108u, 7, 0x41df4bc9u, 0x41df4bc9u, 0x424c1325u, 0, 60, 60, 72},
        {0, 0x08u, 10u, 3, 0x9a42193bu, 7, 0x41daa423u, 0x4257c793u, 0x4257c793u, 0, 60, 60, 120},
        {0, 0x08u, 2u, 4, 0xf32c7291u, 5, 0x421439acu, 0x421439acu, 0x421439acu, 0, 60, 60, 120},
        {0, 0x08u, 9u, 5, 0x0d3677ecu, 5, 0x423f6420u, 0x423f6420u, 0x423f6420u, 0, 60, 60, 120},
        {0, 0x08u, 39u, 6, 0xc5f3b372u, 5, 0x42a366e1u, 0x42a366e1u, 0x42a366e1u, 0, 60, 60, 120},
        {0, 0x08u, 1u, 7, 0x3d6c1037u, 6, 0x42081df8u, 0x424262fdu, 0x424262fdu, 40, 60, 60, 120},
        {8, 0x08u, 0u, 0, 0x20ad96a9u, 7, 0x42083d0bu, 0x4243bb47u, 0x4243bb47u, 0, 12, 60, 120},
        {8, 0x08u, 6u, 1, 0x2bd00d19u, 9, 0x4205ba97u, 0x42546a3eu, 0x41e55ab1u, 0, 12, 60, 120},
        {8, 0x08u, 5u, 2, 0x6b5075fcu, 9, 0x427b162du, 0x41f13248u, 0x427aa532u, 0, 12, 60, 105},
        {8, 0x08u, 12u, 3, 0xaecd97c7u, 9, 0x429c1e19u, 0x424c65deu, 0x42a0c0f9u, 0, 45, 60, 120},
        {8, 0x08u, 27u, 4, 0x68f1c400u, 7, 0x42a142e8u, 0x41fc4562u, 0x41fc4562u, 0, 45, 60, 120},
        {8, 0x08u, 3u, 5, 0x4526f108u, 7, 0x428ff5a7u, 0x424c1325u, 0x424c1325u, 0, 12, 60, 120},
        {8, 0x08u, 10u, 6, 0x9a42193bu, 7, 0x4240f36eu, 0x4240f36eu, 0x41ff2ac3u, 0, 60, 60, 120},
        {8, 0x08u, 2u, 7, 0x38fe7d93u, 7, 0x421439acu, 0x421439acu, 0x425c5eddu, 0, 60, 60, 105},
        {8, 0x08u, 9u, 8, 0x8e19a5c6u, 7, 0x423f6420u, 0x423f6420u, 0x429d06e9u, 0, 60, 60, 120},
        {8, 0x08u, 1u, 9, 0xcae1df84u, 5, 0x42081df8u, 0x42081df8u, 0x42081df8u, 0, 60, 60, 120},
        {8, 0x08u, 8u, 10, 0xe4ebe4dfu, 5, 0x426f183au, 0x426f183au, 0x426f183au, 0, 60, 60, 120},
        {0, 0x408u, 123u, 4, 0xfe6bf3b6u, 5, 0x42106074u, 0x42106074u, 0x42106074u, 0, 60, 60, 120},
        {8, 0x408u, 123u, 9, 0xfe6bf3b6u, 5, 0x42106074u, 0x42106074u, 0x42106074u, 0, 60, 60, 120},
        {8, 0x808u, 123u, 10, 0xfe6bf3b6u, 5, 0x426c86cdu, 0x426c86cdu, 0x426c86cdu, 0, 60, 60, 120},
        {8, 0x1008u, 123u, 11, 0xfe6bf3b6u, 5, 0x42a45fb1u, 0x42a45fb1u, 0x42a45fb1u, 0, 60, 60, 120},
    }};
    for (const auto& record : records) {
        cyberpunk::battle::presentation::BattleWazaNativeCameraInput input;
        input.sequenceFlags = record.flags;
        input.classifier = -1;
        input.cameraTemplate = {record.templateIndex, 3, {0, 60, 120}, 120};
        input.sourceParams = cyberpunk::battle::presentation::BattleWazaNativeCameraParams{
            8.0f, 10.0f, .3141592741012573f, 1.0995573997497559f,
            .2f, 6.0f, 12.0f, 20.0f, 52.5f};
        cyberpunk::battle::presentation::BattleWazaCameraRandom random;
        random.reset(record.seed);
        const auto shot = cyberpunk::battle::presentation::makeBattleWazaNativeCameraShotForMotion(input, 3, random);
        check(shot.fovPattern == record.pattern &&
              shot.longFovTable == (record.templateIndex == 8) &&
              random.state == record.finalState &&
              random.drawCount == record.draws,
              "Full native FOV record selection and draw order");
        checkBits(shot.initialFov, std::bit_cast<float>(record.initialBits),
                  "Native FOV initial value");
        checkBits(shot.fovKeys[0].end, std::bit_cast<float>(record.firstEndBits),
                  "Native FOV first key");
        checkBits(shot.fovKeys[1].end, std::bit_cast<float>(record.secondEndBits),
                  "Native FOV second key");
        check(shot.fovKeys[0].startFrame == record.firstStart &&
              shot.fovKeys[0].endFrame == record.firstEnd &&
              shot.fovKeys[1].startFrame == record.secondStart &&
              shot.fovKeys[1].endFrame == record.secondEnd,
              "Native FOV record key timing");
    }
}

void checkNativeOtherMotions() {
    cyberpunk::battle::presentation::BattleWazaNativeCameraInput input;
    input.sequenceFlags = 0x08u;
    input.classifier = -1;
    input.cameraTemplate = {0, 3, {0, 60, 120}, 120};
    input.sourceParams = cyberpunk::battle::presentation::BattleWazaNativeCameraParams{
        8.0f, 10.0f, .3141592741012573f, 1.0995573997497559f,
        .2f, 6.0f, 12.0f, 20.0f, 52.5f};
    struct Dolly {
        std::uint32_t seed, finalState;
        std::uint64_t draws;
        int duration;
        float start, end, height, yaw, fov;
    };
    // Inward/outward x first/middle/last duration tiers from the Python oracle.
    constexpr std::array<Dolly, 6> dollies{{
        {0x44867db3u, 0xe4947278u, 7, 120, 35.69805145263672f,
         25.23334503173828f, 9.875152587890625f,
         1.0619221925735474f, 39.08442306518555f},
        {0x0d67b366u, 0xd7fcfef9u, 9, 99, 41.37275695800781f,
         24.26483154296875f, 9.904632568359375f,
         1.2944999933242798f, 34.83355712890625f},
        {0xc4da537cu, 0x27501b77u, 9, 60, 51.92375183105469f,
         36.434974670410156f, 6.17193603515625f,
         .6844311356544495f, 25.433141708374023f},
        {0x443cdef3u, 0xe29ea4b8u, 7, 120, 36.4404296875f,
         44.845123291015625f, 8.81121826171875f,
         .8157302737236023f, 38.595970153808594f},
        {0xbb66ecb3u, 0x45e5e7b2u, 9, 90, 40.88081359863281f,
         46.5887451171875f, 8.3206787109375f,
         .893304169178009f, 30.15172576904297f},
        {0x28dfa298u, 0xdc7795a3u, 9, 70, 47.27508544921875f,
         48.46874237060547f, 10.797088623046875f,
         .626930832862854f, 31.86058235168457f},
    }};
    for (const auto& expected : dollies) {
        cyberpunk::battle::presentation::BattleWazaCameraRandom random;
        random.reset(expected.seed);
        const auto shot = cyberpunk::battle::presentation::makeBattleWazaNativeCameraShotForMotion(input, 0, random);
        check(shot.motion == 0 && shot.durationFrames == expected.duration &&
              random.state == expected.finalState &&
              random.drawCount == expected.draws && shot.fovPattern == -1,
              "Dolly direction/tier duration and draw stream");
        checkBits(shot.startRadius, expected.start, "Dolly first radius");
        checkBits(shot.endRadius, expected.end, "Dolly last radius");
        checkBits(shot.height, expected.height, "Dolly height");
        checkBits(shot.startYaw, expected.yaw, "Dolly yaw");
        checkBits(shot.initialFov, expected.fov, "Dolly constant FOV");
        const double halfTime = .5 * shot.durationFrames / 60.0;
        const auto start = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
            shot, 0.0, {0, 0, 0}, 16.0f / 9);
        const auto middle = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
            shot, halfTime, {0, 0, 0}, 16.0f / 9);
        const auto end = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
            shot, 10.0, {0, 0, 0}, 16.0f / 9);
        checkNear(middle.position, (start.position + end.position) * .5f,
                  2e-6f, "Dolly interpolates native eye endpoints");
        check(random.state == expected.finalState &&
              random.drawCount == expected.draws,
              "Dolly sampling consumes no RNG");
    }

    cyberpunk::battle::presentation::BattleWazaCameraRandom random;
    random.reset(123);
    input.origin = {1, 2, 3};
    const auto lateral = cyberpunk::battle::presentation::makeBattleWazaNativeCameraShotForMotion(input, 1, random);
    check(lateral.durationFrames == 120 && random.state == 0xf81d0fe0u &&
          random.drawCount == 7 && lateral.fovPattern >= 0,
          "Lateral source draw order");
    checkBits(lateral.startRadius, 30.562896728515625f, "Lateral radius");
    checkBits(lateral.height, 8.116531372070312f, "Lateral height");
    checkBits(lateral.startXOffset, -10.0f, "Lateral start X");
    checkBits(lateral.endXOffset, -35.067138671875f, "Lateral end X");
    const auto lateralStart = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
        lateral, 0, {0, 0, 0}, 16.0f / 9);
    const auto lateralHalf = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
        lateral, 1, {0, 0, 0}, 16.0f / 9);
    const auto lateralEnd = cyberpunk::battle::presentation::sampleBattleWazaNativeCameraShot(
        lateral, 2, {0, 0, 0}, 16.0f / 9);
    checkNear(lateralHalf.position,
              (lateralStart.position + lateralEnd.position) * .5f,
              2e-6f, "Lateral motion is world-X linear");
    check(std::abs(lateralStart.position.z - lateralEnd.position.z) < 1e-6f,
          "Lateral eye depth remains fixed");
    input.ownerSignedByte76 = -1;
    random.reset(123);
    const auto reversedLateral = cyberpunk::battle::presentation::makeBattleWazaNativeCameraShotForMotion(
        input, 1, random);
    check(reversedLateral.startXOffset == 10.0f &&
          reversedLateral.endXOffset > reversedLateral.startXOffset,
          "Reversed lateral moves toward positive world X");

    input.ownerSignedByte76 = 1;
    input.modelId = 0x13Au;
    random.reset(123);
    random.previousMotion = 1;
    const auto special = cyberpunk::battle::presentation::makeBattleWazaNativeCameraShot(input, random);
    check(special.motion == 4 && special.durationFrames == 120 &&
          random.previousMotion == 1 && random.drawCount == 1 &&
          random.state == 0x01b84952u && special.fovPattern == -1,
          "Model forced mode four omits selector and pattern draws");
    checkBits(special.startRadius, 110.0f, "Fixed mode four radius");
    checkBits(special.height, 25.0f, "Fixed mode four height");
    checkBits(special.initialFov, 16.796293258666992f,
              "Fixed mode four FOV");
    input.modelId = 0;
    input.sequenceFlags = 0x01u;
    random.reset(123);
    random.previousMotion = 1;
    const auto forcedFive = cyberpunk::battle::presentation::makeBattleWazaNativeCameraShot(input, random);
    check(forcedFive.motion == 5 && random.previousMotion == 1 &&
          random.drawCount == 2 && random.state == 0xca6d8acdu,
          "Flag forced mode five omits selector draw");
    checkBits(forcedFive.startRadius, 43.75f,
              "Fixed mode five classifier radius");
    checkBits(forcedFive.height, 6.040283203125f,
              "Fixed mode five sampled height");
    checkBits(forcedFive.initialFov, 33.47139358520508f,
              "Fixed mode five FOV");

    input.sequenceFlags = 0x08u;
    input.cameraTemplate = {0, 2, {0, 118, 0}, 118};
    random.reset(123);
    const auto twoMarker = cyberpunk::battle::presentation::makeBattleWazaNativeCameraShotForMotion(
        input, 3, random);
    check(twoMarker.fovKeys[0].startFrame == 0 &&
          twoMarker.fovKeys[0].endFrame == 0 && random.drawCount == 5,
          "Two-marker template skips both FOV sections");
}
}

int main() {
    checkRandom();
    checkTargetFollow();
    checkNativeFixtures();
    checkNativeFovRecords();
    checkNativeOtherMotions();
    struct SourceShot {
        const char* name;
        cyberpunk::battle::presentation::BattleWazaCameraSequence sequence;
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
        const auto shot = cyberpunk::battle::presentation::makeBattleWazaCameraShot(
            fixture.sequence, fixture.root, fixture.yaw,
            fixture.heightMax, fixture.span, fixture.reverse);
        const auto pose = cyberpunk::battle::presentation::sampleBattleWazaCameraShot(
            shot, 1, fixture.root + glm::vec3(0, .4f, 0), 16.0f / 9.0f);
        check(glm::distance(pose.position, fixture.firstEye) < .02f,
              fixture.name);
        check(std::abs(shot.fovStart - fixture.firstFov) < .01f,
              fixture.name);
    }
    const auto confusionDamage = cyberpunk::battle::presentation::makeBattleWazaCameraShot(
        source[3].sequence, source[3].root, source[3].yaw,
        source[3].heightMax, source[3].span, source[3].reverse);
    const auto damageEnd = cyberpunk::battle::presentation::sampleBattleWazaCameraShot(
        confusionDamage, 190, {3.5f, .4f, 2.625f}, 16.0f / 9.0f);
    check(glm::distance(damageEnd.position,
                        glm::vec3{.30515f, .76292f, 5.10638f}) < .02f,
          "Confusion damage orbit end");
    check(std::abs(damageEnd.verticalFovDegrees - 23.405f) < .02f,
          "Confusion damage FOV transition");
    const auto nextTurn = cyberpunk::battle::presentation::battleWazaCameraVariant(source[0].sequence, 2);
    check(nextTurn.randomState != source[0].sequence.randomState &&
          (nextTurn.motion == 2 || nextTurn.motion == 3) &&
          nextTurn.fovPattern == -1, "Later turns select a source-allowed variant");
}
