#pragma once

#include "engine/character/CharacterProperties.h"

#include <cmath>
#include <filesystem>
#include <map>
#include <nlohmann/json.hpp>

namespace cyberpunk::field {

using CharacterOverrides = std::map<std::string, float, std::less<>>;

struct CharacterPrefab {
    std::filesystem::path path;
    std::string bytes, name, model, idleAnimation;
    engine::character::CharacterTuning defaults;
    float interactionRadius = 2.f;
};

struct CharacterPrefabEdit {
    const CharacterPrefab& original;
    std::string replacement;
};

inline bool hasCharacterProperty(const engine::character::CharacterProperty& property, bool player) {
    using namespace engine::character;
    return player || property.section == capsuleSection;
}

inline bool validCharacterOverride(std::string_view id, float value, bool player) {
    if (id == "interaction-radius") return player && value >= .51f && value <= 4.99f;
    const auto* property = engine::character::findCharacterProperty(id);
    return property && hasCharacterProperty(*property,player) && value >= property->minimum && value <= property->maximum;
}

inline void applyCharacterOverrides(engine::character::CharacterTuning& tuning, float& interactionRadius,
    const CharacterOverrides& overrides, bool player) {
    for (const auto& [id, value] : overrides) {
        if (!validCharacterOverride(id, value, player)) {
            throw std::runtime_error("Invalid character property: " + id);
        }
        if (id == "interaction-radius") {
            interactionRadius = value;
        } else {
            const auto& property = *engine::character::findCharacterProperty(id);
            engine::character::characterPropertyValue(tuning, property) =
                property.angleDegrees ? glm::radians(value) : value;
        }
    }
    if (tuning.capsuleHalfHeight < tuning.controller.radius) {
        throw std::runtime_error("Capsule half height must be at least its radius");
    }
    tuning.controller.cylinderHalfHeight = tuning.capsuleHalfHeight - tuning.controller.radius;
    if (!std::isfinite(tuning.controller.walkSpeed) || !std::isfinite(tuning.controller.runSpeed) ||
        tuning.controller.walkSpeed <= 0.f || tuning.controller.runSpeed <= tuning.controller.walkSpeed) {
        throw std::runtime_error("Run speed must exceed a positive walk speed");
    }
    const auto& camera = tuning.camera;
    if (!(camera.minDistance <= camera.desiredDistance && camera.desiredDistance <= camera.maxDistance) ||
        !(camera.nearPlane < camera.farPlane) ||
        !std::isfinite(camera.pivotOffset.x) || !std::isfinite(camera.pivotOffset.y) || !std::isfinite(camera.pivotOffset.z)) {
        throw std::runtime_error("Invalid character camera zoom, clip planes or pivot");
    }
}

} // namespace cyberpunk::field
