#include "game/field/StationLayout.h"
#include "LandscapeSurfaceLibrary.h"
#include "engine/render/WorldEnvironmentLighting.h"
#include "game/field/CharacterPrefab.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <unordered_map>
#include <glm/gtc/constants.hpp>

namespace cyberpunk::field {
namespace {
// World X/Z bounds include one metre around the turned canopy and apron.
constexpr std::array buildingFootprints{glm::vec4(-7.25f,-26.35f,14.25f,-7.15f),
    glm::vec4(7.995f,-8.4f,19.005f,8.4f)};
constexpr float roadShoulderWidth=4.55f+.8f;
// Match the Desert Road pivot and 98 degree heading in outskirt_road_layout.py.
glm::vec2 roadLocal(glm::vec2 point) {
    const auto d=point-glm::vec2(-13.5f,-3.5f);
    constexpr glm::vec2 axis{-.1391731f,.9902681f};
    return {glm::dot(d,axis),d.x*axis.y-d.y*axis.x};
}

void require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
float cross(glm::vec2 a,glm::vec2 b) { return a.x*b.y-a.y*b.x; }
float distance(glm::vec2 p,glm::vec2 a,glm::vec2 b) {
    const auto d=b-a; return glm::length(p-a-d*std::clamp(glm::dot(p-a,d)/glm::dot(d,d),0.f,1.f));
}
glm::vec2 point(const nlohmann::json& j) {
    require(j.is_array()&&j.size()==2,"Layout positions need two X/Z coordinates");
    return {j[0].get<float>(),j[1].get<float>()};
}
bool finite(glm::vec2 p) { return std::isfinite(p.x)&&std::isfinite(p.y)&&std::abs(p.x)<=150&&std::abs(p.y)<=150; }
bool validFolder(std::string_view path) {
    if(path.empty()) return true;
    if(path.size()>256||std::ranges::any_of(path,[](unsigned char c){return c<32||c=='\\';})) return false;
    while(!path.empty()) {
        const auto split=path.find('/');
        const auto part=path.substr(0,split);
        if(part.empty()||part=="."||part==".."||part.front()==' '||part.back()==' ') return false;
        if(split==std::string_view::npos) return true;
        path.remove_prefix(split+1);
    }
    return false;
}
using namespace engine::scene;
ActorComponents meshComponents(std::string asset,glm::vec3 half,bool door=false) {
    ActorComponents result;
    result.mesh=StaticMesh{std::move(asset),half};
    if(door) {
        // Clear the swing path before the default running pawn reaches it from either side.
        result.trigger=TriggerVolume{{1.9f,1.1f,2.7f}};
        result.hinge=Hinge{.duration=.32f};
        result.emitter=Emitter{"sound/actor/hinge","",.45f,12.f,1.f,true,false,false,false};
    }
    return result;
}
const StationActorPreset presets[]{
    {"station/camera","Scene Camera","Cinematics/Cameras",{5,4,-18},StationCamera{35,-12,50}},
    {"station/rail-camera","Rail Camera","Cinematics/Cameras",{5,2.4f,-18},StationCamera{.yaw=35,.pitch=-12,.fieldOfView=50,.railSeconds=3.f}},
    {"actors/camera-target","Camera Target","Cinematics/Targets",{4,1.35f,-20},ActorComponents{.marker=Marker{}}},
    {"actors/rail-end","Camera Rail End","Cinematics/Targets",{8,2.4f,-18},ActorComponents{.marker=Marker{}}},
    {"station/rect-light","Rect Light","Lighting/Area Lights",{3,3,-18},
        StationAreaLight{{55,0,0},{1,1,1},18,14,1.2f,.8f}},
    {"station/warm-area-light","Warm Area Light","Lighting/Area Lights",{-4,4,-18},StationAreaLight{}},
    {"station/cool-area-light","Cool Area Light","Lighting/Area Lights",{-4,4,-18},
        StationAreaLight{{55,0,0},{.48f,.73f,1},18,14,1.2f,.8f}},
    {"station/clear-weather","Clear Day","Environment/Weather Presets",{},StationWeather{}},
    {"station/rain-weather","Overcast Rain","Environment/Weather Presets",{},StationWeather{"overcast",15,.6f,true,false}},
    {"station/night-weather","Clear Night","Environment/Weather Presets",{},StationWeather{"clear",22,0,true,false}},
    {"station/sandstorm-weather","Sandstorm","Environment/Weather Presets",{},StationWeather{"sandstorm",15,0,true,false}},
    {"primitive/cube","Cube","Blockout",{2,0,-16},meshComponents("primitive/cube",{.5f,.5f,.5f})},
    {"primitive/sphere","Sphere","Blockout",{3,0,-16},meshComponents("primitive/sphere",{.5f,.5f,.5f})},
    {"primitive/cylinder","Cylinder","Blockout",{4,0,-16},meshComponents("primitive/cylinder",{.5f,.5f,.5f})},
    {"primitive/cone","Cone","Blockout",{5,0,-16},meshComponents("primitive/cone",{.5f,.5f,.5f})},
    {"primitive/plane","Plane","Blockout",{6,.05f,-16},meshComponents("primitive/plane",{1.f,.025f,1.f})},
    {"actors/sign","Station Sign","Actors/Static Meshes",{7,0,-18},meshComponents("station/main-sign",{.6f,1.f,.18f})},
    {"actors/door","Exterior Door","Actors/Interactive",{6,0,-17},meshComponents("station/front-door",{.55f,1.1f,.11f},true)},
    {"actors/character","Character","Characters",{3,0,-17},ActorComponents{.character=engine::scene::CharacterActor{.model="willie"}}},
    {"actors/pawn","Pawn","Characters",{4,0,-17},ActorComponents{.character=engine::scene::CharacterActor{.model="wes",.pawn=true}}},
    {"actors/wes-pawn","Wes Pawn","Characters",{0,0,0},ActorComponents{.character=engine::scene::CharacterActor{.model="wes",.pawn=true}}},
    {"actors/wes-character","Wes Character","Characters",{5,0,-17},ActorComponents{.character=engine::scene::CharacterActor{.model="wes"}}},
    {"actors/willie-character","Willie Character","Characters",{6,0,-17},ActorComponents{.character=engine::scene::CharacterActor{.model="willie"}}},
    {"actors/empty","Actor","Actors",{5,0,-18},ActorComponents{.marker=Marker{"actor"}}},
    {"actors/trigger","Trigger Box","Actors/Volumes",{4,1,-18},ActorComponents{.trigger=TriggerVolume{}}},
    {"actors/sphere-trigger","Trigger Sphere","Actors/Volumes",{4,1,-18},ActorComponents{.trigger=TriggerVolume{.radius=1.5f}}},
    {"actors/camera-zone","Camera Zone","Cameras/Volumes",{4,1,-18},ActorComponents{.trigger=TriggerVolume{.action="camera"}}},
    {"actors/point-light","Point Light","Lighting/Point Lights",{4,2.5f,-18},ActorComponents{.pointLight=engine::scene::PointLightActor{}}},
    {"actors/spot-light","Spot Light","Lighting/Spot Lights",{6,3,-18},
        ActorComponents{.pointLight=engine::scene::PointLightActor{.intensity=30,.cone=engine::scene::SpotLightCone{}}}},
    {"actors/directional-light","Directional Light","Lighting",{4,3,-18},
        ActorComponents{.directionalLight=engine::scene::DirectionalLightActor{}}},
    {"actors/sky-light","Sky Light","Lighting",{5,3,-18},ActorComponents{.skyLight=engine::scene::SkyLightActor{}}},
    {"actors/audio-volume","Audio Volume","Environment/Volumes",{3,1,-17},
        ActorComponents{.environment=EnvironmentVolume{.mode=engine::scene::EnvironmentVolumeMode::Audio}}},
    {"actors/post-process-volume","Post Process Volume","Environment/Volumes",{3,1,-17},
        ActorComponents{.environment=EnvironmentVolume{.exposure=-.5f,.mode=engine::scene::EnvironmentVolumeMode::Exposure}}},
    {"actors/local-fog","Local Fog Volume","Weather/Volumes",{3,1,-17},
        ActorComponents{.fog=engine::scene::FogVolume{}}},
    {"actors/environment","Environment Volume","Actors/Volumes",{3,1,-17},ActorComponents{.environment=EnvironmentVolume{}}},
    {"actors/target","Target Point","Actors/Markers",{1,.9f,-17},ActorComponents{.marker=Marker{}}},
    {"actors/start","Player Start","Actors/Markers",{2,.9f,-16},ActorComponents{.marker=Marker{"player"}}},
    {"actors/npc-start","NPC Start","Actors/Markers",{4,.9f,-16},ActorComponents{.marker=Marker{"npc"}}},
    {"actors/battle-point","Battle Marker","Actors/Markers",{-6,.9f,-7},ActorComponents{.marker=Marker{"battle"}}},
    {"actors/sound","Ambient Sound","Actors/Emitters",{6,1,-18},ActorComponents{.emitter=Emitter{"sound/weather/roof",""}}},
    {"actors/steam","Steam and Sound","Actors/Emitters",{8,0,-18},ActorComponents{.emitter=Emitter{"sound/weather/drip","steam"}}},
};
bool inRange(float value,float low,float high) { return std::isfinite(value)&&value>=low&&value<=high; }
bool inRange(glm::vec3 value,float low,float high) {
    return inRange(value.x,low,high)&&inRange(value.y,low,high)&&inRange(value.z,low,high);
}
glm::vec3 vector3(const nlohmann::json& value) {
    require(value.is_array()&&value.size()==3,"Actor vectors require three components");
    return {value[0].get<float>(),value[1].get<float>(),value[2].get<float>()};
}
nlohmann::json coordinates(glm::vec3 value) { return {value.x,value.y,value.z}; }

constexpr std::array<std::string_view,3> paintPigments{"dirt","soot","wear"};

engine::scene::MeshPaintStamp readPaintStamp(const nlohmann::json& paint) {
    const auto pigment=paint.at("pigment").get<std::string>();
    const auto found=std::ranges::find(paintPigments,pigment);
    require(found!=paintPigments.end(),"Unknown mesh paint pigment");
    return {paint.at("target"),paint.at("source"),vector3(paint.at("center")),vector3(paint.at("right")),
        vector3(paint.at("up")),vector3(paint.at("depth")),paint.at("opacity"),
        static_cast<engine::scene::MeshPaintPigment>(found-paintPigments.begin())};
}

nlohmann::json writePaintStamp(const engine::scene::MeshPaintStamp& stamp) {
    return {{"target",stamp.target},{"source",stamp.materialSource},{"center",coordinates(stamp.center)},
        {"right",coordinates(stamp.right)},{"up",coordinates(stamp.up)},{"depth",coordinates(stamp.depth)},
        {"opacity",stamp.opacity},{"pigment",paintPigments.at(static_cast<std::size_t>(stamp.pigment))}};
}

StationActor readActor(const nlohmann::json& value) {
    const auto id=value.at("preset").get<std::string>();
    const auto* preset=stationActorPreset(id);
    const bool componentActor=value.value("format","")=="components-v1";
    require(preset!=nullptr||componentActor,"Unknown station actor preset");
    StationActor actor{value.at("id").get<std::string>(),value.at("name").get<std::string>(),
        value.at("folder").get<std::string>(),id,vector3(value.at("position")),value.value("enabled",true),
        componentActor?StationActorSettings{ActorComponents{}}:preset->settings};
    const auto& settings=value.at("settings");
    actor.insideStand=value.value("inside_stand",false);
    actor.meshCollision=value.value("mesh_collision",false);
    actor.attachedTo=value.value("attached_to","");
    if(const auto offset=value.find("idle_offset_seconds");offset!=value.end()) {
        require(id.starts_with("resident/")&&offset->is_number(),"Expected a numeric resident idle offset");
        actor.idleOffsetSeconds=offset->get<float>();
    }
    actor.sharedTint=value.value("shared_tint","");
    const auto slotIndex=[](const nlohmann::json& index) {
        require(index.is_number_integer()&&index.get<std::uint64_t>()<=static_cast<std::uint64_t>(std::numeric_limits<int>::max()),
            "Expected a nonnegative material slot index");
        return index.get<std::uint32_t>();
    };
    if(const auto entries=value.find("material_overrides");entries!=value.end()) {
        require(entries->is_array(),"Expected a list of material overrides");
        for(const auto& entry:*entries) {
            const auto part=entry.at("part").get<std::string>();
            require(part=="material"||part=="base_color","Unknown material override part");
            StationMaterialOverride binding{entry.at("source").get<std::string>(),
                slotIndex(entry.at("source_slot")),part=="base_color"};
            binding.targetGeometry=entry.value("target_geometry","");
            binding.sourceGeometry=entry.value("source_geometry","");
            require(actor.materialOverrides.emplace(slotIndex(entry.at("slot")),std::move(binding)).second,
                "Duplicate material override");
        }
    }
    if(const auto entries=value.find("material_tints");entries!=value.end()) {
        require(entries->is_array(),"Expected a list of material tints");
        for(const auto& entry:*entries) {
            const StationSlotTint tint{vector3(entry.at("tint")),entry.value("shared_tint","")};
            require(actor.slotTints.emplace(slotIndex(entry.at("slot")),tint).second,"Duplicate material slot");
        }
    }
    if(const auto zone=value.find("follow_zone");zone!=value.end()) {
        actor.followZone=StationFollowZone{zone->at("distance"),zone->at("pivot_height"),zone->at("eye_height"),
            zone->at("extra_fov"),zone->at("downward_tilt"),zone->at("priority")};
    }
    if(componentActor) actor.settings=decodeActorComponents(settings);
    else if(auto* camera=std::get_if<StationCamera>(&actor.settings)) {
        camera->yaw=settings.at("yaw");camera->pitch=settings.at("pitch");camera->fieldOfView=settings.at("field_of_view");
        camera->lookAt=settings.value("look_at","");
        camera->railEnd=settings.value("rail_end","");
        if(settings.contains("rail_seconds")) camera->railSeconds=settings.at("rail_seconds").get<float>();
    } else if(auto* light=std::get_if<StationAreaLight>(&actor.settings)) {
        light->rotation=vector3(settings.at("rotation"));light->color=vector3(settings.at("color"));
        light->intensity=settings.at("intensity");light->range=settings.at("range");
        light->width=settings.at("width");light->height=settings.at("height");
    } else {
        auto& weather=std::get<StationWeather>(actor.settings);
        weather.sky=settings.at("sky");weather.hour=settings.at("hour");weather.rain=settings.at("rain");
        weather.mist=settings.at("mist");weather.cycle=settings.at("cycle");
    }
    return actor;
}

nlohmann::json writeActor(const StationActor& actor) {
    nlohmann::json settings;
    if(const auto* camera=std::get_if<StationCamera>(&actor.settings)) {
        settings={{"yaw",camera->yaw},{"pitch",camera->pitch},{"field_of_view",camera->fieldOfView}};
        if(!camera->lookAt.empty()) settings["look_at"]=camera->lookAt;
        if(!camera->railEnd.empty()) settings["rail_end"]=camera->railEnd;
        if(camera->railSeconds) settings["rail_seconds"]=*camera->railSeconds;
    } else if(const auto* light=std::get_if<StationAreaLight>(&actor.settings))
        settings={{"rotation",coordinates(light->rotation)},{"color",coordinates(light->color)},
            {"intensity",light->intensity},{"range",light->range},{"width",light->width},{"height",light->height}};
    else if(const auto* components=std::get_if<ActorComponents>(&actor.settings))
        settings=encodeActorComponents(*components);
    else {
        const auto& weather=std::get<StationWeather>(actor.settings);
        settings={{"sky",weather.sky},{"hour",weather.hour},{"rain",weather.rain},{"mist",weather.mist},{"cycle",weather.cycle}};
    }
    nlohmann::json result={{"id",actor.id},{"name",actor.name},{"folder",actor.folder},{"preset",actor.preset},
        {"position",coordinates(actor.position)},{"enabled",actor.enabled},{"settings",std::move(settings)}};
    if(actor.insideStand) result["inside_stand"]=true;
    if(actor.idleOffsetSeconds!=0) result["idle_offset_seconds"]=actor.idleOffsetSeconds;
    if(actor.meshCollision) result["mesh_collision"]=true;
    if(!actor.attachedTo.empty()) result["attached_to"]=actor.attachedTo;
    if(!actor.sharedTint.empty()) result["shared_tint"]=actor.sharedTint;
    for(const auto& [slot,binding]:actor.materialOverrides) {
        result["material_overrides"].push_back({{"slot",slot},{"source",binding.source},
            {"source_slot",binding.sourceSlot},{"part",binding.baseColorOnly?"base_color":"material"}});
        if(!binding.targetGeometry.empty()) {
            auto& entry=result["material_overrides"].back();
            entry["target_geometry"]=binding.targetGeometry;
            entry["source_geometry"]=binding.sourceGeometry;
        }
    }
    for(const auto& [index,tint]:actor.slotTints) {
        nlohmann::json entry={{"slot",index},{"tint",coordinates(tint.color)}};
        if(!tint.sharedTint.empty()) entry["shared_tint"]=tint.sharedTint;
        result["material_tints"].push_back(std::move(entry));
    }
    if(const auto& zone=actor.followZone) result["follow_zone"]={{"distance",zone->distance},
        {"pivot_height",zone->pivotHeight},{"eye_height",zone->eyeHeight},{"extra_fov",zone->extraFov},
        {"downward_tilt",zone->downwardTilt},{"priority",zone->priority}};
    if(std::holds_alternative<ActorComponents>(actor.settings)) result["format"]="components-v1";
    return result;
}
// Preserve authored precision and omitted defaults inside a changed row.
// Compare canonical values so a missing default stays absent unless edited.
void patchActorValue(nlohmann::ordered_json& row,const nlohmann::json& before,const nlohmann::json& after) {
    if(before==after) return;
    if(before.is_object()&&after.is_object()&&row.is_object()) {
        for(const auto& [key,old]:before.items()) if(!after.contains(key)) row.erase(key);
        for(const auto& [key,value]:after.items()) {
            const auto it=before.find(key);
            if(it==before.end()) row[key]=value;
            else if(*it!=value) patchActorValue(row[key],*it,value);
        }
    } else if(before.is_array()&&after.is_array()&&row.is_array()&&
              before.size()==after.size()&&row.size()==before.size()) {
        for(std::size_t i=0;i<after.size();++i) patchActorValue(row[i],before[i],after[i]);
    } else if(after.is_number_float()) {
        // Scene properties use float. Write the shortest decimal that
        // recovers it instead of the digits of a promoted double.
        char buffer[64];
        const auto [end,ec]=std::to_chars(buffer,buffer+sizeof(buffer),after.get<float>());
        row=ec==std::errc{}?nlohmann::ordered_json::parse(buffer,end):nlohmann::ordered_json(after);
    } else row=after;
}

void readPoints(const nlohmann::json& values,std::vector<StationLayoutPoint>& points,std::optional<StationPropKind> propKind={}) {
    require(values.is_array(),"Station layout points must be an array");
    for(const auto& value:values) {
        auto& post=points.emplace_back(value.at("id").get<std::string>(),point(value.at("position")),std::nullopt);
        if(!propKind) continue;
        if(value.contains("editor_folder")) post.editorFolder=value.at("editor_folder").get<std::string>();
        post.propKind=*propKind;
    }
}
nlohmann::json writePoints(const std::vector<StationLayoutPoint>& points) {
    auto values=nlohmann::json::array();
    for(const auto& p:points) {
        values.push_back({{"id",p.id},{"position",{p.position.x,p.position.y}}});
        if(p.editorFolder) values.back()["editor_folder"]=*p.editorFolder;
        if(p.propKind!=StationPropKind::MarkerPost) values.back()["asset_id"]=stationPropAssetId(p.propKind);
        if(p.foliage) values.back()["foliage"]={{"scale",p.foliage->scale},{"yaw",p.foliage->yaw}};
    }
    return values;
}
bool crossesRectangle(glm::vec2 a,glm::vec2 b,glm::vec2 low,glm::vec2 high) {
    float first=0,last=1;
    for(int axis=0;axis<2;++axis) {
        const float d=b[axis]-a[axis];
        if(std::abs(d)<1e-6f) {if(a[axis]<low[axis]||a[axis]>high[axis]) return false;}
        else {
            float enter=(low[axis]-a[axis])/d,leave=(high[axis]-a[axis])/d;
            if(enter>leave) std::swap(enter,leave);
            first=std::max(first,enter);last=std::min(last,leave);
            if(first>last) return false;
        }
    }
    return true;
}
}
bool StationLayout::contains(glm::vec2 p,float clearance) const {
    if(authoredOnly) return finite(p);
    bool inside=false;
    for(std::size_t i=0;i<boundary.size();++i) {
        auto a=boundary[i].position,b=boundary[(i+1)%boundary.size()].position;
        if(distance(p,a,b)<clearance) return false;
        if((a.y>p.y)!=(b.y>p.y) && p.x<(b.x-a.x)*(p.y-a.y)/(b.y-a.y)+a.x) inside=!inside;
    }
    return inside;
}
std::size_t StationLayout::actorSlots() const {
    // Only repeated, non-solid mesh-only actors share a slot.
    std::unordered_set<std::string_view> decorations;
    auto slots=actors.size();
    for(const auto& actor:actors) {
        const auto* parts=std::get_if<ActorComponents>(&actor.settings);
        if(parts&&parts->mesh&&!parts->mesh->solid&&*parts==ActorComponents{.mesh=parts->mesh}&&
           !decorations.insert(parts->mesh->asset).second) --slots;
    }
    return slots;
}
void StationLayout::validate() const {
    if(landscape) landscape->validate();
    require(validFolder(landscapeFolder)&&(landscape||landscapeFolder.empty()),"Invalid Landscape folder path");
    if(authoredOnly) require(boundary.empty(),"An authored-only level does not use the station perimeter");
    else require(boundary.size()>=3&&boundary.size()<=48,"Use 3 to 48 boundary points");
    require(finite(arena),"Arena position must be finite and within 150 metres");
    require(finite(fieldCenter),"Field approach position must be finite and within 150 metres");
    std::unordered_set<std::string> ids;
    float perimeter=0;
    for(std::size_t i=0;i<boundary.size();++i) {
        const auto& p=boundary[i]; const auto a=p.position,b=boundary[(i+1)%boundary.size()].position;
        require(!p.id.empty()&&p.id!="arena"&&p.id!="field"&&ids.insert(p.id).second,"Boundary point IDs must be unique");
        require(finite(a)&&finite(b)&&glm::length(b-a)>=1,"Boundary edges must be at least one metre long");
        perimeter+=glm::length(b-a);
        for(std::size_t j=i+1;j<boundary.size();++j) {
            if(j==i+1||(i==0&&j==boundary.size()-1)) continue;
            auto c=boundary[j].position,d=boundary[(j+1)%boundary.size()].position;
            const float den=cross(b-a,d-c);
            if(std::abs(den)<1e-5f) {
                require(distance(c,a,b)>.01f&&distance(d,a,b)>.01f&&distance(a,c,d)>.01f&&distance(b,c,d)>.01f,
                    "Boundary edges must not touch or overlap");
            } else {
                const float t=cross(c-a,d-c)/den,u=cross(c-a,b-a)/den;
                require(!(t>=0&&t<=1&&u>=0&&u<=1),"Boundary edges must not cross");
            }
        }
    }
    require(perimeter<=500,"Keep the perimeter within 500 metres");
    const auto painted=foliageCount();
    require(props.size()-painted<=maxProps,"Use at most 64 placed station props");
    require(painted<=maxFoliage,"Use at most 512 painted foliage instances");
    for(const auto& post:props) {
        require(!post.id.empty()&&post.id!="arena"&&post.id!="field"&&ids.insert(post.id).second,
            "Station prop IDs must be unique across the layout");
        require(finite(post.position),"Station prop positions must be finite and within 150 metres");
        require(!post.editorFolder||validFolder(*post.editorFolder),"Use folder names separated by /, or clear the path to move to the scene root.");
        require(stationPropAssetId(post.propKind),"Unknown placed station prop");
        if(post.foliage) {
            require(stationFoliageKind(post.propKind),"This prop cannot be painted as foliage");
            require(std::isfinite(post.foliage->scale)&&post.foliage->scale>=.25f&&post.foliage->scale<=4.f&&
                std::isfinite(post.foliage->yaw)&&std::abs(post.foliage->yaw)<=360.f,"Invalid foliage transform");
        }
    }
    require(meshPaint.size()<=engine::scene::kMeshPaintMaximumStamps,"The scene has too many mesh paint dabs");
    for(const auto& paint:meshPaint) {
        require(!paint.target.empty()&&paint.target.size()<=120&&actorReference(paint.materialSource),
            "Invalid mesh paint target");
        require(inRange(paint.center,-12000,12000)&&inRange(paint.right,-12000,12000)&&
            inRange(paint.up,-12000,12000)&&inRange(paint.depth,-12000,12000)&&
            std::abs(glm::determinant(glm::mat3(paint.right,paint.up,paint.depth)))>1e-10f&&
            inRange(paint.opacity,.01f,1.f)&&static_cast<std::size_t>(paint.pigment)<paintPigments.size(),
            "Invalid mesh paint brush");
    }
    require(actors.size()<=maxActors,"Use at most 768 placed scene actors including repeated decoration");
    require(actors.size()<=maxActorSlots||actorSlots()<=maxActorSlots,
        "Above 192 actors, use repeated non-solid meshes without additional components");
    if(std::ranges::any_of(actors,[](const auto& actor){return !actor.attachedTo.empty();})) {
        std::unordered_map<std::string_view,const StationActor*> byId;
        for(const auto& actor:actors) byId.emplace(actor.id,&actor);
        for(const auto& actor:actors) {
            auto* at=&actor;
            for(std::size_t depth=0;!at->attachedTo.empty();++depth) {
                require(depth<actors.size(),"Cyclic station attachment");
                const auto it=byId.find(at->attachedTo);
                require(it!=byId.end(),"Missing station attachment parent");
                at=it->second;
                require(isStationStaticGeometry(*at),"Attach to a stationary mesh");
            }
        }
    }
    // Each mesh retains its resolved tint so rendering and export need no palette lookup.
    std::unordered_map<std::string_view,glm::vec3> sharedTints;
    const auto registerTint=[&](const std::string& name,glm::vec3 color) {
        if(name.empty()) return;
        require(name.size()<=64 && name.front()!=' ' && name.back()!=' ' &&
                std::ranges::none_of(name,[](unsigned char c){return c<32||c==127;}),
                "Use a short tint name without control characters or surrounding spaces");
        const auto [it,added]=sharedTints.emplace(name,color);
        require(added||it->second==color,"Shared tint colors disagree");
    };
    unsigned lights=0,weatherActors=0;
    std::size_t pointLights=0, directionalLights=0, skyLights=0, playerPawns=0;
    for(const auto& actor:actors) {
        const auto* preset=stationActorPreset(actor.preset);
        require(actor.id.starts_with("actor/")&&actor.id.size()<=100&&ids.insert(actor.id).second,
            "Station actor IDs must be unique");
        require(!actor.name.empty()&&actor.name.size()<=100&&validFolder(actor.folder),
            "Use a valid actor name and folder");
        require(inRange(actor.position,-150,150),"Keep scene actors within 150 metres");
        if(!actor.materialOverrides.empty()) {
            const auto* parts=std::get_if<ActorComponents>(&actor.settings);
            require(parts&&parts->mesh&&isStationImport(parts->mesh->asset),"Material overrides require an imported mesh");
            constexpr auto maxSlot=static_cast<std::uint32_t>(std::numeric_limits<int>::max());
            const auto fingerprint=[](std::string_view text) {
                return text.size()==16&&text.find_first_not_of("0123456789abcdef")==text.npos;
            };
            for(const auto& [slot,binding]:actor.materialOverrides) {
                require(slot<=maxSlot&&binding.sourceSlot<=maxSlot&&isStationImport(binding.source),
                    "Use a material slot from an imported project mesh");
                require((binding.targetGeometry.empty()&&binding.sourceGeometry.empty())||
                    (fingerprint(binding.targetGeometry)&&fingerprint(binding.sourceGeometry)),
                    "Expected both target and source surface fingerprints");
            }
        }
        if(!actor.sharedTint.empty()||!actor.slotTints.empty()) {
            const auto* parts=std::get_if<ActorComponents>(&actor.settings);
            require(parts&&parts->mesh,"Only meshes can use material tints");
            registerTint(actor.sharedTint,parts->mesh->tint);
            require(actor.slotTints.empty()||isStationImport(parts->mesh->asset),"Only imports have material slots");
            for(const auto& [index,tint]:actor.slotTints) {
                require(index<=static_cast<std::uint32_t>(std::numeric_limits<int>::max())&&inRange(tint.color,0,1),"Invalid material slot tint");
                registerTint(tint.sharedTint,tint.color);
            }
        }
        if(actor.idleOffsetSeconds!=0) {
            const auto* parts=std::get_if<ActorComponents>(&actor.settings);
            require(actor.preset.starts_with("resident/")&&parts&&parts->marker&&inRange(actor.idleOffsetSeconds,0,60),
                "Resident idle offset must be between 0 and 60 seconds");
        }
        if(actor.meshCollision) {
            const auto* c=std::get_if<ActorComponents>(&actor.settings);
            require(c&&c->mesh&&isStationImport(c->mesh->asset)&&!c->hinge,
                "Triangle collision requires a stationary imported mesh");
        }
        if(const auto& zone=actor.followZone) {
            const auto* c=std::get_if<ActorComponents>(&actor.settings);
            require(c&&c->trigger&&c->trigger->action=="event"&&inRange(zone->distance,.5f,30)&&
                inRange(zone->pivotHeight,0,3)&&inRange(zone->eyeHeight,-2,3)&&inRange(zone->extraFov,-20,30)&&
                inRange(zone->downwardTilt,-30,45)&&inRange(zone->priority,0,100),
                "Invalid follow camera trigger or framing");
        }
        if(const auto* components=std::get_if<ActorComponents>(&actor.settings)) {
            require(!actor.preset.empty()&&actorReference(actor.preset),"Invalid scene prefab identity");
            validateActorComponents(*components);
            if(components->character) {
                const auto& character=*components->character;
                require(character.model=="wes"||character.model=="willie","Choose a prepared Outskirt character model");
                if(actor.enabled&&character.autoPossess) {
                    require(character.model=="wes","Use the Wes locomotion model for the player-controlled Pawn");
                    ++playerPawns;
                }
            }
            if(actor.enabled) {
                if(!actor.insideStand&&components->pointLight&&components->pointLight->intensity>0) ++pointLights;
                if(components->directionalLight) ++directionalLights;
                if(components->skyLight) ++skyLights;
            }
            continue;
        }
        require(preset&&preset->settings.index()==actor.settings.index(),"Invalid station actor type");
        if(const auto* camera=std::get_if<StationCamera>(&actor.settings)) {
            require(inRange(camera->yaw,-360,360)&&inRange(camera->pitch,-89,89)&&inRange(camera->fieldOfView,15,110),
                "Camera rotation or field of view is out of range");
            const auto validTarget=[this](std::string_view id) {
                if(id.empty()) return true;
                const auto found=std::ranges::find(actors,id,&StationActor::id);
                return found!=actors.end()&&isStationCameraTarget(*found);
            };
            require(validTarget(camera->lookAt)&&validTarget(camera->railEnd),"Choose an existing camera target or rail endpoint");
            require(camera->railSeconds?inRange(*camera->railSeconds,.1f,60.f):camera->railEnd.empty(),
                "A camera rail needs a duration from 0.1 to 60 seconds");
        } else if(const auto* light=std::get_if<StationAreaLight>(&actor.settings)) {
            if(!actor.insideStand) ++lights;
            require(inRange(light->rotation,-360,360)&&inRange(light->color,0,1)&&inRange(light->intensity,0,200)&&
                inRange(light->range,.5f,60)&&inRange(light->width,.01f,10)&&inRange(light->height,.01f,10),
                "Area light settings are out of range");
        } else {
            ++weatherActors;
            const auto& weather=std::get<StationWeather>(actor.settings);
            require(inRange(weather.hour,0,23.99f)&&inRange(weather.rain,0,1)&&
                (weather.sky=="clear"||weather.sky=="overcast"||weather.sky=="sandstorm"),
                "Weather settings are out of range");
        }
    }
    require(lights<=4,"Use at most four placed area lights at Outskirt Stand");
    require(pointLights<=engine::render::WorldEnvironmentLighting{}.pointLights.size(),
        "All point light slots are in use. Disable a point light to add another.");
    require(directionalLights<=1,"Use one enabled Directional Light to override the scene sun.");
    require(skyLights<=1,"Use one enabled Sky Light to override scene ambient light.");
    require(playerPawns<=1,"Choose one active Pawn to control in Play.");
    require(weatherActors<=1,"The scene has one global weather actor");
    if(authoredOnly) return;
    // Protect the complete footprints, including concave boundary edits between their corners.
    for(auto rectangle:buildingFootprints) {
        const glm::vec2 low(rectangle.x,rectangle.y),high(rectangle.z,rectangle.w);
        require(contains(low)&&contains(high),"The boundary must enclose both buildings with one metre of clearance");
        for(std::size_t i=0;i<boundary.size();++i)
            require(!crossesRectangle(boundary[i].position,boundary[(i+1)%boundary.size()].position,low,high),
                "A boundary edge crosses a building or its one-metre clearance");
        for(auto spawn:{playerSpawn(),willieSpawn()}) {
            const glm::vec2 at(spawn.x,spawn.z);
            require(!crossesRectangle(at,at,low,high),"Keep the field approach clear of the buildings");
        }
    }
    require(finite(playerStart.offset)&&inRange(playerStart.yawDegrees,-360,360),
        "Player Start offset or facing is out of range");
    for(const auto& [id,value]:wesOverrides)
        require(validCharacterOverride(id,value,true),"Invalid Wes character override");
    for(const auto& [id,value]:willieOverrides)
        require(validCharacterOverride(id,value,false),"Invalid Willie character override");
    const auto player=playerSpawn(),willie=willieSpawn();
    require(contains({player.x,player.z},1)&&contains({willie.x,willie.z},1),
        "Spawn positions must remain inside the boundary");
    require(glm::distance(player,willie)>=1.f,"Keep Player Start at least one metre from Willie Start");
    // Protect the full battle cast, including the trainer marks.
    for(float x:{arena.x-5.7f,arena.x+5.7f})
        for(float z:{arena.y-5.7f,arena.y+5.7f})
            require(roadLocal({x,z}).y>roadShoulderWidth+.6f,
                "Arena is too close to the road. Move it east.");
    for(const auto& b:buildingFootprints)
        require(arena.x+5.7f<b.x||arena.x-5.7f>b.z||arena.y+5.7f<b.y||arena.y-5.7f>b.w,
            "Keep the arena clear of both buildings.");
}
std::size_t StationLayout::foliageCount() const {
    return std::ranges::count_if(props,[](const auto& prop) { return prop.foliage.has_value(); });
}

float StationLayout::propHeight(const StationLayoutPoint& prop) const {
    const float ground=prop.foliage&&landscape ? landscape->heightAt(prop.position).value_or(0.f) : 0.f;
    return ground+stationMeshPropHeight(prop.propKind);
}

bool stationDressingGroundClear(glm::vec2 point,float clearance) {
    const auto p=roadLocal(point);
    const float lane=std::abs(p.y)-roadShoulderWidth;
    const float entrance=std::max({-18-p.x,p.x-10,3-p.y,p.y-22});
    if(std::min(lane,entrance)<=clearance) return false;
    return std::ranges::none_of(buildingFootprints,[&](glm::vec4 footprint) {
        const glm::vec2 low{footprint.x,footprint.y},high{footprint.z,footprint.w};
        return glm::distance(point,glm::clamp(point,low,high))<=clearance;
    });
}
std::string StationActor::compactRow(const StationActor* original,std::string_view source) const {
    const auto encoded=writeActor(*this);
    if(original&&original->id==id&&original->preset==preset) {
        try {
            auto row=nlohmann::ordered_json::parse(source);
            patchActorValue(row,writeActor(*original),encoded);
            auto text=row.dump();
            if(readActor(nlohmann::json::parse(text))==*this) return text;
        } catch(const nlohmann::json::exception&) {
            // A legacy row can have a different structure from today's writer.
        } catch(const std::runtime_error&) {
            // Use the complete representation if the patched actor is invalid.
        }
    }
    return encoded.dump();
}

nlohmann::json StationLayout::json() const {
    auto result=jsonWithoutActors();
    if(!actors.empty()) {
        result["scene_actors"]=nlohmann::json::array();
        for(const auto& actor:actors) result["scene_actors"].push_back(writeActor(actor));
    }
    return result;
}
nlohmann::json StationLayout::jsonWithoutActors() const {
    nlohmann::json result={{"schema","cyberpunk-station-layout-v1"}};
    if(authoredOnly) {
        result["authored_only"]=true;
        result["explicit_outliner_folders"]=true;
    }
    else {
        result["arena_center"]={arena.x,arena.y};
        result["field_center"]={fieldCenter.x,fieldCenter.y};
        result["boundary"]=writePoints(boundary);
    }
    std::vector<StationLayoutPoint> markers,publishedProps;
    for(const auto& prop:props)
        (prop.propKind==StationPropKind::MarkerPost?markers:publishedProps).push_back(prop);
    if(!wesOverrides.empty()) result["wes_overrides"]=wesOverrides;
    if(!willieOverrides.empty()) result["willie_overrides"]=willieOverrides;
    if(playerStart!=StationPlayerStart{}) {
        result["player_start"]={{"offset",{playerStart.offset.x,playerStart.offset.y}},
            {"yaw_degrees",playerStart.yawDegrees}};
    }
    if(!markers.empty()) result["marker_posts"]=writePoints(markers);
    if(!publishedProps.empty()) result["placed_props"]=writePoints(publishedProps);
    if(!meshPaint.empty()) {
        result["mesh_paint"]=nlohmann::json::array();
        for(const auto& paint:meshPaint) result["mesh_paint"].push_back(writePaintStamp(paint));
    }
    if(landscape) {
        result["landscape"]={{"columns",landscape->columns},{"rows",landscape->rows},
            {"origin",coordinates(landscape->origin)},{"spacing",landscape->spacing},
            {"heights",landscape->heights},{"gravel",landscape->gravel}};
        if(!landscapeFolder.empty()) result["landscape"]["editor_folder"]=landscapeFolder;
        if(!landscape->hasPaintMaterial) result["landscape"]["material"]=nullptr;
        if(landscape->projectPaint) {
            const auto& paint=*landscape->projectPaint;
            auto layers=nlohmann::json::array();
            constexpr std::string_view digits="0123456789abcdef";
            for(const auto& target:paint.layers) {
                auto layer=landscapeLayerJson(target);
                if(std::ranges::any_of(target.weights,[](auto v){return v!=0;})) {
                    std::string hex;
                    hex.reserve(target.weights.size()*2);
                    for(auto value:target.weights) {
                        hex.push_back(digits[value>>4u]);
                        hex.push_back(digits[value&15u]);
                    }
                    layer["coverage"]=std::move(hex);
                }
                layers.push_back(std::move(layer));
            }
            result["landscape"]["project_paint"]={{"active",paint.active},{"recipe",paint.recipe},
                {"columns",paint.columns},{"rows",paint.rows},{"layers",std::move(layers)}};
        }
        if(landscape->surface!=engine::scene::LandscapeSurface{}) {
            const auto& surface=landscape->surface;
            auto& material=result["landscape"]["surface"];
            material={{"sand_rgb",surface.sandRgb},{"gravel_rgb",surface.gravelRgb},
                {"roughness",surface.roughness}};
            if(surface.custom) material["custom"]=true;
            if(surface.blend==engine::scene::LandscapeBlend::Height) material["blend"]="height";
            if(surface.layers!=engine::scene::LandscapeSurface{}.layers) {
                auto layers=nlohmann::json::array();
                for(const auto& layer:surface.layers) {
                    nlohmann::json entry={{"name",layer.name},{"color",layer.color}};
                    if(!layer.albedo.empty()) entry["albedo"]=layer.albedo;
                    if(!layer.relief.empty()) entry["relief"]=layer.relief;
                    layers.push_back(std::move(entry));
                }
                material["layers"]=std::move(layers);
            }
        }
    }
    return result;
}
StationLayout StationLayout::parse(const nlohmann::json& j) {
    require(j.at("schema")=="cyberpunk-station-layout-v1","Unsupported station layout schema");
    StationLayout result;
    result.authoredOnly=j.value("authored_only",false);
    if(result.authoredOnly) {
        result.arena=result.fieldCenter=glm::vec2(0);
        require(!j.contains("arena_center")&&!j.contains("field_center")&&!j.contains("boundary")&&
            !j.contains("wes_overrides")&&!j.contains("willie_overrides")&&!j.contains("player_start"),
            "Use scene actors for spawns and gameplay in an authored-only level");
    } else {
        result.arena=point(j.at("arena_center"));
        result.fieldCenter=point(j.at("field_center"));
        readPoints(j.at("boundary"),result.boundary);
    }
    if(j.contains("wes_overrides")) {
        const auto& wes=j.at("wes_overrides");
        require(wes.is_object(),"Wes overrides must be an object");
        result.wesOverrides=wes.get<decltype(result.wesOverrides)>();
    }
    if(j.contains("willie_overrides")) {
        const auto& willie=j.at("willie_overrides");
        require(willie.is_object(),"Willie overrides must be an object");
        result.willieOverrides=willie.get<decltype(result.willieOverrides)>();
    }
    if(j.contains("player_start")) {
        const auto& start=j.at("player_start");
        result.playerStart={point(start.at("offset")),start.at("yaw_degrees").get<float>()};
    }
    if(j.contains("marker_posts")) readPoints(j.at("marker_posts"),result.props,StationPropKind::MarkerPost);
    if(j.contains("placed_props")) {
        const auto& placed=j.at("placed_props");
        require(placed.is_array(),"Station layout points must be an array");
        for(const auto& value:placed) {
            const auto kind=stationMeshPropKind(value.at("asset_id").get<std::string>());
            require(kind.has_value(),"Unknown placed station prop");
            auto& prop=result.props.emplace_back(value.at("id").get<std::string>(),point(value.at("position")),std::nullopt,*kind);
            if(value.contains("editor_folder")) prop.editorFolder=value.at("editor_folder").get<std::string>();
            if(const auto foliage=value.find("foliage");foliage!=value.end())
                prop.foliage=StationFoliageTransform{foliage->at("scale").get<float>(),foliage->at("yaw").get<float>()};
        }
    }
    if(j.contains("scene_actors")) {
        require(j["scene_actors"].is_array(),"Scene actors must be an array");
        for(const auto& value:j["scene_actors"]) result.actors.push_back(readActor(value));
    }
    if(const auto paint=j.find("mesh_paint");paint!=j.end()) {
        require(paint->is_array()&&paint->size()<=engine::scene::kMeshPaintMaximumStamps,"Invalid mesh paint list");
        for(const auto& stamp:*paint) result.meshPaint.push_back(readPaintStamp(stamp));
    }
    if(const auto terrain=j.find("landscape");terrain!=j.end()) {
        auto patch=engine::scene::LandscapeTerrain::make(terrain->at("columns").get<int>(),terrain->at("rows").get<int>(),
            vector3(terrain->at("origin")),terrain->at("spacing").get<float>());
        const auto& heights=terrain->at("heights");
        const auto& gravel=terrain->at("gravel");
        require(heights.is_array()&&gravel.is_array()&&heights.size()==patch.heights.size()&&
            gravel.size()==patch.gravel.size(),"Landscape data must match the grid size");
        for(std::size_t i=0;i<patch.heights.size();++i) {
            const auto& weight=gravel[i];
            require(weight.is_number_integer()&&weight>=0&&weight<=255,"Invalid landscape layer weight");
            patch.heights[i]=heights[i].get<float>();
            patch.gravel[i]=weight.get<std::uint8_t>();
        }
        const auto material=terrain->find("material");
        require(material==terrain->end()||material->is_null(),"Unknown Landscape material");
        // Legacy terrain saved before the material choice displayed Sand and Gravel.
        patch.hasPaintMaterial=material==terrain->end();
        if(const auto surface=terrain->find("surface");surface!=terrain->end()) {
            const auto rgb=[](const nlohmann::json& value) {
                require(value.is_array()&&value.size()==3,"Landscape color needs three RGB channels");
                std::array<int,3> color{};
                for(std::size_t i=0;i<color.size();++i) {
                    const auto& channel=value[i];
                    require(channel.is_number_integer()&&channel>=0&&channel<=255,"Invalid Landscape color channel");
                    color[i]=channel.get<int>();
                }
                return color;
            };
            patch.surface.sandRgb=rgb(surface->at("sand_rgb"));
            patch.surface.gravelRgb=rgb(surface->at("gravel_rgb"));
            patch.surface.roughness=surface->at("roughness").get<float>();
            patch.surface.custom=surface->value("custom",false);
            const auto blend=surface->value("blend","weight");
            require(blend=="weight"||blend=="height","Unknown Landscape blend");
            patch.surface.blend=blend=="height"?engine::scene::LandscapeBlend::Height:engine::scene::LandscapeBlend::Weight;
            if(const auto layers=surface->find("layers");layers!=surface->end()) {
                require(layers->is_array()&&layers->size()==patch.surface.layers.size(),"Expected two Landscape target layers");
                constexpr auto edge=engine::scene::LandscapePaintLayer::tileSize;
                const auto pixels=[](const auto& layer,const char* key,std::size_t size) {
                    std::vector<std::uint8_t> decoded;
                    const auto tile=layer.find(key);
                    if(tile==layer.end()) return decoded;
                    require(tile->is_array()&&tile->size()==size,"Invalid Landscape image tile dimensions");
                    decoded.reserve(size);
                    for(const auto& channel:*tile) {
                        require(channel.is_number_integer()&&channel>=0&&channel<=255,"Invalid Landscape image channel");
                        decoded.push_back(channel.template get<std::uint8_t>());
                    }
                    return decoded;
                };
                for(std::size_t i=0;i<patch.surface.layers.size();++i) {
                    const auto& layer=layers->at(i);
                    patch.surface.layers[i]={layer.at("name").get<std::string>(),rgb(layer.at("color")),
                        pixels(layer,"albedo",edge*edge*3),pixels(layer,"relief",edge*edge)};
                }
            }
        }
        if(const auto paint=terrain->find("project_paint");paint!=terrain->end()) {
            auto& project=patch.projectPaint.emplace();
            project.active=paint->at("active").get<bool>();
            project.recipe=paint->value("recipe","");
            project.columns=paint->value("columns",patch.columns);
            project.rows=paint->value("rows",patch.rows);
            using Project=engine::scene::LandscapeProjectPaint;
            require(project.columns>=2&&project.rows>=2&&project.columns<=Project::maxSamples&&
                project.rows<=Project::maxSamples,"Invalid Landscape coverage resolution.");
            const auto count=static_cast<std::size_t>(project.columns)*project.rows;
            if(const auto layers=paint->find("layers");layers!=paint->end()) {
                require(layers->is_array()&&!layers->empty()&&layers->size()<=engine::scene::kLandscapeTargetLimit,
                    "Invalid Landscape target count.");
                for(const auto& item:*layers) {
                    auto layer=readLandscapeLayer(item);
                    if(!project.layers.empty()) {
                        layer.weights.resize(count);
                        if(const auto field=item.find("coverage");field!=item.end()) {
                            const auto& hex=field->get_ref<const std::string&>();
                            require(hex.size()==count*2,"Invalid Landscape coverage length.");
                            const auto digit=[](char c) {
                                return std::string_view("0123456789abcdef").find(c);
                            };
                            for(std::size_t i=0;i<count;++i) {
                                const auto hi=digit(hex[2*i]),lo=digit(hex[2*i+1]);
                                require(hi<16&&lo<16,"Invalid Landscape coverage value.");
                                layer.weights[i]=static_cast<std::uint8_t>(hi*16+lo);
                            }
                        }
                    } else require(!item.contains("coverage"),"The base Landscape target uses remaining coverage.");
                    project.layers.push_back(std::move(layer));
                }
            } else {
                const auto blend=paint->value("blend","weight");
                require(blend=="weight"||blend=="microblend","Unknown Landscape project blend.");
                const auto& materials=paint->at("materials");
                const auto& weights=paint->at("weights");
                require(materials.is_array()&&materials.size()==3&&weights.is_array()&&weights.size()==2,
                    "Invalid legacy Landscape project paint layers.");
                for(std::size_t i=0;i<3;++i) {
                    const auto number=std::to_string(i);
                    auto layer=readLandscapeLayer({{"id",i==0?"base":"layer-"+number},
                        {"name",i==0?"Base":"Layer "+number},{"material",materials.at(i)},
                        {"microblend",blend=="microblend"}});
                    if(i>0) {
                        const auto& channel=weights.at(i-1);
                        require(channel.is_array()&&channel.size()==count,"Invalid Landscape paint weight grid.");
                        for(const auto& weight:channel) {
                            require(weight.is_number_integer()&&weight>=0&&weight<=255,"Invalid Landscape project paint weight.");
                            layer.weights.push_back(weight.get<std::uint8_t>());
                        }
                    }
                    project.layers.push_back(std::move(layer));
                }
            }
        }
        result.landscapeFolder=terrain->value("editor_folder","");
        result.landscape=std::move(patch);
    }
    if(result.authoredOnly&&!j.value("explicit_outliner_folders",false)) {
        for(auto& actor:result.actors) {
            const auto* preset=stationActorPreset(actor.preset);
            if((preset&&actor.folder==preset->folder)||
                (isStationBlockoutActor(actor)&&actor.folder=="Environment/Blockout")||
                (actor.preset.starts_with("prefab/")&&actor.folder.starts_with("Actors/Placed Prefabs/")))
                actor.folder.clear();
        }
        for(auto& prop:result.props)
            if(prop.foliage&&prop.editorFolder=="Environment/Foliage") prop.editorFolder.reset();
    }
    result.validate();return result;
}
std::span<const StationActorPreset> stationActorPresets() { return presets; }
const StationActorPreset* stationActorPreset(std::string_view id) {
    const auto it=std::ranges::find_if(presets,[&](const auto& preset){return id==preset.id;});
    return it==std::end(presets)?nullptr:&*it;
}
const StationActor* stationMarker(std::span<const StationActor> actors,std::string_view role,float slot) {
    const auto it=std::ranges::find_if(actors,[&](const auto& actor){
        const auto* c=std::get_if<ActorComponents>(&actor.settings);
        return actor.enabled&&c&&c->marker&&c->marker->role==role&&c->marker->slot==slot;
    });
    return it==actors.end()?nullptr:&*it;
}
glm::vec3 stationCameraForward(const StationCamera& camera) {
    const auto yaw=glm::radians(camera.yaw),pitch=glm::radians(camera.pitch);
    return {-std::sin(yaw)*std::cos(pitch),std::sin(pitch),-std::cos(yaw)*std::cos(pitch)};
}
bool isStationCameraTarget(const StationActor& actor) {
    const auto* c=std::get_if<ActorComponents>(&actor.settings);
    return c&&c->marker&&c->marker->role=="target";
}
StationCameraView stationCameraView(const StationActor& actor,std::span<const StationActor> targets,float seconds) {
    const auto& camera=std::get<StationCamera>(actor.settings);
    const auto enabledTarget=[&](std::string_view id)->const StationActor* {
        if(id.empty()) return nullptr;
        const auto found=std::ranges::find(targets,id,&StationActor::id);
        return found!=targets.end()&&found->enabled&&isStationCameraTarget(*found)?&*found:nullptr;
    };
    auto position=actor.position;
    if(camera.railSeconds) if(const auto* end=enabledTarget(camera.railEnd)) {
        const float t=std::clamp(seconds / *camera.railSeconds,0.f,1.f);
        position=glm::mix(position,end->position,t*t*(3-2*t));
    }
    auto forward=stationCameraForward(camera);
    if(const auto* target=enabledTarget(camera.lookAt)) {
        const auto toTarget=target->position-position;
        if(glm::dot(toTarget,toTarget)>.0001f) forward=glm::normalize(toTarget);
    }
    const glm::vec3 reference=std::abs(forward.y)>.99f?glm::vec3(0,0,1):glm::vec3(0,1,0);
    const auto up=glm::normalize(glm::cross(glm::normalize(glm::cross(forward,reference)),forward));
    return {actor.id,position,forward,up,camera.fieldOfView};
}
const StationWeather* stationWeather(std::span<const StationActor> actors) {
    for(const auto& actor:actors)
        if(actor.enabled) if(const auto* weather=std::get_if<StationWeather>(&actor.settings)) return weather;
    return nullptr;
}
StationLayout StationLayout::load(const std::filesystem::path& path) {
    std::ifstream f(path);if(!f) throw std::runtime_error("Cannot read station layout: "+path.string());
    return parse(nlohmann::json::parse(f));
}
std::filesystem::path stationLayoutPath(const std::filesystem::path& encounter) {
    if(encounter.empty()) return {};
    std::ifstream f(encounter); if(!f) throw std::runtime_error("Cannot read encounter: "+encounter.string());
    auto j=nlohmann::json::parse(f);
    return j.contains("layout") ? (encounter.parent_path()/j.at("layout").get<std::string>()).lexically_normal() : std::filesystem::path{};
}
std::vector<WorldMapTravel::ExitEdge> StationLayout::exits() const {
    std::vector<WorldMapTravel::ExitEdge> result;
    for(std::size_t i=0;i<boundary.size();++i)
        result.push_back({boundary[i].position,boundary[(i+1)%boundary.size()].position});
    return result;
}
std::vector<StationBoundaryBox> StationLayout::boxes() const {
    std::vector<StationBoundaryBox> result;
    for(std::size_t i=0;i<boundary.size();++i) {
        const auto& p=boundary[i];const auto b=boundary[(i+1)%boundary.size()].position;
        auto d=b-p.position;float length=glm::length(d);d/=length;
        const float yaw=std::atan2(-d.y,d.x);
        const auto previous=boundary[(i+boundary.size()-1)%boundary.size()].position;
        const bool corner=std::abs(cross(glm::normalize(p.position-previous),d))>.05f;
        const auto offset=std::abs(roadLocal(p.position).y);
        const bool roadside=offset>roadShoulderWidth&&offset<6;
        if(!corner&&!roadside) continue;
        // Sparse corner/road posts only: no rails or hidden wall collision.
        const auto at=p.position;const float h=1.15f;
        result.push_back({{at.x,h*.5f-.1f,at.y},{.13f,h*.5f,.13f},yaw,0,true});
        result.push_back({{at.x,h-.3f,at.y},{.139f,.085f,.139f},yaw,1,false});
    }
    for(const auto& post:props) {
        if(post.propKind!=StationPropKind::MarkerPost) continue;
        const auto at=post.position;
        result.push_back({{at.x,.63f,at.y},{.17f,.63f,.17f},0,0,false});
        result.push_back({{at.x,1.10f,at.y},{.18f,.11f,.18f},0,1,false});
    }
    return result;
}
} // namespace cyberpunk::field
