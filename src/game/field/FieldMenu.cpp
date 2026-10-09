#include "game/field/FieldMenu.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace cyberpunk::field {
namespace {
void require(bool valid, const char* error) { if (!valid) throw std::runtime_error(error); }
}
FieldMenu::FieldMenu(const nlohmann::json& battle, const nlohmann::json& profile)
    : initial_(battle), profile_(profile) {
    require(battle.at("pokemon").size() == 4 && profile.at("schema") == "cyberpunk-field-profile-v1",
            "Invalid field session configuration");
    const auto name = profile.at("name").get<std::string>();
    const auto id = profile.at("trainer_id").get<std::string>();
    require(!name.empty() && name.size() <= 10 && id.size() == 5 &&
            id.find_first_not_of("0123456789") == std::string::npos &&
            profile.at("money").get<int>() >= 0 && profile.at("money").get<int>() <= 999999 &&
            profile.at("coupons").get<int>() >= 0 && profile.at("coupons").get<int>() <= 999999,
            "Invalid field profile");
    reset();
}
void FieldMenu::reset() {
    party_ = nlohmann::json::array();
    for (int i = 0; i < 2; ++i) {
        auto p = initial_.at("pokemon").at(i);
        require(p.at("side") == "player", "Invalid field party owner");
        p["hp"] = p.value("hp", p.at("max_hp").get<int>());
        p["held_item"] = p.value("held_item", std::string{});
        p["summary"] = profile_.at("pokemon").at(p.at("name").get<std::string>());
        require(p.at("max_hp").get<int>() > 0 && p.at("max_hp").get<int>() <= 999 &&
                p.at("hp").get<int>() >= 0 && p.at("hp").get<int>() <= p.at("max_hp").get<int>(),
                "Invalid field HP");
        for (auto& move : p.at("moves")) {
            move["max_pp"] = move.at("pp");
            move["pp"] = move.value("current_pp", move.at("pp").get<int>());
            require(move.at("max_pp").get<int>() > 0 && move.at("max_pp").get<int>() <= 999 &&
                    move.at("pp").get<int>() >= 0 && move.at("pp").get<int>() <= move.at("max_pp").get<int>(),
                    "Invalid field PP");
        }
        party_.push_back(std::move(p));
    }
    potionCount_ = initial_.at("potion_count").get<int>();
    require(potionCount_ >= 0 && potionCount_ <= 99, "Invalid field inventory");
    rootCursor_ = pdaCursor_ = pocket_ = pokemon_ = 0; givingTo_ = -1;
    summaryPage_ = 0; moveSwap_ = -1; inspectingMove_ = false; modelStartedAt_ = 0;
    playTicks_ = 0; reverseMail_ = false; battle_ = false; battlePotion_ = -1;
    screen_.clear(); cursor_ = previousCursor_ = 0; focus_.reset();
    transitionFrom_ = nullptr; transitionAge_ = selectionAge_ = 1; menuSeconds_ = 0;
    pdaStartedAt_ = 0;
    transitionKind_.clear(); pocketDirection_ = 0;
    sounds_.clear();
}
void FieldMenu::enter(std::string screen, int cursor) {
    if (screen != screen_) {
        startTransition();
        transitionDuration_ = screen_ == "root" || screen == "root" ? .25f : .15f;
        if (screen_ == "root" && screen == "pda") {
            transitionKind_ = "pda-open";
            transitionDuration_ = .25f + 29.0f/30 + .5f;
            pdaStartedAt_ = menuSeconds_ + .25f + 29.0f/30;
        }
    }
    screen_ = std::move(screen); cursor_ = cursor; focus_.reset(); pocketNeutral_ = false;
    previousCursor_ = cursor_; selectionAge_ = 1;
    const auto list = controls();
    if (!list.empty()) {
        cursor_ = std::clamp(cursor_, 0, static_cast<int>(list.size()) - 1);
        std::string error;
        if (!focus_.setFocus(list, list[cursor_].id, &error)) throw std::runtime_error(error);
    }
}
void FieldMenu::startTransition() {
    transitionFrom_ = state();
    transitionFrom_.erase("presentation");
    transitionAge_ = 0;
    transitionKind_.clear(); pocketDirection_ = 0;
}
void FieldMenu::sound(const char* cue) {
    // Bound unconsumed events for CPU-only clients; the host drains every tick.
    if (sounds_.size() < 32) sounds_.emplace_back(cue);
}
std::vector<std::string> FieldMenu::takeSounds() {
    auto result = std::move(sounds_); sounds_.clear(); return result;
}
void FieldMenu::open() {
    if (!visible()) { enter("root", rootCursor_); sound("open"); }
}
void FieldMenu::openBattle(const std::string& screen) {
    require(!visible() && (screen == "items" || screen == "party"), "Invalid battle menu entry");
    battle_ = true; battlePotion_ = -1;
    enter(screen); transitionKind_ = "battle-open"; transitionDuration_ = .25f; sound("open");
}
int FieldMenu::takeBattlePotion() {
    const int target = battlePotion_; battlePotion_ = -1; return target;
}
void FieldMenu::close() {
    if (screen_.empty()) return;
    startTransition(); transitionDuration_ = .25f;
    screen_.clear(); cursor_ = 0; focus_.reset();
}
void FieldMenu::message(std::string text, std::string parent) {
    message_ = std::move(text); messageParent_ = std::move(parent); enter("message");
}
std::vector<std::string> FieldMenu::labels() const {
    if (screen_ == "root") return {"POK\xc3\xa9MON", "P*DA", "ITEMS", "EXIT"};
    if (screen_ == "pda") return {"Snag List", profile_.at("name").get<std::string>() + "'s e-mail", "Cancel"};
    if (screen_ == "party" || screen_ == "switch" || screen_ == "use-target" || screen_ == "give-target")
        return {party_[0].at("name"), party_[1].at("name"), "Exit"};
    if (screen_ == "party-action") return battle_ ? std::vector<std::string>{"SUMMARY", "SWITCH", "CANCEL"}
        : std::vector<std::string>{"SUMMARY", "SWITCH", "ITEMS", "CANCEL"};
    if (screen_ == "held-item") return {"GIVE", "TAKE", "CANCEL"};
    if (screen_ == "items") return pocket_ == 0 && potionCount_ > 0
        ? std::vector<std::string>{"POTION", "CANCEL"} : std::vector<std::string>{"CANCEL"};
    if (screen_ == "item-action") return battle_ ? std::vector<std::string>{"USE", "CANCEL"}
        : std::vector<std::string>{"USE", "GIVE", "TOSS", "CANCEL"};
    if (screen_ == "toss") return {"YES", "NO"};
    if (screen_ == "mail") return {"Sort", "Cancel"};
    if (screen_ == "mail-sort") return {"Newest Order", "Oldest Order", "Cancel"};
    if (screen_ == "summary") {
        if (!inspectingMove_) return {summaryPage_ == 1 ? "Info" : "Summary"};
        std::vector<std::string> result;
        for (const auto& move : party_[pokemon_]["moves"]) result.push_back(move.at("name"));
        return result;
    }
    if (screen_ == "snag" || screen_ == "message") return {"Back"};
    return {};
}
std::vector<engine::ui::UiFocusItem> FieldMenu::controls() const {
    const auto values = labels();
    std::vector<engine::ui::UiFocusItem> result;
    for (std::size_t i = 0; i < values.size(); ++i) {
        ::ui::Rect rect{0, static_cast<int>(i * 32), 240, 30};
        if (screen_ == "mail") rect = {static_cast<int>(i * 260), 0, 240, 30};
        result.push_back({std::to_string(i), rect, true});
    }
    return result;
}
void FieldMenu::update(const engine::ui::UiControls& input, float seconds, bool active) {
    require(std::isfinite(seconds) && seconds >= 0 && seconds <= .25f, "Invalid menu delta");
    if (active) {
        menuSeconds_ += seconds;
        selectionAge_ += seconds;
        if (transitionKind_ == "pda-open" && transitionFrom_.is_object() &&
            transitionAge_ < .25f && transitionAge_ + seconds >= .25f)
            sound("pda-open");
        transitionAge_ += seconds;
        if (transitionAge_ + .00001f >= transitionDuration_) transitionFrom_ = nullptr;
    }
    if (screen_.empty()) return;
    engine::ui::UiRouteResult result;
    const bool openingPda = transitionFrom_.is_object() && transitionKind_ == "pda-open";
    const bool changingPocket = transitionFrom_.is_object() && transitionKind_ == "pocket";
    if (openingPda || changingPocket) {
        // Consume input during source animations, requiring a fresh press once ready.
        std::string error;
        if (!focus_.route(controls(), input, seconds, false, result, &error))
            throw std::runtime_error(error);
        pocketNeutral_ = false;
        return;
    }
    auto controlsInput = input;
    if (!active) pocketNeutral_ = false;
    if (active && std::abs(input.direction.x) < .3f && std::abs(input.direction.y) < .3f)
        pocketNeutral_ = true;
    if (screen_ == "summary") {
        if (active && pocketNeutral_ && !input.cancelPressed &&
            (std::abs(input.direction.x) > .6f || std::abs(input.direction.y) > .6f)) {
            const int oldPage = summaryPage_, oldPokemon = pokemon_, oldMove = cursor_;
            if (inspectingMove_) {
                if (std::abs(input.direction.y) > .6f)
                    cursor_ = std::clamp(cursor_ + (input.direction.y > 0 ? 1 : -1), 0,
                        static_cast<int>(party_[pokemon_]["moves"].size()) - 1);
                std::string error;
                require(focus_.setFocus(controls(), std::to_string(cursor_), &error), "Invalid move focus");
            } else if (std::abs(input.direction.x) > .6f) {
                summaryPage_ = std::clamp(summaryPage_ + (input.direction.x > 0 ? 1 : -1), 0, 2);
            } else {
                pokemon_ = std::clamp(pokemon_ + (input.direction.y > 0 ? 1 : -1), 0, static_cast<int>(party_.size()) - 1);
                if (oldPokemon != pokemon_) modelStartedAt_ = menuSeconds_;
            }
            if (oldPage != summaryPage_ || oldPokemon != pokemon_ || oldMove != cursor_) {
                selectionAge_ = 0; previousCursor_ = oldMove; sound("move");
            }
            pocketNeutral_ = false;
        }
        controlsInput.direction = {};
    }
    if (active && visible() && (screen_ == "items" || screen_ == "toss") &&
        std::abs(input.direction.x) > .6f) {
        if (pocketNeutral_) {
            const int direction = input.direction.x > 0 ? 1 : -1;
            sound("move");
            if (screen_ == "items") {
                startTransition(); transitionKind_ = "pocket";
                transitionDuration_ = 338.0f/(22*60); pocketDirection_ = direction;
                pocket_ = (pocket_ + direction + 5) % 5; enter("items");
            }
            else tossCount_ = std::clamp(tossCount_ + direction, 1, std::max(1, potionCount_));
            pocketNeutral_ = false;
        }
        controlsInput.direction.x = 0;
    }
    const int oldCursor = cursor_;
    std::string error;
    if (!focus_.route(controls(), controlsInput, seconds, active && visible(), result, &error))
        throw std::runtime_error(error);
    if (!result.focusedId.empty()) cursor_ = std::stoi(result.focusedId);
    if (oldCursor != cursor_) {
        previousCursor_ = oldCursor; selectionAge_ = 0; sound("move");
    }
    if (result.cancelRequested) back();
    else if (!result.activatedId.empty()) activate(result.activatedId);
}
void FieldMenu::usePotion(int index) {
    auto& p = party_.at(index);
    const int hp = p.at("hp"), maximum = p.at("max_hp");
    if (hp == 0 || hp == maximum || potionCount_ == 0) {
        message("It won't have any effect.", "use-target"); return;
    }
    if (battle_) { battlePotion_ = index; close(); return; }
    p["hp"] = std::min(maximum, hp + 20); --potionCount_;
    message(p.at("name").get<std::string>() + " recovered " +
        std::to_string(p.at("hp").get<int>() - hp) + " HP.", "items");
}
void FieldMenu::givePotion(int index) {
    if (potionCount_ <= 0) { message("There are no Potions.", "items"); return; }
    auto& p = party_.at(index);
    if (!p.at("held_item").get<std::string>().empty()) {
        message("Take the held item first.", "give-target"); return;
    }
    p["held_item"] = "Potion"; --potionCount_;
    message(p.at("name").get<std::string>() + " is holding Potion.", "items");
}
void FieldMenu::activate(const std::string& id) {
    const auto list = labels();
    int selected = -1;
    for (int i = 0; i < static_cast<int>(list.size()); ++i) if (id == std::to_string(i)) selected = i;
    if (selected < 0) return;
    if (screen_ == "summary") {
        if (summaryPage_ != 1 || (battle_ && inspectingMove_)) return;
        sound("confirm");
        if (!inspectingMove_) { inspectingMove_ = true; enter("summary"); }
        else if (moveSwap_ < 0) { cursor_ = selected; moveSwap_ = selected; }
        else {
            std::swap(party_[pokemon_]["moves"][moveSwap_], party_[pokemon_]["moves"][selected]);
            moveSwap_ = -1; cursor_ = selected;
        }
        std::string error;
        require(focus_.setFocus(controls(), std::to_string(cursor_), &error), "Invalid summary activation focus");
        return;
    }
    const bool cancel = list[selected] == "CANCEL" || list[selected] == "Cancel" ||
        list[selected] == "EXIT" || list[selected] == "Exit" || list[selected] == "Back" ||
        (screen_ == "toss" && selected == 1);
    sound(screen_ == "root" && selected == 3 ? "close" : cancel ? "cancel" : "confirm");
    cursor_ = selected;
    if (screen_ == "root") {
        rootCursor_ = selected;
        if (selected == 3) close();
        else enter(selected == 0 ? "party" : selected == 1 ? "pda" : "items",
                   selected == 1 ? pdaCursor_ : 0);
    } else if (screen_ == "pda") {
        pdaCursor_ = selected;
        if (selected == 2) navigateBack(); else enter(selected == 0 ? "snag" : "mail");
    } else if (screen_ == "party") {
        if (selected == 2) navigateBack(); else { pokemon_ = selected; enter("party-action"); }
    } else if (screen_ == "party-action") {
        if (cancel) navigateBack();
        else if (battle_ && selected == 1)
            message(party_[pokemon_].at("hp").get<int>() == 0 ? "This POK\xc3\xa9MON has fainted."
                : "Already in battle. No reserves.", "party-action");
        else {
            if (selected == 0) { summaryPage_ = 0; inspectingMove_ = false; moveSwap_ = -1; modelStartedAt_ = menuSeconds_; }
            enter(selected == 0 ? "summary" : selected == 1 ? "switch" : "held-item");
        }
    } else if (screen_ == "switch") {
        if (selected < 2 && selected != pokemon_) std::swap(party_[pokemon_], party_[selected]);
        enter("party", selected < 2 ? selected : pokemon_);
    } else if (screen_ == "held-item") {
        if (selected == 2) navigateBack();
        else if (selected == 0) { givingTo_ = pokemon_; pocket_ = 0; enter("items"); }
        else if (party_[pokemon_].at("held_item") == "") message("It isn't holding an item.", "party");
        else if (potionCount_ == 99) message("There is no room for that item.", "party");
        else { ++potionCount_; party_[pokemon_]["held_item"] = ""; message("Received Potion.", "party"); }
    } else if (screen_ == "items") {
        if (list[selected] == "CANCEL") navigateBack();
        else if (givingTo_ >= 0) { const int target = givingTo_; givingTo_ = -1; givePotion(target); }
        else enter("item-action");
    } else if (screen_ == "item-action") {
        if (cancel) navigateBack();
        else if (selected == 2) { tossCount_ = 1; enter("toss", 1); }
        else enter(selected == 0 ? "use-target" : "give-target");
    } else if (screen_ == "use-target" || screen_ == "give-target") {
        if (selected == 2) navigateBack(); else if (screen_ == "use-target") usePotion(selected); else givePotion(selected);
    } else if (screen_ == "toss") {
        if (selected == 0) { potionCount_ -= std::min(potionCount_, tossCount_); message("Threw away Potion.", "items"); }
        else enter("items");
    } else if (screen_ == "mail") { if (selected == 0) enter("mail-sort"); else navigateBack(); }
    else if (screen_ == "mail-sort") { if (selected < 2) reverseMail_ = selected == 1; enter("mail"); }
    else navigateBack();
}
void FieldMenu::back() {
    if (screen_.empty()) return;
    sound(screen_ == "root" ? "close" : "cancel"); navigateBack();
}
void FieldMenu::navigateBack() {
    if (screen_ == "root") close();
    else if (battle_ && (screen_ == "party" || screen_ == "items")) close();
    else if (screen_ == "items" && givingTo_ >= 0) { givingTo_ = -1; enter("held-item"); }
    else if (screen_ == "party" || screen_ == "pda" || screen_ == "items") enter("root", rootCursor_);
    else if (screen_ == "snag" || screen_ == "mail") enter("pda", pdaCursor_);
    else if (screen_ == "mail-sort") enter("mail");
    else if (screen_ == "summary") {
        if (moveSwap_ >= 0) moveSwap_ = -1;
        else if (inspectingMove_) { inspectingMove_ = false; enter("summary"); }
        else enter("party-action");
    }
    else if (screen_ == "held-item") enter("party-action");
    else if (screen_ == "party-action" || screen_ == "switch") enter("party", pokemon_);
    else if (screen_ == "message") enter(messageParent_);
    else if (screen_ == "use-target" || screen_ == "give-target") enter("item-action");
    else if (screen_ == "item-action" || screen_ == "toss") enter("items");
}
nlohmann::json FieldMenu::battleState() const { return {{"party", party_}, {"potion_count", potionCount_}}; }
void FieldMenu::acceptBattle(const nlohmann::json& rules) {
    auto next = party_;
    const int count = rules.at("potion_count");
    require(count >= 0 && count <= 99 && rules.at("party").size() == 4, "Invalid returning battle state");
    for (int i = 0; i < 2; ++i) {
        const auto& source = rules.at("party").at(i);
        require(source.at("name") == next[i].at("name") && source.at("max_hp") == next[i].at("max_hp"),
                "Battle returned a different party");
        const int hp = source.at("hp");
        require(hp >= 0 && hp <= next[i].at("max_hp").get<int>(), "Invalid returning HP");
        next[i]["hp"] = hp;
        require(source.at("moves").size() == next[i].at("moves").size(), "Battle moves changed");
        for (std::size_t j = 0; j < source.at("moves").size(); ++j) {
            const auto& move = source.at("moves").at(j);
            const int pp = move.at("pp");
            require(move.at("name") == next[i]["moves"][j].at("name") && pp >= 0 &&
                    pp <= next[i]["moves"][j].at("max_pp").get<int>(), "Invalid returning PP");
            next[i]["moves"][j]["pp"] = pp;
        }
    }
    party_ = std::move(next); potionCount_ = count;
}
nlohmann::json FieldMenu::state() const {
    return {{"screen", screen_}, {"battle", battle_}, {"cursor", cursor_}, {"options", labels()}, {"party", party_},
            {"profile", profile_}, {"pocket", pocket_}, {"potion_count", potionCount_},
            {"pokemon", pokemon_}, {"message", message_}, {"message_parent", messageParent_},
            {"summary_page", summaryPage_}, {"move_info", inspectingMove_}, {"move_swap", moveSwap_},
            {"toss_count", tossCount_}, {"play_seconds", playTicks_ / 60},
            {"mail_oldest_first", reverseMail_}, {"blocks_gameplay", visible()},
            {"presentation", {{"from", transitionFrom_},
                {"progress", std::clamp(transitionAge_ / transitionDuration_, 0.0f, 1.0f)},
                {"kind", transitionKind_}, {"age", transitionAge_},
                {"pocket_direction", pocketDirection_},
                {"seconds", menuSeconds_}, {"selection_age", selectionAge_},
                {"model_seconds", std::max(0.0f, menuSeconds_ - modelStartedAt_)},
                {"pda_seconds", std::max(0.0f, menuSeconds_ - pdaStartedAt_)},
                {"previous_cursor", previousCursor_}}}};
}
} // namespace cyberpunk::field
