#include "game/field/OutskirtStory.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <unordered_set>
#include <glm/gtc/constants.hpp>

namespace cyberpunk::field {
namespace {
using json = nlohmann::json;
void require(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error("Outskirt story: " + message);
}
json read(const std::filesystem::path& path) {
    std::ifstream stream(path);
    require(bool(stream), "cannot read " + path.string());
    return json::parse(stream);
}
glm::vec3 vector(const json& value) {
    require(value.is_array() && value.size() == 3, "expected three coordinates");
    const glm::vec3 v(value[0].get<float>(), value[1].get<float>(), value[2].get<float>());
    require(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z), "nonfinite coordinates");
    return v;
}
float number(const json& j, const char* key, float fallback) {
    const float value = j.value(key, fallback);
    require(std::isfinite(value), std::string("nonfinite ") + key);
    return value;
}
std::vector<engine::narrative::SequenceStep> sequence(const OutskirtStoryDefinition& definition) {
    std::vector<engine::narrative::SequenceStep> result;
    for (const auto& step : definition.steps) result.push_back(step.sequence);
    return result;
}
json vec(glm::vec3 v) { return {v.x, v.y, v.z}; }
}
std::shared_ptr<const OutskirtStoryDefinition> loadOutskirtStory(
    const std::string& scenePath, const std::string& depotPath) {
    const auto source = read(scenePath);
    require(source.at("schema") == "cyberpunk-outskirt-story-v1", "unexpected scene schema");
    const std::filesystem::path depot(depotPath);
    const auto dialogue = read(depot / "dialogue.json");
    require(dialogue.at("schema") == "cyberpunk-outskirt-dialogue-v1", "unexpected dialogue schema");
    require(dialogue.at("source_archive_sha256") == source.at("source_archive_sha256"), "dialogue source mismatch");
    auto result = std::make_shared<OutskirtStoryDefinition>();
    const auto handoff = read(depot / "camera_return.json");
    require(handoff.at("schema") == "cyberpunk-outskirt-camera-return-v1" &&
            handoff.at("duration_ticks") == 60 && handoff.at("sample_ticks") == 2,
            "invalid recovered camera return profile");
    result->returnRadialScales = handoff.at("radial_scales").get<std::vector<float>>();
    require(result->returnRadialScales.size()==31 && result->returnRadialScales.front()==1 &&
            result->returnRadialScales.back()==1, "camera return curve must have continuous endpoints");
    for (float scale : result->returnRadialScales)
        require(std::isfinite(scale) && scale>=.5f && scale<=1.5f, "invalid camera return radius");
    result->wesSpawn = vector(source.at("wes_spawn"));
    result->triggerCenter = vector(source.at("trigger").at("center"));
    result->triggerRadius = number(source.at("trigger"), "radius", 0);
    require(result->triggerRadius > 0 && result->triggerRadius < 5, "invalid approach trigger radius");
    require(glm::distance(result->wesSpawn, result->triggerCenter) > result->triggerRadius,
        "player must spawn outside the approach trigger");
    result->willieSpawn = vector(source.at("willie_spawn"));
    result->willieYaw = glm::radians(number(source, "willie_yaw_degrees", 90));
    std::unordered_set<std::string> ids;
    for (const auto& value : source.at("actors")) {
        StoryActor actor;
        actor.id = value.at("id").get<std::string>();
        const std::filesystem::path relative(value.at("model").get<std::string>());
        require(!actor.id.empty() && ids.insert(actor.id).second, "duplicate/empty actor ID");
        require(!relative.empty() && !relative.is_absolute() && !relative.has_root_name(), "model must be depot relative");
        for (const auto& part : relative) require(part != "..", "model escapes depot");
        actor.model = (depot / relative).generic_string();
        result->actors.push_back(std::move(actor));
    }
    require(ids == std::unordered_set<std::string>{"truck", "folly", "trudly"}, "expected truck and both field actors");
    for (const auto& [id, value] : source.at("cameras").items()) {
        engine::camera::ExplorationCameraPose pose;
        pose.position = vector(value.at("position"));
        const auto rotation = vector(value.at("rotation_radians"));
        require(std::abs(rotation.x) < 1.55f && rotation.z == 0, "camera supports bounded pitch/yaw, without roll");
        pose.forward = glm::normalize(glm::vec3(-std::sin(rotation.y) * std::cos(rotation.x),
            std::sin(rotation.x), -std::cos(rotation.y) * std::cos(rotation.x)));
        pose.up = glm::normalize(glm::cross(glm::cross(pose.forward, glm::vec3(0,1,0)), pose.forward));
        pose.lookTarget = pose.position + pose.forward;
        pose.verticalFovDegrees = number(value, "fov_degrees", 45);
        require(pose.verticalFovDegrees > 5 && pose.verticalFovDegrees < 120, "invalid camera FOV");
        pose.nearPlane = .05f; pose.farPlane = 100;
        result->cameras.emplace(id, pose);
    }
    for (const auto& value : source.at("steps")) {
        StoryStep step;
        step.sequence.id = value.at("id").get<std::string>();
        const int duration = value.value("duration_ticks", 0);
        require(duration >= 0 && duration <= 36000, "invalid step duration");
        step.sequence.durationTicks = static_cast<std::uint32_t>(duration);
        step.camera = value.at("camera").get<std::string>();
        step.returnToPlayer = value.value("return_to_player", false);
        require(!step.returnToPlayer || (duration==60 && !value.contains("message_id") &&
                &value == &source.at("steps").back()), "camera return must be the final 60-tick step");
        require(result->cameras.contains(step.camera), "unknown camera " + step.camera);
        if (value.contains("message_id")) {
            const auto& message = dialogue.at("messages").at(std::to_string(value.at("message_id").get<int>()));
            step.sequence.pages = message.at("pages").get<std::vector<std::string>>();
            step.speaker = message.at("speaker").get<std::string>();
        }
        std::unordered_set<std::string> tracked;
        for (const auto& track : value.at("actors")) {
            StoryActorTrack actor;
            actor.actor = track.at("actor").get<std::string>();
            require(ids.contains(actor.actor) && tracked.insert(actor.actor).second, "unknown/duplicate actor track");
            int previous = -1;
            for (const auto& key : track.at("keys")) {
                StoryActorKey frame;
                frame.tick = key.at("tick").get<int>();
                require(frame.tick > previous && frame.tick <= (duration ? duration : 0), "invalid key time");
                if (previous < 0) require(frame.tick == 0, "actor track must start at tick zero");
                previous = frame.tick;
                frame.position = vector(key.at("position"));
                frame.yaw = glm::radians(number(key, "yaw_degrees", 0));
                frame.clip = key.at("clip").get<int>();
                frame.clipSeconds = number(key, "clip_seconds", 0);
                require(frame.clip >= 0 && frame.clip < 256 && frame.clipSeconds >= 0, "invalid animation cue");
                frame.loop = key.value("loop", true);
                frame.visible = key.value("visible", true);
                frame.attached = key.value("attached", false);
                require(!frame.attached || actor.actor != "truck", "truck cannot attach to itself");
                actor.keys.push_back(frame);
            }
            require(!actor.keys.empty(), "empty actor track");
            step.actors.push_back(std::move(actor));
        }
        require(tracked == ids, "each step must explicitly bind every actor");
        result->steps.push_back(std::move(step));
    }
    engine::narrative::SequencePlayer validated(sequence(*result));
    return result;
}
OutskirtStory::OutskirtStory(std::shared_ptr<const OutskirtStoryDefinition> definition)
    : definition_(std::move(definition)), player_(sequence(*definition_)) {}
void OutskirtStory::tick(bool confirmDown, bool enabled) { if (active()) player_.tick(confirmDown, enabled); }
bool OutskirtStory::tryStart(glm::vec3 playerPosition) {
    if (!pending() || glm::distance(playerPosition, definition_->triggerCenter) > definition_->triggerRadius) return false;
    startPosition_ = playerPosition;
    restart();
    return true;
}
void OutskirtStory::reset() { player_.restart(); started_ = skipped_ = false; }
void OutskirtStory::restart() { player_.restart(); ++playCount_; started_ = true; skipped_ = false; }
void OutskirtStory::skip() { player_.skip(); started_ = skipped_ = true; }
std::vector<StoryActorFrame> OutskirtStory::actors() const {
    std::vector<StoryActorFrame> frames;
    if (!active() && !pending()) return frames;
    const auto& step = definition_->steps[pending() ? 0 : player_.stepIndex()];
    const auto tick = pending() ? 0 : player_.stepTicks();
    for (const auto& track : step.actors) {
        auto next = std::upper_bound(track.keys.begin(), track.keys.end(), tick,
            [](std::uint64_t t, const StoryActorKey& key) { return t < static_cast<std::uint64_t>(key.tick); });
        const auto& previous = *(next - 1);
        StoryActorFrame frame;
        static_cast<StoryActorKey&>(frame) = previous;
        frame.actor = track.actor;
        frame.clipSeconds += static_cast<float>(tick - previous.tick) / 60.0f;
        if (next != track.keys.end() && previous.attached == next->attached) {
            const float amount = static_cast<float>(tick - previous.tick) / static_cast<float>(next->tick - previous.tick);
            frame.position = glm::mix(previous.position, next->position, amount);
            const float turn = std::remainder(next->yaw - previous.yaw, glm::two_pi<float>());
            frame.yaw += turn * amount;
        }
        frames.push_back(std::move(frame));
    }
    return frames;
}
bool OutskirtStory::returningCamera() const {
    return active() && definition_->steps.at(player_.stepIndex()).returnToPlayer;
}
engine::camera::ExplorationCameraPose OutskirtStory::camera(float aspect,
    const engine::camera::ExplorationCameraPose* follow) const {
    const auto& step = definition_->steps.at(player_.stepIndex());
    auto pose = definition_->cameras.at(step.camera);
    pose.aspectRatio = aspect;
    if (step.returnToPlayer) {
        require(follow != nullptr, "camera return needs the follow rig endpoint");
        const float t=std::min(static_cast<float>(player_.stepTicks())/60.0f,1.0f);
        if (t==0) return pose;
        if (t==1) { pose=*follow; pose.aspectRatio=aspect; return pose; }
        const auto pivot=follow->pivot;
        const auto from=pose.position-pivot, to=follow->position-pivot;
        const float startYaw=std::atan2(from.x,from.z), endYaw=std::atan2(to.x,to.z);
        const float yaw=startYaw+std::remainder(endYaw-startYaw,glm::two_pi<float>())*t;
        const float key=t*30;
        const auto index=std::min(static_cast<std::size_t>(key),std::size_t{29});
        const auto& scales=definition_->returnRadialScales;
        const float scale=glm::mix(scales[index],scales[index+1],key-static_cast<float>(index));
        const float radius=glm::mix(glm::length(glm::vec2(from.x,from.z)),
                                   glm::length(glm::vec2(to.x,to.z)),t)*scale;
        const auto aim=glm::mix(pose.position+pose.forward*glm::length(from),pivot,t);
        pose.position=pivot+glm::vec3(std::sin(yaw)*radius,glm::mix(from.y,to.y,t),std::cos(yaw)*radius);
        pose.forward=glm::normalize(aim-pose.position);
        pose.up=glm::normalize(glm::cross(glm::cross(pose.forward,glm::vec3(0,1,0)),pose.forward));
        pose.lookTarget=pose.position+pose.forward;
        pose.pivot=pivot;
        pose.yawRadians=std::atan2(-pose.forward.x,-pose.forward.z);
        pose.pitchRadians=std::asin(-pose.forward.y);
        pose.actualDistance=pose.desiredDistance=glm::length(pose.position-pivot);
        pose.verticalFovDegrees=glm::mix(pose.verticalFovDegrees,follow->verticalFovDegrees,t);
        pose.nearPlane=glm::mix(pose.nearPlane,follow->nearPlane,t);
        pose.farPlane=glm::mix(pose.farPlane,follow->farPlane,t);
    }
    return pose;
}
nlohmann::json OutskirtStory::state() const {
    json result{{"active", active()}, {"pending", pending()}, {"completed", started_ && !active()}, {"skipped", skipped_},
        {"start_position", vec(startPosition_)},
        {"play_count", playCount_}, {"step", active() ? player_.step()->id : pending() ? "awaiting-approach" : "complete"},
        {"step_tick", player_.stepTicks()}, {"page", player_.pageIndex()},
        {"camera_return", returningCamera()},
        {"text", text()}, {"waiting", waiting()}, {"actors", json::array()}};
    for (const auto& actor : actors()) result["actors"].push_back({{"id", actor.actor},
        {"position", vec(actor.position)}, {"yaw", actor.yaw}, {"clip", actor.clip},
        {"clip_seconds", actor.clipSeconds}, {"visible", actor.visible}, {"attached", actor.attached}});
    return result;
}
} // namespace cyberpunk::field
