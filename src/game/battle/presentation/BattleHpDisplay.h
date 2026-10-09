#pragma once
#include <algorithm>

namespace cyberpunk::battle::presentation {
struct HealingDisplay {
    double from = 0;
    int to = 0;
    double start = -1.0;
    static constexpr double duration = 1.0;

    void begin(int oldHp, int newHp, double seconds) {
        from = sample(oldHp, seconds);
        to = newHp;
        start = seconds;
    }
    double sample(int actualHp, double seconds) const {
        if (start < 0.0 || actualHp != to) return actualHp;
        const double t = std::clamp((seconds - start) / duration, 0.0, 1.0);
        return from + (to - from) * t;
    }
};

}
