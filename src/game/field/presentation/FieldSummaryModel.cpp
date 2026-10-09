#include "game/field/presentation/FieldSummaryModel.h"
#include "engine/core/Environment.h"
#include "engine/render/IWorldDepthControl.h"
#include <SDL_loadso.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace cyberpunk::field::presentation {
namespace fs = std::filesystem;
void FieldSummaryModel::release() {
    if (api_.context && api_.destroy) api_.destroy(api_.context);
    api_ = {};
    if (library_) {
#ifdef _WIN32
        FreeLibrary(static_cast<HMODULE>(library_));
#else
        SDL_UnloadObject(library_);
#endif
        library_ = nullptr;
    }
}
FieldSummaryModel::~FieldSummaryModel() { release(); }
void FieldSummaryModel::load() {
    if (api_.context) return;
    const auto scene = engine::env::get("PHLOSION_BATTLE_SCENE_JSON");
    const auto root = engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT");
    const auto plugin = engine::env::get("PHLOSION_BATTLE_POKEMON_PLUGIN");
    if (!scene || !root || !plugin) throw std::runtime_error("Summary needs the game's Pokemon model bindings");
    std::ifstream input(*scene); nlohmann::json config;
    if (!(input >> config)) throw std::runtime_error("Cannot read summary model bindings");
    for (const auto& actor : config.at("actors")) {
        if (actor.at("slot") != "ally-left" && actor.at("slot") != "ally-right") continue;
        const fs::path relative(actor.at("native_object").get<std::string>());
        if (relative.empty() || relative.is_absolute() ||
            std::find(relative.begin(), relative.end(), fs::path("..")) != relative.end() ||
            !fs::is_regular_file(fs::path(*root) / relative))
            throw std::runtime_error("Invalid summary model resource");
        bindings_[actor.at("display_name").get<std::string>()] = {
            (fs::path(*root) / relative).string(), actor.at("idle_animation"), actor.at("scale")};
    }
#ifdef _WIN32
    library_ = LoadLibraryExW(fs::path(*plugin).wstring().c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    const auto symbol = library_ ? GetProcAddress(static_cast<HMODULE>(library_), engine::render::modelRenderPluginEntryPoint) : nullptr;
#else
    library_ = SDL_LoadObject(plugin->c_str());
    const auto symbol = library_ ? SDL_LoadFunction(library_, engine::render::modelRenderPluginEntryPoint) : nullptr;
#endif
    if (!symbol) { release(); throw std::runtime_error("Cannot load summary model provider: " + *plugin); }
    const auto create = reinterpret_cast<engine::render::CreateModelRenderPlugin>(symbol);
    if (!create(engine::render::modelRenderPluginAbi, &api_) || api_.abi != engine::render::modelRenderPluginAbi ||
        api_.size != sizeof(api_) || !api_.context || !api_.render || !api_.lastError || !api_.destroy) {
        release(); throw std::runtime_error("Summary model provider ABI mismatch");
    }
}
void FieldSummaryModel::draw(IRenderBackend& renderer, const std::string& name, float seconds,
    int width, int height, float x, float y, float alpha) {
    if (alpha <= .001f) return;
    load();
    const auto& model = bindings_.at(name);
    auto* depth = dynamic_cast<IWorldDepthControl*>(&renderer);
    if (!depth || !depth->clearWorldDepth()) throw std::runtime_error("Cannot isolate summary model depth");
    engine::render::ModelRenderFrame frame;
    frame.renderer = &renderer; frame.assetId = name.c_str(); frame.phloPath = model.path.c_str();
    frame.animation = model.animation.c_str(); frame.animationTime = seconds;
    frame.scale = model.scale; frame.groundPlaneEnabled = true; frame.lightingPreset = 1;
    frame.cameraPosition[1] = .58f; frame.cameraPosition[2] = 5.0f;
    frame.cameraTarget[1] = .44f;
    frame.width = width; frame.height = height;
    frame.projectionOffset[0] = 2*x/width-1; frame.projectionOffset[1] = 1-2*y/height;
    frame.tint[3] = alpha; frame.translucent = alpha < .999f;
    if (!api_.render(api_.context, &frame))
        throw std::runtime_error(std::string("Summary model render failed: ") + api_.lastError(api_.context));
    last_ = {{"name", name}, {"animation", model.animation}, {"seconds", seconds},
        {"resource", model.path}, {"viewport", {width,height}}, {"center", {x,y}}, {"rendered", true}};
}
}
