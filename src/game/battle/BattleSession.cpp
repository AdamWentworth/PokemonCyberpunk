#include "game/battle/BattleHpTiming.h"
#include "game/battle/BattleSession.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace cyberpunk::battle {
namespace {
void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}
int stat(const nlohmann::json& item, const char* name) {
    const int value = item.at(name).get<int>();
    require(value > 0 && value <= 999, "Invalid battle stat");
    return value;
}
std::string messageName(std::string text) {
    for (char& c : text) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    return text;
}
float stageMultiplier(int stage) {
    return stage >= 0 ? (2.0f + stage) / 2.0f : 2.0f / (2.0f - stage);
}
} // namespace

BattleSession::BattleSession(const nlohmann::json& config) : config_(config) {
    require(config_.at("schema") == "pokemon-cyberpunk-battle-rules-v1" &&
            config_.at("pokemon").is_array() && config_.at("pokemon").size() == 4,
            "Battle rules need four ordered Pokemon");
    reset();
}

void BattleSession::setPlayerState(const nlohmann::json& field) {
    require(field.at("party").is_array() && field.at("party").size() == 2,
            "Field state needs two player Pokemon");
    auto next = config_;
    const int count = field.at("potion_count");
    require(count >= 0 && count <= 99, "Invalid field Potion count");
    next["potion_count"] = count;
    std::array<bool, 2> used{};
    for (int i = 0; i < 2; ++i) {
        const auto& source = field.at("party").at(i);
        int original = -1;
        for (int j = 0; j < 2; ++j)
            if (!used[j] && source.at("name") == config_["pokemon"][j].at("name")) original = j;
        require(original >= 0, "Field party identities changed");
        used[original] = true;
        auto p = config_["pokemon"][original];
        const int hp = source.at("hp");
        require(hp >= 0 && hp <= p.at("max_hp").get<int>() &&
                source.at("moves").size() == p.at("moves").size(), "Invalid field Pokemon state");
        p["hp"] = hp;
        const auto held = source.value("held_item", std::string{});
        require(held.empty() || held == "Potion", "Invalid held item");
        p["held_item"] = held;
        const auto originalMoves = p.at("moves");
        std::vector<bool> usedMoves(originalMoves.size(), false);
        for (std::size_t m = 0; m < p.at("moves").size(); ++m) {
            const auto& move = source["moves"][m];
            const int pp = move.at("pp");
            int match = -1;
            for (std::size_t j = 0; j < originalMoves.size(); ++j)
                if (!usedMoves[j] && move.at("name") == originalMoves[j].at("name")) match = static_cast<int>(j);
            require(match >= 0 && pp >= 0 && pp <= originalMoves[match].at("pp").get<int>(), "Invalid field move state");
            usedMoves[match] = true;
            p["moves"][m] = originalMoves[match];
            p["moves"][m]["current_pp"] = pp;
        }
        next["pokemon"][i] = std::move(p);
    }
    require(next["pokemon"][0]["hp"].get<int>() > 0 || next["pokemon"][1]["hp"].get<int>() > 0,
            "Cannot battle with a fainted party");
    // Validate the complete replacement before changing the running session.
    BattleSession validated(next);
    *this = std::move(validated);
}

void BattleSession::reset() {
    defenseCommands_={};
    defenseEvents_=nlohmann::json::array();
    callSequenceTicks_=72;
    require(config_.contains("call_sequence") || !config_.value("require_sequence_programs",false),
            "Required Call sequence is missing");
    if (config_.contains("call_sequence")) {
        const auto program=readSequenceProgram(config_.at("call_sequence"));
        require(program.kind==0 && program.phase==4 && program.entries.size()==1 &&
                program.entries[0].type==1 && program.entries[0].stopAfter.has_value(),
                "Unsupported Call sequence");
        SequenceMarkerRow row{}; row.fill(0);
        callSequenceTicks_=*linkSequence(program,BattleSequenceMarkers{{row}}).stopTick();
        require(callSequenceTicks_>0,"Empty Call sequence");
    }
    sequencePrograms_ = readMoveSequencePrograms(config_);
    for (int index = 0; index < 4; ++index) {
        const auto& source = config_.at("pokemon").at(index);
        Pokemon p;
        p.name = source.at("name").get<std::string>();
        p.sequenceMarkers = readSequenceMarkers(source);
        if (config_.contains("faint_sequence")) {
            require(p.sequenceMarkers.has_value(),"Faint sequence requires owner markers");
            p.faintPresentation=resolveFaintPresentation(config_.at("faint_sequence"),*p.sequenceMarkers);
        } else require(!config_.value("require_sequence_programs",false),"Missing required faint sequence");
        p.portrait = source.at("portrait").get<std::string>();
        require(!p.portrait.empty() && p.portrait.find_first_of("/\\") == std::string::npos &&
                p.portrait.find("..") == std::string::npos,
                "Battle portrait must be a file name");
        p.side = source.at("side").get<std::string>();
        p.type = source.at("type").get<std::string>();
        p.gender = source.at("gender").get<std::string>();
        p.heldItem = source.value("held_item", std::string{});
        require(!p.name.empty() && p.side == (index < 2 ? "player" : "opponent"),
                "Battle party order or name is invalid");
        require(p.gender == "male" || p.gender == "female", "Invalid battle Pokemon gender");
        p.level = stat(source, "level");
        p.expPercent = source.value("exp_percent", 0);
        require(p.expPercent >= 0 && p.expPercent <= 100, "Invalid EXP progress");
        p.maxHp = stat(source, "max_hp");
        p.hp = source.value("hp", p.maxHp);
        require(p.hp >= 0 && p.hp <= p.maxHp, "Invalid initial HP");
        p.attack = stat(source, "attack");
        p.defense = stat(source, "defense");
        p.specialAttack = stat(source, "special_attack");
        p.specialDefense = stat(source, "special_defense");
        p.speed = stat(source, "speed");
        require(source.at("moves").is_array() && !source.at("moves").empty() &&
                source.at("moves").size() <= 4, "Pokemon need one to four moves");
        for (const auto& entry : source.at("moves")) {
            Move move;
            move.name = entry.at("name").get<std::string>();
            move.type = entry.at("type").get<std::string>();
            move.category = entry.at("category").get<std::string>();
            move.id = entry.value("id", move.name);
            if (const auto* cue = findMovePresentation(move.id)) move.id = cue->id;
            move.power = entry.at("power").get<int>();
            move.accuracy = stat(entry, "accuracy");
            move.alwaysHits = entry.value("always_hits", false);
            move.maxPp = stat(entry, "pp");
            move.pp = entry.value("current_pp", move.maxPp);
            require(move.pp >= 0 && move.pp <= move.maxPp, "Invalid initial PP");
            move.priority = entry.at("priority").get<int>();
            require((move.category == "physical" || move.category == "special" ||
                     move.category == "status") && move.power >= 0 && move.power <= 999 &&
                    (move.category == "status" ? move.power == 0 : move.power > 0) &&
                    move.accuracy <= 100 && move.priority >= -6 && move.priority <= 6,
                    "Invalid battle move");
            const auto* cue = findMovePresentation(move.id);
            require(move.category != "status" || (cue &&
                (cue->behavior == MoveBehavior::Heal || cue->behavior == MoveBehavior::AllyBoost ||
                 cue->behavior == MoveBehavior::SideBarrier || lowersOpponentStat(cue->behavior))),
                    "Unsupported status move");
            p.moves.push_back(std::move(move));
        }
        party_[index] = std::move(p);
    }
    potionCount_ = config_.at("potion_count").get<int>();
    require(potionCount_ >= 0 && potionCount_ <= 99, "Invalid Potion count");
    planned_ = {};
    order_.clear();
    history_.clear();
    screen_ = BattleScreen::Command;
    outcome_ = "none";
    message_ = "CHOOSE " + party_[0].name + "'S ACTION";
    targetKind_ = ActionKind::Move;
    turn_ = 1;
    actor_ = 0;
    cursor_ = 0;
    chosenMove_ = -1;
    inspected_ = 0;
    actionIndex_ = 0;
    actionTick_ = 0;
    minimumActionCompletionTick_ = 0;
    pendingHeal_ = 0;
    lastMoveHit_ = false;
    lastMoveEffectiveness_ = 1.0f;
    complete_ = false;
    helpingHand_ = {};
    acted_ = {};
    reflectTurns_ = {};
    lastMoveSucceeded_ = false;
    changedStatRecipients_.clear();
    changedHpRecipients_={};
    utilityEffect_.clear();
    utilityEffectStart_=-1;
    utilityRecipients_.clear();
    narration_.clear();
    resultMessage_.clear();
    faintedRecipients_.clear(); faintMessageStart_=-1;
    randomState_ = 0x4d595df4u;
    actor_ = std::max(0, nextPlayer(-1));
    message_ = "CHOOSE " + party_[actor_].name + "'S ACTION";
    if (sideDefeated(0) || sideDefeated(1)) {
        outcome_ = sideDefeated(0) ? "defeat" : "victory";
        defenseCommands_={};
        screen_ = BattleScreen::Result;
        message_ = outcome_ == "victory" ? "WES WON THE BATTLE" : "WES LOST THE BATTLE";
    }
}

void BattleSession::navigate(int delta) {
    const auto list = options();
    if (list.empty()) return;
    if ((screen_ == BattleScreen::Command || screen_ == BattleScreen::Move || screen_ == BattleScreen::Call) && cursor_ < 4 &&
        (delta == -1 || delta == 1 || delta == -2 || delta == 2)) {
        const int next = cursor_ ^ (std::abs(delta) == 2 ? 2 : 1);
        if (next < static_cast<int>(list.size()) && next < 4) cursor_ = next;
        return;
    }
    if (std::abs(delta) == 2) {
        if (screen_ == BattleScreen::Target && list.size() == 2) cursor_ ^= 1;
        return;
    }
    const int size = static_cast<int>(list.size());
    cursor_ = (cursor_ + delta % size + size) % size;
}

void BattleSession::confirm() { select(cursor_); }

bool BattleSession::back() {
    if (screen_ == BattleScreen::Move || screen_ == BattleScreen::Item || screen_ == BattleScreen::Pokemon || screen_ == BattleScreen::Call) {
        screen_ = BattleScreen::Command;
    } else if (screen_ == BattleScreen::Target) {
        screen_ = targetKind_ == ActionKind::Potion ? BattleScreen::Item : BattleScreen::Move;
    } else if (screen_ == BattleScreen::Inspect) {
        screen_ = BattleScreen::Pokemon;
    } else if (screen_ == BattleScreen::Result) {
        complete_ = true;
        return true;
    } else {
        return false;
    }
    cursor_ = 0;
    return true;
}

void BattleSession::select(int index) {
    const auto list = options();
    if (index < 0 || index >= static_cast<int>(list.size()) ||
        !list[index].at("enabled").get<bool>()) return;
    cursor_ = index;
    if (screen_ == BattleScreen::Command) {
        if (index == 0) screen_ = BattleScreen::Move;
        else if (index == 1) screen_ = BattleScreen::Pokemon;
        else if (index == 2) screen_ = BattleScreen::Item;
        else screen_ = BattleScreen::Call;
        cursor_ = 0;
    } else if (screen_ == BattleScreen::Call) {
        if (index==3) { back(); return; }
        Action action{ActionKind::Call,actor_,actor_,-1,0};
        action.call=index==0?CallCommand::Dodge:index==1?CallCommand::Block:CallCommand::Focus;
        action.priority=callPriority(action.call);
        queue(action);
    } else if (screen_ == BattleScreen::Move) {
        const bool struggle = std::none_of(party_[actor_].moves.begin(),
            party_[actor_].moves.end(), [](const Move& move) { return move.pp > 0; });
        if (struggle && index == static_cast<int>(party_[actor_].moves.size()))
            chosenMove_ = -2;
        else if (index < static_cast<int>(party_[actor_].moves.size()))
            chosenMove_ = index;
        else { back(); return; }
        targetKind_ = ActionKind::Move;
        const auto* cue = chosenMove_ >= 0 ?
            findMovePresentation(party_[actor_].moves[chosenMove_].id) : nullptr;
        if (cue && cue->behavior != MoveBehavior::Damage) {
            Action action{ActionKind::Move, actor_, actor_, chosenMove_,
                          party_[actor_].moves[chosenMove_].priority};
            resolveTargets(action);
            queue(action);
            return;
        }
        screen_ = BattleScreen::Target;
        cursor_ = 0;
    } else if (screen_ == BattleScreen::Item) {
        if (index == 1) { back(); return; }
        targetKind_ = ActionKind::Potion;
        screen_ = BattleScreen::Target;
        cursor_ = 0;
    } else if (screen_ == BattleScreen::Pokemon) {
        if (index == 3) { back(); return; }
        if (index < 2) { inspected_ = index; screen_ = BattleScreen::Inspect; cursor_ = 0; }
    } else if (screen_ == BattleScreen::Inspect) {
        back();
    } else if (screen_ == BattleScreen::Target) {
        const int first = targetKind_ == ActionKind::Potion ? 0 : 2;
        int selected = -1;
        for (int candidate = first; candidate < first + 2; ++candidate) {
            if (party_[candidate].hp <= 0) continue;
            if (index-- == 0) { selected = candidate; break; }
        }
        if (selected >= 0 && targetKind_ == ActionKind::Potion) { queuePotion(selected); return; }
        if (selected >= 0) {
            const int priority = targetKind_ == ActionKind::Potion ? 6 :
                chosenMove_ == -2 ? 0 : party_[actor_].moves[chosenMove_].priority;
            queue({targetKind_, actor_, selected, chosenMove_, priority});
        }
    } else if (screen_ == BattleScreen::Result) {
        complete_ = true;
    }
}

int BattleSession::availablePotions() const {
    int count = potionCount_;
    if (screen_ != BattleScreen::Resolving && screen_ != BattleScreen::Result)
        for (int i = 0; i < actor_; ++i)
            if (party_[i].hp > 0 && planned_[i].kind == ActionKind::Potion) --count;
    return std::max(0, count);
}
void BattleSession::queuePotion(int target) {
    if ((screen_ != BattleScreen::Item && !(screen_ == BattleScreen::Target && targetKind_ == ActionKind::Potion)) ||
        target < 0 || target >= 2 || availablePotions() == 0 ||
        party_[target].hp <= 0 || party_[target].hp == party_[target].maxHp) return;
    queue({ActionKind::Potion, actor_, target, -1, 6});
}

void BattleSession::queue(Action action) {
    planned_[actor_] = action;
    const int next = nextPlayer(actor_);
    if (next < 0) startResolution();
    else {
        actor_ = next;
        screen_ = BattleScreen::Command;
        cursor_ = 0;
        message_ = "CHOOSE " + party_[actor_].name + "'S ACTION";
    }
}

void BattleSession::startResolution() {
    order_.clear();
    for (int index = 0; index < 2; ++index)
        if (party_[index].hp > 0) order_.push_back(planned_[index]);
    for (int index = 2; index < 4; ++index) {
        if (party_[index].hp <= 0) continue;
        const auto& p = party_[index];
        int choice = (turn_ - 1) % static_cast<int>(p.moves.size());
        if (p.moves[choice].pp == 0) {
            choice = -2;
            for (int move = 0; move < static_cast<int>(p.moves.size()); ++move)
                if (p.moves[move].pp > 0) { choice = move; break; }
        }
        const int target = party_[1].hp > 0 ? 1 : 0;
        order_.push_back({ActionKind::Move, index, target, choice,
            choice == -2 ? 0 : p.moves[choice].priority});
    }
    std::stable_sort(order_.begin(), order_.end(), [&](const Action& a, const Action& b) {
        if (a.priority != b.priority) return a.priority > b.priority;
        if (party_[a.actor].speed != party_[b.actor].speed)
            return party_[a.actor].speed > party_[b.actor].speed;
        return a.actor < b.actor;
    });
    screen_ = BattleScreen::Resolving;
    if (!order_.empty()) {
        resolveTargets(order_.front());
        announce(order_.front());
    }
    cursor_ = 0;
    actionIndex_ = 0;
    actionTick_ = 0;
    minimumActionCompletionTick_ = 0;
    lastMoveHit_ = false;
}

void BattleSession::announce(Action& action) {
    defenseEvents_=nlohmann::json::array();
    lastMoveHit_ = false;
    lastMoveEffectiveness_ = 1.0f;
    lastMoveSucceeded_ = false;
    changedStatRecipients_.clear();
    changedHpRecipients_={};
    utilityEffect_.clear();
    utilityEffectStart_=-1;
    utilityRecipients_.clear();
    narration_.clear();
    resultMessage_.clear();
    faintedRecipients_.clear(); faintMessageStart_=-1;
    prepareDamageOutcome(action);
    prepareStatOutcome(action);
    if (action.kind == ActionKind::Move) {
        const auto& moveName = action.move == -2 ? "Struggle" :
                               party_[action.actor].moves[action.move].name;
        message_ = party_[action.actor].name + " USED " + moveName +
                   " ON " + party_[action.target >= 0 ? action.target : action.actor].name;
        const auto* cue = presentation(action);
        // wsCmd02 closes at announcement-sequence completion, before move playback.
        // Production origin comes from the common 0x9e announcement record.
        const int end = cue ? (cue->sequenceStartTick > 0 ? cue->sequenceStartTick : cue->damageTick) : 24;
        if (party_[action.actor].hp > 0)
            narration_.open(NarrationKind::Announcement, message_, 0, end,
                {messageName(party_[action.actor].name) + " used", messageName(moveName) + "!"});
    } else if (action.kind == ActionKind::Potion) {
        message_ = "Wes used a POTION!";
        narration_.open(NarrationKind::Announcement, message_, 0, callerAnnouncementTicks,
            {"WES", "used POTION!"});
    } else {
        message_ = "Wes called " + party_[action.actor].name + "!";
        narration_.open(NarrationKind::Announcement, message_, 0, callerAnnouncementTicks);
        narration_.open(NarrationKind::Announcement, messageName(party_[action.actor].name)+", "+messageName(callCommandName(action.call))+"!",
            callerAnnouncementTicks, callSequenceTicks_);
    }
}

float BattleSession::effectiveness(const Move& move, const Pokemon& target) const {
    if (move.type == "psychic" && target.type == "dark") return 0.0f;
    if (move.type == "psychic" && target.type == "psychic") return .5f;
    if (move.type == "dark" && target.type == "psychic") return 2.0f;
    if (move.type == "dark" && target.type == "dark") return .5f;
    return 1.0f;
}

float BattleSession::offense(const Pokemon& p,const Move& move) {
    return move.category=="special" ? float(p.specialAttack) :
        std::max(1.0f,std::floor(p.attack*stageMultiplier(p.attackStage)));
}
float BattleSession::defense(const Pokemon& p,const Move& move) {
    return move.category=="special" ? float(p.specialDefense) :
        std::max(1.0f,std::floor(p.defense*stageMultiplier(p.defenseStage)));
}
bool BattleSession::moveHits(const Move& move,const Pokemon& user,int slot,int roll,
                             nlohmann::json& events) const {
    const auto& recipient=party_[slot];
    const float ordinary=std::min(100.0f,move.accuracy*accuracyStageMultiplier(user.accuracyStage));
    const float dodge=defenseCommands_[slot]==CallCommand::Dodge ?
        callDodgeChance(recipient.speed,user.speed) : 0;
    const float chance=callHitChance(ordinary,dodge,move.alwaysHits);
    const bool hit=roll<chance;
    if(!hit && roll<ordinary && dodge>0)
        events.push_back({{"target",slot},{"kind","dodge"},
            {"chance",dodge},{"ordinary_hit_chance",ordinary},{"final_hit_chance",chance},
            {"message",recipient.name+" dodged!"}});
    return hit;
}
void BattleSession::prepareDamageOutcome(Action& action) {
    action.damageOutcome.reset();
    if(action.kind!=ActionKind::Move || party_[action.actor].hp<=0 || action.targets.empty()) return;
    const auto* cue=presentation(action);
    if(cue && cue->behavior!=MoveBehavior::Damage && cue->behavior!=MoveBehavior::Spread) return;
    const Move struggle{"Struggle","normal","physical",50,100,1,1,0};
    const auto& user=party_[action.actor];
    const auto& move=action.move==-2?struggle:user.moves[action.move];
    if(move.pp<=0) return;
    DamageOutcome outcome;
    randomState_=randomState_*1664525u+1013904223u;
    const int roll=static_cast<int>((randomState_>>16)%100u);
    bool anyHit=false,allImmune=true;
    for(int slot:action.targets) {
        const bool hit=moveHits(move,user,slot,roll,outcome.defenseEvents);
        const float multiplier=effectiveness(move,party_[slot]);
        const auto failure=!hit?DamageFailure::Miss:multiplier==0?DamageFailure::Immune:DamageFailure::None;
        outcome.recipients.push_back({slot,failure,multiplier});
        anyHit|=failure==DamageFailure::None;
        allImmune&=failure==DamageFailure::Immune;
    }
    action.damageOutcome=std::move(outcome);
    if(!anyHit && cue)
        action.presentation=resolveDamageFailure(*cue,
            allImmune?DamageFailure::Immune:DamageFailure::Miss,callSequenceTicks_);
}

void BattleSession::prepareStatOutcome(Action& action) {
    action.statOutcome.reset();
    const auto* cue=presentation(action);
    if(action.kind!=ActionKind::Move || !cue || !lowersOpponentStat(cue->behavior) ||
       party_[action.actor].hp<=0 || action.targets.empty()) return;
    const auto& user=party_[action.actor];
    const auto& move=user.moves[action.move];
    if(move.pp<=0) return;
    StatOutcome outcome;
    bool anyChange=false,anyMiss=false;
    for(int slot:action.targets) {
        randomState_=randomState_*1664525u+1013904223u;
        const int roll=static_cast<int>((randomState_>>16)%100u);
        const bool hit=moveHits(move,user,slot,roll,outcome.defenseEvents);
        const int stage=cue->behavior==MoveBehavior::LowerAttack?
            party_[slot].attackStage:party_[slot].defenseStage;
        const auto failure=!hit?SupportFailure::Miss:
            stage==-6?SupportFailure::StatAtMinimum:SupportFailure::None;
        outcome.recipients.push_back({slot,failure});
        anyChange|=failure==SupportFailure::None;
        anyMiss|=failure==SupportFailure::Miss;
    }
    action.statOutcome=std::move(outcome);
    if(!anyChange)
        action.presentation=resolveSupportFailure(*cue,
            anyMiss?SupportFailure::Miss:SupportFailure::StatAtMinimum,callSequenceTicks_);
}

int BattleSession::damage(const Pokemon& attacker, const Pokemon& target, const Move& move) const {
    const float offense = BattleSession::offense(attacker,move);
    const float defense = BattleSession::defense(target,move);
    const float base = ((2.0f * attacker.level / 5.0f + 2.0f) * move.power *
        offense / defense / 50.0f + 2.0f);
    const float multiplier = (attacker.type == move.type ? 1.5f : 1.0f) *
        effectiveness(move, target);
    return multiplier == 0.0f ? 0 : std::max(1, static_cast<int>(std::floor(base * multiplier)));
}

void BattleSession::execute(const Action& action) {
    lastMoveHit_ = false;
    lastMoveEffectiveness_ = 1.0f;
    auto& user = party_[action.actor];
    acted_[action.actor] = true;
    if (user.hp <= 0) { log(user.name + " COULD NOT ACT"); return; }
    const int targetIndex = action.target;
    auto& target = party_[targetIndex >= 0 ? targetIndex : action.actor];
    if (action.kind == ActionKind::Call) {
        if(action.call==CallCommand::Focus) {
            lastMoveSucceeded_=user.accuracyStage<6;
            if(lastMoveSucceeded_) {
                ++user.accuracyStage;
                utilityEffect_="stat-up-gray";
                utilityEffectStart_=actionTick_;
                utilityRecipients_={action.actor};
            }
            resultMessage_=user.name+(lastMoveSucceeded_ ? "'s accuracy rose!" : "'s accuracy won't go higher!");
            log("WES CALLED "+user.name+(lastMoveSucceeded_ ? " - ACCURACY ROSE" : " - ACCURACY AT MAXIMUM"));
            return;
        }
        defenseCommands_[action.actor]=action.call;
        lastMoveSucceeded_=true;
        resultMessage_=user.name+" is ready to "+callCommandName(action.call)+"!";
        log("WES CALLED "+user.name+" - "+messageName(callCommandName(action.call)));
        return;
    }
    if (action.kind == ActionKind::Potion) {
        if (potionCount_ == 0) { resultMessage_ = "No Potions remain!"; log("NO POTIONS REMAIN"); return; }
        --potionCount_;
        const int restored = std::min(20, target.maxHp - target.hp);
        target.hp += restored;
        if (restored>0) {
            utilityEffect_="item-recovery";
            utilityEffectStart_=actionTick_;
            utilityRecipients_={targetIndex};
        }
        resultMessage_ = target.name + " regained health!";
        log("POTION HEALED " + target.name + " BY " + std::to_string(restored));
        return;
    }
    Move struggle{"Struggle", "normal", "physical", 50, 100, 1, 1, 0};
    Move& move = action.move == -2 ? struggle : user.moves[action.move];
    if (action.move != -2) {
        if (move.pp <= 0) { resultMessage_ = "There is no PP left for " + move.name + "!"; log(move.name + " HAS NO PP"); return; }
        --move.pp;
    }
    const auto* cue = findMovePresentation(move.id);
    const auto behavior = cue ? cue->behavior : MoveBehavior::Damage;
    auto fail = [&] {
        resultMessage_ = "But it failed!";
        log(user.name + " USED " + move.name + " - FAILED");
    };
    if (behavior == MoveBehavior::Heal) {
        const int restored = std::min(user.maxHp - user.hp, std::max(1, user.maxHp / 2));
        if (restored == 0) {
            resultMessage_=user.name+"'s HP is full!";
            log(user.name+" USED "+move.name+" - HP IS FULL");
            return;
        }
        pendingHeal_ = restored;
        lastMoveSucceeded_ = true;
        return;
    }
    if (behavior == MoveBehavior::AllyBoost) {
        if (targetIndex < 0 || target.hp <= 0 || acted_[targetIndex] || helpingHand_[targetIndex]) {
            fail(); return;
        }
        helpingHand_[targetIndex] = true;
        lastMoveSucceeded_ = true;
        resultMessage_ = user.name + " is ready to help " + target.name + "!";
        log(user.name + " USED " + move.name + " ON " + target.name);
        return;
    }
    if (behavior == MoveBehavior::SideBarrier) {
        if (reflectTurns_[action.actor / 2] != 0) { fail(); return; }
        reflectTurns_[action.actor / 2] = 5;
        lastMoveSucceeded_ = true;
        resultMessage_ = "Reflect raised the team's Defense!";
        log(user.name + " USED " + move.name);
        return;
    }
    if (lowersOpponentStat(behavior)) {
        const bool attack = behavior == MoveBehavior::LowerAttack;
        const std::string statName = attack ? "Attack" : "Defense";
        std::vector<int> changed;
        require(action.statOutcome.has_value(),"Stat outcome must be prepared at action start");
        defenseEvents_=action.statOutcome->defenseEvents;
        std::string failures;
        for (const auto& outcome : action.statOutcome->recipients) {
            const int slot=outcome.target;
            auto& recipient=party_[slot];
            if(outcome.failure!=SupportFailure::None) {
                const bool capped=outcome.failure==SupportFailure::StatAtMinimum;
                const bool dodged=std::any_of(defenseEvents_.begin(),defenseEvents_.end(),
                    [slot](const auto& event){return event["target"]==slot && event["kind"]=="dodge";});
                const std::string text=capped?recipient.name+"'s "+statName+" won't go any lower!":
                    dodged?recipient.name+" dodged!":user.name+"'s attack missed "+recipient.name+"!";
                if(!failures.empty()) failures+=" ";
                failures+=text;
                log(text);
                continue;
            }
            int& stage=attack?recipient.attackStage:recipient.defenseStage;
            --stage;
            changed.push_back(slot);
            log(recipient.name+"'s "+statName+" fell!");
        }
        changedStatRecipients_=changed;
        lastMoveSucceeded_=!changed.empty();
        if(changed.size()==2) resultMessage_="Both opponents' "+statName+" fell!";
        else if(changed.size()==1) resultMessage_=party_[changed.front()].name+"'s "+statName+" fell!";
        if(!failures.empty()) {
            if(!resultMessage_.empty()) resultMessage_+=" ";
            resultMessage_+=failures;
        }
        return;
    }
    const float boost = helpingHand_[action.actor] ? 1.5f : 1.0f;
    helpingHand_[action.actor] = false;
    if (targetIndex < 0) { fail(); return; }
    require(action.damageOutcome.has_value(),"Damage outcome must be prepared at action start");
    defenseEvents_=action.damageOutcome->defenseEvents;
    const float spread = behavior == MoveBehavior::Spread && action.targets.size() > 1 ? .5f : 1.0f;
    int totalDealt = 0;
    for (const auto& outcome : action.damageOutcome->recipients) {
        const int slot=outcome.target;
        auto& recipient=party_[slot];
        if(outcome.failure!=DamageFailure::None) {
            const bool immune=outcome.failure==DamageFailure::Immune;
            const bool dodged=std::any_of(defenseEvents_.begin(),defenseEvents_.end(),
                [slot](const auto& event){return event["target"]==slot && event["kind"]=="dodge";});
            if(!resultMessage_.empty()) resultMessage_+=" ";
            resultMessage_+=immune?"It doesn't affect "+recipient.name+"...":
                dodged?recipient.name+" dodged!":user.name+"'s attack missed!";
            if(immune && !lastMoveHit_) lastMoveEffectiveness_=0.0f;
            log(user.name+" USED "+move.name+" ON "+recipient.name+
                (immune?" - NO EFFECT":dodged?" - DODGED":" - MISSED"));
            continue;
        }
        if(!lastMoveHit_) lastMoveEffectiveness_=outcome.effectiveness;
        float shield = 1.0f;
        if (move.category == "physical" && reflectTurns_[slot / 2] > 0) {
            const int first = slot / 2 * 2;
            shield = party_[first].hp > 0 && party_[first + 1].hp > 0 ? 2.0f / 3.0f : .5f;
        }
        const int baseDamage = damage(user, recipient, move);
        const float reduction=defenseCommands_[slot]==CallCommand::Block ?
            callBlockReduction(defense(recipient,move),offense(user,move)) : 0;
        const int unblocked=baseDamage==0 ? 0 :
            std::max(1,static_cast<int>(std::floor(baseDamage*boost*spread*shield)));
        const int modified=baseDamage==0 ? 0 :
            std::max(1,static_cast<int>(std::floor(baseDamage*boost*spread*shield*(1.0f-reduction))));
        if(modified<unblocked)
            defenseEvents_.push_back({{"target",slot},{"kind","block"},{"reduction",reduction},
                {"prevented_damage",unblocked-modified},{"damage_before_block",unblocked},
                {"damage_after_block",modified},
                {"message",recipient.name+" blocked "+std::to_string(unblocked-modified)+" damage."}});
        const int dealt = std::min(recipient.hp, modified);
        totalDealt += dealt;
        lastMoveHit_ |= dealt > 0;
        recipient.hp -= dealt;
        std::string result = user.name + " USED " + move.name + " ON " + recipient.name;
        if (dealt == 0) result += " - NO EFFECT";
        else result += " - " + std::to_string(dealt) + " DAMAGE";
        if(modified<unblocked) result += " - BLOCKED "+std::to_string(unblocked-modified)+" DAMAGE";
        if (recipient.hp == 0) result += " - " + recipient.name + " FAINTED";
        log(std::move(result));
    }
    if (resultMessage_.empty() && !lastMoveHit_ && lastMoveEffectiveness_ == 0.0f)
        resultMessage_ = "It doesn't affect " + target.name + "...";
    lastMoveSucceeded_ = lastMoveHit_;
    if (action.move == -2 && totalDealt>0) user.hp = std::max(0, user.hp - std::max(1, totalDealt / 4));
}

const MovePresentation* BattleSession::presentation(const Action& action) const {
    if (action.kind != ActionKind::Move) return nullptr;
    if (action.presentation) return &*action.presentation;
    if (party_[action.actor].hp<=0) return nullptr;
    if (action.move==-2) return findMovePresentation("struggle");
    if (action.move<0) return nullptr;
    return findMovePresentation(party_[action.actor].moves[action.move].id);
}

int BattleSession::effectiveTarget(const Action& action) const {
    if (action.target >= 0 && party_[action.target].hp > 0) return action.target;
    return firstLiving(action.kind == ActionKind::Move ?
        (action.actor < 2 ? 1 : 0) : 0);
}

void BattleSession::resolveTargets(Action& action) {
    action.targets.clear();
    action.presentation.reset();
    action.damageOutcome.reset();
    action.statOutcome.reset();
    const auto* cue=presentation(action);
    const auto behavior=cue?cue->behavior:MoveBehavior::Damage;
    if (behavior==MoveBehavior::SideBarrier || behavior==MoveBehavior::Spread || lowersOpponentStat(behavior)) {
        const int first=behavior==MoveBehavior::SideBarrier?action.actor/2*2:(action.actor<2?2:0);
        for (int slot=first;slot<first+2;++slot)
            if (party_[slot].hp>0) action.targets.push_back(slot);
        action.target=behavior==MoveBehavior::SideBarrier?action.actor:
            action.targets.empty()?-1:action.targets.front();
    } else {
        if (behavior==MoveBehavior::Heal) action.target=action.actor;
        else if (behavior==MoveBehavior::AllyBoost) {
            const int ally=action.actor^1;
            action.target=party_[ally].hp>0?ally:-1;
        } else action.target=effectiveTarget(action);
        if (action.target>=0) action.targets.push_back(action.target);
    }
    if (!cue) return;
    const auto program=sequencePrograms_.find(std::string(cue->id));
    if (program==sequencePrograms_.end()) action.presentation=*cue; // Legacy synthetic fixtures.
    const auto& actor=party_[action.actor].sequenceMarkers;
    require(program==sequencePrograms_.end() || actor.has_value(),"Prepared move sequence requires actor markers");
    const auto recipients=action.targets.empty()?std::vector<int>{action.actor}:action.targets;
    for (const int slot : recipients) {
        if(program==sequencePrograms_.end()) break;
        const auto& target=party_[slot].sequenceMarkers;
        require(target.has_value(),"Prepared move sequence requires recipient markers");
        const auto resolved=resolveMoveSequence(*cue,program->second,*actor,*target);
        if (!action.presentation) action.presentation=resolved;
        else {
            require(action.presentation->damageTick==resolved.damageTick &&
                    action.presentation->recoilTick==resolved.recoilTick,"Group contact clocks disagree");
            action.presentation->completionTick=std::max(action.presentation->completionTick,resolved.completionTick);
            action.presentation->animationEndTick=std::max(action.presentation->animationEndTick,resolved.animationEndTick);
        }
    }
    const auto& user=party_[action.actor];
    if(user.hp<=0) return;
    SupportFailure failure=SupportFailure::None;
    if(behavior==MoveBehavior::Heal && user.hp==user.maxHp) failure=SupportFailure::FullHp;
    else if(behavior==MoveBehavior::AllyBoost && (action.target<0 ||
        acted_[action.target] || helpingHand_[action.target])) failure=SupportFailure::NoAlly;
    else if(behavior==MoveBehavior::SideBarrier && reflectTurns_[action.actor/2]>0)
        failure=SupportFailure::BarrierActive;
    if(failure!=SupportFailure::None)
        action.presentation=resolveSupportFailure(*action.presentation,failure,callSequenceTicks_);
}

void BattleSession::deferActionCompletion(int minimumActionTick) {
    if (screen_ != BattleScreen::Resolving || minimumActionTick < actionTick_ ||
        minimumActionTick > 36000)
        throw std::runtime_error("Invalid battle presentation completion tick");
    minimumActionCompletionTick_ = std::max(minimumActionCompletionTick_, minimumActionTick);
}

void BattleSession::step() {
    if (screen_ != BattleScreen::Resolving) return;
    const auto& action = order_[actionIndex_];
    const auto* cue = presentation(action);
    const int executionTick = cue ? cue->damageTick :
        action.kind==ActionKind::Call?callerAnnouncementTicks+callSequenceTicks_:
        action.kind==ActionKind::Potion?callerAnnouncementTicks:24;
    int completionTick = cue ? cue->completionTick :
        action.kind==ActionKind::Call?executionTick+callSequenceTicks_:executionTick;
    ++actionTick_;
    if (actionTick_ == executionTick ||
        (cue && cue->behavior == MoveBehavior::Heal && actionTick_ == cue->healTick)) {
        const std::array<int, 4> previousHp{party_[0].hp, party_[1].hp, party_[2].hp, party_[3].hp};
        if (actionTick_ == executionTick) execute(action);
        if (cue && cue->behavior == MoveBehavior::Heal && actionTick_ == cue->healTick && pendingHeal_ > 0) {
            auto& user = party_[action.actor];
            const int restored = std::min(pendingHeal_, user.maxHp - user.hp);
            user.hp += restored;
            pendingHeal_ = 0;
            resultMessage_ = user.name + " regained health!";
            log(user.name + " USED " + user.moves[action.move].name + " - HEALED " + std::to_string(restored));
        }
        if (resultMessage_.empty() && actionTick_ == executionTick && lastMoveHit_ && lastMoveEffectiveness_ != 1.0f) {
            narration_.open(NarrationKind::Effectiveness, lastMoveEffectiveness_ > 1.0f ?
                "It's super effective!" : "It's not very effective...", actionTick_, resultMessageTicks);
        }
        for (std::size_t i = 0; i < party_.size(); ++i) {
            if (previousHp[i]>0 && party_[i].hp==0) {
                faintedRecipients_.push_back(static_cast<int>(i));
                const bool target=std::find(action.targets.begin(),action.targets.end(),
                    static_cast<int>(i))!=action.targets.end();
                const int contact=target && cue ? std::max(executionTick,cue->recoilTick) : executionTick;
                faintMessageStart_=std::max(faintMessageStart_,std::max(contact,narration_.completionTick()));
                if(party_[i].faintPresentation)
                    minimumActionCompletionTick_=std::max(minimumActionCompletionTick_,
                        contact+party_[i].faintPresentation->complete);
            }
            if (party_[i].hp != previousHp[i]) {
                changedHpRecipients_[i]=true;
                const int hpFinished = actionTick_ +
                    hpChangeTicks(previousHp[i], party_[i].hp, party_[i].maxHp) + 1;
                if (hpFinished > completionTick)
                    minimumActionCompletionTick_ = std::max(minimumActionCompletionTick_, hpFinished);
            }
        }
        if (faintMessageStart_ >= 0 && !faintedRecipients_.empty()) {
            std::string text;
            for (const int slot : faintedRecipients_) {
                if (!text.empty()) text += " and ";
                text += party_[slot].name;
            }
            narration_.open(NarrationKind::Faint, text + " fainted!", faintMessageStart_, faintMessageTicks);
        }
    }
    if (!resultMessage_.empty()) {
        const bool support=cue && cue->behavior!=MoveBehavior::Damage && cue->behavior!=MoveBehavior::Spread;
        int resultStart=support && (lastMoveSucceeded_ || cue->failure!=SupportFailure::None)?
            std::max(executionTick,cue->resultTick):executionTick;
        // Stat-result scripts wait for the attack to finish, including live resources.
        if (cue && lowersOpponentStat(cue->behavior) && lastMoveSucceeded_)
            resultStart=std::max(resultStart,minimumActionCompletionTick_);
        if(actionTick_>=resultStart) {
            if(cue && lowersOpponentStat(cue->behavior) && lastMoveSucceeded_) {
                utilityEffect_=cue->behavior==MoveBehavior::LowerAttack?"stat-down-red":"stat-down-green";
                utilityEffectStart_=actionTick_;
                utilityRecipients_=changedStatRecipients_;
            }
            narration_.open(NarrationKind::Result, std::move(resultMessage_), actionTick_,
                action.kind==ActionKind::Call?callSequenceTicks_:resultMessageTicks);
            resultMessage_.clear();
        }
    }
    completionTick = std::max(completionTick,narration_.completionTick());
    if (actionTick_ < std::max(completionTick, minimumActionCompletionTick_)) return;
    actionTick_ = 0;
    minimumActionCompletionTick_ = 0;
    pendingHeal_ = 0;
    ++actionIndex_;
    utilityEffect_.clear();
    utilityEffectStart_=-1;
    utilityRecipients_.clear();
    changedStatRecipients_.clear();
    changedHpRecipients_={};
    if (sideDefeated(1) || sideDefeated(0)) {
        outcome_ = sideDefeated(1) ? "victory" : "defeat";
        defenseCommands_={};
        screen_ = BattleScreen::Result;
        message_ = outcome_ == "victory" ? "WES WON THE BATTLE" : "WES LOST THE BATTLE";
        cursor_ = 0;
    } else if (actionIndex_ >= static_cast<int>(order_.size())) finishResolution();
    else { resolveTargets(order_[actionIndex_]); announce(order_[actionIndex_]); }
}

void BattleSession::finishResolution() {
    defenseCommands_={};
    defenseEvents_=nlohmann::json::array();
    helpingHand_ = {};
    acted_ = {};
    for (int& turns : reflectTurns_) if (turns > 0) --turns;
    ++turn_;
    actor_ = nextPlayer(-1);
    if (actor_ < 0) {
        outcome_ = "defeat";
        screen_ = BattleScreen::Result;
        message_ = "WES LOST THE BATTLE";
    } else {
        planned_ = {};
        screen_ = BattleScreen::Command;
        message_ = "CHOOSE " + party_[actor_].name + "'S ACTION";
    }
    cursor_ = 0;
}

void BattleSession::log(std::string message) {
    message_ = std::move(message);
    history_.push_back(message_);
}

int BattleSession::firstLiving(int side) const {
    for (int index = side * 2; index < side * 2 + 2; ++index)
        if (party_[index].hp > 0) return index;
    return -1;
}
int BattleSession::nextPlayer(int after) const {
    for (int index = after + 1; index < 2; ++index)
        if (party_[index].hp > 0) return index;
    return -1;
}
bool BattleSession::sideDefeated(int side) const { return firstLiving(side) < 0; }

void BattleSession::abort() {
    defenseCommands_={};
    defenseEvents_=nlohmann::json::array();
    narration_.clear();
    pendingHeal_ = 0;
    outcome_ = "aborted";
    complete_ = true;
    screen_ = BattleScreen::Result;
    message_ = "BATTLE ENDED";
}

nlohmann::json BattleSession::options() const {
    auto option = [](std::string label, bool enabled = true) {
        return nlohmann::json{{"label", std::move(label)}, {"enabled", enabled}};
    };
    nlohmann::json list = nlohmann::json::array();
    if (screen_ == BattleScreen::Command) {
        list.push_back(option("FIGHT"));
        list.push_back(option("POKEMON"));
        list.push_back(option("ITEM"));
        list.push_back(option("CALL"));
    } else if (screen_ == BattleScreen::Call) {
        list.push_back(option("DODGE"));
        list.push_back(option("BLOCK"));
        list.push_back(option("FOCUS"));
        list.push_back(option("BACK"));
    } else if (screen_ == BattleScreen::Move) {
        bool available = false;
        for (const auto& move : party_[actor_].moves) {
            available |= move.pp > 0;
            list.push_back(option(move.name + "  " + std::to_string(move.pp) +
                "/" + std::to_string(move.maxPp), move.pp > 0));
        }
        if (!available) list.push_back(option("STRUGGLE"));
        list.push_back(option("BACK"));
    } else if (screen_ == BattleScreen::Target) {
        const int first = targetKind_ == ActionKind::Potion ? 0 : 2;
        for (int index = first; index < first + 2; ++index) {
            const auto& p = party_[index];
            if (p.hp > 0) list.push_back(option(p.name + " " + std::to_string(p.hp) +
                "/" + std::to_string(p.maxHp), targetKind_ != ActionKind::Potion ||
                (availablePotions() > 0 && p.hp < p.maxHp)));
        }
    } else if (screen_ == BattleScreen::Item) {
        list.push_back(option("POTION X" + std::to_string(availablePotions()), availablePotions() > 0));
        list.push_back(option("BACK"));
    } else if (screen_ == BattleScreen::Pokemon) {
        for (int index = 0; index < 2; ++index) {
            const auto& p = party_[index];
            list.push_back(option(p.name + " " + std::to_string(p.hp) +
                "/" + std::to_string(p.maxHp)));
        }
        list.push_back(option("NO RESERVES", false));
        list.push_back(option("BACK"));
    } else if (screen_ == BattleScreen::Inspect) {
        list.push_back(option("BACK"));
    } else if (screen_ == BattleScreen::Result) {
        list.push_back(option("CONTINUE"));
    }
    return list;
}

nlohmann::json BattleSession::state() const {
    nlohmann::json members = nlohmann::json::array();
    for (const auto& p : party_) {
        nlohmann::json moves = nlohmann::json::array();
        for (const auto& move : p.moves)
            moves.push_back({{"id", move.id}, {"name", move.name}, {"pp", move.pp}, {"max_pp", move.maxPp},
                {"type", move.type}, {"category", move.category}, {"accuracy", move.accuracy}, {"power", move.power}, {"priority", move.priority}});
        members.push_back({{"name", p.name}, {"portrait", p.portrait},
            {"side", p.side}, {"type", p.type}, {"gender", p.gender}, {"level", p.level},
            {"hp", p.hp}, {"max_hp", p.maxHp}, {"exp_percent", p.expPercent},
            {"accuracy_stage", p.accuracyStage}, {"held_item", p.heldItem},
            {"attack_stage", p.attackStage}, {"defense_stage", p.defenseStage},
            {"attack", p.attack}, {"defense", p.defense}, {"special_attack", p.specialAttack},
            {"special_defense", p.specialDefense}, {"speed", p.speed},
            {"moves", std::move(moves)}});
        if(p.faintPresentation) members.back()["faint_presentation"]=faintPresentationJson(*p.faintPresentation);
    }
    for(std::size_t i=0;i<party_.size();++i)
        members[i]["defense_command"]=callCommandName(defenseCommands_[i]);
    const std::string title = screen_ == BattleScreen::Call ? party_[actor_].name+" - CALL" :
        screen_ == BattleScreen::Command ? party_[actor_].name + " - COMMAND" :
        screen_ == BattleScreen::Move ? party_[actor_].name + " - MOVE" :
        screen_ == BattleScreen::Target ? "CHOOSE TARGET" :
        screen_ == BattleScreen::Item ? "ITEMS" :
        screen_ == BattleScreen::Pokemon ? "PARTY - NO RESERVES" :
        screen_ == BattleScreen::Inspect ? party_[inspected_].name + " - " +
            std::to_string(party_[inspected_].hp) + "/" +
            std::to_string(party_[inspected_].maxHp) + " HP" :
        screen_ == BattleScreen::Result ? (outcome_ == "victory" ? "VICTORY" : "BATTLE OVER") :
        "TURN RESOLVING";
    nlohmann::json currentAction;
    const auto* window = screen_ == BattleScreen::Resolving ? narration_.active(actionTick_) : nullptr;
    const auto lines = screen_ == BattleScreen::Resolving ?
        (window ? window->lines : std::vector<std::string>{}) : narrationLines(message_);
    if (screen_ == BattleScreen::Resolving && actionIndex_ < static_cast<int>(order_.size())) {
        const auto& action = order_[actionIndex_];
        const auto* cue = presentation(action);
        currentAction = {{"actor", action.actor}, {"target", action.target}, {"targets", action.targets},
            {"kind", action.kind == ActionKind::Move ? "move" :
                action.kind == ActionKind::Potion ? "potion" : "call"},
            {"move", action.kind == ActionKind::Move
                ? (action.move == -2 ? "Struggle" : party_[action.actor].moves[action.move].name)
                : ""}, {"vfx_cue", cue ? std::string(cue->id) : ""}};
        if(action.damageOutcome) {
            auto outcomes=nlohmann::json::array();
            for(const auto& outcome:action.damageOutcome->recipients)
                outcomes.push_back({{"target",outcome.target},{"result",
                    outcome.failure==DamageFailure::None?"hit":
                    outcome.failure==DamageFailure::Immune?"immune":"miss"},
                    {"effectiveness",outcome.effectiveness}});
            currentAction["damage_outcomes"]=std::move(outcomes);
        }
        if(action.statOutcome) {
            auto outcomes=nlohmann::json::array();
            for(const auto& outcome:action.statOutcome->recipients)
                outcomes.push_back({{"target",outcome.target},{"result",
                    outcome.failure==SupportFailure::Miss?"miss":
                    outcome.failure==SupportFailure::StatAtMinimum?"capped":"changed"}});
            currentAction["stat_outcomes"]=std::move(outcomes);
        }
        if(action.kind==ActionKind::Call) currentAction["call_command"]=callCommandName(action.call);
        if (cue && cue->sequenceStartTick > 0) currentAction["sequence"] = moveSequenceJson(*cue);
        const bool support=cue && cue->behavior!=MoveBehavior::Damage && cue->behavior!=MoveBehavior::Spread;
        {
            std::array<bool,4> requested{};
            if (action.kind==ActionKind::Call) {
                if(actionTick_>=callerAnnouncementTicks) requested[action.actor]=true;
            } else if(action.kind==ActionKind::Potion) {
                if(action.target>=0) requested[action.target]=true;
            } else if(!support) {
                // fightOutPokemonWazaEffect opens the active phase's status panel.
                // The attack waits and closes before the recipient sequence starts.
                const int recipient=cue?(cue->recipientStartTick>0?
                    cue->recipientStartTick:cue->damageTick):24;
                if(actionTick_<recipient) requested[action.actor]=true;
                else for(int slot:action.targets) requested[slot]=true;
                // Any additional HP change (including self-damage) opens its gauge.
                for(int slot=0;slot<4;++slot)
                    requested[slot]=requested[slot] || changedHpRecipients_[slot];
            } else {
                const int origin=cue->sequenceStartTick>0?cue->sequenceStartTick:cue->damageTick;
                if(actionTick_<origin) requested[action.actor]=true;
                else if(cue->failure!=SupportFailure::None) {
                    if(actionTick_>=cue->resultTick) {
                        if(cue->failure==SupportFailure::FullHp) requested[action.actor]=true;
                        else for(int target:action.targets) requested[target]=true;
                    }
                }
                else if(cue->behavior==MoveBehavior::Heal) requested[action.actor]=true;
                else if(actionTick_>=(lowersOpponentStat(cue->behavior)?cue->resultTick:cue->damageTick))
                    for(int target:action.targets) requested[target]=true;
            }
            for(int i=0;i<4;++i) members[i]["status_requested"]=requested[i];
        }
        if(action.kind!=ActionKind::Move) {
            const int effect=action.kind==ActionKind::Call?callerAnnouncementTicks+callSequenceTicks_:callerAnnouncementTicks;
            currentAction["caller"]={{"announcement_end",callerAnnouncementTicks},
                {"effect",effect},{"response_end",action.kind==ActionKind::Call?effect+callSequenceTicks_:effect+resultMessageTicks}};
        }
    }
    return {{"schema", "pokemon-cyberpunk-battle-state-v1"}, {"screen", battleScreenName(screen_)},
        {"outcome", outcome_}, {"complete", complete_}, {"turn", turn_},
        {"actor", actor_}, {"cursor", cursor_}, {"title", title},
        {"message", message_}, {"message_visible", !lines.empty()}, {"message_lines", lines},
        {"defense_events",defenseEvents_},
        {"call_help_lines",screen_!=BattleScreen::Call?std::vector<std::string>{}:cursor_==0?
            std::vector<std::string>{"Evade using relative Speed.","Acts in normal turn order.","Certain-hit moves still hit."}:cursor_==1?
            std::vector<std::string>{"Brace early this turn.","Uses Defense or Sp. Def.","Reduces damage, up to 90%."}:cursor_==2?
            std::vector<std::string>{"Refocus this Pokemon.","Raises accuracy one stage.","Uses this turn; no PP."}:
            std::vector<std::string>{"Return to battle commands.","Your turn is not spent."}},
        {"message_kind", window ? narrationKindName(window->kind) : "none"},
        {"message_start", window ? window->begin : -1}, {"message_end", window ? window->end : -1}, {"options", options()}, {"party", std::move(members)},
        {"history", history_}, {"potion_count", potionCount_}, {"available_potions", availablePotions()},
        {"action_index", actionIndex_}, {"action_delay", actionTick_},
        {"minimum_action_completion_tick", minimumActionCompletionTick_},
        {"pending_heal", pendingHeal_},
        {"current_action", std::move(currentAction)}, {"last_move_hit", lastMoveHit_},
        {"last_move_succeeded", lastMoveSucceeded_},
        {"utility_effect", utilityEffect_.empty()?nlohmann::json(nullptr):
            nlohmann::json{{"id",utilityEffect_},{"start_tick",utilityEffectStart_},{"targets",utilityRecipients_}}},
        {"result_message", window && (window->kind == NarrationKind::Result || window->kind == NarrationKind::Faint) ?
            window->text : ""},
        {"faint_message_start",faintMessageStart_},{"fainted_recipients",faintedRecipients_},
        {"helping_hand", helpingHand_}, {"reflect_turns", reflectTurns_},
        {"last_move_effectiveness", lastMoveEffectiveness_},
        {"effectiveness_message", window && window->kind == NarrationKind::Effectiveness ? window->text : ""}};
}

} // namespace cyberpunk::battle
