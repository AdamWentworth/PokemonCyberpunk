#pragma once

#include "game/battle/BattleFaintTiming.h"
#include "game/battle/BattleCall.h"
#include "game/battle/BattleNarration.h"
#include "game/battle/BattleScreen.h"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace cyberpunk::battle {

struct Move {
    std::string name, type, category;
    int power = 0, accuracy = 100, pp = 0, maxPp = 0, priority = 0;
    std::string id{};
    bool alwaysHits = false;
};

struct Pokemon {
    std::string name, portrait, side, type, gender, heldItem;
    int level = 1, hp = 1, maxHp = 1, expPercent = 0, attack = 1, defense = 1;
    int specialAttack = 1, specialDefense = 1, speed = 1, accuracyStage = 0;
    int attackStage = 0, defenseStage = 0;
    std::vector<Move> moves;
    std::optional<BattleSequenceMarkers> sequenceMarkers;
    std::optional<FaintPresentation> faintPresentation;
};

struct DamageRecipient {
    int target=-1;
    DamageFailure failure=DamageFailure::None;
    float effectiveness=1.0f;
};
struct DamageOutcome {
    std::vector<DamageRecipient> recipients;
    nlohmann::json defenseEvents=nlohmann::json::array();
};

struct StatRecipient {
    int target=-1;
    SupportFailure failure=SupportFailure::None;
};
struct StatOutcome {
    std::vector<StatRecipient> recipients;
    nlohmann::json defenseEvents=nlohmann::json::array();
};

enum class ActionKind { Move, Potion, Call };
struct Action {
    ActionKind kind = ActionKind::Move;
    int actor = -1, target = -1, move = -1, priority = 0;
    std::vector<int> targets{};
    std::optional<MovePresentation> presentation{};
    CallCommand call = CallCommand::None;
    std::optional<DamageOutcome> damageOutcome{};
    std::optional<StatOutcome> statOutcome{};
};

class BattleSession {
public:
    explicit BattleSession(const nlohmann::json& config);
    void reset();
    void setPlayerState(const nlohmann::json& field);
    void navigate(int delta);
    void confirm();
    bool back();
    void select(int index);
    void queuePotion(int target);
    void step();
    void deferActionCompletion(int minimumActionTick);
    void abort();
    bool complete() const noexcept { return complete_; }
    nlohmann::json state() const;

private:
    int availablePotions() const;
    void queue(Action action);
    void startResolution();
    void announce(Action& action);
    void prepareDamageOutcome(Action& action);
    void prepareStatOutcome(Action& action);
    void execute(const Action& action);
    void finishResolution();
    void log(std::string message);
    const MovePresentation* presentation(const Action& action) const;
    int effectiveTarget(const Action& action) const;
    void resolveTargets(Action& action);
    int firstLiving(int side) const;
    int nextPlayer(int after) const;
    bool sideDefeated(int side) const;
    float effectiveness(const Move& move, const Pokemon& target) const;
    int damage(const Pokemon& attacker, const Pokemon& target, const Move& move) const;
    bool moveHits(const Move& move, const Pokemon& user, int recipient, int roll,
                  nlohmann::json& events) const;
    static float offense(const Pokemon& pokemon, const Move& move);
    static float defense(const Pokemon& pokemon, const Move& move);
    nlohmann::json options() const;

    nlohmann::json config_;
    std::map<std::string,MoveSequenceProgram> sequencePrograms_;
    std::array<Pokemon, 4> party_{};
    std::array<Action, 2> planned_{};
    std::vector<Action> order_;
    std::vector<std::string> history_;
    BattleScreen screen_ = BattleScreen::Command;
    std::string outcome_ = "none", message_;
    ActionKind targetKind_ = ActionKind::Move;
    int turn_ = 1, actor_ = 0, cursor_ = 0, chosenMove_ = -1, inspected_ = 0;
    int potionCount_ = 0, actionIndex_ = 0, actionTick_ = 0;
    int minimumActionCompletionTick_ = 0;
    int pendingHeal_ = 0;
    int callSequenceTicks_ = 72; // Legacy fixtures; production reads the 0x57 record.
    static constexpr int callerAnnouncementTicks = 64;
    bool lastMoveHit_ = false;
    bool lastMoveSucceeded_ = false;
    BattleNarration narration_;
    std::string resultMessage_;
    std::vector<int> faintedRecipients_;
    std::vector<int> changedStatRecipients_;
    std::array<bool,4> changedHpRecipients_{};
    std::string utilityEffect_;
    int utilityEffectStart_ = -1;
    std::vector<int> utilityRecipients_;
    int faintMessageStart_ = -1;
    std::array<bool, 4> helpingHand_{};
    std::array<bool, 4> acted_{};
    std::array<CallCommand,4> defenseCommands_{};
    nlohmann::json defenseEvents_ = nlohmann::json::array();
    std::array<int, 2> reflectTurns_{};
    float lastMoveEffectiveness_ = 1.0f;
    // GC6E01 normal result script: wsCmd0F, wsCmd12(0x40), default 100% speed.
    // See docs/colosseum/SOURCE_RESULT_MESSAGE_WAIT.md; one tick is 1/60 second.
    static constexpr int resultMessageTicks = 64;
    // GC6E01 faint scripts 0x803786f4/703/712: message then wsCmd12(0x40).
    static constexpr int faintMessageTicks = 64;
    bool complete_ = false;
    std::uint32_t randomState_ = 0x4d595df4u;
};

} // namespace cyberpunk::battle
