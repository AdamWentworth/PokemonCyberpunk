#include "game/field/FieldMenu.h"
#include "game/battle/BattleSession.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
using json=nlohmann::json;
void check(bool value,const char* why){if(!value)throw std::runtime_error(why);}
template<class F> void rejects(F f){bool failed=false;try{f();}catch(const std::exception&){failed=true;}check(failed,"invalid state accepted");}
int main(int argc,char** argv){
 try {
    check(argc==3,"supply rules and profile");std::ifstream r(argv[1]),p(argv[2]);json rules,profile;r>>rules;p>>profile;
    auto badRules=rules;badRules["pokemon"][0]["max_hp"]=0;
    rejects([&]{cyberpunk::field::FieldMenu invalidMenu(badRules,profile);});
    cyberpunk::field::FieldMenu menu(rules,profile);
    menu.open();menu.update({},.016f,true);
    menu.update({{0,1}},.016f,true);check(menu.state()["cursor"]==1,"root direction");
    menu.update({},.016f,true);menu.update({{},true,true},.016f,true);
    check(menu.state()["screen"]=="pda","PDA activation");
    menu.update({{},true,true},.2f,true);check(menu.state()["screen"]=="pda","held confirm leaked");
    check(menu.state()["presentation"]["kind"]=="pda-open","missing device opening");
    const auto deviceOpening=menu.state()["presentation"];
    menu.update({},.25f,false);check(menu.state()["presentation"]==deviceOpening,"paused device advanced");
    for(int i=0;i<9;++i)menu.update({{},true,true},.25f,true);
    check(menu.state()["screen"]=="pda" && menu.state()["presentation"]["progress"]==1,
          "held confirm activated hidden PDA page");
    menu.update({},.016f,true);menu.update({{},true,true,true,true},.016f,true);
    check(menu.state()["screen"]=="root"&&menu.state()["cursor"]==1,"cancel priority/parent focus");
    menu.update({},.016f,false);menu.update({{0,1}},.2f,true);
    check(menu.state()["cursor"]==1,"focus-loss held direction");
    menu.activate("2");menu.update({},.016f,true);menu.update({{1,0}},.016f,true);
    check(menu.state()["pocket"]==1 && menu.state()["options"].size()==1,"empty balls pocket");
    check(menu.state()["presentation"]["kind"]=="pocket" &&
          menu.state()["presentation"]["from"]["pocket"]==0 &&
          menu.state()["presentation"]["pocket_direction"]==1,"pocket lost outgoing page/direction");
    menu.update({{1,0}},.2f,true);check(menu.state()["pocket"]==1,"held pocket repeat");
    menu.update({{},true,true},.04f,true);check(menu.state()["screen"]=="items","moving page activated");
    menu.update({{1,0}},.1f,true);check(menu.state()["pocket"]==1,"held pocket crossed animation end");
    menu.update({},.016f,true);menu.update({{-1,0}},.016f,true);
    check(menu.state()["pocket"]==0 && menu.state()["presentation"]["pocket_direction"]==-1,"reverse pocket slide");
    for(int i=0;i<3;++i)menu.update({},.25f,true);
    menu.update({{-1,0}},.016f,true);check(menu.state()["pocket"]==4,"pocket wrap");
    for(int i=0;i<2;++i)menu.update({},.25f,true);
    menu.update({},.016f,false);menu.update({{1,0}},.016f,true);
    check(menu.state()["pocket"]==4,"focus loss rearmed a held pocket direction");
    menu.reset(); menu.open();menu.activate("2");menu.activate("0");menu.activate("0");
    auto state=menu.battleState();state["party"][0]["hp"]=rules["pokemon"][0]["max_hp"].get<int>()-27;
    state["party"][0]["moves"][0]["pp"]=0;
    cyberpunk::battle::BattleSession battle(rules);battle.setPlayerState(state);menu.acceptBattle(battle.state());
    check(battle.state()["party"][0]["moves"][0]["max_pp"]==rules["pokemon"][0]["moves"][0]["pp"],"PP maximum changed");
    menu.activate("0");check(menu.battleState()["potion_count"]==state["potion_count"].get<int>()-1,"Potion not consumed");
    check(menu.battleState()["party"][0]["hp"]==state["party"][0]["hp"].get<int>()+20,"Potion healing");
    menu.back();menu.back();menu.activate("0");menu.activate("0");menu.activate("1");menu.activate("1");
    check(menu.battleState()["party"][0]["name"]==rules["pokemon"][1]["name"],"party switch");
    battle.setPlayerState(menu.battleState());check(battle.state()["party"][0]["name"]==rules["pokemon"][1]["name"],"battle ordering");
    battle.reset();check(battle.state()["party"][1]["moves"][0]["pp"]==0,"reset lost field snapshot");
    const auto before=battle.state();auto invalid=menu.battleState();invalid["party"][0]["hp"]=-1;
    rejects([&]{battle.setPlayerState(invalid);});check(before==battle.state(),"invalid handoff partially mutated battle");
    invalid=menu.battleState();invalid["party"][1]["name"]=invalid["party"][0]["name"];
    rejects([&]{battle.setPlayerState(invalid);});
    const auto fieldBefore=menu.battleState();invalid=battle.state();invalid["party"][1]["moves"][0]["pp"]=999;
    rejects([&]{menu.acceptBattle(invalid);});check(fieldBefore==menu.battleState(),"invalid return partially mutated party");
    menu.reset();menu.open();menu.activate("2");menu.activate("0");menu.activate("1");menu.activate("0");
    check(menu.battleState()["party"][0]["held_item"]=="Potion","held item give");
    check(menu.battleState()["potion_count"]==rules["potion_count"].get<int>()-1,"held item duplicated");
    menu.back();menu.back();menu.activate("0");menu.activate("0");menu.activate("2");menu.activate("1");
    check(menu.battleState()["party"][0]["held_item"]=="" && menu.battleState()["potion_count"]==rules["potion_count"],"held item take");
    menu.back();menu.back();menu.activate("2");menu.activate("0");menu.activate("2");
    check(menu.state()["cursor"]==1,"toss must default No");menu.activate("1");
    check(menu.battleState()["potion_count"]==rules["potion_count"],"cancelled toss changed count");
    menu.activate("0");menu.activate("2");menu.activate("0");
    check(menu.battleState()["potion_count"]==rules["potion_count"].get<int>()-1,"confirmed toss not applied");
    menu.reset();state=menu.battleState();state["party"][0]["hp"]=0;state["party"][1]["hp"]=0;
    rejects([&]{battle.setPlayerState(state);});
    menu.open();menu.activate("2");menu.activate("0");menu.activate("0");menu.activate("0");
    check(menu.battleState()["potion_count"]==rules["potion_count"],"full HP consumed item");
    menu.reset();menu.open();menu.activate("0");menu.activate("1");menu.activate("2");menu.activate("0");menu.activate("0");
    check(menu.battleState()["party"][1]["held_item"]=="Potion" && menu.battleState()["party"][0]["held_item"]=="", "party Give lost selected recipient");
    menu.reset();battle.setPlayerState(menu.battleState());
    battle.select(0);battle.select(0);battle.select(0);
    battle.select(0);battle.select(0);battle.select(0);
    for(int i=0;i<2000 && battle.state()["screen"]=="resolving";++i)battle.step();
    check(battle.state()["screen"]!="resolving", "battle turn failed to complete");
    menu.acceptBattle(battle.state());
    check(menu.battleState()["party"][0]["moves"][0]["pp"].get<int>()==rules["pokemon"][0]["moves"][0]["pp"].get<int>()-1,
          "spent PP did not return to field");
    battle.setPlayerState(menu.battleState());
    check(battle.state()["party"][0]["moves"][0]["pp"]==menu.battleState()["party"][0]["moves"][0]["pp"], "spent PP did not enter next battle");
    menu.reset(); check(menu.takeSounds().empty(), "reset emitted audio");
    menu.open();check(menu.takeSounds()==std::vector<std::string>{"open"},"opening cue");
    menu.open();check(menu.takeSounds().empty(),"repeated open cue");
    check(menu.visible() && menu.state()["presentation"]["progress"]==0,"opening transition");
    menu.update({},.1f,true);const auto opening=menu.state()["presentation"];
    menu.update({},.1f,false);check(menu.state()["presentation"]==opening,"inactive animation advanced");
    menu.update({},.2f,true);check(menu.state()["presentation"]["progress"]==1,"transition did not settle");
    menu.update({{0,1}},.016f,true);check(menu.takeSounds()==std::vector<std::string>{"move"},"cursor cue");
    menu.update({{0,1}},.016f,true);check(menu.takeSounds().empty(),"held cursor duplicated sound");
    menu.activate("1");check(menu.takeSounds()==std::vector<std::string>{"confirm"},"confirm cue");
    menu.activate("2");check(menu.takeSounds()==std::vector<std::string>{"cancel"},"Cancel emitted duplicate cues");
    menu.back();check(menu.takeSounds()==std::vector<std::string>{"close"},"closing cue");
    check(menu.visible() && menu.state()["screen"]=="", "closing released modal capture early");
    menu.open();check(menu.state()["screen"]=="", "opening interrupted modal close");
    menu.update({},.1f,true);check(menu.visible(),"close ended early");
    menu.update({},.15f,true);check(!menu.visible(),"close did not release modal capture");
    menu.open();check(menu.state()["cursor"]==1,"reopening lost focus");
    menu.reset();menu.open();menu.activate("1");menu.takeSounds();
    menu.update({},.2f,true);check(menu.takeSounds().empty(),"device cue played during root exit");
    menu.update({},.25f,false);check(menu.takeSounds().empty(),"paused device emitted sound");
    menu.update({},.1f,true);check(menu.takeSounds()==std::vector<std::string>{"pda-open"},"device start cue missing");
    for(int i=0;i<8;++i)menu.update({},.25f,true);
    check(menu.takeSounds().empty(),"device sound repeated");
    const auto ringClock=menu.state()["presentation"]["pda_seconds"];
    menu.update({},.25f,false);check(menu.state()["presentation"]["pda_seconds"]==ringClock,"inactive cursor rotated");
    menu.back();menu.activate("1");menu.takeSounds();
    check(menu.state()["presentation"]["pda_seconds"]==0,"reopening did not reset cursor phase");
    menu.update({},.25f,true);check(menu.takeSounds()==std::vector<std::string>{"pda-open"},"re-entry device cue missing");
    menu.reset();menu.open();menu.activate("1");menu.takeSounds();menu.reset();
    menu.update({},.25f,true);check(menu.takeSounds().empty(),"reset retained pending device cue");
    menu.open();menu.activate("1");menu.takeSounds();menu.back();menu.takeSounds();
    menu.update({},.25f,true);check(menu.takeSounds().empty(),"interrupted device emitted stale cue");
    rejects([&]{menu.update({},-.1f,true);});
    menu.reset();check(!menu.visible() && menu.takeSounds().empty(),"reset retained presentation");
    menu.open();menu.activate("0");menu.activate("0");menu.activate("0");
    auto direction=[&](float x,float y){menu.update({},.02f,true);menu.update({{x,y}},.02f,true);};
    check(menu.state()["screen"]=="summary" && menu.state()["summary_page"]==0,"summary initial info page");
    menu.takeSounds();menu.activate("0");check(menu.takeSounds().empty(),"info page A should be inert");
    direction(-1,0);check(menu.state()["summary_page"]==0,"summary left edge wrapped");
    direction(1,0);check(menu.state()["summary_page"]==1,"summary moves page");
    direction(0,1);check(menu.state()["pokemon"]==1 && menu.state()["summary_page"]==1,"summary Pokemon changed page");
    menu.update({},.02f,false);menu.update({{-1,0}},.02f,true);
    check(menu.state()["summary_page"]==1,"inactive summary rearmed held direction");
    direction(0,-1);menu.activate("0");check(menu.state()["move_info"],"move inspection did not open");
    state=menu.battleState();state["party"][0]["moves"][1]["pp"]=2;
    battle.setPlayerState(state);menu.acceptBattle(battle.state());
    const auto movesBefore=menu.battleState()["party"][0]["moves"];
    menu.activate("0");direction(0,1);check(menu.state()["move_swap"]==0 && menu.state()["cursor"]==1,"move swap source lost");
    direction(1,0);check(menu.state()["summary_page"]==1 && menu.state()["pokemon"]==0,"move inspection leaked page navigation");
    menu.back();check(menu.state()["move_swap"]==-1 && menu.state()["move_info"] &&
        menu.battleState()["party"][0]["moves"]==movesBefore,"cancelled swap changed moves or exited inspection");
    menu.activate("1");menu.activate("0");
    check(menu.battleState()["party"][0]["moves"][0]==movesBefore[1] &&
        menu.battleState()["party"][0]["moves"][1]==movesBefore[0],"swap lost move data");
    battle.setPlayerState(menu.battleState());
    check(battle.state()["party"][0]["moves"][0]["name"]=="Moonlight","reordered moves not handed to battle");
    check(battle.state()["party"][0]["moves"][0]["pp"]==2 &&
        battle.state()["party"][0]["moves"][0]["max_pp"]==5,"swap refilled or lost remaining PP");
    menu.acceptBattle(battle.state());
    invalid=menu.battleState();invalid["party"][0]["moves"][1]=invalid["party"][0]["moves"][0];
    const auto battleBeforeInvalidMoves=battle.state();rejects([&]{battle.setPlayerState(invalid);});
    check(battle.state()==battleBeforeInvalidMoves,"invalid move permutation mutated battle");
    menu.back();check(!menu.state()["move_info"].get<bool>() && menu.state()["screen"]=="summary","inspection back exited summary");
    direction(1,0);direction(1,0);check(menu.state()["summary_page"]==2,"summary right edge wrapped");
    direction(0,1);menu.back();menu.back();check(menu.state()["screen"]=="party" && menu.state()["cursor"]==1,"summary lost selected Pokemon on return");
    auto battleConfig=rules;
    battleConfig["pokemon"][0]["hp"]=30; battleConfig["potion_count"]=1;
    battleConfig["pokemon"][0]["held_item"]="Potion";
    battleConfig["pokemon"][0]["moves"][0]["current_pp"]=2;
    cyberpunk::field::FieldMenu battleMenu(battleConfig,profile);
    battleMenu.openBattle("party");battleMenu.activate("0");
    check(battleMenu.state()["options"]==nlohmann::json::array({"SUMMARY","SWITCH","CANCEL"}),"battle party exposed field item actions");
    const auto snapshot=battleMenu.battleState();
    battleMenu.activate("1");check(battleMenu.state()["screen"]=="message","active Pokemon switch lacked explanation");
    battleMenu.back();battleMenu.activate("0");
    check(battleMenu.state()["party"][0]["held_item"]=="Potion" && battleMenu.state()["party"][0]["moves"][0]["pp"]==2,"battle summary lost held item or remaining PP");
    battleMenu.update({},.02f,true);battleMenu.update({{1,0}},.02f,true);battleMenu.activate("0");
    battleMenu.activate("0");battleMenu.activate("1");
    check(battleMenu.state()["move_info"] && battleMenu.state()["move_swap"]==-1 &&
        battleMenu.battleState()==snapshot,"battle summary reordered moves");
    battleMenu.back();battleMenu.back();battleMenu.back();battleMenu.back();
    check(battleMenu.state()["screen"]=="" && battleMenu.visible(),"battle party cancel escaped closing transition");
    battleMenu.update({},.25f,true);check(!battleMenu.visible() && battleMenu.takeBattlePotion()==-1,"party browsing queued an item");
    battleMenu.openBattle("items");battleMenu.activate("0");
    check(battleMenu.state()["options"]==nlohmann::json::array({"USE","CANCEL"}),"battle items exposed Give/Toss");
    battleMenu.activate("0");battleMenu.activate("1");
    check(battleMenu.state()["screen"]=="message" && battleMenu.battleState()==snapshot,"full HP used a battle Potion");
    battleMenu.back();battleMenu.activate("0");
    check(battleMenu.battleState()==snapshot && battleMenu.state()["screen"]=="","battle menu applied healing before resolution");
    battleMenu.update({},.25f,true);check(battleMenu.takeBattlePotion()==0 && battleMenu.takeBattlePotion()==-1,"Potion intent was lost or repeated");
    cyberpunk::battle::BattleSession itemBattle(battleConfig);
    itemBattle.setPlayerState(snapshot);
    check(itemBattle.state()["party"][0]["held_item"]=="Potion" &&
        itemBattle.state()["party"][0]["attack"]==rules["pokemon"][0]["attack"] &&
        itemBattle.state()["party"][0]["moves"][0]["accuracy"]==rules["pokemon"][0]["moves"][0]["accuracy"],"battle summary metadata missing");
    const auto commandBefore=itemBattle.state();itemBattle.queuePotion(0);
    check(itemBattle.state()==commandBefore,"Potion intent accepted outside Items");
    itemBattle.select(2);const auto itemBefore=itemBattle.state();
    for(int target:{-1,1,2,4})itemBattle.queuePotion(target);
    check(itemBattle.state()==itemBefore,"invalid Potion target mutated battle");
    itemBattle.queuePotion(0);
    check(itemBattle.state()["actor"]==1 && itemBattle.state()["potion_count"]==1 &&
        itemBattle.state()["available_potions"]==0 && itemBattle.state()["party"][0]["hp"]==30,"queued Potion consumed stock or healed early");
    itemBattle.select(2);const auto reserved=itemBattle.state();itemBattle.queuePotion(0);
    check(itemBattle.state()==reserved && !itemBattle.state()["options"][0]["enabled"].get<bool>(),"second actor spent reserved Potion");
    itemBattle.back();itemBattle.select(3);itemBattle.select(2);
    check(itemBattle.state()["screen"]=="resolving","Both actions did not start the turn");
    const auto action=itemBattle.state()["current_action"];
    check(action["kind"]=="potion","Potion did not resolve first");
    const int applyTick=action["caller"]["announcement_end"];
    check(applyTick>0,"Potion has no announcement");
    for(int tick=1;tick<applyTick;++tick)itemBattle.step();
    check(itemBattle.state()["party"][0]["hp"]==30 && itemBattle.state()["potion_count"]==1,
        "Potion applied before its announcement ended");
    itemBattle.step();
    check(itemBattle.state()["party"][0]["hp"]==50 && itemBattle.state()["potion_count"]==0,"Potion was not applied once on its battle action");
    itemBattle.reset();check(itemBattle.state()["available_potions"]==1,"reset retained reserved stock");
    battleConfig["pokemon"][0]["hp"]=0;
    cyberpunk::battle::BattleSession faintedTarget(battleConfig);faintedTarget.select(2);
    const auto faintedBefore=faintedTarget.state();faintedTarget.queuePotion(0);
    check(faintedTarget.state()==faintedBefore,"Potion revived a fainted Pokemon");
    std::cout<<"PASS field navigation, modal focus, pockets, party/items and transactional battle handoff\n";
    return 0;
 } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
