#include "game/battle/presentation/BattleUiAssets.h"
#include <nlohmann/json.hpp>
#include <stb_image.h>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace cyberpunk::battle::presentation {
BattleFontAtlas::BattleFontAtlas(const std::string& png) : path(png) {
    std::ifstream file(std::filesystem::path(png).parent_path() / "manifest.json");
    nlohmann::json manifest;
    if (!(file >> manifest) ||
        std::filesystem::path(manifest.at("atlas").get<std::string>()).filename() !=
            std::filesystem::path(png).filename() ||
        manifest.at("texture_size") != nlohmann::json::array({512, 512}) ||
        manifest.at("first_codepoint") != 32 ||
        manifest.at("advances_ascii").size() != advances.size())
        throw std::runtime_error("Invalid GameCube battle font manifest");
    cell = manifest.at("cell").at(0).get<int>();
    columns = manifest.at("columns").get<int>();
    if (manifest.at("cell") != nlohmann::json::array({cell,cell}) ||
        !((cell == 24 && columns == 21) || (cell == 32 && columns == 16)))
        throw std::runtime_error("Invalid GameCube battle font grid");
    retail = manifest.contains("source_sha1") && manifest.contains("font_id");
    for (std::size_t i = 0; i < advances.size(); ++i)
        advances[i] = manifest.at("advances_ascii").at(i).get<int>();
    int width = 0, height = 0, channels = 0;
    unsigned char* rgba = stbi_load(png.c_str(), &width, &height, &channels, 4);
    if (!rgba || width != 512 || height != 512) {
        stbi_image_free(rgba);
        throw std::runtime_error("Invalid GameCube battle font atlas: " + png);
    }
    alpha.resize(512 * 512);
    for (std::size_t i = 0; i < alpha.size(); ++i) alpha[i] = rgba[i * 4 + 3];
    stbi_image_free(rgba);
}

const BattleFontAtlas& BattleUiAssets::font(const std::string& path) {
    return fonts_.try_emplace(path, path).first->second;
}
} // namespace cyberpunk::battle::presentation
