#include "game/battle/presentation/BattleHpDisplay.h"
#include "game/battle/presentation/PairedCameraFollow.h"
#include <iostream>
#include <stdexcept>

using namespace cyberpunk::battle::presentation;
void check(bool value) { if (!value) throw std::runtime_error("Presentation contract failed"); }

int main() try {
    HealingDisplay heal;
    check(heal.sample(400, 2.0) == 400);
    heal.begin(400, 899, 3.0);
    check(heal.sample(899, 3.0) == 400);
    check(heal.sample(899, 3.5) == 649.5);
    check(heal.sample(899, 4.0) == 899);
    check(heal.sample(899, 8.0) == 899);
    check(heal.sample(200, 3.5) == 200); // subsequent damage wins
    heal.begin(899, 999, 3.5);
    check(heal.sample(999, 3.5) == 649.5); // no jump on interrupted healing
    heal = {};
    check(heal.sample(400, 3.5) == 400);
    for (int rate : {15, 60, 240}) {
        HealingDisplay ramp;
        ramp.begin(400, 899, 3.0);
        double previous = 400;
        for (int frame = 0; frame <= rate; ++frame) {
            const double hp = ramp.sample(899, 3.0 + double(frame) / rate);
            check(hp >= previous && hp <= 899);
            previous = hp;
        }
        check(previous == 899);
    }
    auto raw = [](double seconds) -> PairedCameraFollow::Point {
        return {static_cast<float>(seconds), static_cast<float>(std::sin(seconds * 18.0)), 0};
    };
    PairedCameraFollow reference;
    std::array<PairedCameraFollow::Point, 121> samples{};
    float peak = 0;
    for (int tick = 0; tick <= 120; ++tick) {
        samples[tick] = reference.sample(raw(tick / 60.0), tick, 0);
        peak = std::max(peak, std::abs(samples[tick][1]));
    }
    check(peak < .12f); // rapid vertical bounce is strongly attenuated
    check(samples[120][0] > 1.7f && samples[120][0] < 2.0f); // still follows travel
    for (int rate : {15, 60, 240}) {
        PairedCameraFollow follow;
        int fixedTick = -1;
        for (int frame = 0; frame <= rate * 2; ++frame) {
            const double time = double(frame) / rate;
            const int tick = static_cast<int>(std::floor(time * 60 + 1e-8));
            while (fixedTick < tick) {
                ++fixedTick;
                const auto value = follow.sample(raw(fixedTick / 60.0), fixedTick, 0);
                for (int axis = 0; axis < 3; ++axis) check(std::abs(value[axis] - samples[fixedTick][axis]) < 1e-6f);
            }
            const auto value = follow.sample(raw(time), tick, time - tick / 60.0);
            check(value == follow.sample(raw(time), tick, time - tick / 60.0));
        }
        follow.reset();
        check(follow.sample({4, 5, 6}, 0, 0) == PairedCameraFollow::Point({4, 5, 6}));
    }
    std::cout << "Healing display and damped paired camera contracts passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
