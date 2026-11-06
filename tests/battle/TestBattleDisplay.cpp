#include "game/battle/presentation/BattleDisplay.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace cyberpunk::battle::presentation;
using Json = nlohmann::json;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__) + ": " #x); } while (false)

int main() try {
    BattleDisplay display;
    Json before = {{"current_action", {{"vfx_cue", "swift"}}},
        {"party", Json::array({{{"hp",70},{"max_hp",100}}, {{"hp",80},{"max_hp",100}},
                              {{"hp",10},{"max_hp",100}}, {{"hp",90},{"max_hp",100}}})}};
    auto after=before;
    after["party"][0]["hp"]=20;
    after["party"][1]["hp"]=0;
    after["party"][2]["hp"]=60;
    after["current_action"]["vfx_cue"]="bite";
    display.captureHpChanges(before,after,180);
    auto start=display.snapshot(after,3);
    CHECK(start["party"][0]["display_hp"]==70);
    CHECK(start["party"][1]["display_hp"]==80);
    CHECK(start["party"][2]["display_hp"]==10);
    auto middle=display.snapshot(after,3+25.0/60.0);
    CHECK(std::abs(middle["party"][0]["display_hp"].get<double>()-45)<1e-8);
    CHECK(std::abs(middle["party"][1]["display_hp"].get<double>()-55)<1e-8);
    CHECK(std::abs(middle["party"][2]["display_hp"].get<double>()-35)<1e-8);
    CHECK(middle["party"][3]["hp"]==90);
    CHECK(after["party"][0]["hp"]==20 && after["party"][1]["hp"]==0);
    // Repeated unchanged capture must not restart any of the four gauges.
    display.captureHpChanges(after,after,210);
    CHECK(display.snapshot(after,3+50.0/60.0)["party"][0]["hp"]==20);
    CHECK(display.snapshot(after,3+79.75/60.0)["party"][1]["hp"]==1);
    CHECK(display.snapshot(after,3+80.0/60.0)["party"][1]["hp"]==0);
    auto restored=after;
    restored["party"][0]["hp"]=40; // Potion and move healing share the HP display.
    display.captureHpChanges(after,restored,300);
    CHECK(display.snapshot(restored,5)["party"][0]["hp"]==20);
    CHECK(display.snapshot(restored,5+10.0/60.0)["party"][0]["hp"]==30);
    CHECK(display.snapshot(restored,6)["party"][0]["hp"]==40);
    display.reset();
    CHECK(display.snapshot(after,3)["party"][0]["hp"]==20);
    CHECK(display.snapshot(after,3)["party"][1]["hp"]==0);
    std::cout << "PASS damage, healing, group HP, zero boundary, redraw, unchanged capture and reset\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
