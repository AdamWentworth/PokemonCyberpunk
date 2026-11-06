#include "game/battle/presentation/BattleHpDisplay.h"
#include "game/battle/presentation/PairedCameraFollow.h"
#include <iostream>
#include <stdexcept>

using namespace cyberpunk::battle::presentation;
void check(bool value) { if (!value) throw std::runtime_error("Presentation contract failed"); }

int main() try {
    // GC6E01 menuFightStatusStartAnimHP integer-percent durations, including
    // minimum-one and truncation boundaries. Expected values are source vectors.
    struct HpCase { int before, after, maximum, ticks; };
    for (auto v : {HpCase{92,69,92,25}, {78,0,78,100}, {400,899,999,49},
                   {50,70,92,21}, {999,998,999,1}, {1,0,999,1},
                   {100,99,100,1}, {100,100,100,1}, {0,92,92,100},
                   {1000,990,1000,1}, {1000,980,1000,2}}) {
        check(cyberpunk::battle::hpChangeTicks(v.before,v.after,v.maximum)==v.ticks);
        HpDisplay ramp;
        ramp.begin(v.before,v.after,v.maximum,180);
        check(ramp.sample(v.after,3.0)==v.before);
        check(std::abs(ramp.sample(v.after,3.0+v.ticks/120.0)-(v.before+v.after)/2.0)<1e-7);
        check(ramp.sample(v.after,4.7)==v.after);
        for (int rate : {15,60,240}) {
            double previous = v.before;
            for (int frame=0;frame<=rate*2;++frame) {
                const double time=3.0+double(frame)/rate;
                const double hp=ramp.sample(v.after,time);
                check(v.after>=v.before ? hp>=previous : hp<=previous);
                check(hp==ramp.sample(v.after,time)); // drawing twice cannot advance state
                previous=hp;
            }
            check(previous==v.after);
        }
    }
    check(cyberpunk::battle::hpChangeTicks(1,0,0)==0);
    check(cyberpunk::battle::hpChangeTicks(-1,0,100)==0);
    check(cyberpunk::battle::hpChangeTicks(100,101,100)==0);
    HpDisplay ramp;
    ramp.begin(92,0,92,180);
    check(ramp.sample(0,3.0+50.0/60.0)==46);
    check(ramp.sample(12,3.5)==12); // a different rules state cannot inherit old HP
    check(ramp.sample(0,2.0)==92);
    ramp.begin(0,92,92,240); // source restart uses the previous target
    check(ramp.sample(92,4.0)==0);
    ramp={};
    check(ramp.sample(92,4.0)==92);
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
    std::cout << "Source HP display and damped paired camera contracts passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
