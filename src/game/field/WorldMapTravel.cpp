#include "game/field/WorldMapTravel.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace cyberpunk::field {
namespace {
float cross(glm::vec2 a, glm::vec2 b) { return a.x*b.y-a.y*b.x; }
bool finite(glm::vec2 p) { return std::isfinite(p.x) && std::isfinite(p.y); }
}
WorldMapTravel::WorldMapTravel(std::vector<ExitEdge> edges) : edges_(std::move(edges)) {
    if (edges_.empty()) throw std::runtime_error("Missing Outskirt exit edges");
    for (const auto& edge : edges_) {
        const auto delta = edge.to-edge.from;
        if (!finite(edge.from) || !finite(edge.to) || delta.x*delta.x+delta.y*delta.y < .000001f)
            throw std::runtime_error("Invalid Outskirt exit edge");
    }
}
bool WorldMapTravel::tryLeave(glm::vec2 previous, glm::vec2 position) {
    if (active() || !finite(previous) || !finite(position)) return false;
    const auto movement = position-previous;
    float first = 2;
    int index = -1;
    for (std::size_t i=0; i<edges_.size(); ++i) {
        const auto edge = edges_[i].to-edges_[i].from;
        const float denominator = cross(movement,edge);
        if (std::abs(denominator) < .000001f) continue;
        const auto offset = edges_[i].from-previous;
        const float t = cross(offset,edge)/denominator;
        const float u = cross(offset,movement)/denominator;
        if (t >= 0 && t <= 1 && u >= 0 && u <= 1 && t < first) {
            first = t; index = static_cast<int>(i);
        }
    }
    if (index < 0) return false;
    crossedEdge_ = index; crossing_ = previous+movement*first;
    phase_ = Phase::Leaving; age_ = 0; mapAge_ = 0; armed_ = false; ++visits_;
    return true;
}
bool WorldMapTravel::tick(bool accept, bool cancel, bool enabled) {
    if (!enabled) { armed_ = false; return false; }
    if (!active()) return false;
    if (mapVisible()) ++mapAge_;
    ++age_;
    if (phase_ == Phase::Leaving && age_ >= fadeTicks) {
        phase_ = Phase::Map; age_ = 0; armed_ = false;
    } else if (phase_ == Phase::Map) {
        if (!accept && !cancel) armed_ = true;
        else if (armed_ && age_ >= fadeTicks) {
            phase_ = Phase::Returning; age_ = 0; armed_ = false;
        }
    } else if (phase_ == Phase::Returning && age_ >= fadeTicks) {
        phase_ = Phase::Arriving; age_ = 0; return true;
    } else if (phase_ == Phase::Arriving && age_ >= fadeTicks) {
        phase_ = Phase::Field; age_ = 0;
    }
    return false;
}
void WorldMapTravel::reset() { phase_ = Phase::Field; age_ = 0; mapAge_ = 0; armed_ = false; crossedEdge_ = -1; crossing_ = {}; }
float WorldMapTravel::fade() const {
    const float t = std::min(age_ / static_cast<float>(fadeTicks), 1.0f);
    if (phase_ == Phase::Leaving || phase_ == Phase::Returning) return t;
    if (phase_ == Phase::Map || phase_ == Phase::Arriving) return 1-t;
    return 0;
}
nlohmann::json WorldMapTravel::state() const {
    constexpr const char* names[]{"field", "leaving", "map", "returning", "arriving"};
    auto edges = nlohmann::json::array();
    for (const auto& edge : edges_) edges.push_back({{edge.from.x,edge.from.y},{edge.to.x,edge.to.y}});
    return {{"phase",names[static_cast<int>(phase_)]},{"active",active()},
        {"visible",mapVisible()},{"fade",fade()},{"age",age_},{"map_age",mapAge_},{"visits",visits_},
        {"destinations",{"outskirt-stand"}},{"selected","outskirt-stand"},
        {"exit_edges",edges},{"crossed_edge",crossedEdge_},{"crossing",{crossing_.x,crossing_.y}}};
}
}
