#include "game/battle/BattleRulesPlugin.h"
#include "game/battle/BattleSession.h"

#include <fstream>
#include <memory>
#include <string>

namespace {
struct Context {
    std::unique_ptr<cyberpunk::battle::BattleSession> session;
    std::string state;
    std::string error;
};

template <typename Fn> void invoke(void* opaque, Fn fn) noexcept {
    auto& context = *static_cast<Context*>(opaque);
    try { fn(*context.session); context.error.clear(); }
    catch (const std::exception& e) { context.error = e.what(); }
}
} // namespace

#if defined(_WIN32)
#define BATTLE_RULES_EXPORT extern "C" __declspec(dllexport)
#else
#define BATTLE_RULES_EXPORT extern "C" __attribute__((visibility("default")))
#endif

BATTLE_RULES_EXPORT bool phlosionBattleRulesPluginCreate(
    std::uint32_t abi, const char* configPath,
    cyberpunk::battle::BattleRulesPluginApi* api) noexcept {
    using namespace cyberpunk::battle;
    if (abi != battleRulesPluginAbi || !configPath || !api) return false;
    try {
        std::ifstream file(configPath);
        if (!file) return false;
        nlohmann::json config;
        file >> config;
        auto context = std::make_unique<Context>();
        context->session = std::make_unique<cyberpunk::battle::BattleSession>(config);
        *api = {battleRulesPluginAbi, sizeof(BattleRulesPluginApi), context.get(),
            [](void* p) noexcept { delete static_cast<Context*>(p); },
            [](void* p) noexcept { invoke(p, [](auto& s) { s.reset(); }); },
            [](void* p, int d) noexcept { invoke(p, [d](auto& s) { s.navigate(d); }); },
            [](void* p) noexcept { invoke(p, [](auto& s) { s.confirm(); }); },
            [](void* p) noexcept {
                auto& c = *static_cast<Context*>(p);
                try { return c.session->back(); }
                catch (const std::exception& e) { c.error = e.what(); return false; }
            },
            [](void* p, int i) noexcept { invoke(p, [i](auto& s) { s.select(i); }); },
            [](void* p) noexcept { invoke(p, [](auto& s) { s.step(); }); },
            [](void* p) noexcept { invoke(p, [](auto& s) { s.abort(); }); },
            [](void* p) noexcept { return static_cast<Context*>(p)->session->complete(); },
            [](void* p) noexcept -> const char* {
                auto& c = *static_cast<Context*>(p);
                try { c.state = c.session->state().dump(); c.error.clear(); return c.state.c_str(); }
                catch (const std::exception& e) { c.error = e.what(); return nullptr; }
            },
            [](void* p) noexcept { return static_cast<Context*>(p)->error.c_str(); },
            [](void* p, int tick) noexcept {
                invoke(p, [tick](auto& s) { s.deferActionCompletion(tick); });
            },
            [](void* p, const char* json) noexcept {
                invoke(p, [json](auto& s) { s.setPlayerState(nlohmann::json::parse(json)); });
            },
            [](void* p, int target) noexcept { invoke(p, [target](auto& s) { s.queuePotion(target); }); }};
        context.release();
        return true;
    } catch (...) { return false; }
}
