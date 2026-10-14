#define SDL_MAIN_HANDLED
#include "game/battle/BattleEncounter.h"
#include "game/field/ExplorationSession.h"
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace cyberpunk::battle;
using namespace cyberpunk::field;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)

void environment(const char* name, const std::string& value) {
#if defined(_WIN32)
    CHECK(_putenv_s(name, value.c_str()) == 0);
#else
    CHECK(setenv(name, value.c_str(), 1) == 0);
#endif
}

int main(int argc, char** argv) {
    try {
        CHECK(argc == 5);
        CHECK(SDL_Init(SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER) == 0);
        const std::filesystem::path depot(argv[1]), project(argv[2]), output(argv[3]);
        std::filesystem::create_directories(output);
        std::ifstream input(project / "config/scenes/outskirt_overworld_preview.json");
        auto scene = nlohmann::json::parse(input);
        scene["wes_spawn"] = {-3.5, .9, 3.0};
        const auto scenePath = output / "near-willie.json";
        { std::ofstream stream(scenePath); stream << scene.dump(); }
        for (const char* name : {"PHLOSION_BATTLE_SCENE_JSON", "PHLOSION_BATTLE_RULES_PLUGIN",
             "PHLOSION_BATTLE_RULES_JSON", "PHLOSION_BATTLE_VFX_PLUGIN", "PHLOSION_OUTSKIRT_STORY_JSON",
             "PHLOSION_OUTSKIRT_INTERIOR_JSON", "PHLOSION_FIELD_PROFILE_JSON"}) environment(name, "");
        environment("PHLOSION_OUTSKIRT_ENVIRONMENT_GLB", (depot / "OutskirtStand/output/outskirt_outdoor_engine.glb").string());
        environment("PHLOSION_OUTSKIRT_BATTLE_GLB", (depot / "OutskirtStand/output/outskirt_battle_engine.glb").string());
        environment("PHLOSION_OUTSKIRT_WES_GLB", (depot / "Wes/jacket/output/wes_field_controller_loops.glb").string());
        environment("PHLOSION_OUTSKIRT_ENCOUNTER_JSON", scenePath.string());
        environment("PHLOSION_BATTLE_CAST_ROOT", argv[4]);
        {
            const auto sceneInputs=cyberpunk::field::OutskirtSceneInputs::fromEnvironment();
            environment("PHLOSION_OUTSKIRT_ENCOUNTER_JSON", (output / "missing-scene.json").string());
            environment("PHLOSION_OUTSKIRT_ENVIRONMENT_GLB", (output / "missing-environment.glb").string());
            ExplorationSession field(cyberpunk::field::loadOutskirtEncounterScene(sceneInputs), true);
            CHECK(field.encounterScene()->environmentPath==sceneInputs.environment);
            environment("PHLOSION_OUTSKIRT_ENCOUNTER_JSON", sceneInputs.encounter);
            environment("PHLOSION_OUTSKIRT_ENVIRONMENT_GLB", sceneInputs.environment);
            // The field resolves Willie above. Exercise the simpler scripted
            // battle here; native menu checks cover the rules/party round trip.
            environment("PHLOSION_BATTLE_CAST_ROOT", "");
            BattleEncounter encounter(&field, false);
            engine::editor::EditorSdlGameInputContext context{42,true,true,true,false,true,true,false,true,{0,0,832,468}};
            const auto step = [&](int key = 0) {
                field.begin(context);
                if (key) {
                    SDL_Event e{};
                    e.type = key > 0 ? SDL_KEYDOWN : SDL_KEYUP;
                    e.key.windowID = context.windowId;
                    e.key.keysym.sym = std::abs(key);
                    field.event(context, e);
                }
                field.end(context);
                return encounter.tick({0,0,832,468});
            };
            CHECK(!encounter.activeBattle() && encounter.count() == 0);
            CHECK(!step());
            CHECK(field.canInteract());
            const auto position = field.player().center;
            CHECK(step(SDLK_e));
            auto* original = encounter.activeBattle();
            CHECK(original && encounter.count() == 1 && encounter.ticks() == 0);
            CHECK(!encounter.tick({0,0,832,468}) && encounter.ticks() == 1);
            encounter.restartBattle();
            CHECK(encounter.activeBattle() == original && encounter.ticks() == 0);
            original->cancel();
            CHECK(encounter.tick({0,0,832,468}));
            CHECK(!encounter.activeBattle() && encounter.lastOutcome() == "cancelled");
            CHECK(field.player().center == position);
            // A held confirm cannot immediately start another battle.
            CHECK(!step() && !encounter.activeBattle());
            CHECK(!step(-SDLK_e));
            CHECK(step(SDLK_e) && encounter.activeBattle() == original && encounter.count() == 2);
            original->skip();
            CHECK(encounter.tick({0,0,832,468}));
            CHECK(!encounter.activeBattle() && encounter.lastOutcome() == "skipped");
            CHECK(!step(-SDLK_e));
            CHECK(step(SDLK_e));
            encounter.resetPreview();
            CHECK(!encounter.activeBattle() && encounter.ticks() == 0 && encounter.lastOutcome() == "reset");
            CHECK(encounter.count() == 3);
        }
        {
            BattleEncounter standalone(nullptr, false);
            CHECK(standalone.activeBattle());
            CHECK(!standalone.tick({0,0,832,468}) && standalone.ticks() == 1);
            standalone.resetPreview();
            CHECK(standalone.activeBattle() && standalone.ticks() == 0);
        }
        SDL_Quit();
        std::cout << "PASS shared encounter entry, reuse, cancel, skip, reset and input handoff\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        SDL_Quit();
        return 1;
    }
}
