#include "game/battle/BattleSession.h"
#include "game/battle/BiteTimeline.h"
#include "game/battle/ConfusionTimeline.h"

#include <fstream>
#include <iostream>
#include <stdexcept>

using cyberpunk::battle::BattleSession;
namespace bite = cyberpunk::battle::bite;
namespace confusion = cyberpunk::battle::confusion;
using nlohmann::json;

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
json config() {
    std::ifstream file(CYBERPUNK_RULES_CONFIG);
    check(static_cast<bool>(file), "Cannot read battle config");
    return json::parse(file);
}
json state(const BattleSession& battle) { return battle.state(); }
void chooseMove(BattleSession& battle, int move, int target) {
    battle.select(0);
    check(state(battle)["screen"] == "move", "Fight must show moves");
    battle.select(move);
    check(state(battle)["screen"] == "target", "Move must ask for a target");
    battle.select(target);
}
void resolve(BattleSession& battle) {
    for (int tick = 0; tick < 10000 && state(battle)["screen"] == "resolving"; ++tick)
        battle.step();
    check(state(battle)["screen"] != "resolving", "Turn did not resolve");
}
void commandLayout() {
    BattleSession battle(config());
    const auto opening = state(battle);
    check(opening["party"][0]["portrait"] == "umbreon.png" &&
          opening["party"][1]["portrait"] == "espeon.png" &&
          opening["party"][2]["portrait"] == "zigzagoon.png" &&
          opening["party"][3]["portrait"] == "poochyena.png" &&
          opening["party"][0]["level"] == 26 &&
          opening["party"][0]["gender"] == "male" &&
          opening["party"][3]["gender"] == "female" &&
          opening["party"][0]["exp_percent"] == 70 &&
          opening["party"][1]["exp_percent"] == 40,
          "HUD needs portrait identities, gender markers, levels, and EXP progress");
    battle.navigate(2);
    check(state(battle)["cursor"] == 2, "Right should select Items");
    battle.navigate(1);
    check(state(battle)["cursor"] == 3, "Down should select Call");
    battle.navigate(-2);
    check(state(battle)["cursor"] == 1, "Left should select Pokemon");
    battle.navigate(-1);
    check(state(battle)["cursor"] == 0, "Up should select Fight");
}
void firstTurn() {
    BattleSession battle(config());
    const auto opening = state(battle);
    check(opening["screen"] == "command" && opening["party"][2]["hp"] == 52,
          "Battle must wait for a player command at full HP");
    battle.select(1);
    check(state(battle)["screen"] == "pokemon", "Pokemon menu missing");
    check(state(battle)["options"][2]["enabled"] == false, "No reserve must be explicit");
    battle.select(0);
    check(state(battle)["screen"] == "inspect", "Party inspection missing");
    check(battle.back() && battle.back(), "Back navigation failed");
    chooseMove(battle, 1, 0); // Umbreon Quick Attack targets Zigzagoon.
    check(state(battle)["actor"] == 1 && state(battle)["screen"] == "command",
          "Second active Pokemon must choose independently");
    check(state(battle)["party"][2]["hp"] == 52, "Queued action resolved too early");
    chooseMove(battle, 1, 1); // Espeon Swift targets Poochyena.
    check(state(battle)["screen"] == "resolving", "Both commands must start a turn");
    check(state(battle)["message"] == "Umbreon USED Quick Attack ON Zigzagoon",
          "Move narration must begin with the first queued action");
    battle.step();
    check(state(battle)["party"][2]["hp"] == 52, "Actions should advance on fixed ticks");
    for (int tick = 1; tick < 24; ++tick) battle.step();
    check(state(battle)["party"][2]["hp"] == 34 &&
          state(battle)["action_index"] == 0, "Damage applies once before its HP animation");
    for (int tick=24; tick<58; ++tick) battle.step();
    check(state(battle)["action_index"] == 0, "The 34-update HP change is still busy at its endpoint");
    battle.step();
    check(state(battle)["current_action"]["actor"] == 1,
          "The next queued action follows the HP completion update");
    battle.step();
    check(state(battle)["message"] == "Espeon USED Swift ON Poochyena" &&
          state(battle)["action_delay"] == 1,
          "Narration must change when the next action starts");
    resolve(battle);
    const auto after = state(battle);
    check(after["turn"] == 2 && after["screen"] == "command", "Next turn missing");
    check(after["party"][0]["moves"][1]["pp"] == 29 &&
          after["party"][1]["moves"][1]["pp"] == 19, "Move PP did not decrease");
    check(after["party"][2]["hp"] < 52 && after["party"][3]["hp"] < 55,
          "Targets must take distinct damage");
    check(after["party"][1]["hp"] < 78, "Opponent did not retaliate");
    check(after["history"].size() == 4, "Every action must appear in battle history");
    check(after["history"][0].get<std::string>().find("Umbreon USED Quick Attack") == 0,
          "Move priority must outrank Espeon's higher speed");
}
void utilityCommands() {
    auto injured = config(); injured["pokemon"][0]["hp"] = 50;
    BattleSession battle(injured);
    battle.select(3); battle.select(0); // Call Umbreon: Dodge.
    battle.select(2); // Item for Espeon.
    battle.select(0); // Potion.
    battle.select(0); // Umbreon.
    resolve(battle);
    const auto after = state(battle);
    check(after["party"][0]["accuracy_stage"] == 0, "Defense commands must not add an accuracy boost");
    check(after["potion_count"] == 1, "Potion stock must be consumed");
    check(after["history"].size() == 4, "Utility actions must take a turn");
    battle.select(2); // Item for Umbreon.
    battle.select(0); // Remaining Potion.
    battle.select(1); // Heal the damaged Espeon.
    battle.select(3); battle.select(1); // Espeon uses Block.
    resolve(battle);
    const auto second = state(battle);
    bool healed = false;
    for (const auto& entry : second["history"])
        healed |= entry.get<std::string>().find("POTION HEALED Espeon BY 20") != std::string::npos;
    check(healed && second["potion_count"] == 0,
          "Potion must restore HP and deplete stock");
    battle.reset();
    check(state(battle)["potion_count"] == 2 && state(battle)["turn"] == 1 &&
          state(battle)["party"][0]["accuracy_stage"] == 0, "Reset did not restore battle");
}
void immunityAndOutcome() {
    BattleSession battle(config());
    chooseMove(battle, 0, 0);
    chooseMove(battle, 0, 1); // Espeon Psychic into Dark immunity.
    resolve(battle);
    const auto after = state(battle);
    bool immune = false;
    for (const auto& entry : after["history"])
        immune |= entry.get<std::string>().find("NO EFFECT") != std::string::npos;
    check(immune, "Psychic immunity should be visible");
    for (int turn = 0; turn < 15 && state(battle)["screen"] != "result"; ++turn) {
        const auto s = state(battle);
        if (s["screen"] != "command") break;
        if (s["party"][0]["hp"] > 0) chooseMove(battle, 0, 0);
        if (state(battle)["screen"] == "command") chooseMove(battle, 1, 0);
        resolve(battle);
    }
    check(state(battle)["screen"] == "result", "Battle needs a result state");
    check(state(battle)["outcome"] == "victory", "Wes should win the prototype matchup");
    check(!battle.complete(), "Result must remain until Continue");
    battle.confirm();
    check(battle.complete(), "Continue must end the encounter");
}
void biteCue() {
    auto rules = config();
    rules["pokemon"][0]["speed"] = 999;
    BattleSession battle(rules);
    chooseMove(battle, 0, 0); // Umbreon Bite.
    chooseMove(battle, 0, 1); // Espeon Confusion.
    battle.step();
    auto current = state(battle);
    check(current["current_action"]["actor"] == 0 &&
          current["current_action"]["target"] == 2 &&
          current["current_action"]["move"] == "Bite" &&
          current["current_action"]["vfx_cue"] == "bite" &&
          current["action_delay"] == 1, "Bite attack cue must be structured");
    for (int tick = 1; tick < bite::damageVfxTick - 1; ++tick) battle.step();
    current = state(battle);
    check(current["action_delay"] == bite::damageVfxTick - 1 &&
          current["party"][2]["hp"] == 52,
          "Bite must let the attack effect finish before damage");
    battle.step();
    current = state(battle);
    check(current["action_delay"] == bite::damageVfxTick &&
          current["last_move_hit"] == true &&
          current["party"][2]["hp"] < 52,
          "Bite damage cue must follow a successful hit");
    for (int tick = bite::damageVfxTick; tick < bite::completionTick; ++tick) battle.step();
    current = state(battle);
    check(current["action_index"] == 1 && current["action_delay"] == 0,
          "Bite must hold resolution through both effect phases");
}
void confusionCue() {
    auto rules = config();
    rules["pokemon"][1]["speed"] = 999;
    BattleSession battle(rules);
    chooseMove(battle, 0, 0);
    chooseMove(battle, 0, 0);
    battle.step();
    auto current = state(battle);
    check(current["current_action"]["actor"] == 1 &&
          current["current_action"]["target"] == 2 &&
          current["current_action"]["move"] == "Confusion" &&
          current["current_action"]["vfx_cue"] == "confusion" &&
          current["action_delay"] == 1,
          "Espeon Confusion must own its attack cue");
    const int hp = current["party"][2]["hp"];
    for (int tick = 1; tick < confusion::damageVfxTick - 1; ++tick) battle.step();
    current = state(battle);
    check(current["action_delay"] == confusion::damageVfxTick - 1 &&
          current["party"][2]["hp"] == hp,
          "Confusion must finish attack VFX before damage");
    battle.step();
    current = state(battle);
    check(current["action_delay"] == confusion::damageVfxTick &&
          current["last_move_hit"] == true &&
          current["party"][2]["hp"] < hp,
          "Confusion damage VFX must follow its hit");
    for (int tick = confusion::damageVfxTick; tick < confusion::completionTick; ++tick)
        battle.step();
    current = state(battle);
    check(current["action_index"] == 1 && current["action_delay"] == 0,
          "Confusion must hold resolution through its damage effect");
}
void reactionCompletionHold() {
    auto rules = config();
    rules["pokemon"][1]["speed"] = 999;
    BattleSession battle(rules);
    chooseMove(battle, 0, 0);
    chooseMove(battle, 0, 0);
    for (int tick = 0; tick < confusion::damageVfxTick; ++tick) battle.step();
    const auto impact = state(battle);
    battle.deferActionCompletion(540);
    battle.deferActionCompletion(500);
    for (int tick = confusion::damageVfxTick; tick < 539; ++tick) battle.step();
    const auto held = state(battle);
    check(held["action_index"] == 0 && held["action_delay"] == 539 &&
          held["minimum_action_completion_tick"] == 540,
          "Target reaction must finish before camera/action handoff");
    check(held["party"] == impact["party"] && held["history"] == impact["history"],
          "Holding presentation must not repeat damage or consume PP");
    battle.step();
    check(state(battle)["action_index"] == 1 &&
          state(battle)["minimum_action_completion_tick"] == 0,
          "Completion hold must belong to one action");
    battle.deferActionCompletion(700);
    battle.reset();
    check(state(battle)["minimum_action_completion_tick"] == 0,
          "Battle reset must clear the reaction hold");
    bool rejected = false;
    try { battle.deferActionCompletion(100); }
    catch (const std::runtime_error&) { rejected = true; }
    check(rejected, "Command selection cannot hold an inactive action");
}

void lethalConfusionKeepsItsTarget() {
    auto rules = config();
    rules["pokemon"][1]["speed"] = 999;
    rules["pokemon"][2]["max_hp"] = 1;
    BattleSession battle(rules);
    chooseMove(battle, 0, 1); // Umbreon targets Poochyena.
    chooseMove(battle, 0, 0); // Espeon targets Zigzagoon.
    for (int tick = 0; tick < confusion::damageVfxTick; ++tick) battle.step();
    const auto hit = state(battle);
    check(hit["party"][2]["hp"] == 0 &&
          hit["current_action"]["target"] == 2 &&
          hit["current_action"]["vfx_cue"] == "confusion" &&
          hit["last_move_hit"],
          "Lethal Confusion must retain its target for damage VFX");
    for (int tick = confusion::damageVfxTick; tick < confusion::completionTick - 1;
         ++tick) battle.step();
    check(state(battle)["current_action"]["target"] == 2 &&
          state(battle)["current_action"]["vfx_cue"] == "confusion",
          "Lethal Confusion must finish its target effect before the next move");
}
void biteNarrationTransition() {
    BattleSession battle(config());
    chooseMove(battle, 0, 0); // Umbreon Bite.
    chooseMove(battle, 1, 1); // Espeon Swift acts first.
    for (int tick = 0; tick < 100; ++tick) {
        battle.step();
        const auto current = state(battle);
        if (current["current_action"].is_object() &&
            current["current_action"]["actor"] == 0 &&
            current["action_delay"] == 1) {
            check(current["message"] == "Umbreon USED Bite ON Zigzagoon" &&
                  current["current_action"]["vfx_cue"] == "bite" &&
                  current["last_move_hit"] == false &&
                  current["party"][2]["hp"] == 52,
                  "Bite attack must announce Umbreon before its VFX and damage");
            return;
        }
    }
    check(false, "Umbreon Bite did not follow Espeon's action");
}
void sharedMoveCues() {
    // The same move owns timing and PP consumption on every slot and name.
    for (const auto& cue : cyberpunk::battle::movePresentations) {
        // Historical Bite/Confusion fixture. StarterMoveTests covers all six
        // additional definitions with their actual support/spread semantics.
        if (cue.id != "bite" && cue.id != "confusion") continue;
        for (int actor = 0; actor < 4; ++actor) {
            auto rules = config();
            const auto move = rules["pokemon"][cue.id == "bite" ? 0 : 1]["moves"][0];
            rules["pokemon"][actor]["moves"][0] = move;
            rules["pokemon"][actor]["name"] = "Shared move user";
            rules["pokemon"][actor]["speed"] = 999;
            // Confusion needs a non-Dark target to exercise successful damage.
            for (auto& pokemon : rules["pokemon"]) pokemon["type"] = "normal";
            BattleSession battle(rules);
            chooseMove(battle, 0, 0);
            chooseMove(battle, 0, 0);
            const auto opening = state(battle);
            const int target = actor < 2 ? 2 : 1;
            const int hp = opening["party"][target]["hp"];
            const int pp = opening["party"][actor]["moves"][0]["pp"];
            for (int tick = 0; tick < cue.damageTick - 1; ++tick) battle.step();
            auto current = state(battle);
            check(current["current_action"]["actor"] == actor &&
                  current["current_action"]["target"] == target &&
                  current["current_action"]["vfx_cue"] == std::string(cue.id) &&
                  current["party"][target]["hp"] == hp,
                  "A move must select the same cue for every caster and side");
            battle.step();
            current = state(battle);
            check(current["last_move_hit"] && current["party"][target]["hp"] < hp &&
                  current["party"][actor]["moves"][0]["pp"] == pp - 1,
                  "Shared move damage and PP must execute once at the impact cue");
            const auto hit = current;
            for (int tick = cue.damageTick; tick < cue.completionTick - 1; ++tick)
                battle.step();
            current = state(battle);
            check(current["action_index"] == 0 && current["party"] == hit["party"] &&
                  current["history"] == hit["history"],
                  "Every caster must finish the shared effect without repeating damage");
            battle.step();
            check(state(battle)["action_index"] == 1,
                  "Every caster must hand off after the shared completion time");
        }
    }
}
void sharedMoveMissAndImmunity() {
    for (bool immune : {false, true}) {
        auto rules = config();
        rules["pokemon"][3]["speed"] = 999;
        rules["pokemon"][3]["moves"][0] = rules["pokemon"][immune ? 1 : 0]["moves"][0];
        if (immune) rules["pokemon"][1]["type"] = "dark";
        else rules["pokemon"][3]["moves"][0]["accuracy"] = 1;
        BattleSession battle(rules);
        chooseMove(battle, 0, 0);
        chooseMove(battle, 1, 0);
        const auto* cue = cyberpunk::battle::findMovePresentation(immune ? "confusion" : "bite");
        for (int tick = 0; tick < cue->damageTick; ++tick) battle.step();
        const auto current = state(battle);
        check(!current["last_move_hit"].get<bool>() && current["party"][1]["hp"] == 78 &&
              current["current_action"]["vfx_cue"] == std::string(cue->id) &&
              current["party"][3]["moves"][0]["pp"] == 24,
              "A shared move miss/immunity must consume PP without a damage effect");
        check(current["message"].get<std::string>().find(immune ? "NO EFFECT" : "MISSED") != std::string::npos,
              "Shared move failure must preserve its outcome narration");
        check(current["effectiveness_message"] == "",
              "Misses and immunities must not announce a damaging type matchup");
        battle.reset();
        check(state(battle)["turn"] == 1 && state(battle)["party"][3]["moves"][0]["pp"] == 25 &&
              !state(battle)["last_move_hit"].get<bool>(),
              "Reset must clear shared move state and restore PP");
    }
}
void opponentBiteUsesSharedCue() {
    auto rules = config();
    rules["pokemon"][3]["speed"] = 999;
    BattleSession battle(rules);
    chooseMove(battle, 0, 0);
    chooseMove(battle, 1, 1);
    battle.step();
    const auto current = state(battle);
    check(current["current_action"]["actor"] == 3 &&
          current["current_action"]["vfx_cue"] == "bite" &&
          current["message"] == "Poochyena USED Bite ON Espeon",
          "Poochyena must use the global Bite sequence against the actual target");
}
void effectivenessNarration() {
    for (bool sharedCue : {true, false}) {
        for (int actor : {0, 3}) {
            for (const std::string targetType : {"psychic", "dark", "normal"}) {
                auto rules = config();
                const int target = actor == 0 ? 2 : 1;
                rules["pokemon"][actor]["speed"] = 999;
                rules["pokemon"][target]["type"] = targetType;
                rules["pokemon"][target]["max_hp"] = 999; // Nonlethal close; knockout is tested below.
                rules["pokemon"][target]["hp"] = 999;
                if (!sharedCue) rules["pokemon"][actor]["moves"][0]["name"] = "Other Dark move";
                BattleSession battle(rules);
                chooseMove(battle, 0, 0);
                chooseMove(battle, 1, 1);
                const int impact = sharedCue ? bite::damageVfxTick : 24;
                for (int tick = 0; tick < impact - 1; ++tick) battle.step();
                check(state(battle)["effectiveness_message"] == "",
                      "Effectiveness must not appear before the move hits");
                battle.step();
                const auto hit = state(battle);
                const float multiplier = targetType == "psychic" ? 2.0f :
                                         targetType == "dark" ? .5f : 1.0f;
                const std::string expected = multiplier > 1 ? "It's super effective!" :
                    multiplier < 1 ? "It's not very effective..." : "";
                check(hit["last_move_effectiveness"] == multiplier &&
                      hit["effectiveness_message"] == expected,
                      "Either side's move must announce its resolved type matchup");
                if (multiplier != 1) {
                    for (int tick = 0; tick < 63; ++tick) battle.step();
                    const auto held = state(battle);
                    check(held["action_index"] == 0 && held["effectiveness_message"] == expected &&
                          held["party"] == hit["party"] && held["history"] == hit["history"],
                          "Result text must remain readable without repeating damage or PP use");
                    battle.step(); // Original result script closes after 0x40 ticks at 100%.
                    const auto closed = state(battle);
                    check(closed["effectiveness_message"] == "",
                          "The result window must close at 64 ticks even while the move is busy");
                    if (sharedCue) {
                        check(closed["action_index"] == 0 && !closed["message_visible"].get<bool>() &&
                              closed["party"] == hit["party"] && closed["history"] == hit["history"],
                              "Closing a message must not repeat damage or restore the move announcement");
                    } else {
                        check(closed["action_index"] == 1 && closed["message_visible"].get<bool>(),
                              "A short move must finish at the result wait boundary");
                    }
                    for (int tick = 0; tick < 1000 && state(battle)["action_index"] == 0; ++tick)
                        battle.step();
                    check(state(battle)["action_index"] == 1 &&
                          state(battle)["effectiveness_message"] == "",
                          "Effectiveness must not leak into the next action");
                    battle.step();
                    check(state(battle)["effectiveness_message"] == "" &&
                          state(battle)["last_move_effectiveness"] == 1.0f,
                          "A new announcement must clear the previous matchup");
                }
                battle.reset();
                check(state(battle)["effectiveness_message"] == "" &&
                      state(battle)["last_move_effectiveness"] == 1.0f,
                      "Reset must clear effectiveness narration");
            }
        }
    }
    for (bool sharedCue : {true, false}) {
        auto rules = config();
        rules["pokemon"][3]["speed"] = 999;
        rules["pokemon"][1]["max_hp"] = 1;
        if (!sharedCue) rules["pokemon"][3]["moves"][0]["name"] = "Other Dark move";
        BattleSession battle(rules);
        chooseMove(battle, 0, 0);
        chooseMove(battle, 1, 1);
        const int impact = sharedCue ? bite::damageVfxTick : 24;
        for (int tick = 0; tick < impact + 63; ++tick) battle.step();
        check(state(battle)["party"][1]["hp"] == 0 &&
              state(battle)["effectiveness_message"] == "It's super effective!",
              "A knockout must announce effectiveness before fainting");
        battle.step();
        check(state(battle)["action_index"] == 0 &&
              state(battle)["effectiveness_message"] == "" &&
              state(battle)["message_visible"].get<bool>() &&
              state(battle)["result_message"] == "Espeon fainted!",
              "Faint narration must follow the effectiveness hold");
        for (int tick = 0; tick < 63; ++tick) battle.step();
        check(state(battle)["action_index"] == 0,
              "A short move must also leave time to read the faint announcement");
        battle.step();
        if (!sharedCue)
            check(state(battle)["action_index"] == 1,
                  "The source 64-tick faint window must finish after the effectiveness window");
    }
}
void biteRetargetsLivingOpponent() {
    auto rules = config();
    rules["pokemon"][2]["max_hp"] = 1;
    BattleSession battle(rules);
    chooseMove(battle, 0, 0); // Umbreon targets Zigzagoon.
    chooseMove(battle, 1, 0); // Faster Espeon's Swift knocks it out first.
    for (int tick = 0; tick < 126; ++tick) battle.step();
    const auto current = state(battle);
    check(current["party"][2]["hp"] == 0 &&
          current["current_action"]["actor"] == 0 &&
          current["current_action"]["target"] == 3 &&
          current["current_action"]["vfx_cue"] == "bite" &&
          current["message"] == "Umbreon USED Bite ON Poochyena",
          "Bite's cue and narration must follow the live target");
}
void lethalBiteKeepsItsTargetAndCue() {
    auto rules = config();
    rules["pokemon"][0]["speed"] = 999;
    rules["pokemon"][2]["max_hp"] = 1;
    BattleSession battle(rules);
    chooseMove(battle, 0, 0);
    chooseMove(battle, 1, 1); // Espeon targets Poochyena after Bite.
    for (int tick = 0; tick < bite::damageVfxTick; ++tick) battle.step();
    auto current = state(battle);
    check(current["party"][2]["hp"] == 0 &&
          current["current_action"]["actor"] == 0 &&
          current["current_action"]["target"] == 2 &&
          current["current_action"]["vfx_cue"] == "bite" &&
          current["last_move_hit"] == true,
          "Lethal Bite must keep its defeated target for the damage VFX");
    for (int tick = bite::damageVfxTick; tick < 240; ++tick) battle.step();
    current = state(battle);
    check(current["current_action"]["target"] == 2 &&
          current["current_action"]["vfx_cue"] == "bite" &&
          current["action_delay"] == 240,
          "Lethal Bite must hold its target through the effect and faint");
}
void lethalBiteFinishesBeforeVictory() {
    auto rules = config();
    rules["pokemon"][1]["speed"] = 999;
    rules["pokemon"][2]["max_hp"] = 1;
    rules["pokemon"][3]["max_hp"] = 1;
    BattleSession battle(rules);
    chooseMove(battle, 0, 0); // Bite will hit the last surviving opponent.
    chooseMove(battle, 1, 1); // Espeon removes Poochyena first.
    for (int tick = 0; tick < 125 + bite::damageVfxTick; ++tick) battle.step();
    const auto hit = state(battle);
    check(hit["party"][2]["hp"] == 0 && hit["party"][3]["hp"] == 0 &&
          hit["screen"] == "resolving" &&
          hit["current_action"]["target"] == 2 &&
          hit["current_action"]["vfx_cue"] == "bite" &&
          hit["last_move_hit"] == true,
          "A final knockout must preserve Bite's damage phase before victory");
    resolve(battle);
    check(state(battle)["screen"] == "result" &&
          state(battle)["outcome"] == "victory",
          "Victory must follow the completed lethal Bite sequence");
}
void hpCompletionBoundaries() {
    for (int initialHp : {100, 1}) {
        auto rules=config();
        rules["pokemon"][0]["speed"]=999;
        rules["pokemon"][0]["attack"]=999;
        rules["pokemon"][0]["moves"][0]["name"]="HP wait fixture";
        rules["pokemon"][2]["max_hp"]=100;
        rules["pokemon"][2]["hp"]=initialHp;
        rules["pokemon"][2]["defense"]=1;
        BattleSession battle(rules);
        chooseMove(battle,0,0);
        chooseMove(battle,1,1);
        for (int tick=0; tick<24; ++tick) battle.step();
        const auto hit=state(battle);
        check(hit["party"][2]["hp"]==0 && hit["action_index"]==0,
              "A short lethal action must own its newly started HP change");
        // A full bar takes 100 menu updates; one percent takes one.
        for (int tick=0; tick<initialHp; ++tick) battle.step();
        check(state(battle)["action_index"]==0 && state(battle)["party"]==hit["party"] &&
              state(battle)["history"]==hit["history"],
              "Endpoint remains busy without duplicating damage, PP or history");
        // A short HP change can finish before the independent faint-message wait.
        const int finish=std::max(initialHp+1,64);
        for(int tick=initialHp;tick<finish;++tick) battle.step();
        check(state(battle)["action_index"]==1, "HP and faint-message waits must both finish");
        battle.reset();
        check(state(battle)["minimum_action_completion_tick"]==0,
              "Reset must clear the HP completion wait");
    }
    auto rules=config();
    rules["pokemon"][0]["hp"]=50;
    BattleSession potion(rules);
    potion.select(2); // Open Items before queueing the Potion.
    potion.queuePotion(0);
    potion.select(3); potion.select(0);
    for (int tick=0;tick<64;++tick) potion.step();
    const auto healed=state(potion);
    check(healed["party"][0]["hp"]==70 && healed["potion_count"]==1,
          "Potion applies its healing and stock cost once");
    for (int tick=0;tick<21;++tick) potion.step();
    check(state(potion)["action_index"]==0 && state(potion)["party"]==healed["party"],
          "Potion waits for the source 21-update HP change");
    potion.step();
    check(state(potion)["action_index"]==0 && state(potion)["party"]==healed["party"] &&
          state(potion)["message_kind"]=="result",
          "Potion HP endpoint must not close its still-active result window");
    for (int tick=86;tick<127;++tick) potion.step();
    check(state(potion)["message_visible"], "Potion result lasts through tick 127");
    potion.step();
    check(state(potion)["action_index"]==1 && state(potion)["action_delay"]==0 &&
          state(potion)["message_kind"]=="announcement",
          "Potion releases at result close and announces the next actor without stale text");
}

void callerStages() {
    auto c=config(); c["pokemon"][0]["speed"]=999;
    BattleSession call(c); call.select(3); call.select(0); call.select(3); call.select(0);
    auto s=call.state();
    check(s["current_action"]["caller"]["effect"]==136,"Call must wait for the trainer's 72-tick sequence");
    for(int i=0;i<4;++i) check(!s["party"][i]["status_requested"],"Call announcement has no Pokemon status request");
    for(int tick=0;tick<63;++tick)call.step();
    check(call.state()["message_start"]==0,"Call announcement must last 64 ticks");
    call.step(); s=call.state();
    check(s["message_lines"][0]=="UMBREON, DODGE!" && s["message_start"]==64 && s["message_end"]==136,
        "Call must show the shouted name during the trainer sequence");
    check(s["party"][0]["status_requested"] && !s["party"][1]["status_requested"],"Call opens only the called actor");
    for(int tick=64;tick<135;++tick)call.step();
    check(call.state()["party"][0]["defense_command"]=="none","Call gameplay cannot run before the response");
    call.step(); s=call.state();
    check(s["message_kind"]=="result" && s["message_start"]==136 && s["message_end"]==208 &&
        s["party"][0]["accuracy_stage"]==0 && s["party"][0]["defense_command"]=="dodge",
        "Call response owns the defense effect and source sequence wait");
    for(int tick=136;tick<207;++tick)call.step();
    check(call.state()["action_index"]==0 && call.state()["history"]==s["history"],"Call must not repeat while waiting");
    call.step(); check(call.state()["action_index"]==1 && call.state()["action_delay"]==0,"Call releases only after its response");
    call.abort();check(call.state()["party"][0]["defense_command"]=="none" && !call.state()["party"][0].contains("status_requested"),"Abort clears caller HUD ownership");
    call.reset();check(call.state()["message_kind"]=="none","Reset clears queued Call narration");

    c["pokemon"][1]["hp"]=30;
    BattleSession potion(c);potion.select(2);potion.queuePotion(1);potion.select(3); potion.select(0);
    s=potion.state();
    check(!s["party"][0]["status_requested"] && s["party"][1]["status_requested"],"Potion panel belongs to recipient, not command actor");
    for(int tick=0;tick<63;++tick)potion.step();
    check(potion.state()["party"][1]["hp"]==30 && potion.state()["potion_count"]==c["potion_count"],"Potion must not heal or consume early");
    potion.step();s=potion.state();
    check(s["party"][1]["hp"]==50 && s["message_start"]==64 && s["message_end"]==128,"Potion healing follows announcement close");
    check(s["utility_effect"]==json({{"id","item-recovery"},{"start_tick",64},{"targets",json::array({1})}}),
          "Recovery resource must start on Potion's recipient exactly with source HP query");
}

void callMenu() {
    BattleSession b(config()); const auto initial=b.state();
    b.select(3); auto s=b.state();
    check(s["screen"]=="call" && s["actor"]==0 && s["turn"]==1 && s["history"].empty(),
          "Opening Call must not queue an action");
    check(s["party"]==initial["party"] && s["potion_count"]==initial["potion_count"],
          "Opening Call must not spend PP or items");
    check(s["options"].size()==4 && s["options"][0]["label"]=="DODGE" &&
          s["options"][1]["label"]=="BLOCK" && s["options"][2]["label"]=="FOCUS" &&
          s["options"][2]["enabled"].get<bool>(), "Focus must be available to ordinary Pokemon");
    b.navigate(2);
    check(b.state()["call_help_lines"][1]=="Raises accuracy one stage.",
          "Focus must explain its accuracy benefit");
    b.navigate(1); b.confirm();
    check(b.state()["screen"]=="command" && b.state()["party"]==initial["party"],
          "Back must leave Call without a cost");
    b.select(3); check(b.back() && b.state()["screen"]=="command", "Cancel must close Call");
    b.select(3); b.navigate(1); b.confirm();
    check(b.state()["actor"]==1 && b.state()["screen"]=="command", "Block queues only its own actor");
    b.select(3); b.select(0);
    check(b.state()["screen"]=="resolving", "Both defensive commands must start the turn");
    resolve(b);
    const auto after=b.state();
    for(int slot=0;slot<2;++slot) {
        check(after["party"][slot]["moves"]==initial["party"][slot]["moves"], "Call consumes no move PP");
        check(after["party"][slot]["defense_command"]=="none", "Defense ends with the turn");
    }
    check(after["turn"]==2 && after["history"].size()==4, "Defense uses one action in the shared turn");

}

void defeat() {
    auto rules = config();
    for (int index = 0; index < 2; ++index) {
        rules["pokemon"][index]["max_hp"] = 1;
        rules["pokemon"][index]["speed"] = 1;
    }
    BattleSession battle(rules);
    chooseMove(battle, 0, 0);
    chooseMove(battle, 1, 0);
    resolve(battle);
    check(state(battle)["screen"] == "result" && state(battle)["outcome"] == "defeat",
          "Both fainted allies must lose the battle");
    check(!battle.complete(), "Defeat must wait for Continue");
    check(battle.back() && battle.complete() && state(battle)["outcome"] == "defeat",
          "B must leave a result without changing the outcome");
}
} // namespace

int main() {
    try { callMenu(); callerStages(); hpCompletionBoundaries(); commandLayout(); firstTurn(); utilityCommands(); biteCue(); confusionCue();
          lethalConfusionKeepsItsTarget(); reactionCompletionHold();
          biteNarrationTransition(); opponentBiteUsesSharedCue(); sharedMoveCues(); sharedMoveMissAndImmunity();
          effectivenessNarration();
          biteRetargetsLivingOpponent(); lethalBiteKeepsItsTargetAndCue();
          lethalBiteFinishesBeforeVictory();
          immunityAndOutcome(); defeat();
          std::cout << "Cyberpunk battle rules PASS\n"; return 0; }
    catch (const std::exception& e) {
        std::cerr << "Cyberpunk battle rules FAIL: " << e.what() << '\n'; return 1;
    }
}
