#pragma once

#include "game/battle/BattleRulesPlugin.h"
#include "engine/render/ModelRenderPlugin.h"
#include <string>

namespace cyberpunk::battle::presentation {

// Owns the providers used by a battle, including partially initialized loads.
// Contexts must be destroyed while their library is still loaded.
class BattlePluginResources {
public:
    BattlePluginResources() = default;
    ~BattlePluginResources();
    BattlePluginResources(const BattlePluginResources&) = delete;
    BattlePluginResources& operator=(const BattlePluginResources&) = delete;

    // A failed load leaves the corresponding provider empty and can be retried.
    // Loading over a live provider is rejected; clear first to replace it.
    void loadModel(const std::string& path);
    void loadRules(const std::string& path, const std::string& config);
    void clear() noexcept;
    const engine::render::ModelRenderPluginApi& model() const noexcept { return modelApi_; }
    const cyberpunk::battle::BattleRulesPluginApi& rules() const noexcept { return rulesApi_; }

private:
    void* modelLibrary_ = nullptr;
    engine::render::ModelRenderPluginApi modelApi_{};
    void* rulesLibrary_ = nullptr;
    cyberpunk::battle::BattleRulesPluginApi rulesApi_{};
};

} // namespace cyberpunk::battle::presentation
