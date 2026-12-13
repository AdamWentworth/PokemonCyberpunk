#include "editor/OutskirtOutliner.h"

#include "game/field/ExplorationSession.h"
#include "game/field/presentation/ExplorationPresentation.h"

#include <glm/gtc/type_ptr.hpp>
#include <glm/trigonometric.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <utility>

namespace cyberpunk::editor {
namespace {
using Row = OutskirtOutlinerRow;
using Placement = Row::Placement;

std::array<float,3> coordinates(glm::vec3 v) { return {v.x,v.y,v.z}; }

using engine::editor::EditorProjectCommandField;
using engine::editor::EditorProjectCommandFieldKind;

EditorProjectCommandField measured(const char* id, const char* label, float value) {
    return {.id=id,.displayName=label,.kind=EditorProjectCommandFieldKind::Float,.defaultFloat=value};
}

std::string sceneLabel(std::string label) {
    bool first = true;
    for (auto& ch : label) {
        if (ch == '-' || ch == '_') ch = ' ';
        if (first) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        first = ch == ' ';
    }
    return label;
}

void appendBattle(std::vector<Row>& rows, const nlohmann::json& cast, battle::BattlePlacement placement) {
    rows.push_back({"outskirt/battle-manager","Battle Manager","Runs the Willie encounter and its Battle preview.",
                    "Battle Controller","Battle",{}});
    struct Slot { const char* id; const char* label; const char* folder; };
    constexpr Slot slots[]{
        {"ally-left","Player Pokemon 1","Battle/Player Team"},
        {"ally-right","Player Pokemon 2","Battle/Player Team"},
        {"opponent-left","Opponent Pokemon 1","Battle/Opponent Team"},
        {"opponent-right","Opponent Pokemon 2","Battle/Opponent Team"},
        {"ally-trainer","Player Trainer","Battle/Player Team"},
        {"opponent-trainer","Opponent Trainer","Battle/Opponent Team"}
    };
    for (const auto& slot : slots) {
        const auto actor = std::ranges::find_if(cast,[&](const auto& candidate) {
            return candidate.is_object() && candidate.contains("slot") && candidate["slot"] == slot.id;
        });
        if (actor == cast.end() || !actor->contains("display_name") || !(*actor)["display_name"].is_string()) continue;
        const auto name = (*actor)["display_name"].get<std::string>();
        const auto id = std::string(slot.id);
        const auto authored = [&](const char* field, float fallback) {
            const auto value = actor->find(field);
            return value != actor->end() && value->is_number() ? value->get<float>() : fallback;
        };
        const float yaw=authored("yaw_degrees",0.f)+placement.yawDegrees();
        rows.push_back({"outskirt/battle-cast/"+id,name,
            "Frame the cast start in Scene. Open the Battle Game preview to see the actor.",
            "Battle Character",slot.folder,{},Row::Character::None,nullptr,nullptr,"Battle Cast",{
                measured("facing","Starting yaw (degrees)",yaw),
                measured("scale","Model scale",authored("scale",1.f))}});
        const auto position = actor->find("position");
        if (position == actor->end() || !position->is_array() || position->size() != 3 ||
            !std::ranges::all_of(*position,[](const auto& value){ return value.is_number(); })) continue;
        const auto at = position->get<std::array<float,3>>();
        const glm::vec3 center = placement.point(glm::make_vec3(at.data()));
        if (!(std::isfinite(center.x)&&std::isfinite(center.y)&&std::isfinite(center.z))) continue;
        const auto scale=authored("scale",1.f);
        rows.back().placement=Placement{center,{.48f,.75f,.48f},yaw,false,scale};
        rows.push_back({"outskirt/battle-anchor/"+id,slot.label,
            "Starting position from the battle cast. Move Battle arena to move these marks as a group.",
            "Battle Marker","Battlefield Layout",Placement{center,{.48f,.25f,.48f},yaw}});
    }
    const auto count=std::ranges::count(rows,std::string_view("Battle Character"),&Row::type);
    const auto controller=std::ranges::find(rows,std::string_view("outskirt/battle-manager"),&Row::id);
    controller->detailCategory="Battle Setup";
    controller->details={measured("cast-count","Cast entries",static_cast<float>(count))};
}

void appendProfile(std::vector<Row>& rows, const environment::OutdoorProfile& profile) {
    constexpr auto fixtureFolder = "Day and Night/Night Fixtures";
    for (const auto& fixture : profile.fixtures) {
        if (!fixture.rectangle) continue;
        const auto& rect = *fixture.rectangle;
        rows.push_back({"outskirt/rect-light/"+fixture.id,sceneLabel(fixture.id),
            "Area emitter from the prepared station lighting profile.",
            "Area Light",fixtureFolder,Placement{glm::make_vec3(rect.position.data()),{.55f,.35f,.55f}},
            Row::Character::None,nullptr,nullptr,"Rectangular Emitter",{
                measured("range","Range (m)",rect.range),
                measured("width","Source width (m)",2*glm::length(glm::make_vec3(rect.halfU.data()))),
                measured("height","Source height (m)",2*glm::length(glm::make_vec3(rect.halfV.data()))),
                measured("red","Linear radiance R",rect.radiance[0]),
                measured("green","Linear radiance G",rect.radiance[1]),
                measured("blue","Linear radiance B",rect.radiance[2])}});
    }
    for (std::size_t i=0; i<profile.lights.size(); ++i) {
        const auto& light = profile.lights[i];
        if (std::ranges::none_of(light.intensity,[](float channel){return channel>0;})) continue;
        const auto number = std::to_string(i+1);
        rows.push_back({"outskirt/point-light/"+number,"Station Fixture Light "+number,
            "Shared point-light source for fixtures in the prepared station lighting profile.",
            "Point Light",fixtureFolder,Placement{glm::make_vec3(light.position.data()),{.36f,.36f,.36f}},
            Row::Character::None,nullptr,nullptr,"Point Emitter",{
                measured("range","Range (m)",light.radius),
                measured("red","Profile intensity R",light.intensity[0]),
                measured("green","Profile intensity G",light.intensity[1]),
                measured("blue","Profile intensity B",light.intensity[2])}});
    }
    for (std::size_t i=0; i<profile.puddles.size(); ++i) {
        const auto& pocket = profile.puddles[i];
        const auto number = std::to_string(i+1);
        rows.push_back({"outskirt/puddle/"+number,"Puddle Basin "+number,
            "Basin from the prepared ground profile. Rain and wetness determine the visible water.",
            "Surface Volume","Weather/Puddle Basins",Placement{{pocket[0],0,pocket[1]},{pocket[2],.16f,pocket[3]}},
            Row::Character::None,nullptr,nullptr,"Puddle Footprint",{
                measured("width","Width along X (m)",2*pocket[2]),
                measured("depth","Depth along Z (m)",2*pocket[3])}});
    }
}
} // namespace

engine::editor::EditorProjectLayoutObject OutskirtOutlinerRow::object(const field::ExplorationSession& session) const {
    using namespace engine::editor;
    EditorProjectLayoutObject result{
        .stableId=id.c_str(),.displayName=name.c_str(),.typeName=type,.reason=reason.c_str(),
        .targetKind=targetKind,.categoryPath=folder,.prefabAssetId=sourceAsset,.capabilities=EditorProjectLayoutReadOnlyDetails,
        .viewportMask=EditorProjectLayoutViewportNone};
    auto pose = placement;
    if (character != Character::None) {
        const bool wes = character == Character::Wes;
        const auto& state = wes ? session.player() : session.npc();
        const auto yaw = wes ? session.playerFacing() : session.encounterScene()->willieYawRadians;
        pose = Placement{state.center,{.4f,.9f,.4f},glm::degrees(yaw),true};
    }
    if (pose) {
        result.coordinateSystem = "World metres (X / height / Z)";
        result.sourceTranslation = result.translation = coordinates(pose->position);
        result.sourceRotationDegrees = result.rotationDegrees = {0,pose->yawDegrees,0};
        result.sourceScale = result.scale = {pose->scale,pose->scale,pose->scale};
        result.boundsMinimum = coordinates(pose->position-pose->half);
        result.boundsMaximum = coordinates(pose->position+pose->half);
        if (pose->pickable) result.viewportMask = EditorProjectLayoutViewportScene;
    }
    return result;
}

std::vector<OutskirtOutlinerRow> outskirtOutlinerRows(
    const field::OutskirtEncounterScene& scene, const nlohmann::json& cast, bool hasBattle) {
    std::vector<Row> rows{
        {"outskirt/wes","Wes","The playable trainer. Player Start owns his opening position and facing.",
         "Wes Player Character","",{},Row::Character::Wes,nullptr,"player-character"},
        {"outskirt/willie","Willie","The overworld encounter character. His start is set by the active scene.",
         "Character","Characters",{},Row::Character::Willie},
        {"outskirt/sky","Sky","Atmosphere and cloud rendering use the active World Environment.",
         "Sky Atmosphere","",{}},
        {"outskirt/skylight","Sky Light","Sky and ambient illumination come from the World Environment.",
         "Sky Light","",{}},
        {"outskirt/sun","Sun","Directional sunlight follows the World Environment time of day.",
         "Directional Light","",{}},
        {"outskirt/day-night","Day and Night","Controls the world clock, sun, moon and sky together. The station's World Environment preset saves time-of-day overrides.",
         "Day/Night Controller","Day and Night",{}},
        {"outskirt/moonlight","Moonlight","Directional moonlight follows the World Environment time of day.",
         "Directional Light","Day and Night",{},Row::Character::None,nullptr,"moonlight"},
        {"outskirt/moon","Moon Crescent","The atmosphere renders the moon disk using the current time of day.",
         "Sky","Day and Night",{},Row::Character::None,nullptr,"moon"},
        {"outskirt/exposure","Outskirt Exposure","The World Environment supplies exposure to the active Outskirt view.",
         "Exposure Settings","Day and Night",{}},
        {"outskirt/rain","Outdoor Rain","The active rain system drives precipitation, surface water, and shelter-aware effects. The station's World Environment preset saves rain overrides.",
         "Weather Controller","Weather",{}},
        {"outskirt/weather-audio","Weather Audio","Wind and rain audio follow the local weather and shelter state.",
         "Ambient Sound","Weather",{}}
    };
    if (hasBattle) appendBattle(rows,cast,scene.layout ? scene.layout->battlePlacement() : battle::BattlePlacement{});
    if (scene.layout) {
        const auto arena = scene.layout->battlePlacement().center;
        const auto half = scene.layout->battleGuideHalfSize();
        struct Edge { const char* direction; glm::vec3 center, halfSize; };
        const Edge edges[]{
            {"North",{0,.28f,-half.y},{half.x,.12f,.12f}},
            {"East",{half.x,.28f,0},{.12f,.12f,half.y}},
            {"South",{0,.28f,half.y},{half.x,.12f,.12f}},
            {"West",{-half.x,.28f,0},{.12f,.12f,half.y}}
        };
        for (const auto& edge : edges) {
            rows.push_back({std::string("outskirt/battle-edge/")+edge.direction,std::string(edge.direction)+" Edge",
                "This guide follows the authored Battle arena position.",
                "Battle Marker","Battlefield Layout",Placement{arena+edge.center,edge.halfSize}});
        }
    }
    if (scene.outdoorProfile) appendProfile(rows,*scene.outdoorProfile);

    for (const auto& box : scene.collisionBoxes) {
        const float sinPitch = std::abs(std::sin(box.pitch));
        const float cosPitch = std::abs(std::cos(box.pitch));
        const glm::vec3 half{box.half.x,cosPitch*box.half.y+sinPitch*box.half.z,
                             cosPitch*box.half.z+sinPitch*box.half.y};
        rows.push_back({"outskirt/collision/"+box.name,box.name,
            "Collision from the active encounter scene.",
            box.sensor?"Trigger Volume":"Collision Volume","Environment/Collision",
            Placement{box.center,half,glm::degrees(box.yaw)},Row::Character::None,nullptr,nullptr,"Collision Shape",{
                measured("width","Box width (m)",2*box.half.x),
                measured("height","Box height (m)",2*box.half.y),
                measured("depth","Box depth (m)",2*box.half.z),
                measured("pitch","Box pitch (degrees)",glm::degrees(box.pitch)),
                measured("yaw","Box yaw (degrees)",glm::degrees(box.yaw)),
                {.id="sensor",.displayName="Trigger only",.defaultBoolean=box.sensor}}});
    }
    if (scene.story) {
        for (const auto& actor : scene.story->actors) {
            const bool truck = actor.id == "truck";
            rows.push_back({"outskirt/story/"+actor.id,truck?"Departure Truck":sceneLabel(actor.id),
                "The recovered departure sequence animates this actor at runtime.",
                truck?"Animated Model":"Character","Characters/Departure Story",{}});
        }
        for (const auto& [name,camera] : scene.story->cameras) {
            rows.push_back({"outskirt/story-camera/"+name,sceneLabel(name),
                "A camera from the recovered departure sequence.",
                "Camera","Outskirt Stand/Story Cameras",
                Placement{camera.position,{.45f,.45f,.45f},glm::degrees(camera.yawRadians)},
                Row::Character::None,nullptr,nullptr,"Camera",{
                    measured("fov","Vertical field of view (degrees)",camera.verticalFovDegrees),
                    measured("pitch","Pitch (degrees)",glm::degrees(camera.pitchRadians))}});
        }
    }
    if (scene.interior) {
        rows.push_back({"outskirt/interior","Colosseum Interior","The recovered interior is loaded through the door during Game preview.",
            "Environment","Outskirt Stand/Interior",{},Row::Character::None,"outskirt/reference/interior"});
        for (const auto& resident : scene.interior->residents) {
            rows.push_back({"outskirt/interior/"+resident.id,sceneLabel(resident.id),
                "This resident appears inside the stand in the Colosseum Game preview.",
                "Character","Outskirt Stand/Interior/Residents",{},Row::Character::None,nullptr,nullptr,"Interaction",{
                    measured("interaction-radius","Interaction radius (m)",resident.radius)}});
        }
        const auto& door = scene.interior->enter;
        rows.push_back({"outskirt/interior-entrance","Stand Entrance","Crossing this trigger loads the playable Colosseum interior.",
            "Trigger Volume","Outskirt Stand",Placement{{(door.xMin+door.xMax)*.5f,(door.yMin+door.yMax)*.5f,door.z},
                {(door.xMax-door.xMin)*.5f,(door.yMax-door.yMin)*.5f,.2f}}});
    }
    return rows;
}

void appendOutskirtDressing(std::vector<OutskirtOutlinerRow>& rows, const field::StationLayout& layout,
                            const field::presentation::ExplorationPresentation& presentation) {
    using Bounds = std::pair<glm::vec3,glm::vec3>;
    constexpr std::string_view prefix="Terrain rock ", suffix=" LOD0";
    const auto& outdoor = presentation.outdoorAsset();
    if (!outdoor) return;
    std::vector<std::optional<Bounds>> bounds(outdoor->nodes.size());
    for (const auto& primitive : outdoor->primitives) {
        if (!primitive.boundsValid || primitive.nodeIndex<0 ||
            static_cast<std::size_t>(primitive.nodeIndex)>=outdoor->nodes.size()) continue;
        const auto& node = outdoor->nodes[primitive.nodeIndex];
        const std::string_view name(node.name);
        if (!name.starts_with(prefix) || !name.ends_with(suffix) || name=="Terrain rock 033 LOD0") continue;
        const auto min = glm::make_vec3(primitive.boundsMin.data());
        const auto max = glm::make_vec3(primitive.boundsMax.data());
        const auto half = (max-min)*.5f;
        const auto& transform = node.defaultGlobal;
        const auto center = glm::vec3(transform*glm::vec4((min+max)*.5f,1));
        const auto extent = glm::abs(glm::vec3(transform[0]))*half.x+
                            glm::abs(glm::vec3(transform[1]))*half.y+
                            glm::abs(glm::vec3(transform[2]))*half.z;
        auto& merged = bounds[primitive.nodeIndex];
        if (merged) {
            merged->first = glm::min(merged->first,center-extent);
            merged->second = glm::max(merged->second,center+extent);
        } else {
            merged = Bounds{center-extent,center+extent};
        }
    }
    for (std::size_t i=0; i<bounds.size(); ++i) {
        if (!bounds[i]) continue;
        const auto& [low,high] = *bounds[i];
        const auto& name = outdoor->nodes[i].name;
        const auto number = name.substr(prefix.size(),name.size()-prefix.size()-suffix.size());
        rows.push_back({"outskirt/rock/"+number,"Terrain Rock "+number,
            "Station geometry from the prepared environment. Its lower-detail meshes share this row.",
            "Static Mesh","Environment/Forecourt Detail/Rocks",Placement{(low+high)*.5f,(high-low)*.5f,0,true},
            Row::Character::None,nullptr,"rock"});
    }
    for (const auto& plant : presentation.authoredShrubs()) {
        if (!layout.contains({plant.position.x,plant.position.z})) continue;
        const auto number = std::to_string(plant.identity-(std::uint64_t{1}<<32));
        rows.push_back({"outskirt/shrub/"+number,"Forecourt Shrub "+number,
            "Placement from the prepared vegetation package. Wind animation and level of detail stay with its vegetation system.",
            "Vegetation","Environment/Forecourt Detail/Shrubs",Placement{plant.position,{.65f,.65f,.65f},0,true}});
    }
}

} // namespace cyberpunk::editor
