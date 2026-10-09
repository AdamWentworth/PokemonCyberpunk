#include "game/battle/presentation/BattleDisplay.h"
#include <iostream>
#include <stdexcept>

using namespace cyberpunk::battle::presentation;
using Json = nlohmann::json;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__) + ": " #x); } while (false)

int main() try {
    BattleDisplay display;
    Json before = {{"current_action", {{"vfx_cue", "moonlight"}}},
        {"party", Json::array({{{"hp", 400}}, {{"hp", 400}}, {{"hp", 400}}, {{"hp", 400}}})}};
    auto after = before;
    after["party"][0]["hp"] = 899;
    // The step can hand off to a damage action; the executed heal still owns HP.
    after["current_action"]["vfx_cue"] = "bite";
    display.captureHealing(before, after, 180);
    CHECK(display.snapshot(after, 3)["party"][0]["display_hp"] == 400);
    auto halfway = display.snapshot(after, 3.5);
    CHECK(halfway["party"][0]["display_hp"] == 649.5);
    CHECK(halfway["party"][0]["hp"] == 649);
    CHECK(after["party"][0]["hp"] == 899);
    CHECK(display.snapshot(after, 4)["party"][0]["hp"] == 899);
    auto next = after;
    next["current_action"]["vfx_cue"] = "morning-sun";
    auto healed = next;
    healed["party"][0]["hp"] = 999;
    display.captureHealing(next, healed, 210);
    CHECK(display.snapshot(healed, 3.5)["party"][0]["display_hp"] == 649.5);
    CHECK(display.snapshot(healed, 4.5)["party"][0]["hp"] == 999);
    auto damaged = healed;
    damaged["party"][0]["hp"] = 200;
    display.captureHealing(healed, damaged, 211);
    CHECK(display.snapshot(damaged, 3.6)["party"][0]["hp"] == 200);
    // Non-healing gains appear immediately, including Potion's separate policy.
    damaged["current_action"]["vfx_cue"] = "bite";
    auto gain = damaged;
    gain["party"][0]["hp"] = 250;
    display.captureHealing(damaged, gain, 212);
    CHECK(display.snapshot(gain, 3.6)["party"][0]["hp"] == 250);
    display.reset();
    CHECK(display.snapshot(after, 3)["party"][0]["hp"] == 899);
    std::cout << "PASS executed-action healing, interruption, damage override, copy and reset\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
