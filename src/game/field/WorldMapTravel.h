#pragma once
#include <glm/vec2.hpp>
#include <nlohmann/json.hpp>
#include <vector>

namespace cyberpunk::field {
class WorldMapTravel {
public:
    struct ExitEdge { glm::vec2 from, to; };
    enum class Phase { Field, Leaving, Map, Returning, Arriving };
    explicit WorldMapTravel(std::vector<ExitEdge> edges);
    bool tryLeave(glm::vec2 previous, glm::vec2 position);
    // True once at full black, when the session must place the player.
    bool tick(bool accept, bool cancel, bool enabled);
    void reset();
    Phase phase() const { return phase_; }
    bool active() const { return phase_ != Phase::Field; }
    bool mapVisible() const { return phase_ == Phase::Map || phase_ == Phase::Returning; }
    float fade() const;
    nlohmann::json state() const;
private:
    std::vector<ExitEdge> edges_;
    int crossedEdge_ = -1;
    glm::vec2 crossing_{};
    Phase phase_ = Phase::Field;
    int age_ = 0, visits_ = 0, mapAge_ = 0;
    bool armed_ = false;
    static constexpr int fadeTicks = 18;
};
}
