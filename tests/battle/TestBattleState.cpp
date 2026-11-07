#define SDL_MAIN_HANDLED
#include "game/battle/BattleRulesPlugin.h"
#include "game/battle/BattleSession.h"
#include "game/battle/presentation/BattleRulesView.h"
#include <SDL.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>

using namespace cyberpunk::battle;
using cyberpunk::battle::presentation::BattleRulesView;
using Json = nlohmann::json;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x))                                                                                  \
            throw std::runtime_error(std::to_string(__LINE__) + ": " #x);                          \
    } while (false)

struct Provider {
    void *library = nullptr;
    BattleRulesPluginApi api{};
    ~Provider() {
        if (api.context)
            api.destroy(api.context);
        if (library)
            SDL_UnloadObject(library);
    }
};

int main(int argc, char **argv) try {
    CHECK(argc == 3 || argc == 4);
    const auto config = Json::parse(std::ifstream(argv[1]));
    BattleSession current(config);
    Provider baseline;
    if (argc == 4) {
        baseline.library = SDL_LoadObject(argv[3]);
        CHECK(baseline.library);
        const auto create = reinterpret_cast<CreateBattleRulesPlugin>(
            SDL_LoadFunction(baseline.library, "phlosionBattleRulesPluginCreate"));
        CHECK(create && create(battleRulesPluginAbi, argv[1], &baseline.api));
    }
    auto compare = [&] {
        const auto state = current.state();
        if (baseline.api.context) {
            CHECK(!*baseline.api.lastError(baseline.api.context));
            CHECK(Json::parse(baseline.api.stateJson(baseline.api.context)) == state);
            CHECK(baseline.api.complete(baseline.api.context) == current.complete());
        }
        return state;
    };
    std::set<std::string> screens;
    std::vector<Json> trace;
    auto sample = [&] {
        auto state = compare();
        screens.insert(state["screen"]);
        trace.push_back(std::move(state));
    };
    auto select = [&](int index) {
        current.select(index);
        if (baseline.api.context)
            baseline.api.select(baseline.api.context, index);
        sample();
    };
    auto back = [&] {
        const bool result = current.back();
        if (baseline.api.context)
            CHECK(baseline.api.back(baseline.api.context) == result);
        sample();
    };
    auto walk = [&] {
        trace.clear();
        sample();
        for (int delta : {2, 1, -2, -1}) {
            current.navigate(delta);
            if (baseline.api.context)
                baseline.api.navigate(baseline.api.context, delta);
            sample();
        }
        select(1);
        select(0);
        back();
        back(); // Party and inspection round trip.
        select(2);
        select(0);
        back();
        back(); // Item and recipient round trip.
        select(3); back(); // Call submenu, without queueing.
        while (current.state()["screen"] == "command") {
            select(0);
            select(0);
            if (current.state()["screen"] == "target")
                select(0);
        }
        int steps = 0;
        while (current.state()["screen"] == "resolving") {
            CHECK(++steps < 20000);
            current.step();
            if (baseline.api.context)
                baseline.api.step(baseline.api.context);
            sample();
            if (current.state()["action_delay"] == 16) {
                current.deferActionCompletion(600);
                if (baseline.api.context)
                    baseline.api.deferActionCompletion(baseline.api.context, 600);
                sample();
            }
        }
        current.abort();
        if (baseline.api.context)
            baseline.api.abort(baseline.api.context);
        sample();
        current.confirm();
        if (baseline.api.context)
            baseline.api.confirm(baseline.api.context);
        sample();
        CHECK(current.complete());
        return trace;
    };
    const auto first = walk();
    current.reset();
    if (baseline.api.context)
        baseline.api.reset(baseline.api.context);
    CHECK(walk() == first);
    CHECK(screens.size() == 9);
    for (const auto &name : screens) {
        const auto screen = battleScreenFromName(name);
        CHECK(screen && name == battleScreenName(*screen));
    }
    CHECK(!battleScreenFromName("unknown") && !battleScreenFromName(""));
    bool rejected = false;
    try {
        battleScreenName(static_cast<BattleScreen>(99));
    } catch (const std::exception &) {
        rejected = true;
    }
    CHECK(rejected);

    Json state = first.front();
    state["screen"] = "resolving";
    state["action_delay"] = 161;
    state["current_action"] = {
        {"actor", 0}, {"target", 2}, {"targets", {2}}, {"kind", "move"}, {"vfx_cue", "bite"}};
    state["last_move_hit"] = true;
    state["last_move_succeeded"] = true;
    const Json beforeDocument = state;
    const BattleRulesView before(beforeDocument);
    state["action_index"] = 1;
    state["action_delay"] = 0;
    state["current_action"]["vfx_cue"] = "confusion";
    state["current_action"]["actor"] = 1;
    const BattleRulesView after(state);
    CHECK(before.screen == BattleScreen::Resolving && before.move && before.move->id == "bite");
    CHECK(before.actor == 0 && before.target == 2 && before.targets == std::vector<int>{2});
    CHECK(before.actionTick == 161 && before.hit && before.succeeded && before.moveAction);
    CHECK(before.actionIndex != after.actionIndex && after.actionTick == 0 && after.actor == 1);
    CHECK(after.move && after.move->id == "confusion" && before.cue == "bite");
    const Json empty;
    const BattleRulesView scripted(empty);
    CHECK(!scripted.hasAction && !scripted.screen && !scripted.move);
    std::filesystem::create_directories(argv[2]);
    std::ofstream output(std::filesystem::path(argv[2]) / "rules-states.jsonl");
    for (const auto &sample : first)
        output << sample.dump() << '\n';
    CHECK(output.good());
    std::cout << "Passed all nine screens, " << first.size()
              << " ordered states, reset determinism and snapshot handoff";
    if (baseline.api.context)
        std::cout << "; every state matches the captured P5 provider";
    std::cout << '\n';
    return 0;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
