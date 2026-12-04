#pragma once
#include <glm/glm.hpp>
#include "game/field/WorldMapTravel.h"
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <nlohmann/json.hpp>

namespace cyberpunk::field {
struct StationLayoutPoint {
    std::string id;
    glm::vec2 position{};
    std::optional<std::string> editorFolder{};
    bool operator==(const StationLayoutPoint&) const = default;
};
struct StationBoundaryBox {
    glm::vec3 center{}, half{};
    float yaw = 0;
    int material = 0;
    bool solid = false;
};
struct StationLayout {
    static constexpr std::size_t maxMarkerPosts=64;
    glm::vec2 arena{-8,-2};
    glm::vec2 fieldCenter{-8,-17};
    std::vector<StationLayoutPoint> boundary;
    std::vector<StationLayoutPoint> markerPosts;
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
} // namespace cyberpunk::field
