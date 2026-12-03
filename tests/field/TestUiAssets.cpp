#define SDL_MAIN_HANDLED
#include "../TestEnvironment.h"
#include "game/field/presentation/FieldUiAssets.h"
#include "game/battle/presentation/BattleUiAssets.h"
#include "game/battle/presentation/BattleRulesOverlay.h"
#include <cmath>
#include <stb_image_write.h>
#include <SDL.h>
#include <filesystem>
#include <fstream>
#include <iostream>

using Json = nlohmann::json;
namespace fs = std::filesystem;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__) + ": " #x); } while (false)
namespace {
constexpr auto source = "870e8b9693ca780782d80f22a6a4572d8ba9458f";
void write(const fs::path& path, const Json& value) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path); file << value.dump(); CHECK(file.good());
}
void touch(const fs::path& path) {
    fs::create_directories(path.parent_path()); std::ofstream file(path); file << "fixture"; CHECK(file.good());
}
template<class F> void rejects(F&& operation) {
    bool failed = false; try { operation(); } catch (const std::exception&) { failed = true; } CHECK(failed);
}
Json font(int id) { return {{"font_id", id}, {"source_sha1", source}, {"glyphs", {{"8241", {{"slot", 0}}}}}}; }
void fieldFixture(const fs::path& root) {
    write(root / "field_ui.json", {{"schema", "cyberpunk-field-ui-v1"}, {"source_sha1", source},
        {"textures", {{"panel", {{"file", "panel.png"}}}}}});
    touch(root / "panel.png"); write(root / "font/manifest.json", font(1)); write(root / "font3/manifest.json", font(3));
    Json atlases = Json::array(), rings = Json::array();
    for (int i = 0; i < 3; ++i) {
        const auto file = std::to_string(i) + ".png";
        touch(root / "device" / file); touch(root / "cursor" / file);
        atlases.push_back({{"file", file}});
        rings.push_back({{"file", file}, {"period", std::array<int, 3>{14, -12, 10}[i]}, {"size", {1728, 960}}});
    }
    write(root / "device/manifest.json", {{"schema", "cyberpunk-pda-device-v1"},
        {"source_sha256", "f8e50ad88a0e20d7bdb3a7d67eb5adc4cda3f8fed745234922e9d8d6c5ae366b"},
        {"fps", 30}, {"frames", std::vector<int>(30)}, {"atlases", atlases}});
    write(root / "cursor/manifest.json", {{"schema", "cyberpunk-pda-cursor-v1"}, {"source_sha1", source},
        {"frames", 720}, {"cell", 48}, {"columns", 36}, {"rings", rings}});
}
Json mapFixture(const fs::path& root) {
    Json textures = Json::object();
    for (const auto& [name, size] : std::vector<std::pair<std::string, Json>>{
        {"menu_039", {640, 480}}, {"menu_038", {94, 114}}, {"mapsnap000", {134, 100}}}) {
        touch(root / "world-map" / (name + ".png")); textures[name] = {{"file", name + ".png"}, {"size", size}};
    }
    return {{"schema", "cyberpunk-world-map-v2"}, {"source_sha1", source}, {"menu", 0xbd},
        {"source_sha256", "199a6284bc7f7f4eb53855f88ba7058d195dd4c3af23d38c2fc55cd0290315ee"}, {"textures", textures}};
}
void fieldAssets(const fs::path& temp) {
    using namespace cyberpunk::field::presentation;
    FieldUiResources resources;
    CHECK(test_environment::set("PHLOSION_FIELD_UI_ROOT", "")); rejects([&] { resources.assets(); });
    const auto a = temp / "project a", b = temp / "project b";
    CHECK(test_environment::set("PHLOSION_FIELD_UI_ROOT", a.string().c_str()));
    rejects([&] { resources.assets(); }); fieldFixture(a);
    auto* first = &resources.assets(); CHECK(first == &resources.assets());
    // Optional views stay lazy; their absence must not prevent the menu load.
    CHECK(first->messageFontPath.empty() && first->worldMap.is_null() && first->choicePath.empty());
    rejects([&] { first->loadChoice(); }); rejects([&] { first->loadMessageFont(); }); rejects([&] { first->loadWorldMap(); });
    write(a / "font0/manifest.json", font(0)); first->loadMessageFont();
    const auto message = first->messageFontPath; first->loadMessageFont(); CHECK(first->messageFontPath == message);
    const Json choice{{"schema", "cyberpunk-field-choice-v1"}, {"source_sha1", source},
        {"texture_sha256", "a6b3f6ca5360367c8ffede8e14a97c549485b451f5e89ecf47926e867f3e7906"},
        {"file", "choice.png"}, {"size", {186, 87}}};
    write(a / "choice/manifest.json", choice); rejects([&] { first->loadChoice(); });
    touch(a / "choice/choice.png"); first->loadChoice(); CHECK(!first->choicePath.empty());
    auto map = mapFixture(a); map["textures"]["menu_038"]["file"] = "../escape.png";
    write(a / "world-map/manifest.json", map); rejects([&] { first->loadWorldMap(); });
    CHECK(first->worldMap.is_null()); map = mapFixture(a); write(a / "world-map/manifest.json", map);
    first->loadWorldMap(); CHECK(first->worldMap == map);
    fieldFixture(b); CHECK(test_environment::set("PHLOSION_FIELD_UI_ROOT", b.string().c_str()));
    auto* second = &resources.assets(); CHECK(second != first && second->root == b && second->worldMap.is_null());
    CHECK(test_environment::set("PHLOSION_FIELD_UI_ROOT", a.string().c_str())); CHECK(first == &resources.assets());
    // Existing sessions retain validated entries; a recreated session validates again.
    write(a / "font/manifest.json", font(9)); CHECK(first == &resources.assets());
    FieldUiResources recreated; rejects([&] { recreated.assets(); });
    write(a / "font/manifest.json", font(1)); CHECK(recreated.assets().font.at("font_id") == 1);
    auto data = Json{{"schema", "cyberpunk-field-ui-v1"}, {"source_sha1", source},
        {"textures", {{"bad", {{"file", "../escape.png"}}}}}};
    write(b / "field_ui.json", data); CHECK(test_environment::set("PHLOSION_FIELD_UI_ROOT", b.string().c_str()));
    FieldUiResources invalid; rejects([&] { invalid.assets(); }); fieldFixture(b); CHECK(invalid.assets().root == b);
}
Json battleManifest(const fs::path& path, int cell = 24) {
    return {{"atlas", path.filename().string()}, {"texture_size", {512, 512}}, {"first_codepoint", 32},
        {"advances_ascii", std::vector<int>(96, 12)}, {"cell", {cell, cell}}, {"columns", cell == 24 ? 21 : 16}};
}
void png(const fs::path& path, int size = 512) {
    fs::create_directories(path.parent_path());
    const std::vector<unsigned char> pixels(size * size * 4, 173);
    CHECK(stbi_write_png(path.string().c_str(), size, size, 4, pixels.data(), size * 4));
}
void battleAssets(const fs::path& temp) {
    using namespace cyberpunk::battle::presentation;
    BattleUiAssets ui;
    const auto a = temp / "battle a/font.png", b = temp / "battle b/font.png";
    rejects([&] { ui.font(a.string()); }); auto manifest = battleManifest(a);
    write(a.parent_path() / "manifest.json", manifest); png(a, 256); rejects([&] { ui.font(a.string()); });
    png(a); auto* first = &ui.font(a.string()); CHECK(first->alpha.size() == 512 * 512 && first->alpha[0] == 173);
    CHECK(first->cell == 24 && first->columns == 21 && !first->retail);
    CHECK(first == &ui.font(a.string()));
    auto retail = battleManifest(b, 32); retail["source_sha1"] = source; retail["font_id"] = 0;
    write(b.parent_path() / "manifest.json", retail); png(b); const auto& second = ui.font(b.string());
    CHECK(&second != first && second.retail && second.cell == 32 && second.columns == 16);
    CHECK(first == &ui.font(a.string()));
    manifest["columns"] = 99; write(a.parent_path() / "manifest.json", manifest);
    CHECK(first == &ui.font(a.string())); BattleUiAssets recreated; rejects([&] { recreated.font(a.string()); });
    write(a.parent_path() / "manifest.json", battleManifest(a)); CHECK(recreated.font(a.string()).advances[0] == 12);
    fs::remove(a); CHECK(first == &ui.font(a.string())); BattleUiAssets missing; rejects([&] { missing.font(a.string()); });
}
struct UiBackend final : IRenderBackend {
    std::size_t quads = 0, sprites = 0;
    const char* backendId() const override { return "message-panel-recorder"; }
    void beginFrame(float, float, float, float) override {}
    void endFrame() override {}
    void onResize(int, int) override {}
    void shutdown() override {}
    bool requiresOpenGLContext() const override { return false; }
    bool handlesPresentation() const override { return false; }
    void drawDebugQuads(const DebugQuad* values, std::size_t count, int, int) override {
        quads += count; CHECK(quads < 100000);
        for (std::size_t i = 0; i < count; ++i)
            CHECK(std::isfinite(values[i].h) && std::abs(values[i].h) < 10000);
    }
    void drawDebugSprites(const DebugSprite*, std::size_t count, int, int) override { sprites += count; }
};
void messageWindow(const fs::path& temp) {
    using namespace cyberpunk::battle::presentation;
    BattleUiAssets ui;
    const auto path = temp / "message/font.png";
    write(path.parent_path() / "manifest.json", battleManifest(path)); png(path);
    ui.paths.statusFont = path.string();
    ui.paths.commandFont = path.string();
    ui.paths.moveFont = path.string();
    ui.paths.messageFont = path.string();
    const Json pokemon{{"name","Umbreon"},{"gender","male"},{"level",26},
                       {"portrait","fixture.png"},{"hp",90},{"max_hp",100},{"exp_percent",0}};
    Json state{{"screen","resolving"},{"actor",0},{"cursor",0},{"title","TURN RESOLVING"},
               {"message","Umbreon USED Bite ON Zigzagoon"},{"effectiveness_message","It's super effective!"},
               {"action_delay",200},{"party",Json::array({pokemon,pokemon,pokemon,pokemon})},
               {"options",Json::array()}};
    for (int width : {640,840}) {
        UiBackend visible; drawBattleRulesOverlay(visible,state,width,360,ui);
        state["message_visible"] = false;
        UiBackend closed; drawBattleRulesOverlay(closed,state,width,360,ui);
        CHECK(closed.sprites == visible.sprites && closed.sprites > 0);
        CHECK(closed.quads > 0 && closed.quads < visible.quads); // HUD remains; message panel/ink is absent.
        state["message_visible"] = true;
        UiBackend reopened; drawBattleRulesOverlay(reopened,state,width,360,ui);
        CHECK(reopened.quads == visible.quads && reopened.sprites == visible.sprites);
        state.erase("message_visible"); // Older snapshots keep their existing visible message.
        state["message_lines"] = Json::array(); // Authoritative closed window beats stale log/results.
        UiBackend explicitClosed; drawBattleRulesOverlay(explicitClosed,state,width,360,ui);
        CHECK(explicitClosed.quads == closed.quads && explicitClosed.sprites == closed.sprites);
        state["message_lines"] = Json::array({"It's super effective!"});
        state["message"] = "unrelated log containing USED and FAINTED";
        state["action_delay"] = 0;
        UiBackend explicitOpen; drawBattleRulesOverlay(explicitOpen,state,width,360,ui);
        CHECK(explicitOpen.quads == visible.quads && explicitOpen.sprites == visible.sprites);
        state.erase("message_lines");

    }
    state["screen"]="call";
    state["options"]=Json::array({{{"label","DODGE"},{"enabled",true}},
        {{"label","BLOCK"},{"enabled",true}},{{"label","FOCUS"},{"enabled",true}},
        {{"label","BACK"},{"enabled",true}}});
    state["call_help_lines"]=Json::array({"Evade using relative Speed.","Acts in normal turn order.","Certain-hit moves still hit."});
    for(int width:{640,840}) {
        for(int cursor=0;cursor<4;++cursor) {
            state["cursor"]=cursor; UiBackend menu;
            drawBattleRulesOverlay(menu,state,width,360,ui);
            CHECK(menu.quads>0 && menu.sprites>0);
        }
        const float scale=360.0f/480.0f;
        // Command HUD is left-anchored; hit boxes must match its 640x480 coordinates.
        for(int i=0;i<4;++i)
            CHECK(battleRulesOptionAt(state,int((i>=2?250:100)*scale),
                int((i%2?406:378)*scale),width,360)==i);
        CHECK(battleRulesOptionAt(state,width-1,0,width,360)==-1);
    }
}

}
int main() try {
    const auto temp = fs::temp_directory_path() / ("cyberpunk-ui-" + std::to_string(SDL_GetPerformanceCounter()));
    CHECK(fs::create_directory(temp));
    fieldAssets(temp); battleAssets(temp); messageWindow(temp);
    fs::remove_all(temp);
    std::cout << "PASS lazy view assets, failed-load retries, stable path entries, project changes and session recreation\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
