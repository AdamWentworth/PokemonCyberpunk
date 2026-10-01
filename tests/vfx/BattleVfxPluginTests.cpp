#include "BattleVfxPlugin.h"
#include "../../src/game/battle/MovePresentation.h"

#include <cstdint>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>
#include <vector>

extern "C" bool phlosionBattleVfxPluginCreate(
    std::uint32_t requestedAbi,
    cyberpunk::preview::BattleVfxPluginApi* out) noexcept;

namespace {
class RecordingBackend final : public IRenderBackend {
public:
    std::vector<WorldMeshVertex> vertices;
    const char* backendId() const override { return "recording"; }
    void beginFrame(float, float, float, float) override {}
    void endFrame() override {}
    void onResize(int, int) override {}
    bool requiresOpenGLContext() const override { return false; }
    bool handlesPresentation() const override { return true; }
    void shutdown() override {}
    void drawWorldIndexedMeshTextured(const WorldMeshVertex* data, std::size_t count,
        const std::uint32_t*, std::size_t, const WorldTextureData*,
        const float*, int, int) override {
        vertices.insert(vertices.end(), data, data + count);
    }
};
}

int main() try {
    using namespace cyberpunk::preview;
    const auto require = [](bool value,
        const std::source_location location = std::source_location::current()) {
        if (!value) throw std::runtime_error("Battle VFX lifecycle contract failed at line " +
                                            std::to_string(location.line()));
    };
    BattleVfxPluginApi api{};
    require(!phlosionBattleVfxPluginCreate(0, &api));
    require(!phlosionBattleVfxPluginCreate(battleVfxPluginAbi, nullptr));
    require(phlosionBattleVfxPluginCreate(battleVfxPluginAbi, &api));
    require(api.abi == battleVfxPluginAbi && api.size == sizeof(api));
    require(api.activeCount(api.context) == 0);
    require(api.spawnMove && api.prewarmMove && api.stopMove && api.activeMoveCount);
    require(!api.prewarmMove(api.context, nullptr));
    require(!api.prewarmMove(api.context, "missing-move"));
    require(!api.stopMove(api.context, "Bite", 0));
    require(!api.stopMove(api.context, "missing-move", 0));
    require(!api.spawnMove(api.context, "../bite", 0, 0, 0, 0, 0, 1));
    require(!api.spawnMove(api.context, "bite", 2, 0, 0, 0, 0, 1));
    require(api.prewarmMove(api.context, "bite"));
    require(api.prewarmMove(api.context, "confusion"));
    require(api.spawnMove(api.context, "bite", 0, -3.5f, .45f, -2.625f, 1.57f, .4f));
    require(api.spawnMove(api.context, "bite", 0, 3.5f, .45f, -2.625f, -1.57f, .4f));
    require(api.spawnMove(api.context, "confusion", 0, 3.5f, .45f, 2.625f, -1.57f, 1.05f));
    require(api.activeMoveCount(api.context, "bite", 0) == 2);
    require(api.stopMove(api.context, "bite", 0));
    require(api.activeMoveCount(api.context, "bite", 0) == 0);
    require(api.activeMoveCount(api.context, "confusion", 0) == 1);
    api.stopAll(api.context);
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
    RecordingBackend renderer;
    const float identity[16]{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    BattleVfxFrame frame;
    frame.renderer = &renderer;
    frame.viewProjection = identity;
    frame.cameraRight[0] = frame.cameraUp[1] = 1.0f;
    frame.width = 640;
    frame.height = 360;
    const auto sample = [&](double remainder) {
        renderer.vertices.clear();
        frame.presentationRemainderSeconds = remainder;
        require(api.render(api.context, &frame));
        require(!renderer.vertices.empty());
        require(api.activeCount(api.context) == 1);
        return renderer.vertices.front();
    };
    const auto initial = sample(0.0);
    const auto quarter = sample(1.0 / 240.0);
    const auto halfway = sample(1.0 / 120.0);
    require(std::abs(quarter.x - initial.x) > 1e-5f &&
            std::abs(halfway.x - quarter.x) > 1e-5f);
    require(sample(0.0).x == initial.x); // Drawing cannot advance the effect.
    const auto endOfStep = sample(1.0 / 60.0);
    for (double bad : {-0.001, 1.0, std::numeric_limits<double>::quiet_NaN()}) {
        frame.presentationRemainderSeconds = bad;
        require(!api.render(api.context, &frame));
    }
    require(api.step(api.context, 1.0f / 60.0f));
    require(std::abs(sample(0.0).x - endOfStep.x) < 1e-6f);
    require(api.activeCount(api.context) == 1);
    api.stopAll(api.context);
    require(api.activeCount(api.context) == 0);
    require(api.spawnImpact(api.context, -0.8f, 1.0f, 2.0f));
    for (int i = 0; i < 21; ++i)
        require(api.step(api.context, 1.0f / 60.0f));
    require(api.activeCount(api.context) == 0);
    for (const auto& move : cyberpunk::battle::movePresentations) {
        require(api.prewarmMove(api.context, move.id.data()));
        for (int phase = 0; phase < 2; ++phase) {
            const bool spawned = api.spawnMove(api.context, move.id.data(), phase, 1,0,2,0,1);
            require(spawned == (move.packages[phase] != nullptr));
            if (!spawned) continue;
            require(api.activeMoveCount(api.context, move.id.data(), phase) == 1);
            const int steps = move.id == "quick-attack" ? 18 : 60;
            for (int i = 0; i < steps; ++i) require(api.step(api.context, 1.0f/60));
            renderer.vertices.clear();
            frame.presentationRemainderSeconds = 0;
            require(api.render(api.context, &frame));
            require(renderer.vertices.empty() == (move.id == "quick-attack" && phase == 0));
            for (int i = steps; i < 600; ++i) require(api.step(api.context, 1.0f/60));
            require(api.activeMoveCount(api.context, move.id.data(), phase) == 0);
            api.stopAll(api.context);
        }
    }
    api.destroy(api.context);
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
