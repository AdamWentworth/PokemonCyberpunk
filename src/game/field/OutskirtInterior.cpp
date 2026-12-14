#include "game/field/OutskirtInterior.h"
#include "game/field/StationLayout.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <unordered_set>

namespace cyberpunk::field {
namespace {
using json = nlohmann::json;
void require(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error("Outskirt interior: " + message);
}
json read(const std::filesystem::path& path) {
    std::ifstream file(path);
    require(bool(file), "cannot read " + path.string());
    return json::parse(file);
}
glm::vec3 vector(const json& j) {
    require(j.is_array() && j.size() == 3, "expected three coordinates");
    const glm::vec3 v(j[0].get<float>(), j[1].get<float>(), j[2].get<float>());
    require(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z), "nonfinite coordinates");
    return v;
}
float number(const json& j, const char* key) {
    const float value = j.at(key).get<float>();
    require(std::isfinite(value), std::string("nonfinite ") + key);
    return value;
}
InteriorDoor door(const json& j) {
    InteriorDoor d{number(j,"x_min"), number(j,"x_max"), number(j,"z"),
                   number(j,"y_min"), number(j,"y_max"), j.at("direction").get<int>()};
    require(d.xMax > d.xMin && d.yMax > d.yMin && std::abs(d.direction) == 1, "invalid doorway");
    return d;
}
std::string assetPath(const std::filesystem::path& root, const json& value) {
    const std::filesystem::path relative(value.get<std::string>());
    require(!relative.empty() && !relative.is_absolute(), "asset path must be relative");
    for (const auto& part : relative) require(part != "..", "asset path leaves the package");
    const auto path = root / relative;
    require(std::filesystem::is_regular_file(path), "missing asset " + path.string());
    return path.string();
}
}
std::shared_ptr<const OutskirtInteriorDefinition> loadOutskirtInterior(
    const std::string& scenePath, const std::string& depotPath) {
    const auto scene = read(scenePath);
    const std::filesystem::path root(depotPath);
    const auto data = read(root / "interior.json");
    require(scene.at("schema") == "cyberpunk-outskirt-interior-v1" &&
            data.at("schema") == "cyberpunk-outskirt-interior-package-v1", "unexpected schema");
    require(scene.at("source_archive_sha256") == data.at("source_archive_sha256"), "source mismatch");
    auto result = std::make_shared<OutskirtInteriorDefinition>();
    result->environment = assetPath(root, data.at("environment"));
    result->fadeTicks = scene.at("fade_ticks").get<int>();
    require(result->fadeTicks >= 1 && result->fadeTicks <= 60, "invalid transition duration");
    result->enter = door(data.at("enter")); result->exit = door(data.at("exit"));
    result->insideSpawn = vector(data.at("inside_spawn"));
    result->outsideSpawn = vector(data.at("outside_spawn"));
    const auto& camera = data.at("camera");
    result->camera.pivotOffset = vector(camera.at("pivot_offset"));
    result->camera.desiredDistance = number(camera,"distance");
    result->camera.initialYawRadians = number(camera,"yaw");
    result->camera.initialPitchRadians = number(camera,"pitch");
    result->camera.verticalFovDegrees = number(camera,"fov");
    result->camera.followHalfLifeSeconds = .08f;
    result->camera.farPlane = 100;
    require(result->camera.desiredDistance > 1 && result->camera.desiredDistance < 30 &&
            result->camera.verticalFovDegrees >= 20 && result->camera.verticalFovDegrees <= 90,
            "invalid room camera");
    for (const auto& v : data.at("collision").at("vertices")) result->vertices.push_back(vector(v));
    result->indices = data.at("collision").at("indices").get<std::vector<std::uint32_t>>();
    require(!result->vertices.empty() && !result->indices.empty() && result->indices.size()%3 == 0,
            "missing collision triangles");
    for (auto index : result->indices) require(index < result->vertices.size(), "invalid collision index");
    auto pages = [&](int id) {
        auto text = data.at("messages").at(std::to_string(id)).at("pages").get<std::vector<std::string>>();
        require(!text.empty() && std::none_of(text.begin(),text.end(),[](const auto& s){return s.empty();}),
                "empty conversation");
        return text;
    };
    std::unordered_set<std::string> ids;
    for (const auto& value : data.at("residents")) {
        InteriorResident actor;
        actor.id = value.at("id").get<std::string>();
        require(!actor.id.empty() && ids.insert(actor.id).second, "duplicate/empty resident id");
        actor.model = assetPath(root,value.at("model"));
        actor.animation = value.at("animation").get<std::string>();
        actor.position = vector(value.at("position"));
        actor.yaw = glm::radians(number(value,"yaw_degrees"));
        actor.radius = number(scene.at("interaction_radii"),actor.id.c_str());
        require(actor.radius > .3f && actor.radius < 4, "invalid interaction radius");
        actor.clip = value.at("clip").get<int>();
        require(actor.clip >= 0, "invalid animation clip");
        actor.messageId = value.at("message_id").get<int>();
        actor.pages = pages(actor.messageId);
        const auto& answers = value.at("answers");
        require(answers.is_array() && (answers.empty() || answers.size() == 2), "expected Yes/No answers");
        for (std::size_t i=0; i<answers.size(); ++i) actor.answers[i] = pages(answers[i].get<int>());
        result->residents.push_back(std::move(actor));
    }
    require(result->residents.size() == 5, "expected the five retail residents");
    return result;
}
const StationActor* InteriorResident::stationPlacement(std::span<const StationActor> actors) const {
    // Static edits can insert or remove rows without reloading the cast.
    if (stationIndex < actors.size() && actors[stationIndex].id == id) return &actors[stationIndex];
    const auto found = std::ranges::find(actors, id, &StationActor::id);
    return found == actors.end() ? nullptr : &*found;
}

std::shared_ptr<const OutskirtInteriorDefinition> loadStandResidents(
    std::span<const StationActor> actors, const std::filesystem::path& project) {
    std::shared_ptr<OutskirtInteriorDefinition> result;
    json roster;
    for (std::size_t index = 0; index < actors.size(); ++index) {
        const auto& placement = actors[index];
        if (!placement.enabled || !placement.preset.starts_with("resident/")) continue;
        if (!result) {
            result = std::make_shared<OutskirtInteriorDefinition>();
            result->sharedWorld = true;
            roster = read(project / "config/scenes/outskirt_stand_residents.json");
            require(roster.at("schema") == "cyberpunk-stand-residents-v1", "unknown resident roster");
        }
        const auto* components = std::get_if<engine::scene::ActorComponents>(&placement.settings);
        require(components && components->marker, "resident requires a placement marker");
        const auto& source = roster.at("residents").at(placement.preset);
        InteriorResident actor;
        actor.id = placement.id;
        actor.position = placement.position;
        actor.stationIndex = index;
        actor.yaw = glm::radians(components->marker->yaw);
        actor.model = assetPath(project / "content/phlosion/Imported/residents", source.at("model"));
        actor.scale = number(source,"scale");
        actor.radius = number(source,"radius");
        actor.animation = source.at("animation").get<std::string>();
        require(actor.scale > 0 && actor.scale <= 3 && actor.radius > .3f && actor.radius < 4 &&
                !actor.animation.empty(), "invalid stand resident");
        auto pages = [](const json& value) {
            auto lines = value.get<std::vector<std::string>>();
            require(!lines.empty() && std::ranges::none_of(lines,&std::string::empty), "empty dialogue");
            return lines;
        };
        actor.pages = pages(source.at("pages"));
        if (source.contains("answers")) {
            const auto& answers = source.at("answers");
            require(answers.is_array() && answers.size() == 2, "expected Yes/No answers");
            for (int i=0; i<2; ++i) actor.answers[i] = pages(answers[i]);
        }
        result->residents.push_back(std::move(actor));
    }
    return result;
}
bool InteriorDoor::crossed(glm::vec3 from, glm::vec3 to) const {
    const float before = (from.z-z)*direction, after = (to.z-z)*direction;
    if (before >= 0 || after < 0) return false;
    const float t = before/(before-after);
    const auto p = glm::mix(from,to,t);
    return p.x >= xMin && p.x <= xMax && p.y >= yMin && p.y <= yMax;
}
OutskirtInterior::OutskirtInterior(std::shared_ptr<const OutskirtInteriorDefinition> definition)
    : definition_(std::move(definition)), conversations_(definition_->residents.size(),0) {}
bool OutskirtInterior::tryDoor(glm::vec3 from, glm::vec3 to) {
    if (definition_->sharedWorld || modal() || !(inside_ ? definition_->exit : definition_->enter).crossed(from,to)) return false;
    transitionTick_ = 0; return true;
}
int OutskirtInterior::nearby(glm::vec3 player, float facing) const {
    if ((!inside_ && !definition_->sharedWorld) || modal()) return -1;
    int selected = -1; float best = 100;
    const glm::vec2 forward(std::sin(facing), std::cos(facing));
    for (std::size_t i=0; i<definition_->residents.size(); ++i) {
        const auto& actor = definition_->residents[i];
        const glm::vec2 delta(actor.position.x-player.x,actor.position.z-player.z);
        const float distance = glm::length(delta);
        const float alignment = distance > .001f ? glm::dot(delta/distance,forward) : 1;
        if (distance > actor.radius || alignment < -.1f) continue;
        const float score = distance + (1-alignment)*.6f;
        if (score < best) { best = score; selected = static_cast<int>(i); }
    }
    return selected;
}
void OutskirtInterior::speak(const std::vector<std::string>& pages) {
    conversation_ = std::make_unique<engine::narrative::SequencePlayer>(
        std::vector<engine::narrative::SequenceStep>{{"resident",0,pages,2}});
    armed_ = false;
}
bool OutskirtInterior::interact(glm::vec3 player, float facing) {
    resident_ = nearby(player,facing);
    if (resident_ < 0) return false;
    choosing_ = answered_ = false; choice_ = 0;
    speak(definition_->residents[resident_].pages);
    ++conversations_[resident_]; return true;
}
bool OutskirtInterior::tick(bool accept, bool cancel, glm::vec2 direction, bool enabled) {
    if (!enabled) {
        armed_ = false;
        if (conversation_) conversation_->tick(false,false);
        return false;
    }
    if (transitioning()) {
        ++transitionTick_;
        if (transitionTick_ == definition_->fadeTicks) {
            inside_ = !inside_; if (inside_) ++visits_; return true;
        }
        if (transitionTick_ >= 2*definition_->fadeTicks) transitionTick_ = -1;
        return false;
    }
    if (!talking()) return false;
    const bool neutral = !accept && !cancel && glm::length(direction) < .4f;
    if (choosing_) {
        if (neutral) armed_ = true;
        else if (armed_) {
            armed_ = false;
            if (cancel || accept) {
                if (cancel) choice_ = 1;
                choosing_ = false; answered_ = true;
                speak(definition_->residents[resident_].answers[choice_]);
            } else if (std::abs(direction.y) >= .4f) choice_ = direction.y > 0 ? 1 : 0;
        }
        return false;
    }
    if (neutral) armed_ = true;
    if (cancel && armed_) { conversation_.reset(); resident_ = -1; return false; }
    conversation_->tick(accept,true);
    if (!conversation_->active()) {
        conversation_.reset();
        if (!answered_ && !definition_->residents[resident_].answers[0].empty()) {
            choosing_ = true; armed_ = false;
        } else resident_ = -1;
    }
    return false;
}
void OutskirtInterior::reset(bool outside) {
    conversation_.reset(); choosing_ = answered_ = armed_ = false;
    resident_ = -1; transitionTick_ = -1;
    if (outside) inside_ = false;
}
float OutskirtInterior::fade() const {
    if (!transitioning()) return 0;
    const float t = static_cast<float>(transitionTick_)/definition_->fadeTicks;
    return t <= 1 ? t : 2-t;
}
std::string OutskirtInterior::text() const {
    if (choosing_) return definition_->residents[resident_].pages.back();
    return conversation_ ? conversation_->visibleText() : std::string{};
}
bool OutskirtInterior::waiting() const { return conversation_ && conversation_->pageRevealed(); }
nlohmann::json OutskirtInterior::state() const {
    json spoken = json::object();
    for (std::size_t i=0; i<conversations_.size(); ++i) spoken[definition_->residents[i].id] = conversations_[i];
    return {{"inside",inside_},{"transitioning",transitioning()},{"transition_tick",transitionTick_},
        {"fade",fade()},{"visits",visits_},{"talking",talking()},{"choice",choice()},
        {"resident",resident_ >= 0 ? definition_->residents[resident_].id : ""},
        {"message_id",resident_ >= 0 ? definition_->residents[resident_].messageId : 0},
        {"page",conversation_ ? conversation_->pageIndex() : 0},{"text",text()},
        {"waiting",waiting()},{"answered",answered_},{"answer",answered_ ? choice_ : -1},
        {"conversations",spoken}};
}
}
