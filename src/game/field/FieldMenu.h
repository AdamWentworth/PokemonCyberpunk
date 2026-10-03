#pragma once

#include "engine/ui/UiFocusNavigation.h"
#include <nlohmann/json.hpp>
#include <array>
#include <string>
#include <vector>

namespace cyberpunk::field {

// Session-owned party/inventory and field-menu semantics. No renderer or SDL.
class FieldMenu {
public:
    FieldMenu(const nlohmann::json& battleConfig, const nlohmann::json& profile);
    void reset();
    void open();
    void openBattle(const std::string& screen);
    int takeBattlePotion();
    void close();
    bool visible() const { return !screen_.empty() || transitionFrom_.is_object(); }
    void update(const engine::ui::UiControls&, float seconds, bool active);
    void activate(const std::string& id);
    void back();
    std::vector<std::string> takeSounds();
    std::vector<engine::ui::UiFocusItem> controls() const;
    nlohmann::json state() const;
    nlohmann::json battleState() const;
    void acceptBattle(const nlohmann::json& rules);
    void advancePlayTime() { ++playTicks_; }
private:
    void enter(std::string screen, int cursor = 0);
    void navigateBack();
    void sound(const char* cue);
    void startTransition();
    void message(std::string text, std::string parent);
    void usePotion(int index);
    void givePotion(int index);
    std::vector<std::string> labels() const;
    nlohmann::json initial_, profile_, party_;
    engine::ui::UiFocusNavigator focus_;
    std::string screen_, message_, messageParent_;
    int cursor_ = 0, rootCursor_ = 0, pdaCursor_ = 0, pokemon_ = 0;
    int pocket_ = 0, potionCount_ = 0, tossCount_ = 1, givingTo_ = -1;
    int summaryPage_ = 0, moveSwap_ = -1;
    bool inspectingMove_ = false, battle_ = false;
    int battlePotion_ = -1;
    float modelStartedAt_ = 0;
    bool reverseMail_ = false, pocketNeutral_ = true;
    std::uint64_t playTicks_ = 0;
    nlohmann::json transitionFrom_;
    float transitionAge_ = 1, transitionDuration_ = .15f, menuSeconds_ = 0;
    float selectionAge_ = 1, pdaStartedAt_ = 0;
    int previousCursor_ = 0;
    std::string transitionKind_;
    int pocketDirection_ = 0;
    std::vector<std::string> sounds_;
};

} // namespace cyberpunk::field
