#pragma once
#include "game/battle/BattleScreen.h"
#include "game/battle/BattleSequenceTiming.h"
#include <nlohmann/json.hpp>
#include <vector>

namespace cyberpunk::battle::presentation {
// Borrows one immutable snapshot. Consume synchronously; obtain a new view after mutations.
struct UtilityEffectRequest {
    std::string id;
    int startTick=0;
    std::vector<int> recipients;
};
struct BattleRulesView {
    const nlohmann::json &document;
    const nlohmann::json &action;
    std::optional<BattleScreen> screen;
    int turn = -1, actionIndex = -1, actionTick = 0;
    int actor = -1, target = -1;
    std::vector<int> targets;
    std::vector<int> impactTargets() const {
        if(!action.contains("damage_outcomes")) return targets;
        std::vector<int> result;
        for(const auto& outcome:action.at("damage_outcomes"))
            if(outcome.at("result")=="hit") result.push_back(outcome.at("target"));
        return result;
    }
    bool hasAction = false, moveAction = false, hit = false, succeeded = false;
    std::string cue;
    std::optional<MovePresentation> move;
    std::optional<UtilityEffectRequest> utilityEffect;

    BattleRulesView(const nlohmann::json &snapshot)
        : document(snapshot),
          action(snapshot.is_null() ? snapshot : snapshot.at("current_action")) {
        if (snapshot.is_null())
            return;
        screen = battleScreenFromName(snapshot.value("screen", ""));
        turn = snapshot.value("turn", -1);
        actionIndex = snapshot.value("action_index", -1);
        actionTick = snapshot.value("action_delay", 0);
        hit = snapshot.value("last_move_hit", false);
        succeeded = snapshot.value("last_move_succeeded", false);
        hasAction = action.is_object();
        if (!hasAction)
            return;
        actor = action.value("actor", -1);
        target = action.value("target", -1);
        if (action.contains("targets"))
            targets = action.at("targets").get<std::vector<int>>();
        if(const auto effect=snapshot.find("utility_effect"); effect!=snapshot.end() && effect->is_object())
            utilityEffect=UtilityEffectRequest{effect->at("id").get<std::string>(),
                effect->at("start_tick").get<int>(),effect->at("targets").get<std::vector<int>>()};
        moveAction = action.value("kind", "") == "move";
        cue = action.value("vfx_cue", "");
        if (const auto* base = findMovePresentation(cue)) {
            move = *base;
            if (action.contains("sequence")) readMoveSequence(*move, action.at("sequence"));
        }
    }
};
} // namespace cyberpunk::battle::presentation
