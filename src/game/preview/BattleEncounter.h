#pragma once

#include "BattlePreview.h"

namespace cyberpunk::preview {
class ExplorationSession;

// Owns the preloaded battle and the field/battle handoff. Host clocks and input
// adapters stay with their hosts; both consume the same transition signal.
class BattleEncounter {
public:
    explicit BattleEncounter(ExplorationSession* field, bool audioOutput);
    void prewarm(IRenderBackend& renderer) { battle_.prewarm(renderer); }
    BattlePreview* activeBattle() noexcept { return active_ ? &battle_ : nullptr; }
    const BattlePreview* activeBattle() const noexcept { return active_ ? &battle_ : nullptr; }
    bool tick(std::array<int, 4> viewport);
    void restartBattle();
    void resetPreview();
    int ticks() const noexcept { return ticks_; }
    int count() const noexcept { return count_; }
    const std::string& lastOutcome() const noexcept { return lastOutcome_; }
    double activationMilliseconds() const noexcept { return activationMilliseconds_; }

private:
    ExplorationSession* field_; // Outlives this coordinator; null for battle-only previews.
    BattlePreview battle_;
    bool active_;
    int ticks_ = 0, count_ = 0;
    std::string lastOutcome_ = "none";
    double activationMilliseconds_ = 0;
};
}
