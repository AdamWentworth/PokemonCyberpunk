#include "BattleSession.h"
#include "BiteTimeline.h"
#include "ConfusionTimeline.h"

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
    for (int tick = 0; tick < 1200 && state(battle)["screen"] == "resolving"; ++tick)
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
    check(state(battle)["current_action"]["actor"] == 1,
          "The next queued action must become current after execution");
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
    BattleSession battle(config());
    battle.select(3); // Call Umbreon.
    battle.select(2); // Item for Espeon.
    battle.select(0); // Potion.
    battle.select(0); // Umbreon.
    resolve(battle);
    const auto after = state(battle);
    check(after["party"][0]["accuracy_stage"] == 1, "Call must affect accuracy");
    check(after["potion_count"] == 1, "Potion stock must be consumed");
    check(after["history"].size() == 4, "Utility actions must take a turn");
    battle.select(2); // Item for Umbreon.
    battle.select(0); // Remaining Potion.
    battle.select(1); // Heal the damaged Espeon.
    battle.select(3); // Espeon uses Call.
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
void opponentBiteHasNoUmbreonCue() {
    BattleSession battle(config());
    chooseMove(battle, 0, 0); // Umbreon Bite.
    chooseMove(battle, 1, 1); // Espeon Swift.
    for (int tick = 0; tick < 700; ++tick) {
        battle.step();
        const auto current = state(battle);
        if (current["current_action"].is_object() &&
            current["current_action"]["actor"] == 3 &&
            current["action_delay"] == 1) {
            check(current["current_action"]["move"] == "Bite" &&
                  current["current_action"]["vfx_cue"] == "" &&
                  current["message"] == "Poochyena USED Bite ON Espeon",
                  "Opponent Bite must not trigger Umbreon's effect");
            for (int remaining = 1; remaining < 24; ++remaining) battle.step();
            check(state(battle)["screen"] == "command" &&
                  state(battle)["turn"] == 2,
                  "Opponent Bite must use the regular move timeline");
            return;
        }
    }
    check(false, "Poochyena Bite did not follow the player moves");
}
void biteRetargetsLivingOpponent() {
    auto rules = config();
    rules["pokemon"][2]["max_hp"] = 1;
    BattleSession battle(rules);
    chooseMove(battle, 0, 0); // Umbreon targets Zigzagoon.
    chooseMove(battle, 1, 0); // Faster Espeon's Swift knocks it out first.
    for (int tick = 0; tick < 25; ++tick) battle.step();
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
    for (int tick = 0; tick < 24 + bite::damageVfxTick; ++tick) battle.step();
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
    try { commandLayout(); firstTurn(); utilityCommands(); biteCue(); confusionCue();
          lethalConfusionKeepsItsTarget(); reactionCompletionHold();
          biteNarrationTransition(); opponentBiteHasNoUmbreonCue();
          biteRetargetsLivingOpponent(); lethalBiteKeepsItsTargetAndCue();
          lethalBiteFinishesBeforeVictory();
          immunityAndOutcome(); defeat();
          std::cout << "Cyberpunk battle rules PASS\n"; return 0; }
    catch (const std::exception& e) {
        std::cerr << "Cyberpunk battle rules FAIL: " << e.what() << '\n'; return 1;
    }
}
