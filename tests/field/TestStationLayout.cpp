#include "editor/StationLayoutEditor.h"
#include "engine/collision/CollisionWorld.h"
#include <glm/gtc/quaternion.hpp>
#include <fstream>
#include <iostream>

#define CHECK(x) do { if(!(x)) throw std::runtime_error(#x); } while(false)
template<class F> void rejects(F f) { bool rejected=false;try {f();} catch(const std::exception&) {rejected=true;} CHECK(rejected); }
int main(int argc,char** argv) try {
    using namespace cyberpunk::field;
    CHECK(argc==2);
    auto layout=StationLayout::load(argv[1]);
    CHECK(layout.arena==glm::vec2(-8,-2));CHECK(layout.exits().size()==layout.boundary.size());
    CHECK(layout.playerSpawn()==glm::vec3(-7,.9f,-17));
    CHECK(!layout.contains(layout.arena)&&layout.contains(layout.fieldCenter,1));
    CHECK(layout.contains({-16,-24},2)&&!layout.contains({40,0}));
    auto invalid=layout;invalid.arena={-8,-6};rejects([&]{invalid.validate();});
    invalid=layout;invalid.boundary[0].position=invalid.boundary[4].position;rejects([&]{invalid.validate();});
    invalid=layout;invalid.fieldCenter=layout.arena;rejects([&]{invalid.validate();});
    invalid=layout;invalid.fieldCenter={0,-24};rejects([&]{invalid.validate();});
    invalid=layout;invalid.boundary[0].id=invalid.boundary[1].id;rejects([&]{invalid.validate();});
    invalid=layout;invalid.boundary.back().position={-20,-20};rejects([&]{invalid.validate();});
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
    {std::ofstream f(path);f<<layout.json().dump(2);}
    cyberpunk::editor::StationLayoutEditor editor;editor.bind(path.string());
    const auto axes=editor.object(0).capabilities;
    using engine::editor::editorProjectLayoutCanTranslateAxis;
    CHECK(editorProjectLayoutCanTranslateAxis(axes,0)&&!editorProjectLayoutCanTranslateAxis(axes,1)&&
          editorProjectLayoutCanTranslateAxis(axes,2));
    engine::editor::EditorProjectLayoutEdit edit;edit.stableId="arena";edit.translation={-8,.3f,-1};
    auto heightEdit=edit;heightEdit.translation[1]=1;
    CHECK(!editor.preview(heightEdit,&error));
    CHECK(editor.draft().arena==layout.arena&&StationLayout::load(path).arena==layout.arena);
    CHECK(editor.preview(edit,&error));CHECK(StationLayout::load(path).arena==layout.arena);
    CHECK(!editor.boundaryDraft());
    editor.cancel();CHECK(editor.draft().arena==layout.arena);
    CHECK(editor.preview(edit,&error)&&editor.commit(&error));CHECK(StationLayout::load(path).arena.y==-1);
    CHECK(StationLayout::load(path).playerSpawn()==layout.playerSpawn());
    CHECK(editor.undo(&error)&&StationLayout::load(path).arena==layout.arena);
    CHECK(editor.redo(&error)&&StationLayout::load(path).arena.y==-1);
    CHECK(editor.undo(&error));
    std::string created;CHECK(editor.insert("north-west",&created,&error));
    CHECK(editor.count()==9&&StationLayout::load(path).boundary.size()==7);
    CHECK(StationLayout::load(path).boxes().size()==12);
    CHECK(editor.remove(created.c_str(),&error)&&editor.count()==8);
    edit.translation={-8,.3f,-7};CHECK(editor.preview(edit,&error));CHECK(!editor.commit(&error));
    CHECK(editor.draft().arena==layout.arena&&StationLayout::load(path).arena==layout.arena);
    edit.stableId="field";edit.translation={-6,.3f,-17};
    CHECK(editor.preview(edit,&error)&&editor.commit(&error));
    CHECK(StationLayout::load(path).playerSpawn()==glm::vec3(-5,.9f,-17));
    CHECK(StationLayout::load(path).arena==layout.arena);
    CHECK(editor.undo(&error));
    const auto readLayoutBytes=[&] {
        std::ifstream f(path,std::ios::binary);
        return std::string{std::istreambuf_iterator<char>(f),{}};
    };
    const auto beforeBatch=readLayoutBytes();
    engine::editor::EditorProjectLayoutEdit boundaryEdit;
    boundaryEdit.stableId="south-east";
    boundaryEdit.translation={14,.3f,-5.8f};
    CHECK(editor.preview(boundaryEdit,&error)&&editor.boundaryDraft()&&readLayoutBytes()==beforeBatch);
    editor.cancel();
    CHECK(!editor.boundaryDraft()&&readLayoutBytes()==beforeBatch);
    std::array<engine::editor::EditorProjectLayoutEdit,2> batch;
    batch[0].stableId="arena";batch[0].translation={-8,.3f,-1};
    batch[1].stableId="field";batch[1].translation={-6,.3f,-17};
    auto invalidBatch=batch;
    invalidBatch[1].translation[0]=150;
    CHECK(!editor.stageBatch(invalidBatch,&error));
    CHECK(readLayoutBytes()==beforeBatch&&editor.draft().json()==layout.json());
    CHECK(editor.canRedo());
    invalidBatch=batch;
    invalidBatch[1].stableId="arena";
    CHECK(!editor.stageBatch(invalidBatch,&error));
    CHECK(editor.stageBatch(batch,&error)&&readLayoutBytes()==beforeBatch);
    CHECK(editor.draft().arena==glm::vec2(-8,-1)&&editor.draft().fieldCenter==glm::vec2(-6,-17));
    editor.cancel();
    CHECK(editor.draft().json()==layout.json()&&readLayoutBytes()==beforeBatch&&editor.canRedo());
    CHECK(editor.stageBatch(batch,&error));
    CHECK(editor.commit(&error)&&!editor.canRedo());
    auto grouped=StationLayout::load(path);
    CHECK(grouped.arena==glm::vec2(-8,-1)&&grouped.fieldCenter==glm::vec2(-6,-17));
    CHECK(editor.undo(&error)&&readLayoutBytes()==beforeBatch);
    CHECK(editor.redo(&error)&&StationLayout::load(path).json()==grouped.json());
    CHECK(editor.undo(&error)&&readLayoutBytes()==beforeBatch);
    cyberpunk::editor::StationLayoutEditor reopened;reopened.bind(path.string());CHECK(reopened.count()==8);
    {std::ofstream f(path);f<<layout.json().dump(4);}
    const auto external=readLayoutBytes();
    CHECK(editor.stageBatch(batch,&error)&&!editor.commit(&error));
    CHECK(readLayoutBytes()==external&&editor.draft().json()==layout.json());
    CHECK(editor.canRedo());
    edit.stableId="arena";edit.translation={-8,.3f,-1};CHECK(editor.preview(edit,&error));CHECK(!editor.commit(&error));
    CHECK(error.find("changed on disk")!=std::string::npos);
    std::filesystem::remove(path);
    std::cout<<"PASS independent field/battle placement, sparse post collision, open perimeter exits, persistence, undo/redo and conflict protection\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
