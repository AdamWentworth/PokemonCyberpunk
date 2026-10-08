#pragma once
#include "engine/narrative/SequencePlayer.h"
#include "engine/camera/ExplorationCamera.h"
#include <nlohmann/json.hpp>
#include <memory>
#include <unordered_map>

namespace cyberpunk::preview {
struct StoryActorKey {
    int tick = 0;
    glm::vec3 position{0};
    float yaw = 0;
    int clip = 1;
    float clipSeconds = 0;
    bool loop = true, visible = true, attached = false;
};
struct StoryActorTrack { std::string actor; std::vector<StoryActorKey> keys; };
struct StoryStep {
    engine::narrative::SequenceStep sequence;
    std::string camera, speaker;
    std::vector<StoryActorTrack> actors;
    bool returnToPlayer = false;
};
struct StoryActor { std::string id, model; };
struct OutskirtStoryDefinition {
    std::vector<StoryActor> actors;
    std::vector<StoryStep> steps;
    std::unordered_map<std::string, engine::camera::ExplorationCameraPose> cameras;
    glm::vec3 wesSpawn, willieSpawn, triggerCenter;
    float triggerRadius = 0;
    float willieYaw = 0;
    std::vector<float> returnRadialScales;
};
std::shared_ptr<const OutskirtStoryDefinition> loadOutskirtStory(
    const std::string& scenePath, const std::string& depotPath);

struct StoryActorFrame : StoryActorKey { std::string actor; };
class OutskirtStory {
public:
    explicit OutskirtStory(std::shared_ptr<const OutskirtStoryDefinition> definition);
    void tick(bool confirmDown, bool enabled);
    bool tryStart(glm::vec3 playerPosition);
    void reset();
    void restart();
    void skip();
    bool active() const { return started_ && player_.active(); }
    bool pending() const { return !started_; }
    const OutskirtStoryDefinition& definition() const { return *definition_; }
    std::vector<StoryActorFrame> actors() const;
    bool returningCamera() const;
    engine::camera::ExplorationCameraPose camera(float aspect,
        const engine::camera::ExplorationCameraPose* follow = nullptr) const;
    std::string text() const { return active() ? player_.visibleText() : std::string{}; }
    bool waiting() const { return active() && player_.pageRevealed(); }
    nlohmann::json state() const;
private:
    std::shared_ptr<const OutskirtStoryDefinition> definition_;
    engine::narrative::SequencePlayer player_;
    int playCount_ = 0;
    bool started_ = false, skipped_ = false;
    glm::vec3 startPosition_{0};
};
} // namespace cyberpunk::preview
