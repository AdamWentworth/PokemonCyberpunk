#include "game/battle/presentation/BattleMenus.h"
#include "game/field/presentation/FieldMenuOverlay.h"
#include "engine/core/Environment.h"
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace cyberpunk::battle::presentation {
namespace {
void require(bool valid, const std::string& error) { if (!valid) throw std::runtime_error(error); }
}
BattleMenus::BattleMenus() {
    using namespace engine::input;
    std::string error;
    require(actions_.define({"ui.move", ActionKind::Axis2D, {
        KeyBinding{InputEvent::Key::Up,{0,-1}}, KeyBinding{InputEvent::Key::Down,{0,1}},
        KeyBinding{InputEvent::Key::Left,{-1,0}}, KeyBinding{InputEvent::Key::Right,{1,0}},
        ButtonBinding{GamepadButton::DpadUp,{0,-1}}, ButtonBinding{GamepadButton::DpadDown,{0,1}},
        ButtonBinding{GamepadButton::DpadLeft,{-1,0}}, ButtonBinding{GamepadButton::DpadRight,{1,0}},
        ButtonBinding{GamepadButton::LeftShoulder,{-1,0}}, ButtonBinding{GamepadButton::RightShoulder,{1,0}},
        StickBinding{GamepadStick::Left}}}, &error), error);
    require(actions_.define({"ui.accept", ActionKind::Button, {
        KeyBinding{InputEvent::Key::Enter}, KeyBinding{InputEvent::Key::Space},
        ButtonBinding{GamepadButton::South}}}, &error), error);
    require(actions_.define({"ui.cancel", ActionKind::Button, {
        KeyBinding{InputEvent::Key::Escape}, ButtonBinding{GamepadButton::East}}}, &error), error);
    require(actions_.define({"ui.click", ActionKind::Button, {
        MouseBinding{InputEvent::MouseButton::Left}}}, &error), error);
    rearm();
}
void BattleMenus::rearm() { actions_.setEnabled(false); previousDirection_ = 0; }
void BattleMenus::reset() { menu_.reset(); audio_.suspend(); rearm(); }
void BattleMenus::begin(const engine::editor::EditorSdlGameInputContext& c) {
    context_ = c;
    if (!input_) {
        input_ = std::make_unique<engine::input::SdlGameInput>(actions_, c.windowId, true);
        if (inheritedController_) for (const auto& device : input_->devices())
            if (device.instanceId == *inheritedController_) {
                std::string error; require(actions_.selectController(device.id, &error), error);
            }
    }
    input_->begin(c);
    if (!engine::editor::gameInputEnabled(c)) {
        if (menu_) { menu_->update({}, 0, false); menu_->takeSounds(); }
        previousDirection_ = 0; audio_.suspend();
    }
}
void BattleMenus::event(const engine::editor::EditorSdlGameInputContext& c, const SDL_Event& e) {
    context_ = c;
    if (input_) input_->event(c, e);
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.windowID == c.windowId) {
        pointerX_ = e.button.x - c.viewport.x; pointerY_ = e.button.y - c.viewport.y;
    }
}
void BattleMenus::end(const engine::editor::EditorSdlGameInputContext& c) {
    context_ = c; if (input_) input_->end(c);
}
engine::input::ActionState BattleMenus::action(const char* name) const {
    engine::input::ActionState result; std::string error;
    require(actions_.state(name, result, &error), error); return result;
}
void BattleMenus::open(const nlohmann::json& rules) {
    const auto screen = rules.at("screen").get<std::string>();
    if (visible() || (screen != "item" && screen != "pokemon")) return;
    const auto profilePath = engine::env::get("PHLOSION_FIELD_PROFILE_JSON");
    require(profilePath.has_value(), "Battle menus require PHLOSION_FIELD_PROFILE_JSON");
    std::ifstream profile(*profilePath);
    require(bool(profile), "Cannot read battle menu profile");
    auto party = rules.at("party");
    for (auto& p : party) for (auto& move : p.at("moves")) {
        move["current_pp"] = move.at("pp"); move["pp"] = move.at("max_pp");
    }
    menu_ = std::make_unique<field::FieldMenu>(nlohmann::json{
        {"pokemon", party}, {"potion_count", rules.at("available_potions")}}, nlohmann::json::parse(profile));
    menu_->openBattle(screen == "item" ? "items" : "party");
    rearm();
}
BattleMenus::Intent BattleMenus::tick() {
    actions_.advanceFrame();
    if (input_) { input_->takeLookDelta(); input_->takeZoomDelta(); }
    const bool active = engine::editor::gameInputEnabled(context_);
    const auto move = action("ui.move"), accept = action("ui.accept"), cancel = action("ui.cancel"), click = action("ui.click");
    if (visible()) {
        menu_->update({move.value, accept.down, accept.pressed, cancel.down, cancel.pressed}, 1.0f/60, active);
        if (active && click.pressed && !cancel.pressed && !accept.pressed) {
            const int option = cyberpunk::field::presentation::fieldMenuOptionAt(menu_->state(), pointerX_, pointerY_, context_.viewport.width, context_.viewport.height);
            if (option == -2) menu_->back();
            else if (option >= 0) menu_->activate(std::to_string(option));
        }
        if (active) audio_.tick(menu_->takeSounds());
        else { menu_->takeSounds(); audio_.suspend(); }
        if (!menu_->visible()) {
            const int target = menu_->takeBattlePotion(); rearm();
            return {Command::Closed, target};
        }
        return {};
    }
    if (!active) { audio_.suspend(); return {}; }
    audio_.tick({});
    const int direction = std::abs(move.value.x) > .6f ? (move.value.x > 0 ? 2 : -2) :
        std::abs(move.value.y) > .6f ? (move.value.y > 0 ? 1 : -1) : 0;
    const bool navigate = direction != 0 && direction != previousDirection_;
    previousDirection_ = direction;
    if (cancel.pressed) return {Command::Back};
    if (accept.pressed) return {Command::Confirm};
    if (click.pressed) return {Command::Click, 0, pointerX_, pointerY_};
    if (navigate) return {Command::Navigate, direction};
    return {};
}
void BattleMenus::drawWorld(IRenderBackend& renderer, int width, int height) {
    if (visible()) cyberpunk::field::presentation::drawFieldMenuWorld(renderer, menu_->state(), width, height, model_,ui_);
}
void BattleMenus::drawOverlay(IRenderBackend& renderer, int width, int height) const {
    if (visible()) cyberpunk::field::presentation::drawFieldMenuOverlay(renderer, menu_->state(), width, height,ui_);
}
nlohmann::json BattleMenus::state() const {
    return menu_ ? menu_->state() : nlohmann::json{{"screen", ""}, {"blocks_gameplay", false}};
}
}
