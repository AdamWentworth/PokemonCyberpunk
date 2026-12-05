#pragma once

#include "game/field/ExplorationScene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include <type_traits>
#include <variant>

namespace cyberpunk::field {

struct WesProperty {
    const char* id;
    const char* section;
    const char* label;
    float minimum, maximum, step;
    using Member = std::variant<float engine::collision::CharacterSettings::*,
        float engine::camera::ExplorationCameraSettings::*, float glm::vec3::*, float OutskirtEncounterScene::*>;
    Member member;
    bool angleDegrees = false;
};

inline constexpr const char* wesMovement = "Character Movement";
inline constexpr const char* wesBoom = "Spring Arm";
inline constexpr const char* wesCamera = "Follow Camera";
using WesController = engine::collision::CharacterSettings;
using WesCamera = engine::camera::ExplorationCameraSettings;
inline constexpr std::array wesProperties{
    WesProperty{"capsule-radius","Capsule Collision","Radius (m)",.10f,.65f,.01f,&WesController::radius},
    WesProperty{"capsule-half-height","Capsule Collision","Half height (m)",.50f,1.35f,.01f,&OutskirtEncounterScene::playerCapsuleHalfHeight},
    WesProperty{"walk-speed",wesMovement,"Walk speed (m/s)",.1f,12,.1f,&WesController::walkSpeed},
    WesProperty{"run-speed",wesMovement,"Run speed (m/s)",.2f,20,.1f,&WesController::runSpeed},
    WesProperty{"gravity",wesMovement,"Gravity (m/s^2)",0,40,.1f,&WesController::gravity},
    WesProperty{"terminal-speed",wesMovement,"Terminal fall speed (m/s)",1,100,1,&WesController::terminalFallSpeed},
    WesProperty{"floor-angle",wesMovement,"Walkable floor angle (degrees)",1,80,1,&WesController::maxSlopeDegrees},
    WesProperty{"step-height",wesMovement,"Max step height (m)",0,1,.01f,&WesController::stepHeight},
    WesProperty{"floor-snap",wesMovement,"Floor snap distance (m)",0,.5f,.01f,&WesController::floorSnapDistance},
    WesProperty{"pivot-x",wesBoom,"Pivot offset X (m)",-3,3,.05f,&glm::vec3::x},
    WesProperty{"pivot-height",wesBoom,"Pivot offset height (m)",-1,3,.05f,&glm::vec3::y},
    WesProperty{"pivot-z",wesBoom,"Pivot offset Z (m)",-3,3,.05f,&glm::vec3::z},
    WesProperty{"min-boom",wesBoom,"Minimum zoom distance (m)",.1f,30,.1f,&WesCamera::minDistance},
    WesProperty{"max-boom",wesBoom,"Maximum zoom distance (m)",.5f,60,.1f,&WesCamera::maxDistance},
    WesProperty{"boom-length",wesBoom,"Target arm length (m)",.5f,30,.1f,&WesCamera::desiredDistance},
    WesProperty{"boom-yaw",wesBoom,"Starting yaw (degrees)",-180,180,1,&WesCamera::initialYawRadians,true},
    WesProperty{"boom-pitch",wesBoom,"Starting pitch (degrees)",-80,80,1,&WesCamera::initialPitchRadians,true},
    WesProperty{"follow-lag",wesBoom,"Follow half-life (s)",0,2,.01f,&WesCamera::followHalfLifeSeconds},
    WesProperty{"recovery-lag",wesBoom,"Obstruction recovery half-life (s)",0,2,.01f,&WesCamera::recoveryHalfLifeSeconds},
    WesProperty{"probe-radius",wesBoom,"Collision probe radius (m)",.01f,1,.01f,&WesCamera::probeRadius},
    WesProperty{"probe-margin",wesBoom,"Collision margin (m)",0,.5f,.01f,&WesCamera::safetyMargin},
    WesProperty{"fov",wesCamera,"Vertical field of view (degrees)",15,110,1,&WesCamera::verticalFovDegrees},
    WesProperty{"near-plane",wesCamera,"Near clip (m)",.01f,2,.01f,&WesCamera::nearPlane},
    WesProperty{"far-plane",wesCamera,"Far clip (m)",10,1000,5,&WesCamera::farPlane},
    WesProperty{"interaction-radius","Interaction","Willie interaction radius (m)",.51f,4.99f,.05f,&OutskirtEncounterScene::interactionRadius}
};

inline const WesProperty* findWesProperty(std::string_view id) {
    const auto prop=std::ranges::find_if(wesProperties,[id](const auto& item){return item.id==id;});
    return prop==wesProperties.end()?nullptr:&*prop;
}

template<class Scene>
decltype(auto) wesPropertyValue(Scene& scene,const WesProperty& property) {
    return std::visit([&](auto member)->decltype(auto) {
        using Member=decltype(member);
        if constexpr(std::is_same_v<Member,float WesController::*>) return (scene.playerController.*member);
        else if constexpr(std::is_same_v<Member,float WesCamera::*>) return (scene.camera.*member);
        else if constexpr(std::is_same_v<Member,float glm::vec3::*>) return (scene.camera.pivotOffset.*member);
        else return (scene.*member);
    },property.member);
}

} // namespace cyberpunk::field
