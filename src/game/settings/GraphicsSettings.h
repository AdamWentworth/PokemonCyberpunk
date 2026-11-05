#pragma once
#include "engine/render/WorldMaterialProfile.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <nlohmann/json.hpp>

namespace cyberpunk::settings {
enum class GraphicsPreset { Low, Medium, High, Ultra };
struct GraphicsSettings {
    unsigned reflections=2, localShadows=1, sunShadows=1, fog=1, clouds=1, ambientOcclusion=1;
    unsigned indirectLighting=1, reflectionProbes=1, foliage=1, geometry=1, particleLighting=1;
    unsigned bloom=1, textureDetail=2, filtering=1;
    bool operator==(const GraphicsSettings&) const = default;
};
struct GraphicsOption {
    const char* key;
    const char* label;
    unsigned GraphicsSettings::* value;
    std::array<const char*,5> choices;
    unsigned count;
    bool restart;
};
const std::array<GraphicsOption,14>& graphicsOptions();
GraphicsPreset parseGraphicsPreset(std::string_view);
std::string_view graphicsPresetName(GraphicsPreset);
GraphicsSettings presetSettings(GraphicsPreset, unsigned textureDetail=2);
std::string_view matchingPreset(const GraphicsSettings&);
void validateGraphicsSettings(const GraphicsSettings&);
nlohmann::json graphicsSettingsJson(const GraphicsSettings&);
GraphicsSettings parseGraphicsSettings(const nlohmann::json&);
std::filesystem::path graphicsPreferencesPath();

class GraphicsPreferences {
public:
    explicit GraphicsPreferences(std::filesystem::path, std::optional<std::string> launchPreset={});
    const GraphicsSettings& active() const { return active_; }
    const GraphicsSettings& requested() const { return requested_; }
    const std::string& message() const { return message_; }
    const std::string& origin() const { return origin_; }
    const std::filesystem::path& path() const { return path_; }
    std::uint64_t revision() const { return revision_; }
    bool restartRequired() const;
    bool apply(const GraphicsSettings&);
    nlohmann::json state() const;
private:
    std::filesystem::path path_;
    GraphicsSettings active_,requested_;
    std::string message_,origin_="defaults";
    std::uint64_t revision_=1;
};
void configureGraphicsMaterialProfile(engine::render::WorldMaterialProfile&);
void initializeGraphicsSettings(std::optional<std::string> commandLinePreset={});
GraphicsPreferences& graphicsPreferences();
inline const GraphicsSettings& graphicsSettings() { return graphicsPreferences().active(); }
} // namespace cyberpunk::settings
