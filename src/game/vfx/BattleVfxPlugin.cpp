#include "game/battle/presentation/BattleVfxPlugin.h"
#include "game/battle/MovePresentation.h"
#include "game/battle/BattleUtilityEffects.h"


#include "engine/core/Environment.h"
#include "engine/vfx/runtime/EffectHost.h"
#include "engine/vfx/runtime/shared/SharedAuthoredVfxBatches.h"
#include "engine/vfx/runtime/shared/SharedAuthoredVfxSubmission.h"
#include "engine/vfx/portable/PortableEffect.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <future>
#include <memory>
#include <new>
#include <iostream>
#include <optional>
#include <system_error>
#include <thread>
#include <vector>
#include <unordered_map>
#include <unordered_set>

namespace {

using cyberpunk::battle::presentation::BattleVfxFrame;
using cyberpunk::battle::presentation::BattleVfxPluginApi;
using vfx::runtime::EffectHost;
using vfx::runtime::HostedEffect;
using vfx::runtime::authored_batches::WorldIndexedBatch;

constexpr float effectLifetime = 20.0f / 60.0f;
constexpr int glowSize = 32;

std::array<unsigned char, glowSize * glowSize * 4> makeGlowTexture() {
    std::array<unsigned char, glowSize * glowSize * 4> pixels{};
    for (int y = 0; y < glowSize; ++y) {
        for (int x = 0; x < glowSize; ++x) {
            const float dx = (x + .5f - glowSize * .5f) / (glowSize * .5f);
            const float dy = (y + .5f - glowSize * .5f) / (glowSize * .5f);
            const float falloff = std::max(0.0f, 1.0f - dx * dx - dy * dy);
            const std::size_t offset = static_cast<std::size_t>(y * glowSize + x) * 4;
            pixels[offset] = 255;
            pixels[offset + 1] = 255;
            pixels[offset + 2] = 255;
            pixels[offset + 3] = static_cast<unsigned char>(falloff * falloff * 255.0f);
        }
    }
    return pixels;
}

const auto glowTexture = makeGlowTexture();

struct PulseState {
    glm::mat4 world{1.0f};
    float age = 0.0f;
    bool active = true;
};

class HostedPulse final : public HostedEffect {
public:
    explicit HostedPulse(std::shared_ptr<PulseState> state) : state_(std::move(state)) {}
    void update(float dt, const glm::mat4& world) noexcept override {
        state_->world = world;
        state_->age += dt;
    }
    void stop() noexcept override { state_->active = false; }
private:
    std::shared_ptr<PulseState> state_;
};

struct PortableState {
    std::shared_ptr<const vfx::portable::PortableEffect> effect;
    vfx::runtime::EffectId id = 0;
    int phase = -1;
    std::string moveId;
    glm::mat4 world{1.0f};
    float age = 0.0f;
    bool active = true;
};

class HostedPortable final : public HostedEffect {
public:
    explicit HostedPortable(std::shared_ptr<PortableState> state)
        : state_(std::move(state)) {}
    void update(float dt, const glm::mat4& world) noexcept override {
        state_->world = world;
        state_->age += dt;
    }
    void stop() noexcept override { state_->active = false; }
private:
    std::shared_ptr<PortableState> state_;
};

void appendQuad(WorldIndexedBatch& batch, const glm::vec3& center,
                const glm::vec3& right, const glm::vec3& up,
                float radius, const glm::vec3& color, float alpha) {
    const std::uint32_t base = static_cast<std::uint32_t>(batch.vertices.size());
    const std::array<glm::vec3, 4> positions{
        center - right * radius + up * radius,
        center + right * radius + up * radius,
        center + right * radius - up * radius,
        center - right * radius - up * radius,
    };
    const std::array<glm::vec2, 4> uvs{
        glm::vec2(0, 0), glm::vec2(1, 0), glm::vec2(1, 1), glm::vec2(0, 1),
    };
    for (std::size_t index = 0; index < positions.size(); ++index) {
        IRenderBackend::WorldMeshVertex vertex;
        vertex.x = positions[index].x;
        vertex.y = positions[index].y;
        vertex.z = positions[index].z;
        vertex.u = uvs[index].x;
        vertex.v = uvs[index].y;
        vertex.r = color.r;
        vertex.g = color.g;
        vertex.b = color.b;
        vertex.a = alpha;
        vertex.nz = 1.0f;
        batch.vertices.push_back(vertex);
    }
    for (const std::uint32_t offset : {0u, 1u, 2u, 0u, 2u, 3u})
        batch.indices.push_back(base + offset);
}

class BattleVfxAdapter {
public:
    bool prewarmBite() {
        return prewarmMove("bite");
    }

    bool prewarmConfusion() {
        return prewarmMove("confusion");
    }

    bool spawnBite(int phase, float x, float y, float z,
                   float yawRadians, float scale) {
        return spawnPortable("bite", phase, x, y, z, yawRadians, scale);
    }

    bool spawnConfusion(int phase, float x, float y, float z,
                        float yawRadians, float scale) {
        return spawnPortable("confusion", phase, x, y, z, yawRadians, scale);
    }

    bool spawnPortable(const char* id, int phase, float x, float y, float z,
                       float yawRadians, float scale) {
        if (!id || phase < 0 || phase >= 2) return false;
        const auto packages=cyberpunk::battle::battleEffectPackages(id);
        if (!packages) return false;
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
            !std::isfinite(yawRadians) || !std::isfinite(scale) || scale <= 0.0f)
            return false;
        if (!loadMoveEffect(id, phase)) return false;
        const auto& effect = effects_.at(id)[static_cast<std::size_t>(phase)];
        auto state = std::make_shared<PortableState>();
        state->effect = effect;
        state->phase = phase;
        state->moveId = id;
        const glm::mat4 world =
            glm::translate(glm::mat4(1.0f), glm::vec3(x, y, z)) *
            glm::rotate(glm::mat4(1.0f), yawRadians, glm::vec3(0.0f, 1.0f, 0.0f)) *
            glm::scale(glm::mat4(1.0f), glm::vec3(scale));
        state->world = world;
        portableStates_.push_back(state);
        vfx::runtime::EffectId instance = 0;
        if (!host_.spawn(std::make_unique<HostedPortable>(state), world,
                effect->effect().durationMs / 1000.0f, instance)) {
            portableStates_.pop_back();
            return false;
        }
        state->id = instance;
        return true;
    }

    bool stopBite(int phase) {
        return stopPortable("bite", phase);
    }

    bool stopConfusion(int phase) {
        return stopPortable("confusion", phase);
    }

    bool stopPortable(const char* id, int phase) {
        if (!id || phase < 0 || phase >= 2) return false;
        const auto packages=cyberpunk::battle::battleEffectPackages(id);
        if (!packages) return false;
        for (const auto& state : portableStates_)
            if (state->moveId == id && state->phase == phase && state->active && !host_.stop(state->id))
                return false;
        std::erase_if(portableStates_,
            [id, phase](const auto& state) { return state->moveId == id && state->phase == phase; });
        return true;
    }

    bool spawnImpact(float x, float y, float z) {
        auto state = std::make_shared<PulseState>();
        const glm::mat4 world = glm::translate(glm::mat4(1.0f), glm::vec3(x, y, z));
        state->world = world;
        states_.push_back(state);
        vfx::runtime::EffectId id = 0;
        if (!host_.spawn(std::make_unique<HostedPulse>(state), world,
                         effectLifetime, id)) {
            states_.pop_back();
            return false;
        }
        return true;
    }

    bool step(float dt) {
        if (!host_.update(dt, {})) return false;
        std::erase_if(states_, [](const auto& state) { return !state->active; });
        std::erase_if(portableStates_, [](const auto& state) { return !state->active; });
        return true;
    }

    void render(const cyberpunk::battle::presentation::BattleVfxFrame& frame) const {
        if (!frame.renderer || !frame.viewProjection || frame.width <= 0 || frame.height <= 0)
            return;
        const glm::vec3 right(frame.cameraRight[0], frame.cameraRight[1], frame.cameraRight[2]);
        const glm::vec3 up(frame.cameraUp[0], frame.cameraUp[1], frame.cameraUp[2]);
        std::vector<WorldIndexedBatch> batches;
        batches.reserve(states_.size());
        for (const auto& state : states_) {
            if (!state->active) continue;
            const float t = static_cast<float>(std::clamp(
                (state->age + frame.presentationRemainderSeconds) / effectLifetime,
                0.0, 1.0));
            const glm::vec3 center(state->world[3]);
            WorldIndexedBatch batch;
            batch.textureKey = "cyberpunk-battle-impact-glow-v1";
            batch.textureCacheKey = batch.textureKey;
            batch.textureRgba = glowTexture.data();
            batch.textureWidth = glowSize;
            batch.textureHeight = glowSize;
            batch.alphaMode = 2u;
            batch.depthTestEnabled = 0u;
            appendQuad(batch, center, right, up, .24f + .42f * t,
                       glm::vec3(1.0f, .34f, .04f), .70f * (1.0f - t));
            appendQuad(batch, center, right, up, .13f + .12f * t,
                       glm::vec3(1.0f, .91f, .50f), .90f * (1.0f - t));
            batches.push_back(std::move(batch));
        }
        vfx::runtime::authored_submit::submitBatches(
            *frame.renderer, batches, frame.viewProjection, frame.width,
            frame.height, frame.cameraPosition, frame.cameraForward);
        for (const auto& state : portableStates_) {
            if (!state->active) continue;
            auto world = state->world;
            if (frame.casterMoveId && state->moveId == frame.casterMoveId && state->phase == 0)
                world[3] = glm::vec4(frame.casterPosition[0], frame.casterPosition[1],
                                     frame.casterPosition[2], 1.0f);
            state->effect->render(*frame.renderer,
                static_cast<std::int64_t>(state->age * 1000.0f +
                    frame.presentationRemainderSeconds * 1000.0), world,
                right, up, frame.viewProjection, frame.width, frame.height);
        }
    }

    void stopAll() {
        host_.stopAll();
        states_.clear();
        portableStates_.clear();
    }

    std::size_t activeCount() const { return host_.activeCount(); }

    std::size_t activeBiteCount(int phase) const {
        return activePortableCount("bite", phase);
    }

    std::size_t activeConfusionCount(int phase) const {
        return activePortableCount("confusion", phase);
    }

    std::size_t activePortableCount(const char* id, int phase) const {
        if (!id) return 0;
        return std::count_if(portableStates_.begin(), portableStates_.end(),
            [id, phase](const auto& state) { return state->moveId == id && state->phase == phase && state->active; });
    }

    bool prewarmMove(const char* id) {
        if (!id) return false;
        const auto packages=cyberpunk::battle::battleEffectPackages(id);
        if (!packages) return false;
        for (int phase = 0; phase < 2; ++phase)
            if ((*packages)[phase] && !loadMoveEffect(id, phase)) return false;
        return true;
    }

    std::size_t prewarmMoves(std::span<const char* const> ids) {
        return publishMoves(loadMoveSources(planMoves(ids)));
    }

    bool beginPrewarmMoves(std::span<const char* const> ids) {
        if (pendingMoves_.valid()) return false;
        auto batch = planMoves(ids);
        if (batch.pending.empty()) return false;
        pendingMoves_ = std::async(std::launch::async, loadMoveSources, std::move(batch));
        return true;
    }

    std::size_t finishPrewarmMoves() {
        return pendingMoves_.valid() ? publishMoves(pendingMoves_.get()) : 0;
    }

private:
    using EffectPtr = std::shared_ptr<vfx::portable::PortableEffect>;

    struct PendingEffect {
        std::size_t moveIndex;
        std::string moveId;
        std::size_t phase;
        std::filesystem::path path;
        std::optional<vfxlibrary::Effect> source;
    };

    struct MoveBatch {
        std::size_t result;
        std::vector<PendingEffect> pending;
    };

    MoveBatch planMoves(std::span<const char* const> ids) const {
        const auto root = engine::env::get("PHLOSION_VFX_LIBRARY_ROOT");
        const auto packagesRoot = std::filesystem::path(root.value_or("")) / "effects/colosseum";
        MoveBatch batch{ids.size(), {}};
        std::unordered_set<std::string_view> seen;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto* id = ids[i];
            if (!id) return {i, {}};
            if (!seen.insert(id).second) continue;
            const auto packages = cyberpunk::battle::battleEffectPackages(id);
            if (!packages) return {i, {}};
            const auto cached = effects_.find(id);
            for (std::size_t phase = 0; phase < packages->size(); ++phase) {
                if ((*packages)[phase] && (cached == effects_.end() || !cached->second[phase])) {
                    batch.pending.push_back({i, id, phase, packagesRoot / id / (*packages)[phase], std::nullopt});
                }
            }
        }
        if (!root && !batch.pending.empty()) return {batch.pending.front().moveIndex, {}};
        return batch;
    }

    static MoveBatch loadMoveSources(MoveBatch batch) {
        std::atomic_size_t next{0};
        const auto load = [&] {
            for (auto i = next.fetch_add(1); i < batch.pending.size(); i = next.fetch_add(1)) {
                auto& item = batch.pending[i];
                try {
                    item.source.emplace(vfxlibrary::load(item.path));
                } catch (...) {
                    // Inspect failures in request order after both loaders finish.
                }
            }
        };
        {
            std::jthread worker;
            if (batch.pending.size() > 1) {
                try { worker = std::jthread(load); }
                catch (const std::system_error&) { /* The caller can load the batch alone. */ }
            }
            load();
        }
        return batch;
    }

    std::size_t publishMoves(MoveBatch batch) {
        if (batch.pending.empty()) return batch.result;
        // Texture preparation and publication stay on the calling thread.
        // A failed package leaves the live cache available for a retry.
        auto nextCache = effects_;
        for (auto& item : batch.pending) {
            if (!item.source) return item.moveIndex;
            try {
                auto& effect = nextCache[item.moveId][item.phase];
                if (!effect) effect = prepareMoveEffect(item.moveId, std::move(*item.source));
            } catch (...) { return item.moveIndex; }
        }
        effects_.swap(nextCache);
        return batch.result;
    }

public:
    cyberpunk::battle::presentation::BattleEnvironmentColor sampleMoveEnvironment(
        const char* id, int phase, double timeMs, bool enabled) const {
        cyberpunk::battle::presentation::BattleEnvironmentColor result;
        if (!enabled || !id || phase < 0 || phase > 1) return result;
        const auto found = effects_.find(id);
        if (found == effects_.end() || !found->second[phase]) return result;
        if (const auto color = found->second[phase]->effect().sampleEnvironmentColor(timeMs, true)) {
            result.active = true;
            result.multiplier = *color;
        }
        return result;
    }

    bool visitMoveAudio(const char* id,int phase,void* user,
        cyberpunk::battle::presentation::BattleMoveAudioVisitor visitor) const {
        if(!id||phase<0||phase>1||!visitor)return false;
        const auto found=effects_.find(id);
        if(found==effects_.end()||!found->second[phase])return false;
        for(const auto& cue:found->second[phase]->effect().audio){
            const auto file=cue.file.string();
            const cyberpunk::battle::presentation::BattleMoveAudioCueView view{
                file.c_str(),cue.startMs,cue.sourceStartMs,cue.sourceEndMs};
            if(!visitor(user,&view))return false;
        }
        return true;
    }

private:
    bool loadMoveEffect(const char* id, int phase) {
        const auto packages=cyberpunk::battle::battleEffectPackages(id);
        if (!packages || !(*packages)[phase]) return false;
        auto& effect = effects_[id][static_cast<std::size_t>(phase)];
        if (effect) return true;
        const auto root = engine::env::get("PHLOSION_VFX_LIBRARY_ROOT");
        if (!root || root->empty()) return false;
        effect = prepareMoveEffect(id, vfxlibrary::load(
            std::filesystem::path(*root) / "effects/colosseum" / id / (*packages)[phase]));
        return true;
    }

    static EffectPtr prepareMoveEffect(std::string_view id, vfxlibrary::Effect source) {
        // The captured broad glow has a nonzero texture border, visible as a
        // rectangle against our dark environments. Feather only this glow;
        // preserve the repeating shafts and the reference package on disk.
        if (id == "morning-sun") {
            for (auto& mesh : source.meshes) {
                if (mesh.id != "morning-sun-native-mesh-0") continue;
                const auto feather = [&](auto& colors) {
                    for (std::size_t i = 0; i < colors.size(); ++i) {
                        const auto uv = mesh.uvs.at(i);
                        if (uv[0] <= 0 || uv[0] >= 1 || uv[1] <= 0 || uv[1] >= 1)
                            colors[i][3] = 0;
                    }
                };
                feather(mesh.vertexColors);
                for (auto& colors : mesh.vertexColorFrames) feather(colors);
            }
        }
        return std::make_shared<vfx::portable::PortableEffect>(std::move(source));
    }

    EffectHost host_;
    std::vector<std::shared_ptr<PulseState>> states_;
    std::unordered_map<std::string, std::array<EffectPtr, 2>> effects_;
    std::vector<std::shared_ptr<PortableState>> portableStates_;
    std::future<MoveBatch> pendingMoves_;
};

bool spawnBite(void* context, int phase, float x, float y, float z,
               float yawRadians, float scale) noexcept {
    try { return static_cast<BattleVfxAdapter*>(context)->spawnBite(
        phase, x, y, z, yawRadians, scale); }
    catch (...) { return false; }
}

bool prewarmBite(void* context) noexcept {
    try { return static_cast<BattleVfxAdapter*>(context)->prewarmBite(); }
    catch (...) { return false; }
}

bool spawnConfusion(void* context, int phase, float x, float y, float z,
                    float yawRadians, float scale) noexcept {
    try { return static_cast<BattleVfxAdapter*>(context)->spawnConfusion(
        phase, x, y, z, yawRadians, scale); }
    catch (...) { return false; }
}

bool prewarmConfusion(void* context) noexcept {
    try { return static_cast<BattleVfxAdapter*>(context)->prewarmConfusion(); }
    catch (...) { return false; }
}

bool stopConfusion(void* context, int phase) noexcept {
    try { return static_cast<BattleVfxAdapter*>(context)->stopConfusion(phase); }
    catch (...) { return false; }
}

bool stopBite(void* context, int phase) noexcept {
    try { return static_cast<BattleVfxAdapter*>(context)->stopBite(phase); }
    catch (...) { return false; }
}

bool spawnImpact(void* context, float x, float y, float z) noexcept {
    try { return static_cast<BattleVfxAdapter*>(context)->spawnImpact(x, y, z); }
    catch (...) { return false; }
}

bool step(void* context, float dt) noexcept {
    try { return static_cast<BattleVfxAdapter*>(context)->step(dt); }
    catch (...) { return false; }
}

bool render(void* context, const cyberpunk::battle::presentation::BattleVfxFrame* frame) noexcept {
    if (!context || !frame || !std::isfinite(frame->presentationRemainderSeconds) ||
        frame->presentationRemainderSeconds < 0.0 ||
        frame->presentationRemainderSeconds > 1.0 / 60.0) return false;
    if (frame->casterMoveId)
        for (float component : frame->casterPosition)
            if (!std::isfinite(component)) return false;
    try { static_cast<BattleVfxAdapter*>(context)->render(*frame); return true; }
    catch (const std::exception& error) {
        std::cerr << "[BattleVfx] Render failed: " << error.what() << '\n';
        return false;
    }
    catch (...) {
        std::cerr << "[BattleVfx] Render failed: unknown exception\n";
        return false;
    }
}

void stopAll(void* context) noexcept {
    static_cast<BattleVfxAdapter*>(context)->stopAll();
}

std::size_t activeCount(void* context) noexcept {
    return static_cast<BattleVfxAdapter*>(context)->activeCount();
}

std::size_t activeBiteCount(void* context, int phase) noexcept {
    return static_cast<BattleVfxAdapter*>(context)->activeBiteCount(phase);
}

std::size_t activeConfusionCount(void* context, int phase) noexcept {
    return static_cast<BattleVfxAdapter*>(context)->activeConfusionCount(phase);
}

bool spawnMove(void* context, const char* id, int phase, float x, float y, float z,
               float yaw, float scale) noexcept {
    if (!context) return false;
    try { return static_cast<BattleVfxAdapter*>(context)->spawnPortable(id, phase, x, y, z, yaw, scale); }
    catch (...) { return false; }
}
bool prewarmMove(void* context, const char* id) noexcept {
    if (!context) return false;
    try { return static_cast<BattleVfxAdapter*>(context)->prewarmMove(id); }
    catch (...) { return false; }
}
bool stopMove(void* context, const char* id, int phase) noexcept {
    if (!context) return false;
    try { return static_cast<BattleVfxAdapter*>(context)->stopPortable(id, phase); }
    catch (...) { return false; }
}
std::size_t activeMoveCount(void* context, const char* id, int phase) noexcept {
    return context ? static_cast<BattleVfxAdapter*>(context)->activePortableCount(id, phase) : 0u;
}

void destroy(void* context) noexcept { delete static_cast<BattleVfxAdapter*>(context); }

bool sampleMoveEnvironment(void* context, const char* id, int phase, double timeMs,
    bool enabled, cyberpunk::battle::presentation::BattleEnvironmentColor* out) noexcept {
    if (!out) return false;
    *out = {};
    if (!context || !std::isfinite(timeMs)) return false;
    try {
        *out = static_cast<BattleVfxAdapter*>(context)->sampleMoveEnvironment(id, phase, timeMs, enabled);
        return true;
    } catch (...) { return false; }
}

bool visitMoveAudio(void* context,const char* id,int phase,void* user,
    cyberpunk::battle::presentation::BattleMoveAudioVisitor visitor) noexcept {
    if(!context)return false;
    try{return static_cast<BattleVfxAdapter*>(context)->visitMoveAudio(id,phase,user,visitor);}
    catch(...){return false;}
}

} // namespace

#if defined(_WIN32)
#define BATTLE_VFX_EXPORT extern "C" __declspec(dllexport)
#else
#define BATTLE_VFX_EXPORT extern "C" __attribute__((visibility("default")))
#endif

BATTLE_VFX_EXPORT std::size_t phlosionBattleVfxPrewarmMoves(
    void* context, const char* const* ids, std::size_t count) noexcept {
    if (!context || !ids) return 0;
    try { return static_cast<BattleVfxAdapter*>(context)->prewarmMoves({ids, count}); }
    catch (...) { return 0; }
}

BATTLE_VFX_EXPORT bool phlosionBattleVfxBeginPrewarmMoves(
    void* context, const char* const* ids, std::size_t count) noexcept {
    if (!context || !ids) return false;
    try { return static_cast<BattleVfxAdapter*>(context)->beginPrewarmMoves({ids, count}); }
    catch (...) { return false; }
}

BATTLE_VFX_EXPORT std::size_t phlosionBattleVfxFinishPrewarmMoves(void* context) noexcept {
    if (!context) return 0;
    try { return static_cast<BattleVfxAdapter*>(context)->finishPrewarmMoves(); }
    catch (...) { return 0; }
}

BATTLE_VFX_EXPORT bool phlosionBattleVfxPluginCreate(
    std::uint32_t requestedAbi, cyberpunk::battle::presentation::BattleVfxPluginApi* out) noexcept {
    if (requestedAbi != cyberpunk::battle::presentation::battleVfxPluginAbi || !out)
        return false;
    auto* adapter = new (std::nothrow) BattleVfxAdapter();
    if (!adapter) return false;
    *out = {
        cyberpunk::battle::presentation::battleVfxPluginAbi,
        sizeof(cyberpunk::battle::presentation::BattleVfxPluginApi),
        adapter,
        &spawnImpact,
        &spawnBite,
        &prewarmBite,
        &stopBite,
        &step,
        &render,
        &stopAll,
        &activeCount,
        &activeBiteCount,
        &destroy,
        &spawnConfusion,
        &prewarmConfusion,
        &stopConfusion,
        &activeConfusionCount,
        &spawnMove,
        &prewarmMove,
        &stopMove,
        &activeMoveCount,
        &sampleMoveEnvironment,
        &visitMoveAudio,
    };
    return true;
}
