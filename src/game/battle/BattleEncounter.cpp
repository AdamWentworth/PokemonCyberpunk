#include "game/battle/BattleEncounter.h"
#include "game/battle/presentation/BattlePerformance.h"
#include "game/field/ExplorationSession.h"

namespace cyberpunk::battle {
BattleEncounter::BattleEncounter(cyberpunk::field::ExplorationSession* field, bool audioOutput)
    : BattleEncounter(field, audioOutput, presentation::BattleConstructionInputs::fromEnvironment()) {}
BattleEncounter::BattleEncounter(cyberpunk::field::ExplorationSession* field, bool audioOutput,
    const presentation::BattleConstructionInputs& inputs)
    : field_(field), battle_([&] {
        auto configured=inputs;
        if(field && field->encounterScene()) configured.layout=field->encounterScene()->layout;
        return configured;
    }(), audioOutput), active_(field == nullptr) {}

bool BattleEncounter::tick(std::array<int, 4> viewport) {
    if (!field_) {
        ++ticks_;
        return false;
    }
    if (active_) {
        if (field_->fieldMenu()) field_->fieldMenu()->advancePlayTime();
        if (!battle_.complete()) {
            ++ticks_;
            return false;
        }
        const auto state = battle_.state(ticks_, viewport);
        lastOutcome_ = battle_.usesRules() ? state["rules"]["outcome"].get<std::string>() :
            state["encounter"]["cancelled"].get<bool>() ? "cancelled" :
            state["encounter"]["skipped"].get<bool>() ? "skipped" : "completed";
        if (battle_.usesRules() && field_->fieldMenu())
            field_->fieldMenu()->acceptBattle(state.at("rules"));
        restartBattle();
        active_ = false;
        field_->suspendInput();
        return true;
    }
    field_->tick();
    if (!field_->takeEncounterRequest()) return false;

    const auto start = std::chrono::steady_clock::now();
    cyberpunk::battle::presentation::BattlePerformance trace("activate-battle");
    battle_.inheritMenuController(field_->selectedControllerInstance());
    if (field_->fieldMenu()) battle_.setFieldState(field_->fieldMenu()->battleState());
    active_ = true;
    ++count_;
    ticks_ = 0;
    activationMilliseconds_ = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    field_->suspendInput();
    return true;
}

void BattleEncounter::restartBattle() {
    battle_.reset();
    ticks_ = 0;
}

void BattleEncounter::resetPreview() {
    if (!field_) {
        restartBattle();
        return;
    }
    if (active_) restartBattle();
    active_ = false;
    field_->resetOpening();
    if (field_->fieldMenu()) field_->fieldMenu()->reset();
    ticks_ = 0;
    lastOutcome_ = "reset";
}
}
