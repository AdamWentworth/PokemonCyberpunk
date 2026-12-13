#include "game/battle/presentation/BattleArrival.h"
#include "game/battle/presentation/BattleRecall.h"
#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace {
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
struct Recorder final : IRenderBackend {
    int textures=0;
    std::size_t preparedIndices=0,drawnIndices=0;
    void prewarmWorldTextureData(const WorldTextureData*) override {++textures;}
    void prewarmWorldIndexedMeshCached(const char*,const WorldMeshVertex*,std::size_t,
        const std::uint32_t*,std::size_t count) override {preparedIndices+=count;}
    void drawWorldIndexedMeshTextured(const WorldMeshVertex*,std::size_t,
        const std::uint32_t*,std::size_t count,const WorldTextureData*,const float*,int,int) override {drawnIndices+=count;}
    int updates=0,seeds=0; std::uint64_t sequence=0;
    const char* backendId() const override{return "recorder";}
    void beginFrame(float,float,float,float) override{} void endFrame() override{}
    void onResize(int,int) override{} void shutdown() override{}
    bool requiresOpenGLContext() const override{return false;}
    bool handlesPresentation() const override{return false;}
    void endWorldSceneColorPass(const engine::render::ScreenFeedbackFrame& frame) override {
        engine::render::validateScreenFeedback(frame);
        if(frame.seed){++seeds;sequence=frame.sequence;updates=0;}
        check(sequence==frame.sequence,"Playback crossed sequences without a seed");
        for(const auto& update:frame.updates){check(update.count==4,"Missing feedback pass");++updates;}
    }
};
}
int main(int argc,char** argv) {
    const bool native=argc==4 && std::string_view(argv[3])=="--native";
    if(argc!=3 && !native)return 2;
    try {
        check(cyberpunk::battle::presentation::BattleRecall::scale(12)==1 && cyberpunk::battle::presentation::BattleRecall::scale(60)==0 &&
              std::abs(cyberpunk::battle::presentation::BattleRecall::scale(36)-.5f)<1e-6f,"Recall model envelope changed");
        vfx::portable::PortableEffect recall(std::filesystem::path(argv[2])/
            "effects/colosseum/pokemon-recall/poke-ball/recall.vfx.json");
        check(!recall.sample(600,glm::mat4(1),{1,0,0},{0,1,0}).empty(),"Recall lost its native geometry");
        check(recall.sample(2100,glm::mat4(1),{1,0,0},{0,1,0}).empty(),"Recall geometry outlived the clear tail");
        {
            const auto product=nlohmann::json::parse(std::ifstream(std::filesystem::path(argv[2])/
                "effects/colosseum/pokemon-recall/poke-ball/faint.json"));
            cyberpunk::battle::presentation::BattleFaintVisuals visuals(product);
            const cyberpunk::battle::FaintPresentation plan{230,287,307,306,337,{230,306}};
            auto near=[](float a,float b){return std::abs(a-b)<1e-6f;};
            check(visuals.at(-1,&plan).screen[3]==0 && visuals.at(0,&plan).screen[3]==1,
                "Faint transition must begin at contact");
            check(near(visuals.at(20,&plan).screen[3],127.f/255) &&
                visuals.at(40,&plan).screen[3]==0,"Source filter byte interpolation changed");
            check(visuals.at(229,&plan).actor[0]==1 &&
                near(visuals.at(230,&plan).actor[0],256.f/255),"Recall tint started early");
            check(near(visuals.at(250,&plan).floor[0],116.f/255) &&
                near(visuals.at(294,&plan).floor[0],116.f/255),"Floor filter hold changed");
            check(near(visuals.at(290,&plan).actor[0],74.f/255) &&
                near(visuals.at(336,&plan).actor[0],74.f/255),
                "Held faint filter must use source midpoint, not a fade to black");
            check(visuals.at(337,&plan).actor[0]==1 && visuals.at(337,&plan).floor[0]==1 &&
                visuals.at(0,nullptr).screen[3]==0,"Faint filters survived teardown");
            auto bad=product;bad["filters"][2]["target"]=1;bool rejected=false;
            try{cyberpunk::battle::presentation::BattleFaintVisuals invalid(bad);}
            catch(const std::exception&){rejected=true;}
            check(rejected,"Duplicate faint filter accepted");
        }
        if(!native) {
            std::cout<<"PASS portable recall timing and faint filters\n";
            return 0;
        }
        cyberpunk::battle::presentation::BattleArrival arrival(argv[1],argv[2]);
        check(arrival.transitionEnd()==161,"Native scheduler profile changed");
        check(arrival.flightTick(1)-arrival.flightTick(0)==196,"Player balls lost native 98-frame spacing");
        check(arrival.flightTick(3)-arrival.flightTick(2)==196,"Opponent balls lost native spacing");
        for(std::size_t i=0;i<4;++i) {
            const auto launch=arrival.flightTick(i);
            check(arrival.scale(i,launch+50)==0,"Pokemon visible before emergence");
            check(std::abs(arrival.scale(i,launch+52)-.0232907608f)<1e-6f,"First measured growth sample changed");
            check(std::abs(arrival.scale(i,launch+60)-.432006061f)<1e-6f,"Measured growth midpoint changed");
            check(arrival.scale(i,launch+72)==1,"Pokemon did not settle at its scene scale");
            check(std::abs(arrival.idleSeconds(i,launch+50)-16.f/30.f)<1e-6f,"Arrival idle phase changed");
        }
        const auto opening=nlohmann::json::parse(std::ifstream(argv[1]));
        const auto firstDraw=opening.at("transition").at("updateTicks").at(opening.at("transition").at("holdUpdates").get<int>()-1).get<int>();
        for(const auto& entry:opening.at("cameraCuts")) {
            const int cut=entry.get<int>();
            if(cut==0 || static_cast<std::size_t>(cut)>=opening.value("cameraEnd",opening.at("camera").size()))continue;
            check(arrival.cameraShot(firstDraw+cut-0.01)!=arrival.cameraShot(firstDraw+cut),
                "Authored opening cut did not change motion history");
            check(arrival.cameraShot(firstDraw+cut)==arrival.cameraShot(firstDraw+cut+.5),
                "Opening interpolation spuriously changed motion history");
        }
        check(arrival.duration()==firstDraw+1334,"Opening includes the next camera routine fragment");
        const auto lastCamera=opening.at("camera").at(1333);
        const auto handoff=arrival.camera(arrival.duration()-.01,16.f/9);
        check(glm::length(handoff.position-glm::vec3(lastCamera[0].get<float>(),
            lastCamera[1].get<float>(),lastCamera[2].get<float>())*.1f)<1e-5f,
            "Opening camera left the final send-out shot before handoff");
        for(std::size_t i=0;i<4;++i)
            check(arrival.scale(i,arrival.duration()-1)==1,"Camera handoff clipped a send-out");
        const auto pose=arrival.camera(arrival.flightTick(0)+51,16.f/9);
        check(glm::length(pose.position-glm::vec3(-1.1480194f,.8995311f,-.5114346f))<1e-5f,"Umbreon emergence camera differs from live RAM");
        check(std::abs(pose.verticalFovDegrees-43.1517677f)<1e-5f,"Measured emergence FOV changed");
        const cyberpunk::battle::BattlePlacement placement{{2,0,-1},true};
        cyberpunk::battle::presentation::BattleArrival station(argv[1],argv[2],placement);
        Recorder renderer;
        for(std::size_t slot=0;slot<4;++slot) {
            const int launch=arrival.flightTick(slot);
            const auto camera=arrival.camera(launch+60.5,16.f/9);
            const auto vp=glm::perspective(glm::radians(camera.verticalFovDegrees),camera.aspectRatio,
                camera.nearPlane,camera.farPlane)*glm::lookAt(camera.position,camera.lookTarget,camera.up);
            const auto quiet=arrival.sampleEffects(launch-.5,camera,vp,360);
            check(quiet.empty(),"Throw shot requested particle depth before emergence");
            const auto effects=arrival.sampleEffects(launch+60.5,camera,vp,360);
            const auto rotated=station.camera(launch+60.5,16.f/9);
            check(glm::length(rotated.position-placement.point(camera.position))<1e-5f &&
                  glm::length(rotated.lookTarget-placement.point(camera.lookTarget))<1e-5f &&
                  glm::length(rotated.right-placement.direction(camera.right))<1e-5f,
                  "Station send-out camera lost the arena transform");
            const auto rotatedVp=glm::perspective(glm::radians(rotated.verticalFovDegrees),rotated.aspectRatio,
                rotated.nearPlane,rotated.farPlane)*glm::lookAt(rotated.position,rotated.lookTarget,rotated.up);
            const auto placed=station.sampleEffects(launch+60.5,rotated,rotatedVp,360);
            check(placed.player.size()==effects.player.size() && placed.enemy.size()==effects.enemy.size(),
                  "Rotated camera and send-out effects disagree");
            const auto away=glm::translate(glm::mat4(1),glm::vec3(100,0,0));
            check(arrival.sampleEffects(launch+60.5,camera,away,360).empty(),
                "Offscreen emergence requested a character depth reset");
            check(!effects.empty() && effects.player.empty()==(slot>=2) && effects.enemy.empty()==(slot<2),
                "Emergence did not retain its side's particle draws");
            const auto previous=renderer.drawnIndices;
            arrival.render(renderer,quiet,&vp[0][0],640,360);
            check(renderer.drawnIndices==previous,"Empty arrival effect submitted geometry");
            arrival.render(renderer,effects,&vp[0][0],640,360);
            check(renderer.drawnIndices>previous,"Arrival sample failed to submit particles");
        }
        const auto before=arrival.state(0);
        arrival.prewarm(renderer);
        check(renderer.textures>0 && renderer.seeds==0 && arrival.needsSnapshot() && arrival.state(0)==before,
            "Preparation drew or advanced the opening");
        arrival.seed(renderer);
        arrival.finish(renderer,80);const int first=renderer.updates;
        arrival.finish(renderer,80);check(renderer.updates==first,"Paused render advanced feedback");
        arrival.finish(renderer,161);check(renderer.updates==119,"Skipped native feedback updates on catch-up");
        arrival.reset();check(arrival.needsSnapshot(),"Reset retained the prior scene snapshot");
        arrival.seed(renderer);arrival.finish(renderer,161);
        check(renderer.seeds==2 && renderer.updates==119,"Reset did not replay the full transition");
        const std::filesystem::path library(argv[2]);
        cyberpunk::battle::presentation::BattlePokeBall balls(std::filesystem::path(argv[1]).parent_path().parent_path()/"assets/battle_pokeball.json");
        Recorder ballRecorder;
        balls.prewarm(ballRecorder);
        check(ballRecorder.preparedIndices==3078 && ballRecorder.drawnIndices==0,"SV ball must prepare its full model without drawing");
        for(std::size_t group=0;group<3;++group) {
            const auto path=library/"effects/colosseum/pokemon-sendout"/(group==2 ?
                "trainer-throw/trainer.vfx.json" : group==0 ? "poke-ball/double-player-native.vfx.json" :
                "poke-ball/double-enemy-native.vfx.json");
            const auto original=vfxlibrary::load(path);
            const auto stripped=balls.replace(original,group);
            check(original.meshes.size()-stripped.meshes.size()==(group==2 ? 2u : 4u),"Old ball surface/highlight passes survived replacement");
            check(original.audio.size()==stripped.audio.size() && original.cardSpans.size()==stripped.cardSpans.size(),"Replacement changed release cues");
            if(group<2)for(std::size_t slot=0;slot<2;++slot)for(int age=28;age<50;++age) {
                const auto tick=arrival.flightTick(group==0 ? slot : slot+2)+age;
                const int time=static_cast<int>(std::llround((tick-arrival.flightTick(group==0 ? 0 : 2))*1000.0/60));
                const auto positions=balls.placements(group,time);
                check(positions.size()==1,"Opening lost its ball");
                const glm::vec3 offset(group==0 ? -3.5f : 3.5f,0,0);
                const auto center=glm::vec3(positions[0][3])+offset;
                const auto towardCamera=glm::normalize(arrival.camera(tick,16.f/9).position-center);
                check(glm::dot(glm::normalize(glm::vec3(positions[0][2])),towardCamera)>0,
                    "Poke Ball button faces away from its opening camera");
                int cores=0;
                for(const auto& card:original.sampleCardStream(time).cards) {
                    if(original.cardStyles.at(card.style).texture.filename()!="ingredient-03.png")continue;
                    const auto& p=card.values;
                    const glm::vec3 flash=glm::vec3(p[4],p[5],p[6])+offset;
                    check(glm::dot(flash-center,towardCamera)>.03375f,
                        "Opening flash is behind the ball surface for this battle side");
                    ++cores;
                }
                check(cores==1,"Opening lost its central flash");
            }
            for(int ms=0;ms<original.durationMs;ms+=17) {
                std::size_t visible=0;
                std::vector<glm::vec3> centers, fronts;
                for(const auto& mesh:original.meshes) {
                    if(!(mesh.id.ends_with("/optional-poke-ball") || mesh.id=="trainer/trainer-04/ef44789f/0"))continue;
                    const auto sample=original.sampleMesh(mesh,ms,false);
                    if(!sample.vertices.empty()) {
                        ++visible;
                        glm::vec3 low(1000),high(-1000);
                        for(const auto& v:sample.vertices) {
                            const glm::vec3 p(v[0],v[1],v[2]);low=glm::min(low,p);high=glm::max(high,p);
                        }
                        centers.push_back((low+high)*.5f);
                        // Native atlas button pole. Compare the actual SV model's
                        // +Z button axis with the sampled original surface.
                        const auto uv=std::find_if(sample.uvs.begin(),sample.uvs.end(),[](auto uv) {
                            return std::abs(uv[0]-.013089f)<1e-5f &&
                                   std::abs(uv[1]-.733724f)<1e-5f;
                        });
                        check(uv!=sample.uvs.end(),"Missing captured button landmark");
                        const auto& v=sample.vertices[std::distance(sample.uvs.begin(),uv)];
                        fronts.push_back(glm::normalize(glm::vec3(v[0],v[1],v[2])-centers.back()));
                    }
                }
                const auto placements=balls.placements(group,ms);
                check(placements.size()==visible,"SV ball visibility differs from the native timeline");
                if(ms%170==0) {
                    engine::render::gltf::scene::GltfSceneViewFamily family;
                    std::vector<cyberpunk::battle::presentation::BattlePokeBall::Collected> collected;
                    const auto world=glm::translate(glm::mat4(1),glm::vec3(3,2,-1));
                    balls.collect(family,group,ms,world,100+group*10,collected);
                    check(collected.size()==placements.size(),"Collected ball visibility differs from choreography");
                    std::size_t track=0,selected=0;
                    std::vector<engine::render::gltf::scene::GltfSceneViewRequest> requests;
                    for(const auto& mesh:original.meshes) {
                        if(!(mesh.id.ends_with("/optional-poke-ball") || mesh.id=="trainer/trainer-04/ef44789f/0"))continue;
                        if(!original.sampleMesh(mesh,ms,false).vertices.empty()) {
                            const auto& ball=collected.at(selected);
                            check(ball.motionObject==100+group*10+track,"Ball history follows visibility order instead of authored track");
                            const auto expected=world*placements[selected++];
                            for(int col=0;col<4;++col)for(int row=0;row<4;++row)
                                check(std::abs(ball.placement[col*4+row]-expected[col][row])<1e-6f,"Collected ball placement changed");
                            engine::render::gltf::scene::GltfSceneDrawOptions options;
                            options.instanceTransform=ball.placement;options.motionObject=ball.motionObject;
                            options.surfaceWidth=832;options.surfaceHeight=468;
                            requests.push_back({ball.object,options});
                        }
                        ++track;
                    }
                    engine::render::gltf::scene::GltfSceneCollectedView view;std::string error;
                    check(family.prepareView(requests,view,&error),error.c_str());
                    Recorder collectedRecorder;engine::render::gltf::scene::GltfSceneDrawStats stats;
                    for(std::size_t i=0;i<collected.size();++i)
                        check(view.draw(collectedRecorder,i,stats,&error),error.c_str());
                    check(collectedRecorder.drawnIndices==3078*collected.size(),"Collected ball omitted surface geometry");
                }
                if(group<2)for(std::size_t i=0;i<placements.size();++i)
                    check(glm::length(glm::vec3(placements[i][3])-centers[i])<2e-6f,
                        "Replacement deviated from the captured flight path");
                if(group<2)for(std::size_t i=0;i<placements.size();++i)
                    check(glm::dot(glm::normalize(glm::vec3(placements[i]*glm::vec4(0,0,1,0))),fronts[i])>.999f,
                        "SV button is not facing the captured ball's front");
                for(const auto& transform:placements) {
                    const float radius=glm::length(glm::vec3(transform[0]));
                    check(std::abs(radius-(group==2 ? .045f : .03375f))<1e-5f,"Ball size changed during its captured motion");
                    check(std::abs(glm::determinant(glm::mat3(transform))/(radius*radius*radius)-1)<.001f,"Ball registration reflected or distorted the model");
                }
            }
        }
        check(balls.placements(0,-1).empty() && balls.placements(0,10000).empty(),"Ball visible outside its effect");
        float identity[16]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        balls.render(ballRecorder,0,333,glm::mat4(1),pose,identity,832,468);
        check(ballRecorder.drawnIndices==3078,"Rendered ball is not the complete SV model");
        for(const char* side:{"double-player-native.vfx.json","double-enemy-native.vfx.json"}) {
            vfx::portable::PortableEffect effect(library/"effects/colosseum/pokemon-sendout/poke-ball"/side);
            for(int ms:{0,333,467,600,833,1033,3267,3733,4100,4500}) {
                const auto draws=effect.sample(ms,glm::mat4(1),{1,0,0},{0,1,0});
                check(!draws.empty(),"Missing send-out geometry at a required stage");
                if(ms==333) {
                    bool depth=false;for(const auto& draw:draws)depth|=draw.depthWrite;
                    check(depth,"Opaque ball no longer writes depth");
                }
            }
        }
        std::cout<<"Battle arrival source timing, camera, growth, ball geometry and feedback lifecycle PASS\n";
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
