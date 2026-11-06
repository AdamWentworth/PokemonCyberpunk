#pragma once
#include <algorithm>
#include <cstdint>

namespace cyberpunk::battle {
// GC6E01 menuFightStatusStartAnimHP: one update per percent of maximum HP.
// The menu clears its busy flag on the update AFTER reaching the target.
constexpr int hpChangeTicks(int before, int after, int maximum) noexcept {
    if (maximum <= 0 || before < 0 || after < 0 ||
        before > maximum || after > maximum) return 0;
    const auto change = before > after ? std::int64_t(before) - after :
                                        std::int64_t(after) - before;
    return std::max(1, static_cast<int>(change * 100 / maximum));
}
} // namespace cyberpunk::battle
