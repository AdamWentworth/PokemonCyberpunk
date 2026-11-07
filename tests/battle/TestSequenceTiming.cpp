#include "game/battle/presentation/BattleFaintVisuals.h"
#include "game/battle/BattleSequenceTiming.h"
#include <fstream>
#include <iostream>
#include <source_location>
using namespace cyberpunk::battle;
using nlohmann::json;
void check(bool value, std::source_location loc=std::source_location::current()) {
    if (!value) throw std::runtime_error("Sequence timing line "+std::to_string(loc.line()));
}
int main(int argc,char** argv) try {
    if (argc==2) {
        // External qualification feeds expected results from unmodified original C.
        std::ifstream file(argv[1]); const auto cases=json::parse(file);
        if(cases.is_object() && cases.contains("faint_visuals")) {
            cyberpunk::battle::presentation::BattleFaintVisuals visuals(cases.at("faint_visuals"));
            const FaintPresentation plan{230,287,307,306,500,{230,306}};
            unsigned count=0;
            for(const auto& filter:cases.at("filters")) {
                const int target=filter.at("target");
                for(const auto& row:filter.at("rows")) {
                    const double age=row.at(0).get<int>()+(target==0?0:230);
                    const auto state=visuals.at(age,&plan);
                    const auto& actual=target==0?state.screen:target==1?state.floor:state.actor;
                    for(std::size_t c=0;c<4;++c)
                        check(std::abs(actual[c]-row.at(c+1).get<float>()*(target!=0 && c<3?2.f:1.f)/255.f)<1e-6f);
                    ++count;
                }
            }
            std::cout<<count<<" original-C faint color samples passed\\n";
            return 0;
        }
        for (const auto& c : cases) {
            if (c.at("command")=="query") {
                check(sequenceQuery(c.at("kind"),c.at("phase"),c.at("type"),
                    readSequenceRow(c.at("row")),c.at("shift"))==c.at("expected"));
            } else {
                BattleSequenceMarkers owner{{readSequenceRow(c.at("row"))}};
                const auto result=linkSequence(readSequenceProgram(c.at("program")),owner);
                json actual=json::array();
                for (const auto& e: result.entries) actual.push_back({e.entry.id,e.start-result.preRoll});
                check(actual==c.at("expected"));
            }
        }
        std::cout << cases.size() << " original-C comparison cases passed\n";
        return 0;
    }
    SequenceProgram program;program.kind=0;program.phase=3;
    SequenceEntry first;first.id=1;first.type=2;first.ownAnchor=1;first.markers.fill(0);
    first.markers[1]=22;first.markers[2]=50;
    SequenceEntry next;next.id=2;next.type=3;next.parentId=1;next.parentAnchor=2;next.markers.fill(0);
    program.entries={first,next};
    BattleSequenceMarkers owner{{readSequenceRow(json::array({0,190,358}))}};
    const auto linked=linkSequence(program,owner);
    check(linked.preRoll==22 && linked.entryStart(1)==0 && linked.entryStart(2)==50);
    check(linked.queries[0]==22 && linked.queries[2]==212 && !linked.stopTick());
    program.entries[0].type=1;program.entries[0].stopAfter=5;
    check(linkSequence(program,owner).stopTick()==5);
    program.entries[0].stopAfter=0;
    check(linkSequence(program,owner).stopTick()==1);
    program.entries[0].markers[2].reset();
    bool rejected=false;
    try { (void)linkSequence(program,owner); } catch(const std::exception&) {rejected=true;}
    check(rejected);
    program.entries={next};program.entries[0].parentAnchor=1;
    check(linkSequence(program,owner).entryStart(2)==190);

    // The source caller switches owner/camera at phase start, independently
    // of a recipient entry's delayed first visible frame.
    MoveSequenceProgram move;move.startTick=72;
    move.attack.phase=1;move.attack.kind=0;
    SequenceEntry stop;stop.id=1;stop.type=1;stop.stopAfter=5;stop.markers.fill(0);
    move.attack.entries={stop};move.attackEffectEntry=1;
    move.recipient.phase=2;move.recipient.kind=0;
    SequenceEntry visual;visual.id=2;visual.type=3;visual.parentId=0;visual.parentAnchor=1;visual.markers.fill(0);
    move.recipient.entries={visual};move.recipientEffectEntry=2;move.resourceTicks={0,80};
    auto resolved=resolveMoveSequence(*findMovePresentation("bite"),move,owner,owner);
    check(resolved.recipientStartTick==77 && resolved.damageTick==267 && resolved.cameraCutTick()==77);
    auto roundTrip=*findMovePresentation("bite");readMoveSequence(roundTrip,moveSequenceJson(resolved));
    check(roundTrip.recipientStartTick==77 && roundTrip.cameraCutTick()==77);
    auto invalid=moveSequenceJson(resolved);invalid["recipient_start"]=268;
    rejected=false;try {readMoveSequence(roundTrip,invalid);}catch(const std::exception&){rejected=true;}
    check(rejected);
    std::cout << "Shared sequence linking, pre-roll, stop and missing-input contracts passed\n";
    return 0;
} catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
