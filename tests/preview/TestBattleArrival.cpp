#include "BattleArrival.h"
#include <iostream>
#include <stdexcept>

namespace {
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
struct Recorder final : IRenderBackend {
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
    if(argc!=3)return 2;
    try {
        cyberpunk::preview::BattleArrival arrival(argv[1],argv[2]);
        check(arrival.transitionEnd()==161,"Native scheduler profile changed");
        check(arrival.recallScale(12)==1 && arrival.recallScale(60)==0 &&
              std::abs(arrival.recallScale(36)-.5f)<1e-6f,"Recall model envelope changed");
        vfx::portable::PortableEffect recall(std::filesystem::path(argv[2])/
            "effects/colosseum/pokemon-recall/poke-ball/recall.vfx.json");
        check(!recall.sample(600,glm::mat4(1),{1,0,0},{0,1,0}).empty(),"Recall lost its native geometry");
        check(recall.sample(2100,glm::mat4(1),{1,0,0},{0,1,0}).empty(),"Recall geometry outlived the clear tail");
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
        const auto pose=arrival.camera(arrival.flightTick(0)+51,16.f/9);
        check(glm::length(pose.position-glm::vec3(-1.1480194f,.8995311f,-.5114346f))<1e-5f,"Umbreon emergence camera differs from live RAM");
        check(std::abs(pose.verticalFovDegrees-43.1517677f)<1e-5f,"Measured emergence FOV changed");
        Recorder renderer;
        arrival.seed(renderer);
        arrival.finish(renderer,80);const int first=renderer.updates;
        arrival.finish(renderer,80);check(renderer.updates==first,"Paused render advanced feedback");
        arrival.finish(renderer,161);check(renderer.updates==119,"Skipped native feedback updates on catch-up");
        arrival.reset();check(arrival.needsSnapshot(),"Reset retained the prior scene snapshot");
        arrival.seed(renderer);arrival.finish(renderer,161);
        check(renderer.seeds==2 && renderer.updates==119,"Reset did not replay the full transition");
        const std::filesystem::path library(argv[2]);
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
