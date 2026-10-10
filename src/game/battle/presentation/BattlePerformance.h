#pragma once
#include "engine/core/Environment.h"
#include "engine/core/ThreadCpuTime.h"
#include <chrono>
#include <iostream>
#include <optional>
#include <string_view>
#include <string>
#include <vector>

namespace cyberpunk::battle::presentation {
// Opt-in wall-time measurements. No logging or clock reads during normal play.
class BattlePerformance {
public:
    BattlePerformance(std::string_view stage, int tick = -1, int actor = -1)
        : stage_(stage), tick_(tick), actor_(actor) {
        if (enabled()) {
            if (deferred() && records().capacity() == 0) records().reserve(maxRecords);
            ioStart_ = outputMilliseconds();
            start_ = Clock::now();
            if (diagnostics()) cpuStart_ = engine::currentThreadCpuNanoseconds();
        }
    }
    ~BattlePerformance() {
        if (!enabled()) return;
        const auto ms = std::chrono::duration<double, std::milli>(Clock::now()-start_).count();
        std::optional<double> cpuMs;
        if (cpuStart_) {
            const auto cpuEnd = engine::currentThreadCpuNanoseconds();
            if (cpuEnd && *cpuEnd >= *cpuStart_) cpuMs = static_cast<double>(*cpuEnd-*cpuStart_) / 1000000;
        }
        const Record record{std::string(stage_), tick_, actor_, ms, outputMilliseconds()-ioStart_, cpuMs};
        if (deferred()) {
            auto& capture = records();
            if (capture.size() < maxRecords) capture.push_back(record);
            else ++overflow();
        } else write(record);
    }
    static bool enabled() {
        static const bool value = engine::env::get("PHLOSION_BATTLE_PERFORMANCE_TRACE").value_or("0") == "1";
        return value;
    }
    static void flush() {
        if (!enabled() || !deferred()) return;
        for (const auto& record : records()) write(record);
        records().clear();
        if (overflow()) {
            std::cout << "[BattlePerformance] {\"stage\":\"trace-overflow\",\"tick\":-1,\"actor\":-1,\"ms\":0,\"dropped_records\":" << overflow() << "}\n";
            overflow() = 0;
        }
    }
private:
    static bool deferred() {
        static const bool value = engine::env::get("PHLOSION_BATTLE_PERFORMANCE_DEFERRED").value_or("0") == "1";
        return value;
    }
    static bool diagnostics() {
        static const bool value = engine::env::get("PHLOSION_BATTLE_PERFORMANCE_DIAGNOSTICS").value_or("0") == "1";
        return value;
    }
    struct Record { std::string stage; int tick, actor; double ms, ioMs; std::optional<double> cpuMs; };
    static constexpr std::size_t maxRecords = 131072;
    static std::vector<Record>& records() {
        static std::vector<Record> value;
        return value;
    }
    static std::size_t& overflow() { static std::size_t value = 0; return value; }
    static double& outputMilliseconds() { static double value = 0; return value; }
    static void write(const Record& record) {
        const auto begin = Clock::now();
        std::cout << "[BattlePerformance] {\"stage\":\"" << record.stage << "\",\"tick\":" << record.tick
                  << ",\"actor\":" << record.actor << ",\"ms\":" << record.ms;
        if (diagnostics()) {
            std::cout << ",\"nested_trace_io_ms\":" << record.ioMs;
            if (record.cpuMs) std::cout << ",\"cpu_ms\":" << *record.cpuMs;
        }
        std::cout << "}\n";
        outputMilliseconds() += std::chrono::duration<double, std::milli>(Clock::now()-begin).count();
    }
    using Clock = std::chrono::steady_clock;
    std::string_view stage_;
    int tick_, actor_;
    Clock::time_point start_{};
    double ioStart_ = 0;
    std::optional<std::uint64_t> cpuStart_;
};
}
