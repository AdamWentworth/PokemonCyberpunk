#pragma once

#include "engine/render/IRenderBackend.h"

#include <cstddef>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace cyberpunk::battle::presentation {
using namespace engine;

// ABI 22 includes the engine dry-weather environment snapshot.
inline constexpr std::uint32_t battleVfxPluginAbi = 22;

struct BattleEnvironmentColor {
    bool active = false;
    std::array<float, 3> multiplier{1, 1, 1};
};

struct BattleVfxFrame {
    IRenderBackend* renderer = nullptr;
    const float* viewProjection = nullptr;
    float cameraPosition[3]{};
    float cameraRight[3]{};
    float cameraUp[3]{};
    float cameraForward[3]{};
    int width = 0;
    int height = 0;
    // Sample after the last fixed step without advancing effect lifecycles.
    double presentationRemainderSeconds = 0.0;
    // Optional posed origin for the current caster's attached attack effect.
    const char* casterMoveId = nullptr;
    float casterPosition[3]{};
};

struct BattleMoveAudioCueView {
    const char* file=nullptr;
    std::int32_t startMs=0,sourceStartMs=0,sourceEndMs=-1;
};
struct BattleMoveAudioCue {
    std::string file;
    std::int32_t startMs=0,sourceStartMs=0,sourceEndMs=-1;
};
using BattleMoveAudioVisitor=bool (*)(void*,const BattleMoveAudioCueView*) noexcept;

struct BattleVfxPluginApi {
    std::uint32_t abi = 0;
    std::uint32_t size = 0;
    void* context = nullptr;
    bool (*spawnImpact)(void*, float, float, float) noexcept = nullptr;
    bool (*spawnBite)(void*, int, float, float, float, float, float) noexcept = nullptr;
    bool (*prewarmBite)(void*) noexcept = nullptr;
    bool (*stopBite)(void*, int) noexcept = nullptr;
    bool (*step)(void*, float) noexcept = nullptr;
    bool (*render)(void*, const BattleVfxFrame*) noexcept = nullptr;
    void (*stopAll)(void*) noexcept = nullptr;
    std::size_t (*activeCount)(void*) noexcept = nullptr;
    std::size_t (*activeBiteCount)(void*, int) noexcept = nullptr;
    void (*destroy)(void*) noexcept = nullptr;
    bool (*spawnConfusion)(void*, int, float, float, float, float, float) noexcept = nullptr;
    bool (*prewarmConfusion)(void*) noexcept = nullptr;
    bool (*stopConfusion)(void*, int) noexcept = nullptr;
    std::size_t (*activeConfusionCount)(void*, int) noexcept = nullptr;
    bool (*spawnMove)(void*, const char*, int, float, float, float, float, float) noexcept = nullptr;
    bool (*prewarmMove)(void*, const char*) noexcept = nullptr;
    bool (*stopMove)(void*, const char*, int) noexcept = nullptr;
    std::size_t (*activeMoveCount)(void*, const char*, int) noexcept = nullptr;
    // Stateless, optional environment request. Only reads prewarmed packages.
    bool (*sampleMoveEnvironment)(void*, const char*, int, double, bool, BattleEnvironmentColor*) noexcept = nullptr;
    bool (*visitMoveAudio)(void*,const char*,int,void*,BattleMoveAudioVisitor) noexcept = nullptr;
};

using CreateBattleVfxPlugin = bool (*)(std::uint32_t, BattleVfxPluginApi*) noexcept;
// Optional export for ABI 22 modules. Returns the count on success or the
// index of a rejected move. Older modules provide the single-move operation.
using PrewarmBattleVfxMoves = std::size_t (*)(void*, const char* const*, std::size_t) noexcept;
// Optional paired exports. Begin copies the request for background parsing.
// Finish prepares textures and publishes on the owning thread.
using BeginBattleVfxPrewarm = bool (*)(void*, const char* const*, std::size_t) noexcept;
using FinishBattleVfxPrewarm = std::size_t (*)(void*) noexcept;

class BattleVfxPlugin {
public:
    explicit BattleVfxPlugin(const std::string& path);
    ~BattleVfxPlugin();
    BattleVfxPlugin(const BattleVfxPlugin&) = delete;
    BattleVfxPlugin& operator=(const BattleVfxPlugin&) = delete;

    bool available() const noexcept { return library_ != nullptr; }
    void spawnImpact(float x, float y, float z);
    bool spawnBite(int phase, float x, float y, float z, float yawRadians, float scale);
    bool prewarmBite();
    bool stopBite(int phase);
    void step(float dt);
    void render(const BattleVfxFrame& frame) const;
    void stopAll() noexcept;
    std::size_t activeCount() const noexcept;
    std::size_t activeBiteCount(int phase) const noexcept;
    bool spawnConfusion(int phase, float x, float y, float z, float yawRadians, float scale);
    bool prewarmConfusion();
    bool stopConfusion(int phase);
    std::size_t activeConfusionCount(int phase) const noexcept;
    bool spawnMove(const char* id, int phase, float x, float y, float z, float yaw, float scale);
    bool prewarmMove(const char* id);
    std::size_t prewarmMoves(std::span<const char* const> ids);
    bool beginPrewarmMoves(std::span<const char* const> ids);
    std::size_t finishPrewarmMoves();
    std::vector<BattleMoveAudioCue> moveAudio(const char* id,int phase) const;
    bool stopMove(const char* id, int phase);
    std::size_t activeMoveCount(const char* id, int phase) const noexcept;
    BattleEnvironmentColor sampleMoveEnvironment(const char* id, int phase,
        double timeMs, bool enabled = false) const noexcept;

private:
    void* library_ = nullptr;
    BattleVfxPluginApi api_{};
    PrewarmBattleVfxMoves prewarmMoves_ = nullptr;
    BeginBattleVfxPrewarm beginPrewarmMoves_ = nullptr;
    FinishBattleVfxPrewarm finishPrewarmMoves_ = nullptr;
};

} // namespace cyberpunk::battle::presentation
