#include "engine/render/gltf/GltfSurfacePaint.h"
#include "engine/render/gltf/PrimitiveSceneAssets.h"
#include <glm/gtc/matrix_transform.hpp>
#include "editor/StationCollisionPreview.h"
#include "editor/StationScenePick.h"
#include "editor/StationPlacement.h"
#include "editor/StationLayoutEditor.h"
#include "game/field/presentation/StationStaticMeshes.h"
#include "game/field/presentation/StationStock.h"
#include "engine/collision/CollisionWorld.h"
#include "engine/render/IWorldLocalShadow.h"
#include "engine/render/gltf/GltfSceneRenderer.h"
#include "engine/render/gltf/PrimitiveSceneAssets.h"
#include "engine/render/gltf/LandscapeSceneAsset.h"
#include "engine/render/WorldLayeredSampling.h"
#include "game/field/OutskirtInterior.h"
#include "game/field/ExplorationScene.h"
#include "game/environment/OutskirtLighting.h"
#include "game/environment/WorldEnvironment.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <sstream>
#include <fstream>
#include <iostream>
#include <map>

#include "game/field/StationActorRuntime.h"
#define CHECK(x) do { if(!(x)) throw std::runtime_error(#x); } while(false)

void verifyDoorClearance(const std::filesystem::path& config) {
    using namespace cyberpunk::field;
    using namespace engine;
    std::ifstream file(config/"actor-prefabs/actor-outskirt-hinged-door.actor.json");
    const auto prefab=nlohmann::json::parse(file);
    const auto door=scene::decodeActorComponents(prefab.at("actors").at(0).at("components"));
    const auto* preset=stationActorPreset("actors/door");
    CHECK(preset&&door.mesh&&door.hinge&&door.trigger);
    const auto& defaults=std::get<scene::ActorComponents>(preset->settings);
    CHECK(defaults.trigger==door.trigger&&defaults.hinge==door.hinge);

    collision::CollisionWorld world;
    collision::ColliderId floor;
    std::string error;
    CHECK(world.addBox({.position={0,-.1f,0}},{4,.1f,10},floor,&error));
    const StationActor actors[]{
        {"actor/door","Door","","actors/door",{-door.mesh->half.x,0,0},true,door}
    };
    StationActorRuntime runtime;
    runtime.bind(actors,world);
    collision::CharacterSettings settings;
    settings.runSpeed=scene::CharacterActor{}.runSpeed;
    collision::CharacterId player;
    CHECK(world.createCharacter(settings,{0,.9f,4.5f},player,&error));
    collision::CharacterState state;
    for(float direction:{-1.f,1.f}) {
        float maxAngle=0;
        // Move before sampling the trigger, as in ExplorationSession.
        for(int tick=0;tick<130;++tick) {
            CHECK(world.stepCharacter(player,{{0,tick<110?direction:0.f},true},state,&error));
            collision::CharacterTriggerSample sample;
            CHECK(world.sampleCharacterTriggers(player,sample,{},&error));
            CHECK(!runtime.step(world,sample,state.center,false,settings.fixedDeltaSeconds));
            CHECK(std::abs(state.center.x)<.01f);
            maxAngle=std::max(maxAngle,runtime.hingeAngle("actor/door"));
        }
        CHECK(maxAngle>89.f);
        CHECK(state.center.z*direction>4.f);
        CHECK(runtime.hingeAngle("actor/door")==0.f);
    }
}

void verifyActorRuntime() {
    using namespace cyberpunk::field;
    using namespace engine;
    collision::CollisionWorld world;
    collision::CharacterId player;
    std::string error;
    CHECK(world.createCharacter({}, {0,1,0},player,&error));
    scene::ActorComponents door;
    door.mesh=scene::StaticMesh{"station/front-door",{.5f,1.f,.08f}};
    door.trigger=scene::TriggerVolume{{1.9f,1.1f,1.9f}};
    door.hinge.emplace();
    door.emitter=scene::Emitter{"sound/actor/hinge","",.4f,12.f,1.f,true,false,false,false};
    scene::ActorComponents second=door;
    second.hinge->swing=-65;
    scene::ActorComponents volume;
    volume.environment=scene::EnvironmentVolume{{2,2,2},-1.f,.4f,5.f};
    scene::ActorComponents sound;
    sound.emitter=scene::Emitter{"sound/weather/drip","steam"};
    scene::ActorComponents sensor;
    sensor.trigger=scene::TriggerVolume{{1,.6f,1},"camera","actor/camera"};
    scene::ActorComponents battle;
    battle.trigger=scene::TriggerVolume{{1,.8f,1},"battle","",true};
    scene::ActorComponents sphere;
    sphere.trigger=scene::TriggerVolume{.radius=1.5f};
    const StationActor actors[]{
        {"actor/look","Aim Target","Test","actors/camera-target",{4,2,5},true,scene::ActorComponents{.marker=scene::Marker{}}},
        {"actor/rail-end","Rail End","Test","actors/rail-end",{6,3,4},true,scene::ActorComponents{.marker=scene::Marker{}}},
        {"actor/sphere","Trigger Sphere","Test","actors/sphere-trigger",{12,1,0},true,sphere},
        {"actor/door-a","Door A","Test","actors/door",{-1.5f,0,0},true,door},
        {"actor/door-b","Door B","Test","actors/door",{1.5f,0,0},true,second},
        {"actor/volume","Local Volume","Test","actors/environment",{0,1,0},true,volume},
        {"actor/steam","Steam","Test","actors/steam",{0,0,1},true,sound},
        {"actor/camera","Camera","Test","station/rail-camera",{2,3,4},true,
            StationCamera{.fieldOfView=38,.lookAt="actor/look",.railEnd="actor/rail-end",.railSeconds=.5f}},
        {"actor/camera-trigger","Camera Zone","Test","actors/trigger",{0,1,0},true,sensor},
        {"actor/battle-trigger","Battle Zone","Test","actors/trigger",{6,1,0},true,battle},
    };
    StationActorRuntime runtime;
    runtime.bind(actors,world);
    runtime.reset(world);
    auto step=[&] {
        collision::CharacterTriggerSample sample;
        CHECK(world.sampleCharacterTriggers(player,sample,{},&error));
        return runtime.step(world,sample,{0,1,0},false,1.f/60);
    };
    for(int tick=0;tick<45;++tick) CHECK(!step());
    CHECK(runtime.hingeAngle("actor/door-a")>89);
    CHECK(runtime.hingeAngle("actor/door-b")<-64);
    CHECK(runtime.camera()&&runtime.camera()->id=="actor/camera");
    CHECK(glm::length(runtime.camera()->position-glm::vec3(6,3,4))<.001f);
    CHECK(glm::dot(runtime.camera()->forward,glm::normalize(glm::vec3(-2,-1,1)))>.999f);
    CHECK(runtime.emitting("actor/steam"));
    const auto* local=stationEnvironmentAt(actors,{0,1,0});
    CHECK(local&&local->exposure==-1&&local->ambientGain==.4f);
    CHECK(!stationEnvironmentAt(actors,{10,1,10}));
    CHECK(world.teleportCharacter(player,{6,1,0},&error));
    CHECK(step());
    CHECK(!step()&&!runtime.camera());
    CHECK(world.teleportCharacter(player,{10,1,10},&error));
    for(int tick=0;tick<45;++tick) CHECK(!step());
    CHECK(std::abs(runtime.hingeAngle("actor/door-a"))<.01f);
    CHECK(std::abs(runtime.hingeAngle("actor/door-b"))<.01f);
    const auto state=runtime.state();
    CHECK(state["placed"]["actor/door-a"]["enter"]==1);
    CHECK(state["placed"]["actor/door-a"]["exit"]==1);
    CHECK(world.teleportCharacter(player,{6,1,0},&error));
    CHECK(!step());
    CHECK(world.teleportCharacter(player,{13.4f,1,1.4f},&error));
    CHECK(!step()&&runtime.state()["placed"]["actor/sphere"]["enter"]==0);
    CHECK(world.teleportCharacter(player,{12,1,0},&error));
    CHECK(!step()&&runtime.state()["placed"]["actor/sphere"]["enter"]==1);

    std::vector<StationActor> edited(std::begin(actors),std::end(actors));
    std::get<scene::ActorComponents>(edited[3].settings).hinge->automatic=false;
    std::get<scene::ActorComponents>(edited[4].settings).hinge->swing=-40;
    runtime.refreshHinges(edited);
    runtime.reset(world);
    CHECK(world.teleportCharacter(player,{0,1,0},&error));
    for(int tick=0;tick<45;++tick) CHECK(!step());
    CHECK(runtime.hingeAngle("actor/door-a")==0&&runtime.hingeAngle("actor/door-b")==-40);
    runtime.refreshHinges(actors);
    runtime.reset(world);
    for(int tick=0;tick<45;++tick) CHECK(!step());
    CHECK(runtime.hingeAngle("actor/door-a")>89&&runtime.hingeAngle("actor/door-b")<-64);
}

template<class F> void rejects(F f) { bool rejected=false;try {f();} catch(const std::exception&) {rejected=true;} CHECK(rejected); }

void verifyRepeatedMeshes(const std::filesystem::path& path) {
    using namespace cyberpunk::field;
    using namespace engine::scene;
    StationLayout layout;
    layout.authoredOnly=true;
    ActorComponents parts;
    parts.mesh=StaticMesh{.asset="primitive/cube",.half={.3f,.5f,.2f},.solid=false};
    for(std::size_t i=0;i<=StationLayout::maxActors;++i) {
        layout.actors.push_back({"actor/item-"+std::to_string(i),"Item","Rack/Stock","primitive/cube",
            {float(i%16),0,float(i/16)},true,parts});
    }
    rejects([&]{layout.validate();});
    layout.actors.pop_back();
    layout.validate();
    layout.actors.resize(StationLayout::maxActorSlots+1);
    auto invalid=layout;
    for(auto& actor:invalid.actors) std::get<ActorComponents>(actor.settings).mesh->solid=true;
    rejects([&]{invalid.validate();});
    invalid=layout;
    for(auto& actor:invalid.actors) std::get<ActorComponents>(actor.settings).trigger.emplace();
    rejects([&]{invalid.validate();});
    invalid=layout;
    for(auto& actor:invalid.actors) std::get<ActorComponents>(actor.settings).mesh->asset=actor.id;
    rejects([&]{invalid.validate();});
    invalid.actors.pop_back();
    invalid.validate();
    layout.actors.resize(97);

    { std::ofstream file(path);file<<layout.json().dump(2); }
    cyberpunk::editor::StationLayoutEditor editor;
    editor.bind(path.string());
    CHECK(editor.count()==97);
    std::vector<engine::editor::EditorProjectLayoutEdit> edits;
    for(const auto& actor:layout.actors) {
        const auto p=actor.position;
        edits.push_back({.stableId=actor.id.c_str(),.translation={p.x+.25f,p.y,p.z},
            .rotationDegrees={0,0,90},.scale={.3f,.5f,.2f}});
    }
    std::string error;
    edits.back().rotationDegrees[0]=361;
    CHECK(!editor.stageBatch(edits,&error)&&!editor.hasDraft());
    edits.back().rotationDegrees[0]=15;
    CHECK(editor.stageBatch(edits,&error));
    const auto first=editor.object(0);
    CHECK(std::abs(first.boundsMinimum[0]+.75f)<.0001f&&std::abs(first.boundsMaximum[0]-.25f)<.0001f);
    CHECK(std::abs(first.boundsMinimum[1]+.3f)<.0001f&&std::abs(first.boundsMaximum[1]-.3f)<.0001f);
    CHECK(editor.commit(&error));
    const auto saved=StationLayout::load(path);
    CHECK(saved.actors.size()==97&&std::get<ActorComponents>(saved.actors.back().settings).mesh->pitch==15);
    CHECK(editor.stageHistory(false,&error)&&editor.commit(&error));
    CHECK(StationLayout::load(path).actors==layout.actors);
    CHECK(editor.stageHistory(true,&error)&&editor.commit(&error));
    CHECK(StationLayout::load(path)==saved);
    editor.bind(path.string());
    CHECK(editor.object(96).rotationDegrees==edits.back().rotationDegrees);
    const char* ids[]{"actor/item-0","actor/item-96"};
    CHECK(editor.repeatLimit(ids,2)==(StationLayout::maxActors-97)/2);
    const char* repeated[]{ids[0],ids[0]};
    CHECK(!editor.repeatLimit(repeated,2)&&!editor.repeatLimit(nullptr,1));
    engine::editor::EditorSceneRepeat row{ids,2,3,{0,0,.125f}};
    std::vector<std::string> copies;
    CHECK(editor.stageRepeat(row,&copies,&error)&&copies.size()==6);
    CHECK(editor.count()==103&&StationLayout::load(path)==saved);
    for(std::size_t i=0;i<copies.size();++i) {
        const auto* copy=editor.actor(copies[i]);
        const auto* source=editor.actor(ids[i%2]);
        CHECK(copy&&source&&copy->folder==source->folder&&copy->settings==source->settings);
        CHECK(copy->position==source->position+glm::vec3(0,0,.125f*(1+i/2)));
    }
    editor.cancel();
    CHECK(editor.draft()==saved);
    row.copies=editor.repeatLimit(ids,2)+1;
    CHECK(!editor.stageRepeat(row,&copies,&error)&&copies.empty()&&editor.draft()==saved);
    row.copies=2;
    row.offset={};
    CHECK(!editor.stageRepeat(row,&copies,&error)&&editor.draft()==saved);
    row.offset={80,0,0};
    CHECK(!editor.stageRepeat(row,&copies,&error)&&editor.draft()==saved);
    row.offset={-.125f,0,0};
    CHECK(editor.stageRepeat(row,&copies,&error)&&editor.commit(&error));
    CHECK(StationLayout::load(path).actors.size()==101);
    CHECK(editor.stageHistory(false,&error)&&editor.commit(&error)&&StationLayout::load(path)==saved);
    CHECK(editor.stageHistory(true,&error)&&editor.commit(&error)&&StationLayout::load(path).actors.size()==101);
}

void verifyResidentTiming(const std::filesystem::path& path,const cyberpunk::field::StationLayout& layout,
                          const std::filesystem::path& project) {
    using namespace cyberpunk::field;
    constexpr auto id="actor/stand-bartender";
    constexpr auto key="idle-offset";
    { std::ofstream file(path);file<<layout.json().dump(); }
    cyberpunk::editor::StationLayoutEditor editor;
    editor.bind(path.string());
    std::string error;
    CHECK(!editor.stageActorField("actor/stand-front-door",{.id=key,.floatValue=.5f},&error));
    CHECK(!editor.stageActorField(id,{.id=key,.floatValue=-1},&error));
    CHECK(!editor.stageActorField(id,{.id=key,.floatValue=61},&error));
    CHECK(editor.stageActorField(id,{.id=key,.floatValue=.375f},&error));
    CHECK(editor.canReuseActorState(layout.actors));
    CHECK(editor.commit(&error));
    const auto saved=StationLayout::load(path);
    auto expected=layout;
    auto it=std::ranges::find(expected.actors,id,&StationActor::id);
    CHECK(it!=expected.actors.end());
    it->idleOffsetSeconds=.375f;
    CHECK(saved==expected);
    const auto room=loadStandResidents(layout.actors,project);
    CHECK(room&&room->residents.size()==4);
    auto reordered=saved.actors;
    std::ranges::reverse(reordered);
    for(const auto& actor:room->residents) {
        const auto* placement=actor.stationPlacement(saved.actors);
        const auto* moved=actor.stationPlacement(reordered);
        CHECK(placement&&moved&&*placement==*moved);
        CHECK(placement->id==actor.id&&placement->idleOffsetSeconds==(actor.id==id?.375f:0.f));
        CHECK(!actor.stationPlacement({}));
    }
    CHECK(editor.stageActorField(id,{.id="facing",.floatValue=90},&error));
    CHECK(!editor.canReuseActorState(saved.actors));
    editor.cancel();
    CHECK(editor.stageHistory(false,&error)&&editor.commit(&error)&&StationLayout::load(path)==layout);
    CHECK(editor.stageHistory(true,&error)&&editor.commit(&error)&&StationLayout::load(path)==saved);
    CHECK(editor.stageActorField(id,{.id=key,.floatValue=0},&error)&&editor.commit(&error));
    CHECK(StationLayout::load(path)==layout);
    for(const auto& value:{nlohmann::json(true),nlohmann::json(-1),nlohmann::json(60.5)}) {
        auto doc=layout.json();
        doc["scene_actors"][it-expected.actors.begin()]["idle_offset_seconds"]=value;
        bool rejected=false;
        try { (void)StationLayout::parse(doc); } catch(const std::exception&) { rejected=true; }
        CHECK(rejected);
    }
}

void verifySharedProperties(const std::filesystem::path& path,const cyberpunk::field::StationLayout& layout) {
    using engine::editor::SharedPropertyChange;
    using cyberpunk::field::StationLayout;
    using engine::scene::ActorComponents;
    { std::ofstream file(path);file<<layout.json().dump(); }
    cyberpunk::editor::StationLayoutEditor editor;
    editor.bind(path.string());
    std::string error;
    std::vector<std::string> linked;
    const char* front="actor/stand-front-door";
    const char* rear="actor/stand-rear-door";
    const std::vector<SharedPropertyChange> doors{{front,-90.f,-88.f},{rear,90.f,92.f}};
    const auto reject=[&](const auto& edits) {
        CHECK(!editor.stageSharedProperties("mesh-yaw",edits,linked,&error)&&!error.empty());
        CHECK(linked.empty()&&!editor.hasDraft()&&editor.draft()==layout);
    };
    auto bad=doors;bad.back().before=91.f;reject(bad);
    bad=doors;bad.back().after=361.f;reject(bad);
    bad=doors;bad.back().after=std::numeric_limits<float>::quiet_NaN();reject(bad);
    bad=doors;bad.back().after=false;reject(bad);
    bad=doors;bad.back().actor=front;reject(bad);
    bad=doors;bad.back().actor="actor/missing";reject(bad);
    bad=doors;bad.pop_back();reject(bad);
    CHECK(editor.stageSharedProperties("mesh-yaw",doors,linked,&error)&&linked.empty());
    CHECK(!editor.canReuseActorState(layout.actors)&&!editor.canReuseStaticMeshes(layout.actors));
    const auto yaw=[&](const char* id){return std::get<ActorComponents>(editor.actor(id)->settings).mesh->yaw;};
    CHECK(yaw(front)==-88.f&&yaw(rear)==92.f&&StationLayout::load(path)==layout);
    CHECK(!editor.stageSharedProperties("mesh-yaw",doors,linked,&error)&&yaw(front)==-88.f);
    editor.cancel();
    CHECK(!editor.canUndo()&&editor.draft()==layout);
    const std::vector<SharedPropertyChange> autoOpen{{front,true,false},{rear,true,false}};
    CHECK(editor.stageSharedProperties("automatic",autoOpen,linked,&error)&&linked.empty());
    CHECK(editor.canReuseActorState(layout.actors));
    CHECK(editor.commit(&error)&&editor.canUndo());
    for(auto id:{front,rear}) CHECK(!std::get<ActorComponents>(editor.actor(id)->settings).hinge->automatic);
    const auto saved=editor.draft();
    CHECK(StationLayout::load(path)==saved&&!editor.stageSharedProperties("automatic",autoOpen,linked,&error));
    CHECK(editor.stageHistory(false,&error)&&editor.commit(&error)&&StationLayout::load(path)==layout&&!editor.canUndo());
    CHECK(editor.stageHistory(true,&error)&&editor.commit(&error)&&StationLayout::load(path)==saved);
    const std::vector<SharedPropertyChange> fridges{
        {"actor/stand-display-freezer-1",90.f,91.f},{"actor/stand-display-freezer-2",90.f,89.f}};
    CHECK(editor.stageSharedProperties("mesh-yaw",fridges,linked,&error)&&linked.size()==264);
    CHECK(editor.canReuseStaticMeshes(saved.actors)&&!editor.canReuseActorState(saved.actors));
    for(std::size_t i=0;i<saved.actors.size();++i) {
        const auto& before=saved.actors[i];
        const bool explicitEdit=std::ranges::find(fridges,before.id,&SharedPropertyChange::actor)!=fridges.end();
        const bool followed=std::ranges::find(linked,before.id)!=linked.end();
        CHECK(!(explicitEdit&&followed));
        CHECK((before!=editor.draft().actors[i])==(explicitEdit||followed));
    }
    CHECK(StationLayout::load(path)==saved&&editor.commit(&error)&&StationLayout::load(path)==editor.draft());
    CHECK(editor.stageHistory(false,&error)&&editor.commit(&error)&&StationLayout::load(path)==saved);
    std::filesystem::remove(path);
}

void verifyFixtureLights(const std::filesystem::path& path,const cyberpunk::field::StationLayout& layout) {
    using engine::editor::SceneFixtureLightEdit;
    using cyberpunk::field::StationLayout;
    { std::ofstream file(path);file<<layout.json().dump(); }
    cyberpunk::editor::StationLayoutEditor editor;
    editor.bind(path.string());
    const auto catalog=editor.fixtureLights();
    CHECK(catalog.size()==46);
    std::string error;
    std::vector<SceneFixtureLightEdit> changes;
    for(const auto& light:catalog) {
        CHECK(!light.owners.empty()&&light.enabled);
        const bool cabinet=light.owners.back().id=="actor/stand-display-freezer-1";
        if(!cabinet&&light.id!="actor/stand-bar-pendant-light-1") continue;
        CHECK(cabinet ? light.owners.size()==2&&light.type=="Rect" : light.type=="Spot");
        auto value=light.values;
        value.intensity*=.5f;
        value.range*=1.25f;
        changes.push_back({light,value});
    }
    CHECK(changes.size()==9);
    const auto reject=[&](auto invalid) {
        CHECK(!editor.stageFixtureLights(invalid,&error)&&!error.empty()&&!editor.hasDraft());
        CHECK(StationLayout::load(path)==layout);
    };
    auto bad=changes;bad.back().after.range=100;reject(bad);
    bad=changes;bad.back().after.color[1]=-1;reject(bad);
    bad=changes;bad.back().after.intensity=std::numeric_limits<float>::quiet_NaN();reject(bad);
    bad=changes;bad.back().before.owners.pop_back();reject(bad);
    bad=changes;bad.back().before.values.intensity+=.25f;reject(bad);
    bad=changes;bad.push_back(changes.front());reject(bad);
    CHECK(editor.stageFixtureLights(changes,&error)&&editor.hasDraft());
    CHECK(StationLayout::load(path)==layout);
    CHECK(editor.canReuseActorState(layout.actors));
    std::size_t adjusted=0;
    for(std::size_t i=0;i<layout.actors.size();++i) {
        const auto& before=layout.actors[i];
        const auto& after=editor.draft().actors[i];
        if(before==after) continue;
        const auto emitted=cyberpunk::environment::standLampEmission(before);
        CHECK(emitted&&cyberpunk::environment::standLampEmission(after)==*emitted*.5f);
        CHECK(before.attachedTo==after.attachedTo&&before.position==after.position);
        ++adjusted;
    }
    CHECK(adjusted==9);
    editor.cancel();
    CHECK(editor.draft()==layout&&!editor.canUndo());
    changes.front().after.color={.1f,.2f,.3f};
    CHECK(editor.stageFixtureLights(changes,&error)&&editor.commit(&error));
    const auto saved=editor.draft();
    CHECK(saved!=layout&&StationLayout::load(path)==saved);
    CHECK(!editor.stageFixtureLights(changes,&error)&&editor.draft()==saved);
    CHECK(editor.stageHistory(false,&error)&&editor.commit(&error)&&StationLayout::load(path)==layout);
    CHECK(!editor.canUndo()&&editor.stageHistory(true,&error)&&editor.commit(&error)&&StationLayout::load(path)==saved);
    std::filesystem::remove(path);
}

void verifyAttachments(const std::filesystem::path& path,cyberpunk::field::StationLayout layout) {
    using namespace cyberpunk::field;
    using engine::editor::EditorProjectLayoutEdit;
    using engine::scene::ActorComponents;
    { std::ofstream file(path);file<<layout.json().dump(); }
    cyberpunk::editor::StationLayoutEditor editor;
    editor.bind(path.string());
    const char* bar="actor/stand-service-bar";
    const char* strip="actor/stand-backbar-lower-beer-strip";
    const char* lamp="actor/stand-backbar-lower-beer-uplight";
    auto move=[&](const char* id) {
        const auto& actor=*editor.actor(id);
        const auto& mesh=*std::get<ActorComponents>(actor.settings).mesh;
        return EditorProjectLayoutEdit{.stableId=id,.translation={actor.position.x+.25f,actor.position.y,actor.position.z},
            .rotationDegrees={mesh.pitch,mesh.yaw,mesh.roll},.scale={1,1,1}};
    };
    std::string error;
    {
        using engine::editor::SceneAttachmentSelection;
        const char* island="actor/stand-market-island";
        const char* linked[]{strip,lamp};
        const char* duplicate[]{strip,strip};
        const char* missing[]{strip,"actor/absent"};
        const char* other[]{"actor/stand-market-super-potion-1","actor/stand-market-super-potion-2"};
        SceneAttachmentSelection state;
        CHECK(!editor.inspectAttachments({},nullptr,&error));
        CHECK(!editor.inspectAttachments(duplicate,&state,&error));
        CHECK(!editor.inspectAttachments(missing,&state,&error));
        CHECK(editor.inspectAttachments(linked,nullptr,&error)&&editor.inspectAttachments(linked,&state,&error));
        CHECK(state.roots.size()==1&&state.roots[0].id==strip&&state.roots[0].parent==bar);
        CHECK(state.descendants.size()==1&&state.descendants[0].id==lamp);
        for(const auto* invalid:{strip,lamp,bar,"actor/stand-bar-pendant-light-1","actor/absent"})
            CHECK(!editor.stageAttachments(linked,state,invalid,&error)&&!editor.hasDraft());
        CHECK(!editor.stageAttachments(other,state,island,&error)&&!editor.hasDraft());
        auto stale=state;
        stale.descendants.clear();
        CHECK(!editor.stageAttachments(linked,stale,island,&error)&&!editor.hasDraft());
        CHECK(editor.stageAttachments(linked,state,island,&error)&&editor.canReuseActorState(layout.actors));
        auto expected=layout;
        for(auto& item:expected.actors) if(item.id==strip) item.attachedTo=island;
        CHECK(editor.draft()==expected&&editor.commit(&error)&&StationLayout::load(path)==expected);
        CHECK(!editor.stageAttachments(linked,state,"",&error)&&!editor.hasDraft());
        CHECK(editor.inspectAttachments(linked,&state,&error));
        CHECK(editor.stageAttachments(linked,state,"",&error)&&editor.commit(&error));
        CHECK(editor.actor(strip)->attachedTo.empty()&&editor.actor(lamp)->attachedTo==strip);
        CHECK(editor.stageHistory(false,&error)&&editor.commit(&error)&&editor.draft()==expected);
        CHECK(editor.stageHistory(false,&error)&&editor.commit(&error)&&editor.draft()==layout);
        CHECK(editor.inspectAttachments(other,&state,&error)&&state.roots.size()==2);
        CHECK(editor.stageAttachments(other,state,bar,&error)&&editor.commit(&error));
        CHECK(editor.actor(other[0])->attachedTo==bar&&editor.actor(other[1])->attachedTo==bar);
        CHECK(editor.stageHistory(false,&error)&&editor.commit(&error)&&editor.draft()==layout);
    }
    for(const char* id : {lamp,"actor/stand-bar-pendant-light-1"}) {
        CHECK(editor.stageActorField(id,{.id="intensity",.floatValue=24},&error));
        CHECK(editor.canReuseActorState(layout.actors));
        CHECK(!editor.canReuseStaticMeshes(layout.actors));
        editor.cancel();
    }
    CHECK(editor.stageActorField(bar,{.id="tint-green",.floatValue=.43f},&error));
    CHECK(editor.canReuseActorState(layout.actors));
    CHECK(editor.canReuseStaticMeshes(layout.actors));
    editor.cancel();
    CHECK(editor.stageActorField(bar,{.id="collision",.booleanValue=false},&error));
    CHECK(!editor.canReuseActorState(layout.actors));
    editor.cancel();
    CHECK(editor.stageActorField(bar,{.id="mesh-scale",.floatValue=.97f},&error));
    CHECK(!editor.canReuseActorState(layout.actors));
    editor.cancel();
    const auto origin=editor.actor(bar)->position;
    const auto at=editor.actor(lamp)->position;
    const auto shifted=at+glm::vec3(.25f,0,0);
    auto first=move(bar);
    CHECK(editor.preview(first,&error)&&editor.preview(first,&error));
    CHECK(!editor.canReuseActorState(layout.actors));
    CHECK(glm::distance(editor.actor(lamp)->position,shifted)<.0001f);
    editor.cancel();
    CHECK(editor.actor(lamp)->position==at);
    auto second=move(strip);
    EditorProjectLayoutEdit edits[]{first,second};
    CHECK(editor.stageBatch(edits,&error));
    CHECK(glm::distance(editor.actor(lamp)->position,shifted)<.0001f);
    editor.cancel();
    first.rotationDegrees[1]+=90;
    CHECK(editor.preview(first,&error));
    const auto d=at-origin;
    CHECK(glm::distance(editor.actor(lamp)->position,origin+glm::vec3(d.z+.25f,d.y,-d.x))<.0001f);
    editor.cancel();
    first=move(bar);
    CHECK(editor.preview(first,&error)&&editor.commit(&error));
    editor.bind(path.string());
    CHECK(glm::distance(editor.actor(lamp)->position,shifted)<.0001f);
    CHECK(editor.stageRemove(strip,&error)&&editor.commit(&error));
    CHECK(editor.actor(lamp)->attachedTo.empty()&&glm::distance(editor.actor(lamp)->position,shifted)<.0001f);
    CHECK(editor.stageHistory(false,&error)&&editor.commit(&error));
    CHECK(editor.actor(lamp)->attachedTo==strip);
    auto parent=std::ranges::find(layout.actors,bar,&StationActor::id);
    for(const auto* invalid:{strip,"actor/missing-parent"}) {
        parent->attachedTo=invalid;
        bool rejected=false;
        try {layout.validate();} catch(const std::runtime_error&) {rejected=true;}
        CHECK(rejected);
    }
}

void verifyCompactEdit(const std::filesystem::path& source) {
    using namespace cyberpunk::field;
    const auto path=std::filesystem::temp_directory_path()/"cyberpunk-stand-compact-edit.json";
    const auto bytes=[&] {
        std::ifstream stream(path,std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream),{});
    };
    std::filesystem::copy_file(source,path,std::filesystem::copy_options::overwrite_existing);
    const auto original=bytes();
    cyberpunk::editor::StationLayoutEditor editor;
    editor.bind(path.string());
    // A single intensity edit must leave the other authored fields on
    // that very row intact, including color precision and field order.
    const char* light="actor/stand-display-freezer-1-door-a-cabinet-light";
    std::string lightError;
    CHECK(editor.stageActorField(light,{.id="intensity",.floatValue=8.22f},&lightError)&&editor.commit(&lightError));
    const auto dimmed=bytes();
    CHECK(StationLayout::load(path)==editor.draft());
    if(const auto at=original.find(R"({"id":"actor/stand-display-freezer-1-door-a-cabinet-light")");at!=std::string::npos) {
        auto expected=original;
        const auto value=expected.find(R"("intensity":)",at);
        CHECK(value<expected.find('\n',at));
        const auto from=value+std::string_view(R"("intensity":)").size();
        expected.replace(from,expected.find_first_of(",}",from)-from,"8.22");
        CHECK(dimmed==expected);
    }
    CHECK(editor.stageHistory(false,&lightError)&&editor.commit(&lightError)&&bytes()==original);
    CHECK(editor.stageHistory(true,&lightError)&&editor.commit(&lightError)&&bytes()==dimmed);
    CHECK(editor.stageHistory(false,&lightError)&&editor.commit(&lightError)&&bytes()==original);
    const char* bottle="actor/stand-market-super-potion-1";
    CHECK(editor.stageActorField(bottle,{.id="mesh-roll",.floatValue=-3.125f},&lightError)&&editor.commit(&lightError));
    CHECK(StationLayout::load(path)==editor.draft());
    if(original.find(R"({"id":"actor/stand-market-super-potion-1")")!=std::string::npos) {
        auto data=nlohmann::json::parse(original);
        auto& actors=data["scene_actors"];
        auto it=std::find_if(actors.begin(),actors.end(),[&](const auto& a){return a.at("id")==bottle;});
        CHECK(it!=actors.end());
        (*it)["settings"]["properties"]["mesh-roll"]=-3.125;
        CHECK(nlohmann::json::parse(bytes())==data);
    }
    CHECK(editor.stageHistory(false,&lightError)&&editor.commit(&lightError)&&bytes()==original);
    const char* first[]{"actor/stand-market-super-potion-1"};
    const StationMaterialOverride material{editor.actor("actor/stand-market-potion-1")->preset,0,false};
    std::string error;
    CHECK(editor.stageMeshMaterial(first,1,material,&error)&&editor.commit(&error));
    const auto edited=bytes();
    CHECK(StationLayout::load(path)==editor.draft());
    if(original.find("\n  \"scene_actors\": [")!=std::string::npos&&original.find("    {\"id\":\"actor/")!=std::string::npos) {
        std::istringstream a(original),b(edited);
        std::string left,right;
        std::size_t changes=0;
        while(std::getline(a,left)) {
            CHECK(std::getline(b,right));
            if(left==right) continue;
            CHECK(left.find(first[0])!=std::string::npos&&right.find("material_overrides")!=std::string::npos);
            ++changes;
        }
        CHECK(changes==1&&!std::getline(b,right));
    }
    CHECK(editor.stageHistory(false,&error)&&editor.commit(&error)&&bytes()==original);
    CHECK(editor.stageHistory(true,&error)&&editor.commit(&error)&&bytes()==edited);
    std::filesystem::remove(path);
}

void verifyMeshTints(const std::filesystem::path& path,const cyberpunk::field::StationLayout& layout) {
    using namespace engine::editor;
    using cyberpunk::field::StationLayout;
    using Op=MeshTintOperation;
    { std::ofstream file(path);file<<layout.json().dump(); }
    cyberpunk::editor::StationLayoutEditor editor;
    editor.bind(path.string());
    const char* pair[]{"actor/stand-market-super-potion-1","actor/stand-market-super-potion-2"};
    const char* first[]{pair[0]};
    const char* third[]{"actor/stand-market-super-potion-3"};
    const char* mixed[]{pair[0],"actor/stand-backbar-lower-beer-uplight"};
    const char* duplicate[]{pair[0],pair[0]};
    MeshTintSelection selection;
    CHECK(editor.inspectMeshTint(pair,selection)&&selection.sameMeshIds.size()==18);
    CHECK(!editor.inspectMeshTint(mixed,selection)&&!editor.inspectMeshTint(duplicate,selection));
    std::string error;
    const MeshTintColor teal{.1f,.65f,.5f}, pink{.85f,.3f,.72f};
    const MeshTintEdit create{Op::Create,teal,"Market teal"};
    CHECK(!editor.stageMeshTint(mixed,create,&error)&&!editor.hasDraft());
    CHECK(!editor.stageMeshTint(first,{Op::Create,teal," "},&error)&&!editor.hasDraft());
    CHECK(!editor.stageMeshTint(first,{Op::SetLocal,{1.2f,0,0}},&error)&&!editor.hasDraft());
    CHECK(editor.stageMeshTint(pair,create,&error)&&editor.canReuseActorState(layout.actors));
    CHECK(editor.commit(&error));
    CHECK(editor.inspectMeshTint(pair,selection)&&selection.sharedName==create.name&&selection.color==teal);
    CHECK(selection.choices.size()==1&&selection.choices.front().users==2);
    CHECK(!editor.stageMeshTint(third,create,&error));
    CHECK(!editor.stageActorField(first[0],{.id="tint-red",.floatValue=.2f},&error));
    CHECK(!editor.stageMeshTint(third,{Op::EditShared,pink,create.name},&error));
    CHECK(editor.stageMeshTint(third,{Op::Assign,{},create.name},&error)&&editor.commit(&error));
    CHECK(editor.stageMeshTint(first,{Op::EditShared,pink,create.name},&error)&&editor.commit(&error));
    CHECK(editor.inspectMeshTint(third,selection)&&selection.color==pink&&selection.choices[0].users==3);
    CHECK(editor.stageHistory(false,&error)&&editor.commit(&error));
    CHECK(editor.inspectMeshTint(third,selection)&&selection.color==teal);
    CHECK(editor.stageHistory(true,&error)&&editor.commit(&error));
    CHECK(editor.stageMeshTint(first,{Op::SetLocal,teal},&error)&&editor.commit(&error));
    CHECK(editor.inspectMeshTint(pair,selection)&&selection.mixedSource&&selection.mixedColor);
    CHECK(editor.inspectMeshTint(third,selection)&&selection.color==pink&&selection.choices[0].users==2);
    auto inconsistent=editor.draft();
    for(auto& actor:inconsistent.actors) if(actor.id==third[0])
        std::get<engine::scene::ActorComponents>(actor.settings).mesh->tint.r=.01f;
    bool rejected=false;
    try { inconsistent.validate(); } catch(const std::runtime_error&) {rejected=true;}
    CHECK(rejected);
    CHECK(editor.stageMeshTint(pair,{Op::Unlink},&error)&&editor.commit(&error));
    const auto saved=editor.draft();
    editor.bind(path.string());
    CHECK(editor.draft()==saved);
    CHECK(editor.inspectMeshTint(pair,selection)&&!selection.mixedSource&&selection.mixedColor);
    CHECK(editor.inspectMeshTint(third,selection)&&selection.color==pink&&selection.choices[0].users==1);
    const char* different[]{first[0],"actor/stand-market-potion-1"};
    CHECK(!editor.inspectMeshTint(different,selection,0));
    CHECK(!editor.stageMeshTint(different,{Op::SetLocal,pink},&error,0)&&!editor.hasDraft());
    CHECK(!editor.stageMeshTint(first,{Op::SetLocal,{-1,0,1}},&error,0)&&!editor.hasDraft());
    CHECK(editor.stageMeshTint(pair,{Op::Assign,{},create.name},&error,0));
    CHECK(editor.canReuseActorState(saved.actors)&&editor.commit(&error));
    CHECK(editor.inspectMeshTint(pair,selection,0)&&selection.color==pink&&selection.choices[0].users==3);
    CHECK(editor.inspectMeshTint(first,selection,1)&&selection.color==MeshTintColor({1,1,1}));
    CHECK(editor.inspectMeshTint(first,selection)&&selection.color==teal&&selection.sharedName.empty());
    CHECK(editor.stageMeshTint(first,{Op::EditShared,teal,create.name},&error,0)&&editor.commit(&error));
    CHECK(editor.inspectMeshTint(third,selection)&&selection.color==teal);
    CHECK(editor.stageMeshTint(first,{Op::SetLocal,pink},&error,0)&&editor.commit(&error));
    CHECK(editor.inspectMeshTint(pair,selection,0)&&selection.mixedColor&&selection.mixedSource);
    using cyberpunk::field::StationMaterialOverride;
    const StationMaterialOverride material{editor.actor(different[1])->preset,1,false,"00000000deadbeef","1234567890abcdef"};
    CHECK(!editor.stageMeshMaterial(mixed,0,material,&error)&&!editor.hasDraft());
    CHECK(!editor.stageMeshMaterial(duplicate,0,material,&error)&&!editor.hasDraft());
    CHECK(!editor.stageMeshMaterial(different,0,material,&error)&&!editor.hasDraft());
    CHECK(!editor.stageMeshMaterial(first,0,StationMaterialOverride{"../danger.phlo"},&error)&&!editor.hasDraft());
    auto malformed=material;
    malformed.sourceGeometry.clear();
    CHECK(!editor.stageMeshMaterial(pair,0,malformed,&error)&&!editor.hasDraft());
    auto published=material;
    published.source="content/phlosion/Imported/objects/new-finish-1234567890abcdef/new-finish.phlo";
    const auto beforeImport=editor.draft();
    CHECK(editor.stageMeshMaterial(pair,0,published,&error));
    CHECK(!editor.canReuseActorState(beforeImport.actors)&&!editor.canReuseStaticMeshes(beforeImport.actors));
    cyberpunk::editor::StationLayoutEditor::MaterialSources delta;
    CHECK(editor.canReuseActorState(beforeImport.actors,&delta)&&delta.removed.empty()&&
          delta.added==std::vector<std::string>{published.source});
    CHECK(editor.canReuseStaticMeshes(beforeImport.actors,published.source)&&editor.commit(&error));
    const auto withImport=StationLayout::load(path);
    CHECK(withImport==editor.draft()&&withImport.actors.size()==beforeImport.actors.size());
    CHECK(editor.stageMeshMaterial(first,0,std::nullopt,&error)&&editor.canReuseActorState(withImport.actors));
    editor.cancel();
    CHECK(editor.stageHistory(false,&error)&&!editor.canReuseStaticMeshes(withImport.actors));
    CHECK(editor.canReuseActorState(withImport.actors,&delta)&&delta.added.empty()&&
          delta.removed==std::vector<std::string>{published.source}&&editor.commit(&error));
    CHECK(StationLayout::load(path)==beforeImport);
    CHECK(editor.stageMeshMaterial(pair,0,material,&error)&&editor.canReuseActorState(saved.actors)&&editor.commit(&error));
    CHECK(editor.actor(pair[1])->materialOverrides.at(0)==material&&editor.actor(third[0])->materialOverrides.empty());
    auto colorMap=material;
    colorMap.baseColorOnly=true;
    CHECK(editor.stageMeshMaterial(first,0,colorMap,&error)&&editor.commit(&error));
    CHECK(editor.actor(first[0])->materialOverrides.at(0)==colorMap);
    CHECK(editor.stageMeshMaterial(first,0,std::nullopt,&error)&&editor.commit(&error));
    CHECK(editor.actor(first[0])->materialOverrides.empty()&&editor.actor(pair[1])->materialOverrides.at(0)==material);
    CHECK(editor.stageHistory(false,&error)&&editor.commit(&error));
    CHECK(editor.actor(first[0])->materialOverrides.at(0)==colorMap);
    const auto customized=editor.draft();
    CHECK(StationLayout::load(path)==customized);
    CHECK(editor.stageActorLink(first[0],"mesh",editor.actor(different[1])->preset,&error));
    CHECK(editor.actor(first[0])->slotTints.empty()&&editor.actor(first[0])->materialOverrides.empty()&&editor.commit(&error));
    CHECK(editor.stageHistory(false,&error)&&editor.commit(&error)&&editor.draft()==customized);
    CHECK(editor.stageMeshTint(pair,{Op::Unlink},&error,0)&&editor.commit(&error));
    CHECK(editor.inspectMeshTint(pair,selection,0)&&selection.mixedColor&&!selection.mixedSource);
    CHECK(editor.stageMeshTint(pair,{Op::SetLocal,{1,1,1}},&error,0)&&editor.commit(&error));
    CHECK(editor.actor(first[0])->slotTints.empty()&&editor.actor(pair[1])->slotTints.empty());
    CHECK(editor.stageHistory(false,&error)&&editor.commit(&error));
    CHECK(editor.actor(first[0])->slotTints.at(0).color==glm::vec3(pink[0],pink[1],pink[2]));
    CHECK(editor.stageHistory(true,&error)&&editor.commit(&error));
    const auto reset=editor.draft();
    editor.bind(path.string());
    CHECK(editor.draft()==reset);
    CHECK(editor.stageMeshTint(third,{Op::Unlink},&error));
    { std::ofstream file(path,std::ios::app);file<<" "; }
    CHECK(!editor.commit(&error)&&!editor.hasDraft()&&editor.draft()==reset);
    CHECK(StationLayout::load(path)==reset);
    std::filesystem::remove(path);
}

void verifyMeshExtents() {
    using namespace cyberpunk::field::presentation;
    auto model=std::make_shared<engine::render::gltf::scene::GltfSceneAsset>();
    StationImport source{.asset=model,.minimum={-1,0,-1},.maximum={1,1,1}};
    model->materials.resize(2);
    source.slotGeometry={"0000000000000001","0000000000000002"};
    auto donor=source;
    cyberpunk::field::StationMaterialOverride binding{"finish",1,false,source.slotGeometry[0],donor.slotGeometry[1]};
    CHECK(stationMaterialActive("shelf",source,0,binding,&donor));
    std::swap(donor.slotGeometry[0],donor.slotGeometry[1]);
    CHECK(!stationMaterialActive("shelf",source,0,binding,&donor));
    CHECK(!stationMaterialActive("shelf",donor,0,binding,&source));
    CHECK(!stationMaterialActive("shelf",source,0,binding,nullptr));
    binding.baseColorOnly=true;
    CHECK(!stationMaterialActive("shelf",source,0,binding,&source));
    engine::scene::StaticMesh mesh{.half={5,6,7},.yaw=45,.scale=2};
    const glm::vec3 at{10,2,-3};
    CHECK(!stationMeshExtents(source,mesh,at));
    auto& part=model->primitives.emplace_back();
    part.vertices.resize(4);
    part.vertices[0].x=-1;
    part.vertices[1].x=1;
    part.vertices[2].y=1;
    part.vertices[2].z=1;
    part.vertices[3].y=9; // Unreferenced.
    part.indices={0,1,2};
    const auto size=stationMeshExtents(source,mesh,at);
    CHECK(size&&std::abs(size->first.x-(10.f-std::sqrt(2.f)))<.00001f);
    CHECK(std::abs(size->second.z-(-3.f+std::sqrt(2.f)))<.00001f);
    CHECK(size->first.y==2.f&&size->second.y==4.f);
    mesh.yaw=0;
    mesh.pitch=90;
    mesh.roll=90;
    const auto tilted=stationMeshExtents(source,mesh,at);
    CHECK(tilted&&std::abs(tilted->first.y)<.00001f&&std::abs(tilted->second.y-2.f)<.00001f);
    part.indices[2]=4;
    CHECK(!stationMeshExtents(source,mesh,at));
}

void verifySlotColors(const cyberpunk::field::StationLayout& layout) {
    using namespace cyberpunk::field;
    using namespace cyberpunk::field::presentation;
    auto asset=std::make_shared<engine::render::gltf::scene::GltfSceneAsset>();
    asset->materials.resize(2);
    asset->materials[0].baseColorFactor={.8f,.4f,.6f,.3f};
    asset->materials[1].baseColorFactor={.5f,.7f,.2f,.9f};
    StationActor actor;
    StationImport model{.asset=asset};
    CHECK(stationMaterialColors(model,actor).empty());
    actor.slotTints[0].color={.5f,1,0};
    actor.slotTints[3].color={0,0,0};
    auto colors=stationMaterialColors(model,actor);
    CHECK(colors.size()==2&&colors[0]==(std::array<float,4>{.4f,.4f,0,.3f}));
    CHECK(colors[1]==asset->materials[1].baseColorFactor&&asset->materials[0].baseColorFactor[0]==.8f);
    FreezerTints tints;
    collectFreezerTints(tints,0,model,glm::vec3(1),{});
    CHECK(tints.empty());
    collectFreezerTints(tints,1,model,glm::vec3(1),actor);
    CHECK(tints.size()==1&&tints.at({1,0})==glm::vec3(.5f,1,0));
    collectFreezerTints(tints,2,model,glm::vec3(.5f),actor);
    CHECK(tints.size()==3&&tints.at({2,0})==glm::vec3(.25f,.5f,0)&&tints.at({2,1})==glm::vec3(.5f));
    auto invalid=layout.json();
    auto& actors=invalid.at("scene_actors");
    auto& data=*std::ranges::find_if(actors,[](const auto& item){return item.at("id")=="actor/stand-market-potion-1";});
    const auto reject=[&](nlohmann::json entries,const char* key="material_tints") {
        data[key]=std::move(entries);
        bool failed=false;
        try { (void)StationLayout::parse(invalid); } catch(const std::exception&) {failed=true;}
        CHECK(failed);
    };
    constexpr auto overrides="material_overrides";
    nlohmann::json entry={{"slot",0},{"source",data.at("preset")},{"source_slot",1},{"part","material"}};
    reject({entry,entry},overrides);
    for(const char* key:{"slot","source_slot"}) for(auto n:{-1.,.5,4294967296.}) {
        auto bad=entry;
        bad[key]=n;
        reject({bad},overrides);
    }
    entry["part"]="emissive";
    reject({entry},overrides);
    data.erase(overrides);
    CHECK(stationMaterialEditable("test",model,0)&&!stationMaterialEditable("test",model,2));
    CHECK(!stationMaterialEditable("test/stand-window-glass.phlo",model,0));
    CHECK(stationMaterialKey(actor).empty());
    actor.materialOverrides[0]={data.at("preset").get<std::string>(),1,true};
    const auto firstKey=stationMaterialKey(actor);
    actor.materialOverrides.at(0).baseColorOnly=false;
    CHECK(!firstKey.empty()&&firstKey!=stationMaterialKey(actor));
    nlohmann::json value={{"slot",0},{"tint",{.1,.2,.3}}};
    reject({value,value});
    for(auto n:{-1.,.5,4294967296.}) {value["slot"]=n;reject({value});}
    value["slot"]=-1;
    reject({value});
    value["slot"]=0;
    value["tint"]={1.5,0,1};
    reject({value});
}

void verifyStockSelection() {
    using namespace cyberpunk::field::presentation;
    const StationImport item{.minimum={-.05f,-.05f,-.05f},.maximum={.05f,.05f,.05f}};
    const glm::mat4 identity(1);
    CHECK(std::abs(stockPixels(item,identity,1000,600)-50.f)<.001f);
    CHECK(useSmallStock(stockPixels(item,identity,1000,600),false));
    CHECK(!useSmallStock(stockPixels(item,identity,2000,1200),true));
    CHECK(!useSmallStock(58,false) && useSmallStock(58,true));
    CHECK(!useSmallStock(stockPixels(item,glm::perspective(1.f,1.f,.01f,10.f),1000,600),true));
    for(float side:{-1.f,1.f}) {
        const glm::vec3 eye{0,1,side*3};
        CHECK(behindMarketPanel(eye,item,glm::translate(identity,glm::vec3(0,1,-side*.3f))));
        CHECK(!behindMarketPanel(eye,item,glm::translate(identity,glm::vec3(0,1,side*.3f))));
        CHECK(!behindMarketPanel(eye,item,glm::translate(identity,glm::vec3(0,1.55f,-side*.3f))));
        CHECK(!behindMarketPanel(eye,item,glm::translate(identity,glm::vec3(1.57f,1,-side*.3f))));
        CHECK(!behindMarketPanel(eye,item,glm::translate(identity,glm::vec3(0,1,0))));
    }
}

void verifyMarketContact(const cyberpunk::field::StationActor& item,
        const cyberpunk::field::presentation::StationImport& model,
        const engine::render::gltf::scene::PaintMeshView& panel) {
    using namespace cyberpunk::editor;
    using namespace cyberpunk::field::presentation;
    const auto& mesh=*std::get<engine::scene::ActorComponents>(item.settings).mesh;
    std::array<glm::vec3,8> rim{};
    const auto bounds=stationMeshExtents(model,mesh,item.position,&rim);
    CHECK(bounds);
    const auto [low,high]=*bounds;
    const auto from=stationCastStart(mesh,item.position,low,high);
    const auto pick=[&](glm::vec3 p){return pickPaintSurface(panel,p,{p.x,-151.f,p.z});};
    const auto hit=pick(from);
    CHECK(hit&&hit->normal.y>=.98f);
    const auto normal=stationSupportNormal(&*hit,std::nullopt);
    const auto bottom=stationContactHeight(model,mesh,item.position,low.y,from,normal);
    CHECK(std::abs(bottom-hit->position.y)<=stationContactSlop);
    CHECK(stationSnapPosition(item.position,bottom,from,&*hit,false,std::nullopt)==item.position);
    const glm::vec3 lift{0,.05f,0};
    const auto raised=pick(from+lift);
    CHECK(raised);
    const auto snapped=stationSnapPosition(item.position+lift,bottom+lift.y,from+lift,&*raised,false,std::nullopt);
    CHECK(snapped&&glm::distance(item.position,*snapped)<=stationContactSlop);
    engine::editor::ScenePlacementCheck result;
    checkStationRim(rim,hit->position,bottom,panel,result,normal);
    CHECK(result.gap==0.f&&result.samples>=8&&result.supported==result.samples);
    CHECK(!stationClearanceBox(model,mesh,item.position).crosses(panel));
    CHECK(stationClearanceBox(model,mesh,item.position-glm::vec3(0,.015f,0)).crosses(panel));
}

void verifyStockLods(const cyberpunk::field::StationLayout& layout,const std::filesystem::path& root) {
    using namespace cyberpunk::field::presentation;
    std::map<std::string,std::size_t> counts;
    for(const auto& actor:layout.actors) {
        if(isStandStock(actor.preset)) ++counts[actor.preset];
    }
    CHECK(counts.size()==10);
    if(!std::filesystem::exists(root/"content/phlosion/Imported/publication-outskirt-interior-v1.json")) return;
    const auto island=std::ranges::find(layout.actors,"actor/stand-market-island",&cyberpunk::field::StationActor::id);
    StationImport panel;
    CHECK(island!=layout.actors.end() && loadStationImport(root,island->preset,panel,nullptr));
    CHECK(panel.asset->sourceIdentity==marketPanelRevision);
    const auto& mesh=*std::get<engine::scene::ActorComponents>(island->settings).mesh;
    const auto placement=glm::translate(glm::mat4(1),island->position)*
        glm::mat4_cast(engine::scene::staticMeshRotation(mesh))*glm::scale(glm::mat4(1),glm::vec3(mesh.scale))*
        glm::translate(glm::mat4(1),-stationImportOrigin(panel));
    const std::array<glm::mat4,1> unit{glm::mat4(1)};
    const engine::render::gltf::scene::PaintMeshView shelf{panel.asset.get(),unit,placement,{}};
    std::size_t placements=0,fullTriangles=0,reducedTriangles=0,drinkBytes=0;
    for(const auto& [path,count]:counts) {
        StationImport full,small;
        std::string error;
        if(!loadStationImport(root,path,full,&error) || !loadStockLod(full,small,&error)) throw std::runtime_error(error);
        CHECK(small.asset && full.asset->sourceIdentity!=small.asset->sourceIdentity);
        CHECK(full.asset->primitives.size()==small.asset->primitives.size());
        CHECK(small.asset->stats.indexCount*2<full.asset->stats.indexCount);
        for(const auto& part:small.asset->primitives) {
            CHECK(!part.indices.empty() && !part.vertices.empty());
            for(const auto& v:part.vertices)
                CHECK(std::abs(glm::length(glm::vec3(v.nx,v.ny,v.nz))-1.f)<.001f);
        }
        for(const auto& actor:layout.actors)
            if(actor.attachedTo==island->id && actor.preset==path) verifyMarketContact(actor,full,shelf);
        placements+=count;
        fullTriangles+=count*full.asset->stats.indexCount/3;
        reducedTriangles+=count*small.asset->stats.indexCount/3;
        if(isFreezerDrink(path))
            drinkBytes+=count*(full.asset->stats.retainedGeometryBytes+small.asset->stats.retainedGeometryBytes);
        StationImport missing;
        CHECK(loadStockLod(small,missing,&error) && !missing.asset);
    }
    CHECK(placements==426 && fullTriangles==715368 && reducedTriangles<300000);
    CHECK(drinkBytes<=freezerGeometryBudget);
}

void verifyCollisionPreview(const cyberpunk::field::StationLayout& layout,const std::filesystem::path& root,const char* input) {
    using namespace cyberpunk::field;
    using namespace cyberpunk::field::presentation;
    using Kind=engine::editor::CollisionEdgeKind;
    using engine::scene::ActorComponents;
    cyberpunk::editor::StationLayoutEditor editor;
    editor.bind(input);
    CHECK(editor.actor("actor/stand-finished-walls")&&editor.actor("actor/stand-finished-walls")->meshCollision);
    const auto halfSize=[](const auto& field){return std::string_view(field.id).starts_with("collision-half-");};
    CHECK(std::ranges::none_of(editor.actorFields("actor/stand-finished-walls"),halfSize));
    CHECK(std::ranges::count_if(editor.actorFields("actor/stand-market-island"),halfSize)==3);
    cyberpunk::editor::StationCollisionPreview overlay;
    auto actor=[&](const char* id) {
        auto found=std::ranges::find(layout.actors,id,&StationActor::id);
        CHECK(found!=layout.actors.end());
        return *found;
    };
    auto door=actor("actor/stand-front-door");
    auto& c=std::get<ActorComponents>(door.settings);
    CHECK(c.hinge&&c.mesh&&c.trigger);
    auto count=[](const auto& edges,Kind kind) {
        return std::ranges::count(edges,kind,&engine::editor::CollisionEdge::kind);
    };
    const auto a=overlay.inspect(door,0),b=overlay.inspect(door,c.hinge->swing);
    CHECK(count(a,Kind::Solid)==12&&count(a,Kind::Trigger)==12&&count(a,Kind::Travel)>12);
    CHECK(a.size()==b.size());
    for(int i=0;i<12;++i) {
        CHECK(a[i].kind==Kind::Trigger&&a[i].a==b[i].a&&a[i].b==b[i].b);
        CHECK(glm::distance(a[24+i].a,b[12+i].a)<.00001f);
        CHECK(glm::distance(a[24+i].b,b[12+i].b)<.00001f);
    }
    CHECK(std::abs(glm::distance(a.back().b,door.position)-2*c.mesh->half.x*c.mesh->scale)<.00001f);
    c.mesh->solid=false;
    CHECK(overlay.inspect(door,0).size()==12);
    door.enabled=false;
    CHECK(overlay.inspect(door,0).empty());
    auto island=actor("actor/stand-market-island");
    auto& mesh=*std::get<ActorComponents>(island.settings).mesh;
    mesh.pitch=22;mesh.roll=-11;mesh.scale=2;
    auto outline=overlay.inspect(island,0);
    CHECK(outline.size()==12);
    const auto first=island.position+engine::scene::staticMeshRotation(mesh)*glm::vec3(-mesh.half.x*2,0,-mesh.half.z*2);
    CHECK(glm::distance(outline[0].a,first)<.00001f);
    CHECK(std::abs(glm::distance(outline[0].a,outline[0].b)-mesh.half.x*4)<.00001f);
    mesh.asset="primitive/ramp";
    const auto ramp=overlay.inspect(island,0);
    CHECK(ramp.size()==9);
    if(!std::filesystem::exists(root/"content/phlosion/Imported/publication-outskirt-interior-v1.json")) return;
    auto wall=actor("actor/stand-finished-walls");
    StationImport walls;
    CHECK(wall.meshCollision&&loadStationImport(root,wall.preset,walls,nullptr));
    CHECK(overlay.inspect(wall,0).empty());
    const auto edges=overlay.inspect(wall,0,&walls);
    CHECK(edges.size()>12&&edges.size()<=4096);
    wall.position.x+=1;
    const auto moved=overlay.inspect(wall,0,&walls);
    CHECK(moved.size()==edges.size());
    CHECK(std::abs(moved.front().a.x-edges.front().a.x-1)<.00001f);
    for(int i=0;i<3;++i) {
        CHECK(overlay.inspect(island,0).size()==ramp.size());
        const auto repeated=overlay.inspect(wall,0,&walls);
        CHECK(repeated.size()==moved.size()&&repeated.front().a==moved.front().a);
    }
    // Replacing either cached outline leaves subsequent selections correct.
    mesh.asset="primitive/cube";
    CHECK(overlay.inspect(island,0).size()==12);
    mesh.asset="primitive/ramp";
    CHECK(overlay.inspect(island,0).size()==ramp.size());
    CHECK(overlay.inspect(wall,0,&walls).size()==edges.size());
}

void verifyStationPicks(const cyberpunk::field::StationLayout& layout,const std::filesystem::path& root) {
    using namespace cyberpunk::field;
    using namespace cyberpunk::field::presentation;
    using engine::editor::ScenePickKind;
    if(!std::filesystem::exists(root/"content/phlosion/Imported/publication-outskirt-interior-v1.json")) return;
    auto actor=[&](const char* id) {
        auto found=std::ranges::find(layout.actors,id,&StationActor::id);
        CHECK(found!=layout.actors.end());
        return *found;
    };
    const auto drink=actor("actor/stand-display-freezer-1-door-a-fresh-water-shelf-2-item-4");
    const auto glass=actor("actor/stand-display-freezer-1-glazing");
    const auto light=actor("actor/stand-display-freezer-1-door-a-cabinet-light");
    std::array actors{drink,glass,light,drink};
    actors.back().id="duplicate";
    actors.back().position.x+=.1f;
    StationImport bottle,pane;
    CHECK(loadStationImport(root,drink.preset,bottle,nullptr)&&loadStationImport(root,glass.preset,pane,nullptr));
    auto picks=[&](bool show,std::string_view marker={}) {
        auto point=drink.position+glm::vec3(0,.06f,0);
        return cyberpunk::editor::stationScenePicks(actors,point-glm::vec3(2,0,0),point+glm::vec3(1,0,0),
            show,marker,[&](const StationActor& a,const auto& c) {
                return stationImportSurface(a.id==glass.id?pane:bottle,*c.mesh,a.position);
            });
    };
    const auto initial=picks(true);
    CHECK(initial.size()==3&&initial[0].id==glass.id&&initial[0].kind==ScenePickKind::PassThrough);
    CHECK(initial[1].id==drink.id&&initial[1].kind==ScenePickKind::Surface&&initial[2].id=="duplicate");
    CHECK(picks(false).empty());
    actors[0].enabled=false;
    const auto withGuide=picks(true,light.id);
    CHECK(withGuide.size()==3&&withGuide[0].id==light.id&&withGuide[0].kind==ScenePickKind::Marker);
    CHECK(withGuide[1].id==glass.id&&withGuide[2].id=="duplicate");
    actors.back().position.z+=.4f;
    CHECK(picks(true,drink.id).size()==1);
}

void verifyMarketStock(const cyberpunk::field::StationLayout& layout,const std::filesystem::path& root) {
    using namespace cyberpunk::field::presentation;
    std::map<std::string,int> counts;
    int remedies=0;
    for(const auto& actor:layout.actors) {
        if(actor.attachedTo!="actor/stand-market-island") continue;
        const auto& mesh=*std::get<engine::scene::ActorComponents>(actor.settings).mesh;
        CHECK(!mesh.solid && actor.insideStand);
        if(isStandRemedy(mesh.asset)) ++remedies;
        ++counts[mesh.asset];
    }
    CHECK(counts.size()==7 && remedies==78);
    // Source-only checkouts can verify placement without the private package.
    if(!std::filesystem::exists(root/"content/phlosion/Imported/publication-outskirt-interior-v1.json")) return;
    for(const auto& [path,count]:counts) {
        StationImport model;
        std::string error;
        if(!loadStationImport(root,path,model,&error)) throw std::runtime_error(error);
        const auto& slots=model.asset->materials;
        const auto& parts=model.asset->primitives;
        CHECK(slots.size()==parts.size());
        // The clean profiles carry color on the mesh. Old maps bake highlights
        // into the pumps and bring back the ragged boundary around the nozzle.
        CHECK(model.asset->stats.textureCount==0);
        CHECK(model.asset->stats.indexCount<=2000*3);
        for(const auto& part:parts) {
            CHECK(!part.vertices.empty() && !part.indices.empty());
            for(const auto& v:part.vertices)
                CHECK(std::abs(glm::length(glm::vec3(v.nx,v.ny,v.nz))-1.f)<.001f);
        }
        const auto name=std::filesystem::path(path).filename();
        if(isStandRemedy(path)) {
            CHECK(count==14 || count==18);
            CHECK(slots.size()==4 && slots[0].alphaMode==0 && slots[1].alphaMode==0);
            CHECK(slots[2].alphaMode==1 && slots[3].alphaMode==0);
            const auto& glass=parts[2].vertices.front();
            const auto& fill=parts[3].vertices.front();
            CHECK(glass.a>slots[2].alphaCutoff && glass.a<.3f && fill.a==1.f);
            CHECK(parts[2].boundsMax[1]>parts[3].boundsMax[1]);
            const auto& metal=parts[0].vertices.front();
            CHECK(slots[0].metallicFactor>.5f && std::abs(metal.r-metal.b)<.1f);
            const auto& tip=*std::max_element(parts[0].vertices.begin(),parts[0].vertices.end(),
                [](const auto& a,const auto& b){ return a.x<b.x; });
            if(name=="antidote-lite.phlo" || name=="paralyze-heal-lite.phlo") {
                CHECK(tip.r>tip.g && tip.g>tip.b);
                if(name=="antidote-lite.phlo") CHECK(fill.r>fill.g+.2f && fill.g>fill.b);
                else CHECK(fill.r>=fill.g && fill.g>.7f && fill.g>fill.b);
            }
            if(name=="awakening-lite.phlo") CHECK(fill.b>fill.g && fill.g>fill.r && tip.b>tip.g && tip.g>tip.r);
            if(name=="burn-heal-lite.phlo") CHECK(fill.g>std::max(fill.r,fill.b) && tip.g>std::max(tip.r,tip.b));
            if(name=="ice-heal-lite.phlo") CHECK(fill.r>fill.b && fill.b>fill.g && tip.r>tip.b && tip.b>tip.g);
        } else {
            CHECK(count==18 && slots.size()==2 && slots[0].alphaMode==0 && slots[1].alphaMode==0);
            const auto& pump=parts[0].vertices.front();
            const auto& body=parts[1].vertices.front();
            if(name=="super-potion-lite.phlo") {
                CHECK(pump.r>pump.g && pump.g>pump.b+.3f && body.r>body.g+.3f);
            } else {
                CHECK(name=="potion-lite.phlo");
                CHECK(std::min({pump.r,pump.g,pump.b})>.8f && body.b>body.r && body.r>body.g);
            }
        }
    }
}

void verifyStandRoom(const cyberpunk::field::StationLayout& layout) {
    using namespace cyberpunk::field;
    using namespace engine;
    auto find=[&](std::string_view id) -> const StationActor& {
        auto it=std::ranges::find(layout.actors,id,&StationActor::id);
        CHECK(it!=layout.actors.end());
        return *it;
    };
    for(const auto* id:{"actor/stand-front-door","actor/stand-rear-door"}) {
        const auto& door=std::get<scene::ActorComponents>(find(id).settings);
        CHECK(door.hinge && door.trigger && door.mesh && door.mesh->solid);
    }
    CHECK(find("actor/stand-market-island").insideStand);
    CHECK(find("actor/stand-market-antidote-1").attachedTo=="actor/stand-market-island");
    CHECK(find("actor/stand-finished-walls").meshCollision);
    const auto& pane=find("actor/stand-storefront-panes");
    CHECK(pane.insideStand && pane.attachedTo=="actor/stand-storefront-glazing");
    CHECK(pane.preset.ends_with("/stand-window-glass.phlo"));
    CHECK(!std::get<scene::ActorComponents>(pane.settings).mesh->solid);
    auto checkPendant=[&](const StationActor& source,std::string_view pendant) {
        const auto& component=std::get<scene::ActorComponents>(source.settings);
        CHECK(source.attachedTo==pendant && component.pointLight && component.pointLight->cone);
        const auto& cone=*component.pointLight->cone;
        CHECK(cone.pitch+.5f*cone.outerAngle<0);
        // Both pendant sizes have the same bulb relative to the lower rim.
        const auto offset=source.position-find(pendant).position;
        CHECK(std::abs(offset.x)<.001f && std::abs(offset.z)<.001f);
        CHECK(offset.y>.025f && offset.y<.101f);
    };
    checkPendant(find("actor/stand-entrance-booth-pendant-light"),"actor/stand-entrance-booth-pendant");
    for(int i=1;i<=3;++i) {
        const auto freezer="actor/stand-display-freezer-"+std::to_string(i);
        const auto& door=find(freezer+"-glazing");
        CHECK(door.insideStand && door.attachedTo==freezer);
        CHECK(door.preset.ends_with("/stand-freezer-glazing.phlo"));
        CHECK(!std::get<scene::ActorComponents>(door.settings).mesh->solid);
        const auto pendant="actor/stand-bar-pendant-"+std::to_string(i);
        checkPendant(find("actor/stand-bar-pendant-light-"+std::to_string(i)),pendant);
        const auto& rail=find("actor/stand-counter-rail-"+std::to_string(i));
        CHECK(rail.attachedTo=="actor/stand-bar-counter-section-"+std::to_string(i));
        CHECK(rail.insideStand && std::holds_alternative<StationAreaLight>(rail.settings));
    }
    presentation::StationImport item{.minimum={-.1f,0,-.1f},.maximum={.1f,.2f,.1f}};
    {
        const glm::vec3 eye{13.82f,2.05f,8.22f},target{10.34f,1.44f,3.94f};
        const auto view=glm::lookAt(eye,target,{0,1,0});
        const auto normal=glm::perspective(glm::radians(60.f),1.7f,.1f,200.f)*view;
        const auto cut=glm::perspective(glm::radians(60.f),1.7f,3.96f,200.f)*view;
        const auto sample=presentation::stationReviewPoint(eye,cut);
        CHECK(presentation::stationReviewPoint(eye,normal)==eye);
        CHECK(presentation::insideStandRoom(sample));
        CHECK(std::abs(glm::distance(eye,sample)-3.96f)<.001f);
        CHECK(presentation::stationReviewPoint(target,cut)==target);
        CHECK(presentation::stationReviewPoint(eye,glm::mat4(0))==eye);
    }
    const auto throughWindow=presentation::stationWindowClip({6,1.76f,-1.04f});
    CHECK(presentation::stationDetailVisible(item,glm::translate(throughWindow,glm::vec3(14,1.5f,-1))));
    CHECK(!presentation::stationDetailVisible(item,glm::translate(throughWindow,glm::vec3(11,.3f,-1))));
    CHECK(!presentation::stationDetailVisible(item,glm::translate(throughWindow,glm::vec3(11,1.5f,6))));
    CHECK(presentation::stationDetailVisible(item,glm::mat4(1)));
    CHECK(presentation::stationDetailVisible(item,glm::translate(glm::mat4(1),glm::vec3(1.08f,0,0))));
    CHECK(!presentation::stationDetailVisible(item,glm::translate(glm::mat4(1),glm::vec3(1.2f,0,0))));
    CHECK(std::ranges::count_if(layout.actors,[](const StationActor& a) {
        return a.preset.starts_with("resident/");
    })==4);
    CHECK(stationEnvironmentAt(layout.actors,{13,1,0},scene::EnvironmentVolumeMode::Exposure));
    CHECK(!stationEnvironmentAt(layout.actors,{0,1,-2},scene::EnvironmentVolumeMode::Exposure));
    const float stops=stationExposureAt(layout.actors,{13,1.7f,4.05f});
    CHECK(stops>0 && stationExposureAt(layout.actors,{9,1.7f,4.05f})==0);
    CHECK(stationExposureAt(layout.actors,{9.5f,1.7f,4.05f})>0);
    CHECK(stationExposureAt(layout.actors,{9.5f,1.7f,4.05f})<stops);
    CHECK(stationExposureAt(layout.actors,{17.6f,1.7f,4.05f})<stops);
    render::WorldEnvironmentLighting lighting{};
    cyberpunk::environment::applyStationLights(lighting,layout.actors);
    CHECK(std::ranges::none_of(lighting.rectLights,[](const auto& light){return light.range>0;}));
    cyberpunk::environment::applyStationLights(lighting,layout.actors,glm::vec3(13,1,-4));
    // Two short keys per case. Only the clear-surface pass reduces
    // their energy. The unscaled response still reaches opaque stock.
    auto glass=lighting;
    cyberpunk::environment::applyStandGlassLighting(glass);
    for(int i=1;i<=3;++i) {
        const auto p=find("actor/stand-display-freezer-"+std::to_string(i)).position;
        unsigned upper=0,lower=0;
        for(const auto& l:lighting.rectLights) {
            if(std::abs(l.position[2]-p.z)>.01f || std::abs(l.position[0]-p.x)>.65f) continue;
            CHECK(l.response==render::WorldRectLightResponse::FiniteSource);
            CHECK(l.participation==(render::WorldLightDiffuse|render::WorldLightSpecular|
                render::WorldLightSurfaces|render::WorldLightTransparent));
            const auto& clear=glass.rectLights[&l-lighting.rectLights.data()];
            CHECK(clear.identity==l.identity && clear.radiance[0]>0 && clear.radiance[0]<l.radiance[0]*.5f);
            CHECK(!l.affectsDiffuseProbes && l.range<2 && l.source.length>1 && l.source.length<2);
            CHECK(l.source.attenuationCap>0 && l.source.cone);
            const auto normal=glm::normalize(glm::cross(glm::make_vec3(l.halfU.data()),glm::make_vec3(l.halfV.data())));
            CHECK(normal.x>0 && normal.y<0);
            if(l.position[1]>2.3f && l.position[1]<2.55f) ++upper;
            if(l.position[1]>1.3f && l.position[1]<1.55f) ++lower;
        }
        CHECK(upper==1 && lower==1);
    }
    CHECK(std::ranges::count_if(lighting.rectLights,[](const auto& l) {
        return l.source.length>4 && l.range<1;
    })==3);
    CHECK(std::ranges::count_if(lighting.rectLights,[](const auto& l) {
        return l.source.length>4.5f && l.position[1]<1.3f;
    })==1);
    CHECK(std::ranges::count_if(lighting.rectLights,[](const auto& l) {
        return l.shadowFilter==render::WorldLocalShadowFilter::DistanceMoments;
    })==5);
    CHECK(std::ranges::all_of(lighting.rectLights,[](const auto& light){
        return light.range>0 && light.response==render::WorldRectLightResponse::FiniteSource &&
               light.source.cone && render::validWorldRectLight(light);
    }));
    CHECK(std::ranges::all_of(lighting.pointLights,[](const auto& light){
        return light.radius>0 && light.source.cone && render::validWorldLocalLightSource(light.source);
    }));
    auto street=lighting;
    for(std::size_t i=0;i<6;++i) street.rectLights[i].identity=100+i;
    for(std::size_t i=6;i<street.rectLights.size();++i) street.rectLights[i]={};
    street.pointLights[2].identity=200;
    street.pointLights[3].identity=201;
    street.pointLights[0].intensity={};
    street.pointLights[1]={};
    auto doorway=street;
    cyberpunk::environment::applyStorefrontLights(doorway,layout.actors,{9.5f,1.68f,4.05f},true);
    const auto matchesPosition=[](const auto& light,glm::vec3 position) {
        return glm::distance(glm::make_vec3(light.position.data()),position)<.005f;
    };
    CHECK(std::ranges::any_of(doorway.rectLights,[&](const auto& l) {
        return matchesPosition(l,find("actor/stand-stockroom-utility-light").position);
    }));
    for(const auto* id:{"actor/stand-freezer-corner-light","actor/stand-entrance-booth-pendant-light"})
        CHECK(std::ranges::any_of(doorway.pointLights,[&](const auto& l){return matchesPosition(l,find(id).position);}));
    cyberpunk::environment::applyStorefrontLights(street,layout.actors,{6,1.6f,0});
    for(std::size_t i=0;i<6;++i) CHECK(street.rectLights[i].identity==100+i && doorway.rectLights[i].identity==100+i);
    for(std::size_t i=6;i<street.rectLights.size();++i)
        CHECK(street.rectLights[i].range>0 && render::validWorldRectLight(street.rectLights[i]));
    for(std::size_t i=2;i<street.pointLights.size();++i)
        CHECK(street.pointLights[i].identity==198+i && doorway.pointLights[i].identity==198+i);
    for(std::size_t i=0;i<2;++i) CHECK(street.pointLights[i].intensity[0]>0);
    const auto window=std::span(street.rectLights).subspan(6);
    CHECK(std::ranges::count_if(window,[](const auto& l){return l.source.length>5 && l.range<2;})==2);
    CHECK(std::ranges::count_if(window,[](const auto& l){return l.source.length>4 && l.range<1;})==3);
    CHECK(std::ranges::count_if(window,[](const auto& l){return l.source.length>4.5f && l.position[1]<1.3f;})==1);
    const auto byBar=lighting;
    cyberpunk::environment::applyStationLights(lighting,layout.actors,glm::vec3(12,1,4));
    for(std::size_t i=0;i<lighting.rectLights.size();++i)
        CHECK(lighting.rectLights[i].identity==byBar.rectLights[i].identity);
    for(std::size_t i=0;i<lighting.pointLights.size();++i)
        CHECK(lighting.pointLights[i].identity==byBar.pointLights[i].identity);
    // Every source must affect the result, including the far ends of the cabinet rows.
    auto edited=layout.actors;
    unsigned sources=0;
    for(auto& actor:edited) {
        const auto* c=std::get_if<scene::ActorComponents>(&actor.settings);
        if(!actor.insideStand || !(std::holds_alternative<StationAreaLight>(actor.settings)||(c&&c->pointLight))) continue;
        ++sources;
        const auto on=cyberpunk::environment::standLampEmission(actor);
        CHECK(on && glm::length(*on)>0);
        actor.enabled=false;
        const auto off=cyberpunk::environment::standLampEmission(actor);
        CHECK(off && glm::length(*off)==0);
        render::WorldEnvironmentLighting test{};
        cyberpunk::environment::applyStationLights(test,edited,glm::vec3(13,1,-4));
        actor.enabled=true;
        const auto flux=[](const auto& lights) {
            glm::vec3 sum{};
            for(const auto& l:lights.rectLights) {
                const float area=l.response==render::WorldRectLightResponse::FiniteSource?
                    l.source.intensityScale:4.f*glm::length(glm::make_vec3(l.halfU.data()))*glm::length(glm::make_vec3(l.halfV.data()));
                sum+=area*glm::make_vec3(l.radiance.data());
            }
            for(const auto& l:lights.pointLights) sum+=glm::make_vec3(l.intensity.data());
            return sum;
        };
        CHECK(glm::length(flux(test)-flux(byBar))>.001f);
        if(std::holds_alternative<StationAreaLight>(actor.settings)&&
           std::get<StationAreaLight>(actor.settings).height<.1f) {
            CHECK(std::ranges::all_of(test.rectLights,[](const auto& l){return l.range>0;}));
        }
    }
    CHECK(sources==46);

    const StationActor zones[]{find("actor/stand-outskirt-stand-indoor-camera"),find("actor/stand-bar-camera")};
    StationLayout invalid=layout;
    auto bar=std::ranges::find(invalid.actors,zones[1].id,&StationActor::id);
    bar->followZone->distance=0;
    bool rejected=false;
    try { invalid.validate(); } catch(const std::runtime_error&) { rejected=true; }
    CHECK(rejected);
    collision::CollisionWorld world;
    collision::CharacterId player;
    std::string error;
    CHECK(world.createCharacter({}, {13,1,0},player,&error));
    StationActorRuntime runtime;
    runtime.bind(zones,world);
    auto zoneAt=[&](glm::vec3 position) {
        CHECK(world.teleportCharacter(player,position,&error));
        collision::CharacterTriggerSample sample;
        CHECK(world.sampleCharacterTriggers(player,sample,{},&error));
        CHECK(!runtime.step(world,sample,position,false,1.f/60));
        const auto* zone=runtime.followZone();
        return zone?zone->id:std::string{};
    };
    CHECK(zoneAt({13,1,0})==zones[0].id);
    CHECK(zoneAt({13,1,-4})==zones[1].id);
    CHECK(zoneAt({13,1,0})==zones[0].id);
    CHECK(zoneAt({1,1,-2}).empty());
}

int main(int argc,char** argv) try {
    using namespace cyberpunk::field;
    CHECK(argc==2||argc==3);
    auto layout=StationLayout::load(argv[1]);
    CHECK(StationLayout::parse(layout.json())==layout);
    verifyStandRoom(layout);
    const auto root=std::filesystem::absolute(argv[1]).parent_path().parent_path().parent_path();
    verifyStockSelection();
    verifyMeshExtents();
    verifySlotColors(layout);
    verifyStockLods(layout,root);
    verifyCollisionPreview(layout,root,argv[1]);
    verifyStationPicks(layout,root);
    verifyMarketStock(layout,root);
    verifyCompactEdit(argv[1]);
    verifyMeshTints(std::filesystem::temp_directory_path()/"cyberpunk-stand-tints-test.json",layout);
    verifyResidentTiming(std::filesystem::temp_directory_path()/"cyberpunk-resident-timing-test.json",
                         layout,CYBERPUNK_TEST_RESIDENT_PROJECT);
    verifySharedProperties(std::filesystem::temp_directory_path()/"cyberpunk-shared-properties-test.json",layout);
    verifyFixtureLights(std::filesystem::temp_directory_path()/"cyberpunk-stand-lights-test.json",layout);
    verifyAttachments(std::filesystem::temp_directory_path()/"cyberpunk-stand-links-test.json",layout);
    layout.actors.clear();
    layout.props.clear();
    CHECK(layout.arena==glm::vec2(0,0));CHECK(layout.exits().size()==layout.boundary.size());
    CHECK(layout.playerSpawn()==glm::vec3(1,.9f,-2));
    // Unreal's player side faces the open ground, with the pumps at its back.
    const auto battle=layout.battlePlacement();
    CHECK(battle.point({-5.6875f,0,0})==glm::vec3(0,0,-5.6875f));
    CHECK(battle.point({5.6875f,0,0})==glm::vec3(0,0,5.6875f));
    CHECK(battle.point({-3.5f,0,-2.625f})==glm::vec3(2.625f,0,-3.5f));
    CHECK(battle.direction({1,0,0})==glm::vec3(0,0,1));
    CHECK(battle.yawDegrees()==-90 && layout.battleGuideHalfSize()==glm::vec2(4,8));
    auto movedArena=layout;
    movedArena.arena={1,2};
    const auto translatedBattle=movedArena.battlePlacement();
    CHECK(translatedBattle.localPoint({3.625f,.5f,-1.5f})==glm::vec3(-3.5f,.5f,-2.625f));
    CHECK(translatedBattle.transform({-3.5f,0,0})*glm::vec4(0,.5f,-2.625f,1)==glm::vec4(3.625f,.5f,-1.5f,1));
    movedArena.authoredOnly=true;
    CHECK(movedArena.battlePlacement().point({-3,1,4})==glm::vec3(-2,1,6));
    CHECK(!layout.json().contains("player_start"));
    auto authoredStart=layout;
    authoredStart.playerStart={glm::vec2(1,0),90};
    CHECK(StationLayout::parse(authoredStart.json())==authoredStart);
    CHECK(authoredStart.playerSpawn()==glm::vec3(2,.9f,-2));
    CHECK(authoredStart.willieSpawn()==layout.willieSpawn());
    auto overlappingStart=layout;
    overlappingStart.playerStart.offset={-2.25f,0};
    rejects([&]{overlappingStart.validate();});
    CHECK(layout.contains(layout.arena,7)&&layout.contains(layout.fieldCenter,1));
    CHECK(layout.contains({3.5f,-16.75f},2)&&layout.contains({13.5f,0},2)&&!layout.contains({40,0}));
    CHECK(!stationDressingGroundClear({-13.5f,-3.5f},.5f));
    CHECK(!stationDressingGroundClear({-16.28f,16.3f},.5f));
    CHECK(!stationDressingGroundClear({3.5f,-16.75f},.5f));
    CHECK(!stationDressingGroundClear({13.5f,0},.5f));
    CHECK(stationDressingGroundClear({19,12},.5f));
    auto invalid=layout;invalid.arena={-8,-6};rejects([&]{invalid.validate();});
    invalid=layout;invalid.boundary[0].position=invalid.boundary[4].position;rejects([&]{invalid.validate();});
    invalid=layout;invalid.fieldCenter={13.5f,0};rejects([&]{invalid.validate();});
    invalid=layout;invalid.fieldCenter={0,-24};rejects([&]{invalid.validate();});
    invalid=layout;invalid.boundary[0].id=invalid.boundary[1].id;rejects([&]{invalid.validate();});
    invalid=layout;invalid.boundary.back().position={12,0};rejects([&]{invalid.validate();});
    invalid=layout;invalid.arena.x=std::numeric_limits<float>::infinity();rejects([&]{invalid.validate();});
    // Only the six sparse posts collide; there are no invisible rails between them.
    engine::collision::CollisionWorld world;
    std::string error;
    CHECK(layout.boxes().size()==12);
    for(const auto& box:layout.boxes()) if(box.solid) {
        CHECK(box.half.x<=.14f&&box.half.z<=.14f);
        engine::collision::StaticColliderDesc d;d.position=box.center;d.rotation=glm::angleAxis(box.yaw,glm::vec3(0,1,0));
        engine::collision::ColliderId id;CHECK(world.addBox(d,box.half,id,&error));
    }
    for(std::size_t i=0;i<layout.boundary.size();++i) {
        auto a=layout.boundary[i].position,b=layout.boundary[(i+1)%layout.boundary.size()].position;
        auto mid=(a+b)*.5f,d=glm::normalize(b-a);glm::vec2 n{-d.y,d.x};
        std::optional<engine::collision::Hit> hit;
        CHECK(world.rayCast({mid.x+n.x,.4f,mid.y+n.y},{-2*n.x,0,-2*n.y},hit,{},&error));
        CHECK(!hit.has_value());
    }
    for(const auto& edge:layout.exits()) {
        WorldMapTravel travel({edge});auto mid=(edge.from+edge.to)*.5f;
        auto along=glm::normalize(edge.to-edge.from);glm::vec2 normal{-along.y,along.x};
        CHECK(travel.tryLeave(mid+normal,mid-normal));
    }
    // Drafts never write; committed edits persist through reload, undo and redo.
    const auto path=std::filesystem::temp_directory_path()/"cyberpunk-station-layout-test.json";
    verifyRepeatedMeshes(path);
    {std::ofstream f(path);f<<layout.json().dump(2);}
    cyberpunk::editor::StationLayoutEditor editor;editor.bind(path.string());
    const auto undo=[&] {return editor.stageHistory(false,&error)&&editor.commit(&error);};
    const auto redo=[&] {return editor.stageHistory(true,&error)&&editor.commit(&error);};
    {
        using namespace cyberpunk::field::presentation;
        constexpr char asset[] = "content/phlosion/Imported/objects/post-1234567890abcdef/post.phlo";
        CHECK(isStationImport(asset));
        CHECK(!isStationImport("content/autochess/Imported/objects/post/post.phlo"));
        CHECK(!isStationImport("content/phlosion/Imported/objects/../post.phlo"));
        CHECK(!isStationImport("content/phlosion/Imported/objects/post/source.gltf"));
        CHECK(!isStationImport("content/phlosion/Imported/objects/post/nested/post.phlo"));
        StationImport model{nullptr, {-2, 1, -1}, {4, 3, 1}};
        CHECK(stationImportOrigin(model) == glm::vec3(1, 1, 0));
        CHECK(stationImportOrigin(model, true) == glm::vec3(-2, 1, 0));
        CHECK(!loadStationImport(path.parent_path(), asset, model, &error));
        engine::scene::ActorComponents components;
        components.mesh = engine::scene::StaticMesh{asset, {3, 1, 1}, 0, 1, false};
        const StationActorPreset preset{asset, "Post", "Actors/Placed Meshes", {}, components};
        std::string left, right;
        CHECK(editor.stageActor(preset, glm::vec2(-1, -15), &left, &error) && editor.commit(&error));
        CHECK(editor.stageActor(preset, glm::vec2(1, -15), &right, &error) && editor.commit(&error));
        const auto pair = StationLayout::load(path);
        CHECK(left != right && pair.actors.size() == layout.actors.size() + 2);
        CHECK(pair.actors[pair.actors.size() - 2].position.x == -1 && pair.actors.back().position.x == 1);
        for (const auto& actor : pair.actors) if (actor.id == left || actor.id == right) {
            CHECK(actor.preset == asset && std::get<engine::scene::ActorComponents>(actor.settings) == components);
        }
        CHECK(!editor.canReuseStaticMeshes(layout.actors));
        CHECK(editor.canReuseStaticMeshes(layout.actors,asset));
        CHECK(!editor.canReuseStaticMeshes(layout.actors,"content/phlosion/Imported/objects/other-1234567890abcdef/other.phlo"));
        auto previous=pair.actors;
        previous.pop_back();
        CHECK(editor.canReuseStaticMeshes(previous));
        std::get<engine::scene::ActorComponents>(previous.back().settings).trigger.emplace();
        CHECK(!editor.canReuseStaticMeshes(previous));
        CHECK(!editor.canReuseStaticMeshes(previous,asset));
        previous=pair.actors;
        std::get<engine::scene::ActorComponents>(previous.back().settings).mesh->asset=
            "content/phlosion/Imported/objects/other-1234567890abcdef/other.phlo";
        CHECK(!editor.canReuseStaticMeshes(previous));
        CHECK(!editor.canReuseStaticMeshes(previous,asset));

        auto shelf=pair.actors.back();
        auto& mesh=*std::get<engine::scene::ActorComponents>(shelf.settings).mesh;
        mesh.solid=true;
        mesh.roll=90;
        CHECK(isStationStaticGeometry(shelf));
        engine::collision::CollisionWorld solids;
        StationActorRuntime runtime;
        runtime.bind(std::array{shelf},solids);
        std::optional<engine::collision::Hit> shelfHit;
        CHECK(solids.rayCast({0,5,-15},{0,-6,0},shelfHit,{},&error)&&shelfHit&&std::abs(shelfHit->point.y-3)<.001f);
        shelf.position.x+=5;
        std::vector<engine::collision::ColliderId> prepared;
        CHECK(StationActorRuntime::prepareBlockout(std::array{shelf},solids,prepared,&error));
        CHECK(solids.colliderCount()==2);
        StationActorRuntime::discardBlockout(solids,prepared);
        CHECK(solids.rayCast({0,5,-15},{0,-6,0},shelfHit,{},&error)&&shelfHit);
        CHECK(StationActorRuntime::prepareBlockout(std::array{shelf},solids,prepared,&error));
        runtime.replaceBlockout(solids,std::move(prepared));
        CHECK(solids.colliderCount()==1);
        CHECK(solids.rayCast({0,5,-15},{0,-6,0},shelfHit,{},&error)&&!shelfHit);
        CHECK(solids.rayCast({5,5,-15},{0,-6,0},shelfHit,{},&error)&&shelfHit);
        CHECK(undo() && StationLayout::load(path).actors.size() == pair.actors.size() - 1);
        CHECK(redo() && StationLayout::load(path) == pair);
        CHECK(undo() && undo() && StationLayout::load(path) == layout);
        editor.bind(path.string());
    }
    const auto axes=editor.object(0).capabilities;
    using engine::editor::editorProjectLayoutCanTranslateAxis;
    CHECK(editorProjectLayoutCanTranslateAxis(axes,0)&&!editorProjectLayoutCanTranslateAxis(axes,1)&&
          editorProjectLayoutCanTranslateAxis(axes,2));
    engine::editor::EditorProjectLayoutEdit edit;edit.stableId="arena";edit.translation={0,.3f,-1};
    auto heightEdit=edit;heightEdit.translation[1]=1;
    CHECK(!editor.preview(heightEdit,&error));
    CHECK(editor.draft().arena==layout.arena&&StationLayout::load(path).arena==layout.arena);
    CHECK(editor.preview(edit,&error));CHECK(StationLayout::load(path).arena==layout.arena);
    CHECK(!editor.propsDraft()&&!editor.onlyPropsChanged());
    editor.cancel();CHECK(editor.draft().arena==layout.arena);
    CHECK(editor.preview(edit,&error)&&editor.commit(&error));CHECK(StationLayout::load(path).arena.y==-1);
    CHECK(StationLayout::load(path).playerSpawn()==layout.playerSpawn());
    CHECK(undo()&&StationLayout::load(path).arena==layout.arena);
    CHECK(redo()&&StationLayout::load(path).arena.y==-1);
    CHECK(undo());
    std::string created;CHECK(editor.stageDuplicate("north-west",&created,&error)&&editor.commit(&error));
    CHECK(editor.count()==9&&StationLayout::load(path).boundary.size()==7);
    CHECK(StationLayout::load(path).boxes().size()==12);
    CHECK(editor.stageRemove(created.c_str(),&error)&&editor.commit(&error)&&editor.count()==8);
    edit.translation={-8,.3f,-7};CHECK(editor.preview(edit,&error));CHECK(!editor.commit(&error));
    CHECK(editor.draft().arena==layout.arena&&StationLayout::load(path).arena==layout.arena);
    edit.stableId="field";edit.translation={-3,.3f,-3};
    CHECK(editor.preview(edit,&error)&&editor.commit(&error));
    CHECK(StationLayout::load(path).playerSpawn()==glm::vec3(-2,.9f,-3));
    CHECK(StationLayout::load(path).arena==layout.arena);
    CHECK(undo());
    const auto readLayoutBytes=[&] {
        std::ifstream f(path,std::ios::binary);
        return std::string{std::istreambuf_iterator<char>(f),{}};
    };
    const auto beforeBatch=readLayoutBytes();
    engine::editor::EditorProjectLayoutEdit boundaryEdit;
    boundaryEdit.stableId="south-east";
    boundaryEdit.translation={22,.3f,15};
    CHECK(editor.preview(boundaryEdit,&error)&&editor.propsDraft()&&readLayoutBytes()==beforeBatch);
    editor.cancel();
    CHECK(!editor.propsDraft()&&readLayoutBytes()==beforeBatch);
    std::array<engine::editor::EditorProjectLayoutEdit,2> batch;
    batch[0].stableId="arena";batch[0].translation={0,.3f,-1};
    batch[1].stableId="field";batch[1].translation={-3,.3f,-3};
    auto invalidBatch=batch;
    invalidBatch[1].translation[0]=150;
    CHECK(!editor.stageBatch(invalidBatch,&error));
    CHECK(readLayoutBytes()==beforeBatch&&editor.draft().json()==layout.json());
    CHECK(editor.canRedo());
    invalidBatch=batch;
    invalidBatch[1].stableId="arena";
    CHECK(!editor.stageBatch(invalidBatch,&error));
    CHECK(editor.stageBatch(batch,&error)&&readLayoutBytes()==beforeBatch);
    CHECK(editor.draft().arena==glm::vec2(0,-1)&&editor.draft().fieldCenter==glm::vec2(-3,-3));
    editor.cancel();
    CHECK(editor.draft().json()==layout.json()&&readLayoutBytes()==beforeBatch&&editor.canRedo());
    CHECK(editor.stageBatch(batch,&error));
    CHECK(editor.commit(&error)&&!editor.canRedo());
    auto grouped=StationLayout::load(path);
    CHECK(grouped.arena==glm::vec2(0,-1)&&grouped.fieldCenter==glm::vec2(-3,-3));
    CHECK(undo()&&readLayoutBytes()==beforeBatch);
    CHECK(redo()&&StationLayout::load(path).json()==grouped.json());
    CHECK(undo()&&readLayoutBytes()==beforeBatch);
    cyberpunk::editor::StationLayoutEditor reopened;reopened.bind(path.string());CHECK(reopened.count()==8);

    const auto overhead=glm::ortho(-16.f,16.f,-8.f,8.f,.1f,200.f)*
        glm::lookAt(glm::vec3(0,10,0),glm::vec3(0),glm::vec3(0,0,-1));
    editor.project(overhead,320,160);
    CHECK(!editor.dropPosition({100,70,640,360}));
    CHECK(!editor.dropPosition({320,70,320,160}));
    const auto drop=editor.dropPosition({100,70,320,160});
    CHECK(drop&&*drop==glm::vec2(-6,-1));
    CHECK(editor.stageProp(&created,&error,drop)&&editor.draft().props.front().position==*drop);
    CHECK(readLayoutBytes()==beforeBatch);
    editor.cancel();

    CHECK(editor.stageProp(&created,&error)&&created=="marker-post-1");
    CHECK(editor.propsDraft()&&editor.onlyPropsChanged()&&editor.count()==9&&readLayoutBytes()==beforeBatch);
    editor.cancel();CHECK(!editor.propsDraft()&&editor.count()==8);
    CHECK(editor.stageProp(&created,&error)&&editor.commit(&error));
    const auto withMarker=StationLayout::load(path);
    CHECK(withMarker.props.size()==1&&withMarker.boundary==layout.boundary);
    CHECK(withMarker.playerSpawn()==layout.playerSpawn()&&withMarker.arena==layout.arena);
    CHECK(withMarker.boxes().size()==layout.boxes().size()+2);
    CHECK(std::ranges::count_if(withMarker.boxes(),&StationBoundaryBox::solid)==6);
    auto duplicateId=withMarker;duplicateId.props.front().id=layout.boundary.front().id;
    rejects([&]{duplicateId.validate();});
    auto malformedMarkerArray=withMarker.json();malformedMarkerArray["marker_posts"]=42;
    rejects([&]{StationLayout::parse(malformedMarkerArray);});
    reopened.bind(path.string());CHECK(reopened.count()==9);
    const auto marker=reopened.object(8);
    CHECK(std::string_view(marker.stableId)==created);
    CHECK(marker.capabilities&engine::editor::EditorProjectLayoutReparent);
    CHECK(!editor.stageFolderMove({"arena","Station props"},&error)&&!editor.hasDraft());
    CHECK(!editor.stageFolderMove({created.c_str(),"Props//Roadside"},&error)&&!editor.hasDraft());
    CHECK(editor.stageFolderMove({created.c_str(),"Station props/Roadside"},&error)&&editor.commit(&error));
    reopened.bind(path.string());
    CHECK(std::string_view(reopened.object(8).categoryPath)=="Station props/Roadside");
    CHECK(reopened.draft().props.front().position==withMarker.props.front().position);
    CHECK(undo()&&StationLayout::load(path)==withMarker);
    auto markerMove=edit;markerMove.stableId=created.c_str();markerMove.translation={-6,.3f,-19.5f};
    CHECK(editor.preview(markerMove,&error)&&editor.propsDraft());
    CHECK(StationLayout::load(path)==withMarker);
    CHECK(editor.commit(&error)&&StationLayout::load(path).props.front().position==glm::vec2(-6,-19.5f));
    CHECK(undo()&&StationLayout::load(path)==withMarker);
    CHECK(undo()&&readLayoutBytes()==beforeBatch);
    CHECK(redo()&&StationLayout::load(path)==withMarker);
    std::string duplicate;
    CHECK(editor.stageDuplicate(created.c_str(),&duplicate,&error)&&editor.commit(&error)&&duplicate!=created);
    CHECK(StationLayout::load(path).props.size()==2);
    CHECK(editor.stageRemove(duplicate.c_str(),&error)&&editor.commit(&error)&&StationLayout::load(path)==withMarker);
    CHECK(editor.stageRemove(created.c_str(),&error)&&editor.commit(&error)&&readLayoutBytes()==beforeBatch);
    CHECK(undo()&&StationLayout::load(path)==withMarker);
    CHECK(undo()&&StationLayout::load(path).props.size()==2);
    CHECK(undo()&&StationLayout::load(path)==withMarker);
    CHECK(undo()&&readLayoutBytes()==beforeBatch&&editor.canRedo());

    CHECK(editor.stageProp(&created,&error,glm::vec2(-5,-20),StationPropKind::FuelPump));
    CHECK(created=="fuel-pump-1"&&editor.onlyPropsChanged()&&editor.commit(&error));
    const auto withPump=StationLayout::load(path);
    CHECK(withPump.props.size()==1&&withPump.props.front().propKind==StationPropKind::FuelPump);
    CHECK(withPump.json().at("placed_props")[0].at("asset_id")==stationFuelPumpAssetId);
    CHECK(!withPump.json().contains("marker_posts")&&withPump.boxes().size()==layout.boxes().size());
    auto unknownProp=withPump.json();unknownProp["placed_props"][0]["asset_id"]="station/unknown";
    rejects([&]{StationLayout::parse(unknownProp);});
    reopened.bind(path.string());
    CHECK(std::string_view(reopened.object(8).prefabAssetId)==stationFuelPumpAssetId);
    CHECK(std::string_view(reopened.object(8).categoryPath).empty());
    CHECK(reopened.draft().props.front().position==glm::vec2(-5,-20));
    CHECK(undo()&&readLayoutBytes()==beforeBatch);
    CHECK(redo()&&StationLayout::load(path)==withPump);
    CHECK(undo()&&readLayoutBytes()==beforeBatch);

    CHECK(redo()&&StationLayout::load(path)==withPump);
    CHECK(editor.stageProp(&created,&error)&&editor.commit(&error));
    CHECK(editor.stageProp(&created,&error,glm::vec2(-5,-18),StationPropKind::DesertStone)&&editor.commit(&error));
    CHECK(created=="desert-stone-1");
    CHECK(editor.stageDuplicate(created.c_str(),&duplicate,&error)&&editor.commit(&error));
    CHECK(duplicate=="desert-stone-2");
    CHECK(editor.stageProp(&created,&error,glm::vec2(-4,-17),StationPropKind::DesertStone)&&editor.commit(&error));
    CHECK(created=="desert-stone-3");
    auto stoneMove=edit;
    stoneMove.stableId=duplicate.c_str();
    stoneMove.translation={-4.25f,.3f,-18.5f};
    CHECK(editor.preview(stoneMove,&error)&&editor.onlyPropsChanged()&&editor.commit(&error));
    CHECK(editor.stageProp(&created,&error,glm::vec2(-3,-19),StationPropKind::DesertScrub)&&editor.commit(&error));
    CHECK(created=="desert-scrub-1");
    reopened.bind(path.string());
    const auto& dressed=reopened.draft();
    CHECK(dressed.props.size()==6&&dressed.props[0].propKind==StationPropKind::MarkerPost);
    CHECK(dressed.props[1]==withPump.props.front());
    CHECK(dressed.props[2].position==glm::vec2(-5,-18));
    CHECK(dressed.props[3].position==glm::vec2(-4.25f,-18.5f));
    CHECK(dressed.props[4].position==glm::vec2(-4,-17));
    CHECK(dressed.props[5].propKind==StationPropKind::DesertScrub&&dressed.props[5].position==glm::vec2(-3,-19));
    CHECK(std::string_view(reopened.object(11).prefabAssetId)==stationDesertStoneAssetId);
    CHECK(std::string_view(reopened.object(11).categoryPath).empty());
    CHECK(dressed.json()["placed_props"][2]["asset_id"]==stationDesertStoneAssetId&&dressed.json().contains("marker_posts"));
    CHECK(StationLayout::parse(dressed.json())==dressed&&dressed.boxes().size()==layout.boxes().size()+2);
    for(int i=0;i<7;++i) CHECK(undo());
    CHECK(readLayoutBytes()==beforeBatch);

    CHECK(editor.stageProp(&created,&error,glm::vec2(-5,-20),StationPropKind::FuelPump)&&editor.commit(&error));
    const auto beforeDressing=readLayoutBytes();
    const auto savedDressing=editor.draft();
    const cyberpunk::editor::ForecourtDressing dressing;
    const std::array obstacles{CourseBox{"Rock",{10,.25f,-25},{1,.5f,1}}};
    CHECK(editor.previewDressing(dressing,obstacles,&error));
    const auto preview=editor.draft();
    CHECK(editor.dressingPreviewCount()==dressing.count&&editor.onlyPropsChanged());
    CHECK(preview.props.front()==savedDressing.props.front()&&readLayoutBytes()==beforeDressing);
    CHECK(!editor.preview(edit,&error)&&editor.draft()==preview);
    auto overRoad=dressing;
    overRoad.center={-13.5f,-3.5f};overRoad.size={2,2};
    CHECK(!editor.previewDressing(overRoad,obstacles,&error)&&editor.draft()==preview);
    CHECK(std::ranges::count(preview.props,StationPropKind::DesertStone,&StationLayoutPoint::propKind)==4);
    CHECK(std::ranges::count(preview.props,StationPropKind::DesertScrub,&StationLayoutPoint::propKind)==8);
    for(const auto& prop:std::span(preview.props).subspan(1)) {
        CHECK(stationDressingGroundClear(prop.position,.95f));
        CHECK(preview.contains(prop.position,.95f));
        const glm::vec2 low(9,-26),high(11,-24);
        CHECK(glm::distance(prop.position,glm::clamp(prop.position,low,high))>=.9f);
        CHECK(prop.editorFolder==std::string{});
    }
    editor.cancel();
    CHECK(editor.dressingPreviewCount()==0&&editor.draft()==savedDressing&&readLayoutBytes()==beforeDressing);
    auto differentSeed=dressing;
    ++differentSeed.seed;
    CHECK(editor.previewDressing(differentSeed,obstacles,&error)&&editor.draft()!=preview);
    CHECK(editor.previewDressing(dressing,obstacles,&error)&&editor.draft()==preview);
    CHECK(editor.commit(&error)&&editor.dressingPreviewCount()==0&&StationLayout::load(path)==preview);
    CHECK(undo()&&readLayoutBytes()==beforeDressing&&editor.draft()==savedDressing);
    CHECK(redo()&&StationLayout::load(path)==preview);
    CHECK(undo()&&undo()&&readLayoutBytes()==beforeBatch);

    {std::ofstream f(path);f<<layout.json().dump(4);}
    const auto external=readLayoutBytes();
    CHECK(editor.stageHistory(true,&error)&&editor.onlyPropsChanged()&&readLayoutBytes()==external);
    CHECK(!editor.commit(&error)&&editor.canRedo()&&!editor.hasDraft()&&readLayoutBytes()==external);
    CHECK(editor.stageBatch(batch,&error)&&!editor.commit(&error));
    CHECK(readLayoutBytes()==external&&editor.draft().json()==layout.json());
    CHECK(editor.canRedo());
    edit.stableId="arena";edit.translation={0,.3f,-1};CHECK(editor.preview(edit,&error));CHECK(!editor.commit(&error));
    CHECK(error.find("changed on disk")!=std::string::npos);
    CHECK(editor.stageProp(&created,&error)&&!editor.commit(&error));
    CHECK(readLayoutBytes()==external&&!editor.propsDraft());
    CHECK(editor.previewDressing(dressing,obstacles,&error)&&!editor.commit(&error));
    CHECK(editor.dressingPreviewCount()==dressing.count&&readLayoutBytes()==external&&editor.canRedo());
    editor.cancel();
    CHECK(!editor.propsDraft());

    editor.bind(path.string());
    const auto* cameraPreset=stationActorPreset("station/camera");
    const auto* lightPreset=stationActorPreset("station/warm-area-light");
    const auto* rainPreset=stationActorPreset("station/rain-weather");
    CHECK(cameraPreset&&lightPreset&&rainPreset);
    CHECK(editor.stageActor(*cameraPreset,glm::vec2(1,-15),&created,&error)&&editor.onlyActorsChanged());
    CHECK(created=="actor/camera-1"&&StationLayout::load(path).actors.empty());
    CHECK(editor.commit(&error));
    const auto camera=created;
    CHECK(editor.stageActorField(camera,{.id="fov",.floatValue=65},&error)&&editor.commit(&error));
    auto cameraPose=edit;cameraPose.stableId=camera.c_str();cameraPose.translation={1,7,-15};
    CHECK(editor.preview(cameraPose,&error)&&editor.commit(&error));
    CHECK(editor.stageDuplicate(camera.c_str(),&duplicate,&error)&&editor.commit(&error)&&duplicate!=camera);
    CHECK(undo()&&editor.draft().actors.size()==1);
    CHECK(editor.stageActor(*lightPreset,glm::vec2(2,-15),&created,&error)&&editor.commit(&error));
    const auto areaLight=created;
    CHECK(editor.stageActorField(areaLight,{.id="intensity",.floatValue=36},&error)&&editor.commit(&error));
    CHECK(!editor.stageActorField(areaLight,{.id="range",.floatValue=-1},&error)&&!editor.hasDraft());
    CHECK(editor.stageActor(*rainPreset,{},&created,&error)&&created=="actor/weather"&&editor.commit(&error));
    CHECK(editor.stageActor(*stationActorPreset("station/night-weather"),{},&created,&error)&&editor.commit(&error));
    CHECK(editor.draft().actors.size()==3&&stationWeather(editor.draft().actors)->hour==22);
    CHECK(undo()&&stationWeather(editor.draft().actors)->rain==.6f);
    const auto restored=StationLayout::load(path);
    CHECK(restored==editor.draft()&&restored.actors.front().position.y==7);
    CHECK(std::get<StationCamera>(restored.actors.front().settings).fieldOfView==65);
    cyberpunk::environment::WorldEnvironment weather;
    cyberpunk::environment::applyStationWeather(weather,*stationWeather(restored.actors));
    CHECK(std::abs(weather.rainIntensity()-.6)<.001&&std::abs(weather.hour()-15)<.001);
    auto lighting=weather.snapshot();
    cyberpunk::environment::applyStationLights(lighting,restored.actors);
    const auto& authored=lighting.rectLights.front();
    CHECK((authored.position==std::array<float,3>{2,4,-15})&&authored.radiance[0]==36);
    engine::render::WorldLocalShadowAtlas shadows;
    decltype(shadows.sourceIdentities) identities{};
    for(unsigned i=0;i<identities.size();++i) identities[i]=engine::render::worldLocalShadowIdentity(lighting,i);
    shadows.identities(identities);
    CHECK(shadows.owner(0)==authored.identity&&authored.identity!=0);
    const auto savedStart=editor.playerStartObject();
    CHECK(savedStart.stableId&&std::string_view(savedStart.stableId)==cyberpunk::editor::playerStartId);
    CHECK(!engine::editor::editorProjectLayoutCanTranslateAxis(savedStart.capabilities,1));
    CHECK(editor.stagePlayerStartYaw(90,&error)&&editor.commit(&error));
    engine::editor::EditorProjectLayoutEdit startEdit;
    startEdit.stableId=savedStart.stableId;
    startEdit.translation={-4,.9f,-3};
    startEdit.rotationDegrees={0,90,0};
    CHECK(editor.stageBatch(std::span(&startEdit,1),&error)&&editor.commit(&error));
    const auto savedLayout=StationLayout::load(path);
    CHECK(savedLayout.playerSpawn()==glm::vec3(-4,.9f,-3)&&savedLayout.playerStart.yawDegrees==90);
    CHECK(savedLayout.willieSpawn()==layout.willieSpawn()&&savedLayout.arena==layout.arena);
    CHECK(undo()&&StationLayout::load(path).playerSpawn()==layout.playerSpawn());
    CHECK(redo()&&StationLayout::load(path)==savedLayout);
    CHECK(editor.stageReset(cyberpunk::editor::playerStartId,&error)&&editor.commit(&error));
    CHECK(!StationLayout::load(path).json().contains("player_start"));
    verifyActorRuntime();
    verifyDoorClearance(std::filesystem::path(argv[1]).parent_path().parent_path());
    const auto beforeWes=StationLayout::load(path);
    auto withFov=beforeWes;
    const float newFov=withFov.wesOverrides["fov"]==63?61.f:63.f;
    withFov.wesOverrides["fov"]=newFov;
    auto withWalk=withFov;
    const float newWalk=withWalk.wesOverrides["walk-speed"]==3?2.5f:3.f;
    withWalk.wesOverrides["walk-speed"]=newWalk;
    CHECK(!editor.stageCharacterOverride(true,"not-a-character-property",45,&error)&&!editor.hasDraft());
    CHECK(!editor.stageCharacterOverride(true,"fov",151,&error)&&!editor.hasDraft());
    CHECK(editor.stageCharacterOverride(true,"fov",newFov,&error)&&editor.commit(&error));
    CHECK(editor.stageCharacterOverride(true,"walk-speed",newWalk,&error)&&editor.commit(&error));
    CHECK(StationLayout::load(path)==withWalk);
    CHECK(undo()&&StationLayout::load(path)==withFov);
    CHECK(undo()&&StationLayout::load(path)==beforeWes);
    CHECK(redo()&&StationLayout::load(path)==withFov);
    CHECK(!editor.stageCharacterOverride(false,"fov",63,&error));
    CHECK(editor.stageCharacterOverride(false,"capsule-radius",.3f,&error)&&editor.commit(&error));
    CHECK(StationLayout::load(path).willieOverrides.at("capsule-radius")==.3f);
    CHECK(StationLayout::load(path).wesOverrides.at("fov")==newFov);
    CHECK(editor.stageResetCharacterOverrides(false,&error)&&editor.commit(&error));
    CHECK(StationLayout::load(path).willieOverrides.empty());
    CHECK(undo()&&StationLayout::load(path).willieOverrides.at("capsule-radius")==.3f);
    std::string doorId,triggerId,groupId;
    const auto* door=stationActorPreset("actors/door");
    const auto* trigger=stationActorPreset("actors/trigger");
    CHECK(door&&trigger);
    CHECK(editor.stageActor(*door,glm::vec2(0,-14),&doorId,&error)&&editor.commit(&error));
    CHECK(editor.stageActor(*trigger,glm::vec2(1,-14),&triggerId,&error)&&editor.commit(&error));
    const engine::editor::EditorProjectLayoutEdit resize{.stableId=triggerId.c_str(),.translation={1,1,-14},
        .scale={1.8f,1.1f,1.5f}};
    CHECK(editor.stageBatch({&resize,1},&error)&&editor.commit(&error));
    CHECK(std::get<engine::scene::ActorComponents>(editor.actor(triggerId)->settings).trigger->half.x==1.8f);
    CHECK(editor.stageActorLink(triggerId,"action","door",&error)&&editor.commit(&error));
    CHECK(editor.stageActorLink(triggerId,"target",doorId,&error)&&editor.commit(&error));
    const engine::editor::EditorProjectCommandValue swing{.id="swing",.floatValue=-75.f};
    CHECK(editor.stageActorField(doorId,swing,&error)&&editor.commit(&error));
    const StationActor defaults[]{*editor.actor(doorId),*editor.actor(triggerId)};
    CHECK(editor.stageActorPrefab("prefab/test-door",defaults,glm::vec2(2,2),&groupId,&error)&&editor.commit(&error));
    const auto remounted=StationLayout::load(path);
    const auto moved=std::ranges::find(remounted.actors,groupId,&StationActor::id);
    CHECK(moved!=remounted.actors.end());
    CHECK(std::get<engine::scene::ActorComponents>(moved->settings).hinge->swing==-75);
    CHECK(std::get<engine::scene::ActorComponents>((moved+1)->settings).trigger->target==groupId);
    CHECK(glm::length(((moved+1)->position-moved->position)-(defaults[1].position-defaults[0].position))<.001f);
    CHECK(undo()&&std::ranges::find(editor.draft().actors,groupId,&StationActor::id)==editor.draft().actors.end());
    const auto* point=stationActorPreset("actors/point-light");
    const auto* sphere=stationActorPreset("actors/sphere-trigger");
    const auto* empty=stationActorPreset("actors/empty");
    CHECK(point&&sphere&&empty);
    std::string pointId,sphereId,emptyId;
    CHECK(editor.stageActor(*point,glm::vec2(3,-15),&pointId,&error)&&editor.commit(&error));
    CHECK(editor.stageActorField(pointId,{.id="range",.floatValue=18},&error)&&editor.commit(&error));
    CHECK(editor.stageActor(*sphere,glm::vec2(4,-15),&sphereId,&error)&&editor.commit(&error));
    CHECK(editor.stageActorField(sphereId,{.id="trigger-radius",.floatValue=2.5f},&error)&&editor.commit(&error));
    CHECK(editor.stageActor(*empty,glm::vec2(5,-15),&emptyId,&error)&&editor.commit(&error));
    const auto placed=StationLayout::load(path);
    const auto components=[&](const std::string& id)->const engine::scene::ActorComponents& {
        const auto found=std::ranges::find(placed.actors,id,&StationActor::id);
        CHECK(found!=placed.actors.end());
        return std::get<engine::scene::ActorComponents>(found->settings);
    };
    CHECK(components(sphereId).trigger->radius==2.5f);
    CHECK(std::string_view(engine::scene::actorType(components(emptyId)))=="Actor");
    engine::render::WorldEnvironmentLighting pointLighting;
    pointLighting.pointLights.front().radius=7;
    cyberpunk::environment::applyStationLights(pointLighting,placed.actors);
    CHECK(pointLighting.pointLights.front().radius==7);
    CHECK(pointLighting.pointLights.back().radius==18);
    CHECK(pointLighting.pointLights.back().position[0]==3);
    CHECK(pointLighting.pointLights.back().identity!=0);
    using namespace engine::render::gltf::scene;
    using engine::collision::CollisionWorld;
    const auto addActor=[&](std::string_view presetId,glm::vec2 xz) {
        const auto* preset=stationActorPreset(presetId);
        CHECK(preset);
        std::string id;
        CHECK(editor.stageActor(*preset,xz,&id,&error)&&editor.commit(&error));
        return id;
    };
    constexpr std::array<std::string_view,5> shapes{
        "primitive/cube","primitive/sphere","primitive/cylinder","primitive/cone","primitive/plane"
    };
    std::array<std::uint64_t,shapes.size()> shapeGenerations{};
    for(std::size_t i=0;i<shapes.size();++i) {
        const auto shape=primitiveSceneAsset(shapes[i]);
        CHECK(shape&&shape->stats.vertexCount>=6&&shape->primitives.front().boundsValid);
        CHECK(shape->generation!=0&&std::ranges::find(shapeGenerations,shape->generation)==shapeGenerations.end());
        shapeGenerations[i]=shape->generation;
        CHECK(primitiveSceneAsset(shapes[i])->generation==shape->generation);
        GltfScenePose pose;
        CHECK(sampleGltfScenePose(shape,0,kBindPoseClip,pose,&error));
        GltfSceneViewFamily views;
        GltfSceneDrawOptions options;
        options.surfaceWidth=320;
        options.surfaceHeight=180;
        std::size_t object;
        CHECK(views.collect(shape,pose,options.instanceTransform,object,&error));
        GltfSceneViewRequest request{object,options};
        std::size_t view;
        CHECK(views.planView({&request,1},view,&error));
        const auto id=addActor(shapes[i],{-2+float(i)*2,-25});
        if(i==0) CHECK(editor.stageActorField(id,{.id="collision-half-height",.floatValue=1.25f},&error)&&editor.commit(&error));
    }
    CHECK(!primitiveSceneAsset("primitive/missing"));
    const auto spotId=addActor("actors/spot-light",{4,-24});
    CHECK(editor.stageActorField(spotId,{.id="inner-cone",.floatValue=22.f},&error)&&editor.commit(&error));
    CHECK(!editor.stageActorField(spotId,{.id="outer-cone",.floatValue=5.f},&error)&&!editor.hasDraft());
    const auto stripId=addActor("station/rect-light",{-2,-24});
    CHECK(editor.stageActorField(stripId,{.id="height",.floatValue=.055f},&error)&&editor.commit(&error));
    CHECK(!editor.stageActorField(stripId,{.id="width",.floatValue=.001f},&error)&&!editor.hasDraft());
    addActor("actors/directional-light",{5,-24});
    addActor("actors/sky-light",{6,-24});
    const auto audioVolume=addActor("actors/audio-volume",{3,-23});
    CHECK(editor.stageActorField(audioVolume,{.id="ambient-gain",.floatValue=.25f},&error)&&editor.commit(&error));
    const auto postProcess=addActor("actors/post-process-volume",{3,-23});
    CHECK(editor.stageActorField(postProcess,{.id="exposure-compensation",.floatValue=-1.f},&error)&&editor.commit(&error));
    addActor("actors/local-fog",{3,-23});
    const auto rail=addActor("station/rail-camera",{4,-26});
    const auto aim=addActor("actors/camera-target",{3,-24});
    const auto railEnd=addActor("actors/rail-end",{7,-26});
    CHECK(editor.stageActorLink(rail,"look-at",aim,&error)&&editor.commit(&error));
    CHECK(editor.stageActorLink(rail,"rail-end",railEnd,&error)&&editor.commit(&error));
    const auto zone=addActor("actors/camera-zone",{-3,-22});
    CHECK(editor.stageActorLink(zone,"target",rail,&error)&&editor.commit(&error));
    const auto pawn=addActor("actors/pawn",{-3,-22});
    CHECK(editor.stageActorField(pawn,{.id="pawn-auto-possess",.booleanValue=true},&error)&&editor.commit(&error));
    const auto character=addActor("actors/willie-character",{-5,-24});
    CHECK(editor.stageActorField(character,{.id="character-height",.floatValue=.85f},&error)&&editor.commit(&error));
    addActor("actors/wes-character",{-6,-24});
    const auto qualified=StationLayout::load(path);
    CHECK(StationLayout::parse(qualified.json())==qualified);
    CHECK(qualified.actors.size()>24);
    const auto stationActor=[&](std::string_view id)->const StationActor& {
        const auto found=std::ranges::find(qualified.actors,id,&StationActor::id);
        CHECK(found!=qualified.actors.end());
        return *found;
    };
    CHECK(std::get<StationAreaLight>(stationActor(stripId).settings).height==.055f);
    const auto view=stationCameraView(stationActor(rail),qualified.actors,3);
    CHECK(view.position==stationActor(railEnd).position);
    CHECK(glm::dot(view.forward,glm::normalize(stationActor(aim).position-view.position))>.999f);
    CHECK(stationEnvironmentAt(qualified.actors,{3,1,-23},engine::scene::EnvironmentVolumeMode::Audio)->ambientGain==.25f);
    CHECK(stationEnvironmentAt(qualified.actors,{3,1,-23},engine::scene::EnvironmentVolumeMode::Exposure)->exposure==-1.f);
    engine::render::WorldEnvironmentLighting authoredLighting;
    cyberpunk::environment::applyStationLights(authoredLighting,qualified.actors);
    const auto spot=std::ranges::find_if(authoredLighting.pointLights,[](const auto& source){return source.source.cone;});
    CHECK(spot!=authoredLighting.pointLights.end()&&spot->source.innerAngle==22.f);
    CHECK(authoredLighting.sunDirection[1]>.8f&&authoredLighting.ambientRadiance[2]==.25f);
    CollisionWorld placementWorld;
    StationActorRuntime actors;
    actors.bind(qualified.actors,placementWorld,pawn);
    std::optional<engine::collision::Hit> hit;
    CHECK(placementWorld.rayCast({-2,4,-25},{0,-6,0},hit,{},&error)&&hit&&std::abs(hit->point.y-2.5f)<.005f);
    CHECK(placementWorld.rayCast({-5,3,-24},{0,-4,0},hit,{},&error)&&hit&&std::abs(hit->point.y-1.7f)<.005f);
    CHECK(placementWorld.rayCast({-3,3,-22},{0,-3,0},hit,{},&error)&&!hit);
    CHECK(editor.stageRemove(railEnd.c_str(),&error)&&editor.commit(&error));
    CHECK(std::get<StationCamera>(editor.actor(rail)->settings).railEnd.empty());
    using Terrain=engine::scene::LandscapeTerrain;
    using BrushTool=engine::scene::LandscapeTool;
    using StrokePhase=engine::editor::EditorLandscapeStrokePhase;
    using engine::editor::EditorLandscapeStroke;
    auto terrain=Terrain::make(11,17,{15.5f,.45f,-22},.5f);
    const glm::vec2 center{18,-18};
    const auto flat=terrain.heightAt(center);
    CHECK(flat && *flat==.45f);
    rejects([] { (void)Terrain::make(130,16,{},1); });
    CHECK(editor.stageLandscape(terrain,&error)&&editor.onlyLandscapeChanged()&&editor.commit(&error));
    const glm::vec3 look(center.x,0,center.y);
    const auto plan=glm::ortho(-8.f,8.f,-8.f,8.f,.1f,50.f)*
        glm::lookAt(look+glm::vec3(0,20,0),look,glm::vec3(0,0,-1));
    editor.project(plan,700,420);
    EditorLandscapeStroke brush{.phase=StrokePhase::Begin,.pixel={350,210,700,420},.brush={BrushTool::Raise,2,.8f}};
    CHECK(editor.previewLandscapeStroke(brush,&error));
    CHECK(editor.draft().landscape->heightAt(center).value()>.9f);
    CHECK(StationLayout::load(path).landscape->heightAt(center)==flat);
    brush.phase=StrokePhase::Move;
    brush.pixel.x=370;
    CHECK(editor.previewLandscapeStroke(brush,&error));
    editor.endLandscapeStroke();
    CHECK(editor.onlyLandscapeChanged()&&editor.commit(&error));
    auto sculpted=editor.draft().landscape;
    CHECK(StationLayout::load(path).landscape==sculpted);
    CHECK(undo()&&editor.draft().landscape->heightAt(center)==flat);
    CHECK(editor.stageHistory(true,&error)&&editor.commit(&error)&&editor.draft().landscape==sculpted);

    brush.phase=StrokePhase::Begin;brush.pixel.x=350;brush.brush={BrushTool::Gravel,2,.7f};
    CHECK(!editor.previewLandscapeStroke(brush,&error)&&!editor.hasDraft());
    CHECK(!StationLayout::load(path).landscape->hasPaintMaterial);
    const auto blockout=makeLandscapeSceneAsset(*sculpted);
    const auto plane=primitiveSceneAsset("primitive/plane");
    CHECK(!blockout->materials.front().hasBaseColorMap);
    CHECK(blockout->materials.front().baseColorFactor==plane->materials.front().baseColorFactor);
    const std::array firstDab{center};
    const std::array paintStrokes{engine::editor::EditorLandscapePlanStroke{brush.brush,firstDab}};
    CHECK(!editor.stageLandscapePlan({.strokes=paintStrokes},&error)&&!editor.hasDraft());
    auto legacy=editor.draft().json();
    legacy["landscape"].erase("material");
    CHECK(StationLayout::parse(legacy).landscape->hasPaintMaterial);
    sculpted->hasPaintMaterial=true;
    CHECK(editor.stageLandscape(sculpted,&error)&&editor.commit(&error));
    CHECK(editor.previewLandscapeStroke(brush,&error));
    CHECK(editor.draft().landscape->gravelAt(center)>.69f);
    editor.cancelLandscapeStroke();
    CHECK(!editor.hasDraft()&&editor.draft().landscape==sculpted);
    CHECK(editor.previewLandscapeStroke(brush,&error));
    editor.endLandscapeStroke();
    CHECK(editor.commit(&error));
    const auto painted=StationLayout::load(path).landscape;
    CHECK(painted&&painted->gravelAt(center)>.69f && painted->heightAt(center)==sculpted->heightAt(center));
    CHECK(painted->gravelAt(glm::vec2(15.5f,-22))==0);

    brush.brush={BrushTool::Lower,2,.3f};
    CHECK(editor.previewLandscapeStroke(brush,&error));
    CHECK(editor.draft().landscape->heightAt(center).value()<painted->heightAt(center).value()-.29f);
    CHECK(editor.draft().landscape->gravel==painted->gravel);
    editor.cancelLandscapeStroke();
    CHECK(editor.draft().landscape==painted);
    brush.brush={BrushTool::Sand,2,1};
    CHECK(editor.previewLandscapeStroke(brush,&error));
    CHECK(editor.draft().landscape->gravelAt(center)==0);
    CHECK(editor.draft().landscape->heights==painted->heights);
    editor.cancelLandscapeStroke();
    CHECK(StationLayout::load(path).landscape==painted);

    const auto geometry=makeLandscapeSceneAsset(*painted);
    auto colored=*painted;
    colored.surface={{196,181,160},{160,153,146},.92f};
    const auto coloredGeometry=makeLandscapeSceneAsset(colored);
    CHECK(coloredGeometry->materials.front().roughnessFactor==.92f);
    CHECK(coloredGeometry->materials.front().baseColor.rgba!=geometry->materials.front().baseColor.rgba);
    const auto beforeColor=editor.draft();
    CHECK(editor.stageLandscape(colored,&error)&&editor.commit(&error));
    const auto reloadedColor=StationLayout::load(path).landscape;
    CHECK(reloadedColor==colored&&reloadedColor->heights==painted->heights&&reloadedColor->gravel==painted->gravel);
    CHECK(undo()&&editor.draft()==beforeColor);
    auto invalidColor=beforeColor.json();
    invalidColor["landscape"]["surface"]={{"sand_rgb",{256,1,1}},{"gravel_rgb",{1,1,1}},{"roughness",.92}};
    rejects([&]{ (void)StationLayout::parse(invalidColor); });
    auto custom=*painted;
    custom.surface.custom=true;
    custom.surface.layers[0].name="Paving";
    custom.surface.layers[1].name="Gravel";
    custom.surface.layers[0].color={255,255,255};
    constexpr int pixels=engine::scene::LandscapePaintLayer::tileSize*engine::scene::LandscapePaintLayer::tileSize;
    custom.surface.layers[0].albedo.assign(3*pixels,220);
    custom.surface.layers[0].relief.assign(pixels,255);
    custom.surface.layers[1].relief.assign(pixels,0);
    const auto weighted=makeLandscapeSceneAsset(custom);
    custom.surface.blend=engine::scene::LandscapeBlend::Height;
    CHECK(makeLandscapeSceneAsset(custom)->materials.front().baseColor.rgba!=weighted->materials.front().baseColor.rgba);
    CHECK(editor.stageLandscape(custom,&error)&&editor.commit(&error));
    CHECK(StationLayout::load(path).landscape==custom);
    CHECK(undo()&&editor.draft()==beforeColor);
    auto softened=custom;
    std::ranges::fill(softened.gravel,std::uint8_t(0));
    softened.gravel[softened.gravel.size()/2]=255;
    const auto midpoint=glm::vec2(softened.origin.x,softened.origin.z)+
        glm::vec2(softened.columns/2,softened.rows/2)*softened.spacing;
    CHECK(softened.dab(midpoint,{BrushTool::SmoothWeights,2,1},0));
    CHECK(softened.gravelAt(midpoint)<1&&softened.heights==custom.heights);
    std::cout<<"PASS custom Landscape tiles and height blend survive a saved paint edit\n";
    std::cout<<"PASS Landscape albedo and roughness render and survive save, reload and undo\n";
    auto project=engine::scene::LandscapeTerrain::make(9,9,{-4,0,-4},1);
    project.hasPaintMaterial=true;
    auto& projectPaint=project.projectPaint.emplace(engine::scene::LandscapeProjectPaint::make(129,129));
    projectPaint.recipe="outskirt-terrain";
    projectPaint.layers.front().material="outskirt/loose-sand";
    constexpr std::array targets{"cracked-ground","gravel","sandy-soil","forecourt-soil","asphalt","fractured-asphalt","asphalt-patches"};
    for(std::size_t i=0;i<targets.size();++i)
        projectPaint.layers.push_back({.id=targets[i],.name=targets[i],.material="outskirt/"+std::string(targets[i]),
            .overlay=i>=3,.weights=std::vector<std::uint8_t>(129*129)});
    const auto lastBrush=engine::scene::landscapeTargetTool(BrushTool::ProjectPaint,7);
    CHECK(project.dab({-2,-2},{lastBrush,.75f,1},0));
    CHECK(project.projectWeightAt(6,{-2,-2})==1);
    CHECK(project.dab({-2,-2},{engine::scene::landscapeTargetTool(BrushTool::ProjectErase,7),.75f,1},0));
    CHECK(project.projectWeightAt(6,{-2,-2})==0);
    CHECK(project.dab({-2,-2},{BrushTool::PaintLayerOne,1.5f,1},0));
    CHECK(project.dab({2,2},{BrushTool::PaintLayerTwo,1.5f,1},0));
    CHECK(project.projectWeightAt(0,{-2,-2})==1&&project.projectWeightAt(1,{2,2})==1);
    CHECK(project.projectWeightAt(0,{2,2})==0&&project.projectWeightAt(1,{-2,-2})==0);
    CHECK(editor.stageLandscape(project,&error)&&editor.commit(&error));
    CHECK(StationLayout::load(path).landscape==project);
    CHECK(undo()&&editor.draft()==beforeColor);
    auto invalidProject=editor.draft();
    invalidProject.landscape=project;
    auto badWeights=invalidProject.json();
    badWeights["landscape"]["project_paint"]["layers"][1]["coverage"]="zz";
    auto legacyProject=invalidProject.json();
    legacyProject["landscape"]["project_paint"]={{"active",true},{"materials",{"outskirt/loose-sand","outskirt/cracked-ground","outskirt/gravel"}},
        {"weights",{std::vector<std::uint8_t>(81,34),std::vector<std::uint8_t>(81,14)}},{"blend","microblend"}};
    const auto migrated=StationLayout::parse(legacyProject);
    CHECK(migrated.landscape->projectPaint->layers.size()==3);
    CHECK(migrated.landscape->projectPaint->layers[1].weights[5]==34);
    CHECK(migrated.landscape->projectPaint->layers[1].blend==engine::scene::LandscapeBlend::Height);
    rejects([&]{ (void)StationLayout::parse(badWeights); });

    engine::render::WorldLayerMaterialSet source;
    source.identity="landscape-project-test";
    const auto texture=[&](const char* id,bool srgb,std::vector<std::uint8_t> rgba) {
        source.textures.push_back({id,srgb,{{1,1,std::move(rgba)}}});
    };
    texture("normal",false,{128,128,255,255});
    texture("rough-sand",false,{213,213,213,255});
    texture("rough-soil",false,{160,160,160,255});
    texture("rough-gravel",false,{95,95,95,255});
    texture("sand",true,{220,140,80,255});
    texture("soil",true,{50,180,40,255});
    texture("gravel",true,{25,60,230,255});
    auto& sourceMaterial=source.materials.emplace_back();
    sourceMaterial.terrain=true;
    for(unsigned i=0;i<3;++i) {
        auto& layer=sourceMaterial.layers.emplace_back();
        layer.textures={0,4+i,1+i,0};
        layer.metalnessRemap={0,1,1,0};
    }
    const auto backing=std::make_shared<const engine::render::WorldLayerMaterialSet>(std::move(source));
    const LandscapeProjectMaterialSource assignments{backing,0,{0,1,2,0,0,0,0,0},123};
    const auto layered=makeLandscapeSceneAsset(project,&assignments);
    CHECK(layered->materials.front().layeredMaterialIndex==1&&!layered->materials.front().hasBaseColorMap);
    CHECK(engine::render::packWorldLayerMaterialSet(*layered->layeredMaterials).sharedTextureBytes>0);
    CHECK(layered->layeredMaterials->materials.front().layers.size()==8);
    const auto& masks=layered->layeredMaterials->materials.front().masks;
    CHECK(masks.high.size()==4);
    CHECK(std::ranges::any_of(masks.high,[](const auto& tile){return tile.layers==1;}));
    const auto sample=[&](const auto& asset,int x,int z) {
        const auto& v=asset.primitives.front().vertices[z*project.columns+x];
        return engine::render::sampleWorldLayerMaterial(*asset.layeredMaterials,1,{v.u,v.v},
            {v.x,v.y,v.z},{v.nx,v.ny,v.nz},{1,0,0,-1});
    };
    const auto sand=sample(*layered,4,4);
    const auto soil=sample(*layered,2,2);
    const auto gravelLayer=sample(*layered,6,6);
    CHECK(sand.color.r>sand.color.g&&soil.color.g>soil.color.r&&gravelLayer.color.b>gravelLayer.color.r);
    CHECK(sand.roughness>soil.roughness&&soil.roughness>gravelLayer.roughness);
    const auto originalWeights=projectPaint.layers[2].weights;
    projectPaint.layers[2].material="outskirt/cracked-ground";
    const LandscapeProjectMaterialSource reassigned{backing,0,{0,1,1,0,0,0,0,0},123};
    const auto swapped=makeLandscapeSceneAsset(project,&reassigned);
    CHECK(swapped->layeredMaterials->materials[0].masks.atlas==layered->layeredMaterials->materials[0].masks.atlas);
    CHECK(sample(*swapped,6,6).color.g>sample(*swapped,6,6).color.b);
    CHECK(projectPaint.layers[2].weights==originalWeights&&std::ranges::all_of(project.heights,[](float h){return h==0;}));
    CHECK(swapped->primitives.front().geometryKey==layered->primitives.front().geometryKey);
    CHECK(project.dab({-2,-2},{lastBrush,.75f,1},0));
    CHECK(project.projectWeightAt(6,{-2,-2})==1&&project.projectWeightAt(0,{-2,-2})==1);
    CHECK(project.dab({-2,-2},{engine::scene::landscapeTargetTool(BrushTool::ProjectErase,7),.75f,1},0));
    CHECK(project.projectWeightAt(0,{-2,-2})==1);
    CHECK(project.dab({2,2},{BrushTool::EraseLayerTwo,1.5f,1},0));
    CHECK(project.projectWeightAt(1,{2,2})==0&&project.projectWeightAt(0,{-2,-2})==1);
    std::cout<<"PASS project Landscape coverage, full surface evaluation, swap and reload\n";
    const auto unpainted=makeLandscapeSceneAsset(*sculpted);
    CHECK(geometry->generation!=0 && geometry->generation!=unpainted->generation);
    CHECK(geometry->materials.front().baseColor.rgba!=unpainted->materials.front().baseColor.rgba);
    CHECK(geometry->primitives.front().triangleCount==320);
    CollisionWorld ground;
    std::vector<glm::vec3> vertices;
    for(const auto& v:geometry->primitives.front().vertices) vertices.emplace_back(v.x,v.y,v.z);
    engine::collision::ColliderId groundId;
    CHECK(ground.addTriangleMesh({},vertices,geometry->primitives.front().indices,groundId,&error));
    CHECK(ground.rayCast({center.x,5,center.y},{0,-9,0},hit,{},&error)&&hit);
    CHECK(std::abs(hit->point.y-painted->heightAt(center).value())<.001f);
    CHECK(ground.rayCast({center.x+.12f,5,center.y+.14f},{0,-9,0},hit,{},&error)&&hit);
    CHECK(std::abs(hit->point.y-painted->heightAt(center+glm::vec2(.12f,.14f)).value())<.001f);
    CHECK(!painted->hit({0,5,0},{0,-5,0}));
    auto smoothing=*painted;
    const auto peak=smoothing.heightAt(center).value();
    CHECK(smoothing.dab(center,{BrushTool::Smooth,2,1},0));
    CHECK(smoothing.heightAt(center).value()<=peak);
    CHECK(smoothing.dab(center,{BrushTool::Flatten,2,1},.45f)&&std::abs(smoothing.heightAt(center).value()-.45f)<.001f);

    using engine::editor::EditorSceneAssetDrop;
    const std::array landscapePixels{EditorSceneAssetDrop{350,210,700,420},
        EditorSceneAssetDrop{437.5f,210,700,420}};
    std::array<glm::vec2,2> landscapePoints;
    for(std::size_t i=0;i<landscapePixels.size();++i) {
        const auto segment=editor.viewportSegment(landscapePixels[i]);
        CHECK(segment);
        const auto hit=painted->hit(segment->first,segment->second);
        CHECK(hit);
        landscapePoints[i]={hit->x,hit->z};
    }
    const auto savedLandscape=editor.draft();
    const engine::scene::LandscapeBrush testBrush{BrushTool::Flatten,2,.6f};
    EditorLandscapeStroke manual{StrokePhase::Begin,landscapePixels[0],testBrush};
    CHECK(editor.previewLandscapeStroke(manual,&error));
    manual.phase=StrokePhase::Move;
    manual.pixel=landscapePixels[1];
    CHECK(editor.previewLandscapeStroke(manual,&error));
    const auto manualTerrain=editor.draft().landscape;
    CHECK(manualTerrain!=painted);
    editor.cancelLandscapeStroke();
    const std::array authoredStrokes{engine::editor::EditorLandscapePlanStroke{testBrush,landscapePoints}};
    const engine::editor::EditorLandscapePlan brushPlan{.strokes=authoredStrokes};
    CHECK(editor.stageLandscapePlan(brushPlan,&error));
    const auto plannedTerrain=editor.draft().landscape;
    CHECK(plannedTerrain&&plannedTerrain->gravel==manualTerrain->gravel);
    for(std::size_t i=0;i<plannedTerrain->heights.size();++i)
        CHECK(std::abs(plannedTerrain->heights[i]-manualTerrain->heights[i])<.0001f);
    CHECK(editor.commit(&error)&&StationLayout::load(path).landscape==plannedTerrain);
    CHECK(undo()&&editor.draft()==savedLandscape);
    const std::array outside{glm::vec2(200,200)};
    const std::array invalidStrokes{authoredStrokes.front(),
        engine::editor::EditorLandscapePlanStroke{testBrush,outside}};
    CHECK(!editor.stageLandscapePlan({.strokes=invalidStrokes},&error));
    CHECK(editor.draft()==savedLandscape&&StationLayout::load(path)==savedLandscape);
    std::cout<<"PASS headless and viewport Landscape strokes agree, reject partial plans and share undo\n";
    CHECK(editor.stageLandscape({},&error)&&editor.commit(&error));
    CHECK(!StationLayout::load(path).landscape);
    CHECK(undo()&&editor.draft().landscape==painted);
    using engine::editor::EditorFoliageStroke;
    using engine::editor::EditorFoliageTool;
    const auto beforeFoliage=editor.draft();
    CHECK(beforeFoliage.foliageCount()==0);
    EditorFoliageStroke foliage{.phase=StrokePhase::Begin,.pixel={350,210,700,420},
        .brush={.tool=EditorFoliageTool::Single,.assets={stationDesertScrubAssetId},
                .radius=2,.density=.7f,.minimumScale=.8f,.maximumScale=.8f,
                .landscape=false,.ground=true,.randomYaw=false}};
    CHECK(!editor.previewFoliageStroke(foliage,{},&error));
    CHECK(!editor.hasDraft());
    foliage.brush.landscape=true;
    foliage.brush.ground=false;
    CHECK(editor.previewFoliageStroke(foliage,{},&error));
    CHECK(editor.draft().foliageCount()==1 && StationLayout::load(path)==beforeFoliage);
    const auto instance=editor.draft().props.back();
    CHECK(instance.foliage && instance.foliage->scale==.8f && instance.foliage->yaw==0);
    CHECK(instance.propKind==StationPropKind::DesertScrub &&
        std::abs(editor.draft().propHeight(instance)-painted->heightAt(instance.position).value()-.02f)<.001f);
    foliage.phase=StrokePhase::Move;
    foliage.pixel.x=390;
    CHECK(editor.previewFoliageStroke(foliage,{},&error)&&editor.draft().foliageCount()==1);
    editor.cancelFoliageStroke();
    CHECK(!editor.hasDraft() && StationLayout::load(path)==beforeFoliage);
    foliage.phase=StrokePhase::Begin;
    foliage.pixel.x=350;
    CHECK(editor.previewFoliageStroke(foliage,{},&error));
    editor.endFoliageStroke();
    CHECK(editor.onlyPropsChanged() && editor.commit(&error));
    auto savedFoliage=editor.draft();
    CHECK(StationLayout::load(path)==savedFoliage);
    CHECK(undo()&&editor.draft()==beforeFoliage);
    CHECK(redo()&&editor.draft()==savedFoliage);

    foliage.brush.tool=EditorFoliageTool::Paint;
    foliage.brush.assets={stationDesertStoneAssetId};
    foliage.brush.radius=3;
    foliage.brush.density=2;
    foliage.brush.randomYaw=true;
    CHECK(editor.previewFoliageStroke(foliage,{},&error));
    foliage.phase=StrokePhase::Move;
    foliage.pixel.y=266;
    CHECK(editor.previewFoliageStroke(foliage,{},&error));
    editor.endFoliageStroke();
    CHECK(editor.draft().foliageCount()>2 && editor.commit(&error));
    savedFoliage=editor.draft();

    foliage.phase=StrokePhase::Begin;
    foliage.pixel.y=210;
    foliage.brush.tool=EditorFoliageTool::Erase;
    foliage.brush.radius=12;
    foliage.brush.assets={stationDesertScrubAssetId};
    CHECK(editor.previewFoliageStroke(foliage,{},&error));
    editor.endFoliageStroke();
    CHECK(editor.commit(&error) && editor.draft().foliageCount()+1==savedFoliage.foliageCount());
    CHECK(std::ranges::all_of(beforeFoliage.props,[&](const auto& authored) {
        return std::ranges::find(editor.draft().props,authored)!=editor.draft().props.end();
    }));
    CHECK(undo()&&StationLayout::load(path)==savedFoliage);
    std::cout<<"PASS foliage paint, surface filters, scale, terrain grounding, erase, undo and reopen\\n";

    using namespace engine::editor;
    const auto beforeBlockout=editor.draft();
    const glm::vec3 blockoutLook{4,0,-24};
    const auto blockoutPlan=glm::ortho(-8.f,8.f,-8.f,8.f,.1f,50.f)*
        glm::lookAt(blockoutLook+glm::vec3(0,20,0),blockoutLook,glm::vec3(0,0,-1));
    editor.project(blockoutPlan,700,420);
    const auto pixel=[&](glm::vec2 point) {
        const auto projected=blockoutPlan*glm::vec4(point.x,0,point.y,1);
        return EditorSceneAssetDrop{(projected.x*.5f+.5f)*700,(.5f-projected.y*.5f)*420,700,420};
    };
    EditorModelingStroke rampStroke{.phase=StrokePhase::Begin,.pixel=pixel({3.25f,-24.75f}),
        .brush={.shape=EditorModelingShape::Ramp,.grid=.5f,.base=.05f,.height=1.2f}};
    auto dragRamp=[&] {
        rampStroke.phase=StrokePhase::Begin;
        rampStroke.pixel=pixel({3.25f,-24.75f});
        CHECK(editor.previewModeling(rampStroke,&error));
        rampStroke.phase=StrokePhase::Move;
        rampStroke.pixel=pixel({4.75f,-21.25f});
        CHECK(editor.previewModeling(rampStroke,&error));
        CHECK(!editor.hasDraft()&&StationLayout::load(path)==beforeBlockout);
    };
    dragRamp();
    editor.clearModeling(true);
    CHECK(!editor.finishModeling(&created,&error));
    dragRamp();
    CHECK(editor.finishModeling(&created,&error)&&editor.onlyActorsChanged()&&editor.commit(&error));
    const auto rampId=created;
    const auto ramp=*editor.actor(rampId);
    CHECK(isStationBlockoutActor(ramp)&&ramp.folder.empty()&&ramp.position==glm::vec3(4,.05f,-23));
    const auto rampMesh=std::get<engine::scene::ActorComponents>(ramp.settings).mesh.value();
    CHECK(rampMesh.asset=="primitive/ramp"&&rampMesh.half==glm::vec3(1,.6f,2)&&rampMesh.yaw==0);
    CHECK(StationLayout::load(path)==editor.draft());
    CHECK(undo()&&!editor.actor(rampId));
    CHECK(redo()&&*editor.actor(rampId)==ramp);

    EditorModelingStroke roadStroke{.phase=StrokePhase::Begin,.pixel=pixel({3.25f,-26.75f}),
        .brush={.shape=EditorModelingShape::Road,.grid=.5f,.base=.05f,.height=.15f,.solid=false}};
    CHECK(editor.previewModeling(roadStroke,&error));
    roadStroke.phase=StrokePhase::Move;
    roadStroke.pixel=pixel({4.75f,-25.25f});
    CHECK(editor.previewModeling(roadStroke,&error));
    CHECK(editor.finishModeling(&created,&error)&&editor.commit(&error));
    const auto road=*editor.actor(created);
    CHECK(isStationBlockoutActor(road)&&!std::get<engine::scene::ActorComponents>(road.settings).mesh->solid);
    CHECK(StationLayout::load(path)==editor.draft());

    using engine::collision::CharacterId;
    using engine::collision::CharacterState;
    using engine::collision::ColliderId;
    CollisionWorld blockoutWorld;
    ColliderId blockoutGround;
    CHECK(blockoutWorld.addBox({.position={4,-.2f,-24}},{6,.2f,6},blockoutGround,&error));
    StationActorRuntime blockoutActors;
    blockoutActors.bind(std::array{ramp,road},blockoutWorld);
    CHECK(blockoutWorld.colliderCount()==2);
    CHECK(blockoutWorld.rayCast({4,3,-23},{0,-4,0},hit,{},&error)&&hit&&std::abs(hit->point.y-.65f)<.005f);
    CHECK(blockoutWorld.rayCast({4,3,-21.5f},{0,-4,0},hit,{},&error)&&hit&&std::abs(hit->point.y-1.1f)<.005f);
    CharacterId walker;
    CharacterState walking;
    CHECK(blockoutWorld.createCharacter({},{4,.903f,-26},walker,&error));
    for(int step=0;step<120;++step)
        CHECK(blockoutWorld.stepCharacter(walker,{.move={0,1}},walking,&error));
    CHECK(walking.center.z>-22.8f && walking.center.y>1.4f);
    std::vector<ColliderId> replacement;
    CHECK(StationActorRuntime::prepareBlockout(std::array{road},blockoutWorld,replacement,&error));
    CHECK(replacement.empty()&&blockoutWorld.colliderCount()==2);
    blockoutActors.replaceBlockout(blockoutWorld,std::move(replacement));
    CHECK(blockoutWorld.colliderCount()==1);
    std::cout<<"PASS modeling grid, saved blockout actors, cancellation, undo/redo and walkable ramp\\n";

    using engine::render::gltf::scene::PaintMeshView;
    using engine::render::gltf::scene::PaintSurfaceHit;
    using engine::render::gltf::scene::appendPaintGeometry;
    using engine::render::gltf::scene::makePaintStamp;
    using engine::render::gltf::scene::pickPaintSurface;
    using engine::render::gltf::scene::primitiveSceneAsset;
    using engine::scene::MeshPaintPigment;
    const auto cube=primitiveSceneAsset("primitive/cube");
    const std::array identity{glm::mat4(1)};
    const auto roadTransform=glm::translate(glm::mat4(1),road.position)*
        glm::scale(glm::mat4(1),glm::vec3(2,.15f,2));
    const PaintMeshView roadSurface{cube.get(),identity,roadTransform,{}};
    const auto paintHit=pickPaintSurface(roadSurface,{4,5,-26},{4,-1,-26});
    CHECK(paintHit&&glm::distance(paintHit->position,glm::vec3(4,.2f,-26))<.002f);
    const auto wallHit=pickPaintSurface(roadSurface,{5.5f,.1f,-26},{3,.1f,-26});
    CHECK(wallHit&&wallHit->normal.x>.99f);
    using cyberpunk::field::presentation::stationMeshLanding;
    const glm::vec3 aboveShelf{4.117f,5,-26.062f};
    const auto shelf=pickPaintSurface(roadSurface,aboveShelf,aboveShelf-glm::vec3(0,6,0));
    CHECK(shelf&&stationMeshLanding(aboveShelf,&*shelf,glm::vec3(4,0,-26))==shelf->position);
    CHECK(std::abs(shelf->position.x-aboveShelf.x)<.0001f);
    CHECK(!stationMeshLanding({5.5f,.1f,-26},&*wallHit,glm::vec3(3,0,-26)));
    const auto underside=pickPaintSurface(roadSurface,{4,-1,-26},{4,1,-26});
    CHECK(underside&&!stationMeshLanding({4,-1,-26},&*underside,std::nullopt));
    const glm::vec3 mound{4,.5f,-26};
    CHECK(stationMeshLanding(aboveShelf,&*shelf,mound)==mound);
    using cyberpunk::field::presentation::stationSnapPosition;
    const auto from=cyberpunk::field::presentation::stationSnapStart({3,1,-27},{5,2,-25});
    CHECK(glm::distance(from,glm::vec3(4,1.001f,-26))<.00001f);
    const glm::vec3 pivot{4.05f,1.3f,-26.1f};
    const auto snapped=stationSnapPosition(pivot,1,from,&*shelf,false,glm::vec3(4,0,-26));
    CHECK(snapped&&glm::distance(*snapped,glm::vec3(pivot.x,.5f,pivot.z))<.0001f);
    CHECK(!stationSnapPosition(pivot,1,from,&*shelf,true,glm::vec3(4,0,-26)));
    auto steep=*shelf;
    steep.position={from.x,.2f,from.z};
    steep.normal=glm::normalize(glm::vec3(1,1,0));
    CHECK(!stationSnapPosition(pivot,1,from,&steep,false,glm::vec3(4,0,-26)));
    CHECK(!stationSnapPosition(pivot,1,from,nullptr,false,std::nullopt));
    const auto terrainSnap=stationSnapPosition(pivot,1,from,&*shelf,true,mound);
    CHECK(terrainSnap&&std::abs(terrainSnap->y-.8f)<.0001f);
    CHECK(stationSnapPosition(*snapped,shelf->position.y,from,&*shelf,false,std::nullopt)==snapped);
    CHECK(stationMeshLanding(aboveShelf,nullptr,mound)==mound);
    CHECK(!pickPaintSurface(roadSurface,{6,5,-26},{6,-1,-26}));
    {
        using namespace cyberpunk::field::presentation;
        const StationImport carton{cube, {-.5f,0,-.5f}, {.5f,1,.5f}};
        engine::scene::StaticMesh item;
        item.scale=.4f;
        item.yaw=25;
        const auto review=[&](float x,float bottom) {
            std::array<glm::vec3,8> rim{};
            const auto box=stationMeshExtents(carton,item,{x,bottom,-26},&rim);
            CHECK(box);
            const auto center=stationSnapStart(box->first,box->second);
            const auto top=pickPaintSurface(roadSurface,center,{x,-1,-26});
            CHECK(top);
            engine::editor::ScenePlacementCheck placement;
            cyberpunk::editor::checkStationRim(rim,top->position,box->first.y,roadSurface,placement);
            auto lower=roadSurface;
            lower.placement[3].y-=.5f;
            engine::editor::ScenePlacementCheck below;
            cyberpunk::editor::checkStationRim(rim,top->position,box->first.y,lower,below);
            CHECK(below.samples==placement.samples&&!below.supported);
            return placement;
        };
        const auto seated=review(4,.2f);
        CHECK(seated.gap==0.f&&seated.samples>=8&&seated.supported==seated.samples);
        const auto floating=review(4,.41f);
        CHECK(floating.gap&&std::abs(*floating.gap-.21f)<.0001f&&floating.supported==floating.samples);
        const auto overhang=review(4.94f,.2f);
        CHECK(overhang.gap==0.f&&overhang.supported>0&&overhang.supported<overhang.samples);
        StationActor swinging;
        engine::scene::ActorComponents parts;
        parts.mesh=engine::scene::StaticMesh{};
        parts.mesh->half={.5f,1,.02f};
        parts.hinge=engine::scene::Hinge{};
        parts.hinge->swing=90;
        swinging.settings=parts;
        using cyberpunk::editor::stationDoorCrosses;
        CHECK(stationDoorCrosses(swinging,{.54f,0,-.58f},{.58f,.2f,-.54f}));
        CHECK(!stationDoorCrosses(swinging,{.54f,0,.54f},{.58f,.2f,.58f}));
        CHECK(!stationDoorCrosses(swinging,{.54f,2.1f,-.58f},{.58f,2.2f,-.54f}));
        parts.hinge->swing=-90;
        swinging.settings=parts;
        CHECK(stationDoorCrosses(swinging,{.54f,0,.54f},{.58f,.2f,.58f}));
        swinging.enabled=false;
        CHECK(!stationDoorCrosses(swinging,{.54f,0,.54f},{.58f,.2f,.58f}));
    }
    const auto paint=makePaintStamp(*paintHit,roadTransform,road.id,"primitive/cube",.72f,.94f,MeshPaintPigment::Soot);
    CHECK(paint.pigment==MeshPaintPigment::Soot);
    std::vector<engine::render::backend::WorldMeshVertex> paintVertices;
    std::vector<std::uint32_t> paintIndices;
    appendPaintGeometry(roadSurface,paint,paintVertices,paintIndices);
    CHECK(paintVertices.size()>=4&&paintIndices.size()>=6);
    for(const auto& v:paintVertices)
        CHECK(std::abs(v.y-.204f)<.005f&&v.u>=-.0002f&&v.u<=1.0002f&&v.v>=-.0002f&&v.v<=1.0002f&&v.ny>.99f);
    auto importedCube=*cube;
    auto& importedIndices=importedCube.primitives.front().indices;
    for(std::size_t i=0;i+2<importedIndices.size();i+=3)
        std::swap(importedIndices[i+1],importedIndices[i+2]);
    auto importedView=roadSurface;
    importedView.asset=&importedCube;
    std::vector<engine::render::backend::WorldMeshVertex> importedVertices;
    std::vector<std::uint32_t> paintedImported;
    appendPaintGeometry(importedView,paint,importedVertices,paintedImported);
    CHECK(!paintedImported.empty()&&importedVertices.front().ny>.99f);
    auto movedView=roadSurface;
    movedView.placement=glm::translate(glm::mat4(1),glm::vec3(3,0,0))*roadSurface.placement;
    std::vector<engine::render::backend::WorldMeshVertex> movedVertices;
    std::vector<std::uint32_t> movedIndices;
    appendPaintGeometry(movedView,paint,movedVertices,movedIndices);
    CHECK(movedIndices==paintIndices&&std::abs(movedVertices.front().x-paintVertices.front().x-3)<.001f);

    const auto beforePaint=editor.draft();
    CHECK(editor.beginMeshPaint(&error));
    editor.paintMesh(paint,false);
    CHECK(editor.onlyMeshPaintChanged()&&editor.draft().meshPaint.size()==1&&StationLayout::load(path)==beforePaint);
    editor.cancelMeshPaint();
    CHECK(editor.draft()==beforePaint);
    CHECK(editor.beginMeshPaint(&error));
    editor.paintMesh(paint,false);
    editor.endMeshPaint();
    CHECK(editor.commit(&error)&&StationLayout::load(path).meshPaint==editor.draft().meshPaint);
    CHECK(undo()&&editor.draft()==beforePaint);
    CHECK(redo()&&editor.draft().meshPaint.front()==paint);
    CHECK(editor.beginMeshPaint(&error));
    editor.paintMesh(paint,true);
    editor.endMeshPaint();
    CHECK(editor.commit(&error)&&editor.draft().meshPaint.empty());
    CHECK(undo()&&editor.draft().meshPaint.front()==paint);
    CHECK(editor.stageRemove(road.id.c_str(),&error)&&editor.commit(&error));
    CHECK(editor.draft().meshPaint.empty());
    CHECK(undo()&&editor.draft().meshPaint.front()==paint);
    std::cout<<"PASS mesh paint hit, clipping, instance movement, cancel, erase, undo and reopen\\n";

    if(argc==3) {
        auto populated=qualified;
        auto fixtureRamp=ramp,fixtureRoad=road;
        fixtureRamp.id="actor/modeling-ramp";
        fixtureRoad.id="actor/modeling-road";
        populated.actors.push_back(fixtureRamp);
        populated.actors.push_back(fixtureRoad);
        auto fixturePaint=paint;
        fixturePaint.target=fixtureRoad.id;
        populated.meshPaint.push_back(std::move(fixturePaint));
        populated.landscape=painted;
        for(const auto& prop:savedFoliage.props) if(prop.foliage) populated.props.push_back(prop);
        auto player=std::ranges::find(populated.actors,pawn,&StationActor::id);
        CHECK(player!=populated.actors.end());
        player->position={center.x,painted->heightAt(center).value(),center.y};
        populated.validate();
        std::ofstream fixture(argv[2]);
        fixture<<populated.json().dump(2)<<'\n';
        CHECK(fixture.good());
    }
    std::cout<<"PASS landscape brushes, baking, cancellation, save/reopen, undo, and matching terrain collision\n";
    {
        const auto testPath=path.parent_path()/(path.filename().string()+".outliner.json");
        auto neutral=StationLayout::parse({{"schema","cyberpunk-station-layout-v1"},{"authored_only",true}});
        neutral.actors.push_back({"actor/old-start","Player Start","Actors/Markers","actors/start",
            {0,.9f,0},true,stationActorPreset("actors/start")->settings});
        auto legacy=neutral.json();
        legacy.erase("explicit_outliner_folders");
        CHECK(StationLayout::parse(legacy).actors.front().folder.empty());
        CHECK(StationLayout::parse(neutral.json()).actors.front().folder=="Actors/Markers");
        { std::ofstream file(testPath); file<<legacy.dump(); CHECK(file.good()); }
        cyberpunk::editor::StationLayoutEditor outliner;
        outliner.bind(testPath.string());
        std::string planeId,propId;
        CHECK(outliner.stageActor(*stationActorPreset("primitive/plane"),{},&planeId,&error)&&outliner.commit(&error));
        CHECK(outliner.stageProp(&propId,&error,glm::vec2(3,3))&&outliner.commit(&error));
        CHECK(outliner.draft().actors.back().folder.empty());
        CHECK(outliner.draft().props.front().editorFolder==std::string{});
        CHECK(outliner.stageLandscape(engine::scene::LandscapeTerrain::make(3,3,{},1),&error)&&outliner.commit(&error));
        CHECK(outliner.stageFolderMove({planeId.c_str(),"Ground/Blockout"},&error)&&outliner.commit(&error));
        CHECK(outliner.stageFolderMove({cyberpunk::editor::landscapeId,"Ground/Terrain"},&error)&&outliner.commit(&error));
        const auto organized=outliner.draft();
        auto active=StationLayout::load(testPath);
        CHECK(active==organized&&active.landscapeFolder=="Ground/Terrain"&&active.actors.back().folder=="Ground/Blockout");
        const std::array<const char*,2> invalid{planeId.c_str(),"outskirt/invalid"};
        CHECK(!outliner.stageRemove(invalid,&error)&&outliner.draft()==organized);
        const std::array<const char*,3> selected{planeId.c_str(),propId.c_str(),cyberpunk::editor::landscapeId};
        CHECK(outliner.stageRemove(selected,&error)&&outliner.commit(&error));
        active=StationLayout::load(testPath);
        CHECK(active.actors.size()==1&&active.props.empty()&&!active.landscape&&active.landscapeFolder.empty());
        CHECK(outliner.stageHistory(false,&error)&&outliner.commit(&error)&&StationLayout::load(testPath)==organized);
        std::filesystem::remove(testPath);
        std::cout<<"PASS scene-root placement, explicit folders, and atomic Outliner deletion with undo\n";
    }
    std::filesystem::remove(path);
    std::cout<<"PASS full placement actor catalog, primitives, collision, cameras, lights, volumes, and save/reopen\n";
    std::cout<<"PASS field/battle placement, independent decorative markers, open perimeter exits, persistence, undo/redo and conflict protection\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
