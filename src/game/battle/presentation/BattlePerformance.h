#pragma once
#include "engine/core/Environment.h"
#include <chrono>
#include <iostream>
#include <string_view>

namespace cyberpunk::battle::presentation {
// Opt-in wall-time measurements. No logging or clock reads during normal play.
class BattlePerformance {
public:
    BattlePerformance(std::string_view stage, int tick = -1, int actor = -1)
        : stage_(stage), tick_(tick), actor_(actor) {
        if (enabled()) start_ = Clock::now();
    }
    ~BattlePerformance() {
        if (!enabled()) return;
        const auto ms = std::chrono::duration<double, std::milli>(Clock::now()-start_).count();
        std::cout << "[BattlePerformance] {\"stage\":\"" << stage_ << "\",\"tick\":" << tick_
                  << ",\"actor\":" << actor_ << ",\"ms\":" << ms << "}\n";
    }
    static bool enabled() {
        static const bool value = engine::env::get("PHLOSION_BATTLE_PERFORMANCE_TRACE").value_or("0") == "1";
        return value;
    }
private:
    using Clock = std::chrono::steady_clock;
    std::string_view stage_;
    int tick_, actor_;
    Clock::time_point start_{};
};
}
