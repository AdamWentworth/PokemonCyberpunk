#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace cyberpunk::preview {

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

// Integrate a low-pass follow over each fixed interval's linear input. Rendering
// can sample the remaining fraction without advancing or feeding back its state.
class PairedCameraFollow {
public:
    using Point = std::array<float, 3>;
    void reset() { tick_ = -1; }
    Point sample(Point raw, int tick, double remainder) {
        if (tick_ < 0 || tick < tick_ || tick > tick_ + 1) {
            origin_ = raw;
            filtered_ = previous_ = raw;
            tick_ = tick;
        }
        raw[1] = origin_[1] + (raw[1] - origin_[1]) * .35f;
        if (tick > tick_) {
            filtered_ = integrate(filtered_, previous_, raw, 1.0 / 60.0);
            previous_ = raw;
            tick_ = tick;
        }
        return integrate(filtered_, previous_, raw, remainder);
    }

private:
    static Point integrate(Point filtered, Point from, Point to, double seconds) {
        if (seconds <= 0.0) return filtered;
        for (int axis = 0; axis < 3; ++axis) {
            const double tau = axis == 1 ? .45 : .25;
            const double response = -std::expm1(-seconds / tau);
            filtered[axis] = static_cast<float>(filtered[axis] * (1.0 - response) +
                from[axis] * response + (to[axis] - from[axis]) *
                (1.0 - tau * response / seconds));
        }
        return filtered;
    }
    int tick_ = -1;
    Point origin_{}, previous_{}, filtered_{};
};

} // namespace cyberpunk::preview
