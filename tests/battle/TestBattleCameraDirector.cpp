#include "game/battle/presentation/BattleCameraDirector.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace cyberpunk::battle::presentation;
using Json = nlohmann::json;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
glm::vec3 vec(const Json& j) { return {j[0].get<float>(),j[1].get<float>(),j[2].get<float>()}; }
Json evidence(const BattleCameraDirector& camera) {
    Json result; camera.writeState(result);
    const auto& p = camera.pose();
    result["pose"] = {p.position.x,p.position.y,p.position.z,p.lookTarget.x,p.lookTarget.y,p.lookTarget.z,p.verticalFovDegrees};
    result["phase"] = camera.phase();
    return result;
}
template<class F> void rejects(F action) {
    bool rejected = false;
    try { action(); } catch (const std::exception&) { rejected = true; }
    CHECK(rejected);
}

int main(int argc, char** argv) try {
    CHECK(argc == 2 || argc == 3);
    const auto document = Json::parse(std::ifstream(argv[1]));
    const auto measured = Json::parse(std::ifstream(std::filesystem::path(argv[1]).parent_path() /
        document.at("confusion_camera").get<std::string>()));
    BattleCameraDirector camera;
    camera.configure(document.at("move_camera_sequences"), measured);
    std::array<std::unordered_map<int, BattleWazaNativeTemplate>,6> templates;
    BattleCameraScene scene;
    scene.authored = true;
    for (std::size_t i=0; i<6; ++i) {
        const auto& source = document.at("actors")[i];
        auto& actor = scene.actors[i];
        actor.position = vec(source.at("position"));
        actor.focusHeight = source.at("focus_height");
        actor.yawRadians = glm::radians(source.at("yaw_degrees").get<float>());
        actor.cameraSourceHeightMax = source.at("camera_source_height_max");
        actor.cameraSourceSpan = source.at("camera_source_span");
        actor.nativeModel = source.contains("native_object");
        actor.cameraSourceFovKeys = source.value("camera_source_fov_keys",false);
        if (source.contains("camera_target_offset")) {
            actor.cameraTargetOffsetAuthored = true;
            actor.cameraTargetOffset = vec(source.at("camera_target_offset"));
        }
        if (i>=4) continue;
        actor.cameraClassifier = source.at("camera_classifier");
        actor.cameraModelId = source.value("camera_model_id",0);
        actor.cameraBoundMinY = source["camera_source_bounds"]["min_y"];
        actor.cameraBoundMaxY = source["camera_source_bounds"]["max_y"];
        actor.cameraBoundExtent = vec(source["camera_source_bounds"]["extent"]);
        for (const auto& t : source.at("camera_templates"))
            templates[i].emplace(t.at("index"),BattleWazaNativeTemplate{
                t.at("index"),t.at("count"),t.at("markers").get<std::array<int,3>>(),t.at("movement_frames")});
        camera.validateTemplates(templates[i]);
        actor.cameraTemplates = &templates[i];
    }
    scene.animatedPart = [&scene](int i,int tick,double remainder) -> std::optional<glm::vec3> {
        return scene.actors[i].position + glm::vec3(0,scene.actors[i].focusHeight +
            .02f*std::sin(float(tick/60.0+remainder)),0);
    };
    scene.attackCut = [](std::size_t,const cyberpunk::battle::MovePresentation&,int requested) { return requested; };
    Json rules={{"screen","command"},{"current_action",nullptr},{"party",Json::array()},
        {"turn",1},{"action_index",0},{"action_delay",0},{"last_move_hit",true}};
    for (int i=0; i<4; ++i) rules["party"].push_back({{"hp",100}});
    Json clearanceSamples=Json::array();
    // Relocating an arena must translate every camera, including recovered absolute shots.
    auto moved=scene;moved.origin={-8,0,-2};
    for(auto& actor:moved.actors) actor.position+=moved.origin;
    moved.animatedPart=[&moved](int i,int tick,double remainder)->std::optional<glm::vec3> {
        return moved.actors[i].position+glm::vec3(0,moved.actors[i].focusHeight+.02f*std::sin(float(tick/60.0+remainder)),0);
    };
    for(const std::string cue:{"", "bite", "confusion", "quick-attack", "growl", "reflect", "swift", "helping-hand"}) {
        BattleCameraDirector original,translated;
        original.configure(document.at("move_camera_sequences"),measured);
        translated.configure(document.at("move_camera_sequences"),measured);
        auto sampleRules=rules;
        if(!cue.empty()) {
            sampleRules["screen"]="resolving";
            sampleRules["current_action"]={{"kind","move"},{"actor",cue=="confusion"?1:0},{"target",2},{"targets",{2}},{"vfx_cue",cue}};
        }
        for(int tick=0;tick<(cue.empty()?2000:260);++tick) {
            sampleRules["action_delay"]=tick;
            original.advance(sampleRules,tick,scene);translated.advance(sampleRules,tick,moved);
            for(float aspect:{16.f/9,21.f/9}) {
                original.frame(sampleRules,tick,aspect,1./240,scene);translated.frame(sampleRules,tick,aspect,1./240,moved);
                if(glm::length(translated.pose().position-original.pose().position-moved.origin)>.001f ||
                   glm::length(translated.pose().lookTarget-original.pose().lookTarget-moved.origin)>.001f)
                    throw std::runtime_error("Arena camera translation failed: "+cue+" tick "+std::to_string(tick));
                if(argc==3 && aspect<2) {
                    auto& p=translated.pose();clearanceSamples.push_back({{"cue",cue},{"tick",tick},
                        {"position",{p.position.x,p.position.y,p.position.z}},
                        {"target",{p.lookTarget.x,p.lookTarget.y,p.lookTarget.z}}});
                }
                CHECK(std::abs(translated.pose().verticalFovDegrees-original.pose().verticalFovDegrees)<.001f);
            }
        }
    }
    if(argc==3) {std::ofstream f(argv[2]);f<<clearanceSamples.dump();}
    std::vector<Json> frames;
    bool sawIdle=false,sawFloor=false;
    for (int tick=0; tick<=2000; ++tick) {
        camera.frame(rules,tick,16.0f/9,0,scene);
        sawIdle |= camera.phase()=="idle"; sawFloor |= camera.phase()=="floor";
        frames.push_back(evidence(camera));
    }
    CHECK(sawIdle && sawFloor);
    camera.reset();
    for (int tick=0; tick<=2000; ++tick) {
        camera.frame(rules,tick,16.0f/9,0,scene);
        CHECK(evidence(camera)==frames[tick]);
    }
    camera.reset();
    rules["screen"]="call";
    for (int tick=0; tick<=2000; ++tick) {
        camera.frame(rules,tick,16.0f/9,0,scene);
        CHECK(evidence(camera)==frames[tick]);
    }
    camera.reset();
    rules["screen"]="resolving";
    rules["current_action"]={{"kind","move"},{"actor",0},{"target",2},{"targets",{2}},{"vfx_cue","bite"}};
    std::string previousMotionShot;
    for (int tick=0; tick<=220; ++tick) {
        rules["action_delay"]=tick;
        camera.advance(rules,tick,scene);
        camera.frame(rules,tick,16.0f/9,0,scene);
        const auto state=evidence(camera);
        const auto motionShot=camera.motionShot();
        if(tick==56 || tick==161) CHECK(motionShot!=previousMotionShot);
        previousMotionShot=motionShot;
        camera.frame(rules,tick,21.0f/9,1.0/240.0,scene);
        CHECK(camera.motionShot()==motionShot);
        CHECK(evidence(camera)["move_camera_random"]==state["move_camera_random"]);
        if(tick==55) CHECK(state["move_camera_phases"].empty());
        if(tick==56) CHECK(state["camera_subject"]==0 && state["move_camera_phases"].size()==1);
        if(tick==161) CHECK(state["camera_subject"]==2 && state["move_camera_phases"].size()==2);
    }
    CHECK(camera.effectPose(rules,1,scene.actors[2].position,16.0f/9).has_value());
    rules["last_move_hit"]=false;
    CHECK(!camera.effectPose(rules,1,scene.actors[2].position,16.0f/9));
    rules["last_move_hit"]=true;
    rules["action_index"]=1;
    CHECK(!camera.effectPose(rules,1,scene.actors[2].position,16.0f/9));
    // A short attack can cut early, but the recipient follow clock still starts
    // on its authored boundary rather than consuming three extra frames.
    camera.reset();
    scene.attackCut=[](std::size_t,const cyberpunk::battle::MovePresentation&,int requested){return requested-3;};
    rules["action_delay"]=158;
    camera.advance(rules,400,scene);
    auto phases=evidence(camera)["move_camera_phases"];
    CHECK(phases.size()==1 && phases[0]["subject"]==2);
    CHECK(phases[0]["start_rules_tick"]==403 && phases[0]["start_delay"]==161);
    scene.attackCut=[](std::size_t,const cyberpunk::battle::MovePresentation&,int requested){return requested;};
    rules["current_action"]["vfx_cue"]="swift";
    rules["current_action"]["targets"]={2,3};
    rules["action_index"]=2; rules["action_delay"]=223;
    camera.advance(rules,500,scene);
    camera.frame(rules,500,16.0f/9,0,scene);
    CHECK(evidence(camera)["camera_group"].size()==2);
    CHECK(evidence(camera)["move_camera_phases"].empty());
    CHECK(!camera.effectPose(rules,1,scene.actors[2].position,16.0f/9));
    camera.reset();
    auto quick=*cyberpunk::battle::findMovePresentation("quick-attack");
    quick.sequenceStartTick=32;quick.animationTick=32;quick.attackTick=32;
    quick.animationEndTick=137;quick.damageTick=137;quick.recoilTick=137;quick.resultTick=137;
    quick.completionTick=495;quick.targetCameraTick=117;
    rules["current_action"]["vfx_cue"]="quick-attack";
    rules["current_action"]["targets"]={2};
    rules["current_action"]["sequence"]=cyberpunk::battle::moveSequenceJson(quick);
    rules["action_index"]=3;
    for(int tick:{116,117}) {
        rules["action_delay"]=tick;camera.advance(rules,tick,scene);
        camera.frame(rules,tick,16.0f/9,0,scene);
        CHECK(evidence(camera)["camera_subject"]==(tick<117?0:2));
    }
    CHECK(evidence(camera)["move_camera_phases"][1]["start_delay"]==117);

    camera.reset();
    auto phased=*cyberpunk::battle::findMovePresentation("bite");
    phased.sequenceStartTick=72;phased.environmentStartTick=72;phased.animationTick=72;phased.attackTick=72;
    phased.animationEndTick=150;phased.recipientStartTick=150;
    phased.damageTick=173;phased.recoilTick=173;phased.resultTick=173;phased.completionTick=550;
    rules["current_action"]={{"kind","move"},{"actor",0},{"target",2},{"targets",{2}},
        {"vfx_cue","bite"},{"sequence",cyberpunk::battle::moveSequenceJson(phased)}};
    rules["action_index"]=4;
    for(int tick:{149,150,172}) {
        rules["action_delay"]=tick;camera.advance(rules,tick,scene);
        camera.frame(rules,tick,16.0f/9,0,scene);
        CHECK(evidence(camera)["camera_subject"]==(tick<150?0:2));
    }
    CHECK(evidence(camera)["move_camera_phases"][1]["start_delay"]==150);
    rules["last_move_hit"]=false;
    for(int tick:{173,174,175}) {
        rules["action_delay"]=tick;camera.advance(rules,tick,scene);
        camera.frame(rules,tick,16.0f/9,0,scene);
        CHECK(camera.phase()=="miss" && evidence(camera)["camera_subject"]==2);
        CHECK(!camera.effectPose(rules,1,scene.actors[2].position,16.0f/9));
    }
    rules["last_move_hit"]=true;

    for(const auto failure:{cyberpunk::battle::DamageFailure::Miss,cyberpunk::battle::DamageFailure::Immune}) {
        camera.reset();
        auto blocked=cyberpunk::battle::resolveDamageFailure(phased,failure,72);
        rules["current_action"]={{"kind","move"},{"actor",0},{"target",2},{"targets",{2}},
            {"vfx_cue","bite"},{"sequence",cyberpunk::battle::moveSequenceJson(blocked)},
            {"damage_outcomes",Json::array({{{"target",2},{"result",failure==cyberpunk::battle::DamageFailure::Miss?"miss":"immune"}}})}};
        const BattleRulesView filtered(rules);CHECK(filtered.impactTargets().empty());
        for(int tick=0;tick<blocked.completionTick;++tick) {
            rules["action_delay"]=tick;camera.advance(rules,tick,scene);
            camera.frame(rules,tick,16.0f/9,0,scene);
            CHECK(evidence(camera)["move_camera_phases"].size()==(tick>=72?1:0));
            if(tick>=72) CHECK(evidence(camera)["move_camera_phases"][0]["phase"]==2);
            CHECK(!camera.effectPose(rules,0,scene.actors[0].position,16.0f/9));
            CHECK(!camera.effectPose(rules,1,scene.actors[2].position,16.0f/9));
            CHECK(evidence(camera)["camera_subject"]==(tick<72?0:2));
            if(tick>=72)CHECK(camera.phase()==(failure==cyberpunk::battle::DamageFailure::Miss?"miss":"immune"));
        }
    }

    for(const auto failure:{cyberpunk::battle::SupportFailure::Miss,cyberpunk::battle::SupportFailure::StatAtMinimum}) {
        for(bool group:{false,true}) {
            camera.reset();auto blocked=*cyberpunk::battle::findMovePresentation("growl");
            blocked.sequenceStartTick=72;
            blocked=cyberpunk::battle::resolveSupportFailure(blocked,failure,72);
            rules["current_action"]={{"kind","move"},{"actor",0},{"target",2},
                {"targets",group?Json::array({2,3}):Json::array({2})},{"vfx_cue","growl"},
                {"sequence",cyberpunk::battle::moveSequenceJson(blocked)}};
            for(int tick=0;tick<blocked.completionTick;++tick) {
                rules["action_delay"]=tick;camera.advance(rules,tick,scene);
                camera.frame(rules,tick,16.0f/9,0,scene);
                const bool miss=failure==cyberpunk::battle::SupportFailure::Miss;
                CHECK(evidence(camera)["move_camera_phases"].size()==(!group && miss && tick>=104?1:0));
                CHECK(!camera.effectPose(rules,0,scene.actors[0].position,16.0f/9));
                CHECK(evidence(camera)["camera_group"].size()==(group && miss && tick>=104?2:0));
                if(!group || !miss)CHECK(evidence(camera)["camera_subject"]==(!miss || tick<104?0:2));
                if(tick>=104 && !group)CHECK(camera.phase()==
                    (failure==cyberpunk::battle::SupportFailure::Miss?"miss":"failure"));
            }
        }
    }
    // Failure bypasses registered success cameras, even with stale hit state.
    for(const char* name:{"moonlight","helping-hand","reflect","growl","tail-whip"}) {
        camera.reset();
        auto failed=*cyberpunk::battle::findMovePresentation(name);
        failed.sequenceStartTick=72;
        failed=cyberpunk::battle::resolveSupportFailure(failed,cyberpunk::battle::SupportFailure::FullHp,72);
        rules["current_action"]={{"kind","move"},{"actor",0},{"target",2},{"targets",{2,3}},
            {"vfx_cue",name},{"sequence",cyberpunk::battle::moveSequenceJson(failed)}};
        for(int tick=0;tick<failed.completionTick;++tick) {
            rules["action_delay"]=tick;
            camera.advance(rules,tick,scene);camera.frame(rules,tick,16.0f/9,0,scene);
            CHECK(camera.phase()=="failure");
            CHECK(evidence(camera)["camera_subject"]==0);
            CHECK(evidence(camera)["move_camera_phases"].size()==(tick>=104?1:0));
            CHECK(evidence(camera)["camera_group"].empty());
            CHECK(!camera.effectPose(rules,0,scene.actors[0].position,16.0f/9));
        }
    }
    for(const char* id:{"stat-down-red","stat-down-green","item-recovery","stat-up-gray"}) {
        for(const auto recipients:{Json::array({1}),Json::array({2,3})}) {
            camera.reset();
            rules["current_action"]={{"kind","move"},{"actor",0},{"target",2},{"targets",{2,3}},{"vfx_cue","growl"}};
            rules["action_delay"]=300;
            rules["utility_effect"]={{"id",id},{"start_tick",300},{"targets",recipients}};
            camera.advance(rules,300,scene);camera.frame(rules,300,16.0f/9,0,scene);
            CHECK(camera.phase()=="utility");
            CHECK(evidence(camera)["camera_group"].size()==(recipients.size()==2?2:0));
            if(recipients.size()==1)CHECK(evidence(camera)["camera_subject"]==recipients[0]);
        }
    }

    rules.erase("utility_effect");
    // Result resources share the existing procedural camera with their own
    // source kind/flags; they cannot inherit the preceding attack template.
    for(int owner=0;owner<4;++owner) {
        for(const char* id:{"stat-down-red","stat-down-green","stat-up-gray","item-recovery","miss","immune","full-hp","cap","no-ally","barrier"}) {
            const std::string kind=id;
            const bool fail=kind=="miss" || kind=="immune" || kind=="full-hp" || kind=="cap" || kind=="no-ally" || kind=="barrier";
            auto r=rules;
            r["current_action"]={{"kind",fail?"move":kind=="item-recovery"?"item":"call"},
                {"actor",(owner+2)%4},{"target",owner},{"targets",{owner}},{"vfx_cue",fail?"growl":""}};
            r.erase("utility_effect");
            int start=100;
            if(fail) {
                auto m=*cyberpunk::battle::findMovePresentation("growl");m.sequenceStartTick=72;
                if(kind=="immune")m=cyberpunk::battle::resolveDamageFailure(m,cyberpunk::battle::DamageFailure::Immune,72);
                else m=cyberpunk::battle::resolveSupportFailure(m,
                    kind=="miss"?cyberpunk::battle::SupportFailure::Miss:
                    kind=="cap"?cyberpunk::battle::SupportFailure::StatAtMinimum:
                    kind=="no-ally"?cyberpunk::battle::SupportFailure::NoAlly:
                    kind=="barrier"?cyberpunk::battle::SupportFailure::BarrierActive:
                    cyberpunk::battle::SupportFailure::FullHp,72);
                start=m.resultTick;
                r["current_action"]["sequence"]=cyberpunk::battle::moveSequenceJson(m);
                if(kind=="full-hp" || kind=="no-ally")r["current_action"]["actor"]=owner;
                if(kind=="no-ally") {
                    r["current_action"]["target"]=-1;r["current_action"]["targets"]=Json::array();
                }
            } else r["utility_effect"]={{"id",kind},{"start_tick",start},{"targets",{owner}}};
            camera.reset();
            BattleCameraDirector shifted;
            shifted.configure(document.at("move_camera_sequences"),measured);
            Json saved;
            for(int tick=0;tick<=start+20;++tick) {
                r["action_delay"]=tick;
                camera.advance(r,tick,scene);shifted.advance(r,tick,moved);
                camera.frame(r,tick,16.f/9,0,scene);shifted.frame(r,tick,16.f/9,0,moved);
                const auto state=evidence(camera);
                const bool native=tick>=start && kind!="cap";
                CHECK(state["move_camera_phases"].size()==(native?1:0));
                if(native) {
                    const auto& p=state["move_camera_phases"][0];
                    CHECK(p["phase"]==2 && p["subject"]==owner && p["template_index"]==0);
                    CHECK(p["start_delay"]==start);
                    CHECK(p["motion"].get<int>()>=0 && p["motion"].get<int>()<=3);
                    CHECK(state["camera_subject"]==owner);
                    CHECK(!camera.effectPose(r,0,scene.actors[owner].position,16.f/9));
                }
                CHECK(glm::length(shifted.pose().position-camera.pose().position-moved.origin)<.001f);
                const auto shot=camera.motionShot();
                camera.advance(r,tick,scene);camera.frame(r,tick,16.f/9,0,scene);
                CHECK(evidence(camera)==state);
                camera.frame(r,tick,21.f/9,1./240,scene);
                CHECK(camera.motionShot()==shot);
                CHECK(evidence(camera)["move_camera_random"]==state["move_camera_random"]);
                if(tick==start+20)saved=state;
            }
            // A new action with the same kind gets one new result selection;
            // cancellation/reset cannot retain the previous cached shot.
            r["action_index"]=r["action_index"].get<int>()+1;
            r["action_delay"]=start;
            camera.advance(r,start+21,scene);camera.frame(r,start+21,16.f/9,0,scene);
            if(kind!="cap") CHECK(evidence(camera)["move_camera_random"]["draw_count"].get<int>()>
                saved["move_camera_random"]["draw_count"].get<int>());
            camera.stop();CHECK(evidence(camera)["move_camera_phases"].empty());
            camera.reset();CHECK(evidence(camera)["move_camera_random"]["draw_count"]==0);
        }
    }
    rules.erase("utility_effect");
    const auto before=evidence(camera);
    auto broken=document.at("move_camera_sequences"); broken.erase("bite");
    rejects([&]{camera.configure(broken,measured);});
    CHECK(evidence(camera)==before);
    rejects([&]{camera.validateTemplates({});});
    camera.reset();
    CHECK(evidence(camera)["move_camera_phases"].empty());
    CHECK(evidence(camera)["camera_group"].empty());
    CHECK(evidence(camera)["move_camera_random"]["state"]==64);
    camera.stop(); CHECK(camera.phase()=="complete");
    std::cout << "PASS camera reset/replay, idle, move cuts, render remainder, miss, group and configuration contracts\n";
    return 0;
} catch (const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
