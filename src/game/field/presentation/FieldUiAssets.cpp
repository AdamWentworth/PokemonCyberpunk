#include "game/field/presentation/FieldUiAssets.h"
#include "engine/core/Environment.h"
#include <array>
#include <fstream>
#include <stdexcept>

namespace cyberpunk::field::presentation {
using json = nlohmann::json;
FieldUiAssets::FieldUiAssets(const std::string& path) : root(path) {
    std::ifstream f(root / "field_ui.json"), g(root / "font/manifest.json");
    if (!(f >> data) || !(g >> font) || data.at("schema") != "cyberpunk-field-ui-v1" ||
        data.at("source_sha1") != "870e8b9693ca780782d80f22a6a4572d8ba9458f" ||
        font.at("source_sha1") != data.at("source_sha1") || font.at("font_id") != 1)
        throw std::runtime_error("Invalid recovered field-menu assets: " + path);
    for (const auto& entry : data.at("textures")) {
        const std::filesystem::path name(entry.at("file").get<std::string>());
        if (name != name.filename() || !std::filesystem::is_regular_file(root / name))
            throw std::runtime_error("Missing field-menu texture");
    }
    fontPath = (root / "font/font1_ascii.png").generic_string();
    std::ifstream narrow(root / "font3/manifest.json");
    if (!(narrow >> condensed) || condensed.at("font_id") != 3 ||
        condensed.at("source_sha1") != data.at("source_sha1"))
        throw std::runtime_error("Invalid recovered summary font");
    condensedPath = (root / "font3/font3_ascii.png").generic_string();
    std::ifstream clip(root / "device/manifest.json");
    if (!(clip >> device) || device.at("schema") != "cyberpunk-pda-device-v1" ||
        device.at("source_sha256") != "f8e50ad88a0e20d7bdb3a7d67eb5adc4cda3f8fed745234922e9d8d6c5ae366b" ||
        device.at("fps") != 30 || device.at("frames").size() != 30 || device.at("atlases").size() != 3)
        throw std::runtime_error("Invalid recovered PDA device animation");
    for (const auto& atlas : device.at("atlases")) {
        const std::filesystem::path file(atlas.at("file").get<std::string>());
        if (file != file.filename() || !std::filesystem::is_regular_file(root / "device" / file))
            throw std::runtime_error("Missing PDA device atlas");
    }
    std::ifstream rings(root / "cursor/manifest.json");
    if (!(rings >> cursor) || cursor.at("schema") != "cyberpunk-pda-cursor-v1" ||
        cursor.at("source_sha1") != data.at("source_sha1") || cursor.at("frames") != 720 ||
        cursor.at("cell") != 48 || cursor.at("columns") != 36 || cursor.at("rings").size() != 3)
        throw std::runtime_error("Invalid recovered PDA cursor");
    constexpr std::array<float,3> periods{14,-12,10};
    for (int i=0;i<3;++i) {
        const auto& ring=cursor.at("rings")[i];
        const std::filesystem::path file(ring.at("file").get<std::string>());
        if (file!=file.filename() || !std::filesystem::is_regular_file(root/"cursor"/file) ||
            ring.at("period")!=periods[i] || ring.at("size")!=json::array({1728,960}))
            throw std::runtime_error("Invalid PDA cursor atlas");
    }
}
void FieldUiAssets::loadChoice() const {
    if (!choicePath.empty()) return;
    json manifest;
    std::ifstream source(root / "choice/manifest.json");
    if (!(source >> manifest) || manifest.at("schema") != "cyberpunk-field-choice-v1" ||
        manifest.at("source_sha1") != data.at("source_sha1") ||
        manifest.at("texture_sha256") != "a6b3f6ca5360367c8ffede8e14a97c549485b451f5e89ecf47926e867f3e7906" ||
        manifest.at("file") != "choice.png" || manifest.at("size") != json{186,87} ||
        !std::filesystem::is_regular_file(root / "choice/choice.png"))
        throw std::runtime_error("Missing recovered field choice UI; see docs/OUTSKIRT_INTERIOR.md");
    choicePath = (root / "choice/choice.png").generic_string();
}
void FieldUiAssets::loadMessageFont() const {
    if (!messageFontPath.empty()) return;
    std::ifstream message(root / "font0/manifest.json");
    if (!(message >> messageFont) || messageFont.at("font_id") != 0 ||
        messageFont.at("source_sha1") != data.at("source_sha1") ||
        !messageFont.at("glyphs").contains("8241"))
        throw std::runtime_error("Missing recovered story message font/speaker glyph");
    messageFontPath = (root / "font0/font0_ascii.png").generic_string();
}
void FieldUiAssets::loadWorldMap() const {
    if (!worldMap.is_null()) return;
    json manifest;
    std::ifstream source(root / "world-map/manifest.json");
    if (!(source >> manifest) || manifest.at("schema") != "cyberpunk-world-map-v2" ||
        manifest.at("source_sha1") != data.at("source_sha1") || manifest.at("menu") != 0xbd ||
        manifest.at("source_sha256") != "199a6284bc7f7f4eb53855f88ba7058d195dd4c3af23d38c2fc55cd0290315ee")
        throw std::runtime_error("Missing recovered world map; see docs/WORLD_MAP.md");
    for (const auto* name : {"menu_039", "menu_038", "mapsnap000"}) {
        const auto file = manifest.at("textures").at(name).at("file").get<std::string>();
        const json size = std::string(name) == "menu_039" ? json{640,480} :
                          std::string(name) == "menu_038" ? json{94,114} : json{134,100};
        if (std::filesystem::path(file).filename() != file ||
            manifest["textures"][name]["size"] != size ||
            !std::filesystem::is_regular_file(root / "world-map" / file))
            throw std::runtime_error("Invalid recovered world-map texture");
    }
    worldMap = std::move(manifest);
}

FieldUiAssets& FieldUiResources::assets() {
    const auto root = engine::env::get("PHLOSION_FIELD_UI_ROOT");
    if (!root) throw std::runtime_error("Field menu requires PHLOSION_FIELD_UI_ROOT");
    auto& assets = cache_[*root];
    if (!assets) assets = std::make_unique<FieldUiAssets>(*root);
    return *assets;
}
} // namespace cyberpunk::field::presentation
