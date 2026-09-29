#include "BattleVfxPlugin.h"

#include <cstdint>
#include <chrono>
#include <iostream>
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
    require(api.spawnBite != nullptr && api.prewarmBite != nullptr && api.stopBite != nullptr &&
            api.activeBiteCount != nullptr);
    require(api.spawnConfusion && api.prewarmConfusion && api.stopConfusion &&
            api.activeConfusionCount);
    require(!api.stopBite(api.context, -1));
    require(!api.spawnBite(api.context, -1, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f));
    require(!api.spawnBite(api.context, 0, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f));
    require(api.prewarmBite(api.context));
    require(api.prewarmConfusion(api.context));
    require(api.activeCount(api.context) == 0);
    const auto firstStart = std::chrono::steady_clock::now();
    require(api.spawnBite(api.context, 0, -0.8f, 1.0f, 2.0f, 1.57f, 0.4f));
    const auto firstEnd = std::chrono::steady_clock::now();
    require(api.spawnBite(api.context, 1, 0.8f, 1.0f, 2.0f, -0.9f, 1.0f));
    const auto secondEnd = std::chrono::steady_clock::now();
    const double attackMs =
        std::chrono::duration<double, std::milli>(firstEnd - firstStart).count();
    const double damageMs =
        std::chrono::duration<double, std::milli>(secondEnd - firstEnd).count();
    std::cout << "prewarmed Bite attack spawn ms=" << attackMs <<
        " damage spawn ms=" << damageMs << '\n';
    require(attackMs < 100.0 && damageMs < 100.0);
    require(api.activeCount(api.context) == 2);
    require(api.activeBiteCount(api.context, 0) == 1);
    require(api.activeBiteCount(api.context, 1) == 1);
    require(api.spawnConfusion(api.context, 0, -0.8f, 1.0f, 2.0f, 0.0f, 0.8f));
    require(api.spawnConfusion(api.context, 1, 0.8f, 1.0f, 2.0f, 0.0f, 0.8f));
    require(api.activeConfusionCount(api.context, 0) == 1);
    require(api.activeConfusionCount(api.context, 1) == 1);
    require(api.stopConfusion(api.context, 0));
    require(api.activeConfusionCount(api.context, 0) == 0);
    require(api.stopConfusion(api.context, 1));
    for (int i = 0; i < 18; ++i)
        require(api.step(api.context, 1.0f / 60.0f));
    require(api.activeCount(api.context) == 2);
    require(api.spawnImpact(api.context, 0.0f, 1.0f, 2.0f));
    require(api.activeCount(api.context) == 3);
    require(api.stopBite(api.context, 0));
    require(api.activeCount(api.context) == 2);
    require(api.activeBiteCount(api.context, 0) == 0);
    require(api.activeBiteCount(api.context, 1) == 1);
    require(api.stopBite(api.context, 0));
    require(api.activeCount(api.context) == 2);
    require(api.stopBite(api.context, 1));
    require(api.activeCount(api.context) == 1);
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
