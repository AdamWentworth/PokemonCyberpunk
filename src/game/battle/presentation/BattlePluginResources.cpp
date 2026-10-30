#include "game/battle/presentation/BattlePluginResources.h"

#include <SDL_loadso.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace cyberpunk::battle::presentation {
namespace {
void* loadLibrary(const std::string& path) {
#ifdef _WIN32
    auto* library = LoadLibraryExW(std::filesystem::path(path).wstring().c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!library) throw std::runtime_error("Battle plugin load failed (Windows " +
        std::to_string(GetLastError()) + "): " + path);
#else
    auto* library = SDL_LoadObject(path.c_str());
    if (!library) throw std::runtime_error("Battle plugin load failed: " + path + ": " + SDL_GetError());
#endif
    return library;
}

void unloadLibrary(void* library) noexcept {
    if (!library) return;
#ifdef _WIN32
    FreeLibrary(static_cast<HMODULE>(library));
#else
    SDL_UnloadObject(library);
#endif
}

template <typename Function>
Function entryPoint(void* library, const char* name, const std::string& path) {
#ifdef _WIN32
    const auto symbol = GetProcAddress(static_cast<HMODULE>(library), name);
#else
    const auto symbol = SDL_LoadFunction(library, name);
#endif
    if (!symbol) throw std::runtime_error("Battle plugin entry point missing: " +
        std::string(name) + " in " + path);
    return reinterpret_cast<Function>(symbol);
}
} // namespace

BattlePluginResources::~BattlePluginResources() { clear(); }

void BattlePluginResources::clear() noexcept {
    if (rulesApi_.context && rulesApi_.destroy) rulesApi_.destroy(rulesApi_.context);
    rulesApi_ = {};
    unloadLibrary(std::exchange(rulesLibrary_, nullptr));
    if (modelApi_.context && modelApi_.destroy) modelApi_.destroy(modelApi_.context);
    modelApi_ = {};
    unloadLibrary(std::exchange(modelLibrary_, nullptr));
}

void BattlePluginResources::loadModel(const std::string& path) {
    if (modelLibrary_) throw std::logic_error("Battle model provider is already loaded");
    BattlePluginResources candidate;
    candidate.modelLibrary_ = loadLibrary(path);
    const auto create = entryPoint<engine::render::CreateModelRenderPlugin>(
        candidate.modelLibrary_, engine::render::modelRenderPluginEntryPoint, path);
    auto& api = candidate.modelApi_;
    if (!create(engine::render::modelRenderPluginAbi, &api) ||
        api.abi != engine::render::modelRenderPluginAbi || api.size != sizeof(api) ||
        !api.context || !api.render || !api.lastError || !api.destroy || !api.sampleNodePose ||
        !api.beginCollection || !api.collect || !api.renderCollected || !api.endCollection)
        throw std::runtime_error("Battle model provider ABI mismatch: " + path);
    std::swap(modelLibrary_, candidate.modelLibrary_);
    std::swap(modelApi_, candidate.modelApi_);
}

void BattlePluginResources::loadRules(const std::string& path, const std::string& config) {
    if (rulesLibrary_) throw std::logic_error("Battle rules provider is already loaded");
    BattlePluginResources candidate;
    candidate.rulesLibrary_ = loadLibrary(path);
    const auto create = entryPoint<cyberpunk::battle::CreateBattleRulesPlugin>(candidate.rulesLibrary_,
        "phlosionBattleRulesPluginCreate", path);
    auto& api = candidate.rulesApi_;
    if (!create(cyberpunk::battle::battleRulesPluginAbi, config.c_str(), &api) ||
        api.abi != cyberpunk::battle::battleRulesPluginAbi || api.size != sizeof(api) || !api.context ||
        !api.destroy || !api.reset || !api.navigate || !api.confirm || !api.back ||
        !api.select || !api.step || !api.abort || !api.complete || !api.stateJson ||
        !api.lastError || !api.deferActionCompletion || !api.setPlayerState || !api.queuePotion)
        throw std::runtime_error("Battle rules provider could not initialize: " + path +
            " (config: " + config + ")");
    std::swap(rulesLibrary_, candidate.rulesLibrary_);
    std::swap(rulesApi_, candidate.rulesApi_);
}

} // namespace cyberpunk::battle::presentation
