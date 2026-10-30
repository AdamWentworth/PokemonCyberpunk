#define SDL_MAIN_HANDLED
#include "game/battle/presentation/BattlePluginResources.h"
#include <SDL.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using cyberpunk::battle::presentation::BattlePluginResources;
namespace fs = std::filesystem;
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(std::to_string(__LINE__) + ": " #condition); } while (false)

namespace {
template <typename Fn> void fails(Fn fn) {
    try { fn(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error("Expected plugin load to fail");
}
void clearLog(const fs::path& path) { std::ofstream file(path, std::ios::trunc); CHECK(file.good()); }
void events(const fs::path& path, std::initializer_list<const char*> expected) {
    std::ifstream file(path);
    std::vector<std::string> actual;
    for (std::string line; std::getline(file, line);) actual.push_back(line);
    const std::vector<std::string> wanted(expected.begin(), expected.end());
    if (actual != wanted) {
        for (const auto& line : actual) std::cerr << line << '\n';
        throw std::runtime_error("Plugin context/unload order mismatch");
    }
}
// A later failure during an owning object's construction must unwind providers,
// even though that object's destructor is never called.
struct InterruptedBattle {
    cyberpunk::battle::presentation::BattlePluginResources plugins;
    InterruptedBattle(const std::string& path, bool afterRules) {
        plugins.loadModel(path);
        if (afterRules) plugins.loadRules(path, "valid");
        throw std::runtime_error("Later battle asset failed");
    }
};
} // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 4);
    const std::string plugin = fs::absolute(argv[1]).string();
    const std::string missingEntry = fs::absolute(argv[2]).string();
    const auto log = fs::absolute(argv[3]);
    fs::create_directories(log.parent_path());
    CHECK(SDL_setenv("CYBERPUNK_PLUGIN_TEST_LOG", log.string().c_str(), 1) == 0);
    CHECK(SDL_setenv("CYBERPUNK_PLUGIN_TEST_MODE", "valid", 1) == 0);
    clearLog(log);
    {
        cyberpunk::battle::presentation::BattlePluginResources plugins;
        fails([&] { plugins.loadModel(plugin + ".absent"); });
        fails([&] { plugins.loadRules(plugin + ".absent", "valid"); });
        CHECK(!plugins.model().context && !plugins.rules().context);
    }
    events(log, {});
    for (bool model : {true, false}) {
        clearLog(log);
        cyberpunk::battle::presentation::BattlePluginResources plugins;
        fails([&] { if (model) plugins.loadModel(missingEntry); else plugins.loadRules(missingEntry, "valid"); });
        events(log, {"load", "unload"});
        CHECK(!plugins.model().context && !plugins.rules().context);
    }
    for (const char* behavior : {"reject", "bad-abi", "bad-size", "missing-render", "missing-pose", "missing-collection"}) {
        clearLog(log);
        CHECK(SDL_setenv("CYBERPUNK_PLUGIN_TEST_MODE", behavior, 1) == 0);
        cyberpunk::battle::presentation::BattlePluginResources plugins;
        fails([&] { plugins.loadModel(plugin); });
        CHECK(!plugins.model().context);
        events(log, {"load", "model-create", "model-destroy", "unload"});
        CHECK(SDL_setenv("CYBERPUNK_PLUGIN_TEST_MODE", "valid", 1) == 0);
        plugins.loadModel(plugin); // A rejected load leaves a usable owner.
        CHECK(plugins.model().render(plugins.model().context, nullptr));
        plugins.clear(); plugins.clear();
        events(log, {"load", "model-create", "model-destroy", "unload",
            "load", "model-create", "model-destroy", "unload"});
    }
    for (const char* behavior : {"reject", "bad-abi", "bad-size", "missing-step", "missing-potion"}) {
        clearLog(log);
        {
            cyberpunk::battle::presentation::BattlePluginResources plugins;
            plugins.loadModel(plugin);
            fails([&] { plugins.loadRules(plugin, behavior); });
            CHECK(!plugins.rules().context && plugins.model().context);
            events(log, {"load", "model-create", "rules-create", "rules-destroy"});
            plugins.loadRules(plugin, "valid");
            CHECK(std::string(plugins.rules().stateJson(plugins.rules().context)) == "{}");
            fails([&] { plugins.loadRules(plugin, "valid"); });
            fails([&] { plugins.loadModel(plugin); });
        }
        events(log, {"load", "model-create", "rules-create", "rules-destroy",
            "rules-create", "rules-destroy", "model-destroy", "unload"});
    }
    for (bool afterRules : {false, true}) {
        clearLog(log);
        fails([&] { InterruptedBattle battle(plugin, afterRules); });
        if (afterRules) events(log, {"load", "model-create", "rules-create", "rules-destroy", "model-destroy", "unload"});
        else events(log, {"load", "model-create", "model-destroy", "unload"});
    }
    std::cout << "Battle provider load, rejection, retry, context lifetime and constructor unwind contracts passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
