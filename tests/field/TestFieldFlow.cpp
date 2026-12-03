#define SDL_MAIN_HANDLED
#include "../TestEnvironment.h"
#include "game/field/ExplorationSession.h"
#include "game/battle/BattleSession.h"
#include "game/battle/presentation/BattleAssets.h"
#include "game/battle/presentation/BattleDisplay.h"
#include "game/battle/presentation/BattleRulesOverlay.h"
#include "engine/input/SdlInputReplay.h"
#include <SDL.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>

using Json = nlohmann::json;
namespace fs = std::filesystem;
using namespace cyberpunk::battle::presentation;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__) + ": " #x); } while (false)
namespace {
Json read(const fs::path& path) { std::ifstream file(path); return Json::parse(file); }
void environment(const char* name, const std::string& value) { CHECK(test_environment::set(name, value.c_str())); }
struct Backend final : IRenderBackend {
    Json batches = Json::array();
    const char* backendId() const override { return "field-ui-recorder"; }
    void beginFrame(float, float, float, float) override {}
    void endFrame() override {}
    void onResize(int, int) override {}
    void shutdown() override {}
    bool requiresOpenGLContext() const override { return false; }
    bool handlesPresentation() const override { return false; }
    void drawDebugQuads(const DebugQuad* values, std::size_t count, int width, int height) override {
        Json rows = Json::array();
        for (std::size_t i = 0; i < count; ++i) {
            const auto& q = values[i];
            rows.push_back({q.x, q.y, q.w, q.h, q.r, q.g, q.b, q.a});
        }
        batches.push_back({"quads", width, height, rows});
    }
    void drawDebugSprites(const DebugSprite* values, std::size_t count, int width, int height) override {
        Json rows = Json::array();
        for (std::size_t i = 0; i < count; ++i) {
            const auto& s = values[i];
            rows.push_back({s.x, s.y, s.w, s.h, s.u0, s.v0, s.u1, s.v1,
                            s.r, s.g, s.b, s.a, s.texturePath});
        }
        batches.push_back({"sprites", width, height, rows});
    }
};
engine::editor::EditorSdlGameInputContext context(int width) {
    return {42, true, true, true, false, true, true, false, true, {0, 0, width, 360}};
}
void field(const fs::path& project, const fs::path& out) {
    const std::vector<std::string> scenarios{
        "outskirt_m2_walk", "outskirt_m2_wall", "outskirt_m2_ramp", "outskirt_m2_npc_block",
        "outskirt_m2_device", "outskirt_m2_mouse_camera", "outskirt_m2_gamepad_camera",
        "outskirt_m2_analog_slow", "outskirt_m2_analog_walk", "outskirt_m2_analog_blend", "outskirt_m2_analog_run",
        "field_menu", "field_menu_presentation", "field_summary", "field_menu_gamepad",
        "field_menu_audio", "field_pda_audio", "outskirt_story_idle", "outskirt_story",
        "outskirt_story_controls", "outskirt_map", "outskirt_map_completed", "outskirt_interior"};
    for (int width : {640, 840}) for (const auto& name : scenarios) {
        const bool story = name.starts_with("outskirt_story") || name.starts_with("outskirt_map") || name == "outskirt_interior";
        environment("PHLOSION_OUTSKIRT_STORY_JSON", story ? (project / "config/scenes/outskirt_story.json").generic_string() : "");
        environment("PHLOSION_OUTSKIRT_INTERIOR_JSON", name == "outskirt_interior" ? (project / "config/scenes/outskirt_interior.json").generic_string() : "");
        const auto script = project / "tests" / (name + "_replay.json");
        const auto events = read(script).at("events");
        const int frames = events.back().at("frame").get<int>() + 120;
        const auto label = name + "-" + std::to_string(width);
        std::ofstream draws(out / (label + ".draw.jsonl"));
        engine::input::SdlInputReplay replay(script);
        cyberpunk::field::ExplorationSession session(cyberpunk::field::loadOutskirtEncounterScene(), true);
        cyberpunk::field::ExplorationSession legacy("outskirt-encounter", true, cyberpunk::field::configuredCameraSettings());
        CHECK(session.state() == legacy.state());
        session.setTrace((out / (label + ".state.jsonl")).string());
        auto c = context(width);
        std::set<std::string> screens;
        for (int frame = 1; frame <= frames; ++frame) {
            replay.frame(c); session.begin(c);
            SDL_Event event{};
            while (SDL_PollEvent(&event)) session.event(c, event);
            session.end(c);
            if (c.playing && !c.paused) session.tick();
            const auto state = session.state();
            if (session.fieldMenu()) screens.insert(state["field_menu"]["screen"]);
            if (frame % 30 == 0) {
                Backend backend;
                session.drawFieldOverlay(backend, width, 360);
                draws << Json{{"frame", frame}, {"state", state}, {"batches", backend.batches}}.dump() << '\n';
            }
        }
        CHECK(draws.good());
        if (name == "field_summary") CHECK(screens.contains("summary") && screens.contains("party"));
        if (name == "field_menu_presentation") CHECK(screens.contains("pda") && screens.contains("items"));
        std::cout << "PASS " << label << " " << frames << " frames\n";
    }
}
void battle(const fs::path& project, const fs::path& depot, const fs::path& out) {
    auto rules = read(project / "config/scenes/outskirt_willie_battle_rules.json");
    BattleConstructionInputs inputs;
    const auto hud = depot / "BattleHud";
    inputs.portraitRoot = (hud / "colosseum_faces").generic_string();
    inputs.battleFontAtlas = (hud / "status_reference_font/status_reference_ascii.png").generic_string();
    inputs.portraitFrameAtlas = (hud / "vanilla/menu001_upright.png").generic_string();
    inputs.statusDetailAtlas = (hud / "vanilla/menu003_upright.png").generic_string();
    inputs.commandFrameAtlas = (hud / "vanilla/menu_009_upright.png").generic_string();
    inputs.commandFontAtlas = (hud / "retail_fonts/font1/font1_ascii.png").generic_string();
    inputs.moveFontAtlas = (hud / "retail_fonts/font3/font3_ascii.png").generic_string();
    inputs.messageFontAtlas = (hud / "retail_fonts/font0/font0_ascii.png").generic_string();
    inputs.moveTypeAtlas = (hud / "vanilla/menu005_upright.png").generic_string();
    cyberpunk::battle::BattleSession session(rules);
    BattleDisplay display;
    display.prepare(inputs, session.state());
    std::ofstream trace(out / "battle-ui.jsonl");
    std::set<std::string> screens;
    auto sample = [&] {
        const auto state = session.state(); screens.insert(state.at("screen"));
        for (int width : {640, 840}) {
            Backend backend;
            drawBattleRulesOverlay(backend, state, width, 360, display.uiAssets());
            trace << Json{{"state", state}, {"batches", backend.batches}}.dump() << '\n';
        }
    };
    auto select = [&](int index) { session.select(index); sample(); };
    auto back = [&] { session.back(); sample(); };
    sample(); select(1); select(0); back(); back(); select(2); select(0); back(); back();
    while (session.state()["screen"] == "command") {
        select(0); select(0); if (session.state()["screen"] == "target") select(0);
    }
    int steps = 0;
    while (session.state()["screen"] == "resolving") {
        CHECK(++steps < 20000); session.step(); if (steps % 60 == 0) sample();
    }
    session.abort(); sample();
    CHECK(screens.size() == 8 && trace.good());
    std::cout << "PASS eight battle screens at both aspects\n";
}
}
int main(int argc, char** argv) try {
    CHECK(argc == 5);
    const fs::path project = fs::absolute(argv[1]), out = fs::absolute(argv[2]), ui = fs::absolute(argv[3]), depot = fs::absolute(argv[4]);
    fs::create_directories(out);
    environment("PHLOSION_FIELD_UI_ROOT", ui.generic_string());
    environment("PHLOSION_BATTLE_PORTRAIT_DIR", (depot / "BattleHud/colosseum_faces").generic_string());
    environment("PHLOSION_BATTLE_MOVE_TYPE_PNG", (depot / "BattleHud/vanilla/menu005_upright.png").generic_string());
    environment("PHLOSION_FIELD_PROFILE_JSON", (project / "config/scenes/outskirt_field_menu.json").generic_string());
    environment("PHLOSION_BATTLE_RULES_JSON", (project / "config/scenes/outskirt_willie_battle_rules.json").generic_string());
    environment("PHLOSION_OUTSKIRT_ENCOUNTER_JSON", (project / "config/scenes/outskirt_overworld_preview.json").generic_string());
    environment("PHLOSION_BATTLE_CAST_ROOT", "D:/ProjectData/Games/PokemonCyberpunk/BattlePreview");
    environment("PHLOSION_OUTSKIRT_ENVIRONMENT_GLB", (depot / "OutskirtStand/output/outskirt_outdoor_engine.glb").generic_string());
    environment("PHLOSION_OUTSKIRT_STORY_ROOT", (depot / "OutskirtOpening").generic_string());
    environment("PHLOSION_OUTSKIRT_INTERIOR_ROOT", (depot / "OutskirtInterior").generic_string());
    environment("PHLOSION_FIELD_AUDIO_OUTPUT", "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    CHECK(SDL_Init(SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) == 0);
    field(project, out); battle(project, depot, out);
    SDL_Quit();
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; SDL_Quit(); return 1; }
