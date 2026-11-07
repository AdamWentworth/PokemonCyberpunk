#include "game/battle/BattleSession.h"
#include "game/battle/QuickAttackTrail.h"
#include "game/battle/BattleSequenceTiming.h"
#include <fstream>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace cyberpunk::battle;
using nlohmann::json;
void check(bool ok, std::source_location where = std::source_location::current()) {
    if (!ok) throw std::runtime_error("Starter contract line " + std::to_string(where.line()));
}
json shipped() { std::ifstream f(CYBERPUNK_STARTER_CONFIG); return json::parse(f); }
json definition(const char* name) {
    const auto config = shipped();
    for (const auto& p : config["pokemon"])
        for (const auto& m : p["moves"]) if (m["name"] == name) return m;
    throw std::runtime_error(name);
}
json quiet() {
    auto c = shipped();
    for (auto& p : c["pokemon"]) {
        p["max_hp"] = 999; p["hp"] = 400; p["speed"] = 1;
        p["moves"] = json::array({{{"name","Wait"},{"type","normal"},
            {"category","physical"},{"power",1},{"accuracy",100},{"pp",99},{"priority",-6}}});
    }
    return c;
}
void commands(BattleSession& b, bool callFirst = false) {
    for (int n = 0; n < 2 && b.state()["screen"] == "command"; ++n) {
        if (callFirst && b.state()["actor"] == 0) { b.select(3); b.select(0); continue; }
        b.select(0); b.select(0);
        if (b.state()["screen"] == "target") b.select(0);
    }
    check(b.state()["screen"] == "resolving");
}
void until(BattleSession& b, int actor, int delay) {
    for (int t = 0; t < 10000; ++t) {
        const auto s = b.state();
        if (s["current_action"].is_object() && s["current_action"]["actor"] == actor &&
            s["action_delay"] == delay) return;
        check(s["screen"] == "resolving"); b.step();
    }
    check(false);
}
MovePresentation resolved(BattleSession& b,int actor) {
    for(int t=0;t<10000;++t) {
        const auto state=b.state();const auto& action=state["current_action"];
        if(action.is_object() && action["actor"]==actor) {
            const auto* found=findMovePresentation(action["vfx_cue"].get<std::string>());
            if(!found)throw std::runtime_error("Resolved unregistered cue "+action.dump());
            auto cue=*found;
            readMoveSequence(cue,action["sequence"]);
            return cue;
        }
        check(state["screen"]=="resolving");b.step();
    }
    throw std::runtime_error("Action was never resolved");
}
void finish(BattleSession& b) {
    for (int t = 0; t < 10000 && b.state()["screen"] == "resolving"; ++t) b.step();
    check(b.state()["screen"] == "command");
}
void supportFailureContracts() {
    for(int actor=0;actor<4;++actor) for(const char* name:{"Moonlight","Morning Sun","Helping Hand"}) {
        auto c=quiet();
        c["pokemon"][actor]["moves"][0]=definition(name);c["pokemon"][actor]["speed"]=999;
        const bool heal=std::string_view(name)!="Helping Hand";
        if(heal)c["pokemon"][actor]["hp"]=999;
        else c["pokemon"][actor^1]["hp"]=0;
        BattleSession b(c);commands(b);
        const auto cue=resolved(b,actor);
        check(cue.failure==(heal?SupportFailure::FullHp:SupportFailure::NoAlly));
        check(cue.damageTick==72 && cue.resultTick==(heal?104:72));
        check(cue.completionTick==(heal?176:144));
        check(cue.motion==AttackMotion::Idle && !cue.packages[0] && !cue.packages[1]);
        check(!cue.waitForEffectCompletion && cue.environmentStartTick==0 && cue.healTick==0);
        until(b,actor,71);
        const int pp=b.state()["party"][actor]["moves"][0]["pp"];
        b.step();check(b.state()["party"][actor]["moves"][0]["pp"]==pp-1);
        check(!b.state()["last_move_succeeded"].get<bool>() && b.state()["pending_heal"]==0);
        until(b,actor,cue.resultTick);
        check(b.state()["message_end"]==cue.resultTick+64);
        check(b.state()["result_message"]==(heal?
            c["pokemon"][actor]["name"].get<std::string>()+"'s HP is full!":"But it failed!"));
        const auto observed=b.state();for(int i=0;i<10;++i)check(b.state()==observed);
        until(b,actor,cue.completionTick-1);b.step();
        check(b.state()["current_action"]["actor"]!=actor && b.state()["action_delay"]==0);
        b.reset();check(b.state()["current_action"].is_null() && b.state()["pending_heal"]==0);
    }
    // Queued choices are re-evaluated at their own turn, after the ally acted.
    auto c=quiet();c["pokemon"][0]["moves"][0]=definition("Helping Hand");
    c["pokemon"][0]["moves"][0]["priority"]=0;c["pokemon"][1]["speed"]=999;
    BattleSession late(c);late.select(0);late.select(0);late.select(3);late.select(2);
    check(resolved(late,0).failure==SupportFailure::NoAlly);
    until(late,0,72);check(late.state()["result_message"]=="But it failed!");
    // Same-turn Reflect: only the first caster may start the barrier resource.
    c=quiet();
    for(int i:{0,1})c["pokemon"][i]["moves"][0]=definition("Reflect");
    BattleSession barrier(c);commands(barrier);check(resolved(barrier,0).failure==SupportFailure::None);
    const auto second=resolved(barrier,1);check(second.failure==SupportFailure::BarrierActive);
    check(second.completionTick==144);until(barrier,1,72);
    check(barrier.state()["result_message"]=="But it failed!");
    // Partial capped groups keep the successful caller; fully capped groups
    // use the 32 + 64 caller and do not wait for a suppressed Growl/Tail Whip.
    for(const char* name:{"Growl","Tail Whip"}) {
        auto input=quiet();input["pokemon"][2]["moves"][0]=definition(name);
        input["pokemon"][2]["moves"][0]["accuracy"]=30;input["pokemon"][2]["speed"]=999;
        input["pokemon"][2]["moves"][0]["pp"]=99;
        const char* stat=std::string_view(name)=="Growl"?"attack_stage":"defense_stage";
        BattleSession b(input);bool partial=false,all=false;
        for(int turn=0;turn<60 && !all;++turn) {
            commands(b);const auto cue=resolved(b,2);const auto before=b.state();
            const bool a=before["party"][0][stat]==-6,other=before["party"][1][stat]==-6;
            if(a!=other) partial=true;
            const auto outcomes=before["current_action"]["stat_outcomes"];
            const bool anyChanged=std::any_of(outcomes.begin(),outcomes.end(),
                [](const auto& o){return o["result"]=="changed";});
            const bool anyMiss=std::any_of(outcomes.begin(),outcomes.end(),
                [](const auto& o){return o["result"]=="miss";});
            check(cue.failure==(anyChanged?SupportFailure::None:
                anyMiss?SupportFailure::Miss:SupportFailure::StatAtMinimum));
            if(a && other) {
                all=true;check(!anyChanged);
                check(cue.resultTick==104 && cue.completionTick==(anyMiss?176:168) && cue.damageTick==72);
                until(b,2,72);check(!b.state()["last_move_succeeded"].get<bool>());
                check(b.state()["party"][0][stat]==-6 && b.state()["party"][1][stat]==-6);
                until(b,2,104);check(b.state()["message_kind"]=="result");
                until(b,2,cue.completionTick-1);b.step();check(b.state()["current_action"]["actor"]!=2);
            }
            finish(b);
        }
        check(partial && all);
    }
}

void focusContracts() {
    check(std::abs(accuracyStageMultiplier(1)-4.0f/3.0f)<1e-5f);
    check(accuracyStageMultiplier(6)==3 && accuracyStageMultiplier(20)==3);
    check(std::abs(accuracyStageMultiplier(-1)-.75f)<1e-5f);
    check(std::abs(callHitChance(70*accuracyStageMultiplier(1),0,false)-93.3333f)<.001f);
    check(std::abs(callHitChance(70*accuracyStageMultiplier(1),.4f,false)-56)<.001f);
    auto c=quiet(); c["pokemon"][1]["hp"]=0;c["pokemon"][3]["hp"]=0;
    BattleSession b(c);const auto pp=b.state()["party"][0]["moves"];
    for(int turn=1;turn<=7;++turn) {
        b.select(3);b.select(2);
        check(b.state()["screen"]=="resolving");
        check(b.state()["party"][0]["accuracy_stage"]==std::min(6,turn-1));
        until(b,0,135);
        check(b.state()["party"][0]["accuracy_stage"]==std::min(6,turn-1));
        b.step();auto result=b.state();
        check(result["party"][0]["accuracy_stage"]==std::min(6,turn));
        check(result["current_action"]["call_command"]=="focus");
        check(result["party"][0]["defense_command"]=="none" && result["defense_events"].empty());
        check(result["last_move_succeeded"]==(turn<=6));
        if(turn<=6) {
            check(result["utility_effect"]==json({{"id","stat-up-gray"},{"start_tick",136},{"targets",{0}}}));
            for(int read=0;read<5;++read)check(b.state()==result);
        } else check(result["utility_effect"].is_null());
        check(result["message_lines"]==json::array({turn<=6 ?
            "Umbreon's accuracy rose!" : "Umbreon's accuracy won't go higher!"}));
        finish(b);
        check(b.state()["turn"]==turn+1 && b.state()["party"][0]["moves"]==pp);
        check(b.state()["utility_effect"].is_null());
        check(b.state()["party"][0]["accuracy_stage"]==std::min(6,turn));
        check(b.state()["party"][2]["accuracy_stage"]==0);
    }
    b.reset();check(b.state()["party"][0]["accuracy_stage"]==0);
    // Same turn/RNG schedule with and without refocusing: it changes a real attack result.
    auto attackAfterCall=[&](int command) {
        auto input=c;
        input["pokemon"][0]["moves"][0]=definition("Tackle");
        input["pokemon"][0]["moves"][0]["accuracy"]=35;
        BattleSession session(input);session.select(3);session.select(command);finish(session);
        commands(session);
        until(session,0,resolved(session,0).damageTick);
        return session.state();
    };
    const auto focused=attackAfterCall(2),plain=attackAfterCall(1);
    check(focused["last_move_hit"]==true && plain["last_move_hit"]==false);
}
void callDefenseContracts() {
    for(const auto& [speed,expected]:std::array<std::pair<int,float>,9>{{
        {50,0.0f},{100,0.0f},{110,.15f},{125,.25f},{150,.4f},{200,.6f},{250,.75f},{400,.9f},{9999,.9f}}})
        check(std::abs(callDodgeChance(speed,100)-expected)<1e-5f);
    float previous=0;
    for(int speed=1;speed<=1000;++speed) {
        const float value=callDodgeChance(speed,100);
        check(value>=previous && value<=.9f); previous=value;
    }
    check(std::abs(callHitChance(70,.3f,false)-49)<1e-5f);
    check(callHitChance(1,.9f,true)==100);
    check(std::abs(callBlockReduction(100,100)-.5f)<1e-5f);
    check(std::abs(callBlockReduction(1,999)-.2f)<1e-5f);
    check(std::abs(callBlockReduction(9999,1)-.9f)<1e-5f);
    check(callBlockReduction(300,100)>callBlockReduction(100,100));
    check(callBlockReduction(100,300)<callBlockReduction(100,100));

    auto setup=[](const char* move) {
        auto c=quiet();
        c["pokemon"][1]["hp"]=0; c["pokemon"][3]["hp"]=0;
        c["pokemon"][0]["type"]="normal";c["pokemon"][2]["type"]="normal";
        c["pokemon"][0]["speed"]=400;c["pokemon"][2]["speed"]=100;
        c["pokemon"][2]["moves"][0]=definition(move);
        c["pokemon"][2]["moves"][0]["priority"]=0;
        return c;
    };
    auto observe=[](json c,int command) {
        BattleSession b(c);const auto pp=b.state()["party"][0]["moves"];
        if(command<0)commands(b);
        else { b.select(3); b.select(command); }
        const auto cue=resolved(b,2);until(b,2,cue.damageTick);
        const auto hit=b.state();
        if(command>=0) {
            check(hit["party"][0]["moves"]==pp);
            for(int read=0;read<5;++read)check(b.state()==hit);
        }
        finish(b);check(b.state()["party"][0]["defense_command"]=="none");
        check(b.state()["party"][0]["accuracy_stage"]==0);
        return hit;
    };
    auto c=setup("Tackle");c["pokemon"][2]["moves"][0]["accuracy"]=70;
    auto s=observe(c,0);
    check(s["party"][0]["hp"]==400 && s["defense_events"][0]["kind"]=="dodge");
    check(s["message_lines"]==json::array({"Umbreon dodged!"}));
    check(observe(c,-1)["party"][0]["hp"]<400);
    c["pokemon"][2]["moves"][0]["priority"]=1;
    s=observe(c,0);
    check(s["party"][0]["hp"]<400 && s["party"][0]["defense_command"]=="none");
    for(int speed:{50,100}) {
        c=setup("Tackle");c["pokemon"][0]["speed"]=speed;s=observe(c,0);
        check(s["party"][0]["hp"]<400 && s["defense_events"].empty());
    }
    c=setup("Tackle");c["pokemon"][2]["moves"][0]["accuracy"]=1;
    s=observe(c,0);check(s["party"][0]["hp"]==400 && s["defense_events"].empty());
    check(s["message_lines"]==json::array({"Zigzagoon's attack missed!"}));
    c["pokemon"][2]["moves"][0]["always_hits"]=true;
    s=observe(c,0);check(s["party"][0]["hp"]<400 && s["defense_events"].empty());
    c=setup("Swift");c["pokemon"][2]["moves"][0]["accuracy"]=1;
    s=observe(c,0);check(s["party"][0]["hp"]<400 && s["defense_events"].empty());

    // Slow physical specialist: early Block works even against a fast priority attack,
    // while its weak special axis remains vulnerable.
    for(const char* move:{"Tackle","Swift"}) {
        c=setup(move);c["pokemon"][0]["speed"]=1;c["pokemon"][2]["speed"]=999;
        c["pokemon"][2]["moves"][0]["priority"]=1;
        c["pokemon"][0]["defense"]=400;c["pokemon"][0]["special_defense"]=25;
        c["pokemon"][2]["attack"]=100;c["pokemon"][2]["special_attack"]=100;
        const auto ordinary=observe(c,-1);s=observe(c,1);
        check(s["party"][0]["defense_command"]=="block");
        const int full=400-ordinary["party"][0]["hp"].get<int>();
        const int blocked=400-s["party"][0]["hp"].get<int>();
        check(blocked>0 && blocked<full && s["defense_events"][0]["kind"]=="block");
        const float expected=std::string(move)=="Tackle"?.8f:.2f;
        check(std::abs(s["defense_events"][0]["reduction"].get<float>()-expected)<1e-5f);
        check(s["defense_events"][0]["prevented_damage"]==full-blocked);
    }
    c=setup("Confusion");c["pokemon"][0]["type"]="dark";
    s=observe(c,1);check(s["party"][0]["hp"]==400 && s["defense_events"].empty());
    c=setup("Tackle");c["pokemon"][2]["moves"][0]["current_pp"]=0;
    s=observe(c,0);
    check(s["current_action"]["move"]=="Struggle" && s["party"][0]["hp"]==400 &&
          s["party"][2]["hp"]==400); // Missed fallback moves must not inflict recoil.
    c=setup("Tackle");c["pokemon"][0]["defense"]=999;
    c["pokemon"][2]["attack"]=1;s=observe(c,1);
    check(s["party"][0]["hp"]<400); // Block never turns non-immune damage into zero.
    c=setup("Tackle");c["pokemon"][2]["attack"]=999;c["pokemon"][0]["hp"]=1;
    BattleSession lethal(c);lethal.select(3);lethal.select(1);
    for(int t=0;t<10000 && lethal.state()["screen"]=="resolving";++t)lethal.step();
    check(lethal.state()["outcome"]=="defeat" && lethal.state()["party"][0]["defense_command"]=="none");

    c=setup("Bite");const auto neutral=observe(c,1);
    c["pokemon"][0]["type"]="psychic";const auto weak=observe(c,1);
    check(weak["party"][0]["hp"]<neutral["party"][0]["hp"]);
    check(weak["last_move_effectiveness"]==2.0f);

    c=setup("Tackle");c["pokemon"][0]["defense"]=400;c["pokemon"][2]["attack"]=100;
    c["pokemon"][3]["hp"]=400;
    c["pokemon"][3]["moves"]=json::array({definition("Tail Whip")});
    c["pokemon"][3]["moves"][0]["priority"]=5;
    s=observe(c,1);
    check(s["party"][0]["defense_stage"]==-1);
    check(std::abs(s["defense_events"][0]["reduction"].get<float>()-266.0f/366.0f)<1e-5f);

    c=setup("Tackle");const int ordinaryDamage=400-observe(c,-1)["party"][0]["hp"].get<int>();
    c["pokemon"][0]["moves"][0]=definition("Reflect");
    BattleSession reflection(c);commands(reflection);finish(reflection);
    reflection.select(3);reflection.select(1);
    until(reflection,2,resolved(reflection,2).damageTick);
    const auto reflectHit=reflection.state();
    check(reflectHit["defense_events"][0]["damage_before_block"]==std::max(1,ordinaryDamage/2));
    check(reflectHit["defense_events"][0]["damage_after_block"].get<int>()<
          reflectHit["defense_events"][0]["damage_before_block"].get<int>());

    // Defenses don't carry into the next turn; opening/cancelling the menu doesn't activate them.
    c=setup("Tackle");BattleSession b(c);
    b.select(3);check(b.state()["party"][0]["defense_command"]=="none");b.back();
    b.select(3);b.select(1);until(b,0,136);
    check(b.state()["party"][0]["defense_command"]=="block");
    b.abort();check(b.state()["party"][0]["defense_command"]=="none");
    b.reset();check(b.state()["defense_events"].empty());
}
void faintSourceContracts() {
    const auto c=shipped();
    BattleSession b(c);const auto party=b.state()["party"];
    const int starts[]{182,150,230,66};
    const int hides[]{258,226,306,142};
    const int ends[]{289,257,337,173};
    for(int i=0;i<4;++i) {
        const auto p=readFaintPresentation(party[i]["faint_presentation"]);
        check(p.recallStart==starts[i] && p.hide==hides[i] && p.complete==ends[i]);
        check(p.scaleStart==starts[i]+57 && p.scaleEnd==starts[i]+77);
        check(p.sounds[0]==starts[i] && p.sounds[1]==hides[i]);
        check(p.scale(p.scaleStart)==1 && p.scale(p.scaleEnd)==0);
        check(std::abs(p.scale(starts[i]+67)-.5f)<1e-6f);
    }
    for(bool both:{false,true}) {
        auto group=quiet();
        group["pokemon"][0]["moves"][0]=definition("Swift");
        group["pokemon"][0]["speed"]=999;
        group["pokemon"][2]["hp"]=1;
        if(both)group["pokemon"][3]["hp"]=1;
        BattleSession battle(group);commands(battle);
        const auto cue=resolved(battle,0);
        until(battle,0,cue.recoilTick);
        const auto hit=battle.state();
        check(hit["fainted_recipients"].size()==(both?2:1));
        check(hit["result_message"]==(both?"Zigzagoon and Poochyena fainted!":"Zigzagoon fainted!"));
        until(battle,0,cue.recoilTick+63);check(battle.state()["message_visible"]);
        battle.step();check(!battle.state()["message_visible"]);
        check(battle.state()["minimum_action_completion_tick"].get<int>()>=cue.recoilTick+337);
        until(battle,0,std::max(cue.completionTick,cue.recoilTick+337)-1);
        check(battle.state()["action_index"]==0);
        battle.step();
        check(battle.state()["action_index"]!=0 || battle.state()["screen"]=="result");
        battle.reset();check(battle.state()["fainted_recipients"].empty());
    }
    auto swapped=c;std::swap(swapped["pokemon"][0]["sequence_markers"],swapped["pokemon"][3]["sequence_markers"]);
    BattleSession other(swapped);
    check(other.state()["party"][0]["faint_presentation"]==party[3]["faint_presentation"]);
    auto reject=[](json invalid) {
        bool threw=false;try { BattleSession b(invalid); } catch(const std::exception&) { threw=true; }
        check(threw);
    };
    auto invalid=c;invalid.erase("faint_sequence");reject(invalid);
    invalid=c;invalid["faint_sequence"]["hide_entry"]=8;reject(invalid);
    invalid=c;invalid["faint_sequence"]["sound_entries"][0]=4;reject(invalid);
    invalid=c;invalid["faint_sequence"]["scale_end"]=0;reject(invalid);
    invalid=c;invalid["faint_sequence"]["message_ticks"]=90;reject(invalid);
}
void narrationContracts() {
    // Source caller contract: no open means no wait; a result closes on tick 64.
    BattleNarration n;
    n.open(NarrationKind::Result,"",12,64); check(n.completionTick()==0);
    n.open(NarrationKind::Result,"result",12,64);
    n.open(NarrationKind::Faint,"faint",20,64);
    check(n.active(11)==nullptr && n.active(12)->text=="result");
    check(n.active(75)->text=="result" && n.active(76)->text=="faint");
    check(n.active(139)->text=="faint" && n.active(140)==nullptr);
    n.clear(); check(n.active(12)==nullptr && n.completionTick()==0);
    for (int actor=0;actor<4;++actor) {
        for (const char* outcome : {"neutral","miss","immune","resisted","super"}) {
            auto c=quiet();
            const bool psychic=std::string(outcome)=="immune" || std::string(outcome)=="resisted";
            c["pokemon"][actor]["moves"][0]=definition(psychic?"Confusion":"Bite");
            c["pokemon"][actor]["speed"]=999;
            // Reserved-looking words in names must never be parsed as log syntax.
            c["pokemon"][actor]["name"]="USED ON - MISSED";
            const int target=actor<2?2:1;
            c["pokemon"][target]["type"]=std::string(outcome)=="super" || std::string(outcome)=="resisted" ?
                "psychic" : std::string(outcome)=="immune" ? "dark" : "normal";
            if(std::string(outcome)=="miss") c["pokemon"][actor]["moves"][0]["accuracy"]=1;
            BattleSession b(c);commands(b);const auto cue=resolved(b,actor);
            const auto initial=b.state();
            check(initial["message_kind"]=="announcement");
            check(initial["message_lines"][0]=="USED ON - MISSED used");
            check(initial["message_end"]==cue.sequenceStartTick);
            until(b,actor,cue.sequenceStartTick-1);check(b.state()["message_visible"]);
            if(cue.damageTick>cue.sequenceStartTick) {
                b.step();check(b.state()["message_lines"].empty());
                until(b,actor,cue.damageTick-1);check(b.state()["message_lines"].empty());
            }
            b.step();const auto hit=b.state();
            if(std::string(outcome)=="neutral") {
                check(hit["last_move_hit"] && hit["message_lines"].empty());
            } else {
                check(hit["message_end"]==cue.damageTick+64);
                check(hit["message_visible"]);
                const std::string expected=std::string(outcome)=="miss" ? "USED ON - MISSED's attack missed!" :
                    std::string(outcome)=="immune" ? "It doesn't affect "+c["pokemon"][target]["name"].get<std::string>()+"..." :
                    std::string(outcome)=="resisted" ? "It's not very effective..." : "It's super effective!";
                check(hit["message_lines"]==json::array({expected}));
                for(int read=0;read<10;++read)check(b.state()==hit);
                until(b,actor,cue.damageTick+63);check(b.state()["message_visible"]);
                b.step();
                if(b.state()["current_action"]["actor"]==actor) check(b.state()["message_lines"].empty());
            }
            b.abort();check(b.state()["message_lines"]==json::array({"BATTLE ENDED"}));
            b.reset();check(b.state()["message_kind"]=="none");
        }
    }
    // A long effect must not keep a support/failure message open indefinitely.
    for(const char* move:{"Reflect","Moonlight","Helping Hand","Growl","Tail Whip"}) {
        auto c=quiet(); c["pokemon"][0]["moves"][0]=definition(move);c["pokemon"][0]["speed"]=999;
        BattleSession b(c);commands(b);const auto cue=resolved(b,0);
        const int event=cue.behavior==MoveBehavior::Heal?cue.healTick:cue.resultTick;
        until(b,0,event);check(b.state()["message_kind"]=="result");
        until(b,0,event+63);check(b.state()["message_visible"]);
        b.step();
        if(b.state()["current_action"]["actor"]==0)check(b.state()["message_lines"].empty());
    }
    // Short item/call actions wait for their explicit outcome, then immediately announce the next actor.
    for(bool potion:{false,true}) {
        auto c=quiet();c["pokemon"][0]["speed"]=999;
        BattleSession b(c);
        if(potion) { b.select(2); b.queuePotion(0); } else { b.select(3); b.select(0); }
        commands(b);until(b,0,potion?64:136);
        check(b.state()["message_kind"]=="result" && b.state()["message_end"]==(potion?128:208));
        until(b,0,potion?127:207); b.step();
        check(b.state()["current_action"]["actor"]!=0 && b.state()["action_delay"]==0);
        check(b.state()["message_kind"]=="announcement");
        check(b.state()["result_message"]=="");
    }
}

void supportCallerContracts() {
    // Independent GC6E01 caller operands + PKX/WZX links for Umbreon's owner row.
    for (const auto& [name,expected] : std::array<std::pair<const char*,int>,6>{{
        {"Helping Hand",285},{"Reflect",72},{"Moonlight",192},{"Morning Sun",270},
        {"Growl",262},{"Tail Whip",246}}}) {
        auto c=quiet();c["pokemon"][0]["moves"][0]=definition(name);c["pokemon"][0]["speed"]=999;
        BattleSession b(c);commands(b);const auto cue=resolved(b,0);
        check(cue.resultTick==expected);
        auto start=b.state();
        check(start["party"][0]["status_requested"] && !start["party"][1]["status_requested"] &&
              !start["party"][2]["status_requested"] && !start["party"][3]["status_requested"]);
        until(b,0,expected-1);check(b.state()["result_message"]=="");
        b.step();auto result=b.state();
        check(result["message_kind"]=="result" && result["message_start"]==expected &&
            result["message_end"]==expected+64);
        if(cue.behavior==MoveBehavior::Heal) check(cue.healTick==expected && result["party"][0]["hp"]==899);
        if(lowersOpponentStat(cue.behavior)) {
            check(result["utility_effect"]["id"]==(cue.behavior==MoveBehavior::LowerAttack?"stat-down-red":"stat-down-green"));
            check(result["utility_effect"]["start_tick"]==expected);
            check(result["utility_effect"]["targets"]==json::array({2,3}));
            check(!result["party"][0]["status_requested"] && result["party"][2]["status_requested"] &&
                  result["party"][3]["status_requested"]);
        }
        if(cue.behavior==MoveBehavior::AllyBoost)
            check(!result["party"][0]["status_requested"] && result["party"][1]["status_requested"]);
        const auto history=result["history"];
        until(b,0,expected+63);check(b.state()["history"]==history && b.state()["message_visible"]);
        finish(b);
        check(!b.state()["party"][0].contains("status_requested"));
    }
    auto held=quiet();held["pokemon"][0]["moves"][0]=definition("Tail Whip");held["pokemon"][0]["speed"]=999;
    BattleSession pending(held);commands(pending);auto cue=resolved(pending,0);
    pending.deferActionCompletion(cue.resultTick+20);
    until(pending,0,cue.resultTick+19);check(pending.state()["result_message"]=="");
    pending.step();check(pending.state()["message_start"]==cue.resultTick+20);
    check(pending.state()["message_end"]==cue.resultTick+84);
    auto c=quiet();c.erase("call_sequence");bool rejected=false;
    try{BattleSession b(c);}catch(const std::exception&){rejected=true;}
    check(rejected);
    c=quiet();c["sequence_programs"]["moonlight"]["heal_offset"]=114;rejected=false;
    try{BattleSession b(c);}catch(const std::exception&){rejected=true;}
    check(rejected);
}


void damagingCallerContracts() {
    for(const char* name:{"Bite","Confusion","Quick Attack","Swift","Tackle"}) for(int actor=0;actor<4;++actor) {
        auto c=quiet();c["pokemon"][actor]["moves"][0]=definition(name);
        c["pokemon"][actor]["speed"]=999;
        BattleSession b(c);commands(b);const auto cue=resolved(b,actor);
        const int recipient=cue.recipientStartTick;
        check(recipient>=cue.sequenceStartTick && recipient<=cue.damageTick);
        until(b,actor,recipient-1);
        for(int slot=0;slot<4;++slot)check(b.state()["party"][slot]["status_requested"]==(slot==actor));
        b.step();const auto state=b.state();
        const auto targets=state["current_action"]["targets"].get<std::vector<int>>();
        for(int slot=0;slot<4;++slot)
            check(state["party"][slot]["status_requested"]==
                (std::find(targets.begin(),targets.end(),slot)!=targets.end()));
        for(int i=0;i<8;++i)check(b.state()==state);
        until(b,actor,cue.damageTick);
        for(int target:targets)check(b.state()["party"][target]["status_requested"]);
        finish(b);
        for(const auto& party:b.state()["party"])check(!party.contains("status_requested"));
        b.reset();check(b.state()["utility_effect"].is_null());
    }
    // HP writes, rather than a move-name exception, request the recoil gauge.
    auto c=quiet();c["pokemon"][0]["moves"][0]=definition("Tackle");
    c["pokemon"][0]["moves"][0]["current_pp"]=0;c["pokemon"][0]["speed"]=999;
    BattleSession recoil(c);recoil.select(0);recoil.select(1);recoil.select(0);
    commands(recoil);const auto cue=resolved(recoil,0);
    until(recoil,0,cue.damageTick);const auto state=recoil.state();
    check(state["current_action"]["move"]=="Struggle" && state["party"][0]["hp"]<400);
    check(state["party"][0]["status_requested"]);
    for(int slot:state["current_action"]["targets"].get<std::vector<int>>())
        check(state["party"][slot]["status_requested"]);
}


void earlyDamageFailureContracts() {
    for(int actor=0;actor<4;++actor) for(bool immune:{false,true}) {
        auto c=quiet();c["pokemon"][actor]["moves"][0]=definition(immune?"Confusion":"Bite");
        c["pokemon"][actor]["speed"]=999;
        if(immune) for(int slot=0;slot<4;++slot)c["pokemon"][slot]["type"]="dark";
        else c["pokemon"][actor]["moves"][0]["accuracy"]=1;
        BattleSession b(c);commands(b);
        const auto cue=resolved(b,actor);
        check(cue.damageFailure==(immune?DamageFailure::Immune:DamageFailure::Miss));
        check(cue.damageTick==72 && cue.recipientStartTick==72 && cue.completionTick==144);
        check(cue.motion==AttackMotion::Idle && !cue.packages[0] && !cue.packages[1]);
        check(!cue.environmentStartTick && !cue.waitForEffectCompletion);
        const auto outcome=b.state()["current_action"]["damage_outcomes"];
        check(outcome.size()==1 && outcome[0]["result"]==(immune?"immune":"miss"));
        const int pp=b.state()["party"][actor]["moves"][0]["pp"];
        until(b,actor,71);
        check(b.state()["current_action"]["damage_outcomes"]==outcome);
        check(b.state()["party"][actor]["moves"][0]["pp"]==pp);
        b.step();const auto state=b.state();
        check(state["party"][actor]["moves"][0]["pp"]==pp-1);
        check(!state["last_move_hit"] && !state["last_move_succeeded"]);
        for(const auto& member:state["party"])check(member["hp"]==400);
        const auto message=state["result_message"].get<std::string>();
        check(message.find(immune?"doesn't affect":"missed")!=std::string::npos);
        check(state["message_start"]==72 && state["message_end"]==136);
        for(int i=0;i<10;++i)check(b.state()==state);
        until(b,actor,143);b.step();
        check(b.state()["current_action"]["actor"]!=actor && b.state()["action_delay"]==0);
        b.reset();check(b.state()["current_action"].is_null());
    }
    // Deliberate simultaneous group policy: only successful recipients get impacts.
    auto c=quiet();c["pokemon"][0]["moves"][0]=definition("Swift");
    c["pokemon"][0]["moves"][0]["type"]="psychic";c["pokemon"][0]["speed"]=999;
    c["pokemon"][2]["type"]="dark";c["pokemon"][3]["type"]="normal";
    BattleSession mixed(c);commands(mixed);const auto cue=resolved(mixed,0);
    check(cue.damageFailure==DamageFailure::None && cue.playsSuccessSequence());
    auto a=mixed.state()["current_action"];
    check(a["damage_outcomes"][0]["result"]=="immune" && a["damage_outcomes"][1]["result"]=="hit");
    until(mixed,0,cue.damageTick-1);
    check(mixed.state()["party"][2]["hp"]==400 && mixed.state()["party"][3]["hp"]==400);
    mixed.step();auto result=mixed.state();
    check(result["party"][2]["hp"]==400 && result["party"][3]["hp"]<400);
    check(result["last_move_hit"] && result["last_move_effectiveness"]==1.0f);
    // Outcome preparation cannot run from queueing or rendering a snapshot.
    BattleSession queued(c);queued.select(0);queued.select(0);
    check(queued.state()["screen"]=="command" && queued.state()["current_action"].is_null());
}


void supportAccuracyContracts() {
    for(int actor=0;actor<4;++actor) for(const char* name:{"Growl","Tail Whip"}) {
        auto c=quiet();c["pokemon"][actor]["moves"][0]=definition(name);
        c["pokemon"][actor]["moves"][0]["accuracy"]=1;c["pokemon"][actor]["speed"]=999;
        BattleSession b(c);commands(b);const auto cue=resolved(b,actor);
        check(cue.failure==SupportFailure::Miss && cue.damageFailure==DamageFailure::None);
        check(cue.damageTick==72 && cue.recipientStartTick==104 && cue.resultTick==104 && cue.completionTick==176);
        check(cue.motion==AttackMotion::Idle && !cue.packages[0] && !cue.packages[1] &&
            !cue.waitForEffectCompletion && !cue.environmentStartTick);
        const auto initial=b.state();const auto outcomes=initial["current_action"]["stat_outcomes"];
        check(outcomes.size()==2);
        for(const auto& o:outcomes)check(o["result"]=="miss");
        const int pp=initial["party"][actor]["moves"][0]["pp"];
        for(int tick=1;tick<176;++tick) {
            b.step();const auto state=b.state();
            check(state["current_action"]["stat_outcomes"]==outcomes);
            check(state["party"][actor]["moves"][0]["pp"]==pp-(tick>=72));
            check(!state["last_move_succeeded"] && state["utility_effect"].is_null());
            for(int slot=0;slot<4;++slot) {
                check(state["party"][slot]["attack_stage"]==0 && state["party"][slot]["defense_stage"]==0);
                check(state["party"][slot]["status_requested"]==
                    (tick<72?slot==actor:tick>=104 && slot/2!=actor/2));
            }
            if(tick==104)check(state["message_start"]==104 && state["message_end"]==168 &&
                state["result_message"].get<std::string>().find("missed")!=std::string::npos);
            for(int n=0;n<3;++n)check(b.state()==state);
        }
        b.step();check(b.state()["current_action"]["actor"]!=actor && b.state()["utility_effect"].is_null());
        b.reset();commands(b);check(b.state()["current_action"]==initial["current_action"]);
        b.abort();check(b.state()["utility_effect"].is_null());
    }
    // Preserve independent recipient rolls, and show failures alongside a success.
    for(const char* name:{"Growl","Tail Whip"}) {
        auto c=quiet();c["pokemon"][0]["moves"][0]=definition(name);
        c["pokemon"][0]["moves"][0]["accuracy"]=30;c["pokemon"][0]["speed"]=999;
        BattleSession b(c);commands(b);const auto cue=resolved(b,0);
        check(cue.playsSuccessSequence());
        check(b.state()["current_action"]["stat_outcomes"]==json::array({
            {{"target",2},{"result","changed"}},{{"target",3},{"result","miss"}}}));
        const char* stat=std::string_view(name)=="Growl"?"attack_stage":"defense_stage";
        until(b,0,cue.damageTick-1);
        check(b.state()["party"][2][stat]==0 && b.state()["party"][3][stat]==0);
        b.step();check(b.state()["party"][2][stat]==-1 && b.state()["party"][3][stat]==0);
        until(b,0,cue.resultTick);
        check(b.state()["utility_effect"]["targets"]==json::array({2}));
        const auto msg=b.state()["result_message"].get<std::string>();
        check(msg.find("fell!")!=std::string::npos && msg.find("missed Poochyena!")!=std::string::npos);
    }
    // Dodge remains a distinct failure reason; it must be settled before playback.
    auto c=quiet();c["pokemon"][2]["moves"][0]=definition("Growl");
    c["pokemon"][0]["speed"]=999;c["pokemon"][1]["speed"]=999;c["pokemon"][2]["speed"]=1;
    BattleSession dodge(c);dodge.select(3);dodge.select(0);dodge.select(3);dodge.select(0);
    const auto cue=resolved(dodge,2);
    check(cue.failure==SupportFailure::Miss);
    check(dodge.state()["defense_events"].empty());
    until(dodge,2,104);check(dodge.state()["defense_events"].size()==2);
    check(dodge.state()["result_message"].get<std::string>().find("dodged!")!=std::string::npos);
}

int main() try {
    supportAccuracyContracts();
    earlyDamageFailureContracts();
    damagingCallerContracts();
    supportCallerContracts();
    supportFailureContracts();
    focusContracts(); callDefenseContracts(); faintSourceContracts();
    narrationContracts();
    const auto config = shipped();
    for (int bad=0;bad<3;++bad) {
        auto c=quiet();
        if(bad==0)c.erase("announcement_sequence");
        if(bad==1)c["sequence_programs"]["bite"]["start_tick"]=56;
        if(bad==2)c["announcement_sequence"]["entries"][0].erase("stop_after");
        bool rejected=false;
        try {BattleSession invalid(c);commands(invalid);} catch(const std::exception&){rejected=true;}
        check(rejected);
    }
    // Original 60 Hz PKX/WZX boundaries, independent of display name or cast side.
    for (int actor=0; actor<4; ++actor) {
        const int attacks[]{154,184,184,150}, damages[]{177,207,207,173};
        const int completions[]{557,587,405,371};
        auto c=quiet(); c["pokemon"][actor]["moves"][0]=definition("Bite");
        c["pokemon"][actor]["speed"]=999; c["pokemon"][actor]["name"]="Renamed";
        BattleSession b(c); commands(b);
        auto first=b.state(); const auto sequence=first["current_action"]["sequence"];
        check(sequence["sequence_start"]==72 && sequence["animation"]==72);
        check(sequence["attack"]==attacks[actor] && sequence["damage"]==damages[actor]);
        check(sequence["animation_end"]==damages[actor]);
        check(sequence["recoil"]==damages[actor]+23 && sequence["completion"]==completions[actor]);
        const int target=first["current_action"]["target"];
        until(b,actor,damages[actor]-1); check(b.state()["party"][target]["hp"]==400);
        b.step(); check(b.state()["party"][target]["hp"].get<int>()<400);
        check(b.state()["current_action"]["sequence"]==sequence);
        until(b,actor,completions[actor]-1); b.step();
        check(b.state()["action_index"]==1);
        b.reset(); commands(b); check(b.state()["current_action"]["sequence"]==sequence);
    }
    for (int actor=0;actor<4;++actor) {
        const int animations[]{72,72,72,100}, attacks[]{76,116,116,72};
        const int damages[]{177,217,217,173}, completions[]{579,619,437,393};
        auto c=quiet(); c["pokemon"][actor]["moves"][0]=definition("Confusion");
        c["pokemon"][actor]["speed"]=999;
        BattleSession b(c); commands(b);
        const auto sequence=b.state()["current_action"]["sequence"];
        check(sequence["animation"]==animations[actor] && sequence["attack"]==attacks[actor]);
        check(sequence["damage"]==damages[actor] && sequence["animation_end"]==damages[actor]);
        check(sequence["recoil"]==damages[actor]+56 && sequence["completion"]==completions[actor]);
        check(sequence["environment"]==0);
        until(b,actor,completions[actor]-1); b.step();
        check(b.state()["action_index"]==1);
    }
    struct Expected { const char* name; int attack[4],damage[4],completion[4]; };
    // Independently traced WZX stops + original PKX rows. Group waits include
    // the slowest recipient. Idle resource rows use pinned portable lifetimes.
    for(const auto& e: std::array{
        Expected{"Quick Attack",{72,72,72,72},{177,207,207,173},{535,565,383,349}},
        Expected{"Tackle",{72,72,72,72},{175,205,205,171},{533,563,381,347}},
        Expected{"Headbutt",{72,72,72,72},{177,207,207,173},{535,565,383,349}},
        Expected{"Swift",{114,154,154,82},{204,244,244,172},{576,616,556,484}},
        Expected{"Helping Hand",{162,202,202,130},{285,325,325,253},{466,506,506,434}},
        Expected{"Growl",{162,202,202,130},{232,272,272,200},{262,302,302,230}},
        Expected{"Tail Whip",{72,72,72,72},{162,162,162,162},{246,252,246,246}},
        Expected{"Reflect",{72,72,72,72},{72,72,72,72},{293,293,293,293}},
        Expected{"Moonlight",{72,72,72,72},{72,72,72,72},{402,402,402,402}},
        Expected{"Morning Sun",{72,72,72,72},{72,72,72,72},{393,450,393,393}}
    })for(int actor=0;actor<4;++actor) {
        auto c=quiet();c["pokemon"][actor]["moves"][0]=definition(e.name);
        c["pokemon"][actor]["speed"]=999;BattleSession b(c);commands(b);
        const auto seq=b.state()["current_action"]["sequence"];
        check(seq["attack"]==e.attack[actor] && seq["damage"]==e.damage[actor]);
        check(seq["completion"]==e.completion[actor]);
        const auto cue=resolved(b,actor);
        check(moveSequenceJson(cue)==seq);
        if(cue.id=="quick-attack") {
            check(cue.cameraCutTick()==e.damage[actor]-20);
            check(quickAttackTravel(cue.cameraCutTick()/60.0,cue)>1.59f);
        }
    }
    for(int actor=0;actor<4;++actor) for(int hp : {400,1}) {
        auto c=quiet();c["pokemon"][actor]["hp"]=hp;
        c["pokemon"][actor]["moves"][0]["current_pp"]=0;
        c["pokemon"][actor]["speed"]=999;
        BattleSession b(c);
        for(int i=0;i<2 && b.state()["screen"]=="command";++i) {
            const int current=b.state()["actor"];b.select(0);b.select(current==actor?1:0);
            if(b.state()["screen"]=="target")b.select(0);
        }
        const auto seq=b.state()["current_action"]["sequence"];
        const int contact[]{177,207,207,173};
        check(b.state()["current_action"]["vfx_cue"]=="struggle");
        check(seq["damage"]==contact[actor]);until(b,actor,contact[actor]);
        check(b.state()["last_move_hit"]==true && b.state()["party"][actor]["hp"].get<int>()<hp);
        check(b.state()["current_action"]["sequence"]==seq);finish(b);
    }
    for(const char* missing: {"growl","reflect","struggle"}) {
        auto c=quiet();c["sequence_programs"].erase(missing);bool rejected=false;
        try{BattleSession b(c);}catch(const std::exception&){rejected=true;}
        check(rejected);
    }
    for (int bad=0;bad<5;++bad) {
        auto c=quiet(); c["pokemon"][0]["moves"][0]=definition("Bite");
        c["pokemon"][0]["speed"]=999;
        if (bad==0) c["pokemon"][0]["sequence_markers"]=json::object();
        if (bad==1) c["pokemon"][0]["sequence_markers"][2]=json::array({0,72,100,999999});
        if (bad==2) c["pokemon"][0]["sequence_markers"][2][2]=nullptr;
        if (bad==3) c["pokemon"][0].erase("sequence_markers");
        if (bad==4) c["sequence_programs"]["bite"]["attack"]["entries"][1].erase("stop_after");
        bool rejected=false;
        try { BattleSession invalid(c); commands(invalid); }
        catch(const std::exception&) { rejected=true; }
        check(rejected);
    }
    {
        // Same records work under another registered move ID: no Bite name branch.
        auto c=quiet(); c["pokemon"][0]["moves"][0]=definition("Tackle");
        c["pokemon"][0]["speed"]=999;
        c["sequence_programs"]["tackle"]=c["sequence_programs"]["bite"];
        BattleSession b(c); commands(b);
        check(b.state()["current_action"]["sequence"]["attack"]==154);
    }
    {
        // Species metadata follows the party record, not the actor slot.
        auto c=quiet(); std::swap(c["pokemon"][0]["sequence_markers"],c["pokemon"][1]["sequence_markers"]);
        c["pokemon"][0]["moves"][0]=definition("Confusion"); c["pokemon"][0]["speed"]=999;
        BattleSession b(c); commands(b);
        check(b.state()["current_action"]["sequence"]["attack"]==116);
    }
    check(config["pokemon"][0]["moves"][1]["name"] == "Moonlight");
    check(config["pokemon"][1]["moves"][3]["name"] == "Swift");
    check(config["pokemon"][2]["moves"].size() == 4 &&
          config["pokemon"][2]["moves"][2]["name"] == "Growl" &&
          config["pokemon"][2]["moves"][3]["name"] == "Tail Whip");
    // Every new definition works for either player or opponent, independently
    // of species/display name, and resolves to the appropriate recipient(s).
    for (const char* name : {"Moonlight","Morning Sun","Reflect","Helping Hand","Swift","Quick Attack","Tackle","Growl","Tail Whip","Headbutt"}) {
        const auto* cue = findMovePresentation(name); check(cue);
        for (int actor = 0; actor < 4; ++actor) {
            auto c = quiet(); c["pokemon"][actor]["moves"][0] = definition(name);
            c["pokemon"][actor]["speed"] = 999;
            BattleSession b(c); commands(b); const auto timed=resolved(b,actor); const auto* cue=&timed; until(b, actor, cue->damageTick);
            auto s = b.state(); check(s["current_action"]["vfx_cue"] == std::string(cue->id));
            check(s["last_move_succeeded"] == true);
            check(s["party"][actor]["moves"][0]["pp"] == definition(name)["pp"].get<int>() - 1);
            if (cue->behavior == MoveBehavior::Heal) {
                check(s["party"][actor]["hp"] == 400);
                check(s["result_message"] == "");
                until(b, actor, cue->healTick - 1);
                check(b.state()["party"][actor]["hp"] == 400);
                b.step();
                s = b.state();
                check(s["party"][actor]["hp"] == 899);
                check(s["pending_heal"] == 0);
                b.step();
                check(b.state()["party"][actor]["hp"] == 899);
                check(s["last_move_hit"] == false);
                check(s["current_action"]["target"] == actor);
            } else if (cue->behavior == MoveBehavior::AllyBoost) {
                check(s["helping_hand"][actor ^ 1] == true);
                check(s["current_action"]["target"] == (actor ^ 1));
            } else if (cue->behavior == MoveBehavior::SideBarrier) {
                check(s["reflect_turns"][actor / 2] == 5);
                check(s["last_move_hit"] == false);
                check(s["current_action"]["targets"] == json::array({actor / 2 * 2, actor / 2 * 2 + 1}));
            } else if (lowersOpponentStat(cue->behavior)) {
                const char* stage = cue->behavior == MoveBehavior::LowerAttack ? "attack_stage" : "defense_stage";
                const int first = actor < 2 ? 2 : 0;
                check(s["current_action"]["targets"] == json::array({first,first+1}));
                for (int i = 0; i < 4; ++i) {
                    check(s["party"][i]["hp"] == 400);
                    check(s["party"][i][stage] == (i/2 != actor/2 ? -1 : 0));
                }
                check(!s["last_move_hit"].get<bool>() && s["effectiveness_message"] == "");
            } else {
                check(s["last_move_hit"] == true);
                if (cue->behavior == MoveBehavior::Spread) {
                    check(s["current_action"]["targets"].size() == 2);
                    const int first = actor < 2 ? 2 : 0;
                    check(s["party"][first]["hp"] < 400 && s["party"][first+1]["hp"] < 400);
                }
            }
            finish(b);
            const auto after = b.state();
            for (bool active : after["helping_hand"]) check(!active);
            b.reset(); check(b.state()["reflect_turns"] == json::array({0,0}));
            check(b.state()["party"][actor]["hp"] == 400);
            const auto reset = b.state();
            for (const auto& p : reset["party"])
                check(p["attack_stage"] == 0 && p["defense_stage"] == 0);
        }
    }
    for (const char* name : {"Growl", "Tail Whip"}) {
        const auto* cue = findMovePresentation(name);
        const char* stage = name == std::string_view("Growl") ? "attack_stage" : "defense_stage";
        check(cue->packages[0] && !cue->packages[1]);
        check(cue->completionTick-cue->attackTick >= (name == std::string_view("Growl") ? 114 : 174));
        auto c = quiet(); c["pokemon"][2]["moves"][0] = definition(name);
        c["pokemon"][2]["speed"] = 999;
        BattleSession b(c); commands(b); const auto timed=resolved(b,2); cue=&timed; until(b,2,cue->damageTick-1);
        check(b.state()["party"][0][stage] == 0 && b.state()["party"][1][stage] == 0);
        b.step(); check(b.state()["party"][0][stage] == -1);
        b.step(); check(b.state()["party"][0][stage] == -1);
        finish(b);
        // Stages persist, cap at -6, and failed uses still spend one PP.
        for (int turn = 2; turn <= 7; ++turn) {
            commands(b); until(b,2,resolved(b,2).damageTick);
            for (int target : {0,1}) check(b.state()["party"][target][stage] == -std::min(turn,6));
            check(b.state()["last_move_succeeded"] == (turn <= 6));
            check(b.state()["party"][2]["moves"][0]["pp"] == definition(name)["pp"].get<int>()-turn);
            finish(b);
        }
        b.reset(); check(b.state()["party"][0][stage] == 0);
        c["pokemon"][0]["hp"] = 0;
        BattleSession solo(c); commands(solo); until(solo,2,cue->damageTick);
        check(solo.state()["current_action"]["targets"] == json::array({1}));
        check(solo.state()["party"][0][stage] == 0 && solo.state()["party"][1][stage] == -1);
        c["pokemon"][0]["hp"] = 400;
        c["pokemon"][2]["moves"][0]["accuracy"] = 1;
        BattleSession missed(c); commands(missed); until(missed,2,resolved(missed,2).damageTick);
        check(!missed.state()["last_move_succeeded"].get<bool>());
        check(missed.state()["party"][0][stage] == 0 && missed.state()["party"][1][stage] == 0);
        // The deterministic first two rolls are 11/42: each recipient rolls independently.
        c["pokemon"][2]["moves"][0]["accuracy"] = 30;
        BattleSession partial(c); commands(partial); until(partial,2,cue->damageTick);
        check(partial.state()["last_move_succeeded"].get<bool>());
        check(partial.state()["party"][0][stage] != partial.state()["party"][1][stage]);
        until(partial,2,cue->resultTick);
        const auto recipients=partial.state()["utility_effect"]["targets"].get<std::vector<int>>();
        check(recipients.size()==1 && partial.state()["party"][recipients[0]][stage]==-1);
        // A miss may complete at the original result boundary; inspect while its
        // action still owns the snapshot instead of seeking past the handoff.
        check(missed.state()["utility_effect"].is_null());
        finish(missed);check(missed.state()["utility_effect"].is_null());
        partial.reset();check(partial.state()["utility_effect"].is_null());
    }
    // Status stages change subsequent physical damage, never special damage.
    auto afterStat = [](const char* status, bool useStatus, bool special) {
        auto c = quiet(); c["pokemon"][0]["moves"][0] = definition(status);
        c["pokemon"][0]["moves"][0]["priority"] = 5;
        c["pokemon"][0]["speed"] = 999;
        const int damageActor = std::string_view(status) == "Growl" ? 2 : 1;
        c["pokemon"][damageActor]["moves"][0] = definition("Tackle");
        c["pokemon"][damageActor]["moves"][0]["category"] = special ? "special" : "physical";
        const int target = damageActor == 2 ? 1 : 2;
        BattleSession b(c); commands(b,!useStatus); until(b,damageActor,resolved(b,damageActor).damageTick);
        return 400-b.state()["party"][target]["hp"].get<int>();
    };
    check(afterStat("Growl",true,false) < afterStat("Growl",false,false));
    check(afterStat("Tail Whip",true,false) > afterStat("Tail Whip",false,false));
    for (const char* status : {"Growl","Tail Whip"})
        check(afterStat(status,true,true) == afterStat(status,false,true));
    const auto* tackle = findMovePresentation("tackle");
    check(tackle && !tackle->packages[0] && tackle->packages[1] &&
          tackle->completionTick-tackle->damageTick >= 130);
    for (int actor : {2,3}) for (bool miss : {false,true}) {
        auto c = quiet(); c["pokemon"][actor]["moves"][0] = definition("Tackle");
        c["pokemon"][actor]["speed"] = 999;
        if (miss) c["pokemon"][actor]["moves"][0]["accuracy"] = 1;
        BattleSession b(c); commands(b); const auto timed=resolved(b,actor); const auto* tackle=&timed; until(b,actor,tackle->damageTick-1);
        check(b.state()["party"][1]["hp"] == 400);
        b.step();
        const auto hit = b.state();
        check(hit["current_action"]["target"] == 1 &&
              hit["current_action"]["vfx_cue"] == "tackle" &&
              hit["last_move_succeeded"] == !miss &&
              (hit["party"][1]["hp"].get<int>() < 400) == !miss);
        until(b,actor,tackle->completionTick-1);
        check(b.state()["party"][1]["hp"] == hit["party"][1]["hp"]);
        b.step(); check(b.state()["current_action"]["actor"] != actor);
    }
    // Full-HP healing fails, spends PP, and never spawns a success phase.
    auto c = quiet(); c["pokemon"][0]["moves"][0] = definition("Moonlight");
    c["pokemon"][0]["hp"] = 999; c["pokemon"][0]["speed"] = 999;
    BattleSession full(c); commands(full); until(full,0,72);
    check(full.state()["last_move_succeeded"] == false);
    check(!full.state()["message_visible"].get<bool>());
    until(full,0,104);
    check(full.state()["result_message"] == "Umbreon's HP is full!");
    check(full.state()["party"][0]["moves"][0]["pp"] == 4);
    // Resetting during the opening cannot carry a queued heal into a new battle.
    c = quiet(); c["pokemon"][0]["moves"][0] = definition("Moonlight");
    c["pokemon"][0]["speed"] = 999;
    BattleSession interrupted(c); commands(interrupted); until(interrupted,0,100);
    check(interrupted.state()["pending_heal"] == 499);
    interrupted.reset();
    check(interrupted.state()["pending_heal"] == 0);
    for (int i = 0; i < 300; ++i) interrupted.step();
    check(interrupted.state()["party"][0]["hp"] == 400);
    BattleSession cancelled(c); commands(cancelled); until(cancelled,0,100);
    cancelled.abort();
    for (int i = 0; i < 300; ++i) cancelled.step();
    check(cancelled.state()["pending_heal"] == 0 && cancelled.state()["party"][0]["hp"] == 400);
    c["pokemon"][0]["moves"][0]["id"] = "moonlight";
    c["pokemon"][0]["moves"][0]["name"] = "Lunar Restore";
    BattleSession renamed(c); commands(renamed);
    until(renamed,0,resolved(renamed,0).healTick);
    check(!renamed.state()["history"].empty());
    check(renamed.state()["history"].back().get<std::string>().find("Lunar Restore - HEALED 499") != std::string::npos);
    c = quiet(); c["pokemon"][0]["moves"][0] = definition("Reflect");
    c["pokemon"][0]["speed"] = 999; c["pokemon"][1]["hp"] = 0;
    BattleSession soloBarrier(c); commands(soloBarrier); until(soloBarrier,0,72);
    check(soloBarrier.state()["current_action"]["targets"] == json::array({0}));
    c = quiet(); c["pokemon"][0]["moves"][0] = definition("Helping Hand");
    c["pokemon"][1]["hp"] = 0;
    BattleSession alone(c); commands(alone); until(alone,0,resolved(alone,0).damageTick);
    check(alone.state()["last_move_succeeded"] == false);
    check(alone.state()["current_action"]["targets"].empty());
    c = quiet(); c["pokemon"][0]["hp"] = 0;
    c["pokemon"][1]["moves"][0] = definition("Moonlight");
    BattleSession surviving(c); check(surviving.state()["actor"] == 1);
    commands(surviving); until(surviving,1,72);
    check(surviving.state()["last_move_succeeded"] == true);
    c = quiet(); c["pokemon"][0]["moves"][0] = definition("Helping Hand");
    c["pokemon"][1]["speed"] = 999;
    c["pokemon"][0]["moves"][0]["priority"]=0;
    BattleSession lateHelp(c); lateHelp.select(0); lateHelp.select(0); lateHelp.select(3); lateHelp.select(1);
    until(lateHelp,0,resolved(lateHelp,0).damageTick); check(lateHelp.state()["last_move_succeeded"] == false);
    // Helping Hand affects the ally's damaging action once, then expires.
    auto damageWithHelp = [](bool help) {
        auto c = quiet(); c["pokemon"][0]["moves"][0] = definition("Helping Hand");
        c["pokemon"][1]["moves"][0] = definition("Quick Attack");
        BattleSession b(c); commands(b,!help); until(b,1,resolved(b,1).damageTick);
        check(b.state()["helping_hand"][1] == false);
        return 400 - b.state()["party"][2]["hp"].get<int>();
    };
    const int ordinary = damageWithHelp(false), boosted = damageWithHelp(true);
    check(boosted == static_cast<int>(ordinary * 1.5f));
    // Reflect applies on the recipient side, fails while active, expires at
    // five turn ends, and is cleared by reset.
    auto damageWithReflect = [](bool shield) {
        auto c = quiet(); c["pokemon"][0]["moves"][0] = definition("Reflect");
        c["pokemon"][0]["moves"][0]["priority"] = 5;
        c["pokemon"][0]["speed"] = 999;
        c["pokemon"][2]["moves"][0] = definition("Quick Attack");
        BattleSession b(c); commands(b,!shield); until(b,2,resolved(b,2).damageTick);
        return 400 - b.state()["party"][1]["hp"].get<int>();
    };
    check(damageWithReflect(true) == static_cast<int>(damageWithReflect(false) * (2.0f/3.0f)));
    c = quiet(); c["pokemon"][0]["moves"][0] = definition("Reflect");
    BattleSession barrier(c); commands(barrier); finish(barrier);
    check(barrier.state()["reflect_turns"][0] == 4);
    commands(barrier); until(barrier,0,72);
    check(barrier.state()["last_move_succeeded"] == false); finish(barrier);
    for (int expected : {2,1,0}) { commands(barrier,true); finish(barrier); check(barrier.state()["reflect_turns"][0] == expected); }
    commands(barrier); until(barrier,0,72); check(barrier.state()["last_move_succeeded"] == true);
    // Swift bypasses accuracy, and a lone living target gets full damage.
    auto swiftDamage = [](bool single) {
        auto c = quiet(); c["pokemon"][1]["moves"][0] = definition("Swift");
        c["pokemon"][1]["moves"][0]["accuracy"] = 1;
        if (single) c["pokemon"][3]["hp"] = 0;
        BattleSession b(c); commands(b); until(b,1,resolved(b,1).damageTick);
        check(b.state()["last_move_hit"] == true);
        return 400 - b.state()["party"][2]["hp"].get<int>();
    };
    check(swiftDamage(false) == swiftDamage(true) / 2);
    for (const double t : {0.0, 1.0, 196.0/60.0, 4.0})
        for (auto ghost : quickAttackTrail(t)) check(ghost.alpha == 0);
    for (int rate : {15,60,240}) {
        const double time = (rate * 1.6) / rate;
        const auto trail = quickAttackTrail(time);
        check(trail[0].alpha > 0 && trail[3].alpha > trail[0].alpha);
        check(std::abs(trail[0].forward - quickAttackTrail(1.6)[0].forward) < 1e-6);
        const auto* quick = findMovePresentation("quick-attack");
        const double cut = quick->cameraCutTick() / 60.0;
        // The visible attacker only advances. Recovery samples are already
        // on the recipient shot, including frames that step across the cut.
        float previous = 0;
        for (int frame = 0; frame <= rate * 4; ++frame) {
            const double seconds = double(frame) / rate;
            const float travel = quickAttackTravel(seconds);
            if (seconds < cut) check(travel + 1e-6 >= previous);
            if (travel + 1e-6 < previous) check(seconds >= cut);
            previous = travel;
        }
        check(quickAttackTravel(cut) > 1.59f);
        check(quick->cameraCutTick() < quick->damageTick);
    }
    std::cout << "Starter targeting, support, spread, PP, failures, expiry and time contracts passed\n";
    return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
