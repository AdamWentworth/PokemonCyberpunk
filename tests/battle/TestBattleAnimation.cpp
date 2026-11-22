#define SDL_MAIN_HANDLED
#include "game/battle/presentation/BattleAnimation.h"
#include "BattleAssetFixture.h"
#include "game/battle/BattleFaintTiming.h"
#include <glm/gtc/matrix_transform.hpp>
#include <SDL.h>
#include <iostream>

using namespace cyberpunk::battle::presentation;
using Json = nlohmann::json;
namespace fs = std::filesystem;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__) + ": " #x); } while (false)
namespace {
Json read(const fs::path& path) { std::ifstream file(path); return Json::parse(file); }
void write(const fs::path& path, const Json& value) { std::ofstream file(path); file << value.dump(); CHECK(file.good()); }
void near(float a, float b) { CHECK(std::abs(a-b) < 2e-5f); }
Json rules(const char* cue = "bite", int actor = 0, int target = 2) {
    return {{"current_action",{{"actor",actor},{"targets",{target}},{"vfx_cue",cue}}},
        {"action_delay",161},{"turn",1},{"action_index",0},
        {"party",Json::array({{{"hp",100}},{{"hp",100}},{{"hp",100}},{{"hp",100}}})}};
}
void targets(BattleAnimation& animation, const BattleAssets& assets,
             const Json& state, const BattleAnimationClock& clock) {
    const auto selected = animation.motion(0,state,clock,nullptr,false);
    const auto& pose = animation.sampleCastPose(0,selected,clock,false,false,{});
    const auto& actor = assets.actors()[0];
    const auto offset = animation.modelOffset(0,selected,pose);
    const auto placement = glm::translate(glm::mat4(1),actor.position) *
        glm::rotate(glm::mat4(1),actor.yawRadians,glm::vec3(0,1,0)) *
        glm::scale(glm::mat4(1),glm::vec3(actor.scale)) * glm::translate(glm::mat4(1),offset);
    const auto expected = glm::vec3(placement * pose.global[actor.cameraTargetNode][3]);
    const auto sampled = animation.sampleAnimatedPart(0,state,clock,nullptr,false,{});
    CHECK(sampled && glm::length(*sampled-expected)<2e-5f);
    CHECK(animation.sampleAnimatedPart(0,state,clock,nullptr,false,{}) == sampled);
}
}

int main(int argc, char** argv) try {
    CHECK(argc>=4 && argc<=7);
    const bool arrivalOnly=argc==5 && std::string_view(argv[4])=="--arrival";
    CHECK(SDL_Init(SDL_INIT_EVENTS) == 0);
    const fs::path project=fs::absolute(argv[1]), output=fs::absolute(argv[2]);
    fs::create_directories(output);
    auto model = cyberpunk::battle::test::model(output);
    // Moving camera node/recoil root makes agreement sensitive to time, scale
    // and Confusion compensation, using the real importer without a renderer.
    for (auto& clip : model["animations"]) clip["channels"][0]["target"]["node"] = 1;
    write(output/"model.gltf",model);
    auto scene=read(project/"config/scenes/outskirt_battle_preview.json");
    write(output/"camera.json",read(project/"config/scenes/outskirt_confusion_camera.json"));
    scene["confusion_camera"]="camera.json";
    for (std::size_t i=0;i<6;++i) {
        auto& actor=scene["actors"][i];
        for (const char* key : {"cry_file","native_object","native_sha256","native_stats","move_animations","confusion_damage_camera_root"}) actor.erase(key);
        actor["faint_recall_node_name"]="mesh";
        actor["model"]="model.gltf"; actor["idle_animation"]="idle";
        if (i<4) {
            for (const char* name : {"physical","special","damage","faint"}) actor[std::string(name)+"_animation"]=name;
            actor["attack_camera_end_seconds"]={{"physical",1}};
        } else if (i==4) actor["gesture_animation"]="gesture";
    }
    scene["actors"][0]["confusion_damage_camera_root"]="Bone_42";
    scene["actors"][0]["scale"]=2;
    scene["actors"][1]["move_animations"]={{"quick-attack",{{"animation","b"},{"start_tick",40},{"end_tick",180},{"playback_rate",2},{"uses_root_motion",true}}}};
    scene["actors"][1]["attack_camera_end_seconds"]["b"]=1;
    write(output/"scene.json",scene);
    BattleConstructionInputs inputs;
    inputs.fieldPath=(output/"model.gltf").string(); inputs.wesPath=inputs.fieldPath;
    inputs.castScene=(output/"scene.json").string(); inputs.castRoot=output.string();
    BattlePluginResources plugins; BattleCameraDirector camera;
    BattleAssets assets(inputs,plugins,camera); BattleAnimation animation(assets);
    const auto& bite=*cyberpunk::battle::findMovePresentation("bite");
    const auto& confusion=*cyberpunk::battle::findMovePresentation("confusion");
    const auto& quick=*cyberpunk::battle::findMovePresentation("quick-attack");
    CHECK(animation.attackCameraCut(0,bite,300)==170);
    CHECK(animation.attackCameraCut(0,bite,150)==150);
    CHECK(animation.attack(0,confusion).animation==&assets.actors()[0].specialAnimation);
    CHECK(animation.attack(1,quick).animation==&assets.actors()[1].moveAnimations.at("quick-attack").animation);
    near(animation.attack(1,quick).playbackRate,1.5f);
    CHECK(animation.attack(1,quick).endTick==440);
    CHECK(animation.attackCameraCut(1,quick,300)==80);
    auto attacking=rules("quick-attack",1,0);
    attacking["action_delay"]=39;
    CHECK(animation.actionAnimationPending(attacking,39));
    attacking["action_delay"]=438;
    CHECK(animation.actionAnimationPending(attacking,438));
    attacking["action_delay"]=439;
    CHECK(!animation.actionAnimationPending(attacking,439));
    auto noAction=attacking; noAction["current_action"]=nullptr;
    CHECK(!animation.actionAnimationPending(noAction,39));

    auto before=rules("confusion",1,0), after=before;
    after["action_delay"]=198; after["party"][0]["hp"]=50;
    animation.captureReactions(before,after,100);
    CHECK(animation.reactions()[0].startRulesTick==156 && animation.reactions()[0].unscaledRootTravel);
    near(animation.reactions()[0].playbackRate,1.25f);
    CHECK(animation.reactions()[0].turn==1 && animation.reactions()[0].actionIndex==0);
    auto waiting=after;
    waiting["action_delay"]=733;
    CHECK(animation.actionAnimationPending(waiting,634));
    waiting["action_delay"]=734;
    CHECK(!animation.actionAnimationPending(waiting,635));
    waiting["action_delay"]=900;
    CHECK(animation.actionAnimationPending(waiting,120)); // Scheduled delayed recoil.
    waiting["action_index"]=1;
    CHECK(!animation.actionAnimationPending(waiting,120)); // Old action owns that recoil.
    auto successor=rules("bite",2,3); successor["action_index"]=1;
    animation.captureReactions(after,successor,157);
    BattleAnimationClock clock{900,200,180,161,1.0/240,true};
    auto reaction=animation.motion(0,successor,clock,nullptr,false);
    CHECK(reaction.animation==&assets.actors()[0].damageAnimation && reaction.reacting);
    near(reaction.time,((180-156)/60.0+1.0/240)*1.25);
    targets(animation,assets,successor,clock);
    near(animation.modelOffset(0,reaction,animation.castPose(0)).y,
        assets.actors()[0].modelOffset.y-reaction.time/10*.5f);
    const auto* durable=animation.castPose(0).global.data();
    const auto* poseSlot=&animation.castPose(0);
    const auto saved=animation.castPose(0).global;
    auto overlap=rules("bite",0,2);
    CHECK(animation.motion(0,overlap,clock,nullptr,false).animation==&assets.actors()[0].physicalAnimation);
    clock.actionTick=900;
    CHECK(animation.motion(0,overlap,clock,nullptr,false).reacting);
    clock.presentationTick=5000; clock.battlePresentationTick=3;
    CHECK(animation.motion(0,successor,clock,nullptr,false).time==reaction.time);
    animation.reset();
    CHECK(animation.reactions()[0].startRulesTick==-1);
    waiting=after; waiting["action_delay"]=900;
    CHECK(!animation.actionAnimationPending(waiting,120));
    CHECK(animation.castPose(0).global.data()==durable && animation.castPose(0).global==saved);
    animation.captureReactions(before,before,100);
    CHECK(!animation.motion(0,successor,clock,nullptr,false).reacting);

    // Execution and same-step handoff retain the policy of the executed move.
    after=before; after["party"][0]["hp"]=50;
    after["current_action"]=successor["current_action"]; after["action_index"]=1;
    animation.captureReactions(before,after,100);
    CHECK(animation.reactions()[0].startRulesTick==156 && animation.reactions()[0].unscaledRootTravel);
    near(animation.reactions()[0].playbackRate,1.25f);
    clock.rulesTick=636; clock.presentationRemainderSeconds=0;
    CHECK(!animation.motion(0,after,clock,nullptr,false).reacting);
    animation.reset(); after=before; after["action_delay"]=198; after["party"][0]["hp"]=0;
    animation.captureReactions(before,after,100);
    for(int tick : {100,120,155}) {
        clock.rulesTick=tick;clock.presentationRemainderSeconds=0;
        const auto waitingForHit=animation.motion(0,after,clock,nullptr,false);
        CHECK(waitingForHit.animation!=&assets.actors()[0].faintAnimation);
        CHECK(waitingForHit.animation!=&assets.actors()[0].damageAnimation);
        CHECK(!animation.hidden(0,after,waitingForHit,clock));
    }
    CHECK(animation.reactions()[0].startRulesTick==156);
    CHECK(animation.reactions()[0].knockout && !animation.reactions()[0].unscaledRootTravel);
    near(animation.reactions()[0].playbackRate,1);
    waiting=after; waiting["action_delay"]=1000;
    CHECK(animation.actionAnimationPending(waiting,964));
    CHECK(!animation.actionAnimationPending(waiting,965)); // 10s faint + 210-tick recall.
    for (int tick : {156,157,211,212,755}) {
        clock.rulesTick=tick;
        auto faint=animation.motion(0,after,clock,nullptr,false);
        CHECK(faint.animation==&assets.actors()[0].faintAnimation && faint.reacting);
        CHECK(!animation.hidden(0,after,faint,clock));
        near(faint.time,(tick-156)/60.0f);
        CHECK(animation.faintRecallTick(0,after,tick)==-1);
    }
    clock.rulesTick=756;
    auto held=animation.motion(0,after,clock,nullptr,false);
    CHECK(held.animation==&assets.actors()[0].faintAnimation && !held.reacting);
    near(held.time,assets.actors()[0].faintDuration);
    CHECK(animation.faintRecallTick(0,after,756)==0 && !animation.hidden(0,after,held,clock));
    near(BattleRecall::scale(animation.faintRecallTick(0,after,792)),.5f);
    clock.rulesTick=815;
    CHECK(!animation.hidden(0,after,held,clock));
    clock.rulesTick=816;
    CHECK(animation.hidden(0,after,animation.motion(0,after,clock,nullptr,false),clock));
    CHECK(animation.faintRecallTick(4,after,800)==-1); // Trainers never recall.
    // Revival/replacement and reset must not inherit the previous KO.
    auto revived=after; revived["party"][0]["hp"]=50;
    animation.captureReactions(after,revived,817);
    CHECK(animation.faintRecallTick(0,revived,800)==-1);
    CHECK(!animation.reactions()[0].knockout);
    CHECK(!animation.hidden(0,revived,animation.motion(0,revived,clock,nullptr,false),clock));
    animation.reset();
    CHECK(animation.faintRecallTick(0,after,800)==-1);

    // Mixed group outcomes and attacker recoil KO each select their own reaction.
    auto spreadBefore=rules("swift",0,2), spreadAfter=spreadBefore;
    spreadBefore["current_action"]["targets"]={0,1,2,3};
    spreadAfter=spreadBefore;
    spreadAfter["party"][0]["hp"]=0; spreadAfter["party"][1]["hp"]=70;
    spreadAfter["party"][2]["hp"]=0; spreadAfter["party"][3]["hp"]=40;
    animation.captureReactions(spreadBefore,spreadAfter,100);
    clock={115,115,115,115,0,true};
    for (std::size_t i : {0u,2u}) {
        const auto selected=animation.motion(i,spreadAfter,clock,nullptr,false);
        CHECK(selected.animation==&assets.actors()[i].faintAnimation && !selected.attacking);
        CHECK(animation.reactions()[i].startRulesTick==115);
        CHECK(animation.faintRecallTick(i,spreadAfter,751)==36);
    }
    for (std::size_t i : {1u,3u}) {
        CHECK(!animation.reactions()[i].knockout);
        CHECK(animation.faintRecallTick(i,spreadAfter,736)==-1);
    }
    animation.reset();

    auto quickState=rules("quick-attack"); clock={80,80,80,80,0,true};
    const auto trail=animation.trail(quickState,clock);
    CHECK(trail.actor==0);
    CHECK(glm::length(animation.actorPosition(0,trail)-assets.actors()[0].position)>0);
    CHECK(&animation.sampleTrailPose(trail,3)!=&animation.castPose(0));
    CHECK(animation.ghostTime(trail,3)>=0 && trail.ghosts[3].alpha>0);
    quickState["current_action"]["actor"]=1;
    const auto rooted=animation.trail(quickState,clock);
    CHECK(animation.actorPosition(1,rooted)==assets.actors()[1].position);
    CHECK(animation.ghostPosition(1,rooted,3)==assets.actors()[1].position);
    clock.actionTick=196;
    for (const auto& sample : animation.trail(quickState,clock).ghosts) CHECK(sample.alpha==0);
    for (int rate : {15,30,60,120,144,240}) for (int frame=0;frame<=rate;++frame) {
        const double seconds=double(frame)/rate;
        const int tick=int(std::floor(seconds*60+1e-8));
        clock={tick,tick,tick,120,seconds-tick/60.0,true};
        targets(animation,assets,rules(),clock);
        CHECK(&animation.castPose(0)==poseSlot);
    }

    // Legacy scripted gestures retain their blend-in and recovery windows in
    // both authored cast and fallback stand-in sampling.
    cyberpunk::battle::BattleSequenceState sequence;
    sequence.gestureClip=8;
    auto standInInputs=inputs;
    standInInputs.castScene.reset(); standInInputs.castRoot.reset();
    BattleCameraDirector standInCamera;
    BattleAssets standInAssets(standInInputs,plugins,standInCamera);
    BattleAnimation standIn(standInAssets);
    for (int tick : {60,64,109,110,118,119}) {
        clock={tick,tick,0,0,1.0/240,false};
        const auto selected=animation.presentedMotion(4,Json(nullptr),clock,nullptr,false);
        CHECK(!animation.sampleCastPose(4,selected,clock,false,false,sequence).global.empty());
        CHECK(!standIn.sampleStandInPose(1,clock,sequence).global.empty());
    }
    const auto left=animation.castPose(0).global, right=animation.castPose(1).global;
    animation.swapPlayerPoses();
    CHECK(animation.castPose(0).global==right && animation.castPose(1).global==left);
    animation.swapPlayerPoses();

    if (arrivalOnly) {
        BattleArrival arrival(project/"config/scenes/outskirt_battle_opening.json",argv[3]);
        auto idle=rules(); idle["current_action"]=nullptr;
        clock={arrival.throwTick(4)+35,0,0,0,1.0/240,true};
        auto throwing=animation.presentedMotion(4,idle,clock,&arrival,true);
        CHECK(throwing.clip==2); near(throwing.time,(35+0.25)/60.0);
        clock.presentationTick=arrival.duration()-1;
        const auto trainerBefore=animation.presentedMotion(4,idle,clock,&arrival,true);
        clock.presentationTick=arrival.duration();
        const auto trainerAfter=animation.presentedMotion(4,idle,clock,&arrival,false);
        near(trainerAfter.time-trainerBefore.time,1.0f/60);
        near(animation.presentedMotion(0,idle,clock,&arrival,false).time,
            arrival.idleSeconds(0,clock.presentationTick+0.25));
        CHECK(clock.rulesTick==0 && clock.actionTick==0);
        std::cout<<"PASS arrival animation timing and camera handoff\n";
        return 0;
    }
    const auto sourceConfig=read(project/"config/scenes/outskirt_willie_battle_rules.json");
    Json sourceParty=Json::array();
    for(const auto& owner:sourceConfig["pokemon"])
        sourceParty.push_back({{"faint_presentation",cyberpunk::battle::faintPresentationJson(
            cyberpunk::battle::resolveFaintPresentation(sourceConfig["faint_sequence"],
                *cyberpunk::battle::readSequenceMarkers(owner)))}});

    // A ten-second replacement clip must not postpone the source hide/teardown.
    for(int index=0;index<4;++index) {
        animation.reset();
        auto prior=rules("tackle",index<2?2:0,index),ko=prior;
        ko["party"][index]["hp"]=0;
        ko["party"][index]["faint_presentation"]=sourceParty[index]["faint_presentation"];
        animation.captureReactions(prior,ko,100);
        const auto p=cyberpunk::battle::readFaintPresentation(sourceParty[index]["faint_presentation"]);
        ko["action_delay"]=1000;
        CHECK(animation.actionAnimationPending(ko,100+p.complete-2));
        CHECK(!animation.actionAnimationPending(ko,100+p.complete-1));
        CHECK(animation.statusVisible(index,ko,100+p.complete-1));
        CHECK(!animation.statusVisible(index,ko,100+p.complete));
        CHECK(!animation.statusVisible(index,ko,100+p.complete+120));
        CHECK(animation.statusVisible((index+1)%4,ko,100+p.complete));
        for(int age:{0,p.recallStart-1,p.recallStart,p.hide-1,p.hide,p.complete}) {
            clock={100+age,100+age,100+age,1000,0,true};
            const auto selected=animation.motion(index,ko,clock,nullptr,false);
            CHECK(selected.reacting);
            CHECK(animation.hidden(index,ko,selected,clock)==(age>=p.hide));
            CHECK(animation.faintRecallTick(index,ko,100+age)==std::max(-1,age-p.recallStart));
        }
    }
    animation.reset();
    auto mixed=rules("swift",0,2);
    mixed["current_action"]["targets"]={2,3};
    auto mixedKo=mixed;
    for(int i:{0,2}) {
        mixedKo["party"][i]["hp"]=0;
        mixedKo["party"][i]["faint_presentation"]=sourceParty[i]["faint_presentation"];
    }
    mixedKo["party"][3]["hp"]=80;
    animation.captureReactions(mixed,mixedKo,100);
    CHECK(animation.reactions()[0].startRulesTick==100); // Attacker recoil KO.
    CHECK(animation.reactions()[2].startRulesTick==115); // Shared visible contact.
    CHECK(!animation.reactions()[3].knockout && !animation.reactions()[1].knockout);
    // Survivor's long synthetic reaction also remains an independent completion gate.
    mixedKo["action_delay"]=1000;
    CHECK(animation.actionAnimationPending(mixedKo,451));
    CHECK(animation.actionAnimationPending(mixedKo,452));
    for(int i:{0,2}) {
        const auto start=animation.reactions()[i].startRulesTick;
        const auto plan=*animation.reactions()[i].faint;
        CHECK(animation.faintRecallTick(i,mixedKo,start+plan.recallStart)==0);
        clock={start+plan.hide,start+plan.hide,start+plan.hide,1000,0,true};
        CHECK(animation.hidden(i,mixedKo,animation.motion(i,mixedKo,clock,nullptr,false),clock));
    }
    animation.reset();CHECK(!animation.reactions()[0].faint && !animation.reactions()[2].faint);
    if (argc>=5) {
        BattleConstructionInputs nativeInputs;
        nativeInputs.fieldPath=inputs.fieldPath; nativeInputs.wesPath=inputs.wesPath;
        nativeInputs.castScene=(project/"config/scenes/outskirt_battle_preview.json").string();
        nativeInputs.castRoot=argc>=6 ? argv[5] : "D:/ProjectData/Games/PokemonCyberpunk/BattlePreview";
        nativeInputs.pokemonRoot=argc>=7 ? argv[6] : project.string(); nativeInputs.modelPlugin=argv[4];
        BattlePluginResources nativePlugins; BattleCameraDirector nativeCamera;
        BattleAssets nativeAssets(nativeInputs,nativePlugins,nativeCamera);
        BattleAnimation native(nativeAssets);
        // Exercise the real four clips/provider, including their different
        // durations, instead of only the ten-second synthetic fixture.
        const int expectedFaintTicks[]{280,248,326,100};
        for (int index=0;index<4;++index) {
            native.reset();
            const auto prior=rules("tackle",index<2?2:0,index);
            auto ko=prior;ko["party"][index]["hp"]=0;
            const auto schedule=sourceParty[index]["faint_presentation"];
            ko["party"][index]["faint_presentation"]=schedule;
            const int recallStart=schedule["recall_start"], hide=schedule["hide"], complete=schedule["complete"];
            native.captureReactions(prior,ko,100);
            const auto attachment=native.faintAttachment(index,nativePlugins.model());
            CHECK(attachment==native.faintAttachment(index,nativePlugins.model()));
            for(int c=0;c<3;++c)near(glm::length(glm::vec3(attachment[c])),1.f);
            CHECK(glm::distance(glm::vec3(attachment[3]),nativeAssets.actors()[index].position)<3.f);
            const int end=expectedFaintTicks[index];
            near(nativeAssets.actors()[index].faintDuration,end/60.f);
            for (int age : {0,1,recallStart-1,recallStart,hide-1,hide,end-1,end,complete}) {
                clock={100+age,100+age,100+age,1000,0,true};
                const auto motion=native.motion(index,ko,clock,nullptr,false);
                CHECK(motion.animation==&nativeAssets.actors()[index].faintAnimation);
                CHECK(motion.reacting==(age<end));
                near(motion.time,std::min(age/60.f,nativeAssets.actors()[index].faintDuration));
                CHECK(native.faintRecallTick(index,ko,100+age)==std::max(-1,age-recallStart));
                CHECK(native.hidden(index,ko,motion,clock)==(age>=hide));
                CHECK(native.faintAttachment(index,nativePlugins.model())==attachment);
                near(static_cast<float>(native.faintAge(index,ko,100+age)),static_cast<float>(age));
                const auto point=native.sampleAnimatedPart(index,ko,clock,nullptr,false,nativePlugins.model());
                CHECK(point && std::isfinite(point->y));
            }
        }
        native.reset();
        auto state=rules();
        for (const char* cue : {"bite","confusion","quick-attack"}) {
            state["current_action"]["vfx_cue"]=cue;
            for (int index : {0,1,3}) for (int delay : {0,80,120,180,240}) {
                state["current_action"]["actor"]=index;
                clock={delay,delay,delay,delay,1.0/240,true};
                const auto a=native.sampleAnimatedPart(index,state,clock,nullptr,false,nativePlugins.model());
                CHECK(a && a==native.sampleAnimatedPart(index,state,clock,nullptr,false,nativePlugins.model()));
                CHECK(std::isfinite(a->y));
            }
        }
        before=rules("confusion",1,0); after=before; after["party"][0]["hp"]=50;
        native.captureReactions(before,after,100); clock={180,180,180,198,1.0/240,true};
        const auto a=native.sampleAnimatedPart(0,after,clock,nullptr,false,nativePlugins.model());
        CHECK(a && a==native.sampleAnimatedPart(0,after,clock,nullptr,false,nativePlugins.model()));
    }
    SDL_Quit();
    std::cout << "Battle animation clocks, handoff, recovery, targets and durable poses passed\n";
    return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; SDL_Quit(); return 1; }
