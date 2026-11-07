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
struct MoveSequenceProgram {
    int startTick=0, attackEffectEntry=0, recipientEffectEntry=0, contactOffset=0;
    bool environment=false;
    SequenceProgram attack, recipient;
};
inline std::map<std::string,MoveSequenceProgram> readMoveSequencePrograms(const nlohmann::json& config) {
    std::map<std::string,MoveSequenceProgram> result;
    if (!config.contains("sequence_programs")) return result;
    requireSequence(config.at("sequence_programs").is_object(), "Invalid move sequence registry");
    for (const auto& [id,data] : config.at("sequence_programs").items()) {
        MoveSequenceProgram program;
        program.startTick=data.at("start_tick");
        program.attackEffectEntry=data.at("attack_effect_entry");
        program.recipientEffectEntry=data.at("recipient_effect_entry");
        program.contactOffset=data.at("contact_offset");
        program.environment=data.value("environment",false);
        program.attack=readSequenceProgram(data.at("attack"));
        program.recipient=readSequenceProgram(data.at("recipient"));
        requireSequence(program.startTick>0 && program.startTick<=36000 &&
            program.contactOffset>=0 && program.contactOffset<=36000 &&
            program.attack.phase==1 && program.recipient.phase==2, "Invalid move sequence binding");
        result.emplace(id,std::move(program));
    }
    return result;
}
inline MovePresentation resolveMoveSequence(const MovePresentation& base, const MoveSequenceProgram& program,
    const BattleSequenceMarkers& actor, const BattleSequenceMarkers& target) {
    const auto attack=linkSequence(program.attack,actor);
    const auto recipient=linkSequence(program.recipient,target);
    const auto release=attack.stopTick();
    // Automatic emitter/model completion needs a live resource provider. Never
    // replace that missing input with a guessed timeout or another move's wait.
    requireSequence(release.has_value(), "Attack sequence needs a resource-completion provider");
    requireSequence(recipient.entryStart(program.recipientEffectEntry)==0,
                    "Portable recipient package must start at its phase origin");
    auto result=base;
    result.sequenceStartTick=program.startTick;
    result.animationTick=sequenceTick(std::int64_t(program.startTick)+attack.queries[0]);
    result.attackTick=sequenceTick(std::int64_t(program.startTick)+attack.entryStart(program.attackEffectEntry));
    result.damageTick=sequenceTick(std::int64_t(program.startTick)+*release);
    result.animationEndTick=result.damageTick;
    result.recoilTick=sequenceTick(std::int64_t(result.damageTick)+program.contactOffset);
    result.completionTick=sequenceTick(std::int64_t(result.damageTick)+
        recipient.stopTick().value_or(recipient.queries[2]));
    result.environmentStartTick=program.environment ? program.startTick : 0;
    requireSequence(result.animationEndTick>result.animationTick &&
        result.damageTick>=result.attackTick && result.completionTick>=result.recoilTick,
        "Incoherent portable move sequence binding");
    return result;
}

// One schedule crosses the rules/presentation boundary. All consumers use it;
// no camera, VFX or animation owner independently derives species-specific ticks.
inline nlohmann::json moveSequenceJson(const MovePresentation& move) {
    return {{"sequence_start", move.sequenceStartTick}, {"animation", move.animationTick},
        {"animation_end", move.animationEndTick}, {"attack", move.attackTick},
        {"damage", move.damageTick}, {"recoil", move.recoilTick},
        {"completion", move.completionTick}, {"environment", move.environmentStartTick}};
}
inline void readMoveSequence(MovePresentation& move, const nlohmann::json& data) {
    move.sequenceStartTick = data.at("sequence_start");
    move.animationTick = data.at("animation");
    move.animationEndTick = data.at("animation_end");
    move.attackTick = data.at("attack");
    move.damageTick = data.at("damage");
    move.recoilTick = data.at("recoil");
    move.completionTick = data.at("completion");
    move.environmentStartTick = data.at("environment");
    if (move.sequenceStartTick <= 0 || move.animationTick < move.sequenceStartTick ||
        move.attackTick < move.sequenceStartTick || move.damageTick < move.attackTick ||
        move.animationEndTick <= move.animationTick || move.recoilTick < move.damageTick ||
        move.completionTick < move.recoilTick || move.completionTick > 36000 ||
        (move.environmentStartTick != 0 && move.environmentStartTick != move.sequenceStartTick))
        throw std::runtime_error("Invalid resolved move sequence");
}
} // namespace cyberpunk::battle
