#include "BattleVfxPlugin.h"

#include <cstdint>
#include <stdexcept>

extern "C" bool phlosionBattleVfxPluginCreate(
    std::uint32_t requestedAbi,
    cyberpunk::preview::BattleVfxPluginApi* out) noexcept;

int main() {
    using namespace cyberpunk::preview;
    const auto require = [](bool value) {
        if (!value) throw std::runtime_error("Battle VFX lifecycle contract failed");
    };
    BattleVfxPluginApi api{};
    require(!phlosionBattleVfxPluginCreate(0, &api));
    require(!phlosionBattleVfxPluginCreate(battleVfxPluginAbi, nullptr));
    require(phlosionBattleVfxPluginCreate(battleVfxPluginAbi, &api));
    require(api.abi == battleVfxPluginAbi && api.size == sizeof(api));
    require(api.activeCount(api.context) == 0);
    require(api.spawnBite != nullptr);
    require(!api.spawnBite(api.context, -1, 0.0f, 1.0f, 0.0f));
    require(api.spawnBite(api.context, 0, -0.8f, 1.0f, 2.0f));
    require(api.spawnBite(api.context, 1, 0.8f, 1.0f, 2.0f));
    require(api.activeCount(api.context) == 2);
    for (int i = 0; i < 18; ++i)
        require(api.step(api.context, 1.0f / 60.0f));
    require(api.activeCount(api.context) == 2);
    api.stopAll(api.context);
    require(api.activeCount(api.context) == 0);
    require(api.spawnImpact(api.context, -0.8f, 1.0f, 2.0f));
    require(api.activeCount(api.context) == 1);
    require(api.step(api.context, 1.0f / 60.0f));
    require(api.activeCount(api.context) == 1);
    api.stopAll(api.context);
    require(api.activeCount(api.context) == 0);
    require(api.spawnImpact(api.context, -0.8f, 1.0f, 2.0f));
    for (int i = 0; i < 21; ++i)
        require(api.step(api.context, 1.0f / 60.0f));
    require(api.activeCount(api.context) == 0);
    api.destroy(api.context);
}
