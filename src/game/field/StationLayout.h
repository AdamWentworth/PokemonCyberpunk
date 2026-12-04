#pragma once
#include <glm/glm.hpp>
#include "game/field/WorldMapTravel.h"
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <nlohmann/json.hpp>

namespace cyberpunk::field {
inline constexpr char stationMarkerAssetId[]="station/marker-post";
inline constexpr char stationFuelPumpAssetId[]="station/fuel-pump";
inline constexpr char stationEnvironmentAssetId[]="station/environment";
inline constexpr char stationFuelCanopyAssetId[]="station/fuel-canopy";
inline constexpr char stationPumpIslandAssetId[]="station/pump-island";
inline constexpr char stationDesertStoneAssetId[]="station/desert-stone";
inline constexpr char stationDesertScrubAssetId[]="station/desert-scrub";
enum class StationPropKind { MarkerPost, FuelPump, DesertStone, DesertScrub };

constexpr const char* stationPropAssetId(StationPropKind kind) {
    switch(kind) {
    case StationPropKind::MarkerPost:return stationMarkerAssetId;
    case StationPropKind::FuelPump:return stationFuelPumpAssetId;
    case StationPropKind::DesertStone:return stationDesertStoneAssetId;
    case StationPropKind::DesertScrub:return stationDesertScrubAssetId;
    }
    return nullptr;
}
constexpr std::optional<StationPropKind> stationMeshPropKind(std::string_view id) {
    if(id==stationFuelPumpAssetId) return StationPropKind::FuelPump;
    if(id==stationDesertStoneAssetId) return StationPropKind::DesertStone;
    if(id==stationDesertScrubAssetId) return StationPropKind::DesertScrub;
    return {};
}
constexpr float stationMeshPropHeight(StationPropKind kind) {
    return kind==StationPropKind::FuelPump?.16f:.02f;
}

struct StationLayoutPoint {
    std::string id;
    glm::vec2 position{};
    std::optional<std::string> editorFolder{};
    StationPropKind propKind=StationPropKind::MarkerPost;
    bool operator==(const StationLayoutPoint&) const = default;
};
struct StationBoundaryBox {
    glm::vec3 center{}, half{};
    float yaw = 0;
    int material = 0;
    bool solid = false;
};
struct StationLayout {
    static constexpr std::size_t maxProps=64;
    glm::vec2 arena{-8,-2};
    glm::vec2 fieldCenter{-8,-17};
    std::vector<StationLayoutPoint> boundary;
    std::vector<StationLayoutPoint> props;
    bool operator==(const StationLayout&) const = default;
    glm::vec3 arenaOffset() const { return {arena.x,0,arena.y}; }
    glm::vec3 playerSpawn() const { return {fieldCenter.x+1,.9f,fieldCenter.y}; }
    glm::vec3 willieSpawn() const { return {fieldCenter.x-1.25f,.9f,fieldCenter.y}; }
    bool contains(glm::vec2 point, float clearance=0) const;
    void validate() const;
    nlohmann::json json() const;
    std::vector<WorldMapTravel::ExitEdge> exits() const;
    std::vector<StationBoundaryBox> boxes() const;
    static StationLayout parse(const nlohmann::json&);
    static StationLayout load(const std::filesystem::path&);
};
std::filesystem::path stationLayoutPath(const std::filesystem::path& encounter);
bool stationDressingGroundClear(glm::vec2 point, float clearance);
} // namespace cyberpunk::field
