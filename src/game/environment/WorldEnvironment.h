#pragma once
#include "engine/render/WorldEnvironmentLighting.h"
#include <string_view>

namespace cyberpunk::environment {
class WorldEnvironment {
public:
    void configure(std::string_view preset, double hour = -1, double cycleSeconds = 120);
    void reset();
    void advance(double acceptedSeconds, bool activePlay);
    void scrub(double hours);
    void toggleCycle() { cycling_ = !cycling_; enabled_ = true; }
    engine::render::WorldEnvironmentLighting snapshot(double remainderSeconds = 0, bool activePlay = false) const;
    double hour() const { return hour_; }
    bool enabled() const { return enabled_; }
    bool cycling() const { return cycling_; }
private:
    double hour_ = 12, initialHour_ = 12, cycleSeconds_ = 120;
    bool enabled_ = false, cycling_ = false, initialEnabled_ = false, initialCycling_ = false;
};
WorldEnvironment configuredWorldEnvironment();
} // namespace cyberpunk::environment
