#pragma once
#include "game/field/FieldMenu.h"
#include "game/field/presentation/FieldMenuAudio.h"
#include "game/field/presentation/FieldSummaryModel.h"
#include "game/field/presentation/FieldUiAssets.h"
#include "engine/input/SdlGameInput.h"
#include <memory>
#include <optional>

namespace cyberpunk::battle::presentation {
// Battle-only views and input. BattleSession owns actions, inventory and HP.
class BattleMenus {
public:
    enum class Command { None, Navigate, Confirm, Back, Click, Closed };
    struct Intent { Command command = Command::None; int value = 0, x = 0, y = 0; };
    BattleMenus();
    void begin(const engine::editor::EditorSdlGameInputContext&);
    void event(const engine::editor::EditorSdlGameInputContext&, const SDL_Event&);
    void end(const engine::editor::EditorSdlGameInputContext&);
    Intent tick();
    void open(const nlohmann::json& rules);
    void reset();
    void inheritController(std::optional<SDL_JoystickID> instance) { inheritedController_ = instance; }
    bool visible() const { return menu_ && menu_->visible(); }
    void drawWorld(IRenderBackend&, int width, int height);
    void drawOverlay(IRenderBackend&, int width, int height) const;
    nlohmann::json state() const;
    nlohmann::json audioState() const { return audio_.state(); }
    nlohmann::json modelState() const { return model_.state(); }
private:
    engine::input::ActionState action(const char*) const;
    void rearm();
    engine::input::InputActions actions_{{128, 32, 32}};
    std::unique_ptr<engine::input::SdlGameInput> input_;
    engine::editor::EditorSdlGameInputContext context_{};
    std::unique_ptr<field::FieldMenu> menu_;
    cyberpunk::field::presentation::FieldMenuAudio audio_;
    cyberpunk::field::presentation::FieldSummaryModel model_;
    mutable cyberpunk::field::presentation::FieldUiResources ui_;
    std::optional<SDL_JoystickID> inheritedController_;
    int previousDirection_ = 0, pointerX_ = -1, pointerY_ = -1;
};
}
