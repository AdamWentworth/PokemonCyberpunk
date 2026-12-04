#pragma once

#include "game/battle/presentation/BattlePresentation.h"

namespace cyberpunk::field { class ExplorationSession; }

namespace cyberpunk::battle {
// Owns the preloaded battle and the field/battle handoff. Host clocks and input
// adapters stay with their hosts; both consume the same transition signal.
class BattleEncounter {
public:
    explicit BattleEncounter(cyberpunk::field::ExplorationSession* field, bool audioOutput);
    BattleEncounter(cyberpunk::field::ExplorationSession* field, bool audioOutput,
        const presentation::BattleConstructionInputs& inputs);
    void prewarm(IRenderBackend& renderer) { battle_.prewarm(renderer); }
    bool prewarmView(IRenderBackend& renderer,int width,int height,
        const environment::WorldEnvironmentSnapshot& environment,
        const environment::RainPresentation& rain) {
        return field_ && !active_ && battle_.prewarmView(renderer,width,height,environment,rain);
    }
    void replaceStationBoundary(std::unique_ptr<field::presentation::StationBoundary> boundary) noexcept {
        battle_.replaceStationBoundary(std::move(boundary));
    }
    void replaceStationActors(std::vector<field::StationActor> actors) noexcept {
        battle_.replaceStationActors(std::move(actors));
    }
    cyberpunk::battle::presentation::BattlePresentation* activeBattle() noexcept { return active_ ? &battle_ : nullptr; }
    const cyberpunk::battle::presentation::BattlePresentation* activeBattle() const noexcept { return active_ ? &battle_ : nullptr; }
    bool tick(std::array<int, 4> viewport);
    void restartBattle();
    void resetPreview();
    int ticks() const noexcept { return ticks_; }
    int count() const noexcept { return count_; }
    const std::string& lastOutcome() const noexcept { return lastOutcome_; }
    double activationMilliseconds() const noexcept { return activationMilliseconds_; }

private:
    cyberpunk::field::ExplorationSession* field_; // Outlives this coordinator; null for battle-only previews.
    cyberpunk::battle::presentation::BattlePresentation battle_;
    bool active_;
    int ticks_ = 0, count_ = 0;
    std::string lastOutcome_ = "none";
    double activationMilliseconds_ = 0;
};
}
