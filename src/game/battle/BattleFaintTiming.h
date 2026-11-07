#pragma once
#include "game/battle/BattleSequenceTiming.h"

namespace cyberpunk::battle {
// Times are relative to the KO contact, in fixed 60 Hz simulation ticks.
struct FaintPresentation {
    int recallStart=0, scaleStart=0, scaleEnd=0, hide=0, complete=0;
    std::array<int,2> sounds{};
    float scale(double age) const {
        return static_cast<float>(1.0-std::clamp((age-scaleStart)/(scaleEnd-scaleStart),0.0,1.0));
    }
};
inline FaintPresentation readFaintPresentation(const nlohmann::json& data) {
    FaintPresentation p{data.at("recall_start"),data.at("scale_start"),data.at("scale_end"),
        data.at("hide"),data.at("complete"),data.at("sounds").get<std::array<int,2>>()};
    requireSequence(p.recallStart>=0 && p.scaleStart>=p.recallStart &&
        p.scaleEnd>p.scaleStart && p.hide>p.scaleStart && p.hide<=p.scaleEnd &&
        p.complete>std::max(p.scaleEnd,p.hide) && p.complete<=36000 &&
        p.sounds[0]>=p.recallStart && p.sounds[1]>=p.sounds[0] && p.sounds[1]<p.complete,
        "Invalid faint presentation");
    return p;
}
inline nlohmann::json faintPresentationJson(const FaintPresentation& p) {
    return {{"recall_start",p.recallStart},{"scale_start",p.scaleStart},{"scale_end",p.scaleEnd},
        {"hide",p.hide},{"complete",p.complete},{"sounds",p.sounds}};
}
inline FaintPresentation resolveFaintPresentation(const nlohmann::json& data,
                                                 const BattleSequenceMarkers& owner) {
    requireSequence(data.at("schema")=="colosseum-faint-sequence-v1","Unsupported faint sequence");
    const auto program=readSequenceProgram(data.at("program"));
    requireSequence(program.kind==10 && program.phase==4,"Faint sequence needs the faint owner row");
    const auto linked=linkSequence(program,owner);
    const auto entry=[&](const char* key,int type)->const LinkedSequenceEntry& {
        const int id=data.at(key);
        for(const auto& e:linked.entries) if(e.entry.id==id) {
            requireSequence(e.entry.type==type,"Wrong faint entry type");return e;
        }
        throw std::runtime_error("Missing faint sequence entry");
    };
    const auto& effect=entry("effect_entry",2);
    const auto& scaling=entry("scale_entry",2);
    const auto& hidden=entry("hide_entry",6);
    requireSequence(hidden.entry.ownerControl==2,"Faint hide entry is not an owner-hide control");
    const auto stop=linked.stopTick();
    requireSequence(stop.has_value(),"Faint sequence needs an explicit completion control");
    const int scaleStart=data.at("scale_start"),scaleEnd=data.at("scale_end");
    requireSequence(data.at("message_ticks")==64 && data.at("cleanup_ticks")==1,
                    "Unsupported faint message/held-filter lifecycle");
    const int complete=sequenceTick(std::int64_t(*stop)+data.at("cleanup_ticks").get<int>());
    requireSequence(scaleStart>=0 && scaleEnd>scaleStart && scaleEnd<=36000,"Invalid faint scale keys");
    FaintPresentation p{effect.start,sequenceTick(std::int64_t(scaling.start)+scaleStart),
        sequenceTick(std::int64_t(scaling.start)+scaleEnd),hidden.start,complete,{}};
    const auto& sounds=data.at("sound_entries");
    requireSequence(sounds.is_array() && sounds.size()==2,"Invalid faint sound binding");
    for(std::size_t i=0;i<2;++i) {
        const int id=sounds[i];bool found=false;
        for(const auto& e:linked.entries) if(e.entry.id==id) {
            requireSequence(e.entry.type==5 && e.entry.soundId==(i==0?1140:1163),
                            "Faint sound does not match prepared recall audio");
            p.sounds[i]=e.start;found=true;break;
        }
        requireSequence(found,"Missing faint sound entry");
    }
    return readFaintPresentation(faintPresentationJson(p));
}
}
