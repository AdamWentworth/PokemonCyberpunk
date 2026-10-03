#pragma once

#include <cstdint>

namespace cyberpunk::preview {

inline constexpr std::uint32_t battleRulesPluginAbi = 4;

struct BattleRulesPluginApi {
    std::uint32_t abi = 0;
    std::uint32_t size = 0;
    void* context = nullptr;
    void (*destroy)(void*) noexcept = nullptr;
    void (*reset)(void*) noexcept = nullptr;
    void (*navigate)(void*, int) noexcept = nullptr;
    void (*confirm)(void*) noexcept = nullptr;
    bool (*back)(void*) noexcept = nullptr;
    void (*select)(void*, int) noexcept = nullptr;
    void (*step)(void*) noexcept = nullptr;
    void (*abort)(void*) noexcept = nullptr;
    bool (*complete)(void*) noexcept = nullptr;
    const char* (*stateJson)(void*) noexcept = nullptr;
    const char* (*lastError)(void*) noexcept = nullptr;
    void (*deferActionCompletion)(void*, int) noexcept = nullptr;
    void (*setPlayerState)(void*, const char*) noexcept = nullptr;
    void (*queuePotion)(void*, int) noexcept = nullptr;
};

using CreateBattleRulesPlugin = bool (*)(std::uint32_t, const char*,
                                           BattleRulesPluginApi*) noexcept;

} // namespace cyberpunk::preview
