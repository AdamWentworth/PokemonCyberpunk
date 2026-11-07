#include "game/battle/MovePresentation.h"
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

using namespace cyberpunk::battle;
using Json = nlohmann::json;
int main(int argc, char **argv) try {
    if (argc != 2)
        throw std::runtime_error("Expected captured move definitions");
    const auto expected = Json::parse(std::ifstream(argv[1]));
    Json actual = Json::array();
    for (const auto &move : movePresentations) {
        const char *behavior = nullptr;
        switch (move.behavior) {
        case MoveBehavior::Damage:
            behavior = "Damage";
            break;
        case MoveBehavior::Heal:
            behavior = "Heal";
            break;
        case MoveBehavior::AllyBoost:
            behavior = "AllyBoost";
            break;
        case MoveBehavior::SideBarrier:
            behavior = "SideBarrier";
            break;
        case MoveBehavior::Spread:
            behavior = "Spread";
            break;
        case MoveBehavior::LowerAttack:
            behavior = "LowerAttack";
            break;
        case MoveBehavior::LowerDefense:
            behavior = "LowerDefense";
            break;
        }
        Json packages = Json::array();
        for (const auto *package : move.packages)
            packages.push_back(package ? Json(package) : Json(nullptr));
        actual.push_back(
            {{"id", move.id},
             {"name", move.name},
             {"motion", move.motion == AttackMotion::Physical ? "Physical" : "Special"},
             {"animationTick", move.animationTick},
             {"attackTick", move.attackTick},
             {"damageTick", move.damageTick},
             {"recoilTick", move.recoilTick},
             {"completionTick", move.completionTick},
             {"recoilRate", move.recoilRate},
             {"unscaledRecoilRoot", move.unscaledRecoilRoot},
             {"packages", packages},
             {"behavior", behavior},
             {"healTick", move.healTick},
             {"targetCameraTick", move.targetCameraTick},
             {"attackPlaybackRate", move.attackPlaybackRate},
             {"environmentStartTick", move.environmentStartTick}});
        if (findMovePresentation(move.id) != &move || findMovePresentation(move.name) != &move ||
            move.cameraCutTick() !=
                (move.targetCameraTick > 0 ? move.targetCameraTick : move.damageTick))
            throw std::runtime_error("Move lookup/camera boundary changed");
    }
    if (actual != expected || actual.size() != 13 || findMovePresentation("unknown"))
        throw std::runtime_error("Move definitions differ from committed registered values/defaults");
    std::cout << "All thirteen move definitions, defaults, packages and lookups match the registry\n";
    return 0;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
