#pragma once
#include <nlohmann/json.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>

namespace cyberpunk::field::presentation {
struct FieldUiAssets {
    std::filesystem::path root;
    nlohmann::json data, font, condensed, device, cursor;
    std::string fontPath, condensedPath;
    mutable nlohmann::json messageFont;
    mutable std::string messageFontPath;
    mutable nlohmann::json worldMap;
    mutable std::string choicePath;
    explicit FieldUiAssets(const std::string& path);
    void loadChoice() const;
    void loadMessageFont() const;
    void loadWorldMap() const;
};

// One owner's path entries live through repeated locations and reset, and end
// with their field session or battle-menu presentation.
class FieldUiResources {
public:
    FieldUiAssets& assets();
private:
    std::unordered_map<std::string, std::unique_ptr<FieldUiAssets>> cache_;
};
} // namespace cyberpunk::field::presentation
