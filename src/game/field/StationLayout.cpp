#include "game/field/StationLayout.h"
#include "game/field/CharacterPrefab.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <glm/gtc/constants.hpp>

namespace cyberpunk::field {
namespace {
constexpr std::array buildingFootprints{glm::vec4(-22.7f,-32.7f,-9.3f,-15.3f),
    glm::vec4(-7.5f,-29.8f,7.5f,-20.5f)};
constexpr float roadShoulderWidth=4.3f;
float roadCenterZ(float x) { return -(10.5f+2.8f*std::tanh(x/45.f)); }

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
const StationActorPreset presets[]{
    {"station/camera","Scene Camera","Cinematics/Cameras",{5,4,-18},StationCamera{35,-12,50}},
    {"station/warm-area-light","Warm Area Light","Lighting/Area Lights",{-4,4,-18},StationAreaLight{}},
    {"station/cool-area-light","Cool Area Light","Lighting/Area Lights",{-4,4,-18},
        StationAreaLight{{55,0,0},{.48f,.73f,1},18,14,1.2f,.8f}},
    {"station/clear-weather","Clear Day","Environment/Weather Presets",{},StationWeather{}},
    {"station/rain-weather","Overcast Rain","Environment/Weather Presets",{},StationWeather{"overcast",15,.6f,true,false}},
    {"station/night-weather","Clear Night","Environment/Weather Presets",{},StationWeather{"clear",22,0,true,false}},
    {"station/sandstorm-weather","Sandstorm","Environment/Weather Presets",{},StationWeather{"sandstorm",15,0,true,false}},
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

StationActor readActor(const nlohmann::json& value) {
    const auto id=value.at("preset").get<std::string>();
    const auto* preset=stationActorPreset(id);
    require(preset!=nullptr,"Unknown station actor preset");
    StationActor actor{value.at("id").get<std::string>(),value.at("name").get<std::string>(),
        value.at("folder").get<std::string>(),id,vector3(value.at("position")),value.value("enabled",true),preset->settings};
    const auto& settings=value.at("settings");
    if(auto* camera=std::get_if<StationCamera>(&actor.settings)) {
        camera->yaw=settings.at("yaw");camera->pitch=settings.at("pitch");camera->fieldOfView=settings.at("field_of_view");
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
    if(const auto* camera=std::get_if<StationCamera>(&actor.settings))
        settings={{"yaw",camera->yaw},{"pitch",camera->pitch},{"field_of_view",camera->fieldOfView}};
    else if(const auto* light=std::get_if<StationAreaLight>(&actor.settings))
        settings={{"rotation",coordinates(light->rotation)},{"color",coordinates(light->color)},
            {"intensity",light->intensity},{"range",light->range},{"width",light->width},{"height",light->height}};
    else {
        const auto& weather=std::get<StationWeather>(actor.settings);
        settings={{"sky",weather.sky},{"hour",weather.hour},{"rain",weather.rain},{"mist",weather.mist},{"cycle",weather.cycle}};
    }
    return {{"id",actor.id},{"name",actor.name},{"folder",actor.folder},{"preset",actor.preset},
        {"position",coordinates(actor.position)},{"enabled",actor.enabled},{"settings",std::move(settings)}};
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
    bool inside=false;
    for(std::size_t i=0;i<boundary.size();++i) {
        auto a=boundary[i].position,b=boundary[(i+1)%boundary.size()].position;
        if(distance(p,a,b)<clearance) return false;
        if((a.y>p.y)!=(b.y>p.y) && p.x<(b.x-a.x)*(p.y-a.y)/(b.y-a.y)+a.x) inside=!inside;
    }
    return inside;
}
void StationLayout::validate() const {
    require(boundary.size()>=3&&boundary.size()<=48,"Use 3 to 48 boundary points");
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
    require(props.size()<=maxProps,"Use at most 64 placed station props");
    for(const auto& post:props) {
        require(!post.id.empty()&&post.id!="arena"&&post.id!="field"&&ids.insert(post.id).second,
            "Station prop IDs must be unique across the layout");
        require(finite(post.position),"Station prop positions must be finite and within 150 metres");
        require(!post.editorFolder||validFolder(*post.editorFolder),"Use folder names separated by /, or clear the path to move to the scene root.");
        require(stationPropAssetId(post.propKind),"Unknown placed station prop");
    }
    require(actors.size()<=24,"Use at most 24 placed scene actors");
    unsigned lights=0,weatherActors=0;
    for(const auto& actor:actors) {
        const auto* preset=stationActorPreset(actor.preset);
        require(actor.id.starts_with("actor/")&&actor.id.size()<=100&&ids.insert(actor.id).second,
            "Station actor IDs must be unique");
        require(!actor.name.empty()&&actor.name.size()<=100&&validFolder(actor.folder),
            "Use a valid actor name and folder");
        require(inRange(actor.position,-150,150),"Keep scene actors within 150 metres");
        require(preset&&preset->settings.index()==actor.settings.index(),"Invalid station actor type");
        if(const auto* camera=std::get_if<StationCamera>(&actor.settings)) {
            require(inRange(camera->yaw,-360,360)&&inRange(camera->pitch,-89,89)&&inRange(camera->fieldOfView,15,110),
                "Camera rotation or field of view is out of range");
        } else if(const auto* light=std::get_if<StationAreaLight>(&actor.settings)) {
            ++lights;
            require(inRange(light->rotation,-360,360)&&inRange(light->color,0,1)&&inRange(light->intensity,0,200)&&
                inRange(light->range,.5f,60)&&inRange(light->width,.1f,10)&&inRange(light->height,.1f,10),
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
    require(weatherActors<=1,"The scene has one global weather actor");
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
    // North pair of Pokemon needs ground clearance from the existing road shoulder.
    for(float x:{arena.x-5.7f,arena.x+5.7f}) {
        require(arena.y-2.625f>roadCenterZ(x)+roadShoulderWidth+.6f,
            "Arena is too close to the road; move it south");
    }
}
bool stationDressingGroundClear(glm::vec2 point,float clearance) {
    const float lane=std::abs(point.y-roadCenterZ(point.x))-roadShoulderWidth;
    // Match the flared entrance exclusion in tools/outskirt_road_layout.py.
    const float entrance=std::max({std::abs(point.x+16)-7,9+point.y,-point.y-18.8f});
    if(std::min(lane,entrance)<=clearance) return false;
    return std::ranges::none_of(buildingFootprints,[&](glm::vec4 footprint) {
        const glm::vec2 low{footprint.x,footprint.y},high{footprint.z,footprint.w};
        return glm::distance(point,glm::clamp(point,low,high))<=clearance;
    });
}
nlohmann::json StationLayout::json() const {
    nlohmann::json result={{"schema","cyberpunk-station-layout-v1"},{"arena_center",{arena.x,arena.y}},
        {"field_center",{fieldCenter.x,fieldCenter.y}},{"boundary",writePoints(boundary)}};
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
    if(!actors.empty()) {
        result["scene_actors"]=nlohmann::json::array();
        for(const auto& actor:actors) result["scene_actors"].push_back(writeActor(actor));
    }
    return result;
}
StationLayout StationLayout::parse(const nlohmann::json& j) {
    require(j.at("schema")=="cyberpunk-station-layout-v1","Unsupported station layout schema");
    StationLayout result;result.arena=point(j.at("arena_center"));
    result.fieldCenter=point(j.at("field_center"));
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
    readPoints(j.at("boundary"),result.boundary);
    if(j.contains("marker_posts")) readPoints(j.at("marker_posts"),result.props,StationPropKind::MarkerPost);
    if(j.contains("placed_props")) {
        const auto& placed=j.at("placed_props");
        require(placed.is_array(),"Station layout points must be an array");
        for(const auto& value:placed) {
            const auto kind=stationMeshPropKind(value.at("asset_id").get<std::string>());
            require(kind.has_value(),"Unknown placed station prop");
            auto& prop=result.props.emplace_back(value.at("id").get<std::string>(),point(value.at("position")),std::nullopt,*kind);
            if(value.contains("editor_folder")) prop.editorFolder=value.at("editor_folder").get<std::string>();
        }
    }
    if(j.contains("scene_actors")) {
        require(j["scene_actors"].is_array(),"Scene actors must be an array");
        for(const auto& value:j["scene_actors"]) result.actors.push_back(readActor(value));
    }
    result.validate();return result;
}
std::span<const StationActorPreset> stationActorPresets() { return presets; }
const StationActorPreset* stationActorPreset(std::string_view id) {
    const auto it=std::ranges::find_if(presets,[&](const auto& preset){return id==preset.id;});
    return it==std::end(presets)?nullptr:&*it;
}
glm::vec3 stationCameraForward(const StationCamera& camera) {
    const auto yaw=glm::radians(camera.yaw),pitch=glm::radians(camera.pitch);
    return {-std::sin(yaw)*std::cos(pitch),std::sin(pitch),-std::cos(yaw)*std::cos(pitch)};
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
        const bool roadside=std::abs(p.position.y-roadCenterZ(p.position.x))<6;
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
