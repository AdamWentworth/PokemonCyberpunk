#include "game/field/OutskirtInterior.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace cyberpunk::field;
using json = nlohmann::json;
namespace {
void check(bool ok, const std::string& message) { if (!ok) throw std::runtime_error(message); }
void tick(OutskirtInterior& room, bool accept=false, bool cancel=false, glm::vec2 move={}) {
    room.tick(accept,cancel,move,true);
}
void press(OutskirtInterior& room) { tick(room); tick(room,true); }
void contracts(const std::shared_ptr<const OutskirtInteriorDefinition>& definition) {
    OutskirtInterior room(definition);
    check(!room.inside() && !room.modal(),"room should start outdoors");
    check(!room.tryDoor({9,1,1},{9,1,-1}),"entry outside doorway");
    check(!room.tryDoor({0,5,1},{0,5,-1}),"entry above doorway");
    check(!room.tryDoor({0,1,-1},{0,1,1}),"wrong entry direction");
    check(room.tryDoor({0,1,1},{0,1,-1}),"doorway crossing missed");
    auto paused=room.state();
    for(int i=0;i<30;++i) room.tick(true,true,{0,1},false);
    check(room.state()==paused,"pause advanced transition");
    for(int i=0;i<definition->fadeTicks-1;++i) tick(room);
    check(!room.inside(),"switched location before fade");
    check(room.tick(false,false,{},true) && room.inside() && room.fade()==1,"switch must occur at black");
    for(int i=0;i<definition->fadeTicks;++i) tick(room);
    check(!room.modal() && room.state()["visits"]==1,"entry not completed");
    for(std::size_t i=0;i<definition->residents.size();++i) {
        const auto& actor=definition->residents[i];
        const auto player=actor.position+glm::vec3(0,.9f,1);
        check(room.nearby(player,0)==-1,"should not talk through Wes's back");
        check(room.interact(player,glm::pi<float>()),"resident cannot be spoken to");
        check(room.state()["resident"]==actor.id,"wrong resident chosen");
        tick(room); tick(room,true);
        const auto held=room.state()["page"];
        for(int j=0;j<40;++j) tick(room,true);
        check(room.state()["page"]==held && room.talking(),"held confirmation drained dialogue");
        paused=room.state();
        for(int j=0;j<30;++j) room.tick(true,false,{},false);
        check(room.state()==paused,"pause advanced dialogue");
        press(room);
        if(!actor.answers[0].empty()) {
            check(room.choice()==0,"missing Yes/No choice");
            tick(room); tick(room,false,false,{0,1});
            check(room.choice()==1,"No selection failed");
            press(room); press(room);
            check(room.text()=="No answer.","incorrect response branch");
            press(room);
        }
        check(!room.talking(),"conversation did not close");
        check(room.state()["conversations"][actor.id]==1,"conversation count");
        check(room.interact(player,glm::pi<float>()),"resident cannot repeat conversation");
        tick(room); tick(room,false,true);
        check(!room.modal(),"cancel did not release dialogue");
    }
    check(room.tryDoor({0,1,1},{0,1,3}),"interior exit missed");
    for(int i=0;i<definition->fadeTicks*2;++i) tick(room);
    check(!room.inside() && !room.modal(),"exit failed");
    check(!room.tryDoor({0,1,-1},{0,1,1}),"immediate reverse entry");
}
void privateAssets(const std::shared_ptr<const OutskirtInteriorDefinition>& room) {
    using namespace engine::render::gltf::scene;
    std::string error;
    std::shared_ptr<const GltfSceneAsset> environment;
    check(loadGltfSceneAsset(room->environment,environment,&error),error);
    check(environment->primitives.size()==70 && room->indices.size()/3==96,"retail room inventory changed");
    for(const auto& actor:room->residents) {
        std::shared_ptr<const GltfSceneAsset> asset;
        check(loadGltfSceneAsset(actor.model,asset,&error),error);
        check(actor.clip<static_cast<int>(asset->animations.size()) &&
              asset->animations[actor.clip].name==actor.animation,"resident clip mismatch");
        GltfScenePose start;
        check(sampleGltfScenePose(asset,0,actor.clip,start,&error),error);
        float largest=0;
        for(float phase:{.25f,.5f,.75f}) {
            GltfScenePose pose;
            check(sampleGltfScenePose(asset,phase*asset->animations[actor.clip].durationSec,actor.clip,pose,&error),error);
            for(std::size_t i=0;i<pose.global.size();++i)
                for(int c=0;c<4;++c) for(int r=0;r<4;++r)
                    largest=std::max(largest,std::abs(pose.global[i][c][r]-start.global[i][c][r]));
        }
        check(largest>.0001f,actor.id+": selected clip has no motion");
    }
    engine::collision::CollisionWorld world;
    engine::collision::ColliderId collider;
    check(world.addTriangleMesh({},room->vertices,room->indices,collider,&error),error);
    engine::collision::CharacterId id;
    check(world.createCharacter({},room->insideSpawn,id,&error),error);
    engine::collision::CharacterState player;
    for(int i=0;i<30;++i) check(world.stepCharacter(id,{},player,&error),error);
    check(std::abs(player.center.y-.9f)<.03f,"interior spawn not supported by floor");
}
}
int main(int argc,char** argv) {
    std::filesystem::path temp;
    try {
        check(argc>=2,"expected scene config");
        if(argc==3) {
            privateAssets(loadOutskirtInterior(argv[1],argv[2]));
        } else {
            std::ifstream file(argv[1]); const auto scene=json::parse(file);
            temp=std::filesystem::temp_directory_path()/ ("cyberpunk-interior-"+
                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
            std::filesystem::create_directory(temp);
            {std::ofstream asset(temp/"dummy.glb");asset<<"synthetic";}
            json data{{"schema","cyberpunk-outskirt-interior-package-v1"},
                {"source_archive_sha256",scene.at("source_archive_sha256")},{"environment","dummy.glb"},
                {"inside_spawn",{0,.9,1}},{"outside_spawn",{0,.9,2}},
                {"enter",{{"x_min",-1},{"x_max",1},{"z",0},{"y_min",0},{"y_max",3},{"direction",-1}}},
                {"exit",{{"x_min",-1},{"x_max",1},{"z",2},{"y_min",0},{"y_max",3},{"direction",1}}},
                {"camera",{{"pivot_offset",{0,.5,0}},{"distance",8},{"yaw",-1},{"pitch",.6},{"fov",30}}},
                {"collision",{{"vertices",{{-10,0,-10},{-10,0,10},{10,0,10}}},{"indices",{0,1,2}}}},
                {"residents",json::array()},
                {"messages",{{"1",{{"pages",{"Hello."}}}},{"2",{{"pages",{"Yes answer."}}}},
                             {"3",{{"pages",{"No answer."}}}}}}};
            int i=0;
            for(const auto& [id,radius]:scene.at("interaction_radii").items()) {
                (void)radius;
                data["residents"].push_back({{"id",id},{"model","dummy.glb"},{"animation","idle"},
                    {"position",{i*6,0,0}},{"yaw_degrees",0},{"clip",1},{"message_id",1},
                    {"answers",i%2 ? json::array() : json{2,3}}}); ++i;
            }
            auto write=[&](const json& j){std::ofstream out(temp/"interior.json");out<<j;};
            write(data); contracts(loadOutskirtInterior(argv[1],temp.string()));
            for(int variant=0;variant<5;++variant) {
                auto bad=data;
                if(variant==0) bad["residents"][1]["id"]=bad["residents"][0]["id"];
                if(variant==1) bad["environment"]="../dummy.glb";
                if(variant==2) bad["collision"]["indices"][0]=99;
                if(variant==3) bad["enter"]["direction"]=0;
                if(variant==4) bad["residents"][0]["answers"]={2};
                write(bad); bool rejected=false;
                try{loadOutskirtInterior(argv[1],temp.string());}catch(const std::exception&){rejected=true;}
                check(rejected,"invalid interior package accepted");
            }
        }
        if(!temp.empty()) std::filesystem::remove_all(temp);
        std::cout<<"PASS Outskirt interior contracts\n"; return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
