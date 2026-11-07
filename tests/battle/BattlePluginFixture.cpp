#include "game/battle/BattleRulesPlugin.h"
#include "engine/render/ModelRenderPlugin.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#define EXPORT_PLUGIN extern "C" __declspec(dllexport)
#else
#define EXPORT_PLUGIN extern "C" __attribute__((visibility("default")))
#endif

namespace {
const char* environment(const char* name, [[maybe_unused]] char (&buffer)[4096]) noexcept {
#ifdef _WIN32
    const auto size = GetEnvironmentVariableA(name, buffer, sizeof(buffer));
    return size > 0 && size < sizeof(buffer) ? buffer : nullptr;
#else
    return std::getenv(name);
#endif
}
void record(const char* event) noexcept {
    char buffer[4096];
    const auto path = environment("CYBERPUNK_PLUGIN_TEST_LOG", buffer);
    if (!path) return;
    if (auto* file = std::fopen(path, "a")) {
        std::fprintf(file, "%s\n", event);
        std::fclose(file);
    }
}
struct LibraryLifetime {
    LibraryLifetime() { record("load"); }
    ~LibraryLifetime() { record("unload"); }
} lifetime;
#ifndef CYBERPUNK_FIXTURE_NO_ENTRY
struct Context { const char* destroyed; };
void destroy(void* opaque) noexcept {
    auto* context = static_cast<Context*>(opaque);
    record(context->destroyed);
    delete context;
}
bool mode(const char* actual, const char* expected) { return actual && std::strcmp(actual, expected) == 0; }
#endif
} // namespace

#ifdef CYBERPUNK_FIXTURE_NO_ENTRY
EXPORT_PLUGIN int unrelatedEntry() noexcept { return 1; }
#else
EXPORT_PLUGIN bool phlosionModelRenderPluginCreate(std::uint32_t abi,
    engine::render::ModelRenderPluginApi* api) noexcept {
    using namespace engine::render;
    if (abi != modelRenderPluginAbi || !api) return false;
    auto* context = new(std::nothrow) Context{"model-destroy"};
    if (!context) return false;
    record("model-create");
    *api = {modelRenderPluginAbi, sizeof(*api), context,
        [](void*, const ModelRenderFrame*) noexcept { return true; },
        [](void*) noexcept { return "fixture"; }, destroy,
        [](void*, const ModelNodePoseRequest* request, ModelNodePoseResult* result) noexcept {
            for(int i=0;i<16;++i)result->worldTransform[i]=(i%5==0)?1.f:0.f;
            for(int i=0;i<3;++i)result->worldPosition[i]=result->worldTransform[12+i]=request->position[i];
            return true;
        },
        [](void*) noexcept { return true; },
        [](void*,const ModelRenderFrame*,std::uint64_t* id) noexcept { *id=1;return true; },
        [](void*,std::uint64_t,const ModelRenderFrame*) noexcept { return true; },
        [](void*) noexcept {}};

    char buffer[4096];
    const auto behavior = environment("CYBERPUNK_PLUGIN_TEST_MODE", buffer);
    if (mode(behavior, "bad-abi")) ++api->abi;
    if (mode(behavior, "bad-size")) --api->size;
    if (mode(behavior, "missing-render")) api->render = nullptr;
    if (mode(behavior, "missing-pose")) api->sampleNodePose = nullptr;
    if (mode(behavior, "missing-collection")) api->collect = nullptr;
    return !mode(behavior, "reject");
}

EXPORT_PLUGIN bool phlosionBattleRulesPluginCreate(std::uint32_t abi, const char* behavior,
    cyberpunk::battle::BattleRulesPluginApi* api) noexcept {
    using namespace cyberpunk::battle;
    if (abi != battleRulesPluginAbi || !api) return false;
    auto* context = new(std::nothrow) Context{"rules-destroy"};
    if (!context) return false;
    record("rules-create");
    *api = {};
    api->abi = battleRulesPluginAbi; api->size = sizeof(*api); api->context = context;
    api->destroy = destroy;
    api->reset = api->confirm = api->step = api->abort = [](void*) noexcept {};
    api->navigate = api->select = api->deferActionCompletion = api->queuePotion = [](void*, int) noexcept {};
    api->back = api->complete = [](void*) noexcept { return false; };
    api->stateJson = [](void*) noexcept { return "{}"; };
    api->lastError = [](void*) noexcept { return "fixture"; };
    api->setPlayerState = [](void*, const char*) noexcept {};
    if (mode(behavior, "bad-abi")) ++api->abi;
    if (mode(behavior, "bad-size")) --api->size;
    if (mode(behavior, "missing-step")) api->step = nullptr;
    if (mode(behavior, "missing-potion")) api->queuePotion = nullptr;
    return !mode(behavior, "reject");
}
#endif
