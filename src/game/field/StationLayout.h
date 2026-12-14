#pragma once
#include <glm/glm.hpp>
#include "engine/scene/ActorComponents.h"
#include "engine/scene/LandscapeTerrain.h"
#include "engine/scene/MeshSurfacePaint.h"
#include "game/field/WorldMapTravel.h"
#include "game/battle/BattlePlacement.h"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <span>
#include <variant>
#include <nlohmann/json.hpp>

namespace cyberpunk::field {
inline constexpr char stationMarkerAssetId[]="station/marker-post";
inline constexpr char stationFuelPumpAssetId[]="station/fuel-pump";
inline constexpr char stationEnvironmentAssetId[]="station/environment";
inline constexpr char stationFuelCanopyAssetId[]="station/fuel-canopy";
inline constexpr char stationPumpIslandAssetId[]="station/pump-island";
inline constexpr char stationDesertStoneAssetId[]="station/desert-stone";
inline constexpr char stationDesertScrubAssetId[]="station/desert-scrub";
enum class StationPropKind { MarkerPost, FuelPump, DesertStone, DesertScrub };

constexpr const char* stationPropAssetId(StationPropKind kind) {
    switch(kind) {
    case StationPropKind::MarkerPost:return stationMarkerAssetId;
    case StationPropKind::FuelPump:return stationFuelPumpAssetId;
    case StationPropKind::DesertStone:return stationDesertStoneAssetId;
    case StationPropKind::DesertScrub:return stationDesertScrubAssetId;
    }
    return nullptr;
}
constexpr std::optional<StationPropKind> stationMeshPropKind(std::string_view id) {
    if(id==stationFuelPumpAssetId) return StationPropKind::FuelPump;
    if(id==stationDesertStoneAssetId) return StationPropKind::DesertStone;
    if(id==stationDesertScrubAssetId) return StationPropKind::DesertScrub;
    return {};
}
constexpr float stationMeshPropHeight(StationPropKind kind) {
    return kind==StationPropKind::FuelPump?.16f:.02f;
}

constexpr bool stationFoliageKind(StationPropKind kind) {
    return kind==StationPropKind::DesertScrub || kind==StationPropKind::DesertStone;
}

struct StationFoliageTransform {
    float scale=1, yaw=0;
    bool operator==(const StationFoliageTransform&) const = default;
};

struct StationLayoutPoint {
    std::string id;
    glm::vec2 position{};
    std::optional<std::string> editorFolder{};
    StationPropKind propKind=StationPropKind::MarkerPost;
    std::optional<StationFoliageTransform> foliage{};
    bool operator==(const StationLayoutPoint&) const = default;
};
struct StationBoundaryBox {
    glm::vec3 center{}, half{};
    float yaw = 0;
    int material = 0;
    bool solid = false;
};
using StationCamera=engine::scene::CameraActor;
using StationAreaLight=engine::scene::AreaLightActor;
struct StationWeather {
    std::string sky="clear";
    float hour=12, rain=0;
    bool mist=true, cycle=false;
    bool operator==(const StationWeather&) const = default;
};
using StationActorSettings=std::variant<StationCamera,StationAreaLight,StationWeather,engine::scene::ActorComponents>;
struct StationActorPreset {
    const char* id;
    const char* name;
    const char* folder;
    glm::vec3 position;
    StationActorSettings settings;
};
struct StationFollowZone {
    float distance, pivotHeight, eyeHeight, extraFov, downwardTilt, priority;
    bool operator==(const StationFollowZone&) const = default;
};
struct StationSlotTint {
    glm::vec3 color{1};
    std::string sharedTint{};
    bool operator==(const StationSlotTint&) const = default;
};
struct StationMaterialOverride {
    std::string source;
    std::uint32_t sourceSlot=0;
    bool baseColorOnly=false;
    std::string targetGeometry{},sourceGeometry{};
    bool operator==(const StationMaterialOverride&) const = default;
};
struct StationActor {
    std::string id, name, folder, preset;
    glm::vec3 position{};
    bool enabled=true;
    StationActorSettings settings;
    bool insideStand = false;
    bool meshCollision = false;
    std::optional<StationFollowZone> followZone{};
    std::string attachedTo{};
    std::string sharedTint{};
    std::map<std::uint32_t,StationSlotTint> slotTints{};
    std::map<std::uint32_t,StationMaterialOverride> materialOverrides{};
    float idleOffsetSeconds=0;
    std::string compactRow(const StationActor* original=nullptr,std::string_view source={}) const;
    bool operator==(const StationActor&) const = default;
};
inline bool isStationImport(std::string_view id) {
    constexpr std::string_view folder = "content/phlosion/Imported/objects/";
    if (!id.starts_with(folder) || !id.ends_with(".phlo") || !engine::scene::actorReference(id)) return false;
    const auto relative = id.substr(folder.size());
    const auto slash = relative.find('/');
    return slash != std::string_view::npos && slash != 0 && slash + 6 < relative.size() &&
           relative.rfind('/') == slash && relative.find('.') == relative.size() - 5;
}

inline bool isStationBlockoutActor(const StationActor& actor) {
    if(!actor.preset.starts_with("blockout/")) return false;
    const auto* parts=std::get_if<engine::scene::ActorComponents>(&actor.settings);
    return parts&&parts->mesh&&(parts->mesh->asset=="primitive/cube"||parts->mesh->asset=="primitive/ramp")&&
        *parts==engine::scene::ActorComponents{.mesh=parts->mesh};
}
// Static geometry can replace its collision without restarting triggers, audio or the player.
inline bool isStationStaticGeometry(const StationActor& actor) {
    if(isStationBlockoutActor(actor)) return true;
    const auto* parts=std::get_if<engine::scene::ActorComponents>(&actor.settings);
    return parts&&parts->mesh&&parts->mesh->material.empty()&&isStationImport(parts->mesh->asset)&&
        *parts==engine::scene::ActorComponents{.mesh=parts->mesh};
}
std::span<const StationActorPreset> stationActorPresets();
const StationActorPreset* stationActorPreset(std::string_view id);
const StationActor* stationMarker(std::span<const StationActor>,std::string_view role,float slot=0);
glm::vec3 stationCameraForward(const StationCamera&);
struct StationCameraView {
    std::string_view id;
    glm::vec3 position, forward, up;
    float fieldOfView;
};
bool isStationCameraTarget(const StationActor& actor);
StationCameraView stationCameraView(const StationActor&,std::span<const StationActor> targets,float seconds=0);
const StationWeather* stationWeather(std::span<const StationActor>);


struct StationPlayerStart {
    glm::vec2 offset{};
    float yawDegrees=0;
    bool operator==(const StationPlayerStart&) const = default;
};

struct StationLayout {
    static constexpr std::size_t maxProps=64, maxFoliage=512;
    static constexpr std::size_t maxActors=768, maxActorSlots=192;
    std::size_t actorSlots() const;
    std::size_t foliageCount() const;
    bool authoredOnly = false;
    glm::vec2 arena{0,0};
    glm::vec2 fieldCenter{0,-2};
    std::vector<StationLayoutPoint> boundary;
    std::vector<StationLayoutPoint> props;
    std::vector<StationActor> actors{};
    std::optional<engine::scene::LandscapeTerrain> landscape;
    std::string landscapeFolder;
    std::vector<engine::scene::MeshPaintStamp> meshPaint;
    StationPlayerStart playerStart;
    std::map<std::string,float,std::less<>> wesOverrides, willieOverrides;
    bool operator==(const StationLayout&) const = default;
    battle::BattlePlacement battlePlacement() const { return {{arena.x,0,arena.y}, !authoredOnly}; }
    glm::vec2 battleGuideHalfSize() const {
        return battlePlacement().playerAtNorth ? glm::vec2(4,8) : glm::vec2(8,4);
    }
    glm::vec3 defaultPlayerSpawn() const { return {fieldCenter.x+1,.9f,fieldCenter.y}; }
    glm::vec3 playerSpawn() const { return defaultPlayerSpawn()+glm::vec3(playerStart.offset.x,0,playerStart.offset.y); }
    glm::vec3 willieSpawn() const { return {fieldCenter.x-1.25f,.9f,fieldCenter.y}; }
    bool contains(glm::vec2 point, float clearance=0) const;
    float propHeight(const StationLayoutPoint&) const;
    void validate() const;
    nlohmann::json jsonWithoutActors() const;
    nlohmann::json json() const;
    std::vector<WorldMapTravel::ExitEdge> exits() const;
    std::vector<StationBoundaryBox> boxes() const;
    static StationLayout parse(const nlohmann::json&);
    static StationLayout load(const std::filesystem::path&);
};
std::filesystem::path stationLayoutPath(const std::filesystem::path& encounter);
bool stationDressingGroundClear(glm::vec2 point, float clearance);
} // namespace cyberpunk::field
