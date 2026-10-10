#pragma once
#include <array>
#include <string>
#include <unordered_map>
#include <vector>

namespace cyberpunk::battle::presentation {
struct BattleHudPaths {
    std::string portraits;
    std::string statusFont;
    std::string portraitFrame;
    std::string statusDetails;
    std::string commandFrame;
    std::string commandFont;
    std::string moveFont;
    std::string messageFont;
    std::string moveTypes;
};
struct BattleFontAtlas {
    std::string path;
    bool retail = false;
    int cell = 24, columns = 21;
    std::array<int, 96> advances{};
    std::vector<unsigned char> alpha;
    explicit BattleFontAtlas(const std::string& png);
};
class BattleUiAssets {
public:
    BattleHudPaths paths;
    const BattleFontAtlas& font(const std::string& path);
private:
    std::unordered_map<std::string, BattleFontAtlas> fonts_;
};
} // namespace cyberpunk::battle::presentation
