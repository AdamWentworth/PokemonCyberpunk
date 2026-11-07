#pragma once
#include "game/battle/BattleFaintTiming.h"
#include <cmath>

namespace cyberpunk::battle::presentation {
struct FaintVisualState {
    std::array<float,4> actor{1,1,1,1}, floor{1,1,1,1}, screen{};
};
// Prepared color keys, never raw WZX parsing in the game.
class BattleFaintVisuals {
    struct Key { int ticks; std::array<int,4> start,end; };
    std::array<std::vector<Key>,3> tracks_;
    std::array<int,4> sample(std::size_t target,double age) const {
        if(age<0)return target==0?std::array<int,4>{}:std::array<int,4>{128,128,128,255};
        for(const auto& key:tracks_[target]) {
            if(key.ticks<0 || age<key.ticks) {
                const float ratio=key.ticks<0?0.f:static_cast<float>(age/key.ticks);
                std::array<int,4> color{};
                for(std::size_t i=0;i<4;++i)color[i]=static_cast<int>(
                    static_cast<float>(key.start[i])+ratio*static_cast<float>(key.end[i]-key.start[i]));
                return color;
            }
            age-=key.ticks;
        }
        return tracks_[target].back().end;
    }
public:
    explicit BattleFaintVisuals(const nlohmann::json& data) {
        battle::requireSequence(data.at("schema")=="colosseum-faint-visuals-v1" &&
            data.at("visual")=="effects/colosseum/pokemon-recall/poke-ball/recall.vfx.json",
            "Unqualified faint visual product");
        const auto& attachment=data.at("attachment");
        battle::requireSequence(attachment.at("part")==0 &&
            attachment.at("components")=="position-rotation" && attachment.at("sample")=="recall-start" &&
            attachment.at("scale")=="effect","Unsupported faint visual attachment");
        const auto& filters=data.at("filters");
        battle::requireSequence(filters.size()==3,"Incomplete faint filters");
        for(const auto& filter:filters) {
            const int target=filter.at("target");
            battle::requireSequence(target>=0 && target<3 && tracks_[target].empty(),
                                    "Invalid faint filter target");
            battle::requireSequence(filter.at("origin")==(target==0?"contact":"recall"),
                                    "Invalid faint filter origin");
            for(const auto& raw:filter.at("keys")) {
                Key key{raw.at("ticks"),raw.at("start").get<std::array<int,4>>(),
                    raw.at("end").get<std::array<int,4>>()};
                battle::requireSequence(key.ticks==-1 || (key.ticks>0 && key.ticks<=36000),
                                        "Invalid faint color duration");
                battle::requireSequence(tracks_[target].empty() || tracks_[target].back().ticks!=-1,
                                        "Key follows held faint color");
                for(std::size_t i=0;i<4;++i)battle::requireSequence(
                    key.start[i]>=0 && key.start[i]<=255 && key.end[i]>=0 && key.end[i]<=255,
                    "Invalid faint color");
                battle::requireSequence(key.ticks!=-1 || key.start==key.end,"Held color must be prepared");
                tracks_[target].push_back(key);
            }
            battle::requireSequence(!tracks_[target].empty(),"Empty faint filter");
        }
    }
    FaintVisualState at(double age,const battle::FaintPresentation* plan) const {
        FaintVisualState state;
        if(!plan || !std::isfinite(age) || age<0 || age>=plan->complete)return state;
        for(std::size_t target=0;target<3;++target) {
            const double tick=std::floor(age)-(target==0?0:plan->recallStart);
            if(tick<0)continue;
            const auto color=sample(target,tick);
            auto& out=target==0?state.screen:target==1?state.floor:state.actor;
            for(std::size_t i=0;i<4;++i)
                out[i]=static_cast<float>(color[i])*(target!=0 && i<3?2.f:1.f)/255.f;
        }
        return state;
    }
};
}
