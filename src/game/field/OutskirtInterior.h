#pragma once
#include "engine/camera/ExplorationCamera.h"
#include "engine/narrative/SequencePlayer.h"
#include <nlohmann/json.hpp>
#include <array>
#include <filesystem>
#include <span>
#include <memory>
#include <string>
#include <vector>

namespace cyberpunk::field {
struct StationActor;
struct InteriorDoor {
    float xMin = 0, xMax = 0, z = 0, yMin = 0, yMax = 0;
    int direction = 0;
    bool crossed(glm::vec3 from, glm::vec3 to) const;
};
struct InteriorResident {
    std::string id, model, animation;
    glm::vec3 position{};
    float yaw = 0, radius = 0, scale = 1;
    int clip = 0, messageId = 0;
    std::vector<std::string> pages;
    std::array<std::vector<std::string>, 2> answers;
    std::size_t stationIndex = 0;
    const StationActor* stationPlacement(std::span<const StationActor> actors) const;
};
struct OutskirtInteriorDefinition {
    std::string environment;
    std::vector<InteriorResident> residents;
    std::vector<glm::vec3> vertices;
    std::vector<std::uint32_t> indices;
    InteriorDoor enter, exit;
    glm::vec3 insideSpawn{}, outsideSpawn{};
    engine::camera::ExplorationCameraSettings camera;
    int fadeTicks = 15;
    bool sharedWorld = false;
};
std::shared_ptr<const OutskirtInteriorDefinition> loadOutskirtInterior(
    const std::string& scenePath, const std::string& depotPath);

std::shared_ptr<const OutskirtInteriorDefinition> loadStandResidents(
    std::span<const StationActor> actors, const std::filesystem::path& project);

class OutskirtInterior {
public:
    explicit OutskirtInterior(std::shared_ptr<const OutskirtInteriorDefinition> definition);
    const OutskirtInteriorDefinition& definition() const { return *definition_; }
    bool inside() const { return inside_; }
    bool transitioning() const { return transitionTick_ >= 0; }
    bool talking() const { return conversation_ != nullptr || choosing_; }
    bool modal() const { return transitioning() || talking(); }
    bool tryDoor(glm::vec3 from, glm::vec3 to);
    int nearby(glm::vec3 player, float facing) const;
    bool interact(glm::vec3 player, float facing);
    // Returns true on the black transition frame when location changes.
    bool tick(bool accept, bool cancel, glm::vec2 direction, bool enabled);
    void reset(bool outside = false);
    float fade() const;
    std::string text() const;
    bool waiting() const;
    int choice() const { return choosing_ ? choice_ : -1; }
    nlohmann::json state() const;
private:
    void speak(const std::vector<std::string>& pages);
    std::shared_ptr<const OutskirtInteriorDefinition> definition_;
    std::unique_ptr<engine::narrative::SequencePlayer> conversation_;
    bool inside_ = false, choosing_ = false, answered_ = false, armed_ = false;
    int transitionTick_ = -1, visits_ = 0, resident_ = -1, choice_ = 0;
    std::vector<int> conversations_;
};
}
