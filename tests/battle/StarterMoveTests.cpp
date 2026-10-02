#include "BattleSession.h"
#include "QuickAttackTrail.h"
#include <fstream>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace cyberpunk::battle;
using nlohmann::json;
void check(bool ok, std::source_location where = std::source_location::current()) {
    if (!ok) throw std::runtime_error("Starter contract line " + std::to_string(where.line()));
}
json shipped() { std::ifstream f(CYBERPUNK_STARTER_CONFIG); return json::parse(f); }
json definition(const char* name) {
    const auto config = shipped();
    for (const auto& p : config["pokemon"])
        for (const auto& m : p["moves"]) if (m["name"] == name) return m;
    throw std::runtime_error(name);
}
json quiet() {
    auto c = shipped();
    for (auto& p : c["pokemon"]) {
        p["max_hp"] = 999; p["hp"] = 400; p["speed"] = 1;
        p["moves"] = json::array({{{"name","Wait"},{"type","normal"},
            {"category","physical"},{"power",1},{"accuracy",100},{"pp",99},{"priority",-6}}});
    }
    return c;
}
void commands(BattleSession& b, bool callFirst = false) {
    for (int n = 0; n < 2 && b.state()["screen"] == "command"; ++n) {
        if (callFirst && b.state()["actor"] == 0) { b.select(3); continue; }
        b.select(0); b.select(0);
        if (b.state()["screen"] == "target") b.select(0);
    }
    check(b.state()["screen"] == "resolving");
}
void until(BattleSession& b, int actor, int delay) {
    for (int t = 0; t < 10000; ++t) {
        const auto s = b.state();
        if (s["current_action"].is_object() && s["current_action"]["actor"] == actor &&
            s["action_delay"] == delay) return;
        check(s["screen"] == "resolving"); b.step();
    }
    check(false);
}
void finish(BattleSession& b) {
    for (int t = 0; t < 10000 && b.state()["screen"] == "resolving"; ++t) b.step();
    check(b.state()["screen"] == "command");
}
int main() try {
    const auto config = shipped();
    check(config["pokemon"][0]["moves"][1]["name"] == "Moonlight");
    check(config["pokemon"][1]["moves"][3]["name"] == "Swift");
    // Every new definition works for either player or opponent, independently
    // of species/display name, and resolves to the appropriate recipient(s).
    for (const char* name : {"Moonlight","Morning Sun","Reflect","Helping Hand","Swift","Quick Attack"}) {
        const auto* cue = findMovePresentation(name); check(cue);
        for (int actor = 0; actor < 4; ++actor) {
            auto c = quiet(); c["pokemon"][actor]["moves"][0] = definition(name);
            c["pokemon"][actor]["speed"] = 999;
            BattleSession b(c); commands(b); until(b, actor, cue->damageTick);
            auto s = b.state(); check(s["current_action"]["vfx_cue"] == std::string(cue->id));
            check(s["last_move_succeeded"] == true);
            check(s["party"][actor]["moves"][0]["pp"] == definition(name)["pp"].get<int>() - 1);
            if (cue->behavior == MoveBehavior::Heal) {
                check(s["party"][actor]["hp"] == 400);
                check(s["result_message"] == "");
                until(b, actor, cue->healTick - 1);
                check(b.state()["party"][actor]["hp"] == 400);
                b.step();
                s = b.state();
                check(s["party"][actor]["hp"] == 899);
                check(s["pending_heal"] == 0);
                b.step();
                check(b.state()["party"][actor]["hp"] == 899);
                check(s["last_move_hit"] == false);
                check(s["current_action"]["target"] == actor);
            } else if (cue->behavior == MoveBehavior::AllyBoost) {
                check(s["helping_hand"][actor ^ 1] == true);
                check(s["current_action"]["target"] == (actor ^ 1));
            } else if (cue->behavior == MoveBehavior::SideBarrier) {
                check(s["reflect_turns"][actor / 2] == 5);
                check(s["last_move_hit"] == false);
                check(s["current_action"]["targets"] == json::array({actor / 2 * 2, actor / 2 * 2 + 1}));
            } else {
                check(s["last_move_hit"] == true);
                if (cue->behavior == MoveBehavior::Spread) {
                    check(s["current_action"]["targets"].size() == 2);
                    const int first = actor < 2 ? 2 : 0;
                    check(s["party"][first]["hp"] < 400 && s["party"][first+1]["hp"] < 400);
                }
            }
            finish(b);
            const auto after = b.state();
            for (bool active : after["helping_hand"]) check(!active);
            b.reset(); check(b.state()["reflect_turns"] == json::array({0,0}));
            check(b.state()["party"][actor]["hp"] == 400);
        }
    }
    // Full-HP healing fails, spends PP, and never spawns a success phase.
    auto c = quiet(); c["pokemon"][0]["moves"][0] = definition("Moonlight");
    c["pokemon"][0]["hp"] = 999; c["pokemon"][0]["speed"] = 999;
    BattleSession full(c); commands(full); until(full,0,64);
    check(full.state()["last_move_succeeded"] == false);
    check(full.state()["result_message"] == "But it failed!");
    check(full.state()["party"][0]["moves"][0]["pp"] == 4);
    // Resetting during the opening cannot carry a queued heal into a new battle.
    c = quiet(); c["pokemon"][0]["moves"][0] = definition("Moonlight");
    c["pokemon"][0]["speed"] = 999;
    BattleSession interrupted(c); commands(interrupted); until(interrupted,0,100);
    check(interrupted.state()["pending_heal"] == 499);
    interrupted.reset();
    check(interrupted.state()["pending_heal"] == 0);
    for (int i = 0; i < 300; ++i) interrupted.step();
    check(interrupted.state()["party"][0]["hp"] == 400);
    BattleSession cancelled(c); commands(cancelled); until(cancelled,0,100);
    cancelled.abort();
    for (int i = 0; i < 300; ++i) cancelled.step();
    check(cancelled.state()["pending_heal"] == 0 && cancelled.state()["party"][0]["hp"] == 400);
    c["pokemon"][0]["moves"][0]["id"] = "moonlight";
    c["pokemon"][0]["moves"][0]["name"] = "Lunar Restore";
    BattleSession renamed(c); commands(renamed);
    until(renamed,0,findMovePresentation("moonlight")->healTick);
    check(renamed.state()["history"].back().get<std::string>().find("Lunar Restore - HEALED 499") != std::string::npos);
    c = quiet(); c["pokemon"][0]["moves"][0] = definition("Reflect");
    c["pokemon"][0]["speed"] = 999; c["pokemon"][1]["hp"] = 0;
    BattleSession soloBarrier(c); commands(soloBarrier); until(soloBarrier,0,64);
    check(soloBarrier.state()["current_action"]["targets"] == json::array({0}));
    c = quiet(); c["pokemon"][0]["moves"][0] = definition("Helping Hand");
    c["pokemon"][1]["hp"] = 0;
    BattleSession alone(c); commands(alone); until(alone,0,205);
    check(alone.state()["last_move_succeeded"] == false);
    check(alone.state()["current_action"]["targets"].empty());
    c = quiet(); c["pokemon"][0]["hp"] = 0;
    c["pokemon"][1]["moves"][0] = definition("Moonlight");
    BattleSession surviving(c); check(surviving.state()["actor"] == 1);
    commands(surviving); until(surviving,1,64);
    check(surviving.state()["last_move_succeeded"] == true);
    c = quiet(); c["pokemon"][0]["moves"][0] = definition("Helping Hand");
    c["pokemon"][1]["speed"] = 999;
    BattleSession lateHelp(c); lateHelp.select(0); lateHelp.select(0); lateHelp.select(3);
    until(lateHelp,0,205); check(lateHelp.state()["last_move_succeeded"] == false);
    // Helping Hand affects the ally's damaging action once, then expires.
    auto damageWithHelp = [](bool help) {
        auto c = quiet(); c["pokemon"][0]["moves"][0] = definition("Helping Hand");
        c["pokemon"][1]["moves"][0] = definition("Quick Attack");
        BattleSession b(c); commands(b,!help); until(b,1,findMovePresentation("quick-attack")->damageTick);
        check(b.state()["helping_hand"][1] == false);
        return 400 - b.state()["party"][2]["hp"].get<int>();
    };
    const int ordinary = damageWithHelp(false), boosted = damageWithHelp(true);
    check(boosted == static_cast<int>(ordinary * 1.5f));
    // Reflect applies on the recipient side, fails while active, expires at
    // five turn ends, and is cleared by reset.
    auto damageWithReflect = [](bool shield) {
        auto c = quiet(); c["pokemon"][0]["moves"][0] = definition("Reflect");
        c["pokemon"][0]["moves"][0]["priority"] = 5;
        c["pokemon"][0]["speed"] = 999;
        c["pokemon"][2]["moves"][0] = definition("Quick Attack");
        BattleSession b(c); commands(b,!shield); until(b,2,findMovePresentation("quick-attack")->damageTick);
        return 400 - b.state()["party"][1]["hp"].get<int>();
    };
    check(damageWithReflect(true) == static_cast<int>(damageWithReflect(false) * (2.0f/3.0f)));
    c = quiet(); c["pokemon"][0]["moves"][0] = definition("Reflect");
    BattleSession barrier(c); commands(barrier); finish(barrier);
    check(barrier.state()["reflect_turns"][0] == 4);
    commands(barrier); until(barrier,0,64);
    check(barrier.state()["last_move_succeeded"] == false); finish(barrier);
    for (int expected : {2,1,0}) { commands(barrier,true); finish(barrier); check(barrier.state()["reflect_turns"][0] == expected); }
    commands(barrier); until(barrier,0,64); check(barrier.state()["last_move_succeeded"] == true);
    // Swift bypasses accuracy, and a lone living target gets full damage.
    auto swiftDamage = [](bool single) {
        auto c = quiet(); c["pokemon"][1]["moves"][0] = definition("Swift");
        c["pokemon"][1]["moves"][0]["accuracy"] = 1;
        if (single) c["pokemon"][3]["hp"] = 0;
        BattleSession b(c); commands(b); until(b,1,223);
        check(b.state()["last_move_hit"] == true);
        return 400 - b.state()["party"][2]["hp"].get<int>();
    };
    check(swiftDamage(false) == swiftDamage(true) / 2);
    for (const double t : {0.0, 1.0, 196.0/60.0, 4.0})
        for (auto ghost : quickAttackTrail(t)) check(ghost.alpha == 0);
    for (int rate : {15,60,240}) {
        const double time = (rate * 1.6) / rate;
        const auto trail = quickAttackTrail(time);
        check(trail[0].alpha > 0 && trail[3].alpha > trail[0].alpha);
        check(std::abs(trail[0].forward - quickAttackTrail(1.6)[0].forward) < 1e-6);
        const auto* quick = findMovePresentation("quick-attack");
        const double cut = quick->cameraCutTick() / 60.0;
        // The visible attacker only advances. Recovery samples are already
        // on the recipient shot, including frames that step across the cut.
        float previous = 0;
        for (int frame = 0; frame <= rate * 4; ++frame) {
            const double seconds = double(frame) / rate;
            const float travel = quickAttackTravel(seconds);
            if (seconds < cut) check(travel + 1e-6 >= previous);
            if (travel + 1e-6 < previous) check(seconds >= cut);
            previous = travel;
        }
        check(quickAttackTravel(cut) > 1.59f);
        check(quick->cameraCutTick() < quick->damageTick);
    }
    std::cout << "Starter targeting, support, spread, PP, failures, expiry and time contracts passed\n";
    return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
