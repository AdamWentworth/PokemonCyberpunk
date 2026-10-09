#include "game/battle/presentation/BattleMoveEffects.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <stdexcept>

namespace cyberpunk::battle::presentation {
namespace {
void require(bool passed, const std::string& error) {
    if (!passed)
        throw std::runtime_error(error);
}
} // namespace
glm::vec3 statCasterPosition(const BattleMoveEffectScene& scene, int slot) {
    return scene.animatedPart(slot).value_or(
        scene.assets.actors()[slot].position +
        glm::vec3(0, scene.assets.actors()[slot].focusHeight, 0));
}
BattleMoveEffectBinding bindMoveEffect(const BattleMoveEffectScene& scene,
                                       const battle::MovePresentation& move, int phase, int slot) {
    require(slot >= 0 && slot < 4, "Invalid move effect slot");
    const auto& action = scene.rules.at("current_action");
    const bool biteAction = action.is_object() && action.value("vfx_cue", "") == "bite";
    const bool confusionAction = action.is_object() && action.value("vfx_cue", "") == "confusion";
    auto position = scene.assets.authoredCast() ? scene.assets.actors()[slot].position
                                                : scene.fallbackPositions[slot];
    float yaw = 0.0f;
    float scale = 1.0f;
    if (!biteAction && !confusionAction)
        yaw =
            std::atan2(scene.camera.position.x - position.x, scene.camera.position.z - position.z);
    if (battle::lowersOpponentStat(move.behavior) && scene.assets.authoredCast()) {
        position = statCasterPosition(scene, slot);
        position.y -= .45f;
        scale = .5f;
    }
    if (move.behavior == battle::MoveBehavior::SideBarrier) {
        scale = .5f;
        const float centerY =
            scene.assets.authoredCast() ? scene.assets.actors()[slot].focusHeight : .8f;
        position.y += centerY + .2178291f * scale - .45f;
    }
    if (move.id == "swift" && scene.assets.authoredCast()) {
        const auto casterPosition = scene.assets.actors()[action.at("actor").get<int>()].position;
        glm::vec3 destination(0);
        if (phase == 0) {
            for (const auto& targetSlot : action.at("targets"))
                destination += scene.assets.actors()[targetSlot.get<int>()].position;
            destination /= static_cast<float>(action.at("targets").size());
        } else
            destination = position;
        const auto direction = destination - casterPosition;
        yaw = std::atan2(-direction.z, direction.x);
        const glm::vec3 anchor = phase == 0 ? glm::vec3(-2.70f, .60f, 0) : glm::vec3(0, .55f, 0);
        position -= glm::mat3(glm::rotate(glm::mat4(1), yaw, glm::vec3(0, 1, 0))) * anchor;
    }
    if (biteAction && phase == 0 && scene.assets.authoredCast()) {
        const auto& actor = scene.assets.actors()[slot];
        yaw = actor.yawRadians;
        const auto binding = actor.moveAnimations.find("bite");
        const float forward =
            binding == actor.moveAnimations.end() ? .6f : binding->second.attackVfxForward;
        position += glm::vec3(std::sin(yaw), 0.0f, std::cos(yaw)) * forward;
        scale = .4f;
    } else if (biteAction && phase == 1 && scene.assets.authoredCast()) {
        const auto effectCamera = scene.effectCamera(1, position);
        require(effectCamera.has_value(), "Missing cached Bite damage camera");
        yaw = std::atan2(effectCamera->position.x - position.x,
                         effectCamera->position.z - position.z);
    } else if (confusionAction && scene.assets.authoredCast()) {
        const auto effectCamera = scene.effectCamera(phase, position);
        require(effectCamera.has_value(), "Missing cached Confusion camera");
        yaw = std::atan2(effectCamera->position.x - position.x,
                         effectCamera->position.z - position.z);
        scale = phase == 0 ? 1.05f : .8f;
    }
    const auto audioPosition = move.id == "swift" && scene.assets.authoredCast()
                                   ? scene.assets.actors()[slot].position
                                   : position;
    return {{position.x, position.y + .45f, position.z}, audioPosition, yaw, scale};
}
} // namespace cyberpunk::battle::presentation
