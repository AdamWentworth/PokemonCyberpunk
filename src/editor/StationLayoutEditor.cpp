#include "editor/StationLayoutEditor.h"
#include "engine/core/ConditionalFileWrite.h"
#include "engine/scene/PrimitiveRamp.h"
#include <glm/gtc/quaternion.hpp>
#include "game/field/ExplorationScene.h"
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <fstream>
#include <random>
#include <ranges>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <unordered_set>
#include <unordered_map>
namespace cyberpunk::editor {
namespace {
const char* defaultPropFolder(field::StationPropKind kind) {
    switch(kind) {
    case field::StationPropKind::FuelPump:return "Fuel Station/Placed Copies";
    case field::StationPropKind::DesertStone:return "Environment/Forecourt Detail/Placed Dressing";
    case field::StationPropKind::DesertScrub:return "Environment/Forecourt Detail/Placed Dressing";
    default:return "Environment/Marker Posts";
    }
}
constexpr float kLayoutHeight=.3f;

void landscapeSegment(engine::scene::LandscapeTerrain& terrain, glm::vec2 point,
                      const engine::scene::LandscapeBrush& brush, float flattenHeight,
                      glm::vec2& previous) {
    const float step=std::max(brush.radius*.22f,.12f);
    const float distance=glm::distance(previous,point);
    if(distance<step*.45f) return;
    const int count=std::clamp(static_cast<int>(std::ceil(distance/step)),1,64);
    for(int i=1;i<=count;++i)
        terrain.dab(glm::mix(previous,point,float(i)/count),brush,flattenHeight);
    previous=point;
}
auto findActor(auto& layout,std::string_view id) {
    return std::ranges::find(layout.actors,id,&field::StationActor::id);
}
using engine::scene::ActorComponents;
std::string nextActorId(const field::StationLayout& layout,const field::StationActorSettings& settings) {
    const auto prefix=std::holds_alternative<field::StationCamera>(settings)?"actor/camera-":
        std::holds_alternative<field::StationAreaLight>(settings)?"actor/light-":"actor/placed-";
    for(unsigned ordinal=1;;++ordinal) {
        auto id=prefix+std::to_string(ordinal);
        if(findActor(layout,id)==layout.actors.end()) return id;
    }
}
std::string read(const std::string& path) {
    std::ifstream f(path,std::ios::binary);if(!f) throw std::runtime_error("Cannot read layout: "+path);
    return {std::istreambuf_iterator<char>(f),{}};
}
// The station's authoring format keeps one actor per line. Retain the exact
// source rows for unchanged objects, including omitted defaults and decimals.
// Other valid layouts keep the normal JSON writer.
std::vector<std::string> compactRows(std::string_view source,const nlohmann::json& document) {
    const auto first=source.find("\n  \"scene_actors\": [");
    if(first==std::string_view::npos || !document.contains("scene_actors")) return {};
    const auto newline=source.find('\n',first+1);
    if(newline==std::string_view::npos) return {};
    source.remove_prefix(newline+1);
    std::vector<std::string> result;
    for(const auto& actor:document.at("scene_actors")) {
        const auto end=source.find('\n');
        if(end==std::string_view::npos) return {};
        auto row=source.substr(0,end);
        source.remove_prefix(end+1);
        if(row.ends_with('\r')) row.remove_suffix(1);
        if(row.ends_with(',')) row.remove_suffix(1);
        if(!row.starts_with("    {") || nlohmann::json::parse(row,nullptr,false)!=actor) return {};
        result.emplace_back(row);
    }
    return result;
}

std::string layoutText(const field::StationLayout& value,const field::StationLayout& initial,
                       const std::string& original,const std::vector<std::string>& rows) {
    if(value==initial) return original;
    if(rows.empty()||rows.size()!=initial.actors.size()||value.actors.empty()) return value.json().dump(2)+"\n";
    std::unordered_map<std::string_view,std::size_t> indices;
    for(std::size_t i=0;i<initial.actors.size();++i) indices.emplace(initial.actors[i].id,i);
    auto text=value.jsonWithoutActors().dump(2);
    text.resize(text.size()-2); // Replace the final newline and closing brace.
    text+=",\n  \"scene_actors\": [\n";
    for(std::size_t i=0;i<value.actors.size();++i) {
        const auto& actor=value.actors[i];
        const auto found=indices.find(actor.id);
        if(found==indices.end()) text+="    "+actor.compactRow();
        else {
            const auto& before=initial.actors[found->second];
            const auto& source=rows[found->second];
            if(actor==before) text+=source;
            else text+="    "+actor.compactRow(&before,source);
        }
        text+=i+1==value.actors.size()?"\n":",\n";
    }
    text+="  ]\n}\n";
    if(original.find("\r\n")==std::string::npos) return text;
    std::string windows;
    windows.reserve(text.size()+rows.size()+64);
    for(char c:text) {
        if(c=='\n') windows+='\r';
        windows+=c;
    }
    return windows;
}
template<class F> bool attempt(std::string* error,F f) {
    try { f();if(error) error->clear();return true; }
    catch(const std::exception& e) { if(error) *error=e.what();return false; }
}
// The layout saves world poses. Compute each inherited change from the saved
// pose once, even for nested packs or multi-selection that includes a child.
void moveAttachments(const field::StationLayout& saved,field::StationLayout& candidate,
                     const std::unordered_set<std::string_view>& edited) {
    if(edited.empty()) return;
    std::unordered_map<std::string_view,std::size_t> parents;
    for(std::size_t i=0;i<saved.actors.size();++i)
        parents.emplace(saved.actors[i].id,i);
    for(std::size_t i=0;i<saved.actors.size();++i) {
        const auto& source=saved.actors[i];
        if(source.attachedTo.empty()||edited.contains(source.id)) continue;
        auto id=std::string_view(source.attachedTo);
        while(!id.empty()&&!edited.contains(id)) id=saved.actors[parents.at(id)].attachedTo;
        if(id.empty()) continue;
        const auto parent=parents.at(id);
        const auto& before=saved.actors[parent];
        const auto& after=candidate.actors[parent];
        const auto& a=*std::get<ActorComponents>(before.settings).mesh;
        const auto& b=*std::get<ActorComponents>(after.settings).mesh;
        auto& child=candidate.actors[i];
        const bool rotated=a.pitch!=b.pitch||a.roll!=b.roll||a.yaw!=b.yaw;
        if(!rotated && b.scale==a.scale) {
            child.position+=after.position-before.position;
            continue;
        }
        const auto turn=engine::scene::staticMeshRotation(b)*glm::inverse(engine::scene::staticMeshRotation(a));
        const float ratio=b.scale/a.scale;
        child.position=after.position+turn*((source.position-before.position)*ratio);
        auto rotate=[&](glm::vec3 angles) {
            if(a.pitch==b.pitch && a.roll==b.roll)
                return angles+glm::vec3(0,b.yaw-a.yaw,0);
            const glm::mat3 r=glm::mat3_cast(turn*engine::scene::staticMeshRotation(
                engine::scene::StaticMesh{.yaw=angles.y,.pitch=angles.x,.roll=angles.z}));
            const bool pole=std::abs(r[2].y)>.999999f;
            return glm::degrees(glm::vec3(std::asin(std::clamp(-r[2].y,-1.f,1.f)),
                pole?std::atan2(-r[0].z,r[0].x):std::atan2(r[2].x,r[2].z),
                pole?0.f:std::atan2(r[0].y,r[1].y)));
        };
        if(auto* c=std::get_if<ActorComponents>(&child.settings)) {
            if(c->mesh) {
                auto& mesh=*c->mesh;
                const auto angles=rotate({mesh.pitch,mesh.yaw,mesh.roll});
                mesh.pitch=angles.x;mesh.yaw=std::remainder(angles.y,360.f);mesh.roll=angles.z;
                mesh.scale*=ratio;
            }
            if(c->character) c->character->yaw=std::remainder(rotate({0,c->character->yaw,0}).y,360.f);
            if(c->marker) c->marker->yaw=std::remainder(rotate({0,c->marker->yaw,0}).y,360.f);
            if(c->pointLight&&c->pointLight->cone) {
                auto& cone=*c->pointLight->cone;
                const auto aim=turn*field::stationCameraForward({cone.yaw,cone.pitch});
                cone.yaw=glm::degrees(std::atan2(-aim.x,-aim.z));
                cone.pitch=std::clamp(glm::degrees(std::asin(std::clamp(aim.y,-1.f,1.f))),-89.f,89.f);
            }
        } else if(auto* light=std::get_if<field::StationAreaLight>(&child.settings)) {
            light->rotation=rotate(light->rotation);
            light->rotation.y=std::remainder(light->rotation.y,360.f);
        }
    }
}
void setPosition(field::StationLayout& layout,const engine::editor::EditorProjectLayoutEdit& edit,bool batch=false) {
    if(!edit.stableId) throw std::runtime_error("Select a layout object");
    if(auto actor=findActor(layout,edit.stableId);actor!=layout.actors.end()) {
        if(!std::holds_alternative<field::StationWeather>(actor->settings))
            actor->position={edit.translation[0],edit.translation[1],edit.translation[2]};
        if(auto* light=std::get_if<field::StationAreaLight>(&actor->settings))
            light->rotation={edit.rotationDegrees[0],edit.rotationDegrees[1],edit.rotationDegrees[2]};
        if(auto* components=std::get_if<ActorComponents>(&actor->settings)) {
            if(components->mesh) {
                components->mesh->pitch=edit.rotationDegrees[0];
                components->mesh->yaw=edit.rotationDegrees[1];
                components->mesh->roll=edit.rotationDegrees[2];
                if(engine::scene::isPrimitiveMesh(*components->mesh))
                    components->mesh->half=glm::vec3(edit.scale[0],edit.scale[1],edit.scale[2])/components->mesh->scale;
            }
            if(components->marker) components->marker->yaw=edit.rotationDegrees[1];
            if(components->character) components->character->yaw=edit.rotationDegrees[1];
            if(!components->mesh) {
                const glm::vec3 half{edit.scale[0],edit.scale[1],edit.scale[2]};
                if(components->environment) components->environment->half=half;
                else if(components->fog) components->fog->half=half;
                else if(components->trigger&&!components->trigger->radius) components->trigger->half=half;
            }
        }
        actor->enabled=!edit.suppressed;
        if(!batch) layout.validate();
        return;
    }
    const std::string_view id(edit.stableId);
    const glm::vec2 position{edit.translation[0],edit.translation[2]};
    if(!std::isfinite(position.x)||!std::isfinite(position.y)||std::abs(position.x)>150||std::abs(position.y)>150)
        throw std::runtime_error("Keep layout points within 150 metres");
    if(id==playerStartId) {
        const auto origin=layout.defaultPlayerSpawn();
        if(edit.translation[1]!=origin.y) throw std::runtime_error("Player Start sits at the grounded spawn height");
        layout.playerStart.offset=position-glm::vec2(origin.x,origin.z);
        return;
    }
    const auto prop=std::ranges::find(layout.props,id,&field::StationLayoutPoint::id);
    if(prop!=layout.props.end()&&prop->foliage) {
        prop->position=position;
        return;
    }
    if(edit.translation[1]!=kLayoutHeight) throw std::runtime_error("Station layout points have a fixed height");
    if(id=="arena") layout.arena=position;
    else if(id=="field") layout.fieldCenter=position;
    else if(auto point=std::ranges::find(layout.boundary,id,&field::StationLayoutPoint::id);
            point!=layout.boundary.end()) point->position=position;
    else if(auto post=std::ranges::find(layout.props,id,&field::StationLayoutPoint::id);
            post!=layout.props.end()) post->position=position;
    else throw std::runtime_error("Select a boundary point or placed prop first");
}

bool occupiedByProp(const field::StationLayout& layout,glm::vec2 position) {
    const auto occupied=[position](const field::StationLayoutPoint& point) {
        return glm::distance(position,point.position)<.65f;
    };
    return std::ranges::any_of(layout.props,occupied)||std::ranges::any_of(layout.boundary,occupied);
}

glm::vec2 nearbyPropPosition(const field::StationLayout& layout,glm::vec2 anchor) {
    const auto origin=glm::clamp(anchor,glm::vec2(-150),glm::vec2(143));
    for(int slot=0;slot<64;++slot) {
        const glm::vec2 position=origin+glm::vec2(slot%8,slot/8);
        if(!occupiedByProp(layout,position)) return position;
    }
    throw std::runtime_error("There is no free position for the prop nearby");
}

std::string addProp(field::StationLayout& layout,glm::vec2 position,field::StationPropKind kind,
                    std::optional<std::string> folder=std::string{},std::optional<field::StationFoliageTransform> foliage={}) {
    const auto painted=layout.foliageCount();
    if(foliage&&painted>=field::StationLayout::maxFoliage)
        throw std::runtime_error("The station already has 512 painted foliage instances");
    if(!foliage&&layout.props.size()-painted>=field::StationLayout::maxProps)
        throw std::runtime_error("The station already has 64 placed props");
    if(occupiedByProp(layout,position)) throw std::runtime_error("Choose a position clear of the other station props");
    const bool marker=kind==field::StationPropKind::MarkerPost;
    const auto* asset=field::stationPropAssetId(kind);
    if(!asset) throw std::runtime_error("Unknown placed station prop");
    const auto prefix=std::string_view(asset).substr(std::string_view("station/").size());
    for(unsigned ordinal=1;;++ordinal) {
        auto id=std::string(prefix)+"-"+std::to_string(ordinal);
        if(std::ranges::find(layout.props,id,&field::StationLayoutPoint::id)==layout.props.end()&&
           std::ranges::find(layout.boundary,id,&field::StationLayoutPoint::id)==layout.boundary.end()) {
            const auto end=marker?std::ranges::find_if(layout.props,[](const auto& prop) {
                return prop.propKind!=field::StationPropKind::MarkerPost;
            }):
                layout.props.end();
            layout.props.insert(end,{id,position,std::move(folder),kind,foliage});
            return id;
        }
    }
}
float dressingRadius(field::StationPropKind kind) {
    switch(kind) {
    case field::StationPropKind::DesertScrub: return .8f;
    case field::StationPropKind::FuelPump: return .7f;
    default: return .55f;
    }
}

bool canScatterAt(const field::StationLayout& layout,std::span<const field::CourseBox> obstacles,
                  glm::vec2 position,float radius) {
    if(!layout.contains(position,radius+.4f)||!field::stationDressingGroundClear(position,radius+.4f))
        return false;
    for(const auto spawn:{layout.playerSpawn(),layout.willieSpawn()})
        if(glm::distance(position,{spawn.x,spawn.z})<2.5f+radius) return false;
    if(occupiedByProp(layout,position)) return false;
    if(std::ranges::any_of(layout.props,[&](const auto& prop) {
        const auto scale=prop.foliage?prop.foliage->scale:1.f;
        return glm::distance(position,prop.position)<radius+dressingRadius(prop.propKind)*scale+.35f;
    })) return false;
    return std::ranges::none_of(obstacles,[&](const field::CourseBox& box) {
        if(box.sensor||box.center.y-box.half.y>1.f||box.center.y+box.half.y<=.05f) return false;
        const glm::vec2 center{box.center.x,box.center.z},half{box.half.x,box.half.z};
        const auto d=position-center;
        const float c=std::cos(box.yaw),s=std::sin(box.yaw);
        const glm::vec2 local{c*d.x-s*d.y,s*d.x+c*d.y};
        return glm::distance(local,glm::clamp(local,-half,half))<radius+.35f;
    });
}
}
void StationLayoutEditor::bind(const std::string& path) {
    endLandscapeStroke();
    endFoliageStroke();
    clearModeling(true);
    endMeshPaint();
    if(path.empty()) { path_.clear();undo_.clear();redo_.clear();change_=Change::Edit;return; }
    const auto bytes=read(path);
    if(path==path_&&bytes==disk_) return;
    const auto document=nlohmann::json::parse(bytes);
    const auto parsed=field::StationLayout::parse(document);
    actorRows_=compactRows(bytes,document);
    initialText_=bytes;
    path_=path;disk_=bytes;draft_=saved_=initial_=parsed;undo_.clear();redo_.clear();change_=Change::Edit;
}
std::size_t StationLayoutEditor::index(const std::string& id) const {
    for(std::size_t i=0;i<draft_.boundary.size();++i) if(draft_.boundary[i].id==id) return i;
    throw std::runtime_error("Select a boundary point first");
}
bool StationLayoutEditor::persist(const field::StationLayout& value,std::string* error) {
    return attempt(error,[&] {
        value.validate();
        auto text=layoutText(value,initial_,initialText_,actorRows_);
        using engine::files::ConditionalWriteResult;
        const auto saved=engine::files::writeTextFileIfUnchanged(path_,disk_,text);
        if(saved==ConditionalWriteResult::Changed)
            throw std::runtime_error("The layout changed on disk. Reopen the scene before editing it.");
        if(saved==ConditionalWriteResult::Busy)
            throw std::runtime_error("Another editor is saving the station layout. Try again.");
        if(saved!=ConditionalWriteResult::Saved)
            throw std::runtime_error("Could not save the station layout.");
        disk_=std::move(text);
    });
}
bool StationLayoutEditor::preview(const engine::editor::EditorProjectLayoutEdit& edit,std::string* error) {
    return attempt(error,[&] {
        if(!available()) throw std::runtime_error("No station layout is active");
        if(dressingPreviewCount()) throw std::runtime_error("Apply or cancel the forecourt dressing preview first");
        if(edit.stableId && std::ranges::any_of(saved_.actors,[&](const auto& a){return a.attachedTo==edit.stableId;})) {
            auto candidate=saved_;
            setPosition(candidate,edit,true);
            moveAttachments(saved_,candidate,{edit.stableId});
            candidate.validate();
            draft_=std::move(candidate);
        } else setPosition(draft_,edit);
    });
}
void StationLayoutEditor::requireCleanDraft() const {
    if(!available()) throw std::runtime_error("No station layout is active");
    if(hasDraft()) throw std::runtime_error("Finish or cancel the current layout preview first");
}
bool StationLayoutEditor::onlyPropsChanged() const {
    return available() && draft_.meshPaint==saved_.meshPaint && draft_.landscape==saved_.landscape && draft_.props!=saved_.props && draft_.boundary==saved_.boundary &&
        draft_.arena==saved_.arena && draft_.fieldCenter==saved_.fieldCenter && draft_.actors==saved_.actors &&
        draft_.playerStart==saved_.playerStart && draft_.wesOverrides==saved_.wesOverrides &&
        draft_.willieOverrides==saved_.willieOverrides;
}
// Material sources remain dependencies after their last placement is removed.
static std::unordered_set<std::string_view> stationImports(std::span<const field::StationActor> actors) {
    std::unordered_set<std::string_view> assets;
    for(const auto& actor:actors) {
        const auto* parts=std::get_if<ActorComponents>(&actor.settings);
        if(parts&&parts->mesh&&field::isStationImport(parts->mesh->asset)) assets.insert(parts->mesh->asset);
        for(const auto& [_,binding]:actor.materialOverrides) assets.insert(binding.source);
    }
    return assets;
}

// Rendering reads mesh appearance, idle offsets and standalone lights from the current layout.
// Keep the simulation and colliders only if every other actor input is unchanged.
bool StationLayoutEditor::canReuseActorState(std::span<const field::StationActor> current,MaterialSources* changes) const {
    if(!std::ranges::equal(current,draft_.actors,[](const field::StationActor& before,const field::StationActor& after) {
        if(before==after) return true;
        auto expected=before;
        if(before.preset.starts_with("resident/")) expected.idleOffsetSeconds=after.idleOffsetSeconds;
        expected.attachedTo=after.attachedTo; // Link edits preserve every world transform.
        if(expected==after) return true;
        if(std::holds_alternative<field::StationAreaLight>(before.settings) &&
           std::holds_alternative<field::StationAreaLight>(after.settings)) {
            expected.position=after.position;
            expected.settings=after.settings;
        } else {
            auto* parts=std::get_if<ActorComponents>(&expected.settings);
            const auto* next=std::get_if<ActorComponents>(&after.settings);
            if(!parts||!next) return false;
            if(parts->mesh&&next->mesh) {
                if(parts->hinge&&next->hinge) parts->hinge=next->hinge;
                parts->mesh->tint=next->mesh->tint;
                expected.sharedTint=after.sharedTint;
                expected.materialOverrides=after.materialOverrides;
                expected.slotTints=after.slotTints;
            } else if(parts->pointLight&&next->pointLight&&*parts==ActorComponents{.pointLight=parts->pointLight}) {
                parts->pointLight=next->pointLight;
                expected.position=after.position;
            } else return false;
        }
        return expected==after;
    })) return false;
    // All mesh IDs match. Only an assignment can add or remove a dependency.
    const auto before=stationImports(current);
    const auto after=stationImports(draft_.actors);
    if(!changes) return before==after;
    *changes={};
    for(const auto id:after) if(!before.contains(id)) changes->added.emplace_back(id);
    for(const auto id:before) if(!after.contains(id)) changes->removed.emplace_back(id);
    return true;
}
bool StationLayoutEditor::canReuseStaticMeshes(std::span<const field::StationActor> current, std::string_view preparedImport) const {
    const auto dynamic=[](const auto& actor) { return !field::isStationStaticGeometry(actor); };
    const auto unchangedOrMovedLight=[](const field::StationActor& before,const field::StationActor& after) {
        if(before==after) return true;
        if(before.attachedTo.empty()) return false;
        // Lights follow the fixture in world space. They have no collider
        // or trigger state to recreate when we rebuild the static solids.
        auto moved=before;
        moved.position=after.position;
        if(auto* light=std::get_if<field::StationAreaLight>(&moved.settings)) {
            const auto* next=std::get_if<field::StationAreaLight>(&after.settings);
            if(!next) return false;
            light->rotation=next->rotation;
        } else {
            auto* parts=std::get_if<ActorComponents>(&moved.settings);
            const auto* next=std::get_if<ActorComponents>(&after.settings);
            if(!parts||!parts->pointLight||*parts!=ActorComponents{.pointLight=parts->pointLight}||
               !next||!next->pointLight) return false;
            auto& cone=parts->pointLight->cone;
            const auto& aim=next->pointLight->cone;
            if(cone&&aim) { cone->yaw=aim->yaw;cone->pitch=aim->pitch; }
        }
        return moved==after;
    };
    if(!std::ranges::equal(current|std::views::filter(dynamic),draft_.actors|std::views::filter(dynamic),
                           unchangedOrMovedLight)) return false;
    // Count disabled meshes too. The first placement can bring its own
    // validated model. Last removal still needs the old GPU scope retired.
    auto available=stationImports(current);
    if(!preparedImport.empty()) available.insert(preparedImport);
    return available==stationImports(draft_.actors);
}
bool StationLayoutEditor::onlyActorsChanged() const {
    return available() && draft_.meshPaint==saved_.meshPaint && draft_.landscape==saved_.landscape && draft_.actors!=saved_.actors && draft_.boundary==saved_.boundary &&
        draft_.arena==saved_.arena && draft_.fieldCenter==saved_.fieldCenter && draft_.props==saved_.props &&
        draft_.playerStart==saved_.playerStart && draft_.wesOverrides==saved_.wesOverrides &&
        draft_.willieOverrides==saved_.willieOverrides;
}
bool StationLayoutEditor::onlyLandscapeChanged() const {
    return available() && draft_.meshPaint==saved_.meshPaint && (draft_.landscape!=saved_.landscape||draft_.landscapeFolder!=saved_.landscapeFolder) && draft_.boundary==saved_.boundary &&
        draft_.arena==saved_.arena && draft_.fieldCenter==saved_.fieldCenter && draft_.props==saved_.props &&
        draft_.actors==saved_.actors && draft_.playerStart==saved_.playerStart &&
        draft_.wesOverrides==saved_.wesOverrides && draft_.willieOverrides==saved_.willieOverrides;
}
bool StationLayoutEditor::onlyMeshPaintChanged() const {
    return available()&&draft_.meshPaint!=saved_.meshPaint&&draft_.landscape==saved_.landscape&&
        draft_.props==saved_.props&&draft_.boundary==saved_.boundary&&draft_.arena==saved_.arena&&
        draft_.fieldCenter==saved_.fieldCenter&&draft_.actors==saved_.actors&&draft_.playerStart==saved_.playerStart&&
        draft_.wesOverrides==saved_.wesOverrides&&draft_.willieOverrides==saved_.willieOverrides;
}

bool StationLayoutEditor::beginMeshPaint(std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        meshPaintActive_=true;
        lastPaintDab_.reset();
    });
}

void StationLayoutEditor::paintMesh(engine::scene::MeshPaintStamp stamp,bool erase) {
    if(!meshPaintActive_) return;
    auto& paint=draft_.meshPaint;
    const glm::mat3 basis(stamp.right,stamp.up,stamp.depth);
    if(std::abs(glm::determinant(basis))<1e-10f) return;
    const auto toBrush=glm::inverse(basis);
    const auto sameTarget=[&](const auto& dab) {
        return dab.target==stamp.target&&dab.materialSource==stamp.materialSource;
    };
    const auto apply=[&](const auto& dab) {
        if(erase) {
            std::erase_if(paint,[&](const auto& previous) {
                if(!sameTarget(previous)) return false;
                const auto local=toBrush*(previous.center-dab.center);
                return glm::dot(glm::vec2(local),glm::vec2(local))<=1&&std::abs(local.z)<=1.8f;
            });
        } else if(paint.size()<engine::scene::kMeshPaintMaximumStamps) paint.push_back(dab);
    };
    if(lastPaintDab_&&sameTarget(*lastPaintDab_)&&
       glm::dot(glm::normalize(stamp.depth),glm::normalize(lastPaintDab_->depth))>.87f) {
        auto delta=toBrush*(stamp.center-lastPaintDab_->center);
        const auto distance=glm::length(glm::vec2(delta));
        if(distance<.45f&&std::abs(delta.z)<.35f) return;
        if(distance<12&&std::abs(delta.z)<1) {
            const auto last=lastPaintDab_->center;
            const auto end=stamp.center;
            const int count=std::max(1,static_cast<int>(std::ceil(distance/.48f)));
            for(int i=1;i<=count;++i) {
                stamp.center=glm::mix(last,end,float(i)/count);
                apply(stamp);
            }
            lastPaintDab_=std::move(stamp);
            return;
        }
    }
    apply(stamp);
    lastPaintDab_=std::move(stamp);
}

void StationLayoutEditor::leaveMeshPaint() { lastPaintDab_.reset(); }

void StationLayoutEditor::endMeshPaint() {
    meshPaintActive_=false;
    lastPaintDab_.reset();
}

void StationLayoutEditor::cancelMeshPaint() {
    if(meshPaintActive_) cancel();
}

bool StationLayoutEditor::stageLandscape(std::optional<engine::scene::LandscapeTerrain> terrain,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        if(terrain) terrain->validate();
        if(!terrain) draft_.landscapeFolder.clear();
        draft_.landscape=std::move(terrain);
    });
}
bool StationLayoutEditor::stageLandscapePlan(const engine::editor::EditorLandscapePlan& plan,std::string* error,
    const std::function<void(engine::scene::LandscapeTerrain&)>& assignMaterial) {
    return attempt(error,[&] {
        requireCleanDraft();
        auto terrain=draft_.landscape;
        if(plan.create) {
            if(terrain) throw std::runtime_error("Remove the existing Landscape before creating another.");
            const auto& grid=*plan.create;
            if(grid.heights||grid.heightCount!=0) throw std::runtime_error("Landscape plans create a flat grid.");
            terrain=engine::scene::LandscapeTerrain::make(grid.columns,grid.rows,glm::make_vec3(grid.origin),grid.spacing);
        }
        if(!terrain) throw std::runtime_error("Create a Landscape before applying strokes.");
        if(assignMaterial) assignMaterial(*terrain);
        for(const auto& stroke:plan.strokes) {
            const auto& brush=stroke.brush;
            if(engine::scene::landscapePaintTool(brush.tool)&&!terrain->canPaint(brush.tool))
                throw std::runtime_error("Choose a Landscape paint material that supports this brush before painting.");
            if(stroke.points.empty() || !(brush.radius>=.25f&&brush.radius<=64&&
                brush.strength>=.01f&&brush.strength<=2))
                throw std::runtime_error("Invalid Landscape stroke or brush settings.");
            for(const auto point:stroke.points)
                if(!terrain->heightAt(point)) throw std::runtime_error("A Landscape stroke point is outside the patch.");
            auto previous=stroke.points.front();
            const float flattenHeight=*terrain->heightAt(previous);
            terrain->dab(previous,brush,flattenHeight);
            for(const auto point:stroke.points.subspan(1))
                landscapeSegment(*terrain,point,brush,flattenHeight,previous);
        }
        terrain->validate();
        draft_.landscape=std::move(terrain);
    });
}

bool StationLayoutEditor::previewLandscapeStroke(const engine::editor::EditorLandscapeStroke& stroke,std::string* error) {
    using Phase=engine::editor::EditorLandscapeStrokePhase;
    if(error) error->clear();
    if(stroke.phase==Phase::Leave) {
        landscapeBrushCenter_.reset();
        return true;
    }
    const auto ray=viewportSegment(stroke.pixel);
    const auto hit=ray&&draft_.landscape ? draft_.landscape->hit(ray->first,ray->second) : std::nullopt;
    if(!hit) {
        landscapeBrushCenter_.reset();
        return false;
    }
    if(engine::scene::landscapePaintTool(stroke.brush.tool)&&!draft_.landscape->canPaint(stroke.brush.tool)) {
        landscapeBrushCenter_.reset();
        if(error) *error="Choose a Landscape paint material before painting.";
        return false;
    }
    if(!std::isfinite(stroke.brush.radius)||stroke.brush.radius<.25f||stroke.brush.radius>64) return false;
    const glm::vec2 point(hit->x,hit->z);
    landscapeBrushCenter_=point;
    landscapeBrushRadius_=stroke.brush.radius;
    if(stroke.phase==Phase::Hover) return true;
    if(stroke.phase==Phase::Begin) {
        return attempt(error,[&] {
            requireCleanDraft();
            landscapeFlattenHeight_=hit->y;
            landscapeLastDab_=point;
            draft_.landscape->dab(point,stroke.brush,landscapeFlattenHeight_);
        });
    }
    if(stroke.phase!=Phase::Move||!landscapeLastDab_) return false;
    landscapeSegment(*draft_.landscape,point,stroke.brush,landscapeFlattenHeight_,*landscapeLastDab_);
    return true;
}
void StationLayoutEditor::endLandscapeStroke() {
    landscapeLastDab_.reset();
    landscapeBrushCenter_.reset();
}
void StationLayoutEditor::cancelLandscapeStroke() {
    if(landscapeLastDab_) cancel();
    else endLandscapeStroke();
}
bool StationLayoutEditor::previewFoliageStroke(const engine::editor::EditorFoliageStroke& stroke,
    std::span<const field::CourseBox> obstacles,std::string* error) {
    using Phase=engine::editor::EditorLandscapeStrokePhase;
    using Tool=engine::editor::EditorFoliageTool;
    if(error) error->clear();
    if(stroke.phase==Phase::Leave) {
        foliageBrushCenter_.reset();
        if(foliageStrokeActive_) foliageLastDab_.reset();
        return true;
    }
    const auto& brush=stroke.brush;
    if(!available()||brush.assets.empty()||brush.assets.size()>8||!std::isfinite(brush.radius)||
       brush.radius<.5f||brush.radius>24||!std::isfinite(brush.density)||brush.density<.05f||brush.density>4||
       !std::isfinite(brush.minimumScale)||!std::isfinite(brush.maximumScale)||
       brush.minimumScale<.25f||brush.maximumScale>4||brush.maximumScale<brush.minimumScale) return false;

    const auto ray=viewportSegment(stroke.pixel);
    const auto terrain=ray&&draft_.landscape?draft_.landscape->hit(ray->first,ray->second):std::nullopt;
    std::optional<glm::vec2> point;
    if(terrain) {
        if(brush.landscape) point=glm::vec2(terrain->x,terrain->z);
    } else if(brush.ground) {
        const auto ground=dropPosition(stroke.pixel);
        if(ground&&(!draft_.landscape||!draft_.landscape->heightAt(*ground))) point=ground;
    }
    if(!point||!draft_.contains(*point)) {
        foliageBrushCenter_.reset();
        if(foliageStrokeActive_) foliageLastDab_.reset();
        return false;
    }

    foliageBrushCenter_=point;
    foliageRadius_=brush.tool==Tool::Single?.5f:brush.radius;
    foliageErasing_=brush.tool==Tool::Erase;
    if(stroke.phase==Phase::Hover) return true;
    if(stroke.phase==Phase::Begin) return attempt(error,[&] {
        requireCleanDraft();
        if(brush.tool!=Tool::Erase&&draft_.foliageCount()>=field::StationLayout::maxFoliage)
            throw std::runtime_error("The station already has 512 painted foliage instances");
        foliageDab(*point,brush,obstacles);
        foliageLastDab_=point;
        foliageStrokeActive_=true;
    });
    if(stroke.phase!=Phase::Move||!foliageStrokeActive_) return false;
    if(brush.tool==Tool::Single) return true;
    if(!foliageLastDab_) {
        foliageDab(*point,brush,obstacles);
        foliageLastDab_=point;
        return true;
    }
    const auto from=*foliageLastDab_;
    const auto distance=glm::distance(from,*point);
    const float stride=brush.radius*.5f;
    const int count=std::min(static_cast<int>(distance/stride),64);
    if(count==0) return true;
    for(int step=1;step<=count;++step)
        foliageDab(glm::mix(from,*point,std::min(step*stride/distance,1.f)),brush,obstacles);
    foliageLastDab_=glm::mix(from,*point,std::min(count*stride/distance,1.f));
    return true;
}

void StationLayoutEditor::foliageDab(glm::vec2 center,const engine::editor::EditorFoliageBrush& brush,
    std::span<const field::CourseBox> obstacles) {
    using Tool=engine::editor::EditorFoliageTool;
    const auto acceptsSurface=[&](glm::vec2 position) {
        return draft_.landscape&&draft_.landscape->heightAt(position) ? brush.landscape : brush.ground;
    };
    const auto enabled=[&](field::StationPropKind kind) {
        return std::ranges::find(brush.assets,field::stationPropAssetId(kind))!=brush.assets.end();
    };
    if(brush.tool==Tool::Erase) {
        std::erase_if(draft_.props,[&](const auto& prop) {
            return prop.foliage&&enabled(prop.propKind)&&acceptsSurface(prop.position)&&
                glm::distance(center,prop.position)<=brush.radius;
        });
        return;
    }

    std::vector<field::StationPropKind> types;
    for(auto kind:{field::StationPropKind::DesertStone,field::StationPropKind::DesertScrub})
        if(enabled(kind)) types.push_back(kind);
    if(types.empty()) return;
    auto count=draft_.foliageCount();
    const int desired=brush.tool==Tool::Single ? 1 : std::clamp(
        int(std::round(glm::pi<float>()*brush.radius*brush.radius*brush.density*.36f)),1,64);
    const auto seed=static_cast<unsigned>(std::lround((center.x+150)*400))^
        (static_cast<unsigned>(std::lround((center.y+150)*400))*0x9e3779b9u);
    std::mt19937 random(seed);
    std::uniform_real_distribution<float> unit(0.f,1.f);
    const auto target=std::min(field::StationLayout::maxFoliage,count+desired);
    for(int sample=0;sample<(brush.tool==Tool::Single?1:desired*8)&&count<target;++sample) {
        const auto kind=types[random()%types.size()];
        const float angle=unit(random)*glm::two_pi<float>();
        const float offset=sample==0?0.f:std::sqrt(unit(random))*brush.radius;
        const auto position=center+offset*glm::vec2(std::cos(angle),std::sin(angle));
        const float scale=std::lerp(brush.minimumScale,brush.maximumScale,unit(random));
        if(!acceptsSurface(position)||!canScatterAt(draft_,obstacles,position,dressingRadius(kind)*scale)) continue;
        addProp(draft_,position,kind,std::string{},
            field::StationFoliageTransform{scale,brush.randomYaw?unit(random)*360.f:0.f});
        ++count;
    }
}

void StationLayoutEditor::endFoliageStroke() {
    foliageBrushCenter_.reset();
    foliageLastDab_.reset();
    foliageStrokeActive_=false;
}

void StationLayoutEditor::cancelFoliageStroke() {
    if(foliageStrokeActive_) cancel();
    else endFoliageStroke();
}

bool StationLayoutEditor::previewModeling(const engine::editor::EditorModelingStroke& stroke,std::string* error) {
    using Phase=engine::editor::EditorLandscapeStrokePhase;
    if(error) error->clear();
    modelingPreview_.reset();
    const auto ray=viewportSegment(stroke.pixel);
    if(!ray) return false;
    const auto delta=ray->second-ray->first;
    if(std::abs(delta.y)<1e-6f) return false;
    const float time=(stroke.brush.base-ray->first.y)/delta.y;
    if(time<0||time>1) return false;
    const auto hit=ray->first+time*delta;
    const glm::vec2 cursor(hit.x,hit.z);
    if(stroke.phase==Phase::Move&&!modelingStart_) return false;
    const auto preview=engine::editor::modelingFootprint(modelingStart_.value_or(cursor),cursor,stroke.brush);
    if(!preview) return false;
    if(stroke.phase==Phase::Begin) {
        if(!attempt(error,[&] {requireCleanDraft();})) return false;
        modelingStart_=cursor;
    }
    modelingBrush_=stroke.brush;
    modelingPreview_=preview;
    return true;
}

bool StationLayoutEditor::finishModeling(std::string* created,std::string* error) {
    using Shape=engine::editor::EditorModelingShape;
    if(created) created->clear();
    if(error) error->clear();
    const auto footprint=modelingStart_?modelingPreview_:std::nullopt;
    clearModeling(true);
    if(!footprint) return false;

    struct ShapeInfo { const char* id; const char* name; glm::vec3 tint; };
    const auto info=[&]() -> ShapeInfo {
        switch(modelingBrush_.shape) {
        case Shape::Block:return {"blockout/block","Block",{.65f,.76f,.85f}};
        case Shape::Platform:return {"blockout/platform","Platform",{.58f,.72f,.58f}};
        case Shape::Road:return {"blockout/road","Road",{.39f,.46f,.53f}};
        case Shape::Wall:return {"blockout/wall","Wall",{.82f,.68f,.54f}};
        case Shape::Ramp:return {"blockout/ramp","Ramp",{.64f,.67f,.78f}};
        }
        return {};
    }();
    if(!info.id) return false;
    const auto center=(footprint->minimum+footprint->maximum)*.5f;
    ActorComponents components;
    components.mesh=engine::scene::StaticMesh{
        .asset=modelingBrush_.shape==Shape::Ramp?"primitive/ramp":"primitive/cube",
        .half=footprint->dimensions*.5f,.yaw=footprint->yaw,.solid=modelingBrush_.solid,.tint=info.tint};
    const field::StationActorPreset preset{info.id,info.name,"Environment/Blockout",
        {center.x,modelingBrush_.base,center.y},std::move(components)};
    return stageActor(preset,std::nullopt,created,error);
}

void StationLayoutEditor::clearModeling(bool cancelStroke) {
    modelingPreview_.reset();
    if(cancelStroke) modelingStart_.reset();
}

void StationLayoutEditor::drawModelingGuide(IRenderBackend& renderer,const glm::mat4& vp,int width,int height) const {
    if(!modelingPreview_) return;
    const auto& preview=*modelingPreview_;
    const float spacing=modelingBrush_.grid;
    const float heightOnGrid=modelingBrush_.base+.035f;
    const auto center=(preview.minimum+preview.maximum)*.5f;
    const auto gridCenter=glm::floor(center/spacing)*spacing;
    std::vector<IRenderBackend::WorldMeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    auto segment=[&](glm::vec3 a,glm::vec3 b,glm::vec3 color,float thickness) {
        const glm::vec3 horizontal{b.z-a.z,0,a.x-b.x};
        const auto normal=glm::dot(horizontal,horizontal)>1e-8f?
            glm::normalize(horizontal)*thickness:glm::vec3(thickness,0,0);
        const std::array corners{a-normal,b-normal,b+normal,a+normal};
        const auto first=static_cast<std::uint32_t>(vertices.size());
        for(const auto& p:corners) vertices.push_back({p.x,p.y,p.z,0,0,color.r,color.g,color.b,1});
        for(auto index:std::array{0,1,2,0,2,3,2,1,0,3,2,0}) indices.push_back(first+index);
    };
    constexpr int cells=10;
    const float extent=cells*spacing;
    for(int i=-cells;i<=cells;++i) {
        const auto tint=i==0?glm::vec3(.29f,.55f,.62f):glm::vec3(.24f,.35f,.38f);
        const auto x=gridCenter.x+i*spacing,z=gridCenter.y+i*spacing;
        segment({x,heightOnGrid,gridCenter.y-extent},{x,heightOnGrid,gridCenter.y+extent},tint,spacing*.012f);
        segment({gridCenter.x-extent,heightOnGrid,z},{gridCenter.x+extent,heightOnGrid,z},tint,spacing*.012f);
    }
    const auto outline=modelingStart_?glm::vec3(.25f,1.f,.78f):glm::vec3(.41f,.82f,1.f);
    constexpr std::array<glm::vec3,8> box{{
        {-.5f,0,-.5f},{.5f,0,-.5f},{.5f,0,.5f},{-.5f,0,.5f},
        {-.5f,1,-.5f},{.5f,1,-.5f},{.5f,1,.5f},{-.5f,1,.5f}}};
    constexpr std::array<std::array<int,2>,12> boxEdges{{
        {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}}};
    const auto rotation=glm::angleAxis(glm::radians(preview.yaw),glm::vec3(0,1,0));
    const glm::vec3 origin{center.x,heightOnGrid,center.y};
    const auto draw=[&](const auto& points,const auto& edges) {
        for(const auto& edge:edges) {
            const auto a=origin+rotation*(points[edge[0]]*preview.dimensions);
            const auto b=origin+rotation*(points[edge[1]]*preview.dimensions);
            segment(a,b,outline,.025f);
        }
    };
    if(modelingBrush_.shape==engine::editor::EditorModelingShape::Ramp)
        draw(engine::scene::kRampVertices,engine::scene::kRampEdges);
    else draw(box,boxEdges);

    IRenderBackend::WorldTextureData material;
    material.materialMode=255;
    material.alphaMode=2;
    material.depthTestEnabled=0;
    renderer.drawWorldIndexedMeshTextured(vertices.data(),vertices.size(),indices.data(),indices.size(),
        &material,glm::value_ptr(vp),width,height);
}

bool StationLayoutEditor::stageBatch(std::span<const engine::editor::EditorProjectLayoutEdit> edits,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        auto candidate=saved_;
        std::unordered_set<std::string_view> objects;
        for(const auto& edit:edits) {
            if(!edit.stableId||!objects.insert(edit.stableId).second)
                throw std::runtime_error("A layout batch requires distinct object IDs");
            const auto rotation=std::string_view(edit.stableId)==playerStartId
                ? std::array{0.f,candidate.playerStart.yawDegrees,0.f} : std::array<float,3>{};
            const auto actor=findActor(candidate,edit.stableId);
            const bool isActor=actor!=candidate.actors.end();
            const auto* components=isActor?std::get_if<ActorComponents>(&actor->settings):nullptr;
            const bool scalable=components&&(components->mesh?engine::scene::isPrimitiveMesh(*components->mesh):
                components->trigger||components->environment||components->fog);
            if((!scalable&&edit.scale!=std::array<float,3>{1,1,1}) ||
                (!isActor&&(edit.rotationDegrees!=rotation||edit.suppressed)))
                throw std::runtime_error("Station layout batches only move points on the X/Z plane");
            setPosition(candidate,edit,true);
        }
        moveAttachments(saved_,candidate,objects);
        candidate.validate();
        draft_=std::move(candidate);
    });
}
const field::StationActor* StationLayoutEditor::actor(std::string_view id) const {
    const auto it=findActor(draft_,id);
    return available()&&it!=draft_.actors.end()?&*it:nullptr;
}

bool StationLayoutEditor::stageActor(const field::StationActorPreset& preset,std::optional<glm::vec2> position,
                                    std::string* created,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        auto candidate=saved_;
        auto at=preset.position;
        if(candidate.authoredOnly&&std::string_view(preset.id)=="primitive/plane") at=glm::vec3(0);
        if(position) {at.x=position->x;at.z=position->y;}
        const bool weather=std::holds_alternative<field::StationWeather>(preset.settings);
        const auto id=weather?"actor/weather":nextActorId(candidate,preset.settings);
        field::StationActor added{id,weather?"World Environment":preset.name,"",
            preset.id,weather?glm::vec3{}:at,true,preset.settings};
        if(auto existing=findActor(candidate,id);existing!=candidate.actors.end()) {
            existing->preset=std::move(added.preset);
            existing->settings=std::move(added.settings);
            existing->enabled=true;
        }
        else candidate.actors.push_back(std::move(added));
        candidate.validate();
        draft_=std::move(candidate);
        if(created) *created=id;
    });
}

std::vector<engine::editor::EditorProjectCommandField> StationLayoutEditor::actorFields(std::string_view id) const {
    const auto* item=actor(id);
    if(!item) return {};
    using namespace engine::editor;
    const auto number=[](const char* key,const char* name,float value,float low,float high,float step) {
        return EditorProjectCommandField{.id=key,.displayName=name,.kind=EditorProjectCommandFieldKind::Float,
            .defaultFloat=value,.minimumFloat=low,.maximumFloat=high,.stepFloat=step};
    };
    if(const auto* camera=std::get_if<field::StationCamera>(&item->settings)) {
        std::vector<EditorProjectCommandField> fields{
            number("fov","Field of View",camera->fieldOfView,15,110,1),
            number("yaw","Yaw",camera->yaw,-360,360,1),number("pitch","Pitch",camera->pitch,-89,89,1)};
        if(camera->railSeconds) fields.push_back(number("rail-seconds","Travel time (s)",*camera->railSeconds,.1f,60,.1f));
        return fields;
    }
    if(const auto* light=std::get_if<field::StationAreaLight>(&item->settings)) return {
        number("intensity","Intensity",light->intensity,0,200,1),number("range","Range",light->range,.5f,60,.5f),
        number("width","Source Width",light->width,.01f,10,.005f),number("height","Source Height",light->height,.01f,10,.005f),
        number("red","Red",light->color.r,0,1,.05f),number("green","Green",light->color.g,0,1,.05f),
        number("blue","Blue",light->color.b,0,1,.05f)};
    if(const auto* c=std::get_if<ActorComponents>(&item->settings)) {
        std::vector<EditorProjectCommandField> fields;
        if(const auto& zone=item->followZone) fields={
            number("distance","Follow Distance",zone->distance,.5f,30,.05f),
            number("pivot-height","Probe Height",zone->pivotHeight,0,3,.01f),
            number("eye-height","Eye Lift",zone->eyeHeight,-2,3,.01f),
            number("extra-fov","Additional Field of View",zone->extraFov,-20,30,.5f),
            number("downward-tilt","Downward Tilt",zone->downwardTilt,-30,45,.5f),
            number("priority","Priority",zone->priority,0,100,1)};
        if(item->preset.starts_with("resident/")) fields.push_back(residentIdleOffset(item->idleOffsetSeconds));
        engine::scene::actorProperties(*c,[&](auto,auto key,auto label,float v,float low,float high,float step){
            if(item->meshCollision&&std::string_view(key).starts_with("collision-half-")) return;
            fields.push_back(number(key,label,v,low,high,step));
        },[&](auto,auto key,auto label,bool v){
            fields.push_back({.id=key,.displayName=label,.defaultBoolean=v});
        });
        return fields;
    }
    const auto& weather=std::get<field::StationWeather>(item->settings);
    return {number("hour","Time of Day",weather.hour,0,23.99f,.25f),number("rain","Rain Strength",weather.rain,0,1,.05f),
        {.id="mist",.displayName="Mist",.defaultBoolean=weather.mist},
        {.id="cycle",.displayName="Day/Night Cycle",.defaultBoolean=weather.cycle}};
}

namespace {
void assignActorField(field::StationActor& target,const engine::editor::EditorProjectCommandValue& value) {
    const std::string_view key(value.id);
    const auto number=value.floatValue;
    if(auto* camera=std::get_if<field::StationCamera>(&target.settings)) {
        if(key=="fov") camera->fieldOfView=number;
        else if(key=="yaw") camera->yaw=number;
        else if(key=="pitch") camera->pitch=number;
        else camera->railSeconds=number;
    } else if(auto* light=std::get_if<field::StationAreaLight>(&target.settings)) {
        if(key=="intensity") light->intensity=number;
        else if(key=="range") light->range=number;
        else if(key=="width") light->width=number;
        else if(key=="height") light->height=number;
        else if(key=="red") light->color.r=number;
        else if(key=="green") light->color.g=number;
        else light->color.b=number;
    } else if(auto* components=std::get_if<ActorComponents>(&target.settings)) {
        if(!target.sharedTint.empty()&&key.starts_with("tint-"))
            throw std::runtime_error("Use Material Tint to change the shared color or make this mesh independent.");
        if(key=="idle-offset") target.idleOffsetSeconds=number;
        if(auto& zone=target.followZone) {
            if(key=="distance") zone->distance=number;
            if(key=="pivot-height") zone->pivotHeight=number;
            if(key=="eye-height") zone->eyeHeight=number;
            if(key=="extra-fov") zone->extraFov=number;
            if(key=="downward-tilt") zone->downwardTilt=number;
            if(key=="priority") zone->priority=number;
        }
        engine::scene::actorProperties(*components,[&](auto,auto id,auto,float& v,auto,auto,auto){
            if(key==id) v=value.floatValue;
        },[&](auto,auto id,auto,bool& v){
            if(key==id) v=value.booleanValue;
        });
    } else {
        auto& weather=std::get<field::StationWeather>(target.settings);
        if(key=="hour") weather.hour=number;
        else if(key=="rain") weather.rain=number;
        else if(key=="mist") weather.mist=value.booleanValue;
        else weather.cycle=value.booleanValue;
    }
}
}

bool StationLayoutEditor::stageSharedProperties(const char* key,
    std::span<const engine::editor::SharedPropertyChange> edits,std::vector<std::string>& affected,std::string* error) {
    affected.clear();
    return attempt(error,[&] {
        requireCleanDraft();
        using namespace engine::editor;
        if(!key||!*key||edits.size()<2) throw std::runtime_error("Select a field on at least two actors");
        std::unordered_set<std::string_view> selected;
        auto candidate=saved_;
        bool changed=false;
        for(const auto& edit:edits) {
            if(!selected.insert(edit.actor).second) throw std::runtime_error("Duplicate actor in selection");
            const auto fields=actorFields(edit.actor);
            const auto field=std::ranges::find_if(fields,[&](const auto& f){return std::string_view(key)==f.id;});
            if(field==fields.end()) throw std::runtime_error("Missing Inspector field on "+edit.actor);
            const bool numeric=field->kind==EditorProjectCommandFieldKind::Float;
            const ActorFieldValue before=numeric?ActorFieldValue(field->defaultFloat):ActorFieldValue(field->defaultBoolean);
            if(edit.before!=before||edit.after.index()!=before.index())
                throw std::runtime_error("Inspector value or type changed on "+edit.actor+". Review the selection again.");
            EditorProjectCommandValue value{.id=key};
            if(numeric) {
                value.floatValue=std::get<float>(edit.after);
                if(!std::isfinite(value.floatValue)||value.floatValue<field->minimumFloat||value.floatValue>field->maximumFloat)
                    throw std::runtime_error("Outside the permitted range on "+edit.actor);
            } else value.booleanValue=std::get<bool>(edit.after);
            auto target=findActor(candidate,edit.actor);
            assignActorField(*target,value);
            changed|=edit.before!=edit.after;
        }
        if(!changed) throw std::runtime_error("The selected values are already set");
        moveAttachments(saved_,candidate,selected);
        candidate.validate();
        for(std::size_t i=0;i<candidate.actors.size();++i)
            if(!selected.contains(candidate.actors[i].id)&&candidate.actors[i]!=saved_.actors[i])
                affected.push_back(candidate.actors[i].id);
        draft_=std::move(candidate);
    });
}

bool StationLayoutEditor::stageActorField(std::string_view id,const engine::editor::EditorProjectCommandValue& value,
                                         std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        auto candidate=saved_;
        auto target=findActor(candidate,id);
        if(target==candidate.actors.end()||!value.id) throw std::runtime_error("Select a scene actor first");
        const auto fields=actorFields(id);
        const std::string_view key(value.id);
        if(std::ranges::none_of(fields,[&](const auto& field){return key==field.id;}))
            throw std::runtime_error("Unknown scene actor property");
        assignActorField(*target,value);
        moveAttachments(saved_,candidate,{id});
        candidate.validate();
        draft_=std::move(candidate);
    });
}

bool StationLayoutEditor::stageActorPrefab(std::string_view prefab,std::span<const field::StationActor> defaults,
    std::optional<glm::vec2> position,std::string* created,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        if(defaults.empty()||defaults.size()>24) throw std::runtime_error("A prefab needs 1 to 24 actors");
        auto candidate=saved_;
        const glm::vec2 base=position.value_or(glm::vec2(-3,-17));

        const auto first=candidate.actors.size();
        std::map<std::string,std::string,std::less<>> remap;
        for(auto actor:defaults) {
            const auto id=nextActorId(candidate,actor.settings);
            if(!remap.emplace(actor.id,id).second) throw std::runtime_error("Duplicate actor in prefab");
            actor.id=id;
            actor.preset=prefab;
            actor.folder.clear();
            actor.position+=glm::vec3(base.x,0,base.y);
            candidate.actors.push_back(std::move(actor));
        }
        for(std::size_t i=first;i<candidate.actors.size();++i) {
            auto& c=std::get<ActorComponents>(candidate.actors[i].settings);
            if(c.trigger&&!c.trigger->target.empty()) {
                const auto target=remap.find(c.trigger->target);
                if(target==remap.end()) c.trigger->target.clear();
                else c.trigger->target=target->second;
            }
        }
        candidate.validate();
        if(created) *created=candidate.actors[first].id;
        draft_=std::move(candidate);
    });
}
bool StationLayoutEditor::inspectMeshTint(engine::editor::MeshTintTargets ids,engine::editor::MeshTintSelection& result,
                                          std::optional<std::uint32_t> slot) const {
    if(!available()||ids.empty()) return false;
    std::unordered_set<std::string_view> selected;
    for(const auto* id:ids) if(!id||!*id||!selected.insert(id).second) return false;
    engine::editor::MeshTintSelection state;
    std::unordered_map<std::string_view,std::size_t> groups;
    const auto addChoice=[&](const std::string& name,glm::vec3 value) {
        if(name.empty()) return;
        const auto [it,added]=groups.emplace(name,state.choices.size());
        if(added) state.choices.push_back({name,{value.r,value.g,value.b}});
        ++state.choices[it->second].users;
    };
    std::string_view asset;
    bool first=true;
    for(const auto& actor:draft_.actors) {
        const auto* parts=std::get_if<ActorComponents>(&actor.settings);
        if(!parts||!parts->mesh) continue;
        const auto& mesh=*parts->mesh;
        addChoice(actor.sharedTint,mesh.tint);
        for(const auto& [_,entry]:actor.slotTints) addChoice(entry.sharedTint,entry.color);
        if(!selected.erase(actor.id)) continue;
        auto value=mesh.tint;
        auto name=std::string_view(actor.sharedTint);
        if(slot) {
            const auto found=actor.slotTints.find(*slot);
            const auto local=found!=actor.slotTints.end();
            value=local?found->second.color:glm::vec3(1);
            name=local?std::string_view(found->second.sharedTint):std::string_view{};
        }
        const engine::editor::MeshTintColor color{value.r,value.g,value.b};
        if(first) {
            asset=mesh.asset;
            state.color=color;
            state.sharedName=name;
            first=false;
        } else {
            if(asset!=mesh.asset) asset={};
            state.mixedColor|=state.color!=color;
            state.mixedSource|=state.sharedName!=name;
        }
    }
    if(!selected.empty()||(slot&&!field::isStationImport(asset))) return false;
    if(state.mixedSource) state.sharedName.clear();
    std::ranges::sort(state.choices,{},&engine::editor::SharedMeshTint::name);
    if(!slot&&!asset.empty()) for(const auto& actor:draft_.actors) {
        const auto* parts=std::get_if<ActorComponents>(&actor.settings);
        if(parts&&parts->mesh&&parts->mesh->asset==asset) state.sameMeshIds.push_back(actor.id);
    }
    result=std::move(state);
    return true;
}

bool StationLayoutEditor::stageMeshMaterial(engine::editor::MeshTintTargets ids,std::uint32_t slot,
    const std::optional<field::StationMaterialOverride>& binding,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        engine::editor::MeshTintSelection selection;
        if(!inspectMeshTint(ids,selection,slot)) throw std::runtime_error("Select placements of the same imported mesh.");
        auto candidate=saved_;
        for(const auto* id:ids) {
            auto& overrides=findActor(candidate,id)->materialOverrides;
            if(binding) overrides[slot]=*binding;
            else overrides.erase(slot);
        }
        candidate.validate();
        draft_=std::move(candidate);
    });
}

bool StationLayoutEditor::stageMeshTint(engine::editor::MeshTintTargets ids,const engine::editor::MeshTintEdit& edit,
                                        std::string* error,std::optional<std::uint32_t> slot) {
    using engine::editor::MeshTintOperation;
    return attempt(error,[&] {
        requireCleanDraft();
        engine::editor::MeshTintSelection selection;
        if(!inspectMeshTint(ids,selection,slot)) throw std::runtime_error("Select placed meshes only.");
        auto color=edit.color;
        std::string name;
        const auto group=std::ranges::find(selection.choices,edit.name,&engine::editor::SharedMeshTint::name);
        switch(edit.operation) {
        case MeshTintOperation::Create:
            if(edit.name.empty()||group!=selection.choices.end())
                throw std::runtime_error("Choose a new name for this shared tint.");
            name=edit.name;
            break;
        case MeshTintOperation::Assign:
            if(group==selection.choices.end()) throw std::runtime_error("That shared tint is unavailable.");
            name=group->name;
            color=group->color;
            break;
        case MeshTintOperation::EditShared:
            if(group==selection.choices.end()||edit.name!=selection.sharedName)
                throw std::runtime_error("Select meshes using the same shared tint.");
            name=group->name;
            break;
        case MeshTintOperation::SetLocal:
        case MeshTintOperation::Unlink: break;
        default: throw std::runtime_error("Unknown tint operation.");
        }
        std::unordered_set<std::string_view> selected(ids.begin(),ids.end());
        auto candidate=saved_;
        const glm::vec3 value{color[0],color[1],color[2]};
        for(auto& actor:candidate.actors) {
            if(edit.operation==MeshTintOperation::EditShared) {
                if(actor.sharedTint==name) std::get<ActorComponents>(actor.settings).mesh->tint=value;
                for(auto& [_,entry]:actor.slotTints) if(entry.sharedTint==name) entry.color=value;
                continue;
            }
            if(!selected.contains(actor.id)) continue;
            if(slot) {
                auto& entry=actor.slotTints[*slot];
                entry.sharedTint=name;
                if(edit.operation!=MeshTintOperation::Unlink) entry.color=value;
                if(entry==field::StationSlotTint{}) actor.slotTints.erase(*slot);
            } else {
                actor.sharedTint=name;
                if(edit.operation!=MeshTintOperation::Unlink)
                    std::get<ActorComponents>(actor.settings).mesh->tint=value;
            }
        }
        candidate.validate();
        draft_=std::move(candidate);
    });
}

bool StationLayoutEditor::stageActorLink(std::string_view actorId,std::string_view key,std::string_view value,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        auto candidate=saved_;
        auto item=findActor(candidate,actorId);
        if(item==candidate.actors.end()) throw std::runtime_error("Select an actor");
        if(auto* camera=std::get_if<field::StationCamera>(&item->settings)) {
            if(key=="look-at") camera->lookAt=value;
            else if(key=="rail-end"&&camera->railSeconds) camera->railEnd=value;
            else throw std::runtime_error("Unknown camera link");
            candidate.validate();
            draft_=std::move(candidate);
            return;
        }
        auto* c=std::get_if<ActorComponents>(&item->settings);
        if(!c) throw std::runtime_error("Select a component actor");
        if(key=="mesh"&&c->mesh) {
            if(c->mesh->asset!=value) {
                item->slotTints.clear();
                item->materialOverrides.clear();
            }
            c->mesh->asset=value;
        }
        else if(key=="material"&&c->mesh) c->mesh->material=value;
        else if(key=="action"&&c->trigger) {
            if(c->trigger->action!=value) c->trigger->target.clear();
            c->trigger->action=value;
            if(value=="camera") c->trigger->onExit=false;
        }
        else if(key=="target"&&c->trigger) c->trigger->target=value;
        else if(key=="model"&&c->character) c->character->model=value;
        else if(key=="sound"&&c->emitter) c->emitter->sound=value;
        else if(key=="effect"&&c->emitter) c->emitter->effect=value;
        else throw std::runtime_error("Unknown actor link");
        candidate.validate();
        draft_=std::move(candidate);
    });
}
bool StationLayoutEditor::stagePlayerStartYaw(float yaw,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        auto candidate=saved_;
        candidate.playerStart.yawDegrees=yaw;
        candidate.validate();
        draft_=std::move(candidate);
    });
}

bool StationLayoutEditor::stageCharacterOverride(bool player,std::string_view id,float value,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        auto candidate=saved_;
        auto& overrides=player?candidate.wesOverrides:candidate.willieOverrides;
        overrides.insert_or_assign(std::string(id),value);
        candidate.validate();
        draft_=std::move(candidate);
    });
}

bool StationLayoutEditor::stageResetCharacterOverrides(bool player,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        auto candidate=saved_;
        (player?candidate.wesOverrides:candidate.willieOverrides).clear();
        draft_=std::move(candidate);
    });
}

bool StationLayoutEditor::stageActorName(const engine::editor::EditorProjectLayoutObjectCommand& command,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        auto candidate=saved_;
        const auto item=findActor(candidate,command.stableId?command.stableId:"");
        if(item==candidate.actors.end()||!command.value) throw std::runtime_error("Select a scene actor first");
        item->name=command.value;
        candidate.validate();
        draft_=std::move(candidate);
    });
}
bool StationLayoutEditor::stageProp(std::string* created,std::string* error,std::optional<glm::vec2> position,
                                   field::StationPropKind kind) {
    if(created) created->clear();
    return attempt(error,[&] {
        requireCleanDraft();
        const auto offset=kind==field::StationPropKind::DesertScrub?glm::vec2(2,-2):
            kind==field::StationPropKind::DesertStone?glm::vec2(2,2):
            kind==field::StationPropKind::FuelPump?glm::vec2(3,-3):glm::vec2(2.25f,-2);
        const auto at=position?*position:nearbyPropPosition(draft_,draft_.fieldCenter+offset);
        auto id=addProp(draft_,at,kind);
        if(created) *created=std::move(id);
    });
}
bool StationLayoutEditor::commit(std::string* error) {
    if(!hasDraft()) { if(error) error->clear();return true; }
    auto next=draft_;
    auto& history=change_==Change::Undo?redo_:undo_;
    history.push_back(saved_);
    if(!persist(next,error)) {
        history.pop_back();
        if(change_!=Change::Dressing) cancel();
        return false;
    }
    if(change_==Change::Undo) undo_.pop_back();
    else if(change_==Change::Redo) redo_.pop_back();
    else redo_.clear();
    if(undo_.size()>64) undo_.erase(undo_.begin());
    saved_=std::move(next);change_=Change::Edit;return true;
}
std::size_t StationLayoutEditor::dressingPreviewCount() const {
    return available()&&change_==Change::Dressing ? draft_.props.size()-saved_.props.size() : 0;
}

bool StationLayoutEditor::previewDressing(const ForecourtDressing& settings,
                                         std::span<const field::CourseBox> obstacles,std::string* error) {
    return attempt(error,[&] {
        if(!dressingPreviewCount()) requireCleanDraft();
        if(!glm::all(glm::lessThanEqual(glm::abs(settings.center),glm::vec2(150)))||
           !glm::all(glm::greaterThanEqual(settings.size,glm::vec2(1)))||
           !glm::all(glm::lessThanEqual(settings.size,glm::vec2(100)))||
           settings.count==0||settings.count>field::StationLayout::maxProps)
            throw std::runtime_error("Choose a valid forecourt area and prop count");
        const auto count=std::min<std::size_t>(settings.count,field::StationLayout::maxProps-(saved_.props.size()-saved_.foliageCount()));
        if(!count) throw std::runtime_error("The station already has 64 placed props");

        auto candidate=saved_;
        std::mt19937 random(settings.seed);
        // Sample a quarter-metre grid so the same seed produces the same candidates on each platform.
        const glm::ivec2 low=glm::ivec2(glm::ceil((settings.center-settings.size*.5f)*4.f));
        const glm::ivec2 high=glm::ivec2(glm::floor((settings.center+settings.size*.5f)*4.f));
        const glm::uvec2 steps(high-low+1);
        std::size_t added=0;
        for(std::size_t trial=0;trial<count*150&&added<count;++trial) {
            const auto x=random()%steps.x;
            const auto z=random()%steps.y;
            const glm::vec2 position=glm::vec2(low+glm::ivec2(x,z))*.25f;
            const auto kind=added%3==0?field::StationPropKind::DesertStone:field::StationPropKind::DesertScrub;
            if(!canScatterAt(candidate,obstacles,position,dressingRadius(kind))) continue;
            addProp(candidate,position,kind);
            ++added;
        }
        if(!added) throw std::runtime_error("No clear ground in this area. Move or enlarge the preview area.");
        candidate.validate();
        draft_=std::move(candidate);
        change_=Change::Dressing;
    });
}
bool StationLayoutEditor::stageReset(const char* id,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        if(!id) throw std::runtime_error("Select a layout object");
        if(std::string_view(id)==playerStartId) draft_.playerStart=initial_.playerStart;
        else if(std::string_view(id)=="arena") draft_.arena=initial_.arena;
        else if(std::string(id)=="field") draft_.fieldCenter=initial_.fieldCenter;
        else if(auto post=std::ranges::find(draft_.props,std::string_view(id),&field::StationLayoutPoint::id);
                post!=draft_.props.end()) {
            const auto original=std::ranges::find(initial_.props,post->id,&field::StationLayoutPoint::id);
            if(original==initial_.props.end()) throw std::runtime_error("Use Undo or Delete for newly placed props");
            post->position=original->position;
        }
        else {
            auto i=index(id);auto it=std::find_if(initial_.boundary.begin(),initial_.boundary.end(),[&](const auto& p){return p.id==id;});
            if(it==initial_.boundary.end()) throw std::runtime_error("Use Undo or Delete for newly added points");
            draft_.boundary[i]=*it;
        }
    });
}
std::uint32_t StationLayoutEditor::repeatLimit(const char* const* ids,std::size_t count) const {
    if(!available()||!ids||!count||count>saved_.actors.size()||hasDraft()) return 0;
    std::unordered_set<std::string_view> selected;
    std::size_t solids=0;
    for(std::size_t i=0;i<count;++i) {
        if(!ids[i]||!selected.insert(ids[i]).second) return 0;
        const auto* item=actor(ids[i]);
        const auto* parts=item?std::get_if<ActorComponents>(&item->settings):nullptr;
        if(!parts||!parts->mesh||*parts!=ActorComponents{.mesh=parts->mesh}) return 0;
        if(parts->mesh->solid) ++solids;
    }
    auto limit=(field::StationLayout::maxActors-saved_.actors.size())/count;
    if(solids) limit=std::min(limit,(field::StationLayout::maxActorSlots-saved_.actorSlots())/solids);
    return static_cast<std::uint32_t>(limit);
}
bool StationLayoutEditor::stageRepeat(const engine::editor::EditorSceneRepeat& repeat,
    std::vector<std::string>* created,std::string* error) {
    if(created) created->clear();
    return attempt(error,[&] {
        requireCleanDraft();
        if(!repeat.copies||repeat.copies>repeatLimit(repeat.objects,repeat.count))
            throw std::runtime_error("Select static meshes and choose a copy count within the scene budget.");
        const glm::vec3 offset{repeat.offset[0],repeat.offset[1],repeat.offset[2]};
        if(offset==glm::vec3(0)) throw std::runtime_error("Enter a nonzero offset between copies.");
        auto candidate=saved_;
        std::vector<std::string> copies;
        unsigned ordinal=1;
        for(std::uint32_t row=1;row<=repeat.copies;++row) {
            const auto first=candidate.actors.size();
            for(std::size_t i=0;i<repeat.count;++i) {
                auto copy=*actor(repeat.objects[i]);
                do { copy.id="actor/placed-"+std::to_string(ordinal++); }
                while(findActor(saved_,copy.id)!=saved_.actors.end());
                copy.position+=static_cast<float>(row)*offset;
                const auto suffix=" Copy "+std::to_string(row);
                if(copy.name.size()+suffix.size()<=100) copy.name+=suffix;
                copies.push_back(copy.id);
                candidate.actors.push_back(std::move(copy));
            }
            for(auto i=first;i<candidate.actors.size();++i) {
                auto& parent=candidate.actors[i].attachedTo;
                if(parent.empty()) continue;
                for(std::size_t j=0;j<repeat.count;++j) if(parent==repeat.objects[j]) {
                    parent=candidate.actors[first+j].id;
                    break;
                }
            }
        }
        candidate.validate();
        draft_=std::move(candidate);
        if(created) *created=std::move(copies);
    });
}
bool StationLayoutEditor::stageDuplicate(const char* id,std::string* created,std::string* error) {
    if(created) created->clear();
    return attempt(error,[&] {
        requireCleanDraft();
        const std::string_view selected=id?id:"";
        if(const auto* item=actor(selected);item&&!std::holds_alternative<field::StationWeather>(item->settings)) {
            auto candidate=saved_;
            auto copy=*item;
            copy.id=nextActorId(candidate,item->settings);
            copy.position.x=std::clamp(copy.position.x+1.f,-150.f,150.f);
            copy.name=copy.name.substr(0,95)+" Copy";
            candidate.actors.push_back(copy);
            candidate.validate();
            draft_=std::move(candidate);
            if(created) *created=std::move(copy.id);
            return;
        }
        if(auto post=std::ranges::find(draft_.props,selected,&field::StationLayoutPoint::id);
           post!=draft_.props.end()) {
            const auto position=nearbyPropPosition(draft_,post->position+glm::vec2(1,0));
            auto newId=addProp(draft_,position,post->propKind,post->editorFolder,post->foliage);
            if(created) *created=std::move(newId);
            return;
        }
        auto i=index(std::string(selected));auto p=draft_.boundary[i];
        p.position=(p.position+draft_.boundary[(i+1)%draft_.boundary.size()].position)*.5f;
        for(unsigned n=1;;++n) {
            p.id="point-"+std::to_string(n);
            if(std::ranges::find(draft_.boundary,p.id,&field::StationLayoutPoint::id)==draft_.boundary.end()&&
               std::ranges::find(draft_.props,p.id,&field::StationLayoutPoint::id)==draft_.props.end()) break;
        }
        draft_.boundary.insert(draft_.boundary.begin()+i+1,p);
        if(created) *created=std::move(p.id);
    });
}
std::vector<engine::editor::SceneFixtureLight> StationLayoutEditor::fixtureLights() const {
    using namespace engine::editor;
    std::unordered_map<std::string_view,const field::StationActor*> actors;
    for(const auto& actor:draft_.actors) actors.emplace(actor.id,&actor);
    std::vector<SceneFixtureLight> result;
    for(const auto& actor:draft_.actors) {
        const auto describe=[&](const auto& light,const char* type) {
            SceneFixtureLight item{actor.id,actor.name,type,actor.enabled,
                {light.intensity,light.range,{light.color.r,light.color.g,light.color.b}},{}};
            // A lamp may attach to a lens that is itself attached to the cabinet.
            for(auto* owner=&actor;!owner->attachedTo.empty();) {
                owner=actors.at(owner->attachedTo);
                item.owners.push_back({owner->id,owner->name});
            }
            result.push_back(std::move(item));
        };
        if(const auto* area=std::get_if<field::StationAreaLight>(&actor.settings)) describe(*area,"Rect");
        if(const auto* c=std::get_if<ActorComponents>(&actor.settings);c&&c->pointLight)
            describe(*c->pointLight,c->pointLight->cone?"Spot":"Point");
    }
    return result;
}

bool StationLayoutEditor::stageFixtureLights(std::span<const engine::editor::SceneFixtureLightEdit> edits,
                                            std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        if(edits.empty()) throw std::runtime_error("Choose at least one light.");
        const auto lights=fixtureLights();
        auto candidate=saved_;
        std::unordered_set<std::string_view> seen;
        for(const auto& edit:edits) {
            if(!seen.emplace(edit.before.id).second || std::ranges::find(lights,edit.before)==lights.end())
                throw std::runtime_error("Light selection or fixture changed. Reopen Fixture Lights.");
            const auto& value=edit.after;
            if(!(value.intensity>=0 && value.intensity<=200 && value.range>=.5f && value.range<=60 &&
                 std::ranges::all_of(value.color,[](float c){return c>=0 && c<=1;})))
                throw std::runtime_error(edit.before.name+" needs intensity 0–200, range 0.5–60 m and RGB 0–1.");
            auto& settings=findActor(candidate,edit.before.id)->settings;
            const auto set=[&](auto& light) {
                light.intensity=value.intensity;
                light.range=value.range;
                light.color={value.color[0],value.color[1],value.color[2]};
            };
            if(auto* area=std::get_if<field::StationAreaLight>(&settings)) set(*area);
            else set(*std::get<ActorComponents>(settings).pointLight);
        }
        candidate.validate();
        draft_=std::move(candidate);
    });
}

bool StationLayoutEditor::inspectAttachments(engine::editor::SceneAttachmentIds ids,
        engine::editor::SceneAttachmentSelection* out,std::string* error) const {
    const auto invalid=[&] {
        if(error) *error="Select one or more placed actors to edit their attachments.";
        return false;
    };
    if(!available()||ids.empty()||ids.size()>draft_.actors.size()) return invalid();
    std::unordered_set<std::string_view> selected;
    for(const char* id:ids) if(!id||!selected.emplace(id).second) return invalid();
    const auto matches=std::ranges::count_if(draft_.actors,[&](const auto& item){
        return selected.contains(item.id)&&!std::holds_alternative<field::StationWeather>(item.settings);
    });
    if(!std::cmp_equal(matches,ids.size())) return invalid();
    if(!out) return true;

    // Walk the validated parent chains once per actor. Parents outside the
    // selection stay eligible, children of any selected root cannot be targets.
    std::unordered_map<std::string_view,std::string_view> parents;
    for(const auto& item:draft_.actors) parents.emplace(item.id,item.attachedTo);
    engine::editor::SceneAttachmentSelection result;
    for(const auto& item:draft_.actors) {
        auto parent=std::string_view(item.attachedTo);
        while(!parent.empty()&&!selected.contains(parent)) parent=parents.at(parent);
        const auto row=[&]{return engine::editor::SceneAttachmentObject{item.id,item.name,item.attachedTo};};
        if(!parent.empty()) result.descendants.push_back(row());
        else if(selected.contains(item.id)) result.roots.push_back(row());
        else if(field::isStationStaticGeometry(item)) result.candidates.push_back(row());
    }
    *out=std::move(result);
    return true;
}

bool StationLayoutEditor::stageAttachments(engine::editor::SceneAttachmentIds ids,
        const engine::editor::SceneAttachmentSelection& expected,const char* parent,std::string* error) {
    engine::editor::SceneAttachmentSelection current;
    if(!inspectAttachments(ids,&current,error)) return false;
    return attempt(error,[&] {
        requireCleanDraft();
        if(current!=expected) throw std::runtime_error("The hierarchy changed. Reopen Edit Attachments.");
        if(!parent||(*parent&&std::ranges::find(current.candidates,parent,&engine::editor::SceneAttachmentObject::id)
                            ==current.candidates.end()))
            throw std::runtime_error("Choose a static mesh outside the selected branches.");
        auto candidate=saved_;
        for(const auto& root:current.roots) findActor(candidate,root.id)->attachedTo=parent;
        if(candidate==saved_) throw std::runtime_error("The selected objects already have those links.");
        candidate.validate();
        draft_=std::move(candidate);
    });
}

bool StationLayoutEditor::stageFolderMove(const engine::editor::EditorProjectLayoutObjectCommand& command,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        const std::string_view selected=command.stableId?command.stableId:"";
        auto candidate=saved_;
        if(selected==landscapeId&&candidate.landscape&&command.value) {
            candidate.landscapeFolder=command.value;
            candidate.validate();
            draft_=std::move(candidate);
            return;
        }
        if(auto item=findActor(candidate,selected);item!=candidate.actors.end()&&command.value) {
            item->folder=command.value;
            item->attachedTo.clear();
            candidate.validate();
            draft_=std::move(candidate);
            return;
        }
        const auto post=std::ranges::find(candidate.props,selected,&field::StationLayoutPoint::id);
        if(post==candidate.props.end()||!command.value) throw std::runtime_error("Select a placed station prop to move.");
        post->editorFolder=std::string(command.value);
        candidate.validate();
        draft_=std::move(candidate);
    });
}
bool StationLayoutEditor::stageRemove(const char* id,std::string* error) {
    return stageRemove(std::span(&id,1),error);
}

bool StationLayoutEditor::stageRemove(std::span<const char* const> ids,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        if(ids.empty()) throw std::runtime_error("Select one or more objects to delete.");
        auto candidate=saved_;
        for(const auto* id:ids) {
            const std::string_view selected=id?id:"";
            if(selected==landscapeId&&candidate.landscape) {
                candidate.landscape.reset();
                candidate.landscapeFolder.clear();
            } else if(auto item=findActor(candidate,selected);item!=candidate.actors.end()) {
                candidate.actors.erase(item);
                std::erase_if(candidate.meshPaint,[&](const auto& paint) {return paint.target==selected;});
                for(auto& actor:candidate.actors) {
                    if(actor.attachedTo==selected) actor.attachedTo.clear();
                    if(auto* c=std::get_if<ActorComponents>(&actor.settings);c&&c->trigger&&c->trigger->target==selected)
                        c->trigger->target.clear();
                    if(auto* camera=std::get_if<field::StationCamera>(&actor.settings)) {
                        if(camera->lookAt==selected) camera->lookAt.clear();
                        if(camera->railEnd==selected) camera->railEnd.clear();
                    }
                }
            } else if(auto post=std::ranges::find(candidate.props,selected,&field::StationLayoutPoint::id);
                      post!=candidate.props.end()) {
                candidate.props.erase(post);
            } else if(auto point=std::ranges::find(candidate.boundary,selected,&field::StationLayoutPoint::id);
                      point!=candidate.boundary.end()) {
                candidate.boundary.erase(point);
            } else throw std::runtime_error("This scene object cannot be deleted.");
        }
        candidate.validate();
        draft_=std::move(candidate);
    });
}
bool StationLayoutEditor::stageHistory(bool redo,std::string* error) {
    return attempt(error,[&] {
        requireCleanDraft();
        const auto& history=redo?redo_:undo_;
        if(history.empty()) throw std::runtime_error(redo?"There is no layout edit to redo":"There is no layout edit to undo");
        draft_=history.back();
        change_=redo?Change::Redo:Change::Undo;
    });
}
void StationLayoutEditor::project(const glm::mat4& vp,int width,int height) { vp_=vp;width_=width;height_=height; }
std::optional<std::pair<glm::vec3,glm::vec3>> StationLayoutEditor::viewportSegment(const engine::editor::EditorSceneAssetDrop& drop) const {
    if(!available()||width_<=0||height_<=0||drop.width!=width_||drop.height!=height_||
       !std::isfinite(drop.x)||!std::isfinite(drop.y)||drop.x<0||drop.y<0||drop.x>=width_||drop.y>=height_) return {};
    const auto inverse=glm::inverse(vp_);
    const glm::vec2 ndc(2.f*drop.x/width_-1.f,1.f-2.f*drop.y/height_);
    const auto nearClip=inverse*glm::vec4(ndc,-1,1);
    const auto farClip=inverse*glm::vec4(ndc,1,1);
    if(std::abs(nearClip.w)<1e-6f||std::abs(farClip.w)<1e-6f) return {};
    return std::pair{glm::vec3(nearClip)/nearClip.w,glm::vec3(farClip)/farClip.w};
}
std::optional<glm::vec2> StationLayoutEditor::dropPosition(const engine::editor::EditorSceneAssetDrop& drop) const {
    const auto segment=viewportSegment(drop);
    if(!segment) return {};
    const auto nearPoint=segment->first;
    const auto ray=segment->second-nearPoint;
    if(std::abs(ray.y)<1e-6f) return {};
    const auto distance=(kLayoutHeight-nearPoint.y)/ray.y;
    if(distance<0||distance>1) return {};
    const auto point=nearPoint+distance*ray;
    if(!std::isfinite(point.x)||!std::isfinite(point.z)||std::abs(point.x)>150||std::abs(point.z)>150) return {};
    return glm::round(glm::vec2(point.x,point.z)*4.f)*.25f;
}
engine::editor::EditorProjectLayoutObject StationLayoutEditor::object(std::size_t i) const {
    using namespace engine::editor;
    if(i>=count()) return {};
    const std::size_t guides=draft_.authoredOnly?0:2;
    const auto firstProp=guides+draft_.boundary.size();
    const auto firstActor=firstProp+draft_.props.size();
    if(i>=firstActor) {
        const auto& actor=draft_.actors[i-firstActor];
        const auto* light=std::get_if<field::StationAreaLight>(&actor.settings);
        const auto* weather=std::get_if<field::StationWeather>(&actor.settings);
        const auto* c=std::get_if<ActorComponents>(&actor.settings);
        const auto* camera=std::get_if<field::StationCamera>(&actor.settings);
        const auto* title=actor.preset.starts_with("resident/")?"Resident":
            actor.followZone?"Follow Camera Zone":c?engine::scene::actorType(*c):weather?"World Environment":light?"Rect Light":
            camera&&camera->railSeconds?"Rail Camera":"Camera";
        const char* folder=actor.folder.c_str();
        EditorProjectLayoutObject result{.stableId=actor.id.c_str(),.displayName=actor.name.c_str(),.typeName=title,
            .coordinateSystem="World metres (X / height / Z)",.categoryPath=folder,
            .prefabAssetId=actor.preset.c_str(),.capabilities=EditorProjectLayoutRename|EditorProjectLayoutReparent|
                EditorProjectLayoutDelete|EditorProjectLayoutBatchDelete|EditorProjectLayoutSuppress|
                (weather?0u:EditorProjectLayoutTranslate|EditorProjectLayoutDuplicate)|(light?EditorProjectLayoutRotate:0u)};
        result.suppressed=!actor.enabled;
        result.translation={actor.position.x,actor.position.y,actor.position.z};
        if(light) result.rotationDegrees={light->rotation.x,light->rotation.y,light->rotation.z};
        if(c) {
            result.inspectorSummary=actor.meshCollision?"Collision follows the imported triangles when Solid collision is enabled.":
                c->hinge?"Show Selected Collision to see the door, its swing and its approach trigger.":
                c->mesh&&engine::scene::isPrimitiveMesh(*c->mesh)?"The primitive shape also defines its solid collision.":
                c->mesh?"Solid collision uses a box. Half sizes are in metres before uniform scale.":
                "Place components in the level and edit their runtime settings.";
            if(c->mesh||c->marker||c->character) {
                result.capabilities|=engine::editor::EditorProjectLayoutRotate;
                if(c->mesh) result.rotationDegrees={c->mesh->pitch,c->mesh->yaw,c->mesh->roll};
                else result.rotationDegrees[1]=c->marker?c->marker->yaw:c->character->yaw;
            }
            if(c->mesh?engine::scene::isPrimitiveMesh(*c->mesh):(c->environment||c->fog||(c->trigger&&!c->trigger->radius))) {
                const auto half=engine::scene::actorBounds(*c);
                result.capabilities|=engine::editor::EditorProjectLayoutScale;
                result.sourceScale=result.scale={half.x,half.y,half.z};
            }
        }
        if(weather) result.viewportMask=EditorProjectLayoutViewportNone;
        else {
            auto half=c?engine::scene::actorBounds(*c):glm::vec3(.35f);
            auto boundsCenter=actor.position;
            if(c&&c->mesh&&!c->environment&&!c->fog&&!c->character&&(!c->trigger||c->hinge)) {
                const auto axes=glm::mat3_cast(engine::scene::staticMeshRotation(*c->mesh));
                const bool sidePivot=c->hinge&&!engine::scene::isPrimitiveMesh(*c->mesh);
                boundsCenter+=axes*glm::vec3(sidePivot?half.x:0,half.y,0);
                half=glm::abs(axes[0])*half.x+glm::abs(axes[1])*half.y+glm::abs(axes[2])*half.z;
            } else if(c&&c->character) {
                boundsCenter.y+=half.y;
            }
            result.boundsMinimum={boundsCenter.x-half.x,boundsCenter.y-half.y,boundsCenter.z-half.z};
            result.boundsMaximum={boundsCenter.x+half.x,boundsCenter.y+half.y,boundsCenter.z+half.z};
            projectHandle(result);
        }
        return result;
    }
    const bool arena=guides&&i==0,field=guides&&i==1,markerPost=i>=firstProp;
    const auto& points=markerPost?draft_.props:draft_.boundary;
    const auto* point=i<guides?nullptr:&points[i-(markerPost?firstProp:guides)];
    const bool pump=markerPost&&point->propKind==field::StationPropKind::FuelPump;
    const bool stone=markerPost&&point->propKind==field::StationPropKind::DesertStone;
    const bool scrub=markerPost&&point->propKind==field::StationPropKind::DesertScrub;
    const auto p=arena?draft_.arena:field?draft_.fieldCenter:point->position;
    EditorProjectLayoutObject o;
    o.stableId=arena?"arena":field?"field":point->id.c_str();
    o.displayName=arena?"Battle arena":field?"Field approach":o.stableId;
    o.typeName=arena?"Battle area":field?"Overworld spawns":pump?"Fuel pump mesh":stone?"Stone mesh":
        scrub?"Vegetation":markerPost?"Marker post":"Boundary point";
    if(markerPost) o.prefabAssetId=field::stationPropAssetId(point->propKind);
    if(markerPost&&point->foliage) o.typeName=stone?"Painted stone":"Painted scrub";
    if(stone) o.targetKind="rock";
    o.categoryPath=markerPost?(point->editorFolder?point->editorFolder->c_str():draft_.authoredOnly?"":defaultPropFolder(point->propKind)):
        arena?"Battlefield Layout":field?"Characters":"Environment/World Map Exits";
    o.coordinateSystem="World metres (X / height / Z)";o.translationLabel="Position (X / height / Z)";
    o.inspectorTitle=o.displayName;
    o.inspectorSummary=arena?"Moves the battle cast, cameras and effects independently of the overworld.":
        field?"Moves the player and Willie in the forecourt; battles use the separate arena.":
        pump?"Fuel pump from the prepared Outskirt environment.":
        stone?"Decorative stone from the prepared Outskirt environment.":
        scrub?"Atriplex scrub using the prepared Outskirt vegetation package.":
        markerPost?"Decorative station marker visible during play.":
        "Crossing the edge to the next point opens the world map. Posts mark corners and road edges.";
    o.viewportHint=markerPost?"Drag X or Z to position this prop.":"Drag X or Z. Duplicate a boundary point to insert a midpoint.";
    o.resetLabel="Restore position from scene open";
    o.capabilities=EditorProjectLayoutTranslate|EditorProjectLayoutLockTranslationY|EditorProjectLayoutReset;
    if(!arena&&!field) o.capabilities|=EditorProjectLayoutDuplicate|EditorProjectLayoutDelete;
    if(markerPost) o.capabilities|=EditorProjectLayoutReparent|EditorProjectLayoutBatchDelete;
    o.viewportMask=EditorProjectLayoutViewportScene;
    o.translationSnap={.25f,0,.25f};o.fineTranslationSnap={.05f,0,.05f};
    o.translation={p.x,kLayoutHeight,p.y};o.sourceTranslation=o.translation;
    o.boundsMinimum={p.x-.4f,0,p.y-.4f};o.boundsMaximum={p.x+.4f,1,p.y+.4f};
    if(pump) {o.boundsMinimum={p.x-.65f,0,p.y-.65f};o.boundsMaximum={p.x+.65f,2.4f,p.y+.65f};}
    if(scrub) {o.boundsMinimum={p.x-.85f,0,p.y-.85f};o.boundsMaximum={p.x+.85f,1.1f,p.y+.85f};}
    if(markerPost&&point->foliage) {
        const float y=draft_.propHeight(*point), radius=(scrub?.85f:.55f)*point->foliage->scale;
        o.translation[1]=y;
        o.boundsMinimum={p.x-radius,y,p.y-radius};
        o.boundsMaximum={p.x+radius,y+radius*1.4f,p.y+radius};
    }
    if(arena) {
        const auto half=draft_.battleGuideHalfSize();
        o.boundsMinimum={p.x-half.x,0,p.y-half.y};
        o.boundsMaximum={p.x+half.x,1,p.y+half.y};
    }
    if(arena) o.sourceTranslation={initial_.arena.x,kLayoutHeight,initial_.arena.y};
    else if(field) o.sourceTranslation={initial_.fieldCenter.x,kLayoutHeight,initial_.fieldCenter.y};
    else {
        const auto& sourcePoints=markerPost?initial_.props:initial_.boundary;
        const auto original=std::ranges::find(sourcePoints,point->id,&field::StationLayoutPoint::id);
        if(original!=sourcePoints.end()) {
            o.sourceTranslation={original->position.x,kLayoutHeight,original->position.y};
        } else {
            o.hasOverride=true;
            if(markerPost) o.capabilities&=~EditorProjectLayoutReset;
        }
    }
    o.hasOverride|=o.translation!=o.sourceTranslation||(markerPost&&point->editorFolder.has_value());
    projectHandle(o);
    return o;
}
engine::editor::EditorProjectLayoutObject StationLayoutEditor::playerStartObject() const {
    using namespace engine::editor;
    const auto center=draft_.playerSpawn();
    const auto offset=initial_.playerStart.offset;
    const auto source=draft_.defaultPlayerSpawn()+glm::vec3(offset.x,0,offset.y);
    EditorProjectLayoutObject result{
        .stableId=playerStartId,.displayName="Player Start",.typeName="Player Start",
        .coordinateSystem="World metres (X / height / Z)",
        .inspectorSummary="Sets where Wes spawns and faces when the Outskirt opening loads.",
        .viewportHint="Drag X or Z to position Player Start. Set facing in the Spawn section.",
        .resetLabel="Restore start from scene open",
        .capabilities=EditorProjectLayoutTranslate|EditorProjectLayoutLockTranslationY|EditorProjectLayoutReset,
        .translationSnap={.25f,0,.25f},.fineTranslationSnap={.05f,0,.05f},
        .sourceTranslation={source.x,source.y,source.z},.sourceRotationDegrees={0,initial_.playerStart.yawDegrees,0},
        .translation={center.x,center.y,center.z},.rotationDegrees={0,draft_.playerStart.yawDegrees,0},
        .boundsMinimum={center.x-.45f,center.y-.9f,center.z-.45f},
        .boundsMaximum={center.x+.45f,center.y+.9f,center.z+.45f},
        .hasOverride=draft_.playerStart!=initial_.playerStart};
    projectHandle(result);
    return result;
}

void StationLayoutEditor::projectHandle(engine::editor::EditorProjectLayoutObject& o) const {
    auto project=[&](glm::vec3 at) {
        auto clip=vp_*glm::vec4(at,1);auto ndc=glm::vec3(clip)/clip.w;
        return glm::vec2((ndc.x*.5f+.5f)*width_,(.5f-ndc.y*.5f)*height_);
    };
    const glm::vec3 at{o.translation[0],o.translation[1],o.translation[2]};
    const auto screen=project(at);
    const auto clip=vp_*glm::vec4(at,1);
    o.viewportPosition={screen.x,screen.y};
    o.viewportVisible=width_>0&&height_>0&&clip.w>0&&std::abs(clip.z)<=clip.w&&std::isfinite(screen.x)&&std::isfinite(screen.y);
    for(int axis=0;axis<3;++axis) {
        auto next=at;next[axis]+=1;auto delta=project(next)-screen;float length=glm::length(delta);
        if(length>.001f) {o.viewportAxisDirections[axis*2]=delta.x/length;o.viewportAxisDirections[axis*2+1]=delta.y/length;o.viewportSourceUnitsPerPixel[axis]=1/length;}
    }
}
void StationLayoutEditor::drawGuides(IRenderBackend& renderer,const glm::mat4& vp,int width,int height,
                                     const field::OutskirtEncounterScene& scene) const {
    if(!overlay) return;
    std::vector<IRenderBackend::WorldMeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    auto line=[&](glm::vec2 a,glm::vec2 b,glm::vec3 color,float height=.28f) {
        if(glm::length(b-a)<.01f) return;
        auto d=glm::normalize(b-a);glm::vec2 n(-d.y*.08f,d.x*.08f);
        glm::vec2 points[]={a+n,b+n,b-n,a-n};
        for(auto face:{std::array{0,1,2},std::array{0,2,3},std::array{2,1,0},std::array{3,2,0}}) {
            for(int corner:face) {
                const auto p=points[corner];
                indices.push_back(static_cast<std::uint32_t>(vertices.size()));
                vertices.push_back({p.x,height,p.y,0,0,color.r,color.g,color.b,1});
            }
        }
    };
    if(landscapeBrushCenter_&&draft_.landscape) {
        constexpr int segments=48;
        for(int i=0;i<segments;++i) {
            const float a=glm::two_pi<float>()*i/segments,b=glm::two_pi<float>()*(i+1)/segments;
            const auto start=*landscapeBrushCenter_+landscapeBrushRadius_*glm::vec2(std::cos(a),std::sin(a));
            const auto end=*landscapeBrushCenter_+landscapeBrushRadius_*glm::vec2(std::cos(b),std::sin(b));
            if(const auto y=draft_.landscape->heightAt((start+end)*.5f))
                line(start,end,{.36f,1.f,.78f},*y+.04f);
        }
    }
    if(foliageBrushCenter_) {
        constexpr int segments=48;
        const auto color=foliageErasing_?glm::vec3(1,.46f,.24f):glm::vec3(.65f,1,.35f);
        for(int i=0;i<segments;++i) {
            const float a=glm::two_pi<float>()*i/segments,b=glm::two_pi<float>()*(i+1)/segments;
            const auto start=*foliageBrushCenter_+foliageRadius_*glm::vec2(std::cos(a),std::sin(a));
            const auto end=*foliageBrushCenter_+foliageRadius_*glm::vec2(std::cos(b),std::sin(b));
            const auto h=draft_.landscape?draft_.landscape->heightAt((start+end)*.5f):std::nullopt;
            line(start,end,color,h.value_or(0.f)+.06f);
        }
    }
    const auto startArrow=[&](glm::vec3 center,float yaw,glm::vec3 color) {
        const glm::vec2 p(center.x,center.z),forward(std::sin(yaw),std::cos(yaw));
        const glm::vec2 side(forward.y,-forward.x),tip=p+forward*1.6f;
        const float y=center.y;
        line(p-side*.32f,p+side*.32f,color,y);
        line(p,tip,color,y);
        line(tip,tip-forward*.48f+side*.32f,color,y);
        line(tip,tip-forward*.48f-side*.32f,color,y);
    };
    const auto vertical=[&](glm::vec2 p,float low,float high,glm::vec3 color) {
        const float w=.035f;
        for(const auto& diagonal:{glm::vec2(w,w),glm::vec2(w,-w)}) {
            const glm::vec2 a=p-diagonal,b=p+diagonal;
            const std::array<glm::vec3,4> quad{{{a.x,low,a.y},{b.x,low,b.y},{b.x,high,b.y},{a.x,high,a.y}}};
            for(const auto index:std::array{0,1,2,0,2,3,2,1,0,3,2,0}) {
                const auto xyz=quad[index];
                indices.push_back(static_cast<std::uint32_t>(vertices.size()));
                vertices.push_back({xyz.x,xyz.y,xyz.z,0,0,color.r,color.g,color.b,1});
            }
        }
    };
    const auto drawVolume=[&](glm::vec3 center,glm::vec3 half,glm::vec3 color) {
        const auto x=center.x,z=center.z;
        const glm::vec2 corners[]{{x-half.x,z-half.z},{x+half.x,z-half.z},
            {x+half.x,z+half.z},{x-half.x,z+half.z}};
        for(int i=0;i<4;++i) {
            line(corners[i],corners[(i+1)%4],color,center.y-half.y);
            line(corners[i],corners[(i+1)%4],color,center.y+half.y);
            vertical(corners[i],center.y-half.y,center.y+half.y,color);
        }
    };
    const auto drawSphere=[&](glm::vec3 center,float radius,glm::vec3 color) {
        constexpr int segments=32;
        for(int i=0;i<segments;++i) {
            const float a=glm::two_pi<float>()*i/segments,b=glm::two_pi<float>()*(i+1)/segments;
            const glm::vec2 p(center.x,center.z);
            line(p+radius*glm::vec2(std::cos(a),std::sin(a)),p+radius*glm::vec2(std::cos(b),std::sin(b)),color,center.y);
        }
    };
    if(scene.authoredOnly()) {
        for(int coordinate=-64;coordinate<=64;coordinate+=2) {
            const glm::vec3 color=coordinate==0?glm::vec3(.24f,.38f,.45f):glm::vec3(.15f,.19f,.23f);
            line({coordinate,-64},{coordinate,64},color,-.02f);
            line({-64,coordinate},{64,coordinate},color,-.02f);
        }
    }
    const bool layoutSpawns=available()&&!scene.story;
    if(!scene.authoredOnly()&&(!layoutSpawns||!field::stationMarker(draft_.actors,"player")))
        startArrow(layoutSpawns?draft_.playerSpawn():scene.playerSpawn,
            layoutSpawns?glm::radians(draft_.playerStart.yawDegrees):scene.playerYawRadians,{.32f,1,.61f});
    if(!scene.authoredOnly()&&(!layoutSpawns||!field::stationMarker(draft_.actors,"npc")))
        startArrow(layoutSpawns?draft_.willieSpawn():scene.willieSpawn,scene.willieYawRadians,{.82f,.55f,1});
    if(available()&&!scene.authoredOnly()) {
        for(std::size_t i=0;i<draft_.boundary.size();++i) line(draft_.boundary[i].position,
            draft_.boundary[(i+1)%draft_.boundary.size()].position,{1,.65f,.12f});
        line(draft_.fieldCenter-glm::vec2(1.5f,0),draft_.fieldCenter+glm::vec2(1.5f,0),{.1f,.85f,1});
        line(draft_.fieldCenter-glm::vec2(0,1.5f),draft_.fieldCenter+glm::vec2(0,1.5f),{.1f,.85f,1});
        const auto half=draft_.battleGuideHalfSize();
        const glm::vec2 corners[]={{-half.x,-half.y},{half.x,-half.y},{half.x,half.y},{-half.x,half.y}};
        for(int i=0;i<4;++i) line(draft_.arena+corners[i],draft_.arena+corners[(i+1)%4],{.9f,.3f,.8f});
        for(int i=0;i<64;i+=2) {
            float a=i*6.2831853f/64,b=(i+1)*6.2831853f/64;
            line(draft_.arena+18.f*glm::vec2(std::cos(a),std::sin(a)),draft_.arena+18.f*glm::vec2(std::cos(b),std::sin(b)),{.55f,.5f,.65f});
        }
        for(const auto& prop:std::span(draft_.props).last(dressingPreviewCount())) {
            const auto color=prop.propKind==field::StationPropKind::DesertScrub
                ? glm::vec3(.22f,1,.48f) : glm::vec3(1,.88f,.64f);
            const auto p=prop.position;
            line(p-glm::vec2(.55f,0),p+glm::vec2(.55f,0),color);
            line(p-glm::vec2(0,.55f),p+glm::vec2(0,.55f),color);
        }
    }
    if(available()) {
        for(const auto& actor:draft_.actors) {
            if(std::holds_alternative<field::StationWeather>(actor.settings)) continue;
            const glm::vec2 p(actor.position.x,actor.position.z);
            const auto y=actor.position.y;
            const auto* camera=std::get_if<field::StationCamera>(&actor.settings);
            const auto color=!actor.enabled?glm::vec3(.45f):camera?glm::vec3(.3f,.8f,1):glm::vec3(1,.83f,.31f);
            if(const auto* c=std::get_if<ActorComponents>(&actor.settings)) {
                if(c->marker) {
                    const auto markerColor=c->marker->role=="player"?glm::vec3(.32f,1,.61f):
                        c->marker->role=="npc"?glm::vec3(.82f,.55f,1):glm::vec3(1,.8f,.45f);
                    startArrow(actor.position,glm::radians(c->marker->yaw),actor.enabled?markerColor:color);
                }
                if(c->trigger&&!c->hinge) {
                    const auto tint=actor.enabled?glm::vec3(.28f,.9f,.8f):color;
                    if(c->trigger->radius) drawSphere(actor.position,*c->trigger->radius,tint);
                    else drawVolume(actor.position,c->trigger->half,tint);
                }
                if(c->environment) drawVolume(actor.position,c->environment->half,actor.enabled?glm::vec3(.9f,.45f,.8f):color);
                if(c->fog) drawVolume(actor.position,c->fog->half,actor.enabled?glm::vec3(.54f,.76f,1.f):color);
            }
            line(p-glm::vec2(.5f,0),p+glm::vec2(.5f,0),color,y);
            line(p-glm::vec2(0,.5f),p+glm::vec2(0,.5f),color,y);
            if(camera) {
                const auto forward=field::stationCameraView(actor,draft_.actors).forward;
                const glm::vec2 horizontal(forward.x,forward.z);
                const auto heading=glm::dot(horizontal,horizontal)>.0001f?glm::normalize(horizontal):glm::vec2(0,-1);
                const glm::vec2 edge(-heading.y,heading.x);
                line(p,p+heading*1.7f+edge*.7f,color,y);
                line(p,p+heading*1.7f-edge*.7f,color,y);
                if(camera->railSeconds&&!camera->railEnd.empty()) {
                    const auto end=field::stationCameraView(actor,draft_.actors,*camera->railSeconds).position;
                    line(p,{end.x,end.z},glm::vec3(.62f,.50f,1.f),y);
                }
            }
        }
    }
    IRenderBackend::WorldTextureData material;
    material.materialMode=255;
    material.alphaMode=2;
    material.depthTestEnabled=0;
    renderer.drawWorldIndexedMeshTextured(vertices.data(),vertices.size(),indices.data(),indices.size(),
        &material,glm::value_ptr(vp),width,height);
}
}
