#pragma once
#include "game/battle/MovePresentation.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <stdexcept>
#include <vector>

namespace cyberpunk::battle {
using SequenceMarkerRow = std::array<std::optional<int>, 16>;
inline void requireSequence(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}
inline int sequenceTick(std::int64_t value) {
    requireSequence(value >= -36000 && value <= 36000, "Sequence tick outside supported range");
    return static_cast<int>(value);
}
inline SequenceMarkerRow readSequenceRow(const nlohmann::json& data) {
    requireSequence(data.is_array() && data.size() <= 16, "Invalid sequence marker row");
    SequenceMarkerRow result;
    result.fill(0); // Original owner/entry storage has sixteen zero-initialized slots.
    for (std::size_t i=0; i<data.size(); ++i) {
        if (data[i].is_null()) result[i].reset(); // Unresolved resource lifetime.
        else {
            requireSequence(data[i].is_number_integer(), "Sequence marker must be an integer");
            result[i] = sequenceTick(data[i].get<std::int64_t>());
        }
    }
    return result;
}
inline int sequenceMarker(const SequenceMarkerRow& row, int index) {
    requireSequence(index >= 0 && index < 16 && row[index].has_value(),
                    "Unresolved sequence anchor");
    return *row[index];
}
struct BattleSequenceMarkers { std::vector<SequenceMarkerRow> rows; };
inline std::optional<BattleSequenceMarkers> readSequenceMarkers(const nlohmann::json& pokemon) {
    if (!pokemon.contains("sequence_markers")) return std::nullopt;
    const auto& data = pokemon.at("sequence_markers");
    requireSequence(data.is_array() && !data.empty() && data.size() <= 256,
                    "Invalid prepared owner table");
    BattleSequenceMarkers result;
    for (const auto& row : data) result.rows.push_back(readSequenceRow(row));
    return result;
}

struct SequenceEntry {
    int id=0, type=0, parentId=0, ownAnchor=0, parentAnchor=0;
    SequenceMarkerRow markers{};
    std::optional<int> stopAfter;
    std::optional<int> ownerControl, soundId;
};
struct SequenceProgram {
    int kind=0, phase=0;
    std::vector<SequenceEntry> entries;
};
inline SequenceProgram readSequenceProgram(const nlohmann::json& data) {
    requireSequence(data.at("schema") == "colosseum-sequence-program-v1" &&
                    data.at("ticks_per_second") == 60, "Unsupported prepared sequence");
    SequenceProgram result;
    result.kind=data.at("kind"); result.phase=data.at("phase");
    requireSequence(result.kind>=0 && result.kind<=16 && result.phase>=1 && result.phase<=4 &&
                    data.at("entries").is_array() && data.at("entries").size()<=256,
                    "Invalid sequence program");
    for (const auto& source : data.at("entries")) {
        SequenceEntry entry;
        entry.id=source.at("id"); entry.type=source.at("type");
        entry.parentId=source.at("parent_id");
        entry.ownAnchor=source.at("own_anchor"); entry.parentAnchor=source.at("parent_anchor");
        entry.markers=readSequenceRow(source.at("markers"));
        requireSequence(entry.id>0 && entry.parentId>=0 && entry.type>=1 && entry.type<=6 &&
            entry.ownAnchor>=0 && entry.ownAnchor<16 && entry.parentAnchor>=0 && entry.parentAnchor<16 &&
            std::none_of(result.entries.begin(),result.entries.end(),
                [&](const auto& other){return other.id==entry.id;}), "Invalid sequence entry");
        if (source.contains("stop_after")) {
            entry.stopAfter=sequenceTick(source.at("stop_after").get<std::int64_t>());
            requireSequence(entry.type==1 && *entry.stopAfter>=0, "Invalid sequence stop control");
        }
        if (source.contains("owner_control")) {
            entry.ownerControl=source.at("owner_control").get<int>();
            requireSequence(entry.type==6 && *entry.ownerControl>=0 && *entry.ownerControl<=9,
                            "Invalid owner control");
        }
        if (source.contains("sound_id")) {
            entry.soundId=source.at("sound_id").get<int>();
            requireSequence(entry.type==5 && *entry.soundId>0 && *entry.soundId<=65535,
                            "Invalid sound identity");
        }
        result.entries.push_back(std::move(entry));
    }
    return result;
}
struct LinkedSequenceEntry {
    SequenceEntry entry;
    int start=0;
};
struct LinkedSequence {
    int kind=0, preRoll=0;
    std::vector<LinkedSequenceEntry> entries;
    std::array<int,8> queries{};
    int entryStart(int id) const {
        for (const auto& value : entries) if (value.entry.id==id) return value.start;
        throw std::runtime_error("Portable effect entry absent from sequence");
    }
    std::optional<int> stopTick() const {
        std::optional<int> result;
        for (const auto& value : entries) if (value.entry.stopAfter) {
            // EntryStart does not also update it; a zero wait releases on its next update.
            const int stop=sequenceTick(std::int64_t(value.start)+std::max(1,*value.entry.stopAfter));
            if (!result || stop<*result) result=stop;
        }
        return result;
    }
};
inline int sequenceQuery(int kind, int phase, int type, const SequenceMarkerRow& row, int preRoll) {
    requireSequence(phase>=1 && phase<=4 && type>=0 && type<8, "Invalid sequence query");
    requireSequence(!(phase==1 && kind>=8 && kind<=10) &&
        !(phase==2 && kind!=0 && (kind<8 || kind>11) && kind!=16), "Invalid sequence phase kind");
    if (type==7) return 0;
    if (type==0) return preRoll;
    const bool start=type==3 || type==4 || type==5;
    const int slot=(kind==0 || kind==11 || kind==16) ? (start?0:1) :
        (kind>=8 && kind<=10) ? (start?0:type==1?1:2) :
        (type==3 || type==5) ? 0 : type==4 ? 1 : type==1 ? 2 : 3;
    return sequenceTick(std::int64_t(preRoll)+sequenceMarker(row,slot));
}
inline LinkedSequence linkSequence(const SequenceProgram& program, const BattleSequenceMarkers& owner) {
    LinkedSequence result; result.kind=program.kind;
    const int count=static_cast<int>(owner.rows.size());
    // Preserve the loader's fallback comparison; reject its out-of-range equality case.
    if (result.kind==11 && count<result.kind) result.kind=0;
    else if (result.kind>=12 && result.kind<=15 && count<result.kind) result.kind=1;
    requireSequence(result.kind>=0 && result.kind<count, "Sequence owner row missing");
    const auto& markers=owner.rows[result.kind];
    for (const auto& entry : program.entries) {
        auto parent=std::find_if(result.entries.begin(),result.entries.end(),
            [&](const auto& other){return entry.parentId!=0 && other.entry.id==entry.parentId;});
        // Source links in file order. Missing/forward parents fall back to the owner.
        const std::int64_t anchor=parent==result.entries.end() ?
            sequenceMarker(markers,entry.parentAnchor) :
            std::int64_t(parent->start)+sequenceMarker(parent->entry.markers,entry.parentAnchor);
        LinkedSequenceEntry linked{entry,sequenceTick(anchor-sequenceMarker(entry.markers,entry.ownAnchor))};
        auto pos=result.entries.begin();
        if (pos!=result.entries.end() && !(pos->start>linked.start ||
            (entry.type==6 && pos->start==linked.start))) {
            // Exact linked-list insertion, including kind-6 same-time priority.
            while (pos+1!=result.entries.end()) {
                if ((pos+1)->start>linked.start || (entry.type==6 && pos->start==linked.start)) break;
                ++pos;
            }
            ++pos;
        }
        result.entries.insert(pos,std::move(linked));
    }
    for (const auto& entry : result.entries) result.preRoll=std::max(result.preRoll,-entry.start);
    for (auto& entry : result.entries) entry.start=sequenceTick(std::int64_t(entry.start)+result.preRoll);
    for (int type=0;type<8;++type)
        result.queries[type]=sequenceQuery(result.kind,program.phase,type,markers,result.preRoll);
    return result;
}

// The source records are separate from portable-package clock conversions and
// our announcement/group/KO choices. No move name participates in the resolver.
enum class SequenceLayout { AttackRecipient, AttackOnly, RecipientOnly };
struct MoveSequenceProgram {
    int startTick=0, attackEffectEntry=0, recipientEffectEntry=0, contactOffset=0;
    int impactOffset=0, healOffset=0, cameraLead=0;
    int resultQuery=-1, healQuery=-1;
    bool resultAfterEffect=false;
    std::array<int,2> resourceTicks{};
    bool environment=false;
    SequenceLayout layout=SequenceLayout::AttackRecipient;
    SequenceProgram attack, recipient;
    std::optional<SequenceProgram> announcement;
};
inline std::map<std::string,MoveSequenceProgram> readMoveSequencePrograms(const nlohmann::json& config) {
    std::map<std::string,MoveSequenceProgram> result;
    if (!config.contains("sequence_programs")) {
        requireSequence(!config.value("require_sequence_programs",false),
                        "Required move sequence registry is missing");
        return result;
    }

    std::optional<SequenceProgram> announcement;
    if (config.contains("announcement_sequence")) {
        announcement=readSequenceProgram(config.at("announcement_sequence"));
        requireSequence(announcement->kind==0 && announcement->phase==4 &&
            announcement->entries.size()==1 && announcement->entries[0].type==1 &&
            announcement->entries[0].stopAfter.has_value(), "Unsupported announcement sequence");
    }
    requireSequence(announcement.has_value() || !config.value("require_sequence_programs",false),
                    "Required shared announcement sequence is missing");
    requireSequence(config.at("sequence_programs").is_object(), "Invalid move sequence registry");
    for (const auto& [id,data] : config.at("sequence_programs").items()) {
        MoveSequenceProgram program;

        requireSequence(!announcement || !data.contains("start_tick"),
                        "Per-move origin conflicts with the shared announcement sequence");
        program.announcement=announcement;
        program.startTick=announcement ? 0 : data.at("start_tick").get<int>();
        program.attackEffectEntry=data.value("attack_effect_entry",0);
        program.recipientEffectEntry=data.value("recipient_effect_entry",0);
        program.contactOffset=data.value("contact_offset",0);
        program.impactOffset=data.value("impact_offset",0);
        program.healOffset=data.value("heal_offset",0);
        program.resultQuery=data.value("result_query",-1);
        program.healQuery=data.value("heal_query",-1);
        program.resultAfterEffect=data.value("result_after_effect",false);
        requireSequence(program.resultQuery>=-1 && program.resultQuery<8 &&
            program.healQuery>=-1 && program.healQuery<8 &&
            !(program.healQuery>=0 && data.contains("heal_offset")) &&
            !(program.resultAfterEffect && program.resultQuery>=0),"Conflicting caller timing");
        program.cameraLead=data.value("camera_lead",0);
        program.environment=data.value("environment",false);
        program.resourceTicks=data.value("resource_ticks",std::array<int,2>{});
        const auto layout=data.value("layout",std::string("attack-recipient"));
        requireSequence(layout=="attack-recipient" || layout=="attack-only" || layout=="recipient-only",
                        "Invalid sequence layout");
        program.layout=layout=="attack-only"?SequenceLayout::AttackOnly:
            layout=="recipient-only"?SequenceLayout::RecipientOnly:SequenceLayout::AttackRecipient;
        if (program.layout!=SequenceLayout::RecipientOnly) {
            program.attack=readSequenceProgram(data.at("attack"));
            requireSequence(program.attack.phase==1,"Invalid attack phase");
        }
        if (program.layout!=SequenceLayout::AttackOnly) {
            program.recipient=readSequenceProgram(data.at("recipient"));
            requireSequence(program.recipient.phase==2 || program.recipient.phase==3,"Invalid recipient phase");
        }
        requireSequence(announcement || (program.startTick>0 && program.startTick<=36000),"Invalid sequence origin");
        for (int tick : {program.contactOffset,program.impactOffset,program.healOffset,
                         program.cameraLead,program.resourceTicks[0],program.resourceTicks[1]})
            requireSequence(tick>=0 && tick<=36000,"Invalid sequence binding time");
        result.emplace(id,std::move(program));
    }
    if (config.value("require_sequence_programs",false))
        for (const auto& move : movePresentations)
            requireSequence(result.contains(std::string(move.id)),"Registered move lacks a shared sequence program");
    return result;
}
inline int sequenceEffectStart(const LinkedSequence& linked, int entry) {
    return entry==0?0:linked.entryStart(entry);
}
inline int sequenceCompletion(const LinkedSequence& linked, int resourceStart, int resourceTicks) {
    // Explicit stop commands release held resources. Otherwise the owner wait
    // and the prepared portable resource must both finish (wazaSequenceUpdate).
    if (const auto stop=linked.stopTick()) return *stop;
    return std::max(linked.queries[2],sequenceTick(std::int64_t(resourceStart)+resourceTicks));
}
inline MovePresentation resolveMoveSequence(const MovePresentation& base, const MoveSequenceProgram& program,
    const BattleSequenceMarkers& actor, const BattleSequenceMarkers& target) {
    const int origin=program.announcement ?
        *linkSequence(*program.announcement,actor).stopTick() : program.startTick;
    const bool hasAttack=program.layout!=SequenceLayout::RecipientOnly;
    const bool hasRecipient=program.layout!=SequenceLayout::AttackOnly;
    const auto attack=hasAttack?linkSequence(program.attack,actor):LinkedSequence{};
    const auto recipient=hasRecipient?linkSequence(program.recipient,target):LinkedSequence{};
    const auto& primary=hasAttack?attack:recipient;
    auto result=base;
    result.sequenceStartTick=origin;
    result.animationTick=sequenceTick(std::int64_t(origin)+primary.queries[0]);
    result.motion=primary.kind==0?AttackMotion::Idle:base.motion;
    result.attackPlaybackRate=1.0f;
    result.attackTick=sequenceTick(std::int64_t(origin)+
        (hasAttack?sequenceEffectStart(attack,program.attackEffectEntry):0));
    int recipientOrigin=origin;
    if (hasAttack && hasRecipient) {
        // All currently chained source programs have a qualified explicit stop.
        // A future resource-driven chained phase needs live completion input.
        const auto release=attack.stopTick();
        requireSequence(release.has_value(),"Chained attack needs a resource-completion provider");
        recipientOrigin=sequenceTick(std::int64_t(origin)+*release);
    }
    result.recipientStartTick=hasRecipient?recipientOrigin:0;
    if (hasRecipient) {
        result.damageTick=sequenceTick(std::int64_t(recipientOrigin)+
            sequenceEffectStart(recipient,program.recipientEffectEntry));
        result.completionTick=sequenceTick(std::int64_t(recipientOrigin)+
            sequenceCompletion(recipient,result.damageTick-recipientOrigin,program.resourceTicks[1]));
        result.waitForEffectCompletion=!recipient.stopTick();
    } else {
        result.damageTick=sequenceTick(std::int64_t(result.attackTick)+program.impactOffset);
        result.completionTick=sequenceTick(std::int64_t(origin)+
            sequenceCompletion(attack,result.attackTick-origin,program.resourceTicks[0]));
        result.waitForEffectCompletion=!attack.stopTick();
    }
    result.animationEndTick=hasAttack && hasRecipient?recipientOrigin:result.completionTick;
    result.recoilTick=sequenceTick(std::int64_t(result.damageTick)+program.contactOffset);
    const auto& resultSequence=hasRecipient?recipient:attack;
    const int resultOrigin=hasRecipient?recipientOrigin:origin;
    result.resultTick=program.resultAfterEffect?result.completionTick:
        program.resultQuery>=0?sequenceTick(std::int64_t(resultOrigin)+resultSequence.queries[program.resultQuery]):
        result.damageTick;
    result.healTick=base.behavior==MoveBehavior::Heal?
        program.healQuery>=0?sequenceTick(std::int64_t(resultOrigin)+resultSequence.queries[program.healQuery]):
        sequenceTick(std::int64_t(result.damageTick)+program.healOffset):0;
    requireSequence(result.resultTick>=result.damageTick && result.resultTick<=result.completionTick,
                    "Result outside move sequence");
    result.targetCameraTick=program.cameraLead?
        std::max(result.attackTick+1,result.damageTick-program.cameraLead):0;
    result.environmentStartTick=program.environment?origin:0;
    requireSequence(result.animationEndTick>result.animationTick &&
        result.damageTick>=result.attackTick && result.completionTick>=result.recoilTick &&
        result.completionTick>=result.healTick &&
        (!result.targetCameraTick || result.targetCameraTick<result.damageTick),
        "Incoherent portable move sequence binding");
    return result;
}

// GC6E01 support callers branch before wsCmd09. Full HP uses a 32-tick
// delay then resource 0x57; capped stats wait 32 then show the result without
// a move resource. Generic failure/active Reflect use the same 0x57 idle.
// See docs/colosseum/SOURCE_SUPPORT_FAILURES.md.
inline MovePresentation resolveSupportFailure(MovePresentation move, SupportFailure failure, int idleTicks) {
    requireSequence(failure!=SupportFailure::None && idleTicks>0,"Invalid support failure");
    const int origin=move.sequenceStartTick>0?move.sequenceStartTick:move.damageTick;
    move.failure=failure;
    move.sequenceStartTick=origin;
    move.damageTick=move.attackTick=move.recoilTick=origin;
    move.resultTick=origin+((failure==SupportFailure::FullHp ||
        failure==SupportFailure::StatAtMinimum || failure==SupportFailure::Miss)?32:0);
    move.animationTick=move.resultTick;
    move.completionTick=move.resultTick+std::max(64,
        failure==SupportFailure::StatAtMinimum?0:idleTicks);
    move.animationEndTick=move.completionTick;
    move.motion=AttackMotion::Idle;
    move.packages={};
    move.healTick=move.environmentStartTick=move.targetCameraTick=0;
    move.recipientStartTick=lowersOpponentStat(move.behavior) &&
        (failure==SupportFailure::Miss || failure==SupportFailure::StatAtMinimum)?move.resultTick:0;
    move.waitForEffectCompletion=false;
    return move;
}

// One schedule crosses the rules/presentation boundary. All consumers use it;
// no camera, VFX or animation owner independently derives species-specific ticks.
// wsCmd09 selects recipient idle 0x57 before any success sequence on a miss.
inline MovePresentation resolveDamageFailure(MovePresentation move, DamageFailure failure, int idleTicks) {
    requireSequence(failure!=DamageFailure::None && idleTicks>0,"Invalid damage failure");
    const int origin=move.sequenceStartTick>0?move.sequenceStartTick:move.damageTick;
    move.damageFailure=failure;
    move.sequenceStartTick=move.animationTick=move.attackTick=move.damageTick=origin;
    move.recipientStartTick=move.recoilTick=move.resultTick=origin;
    move.completionTick=move.animationEndTick=origin+idleTicks;
    move.motion=AttackMotion::Idle;
    move.packages={};
    move.healTick=move.environmentStartTick=move.targetCameraTick=0;
    move.waitForEffectCompletion=false;
    return move;
}

inline nlohmann::json moveSequenceJson(const MovePresentation& move) {
    return {{"sequence_start", move.sequenceStartTick}, {"animation", move.animationTick},
        {"animation_end", move.animationEndTick}, {"attack", move.attackTick},
        {"damage", move.damageTick}, {"recoil", move.recoilTick},
        {"completion", move.completionTick}, {"environment", move.environmentStartTick},
        {"heal",move.healTick},{"result",move.resultTick},{"camera_cut",move.targetCameraTick},
        {"recipient_start",move.recipientStartTick},
        {"motion",static_cast<int>(move.motion)},{"wait_effects",move.waitForEffectCompletion},
        {"support_failure",static_cast<int>(move.failure)},
        {"damage_failure",static_cast<int>(move.damageFailure)}};
}
inline void readMoveSequence(MovePresentation& move, const nlohmann::json& data) {
    const int failure=data.value("support_failure",0);
    requireSequence(failure>=0 && failure<=static_cast<int>(SupportFailure::Miss),
                    "Invalid support failure branch");
    move.failure=static_cast<SupportFailure>(failure);
    const int damageFailure=data.value("damage_failure",0);
    requireSequence(damageFailure>=0 && damageFailure<=static_cast<int>(DamageFailure::Immune),
                    "Invalid damage failure branch");
    move.damageFailure=static_cast<DamageFailure>(damageFailure);
    requireSequence(move.failure==SupportFailure::None || move.damageFailure==DamageFailure::None,
                    "Conflicting failure branches");
    if(!move.playsSuccessSequence()) move.packages={};
    move.sequenceStartTick = data.at("sequence_start");
    move.animationTick = data.at("animation");
    move.animationEndTick = data.at("animation_end");
    move.attackTick = data.at("attack");
    move.damageTick = data.at("damage");
    move.recoilTick = data.at("recoil");
    move.completionTick = data.at("completion");
    move.environmentStartTick = data.at("environment");
    move.healTick=data.value("heal",move.healTick);
    move.resultTick=data.value("result",move.damageTick);
    move.targetCameraTick=data.value("camera_cut",move.targetCameraTick);
    move.recipientStartTick=data.value("recipient_start",0);
    const int motion=data.value("motion",static_cast<int>(move.motion));
    requireSequence(motion>=0 && motion<=2,"Invalid sequence motion");
    move.motion=static_cast<AttackMotion>(motion);
    move.attackPlaybackRate=1.0f;
    move.waitForEffectCompletion=data.value("wait_effects",false);
    requireSequence(move.resultTick>=move.damageTick && move.resultTick<=move.completionTick &&
        move.healTick>=0 && move.healTick<=move.completionTick &&
        move.targetCameraTick>=0 && (!move.targetCameraTick || move.targetCameraTick<move.damageTick) &&
        (move.recipientStartTick==0 || (move.recipientStartTick>=move.sequenceStartTick &&
            move.recipientStartTick<=((move.failure==SupportFailure::Miss ||
                move.failure==SupportFailure::StatAtMinimum)?move.resultTick:move.damageTick))),
        "Invalid sequence effect event");
    if (move.sequenceStartTick <= 0 || move.animationTick < move.sequenceStartTick ||
        move.attackTick < move.sequenceStartTick || move.damageTick < move.attackTick ||
        move.animationEndTick <= move.animationTick || move.recoilTick < move.damageTick ||
        move.completionTick < move.recoilTick || move.completionTick > 36000 ||
        (move.environmentStartTick != 0 && move.environmentStartTick != move.sequenceStartTick))
        throw std::runtime_error("Invalid resolved move sequence");
}
} // namespace cyberpunk::battle
