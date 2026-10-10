#include "game/battle/presentation/BattlePerformance.h"
#include <nlohmann/json.hpp>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void variable(const char* name, const char* value) {
#ifdef _WIN32
    check(_putenv_s(name, value) == 0, "Cannot configure trace test");
#else
    check(setenv(name, value, 1) == 0, "Cannot configure trace test");
#endif
}
struct Capture {
    std::ostringstream stream;
    std::streambuf* original = std::cout.rdbuf(stream.rdbuf());
    ~Capture() { std::cout.rdbuf(original); }
};
}
int main(int argc, char** argv) {
    try {
        check(argc == 2, "Supply a trace test mode");
        const std::string_view mode = argv[1];
        const bool disabled = mode == "disabled", immediate = mode == "immediate";
        const bool overflow = mode == "overflow";
        check(disabled || immediate || overflow || mode == "deferred", "Unknown trace test mode");
        variable("PHLOSION_BATTLE_PERFORMANCE_TRACE", disabled ? "0" : "1");
        variable("PHLOSION_BATTLE_PERFORMANCE_DEFERRED", immediate ? "0" : "1");
        variable("PHLOSION_BATTLE_PERFORMANCE_DIAGNOSTICS", "1");
        using cyberpunk::battle::presentation::BattlePerformance;
        Capture capture;
        {
            BattlePerformance outer("host-frame", 42);
            { BattlePerformance inner("draw-native", 17, 3); }
            check(immediate == !capture.stream.str().empty(), "Trace performed I/O during a deferred/disabled scope");
        }
        if (overflow) {
            for (int i = 0; i < 150000; ++i) { BattlePerformance sample("draw-battle", i); }
        }
        check((disabled || !immediate) == capture.stream.str().empty(), "Unexpected scope output policy");
        BattlePerformance::flush();
        const auto first = capture.stream.str();
        BattlePerformance::flush();
        check(capture.stream.str() == first, "Flush duplicated records");
        std::istringstream lines(first);
        std::string line;
        int count = 0;
        bool reportedOverflow = false;
        while (std::getline(lines, line)) {
            constexpr std::string_view prefix = "[BattlePerformance] ";
            check(line.starts_with(prefix), "Trace protocol changed");
            const auto row = nlohmann::json::parse(line.substr(prefix.size()));
            const double ms = row.at("ms");
            check(std::isfinite(ms) && ms >= 0, "Invalid wall timing");
            if (row.at("stage") == "trace-overflow") {
                check(overflow && row.at("dropped_records").get<int>() > 0, "Overflow not explicit");
                reportedOverflow = true;
            } else {
                check(row.at("nested_trace_io_ms").get<double>() >= 0, "Invalid I/O diagnostics");
                if (row.contains("cpu_ms")) check(row.at("cpu_ms").get<double>() >= 0, "Invalid CPU diagnostics");
                if (count == 0) check(row.at("stage") == "draw-native" && row.at("tick") == 17 && row.at("actor") == 3, "Child timing identity lost");
                if (count == 1) check(row.at("stage") == "host-frame" && row.at("tick") == 42, "Parent timing identity/order lost");
            }
            ++count;
        }
        check(disabled ? count == 0 : overflow ? count < 150002 && reportedOverflow : count == 2, "Missing/unbounded trace records");
        const auto before = engine::currentThreadCpuNanoseconds(), after = engine::currentThreadCpuNanoseconds();
        if (before && after) check(*after >= *before, "Thread CPU clock moved backward");
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
