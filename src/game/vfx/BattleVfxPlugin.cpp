#include "BattleVfxPlugin.h"

#include "engine/core/Environment.h"
#include "vfx/runtime/EffectHost.h"
#include "vfx/runtime/shared/SharedAuthoredVfxBatches.h"
#include "vfx/runtime/shared/SharedAuthoredVfxSubmission.h"
#include "vfx/portable/PortableEffect.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <memory>
#include <new>
#include <iostream>
#include <vector>

namespace {

using cyberpunk::preview::BattleVfxFrame;
using cyberpunk::preview::BattleVfxPluginApi;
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
    bool confusion = false;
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
        return loadBiteEffect(0) && loadBiteEffect(1);
    }

    bool prewarmConfusion() {
        return loadConfusionEffect(0) && loadConfusionEffect(1);
    }

    bool spawnBite(int phase, float x, float y, float z,
                   float yawRadians, float scale) {
        return spawnPortable(false, phase, x, y, z, yawRadians, scale);
    }

    bool spawnConfusion(int phase, float x, float y, float z,
                        float yawRadians, float scale) {
        return spawnPortable(true, phase, x, y, z, yawRadians, scale);
    }

    bool spawnPortable(bool confusion, int phase, float x, float y, float z,
                       float yawRadians, float scale) {
        if (phase < 0 || phase >= 2) return false;
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
            !std::isfinite(yawRadians) || !std::isfinite(scale) || scale <= 0.0f)
            return false;
        if (!(confusion ? loadConfusionEffect(phase) : loadBiteEffect(phase))) return false;
        const auto& effect = confusion ? confusionEffects_[static_cast<std::size_t>(phase)]
                                       : biteEffects_[static_cast<std::size_t>(phase)];
        auto state = std::make_shared<PortableState>();
        state->effect = effect;
        state->phase = phase;
        state->confusion = confusion;
        const glm::mat4 world =
            glm::translate(glm::mat4(1.0f), glm::vec3(x, y, z)) *
            glm::rotate(glm::mat4(1.0f), yawRadians, glm::vec3(0.0f, 1.0f, 0.0f)) *
            glm::scale(glm::mat4(1.0f), glm::vec3(scale));
        state->world = world;
        portableStates_.push_back(state);
        vfx::runtime::EffectId id = 0;
        if (!host_.spawn(std::make_unique<HostedPortable>(state), world,
                effect->effect().durationMs / 1000.0f, id)) {
            portableStates_.pop_back();
            return false;
        }
        state->id = id;
        return true;
    }

    bool stopBite(int phase) {
        return stopPortable(false, phase);
    }

    bool stopConfusion(int phase) {
        return stopPortable(true, phase);
    }

    bool stopPortable(bool confusion, int phase) {
        if (phase < 0 || phase >= 2) return false;
        for (const auto& state : portableStates_)
            if (state->confusion == confusion && state->phase == phase && state->active && !host_.stop(state->id))
                return false;
        std::erase_if(portableStates_,
            [confusion, phase](const auto& state) { return state->confusion == confusion && state->phase == phase; });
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

    void render(const BattleVfxFrame& frame) const {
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
            state->effect->render(*frame.renderer,
                static_cast<std::int64_t>(state->age * 1000.0f +
                    frame.presentationRemainderSeconds * 1000.0), state->world,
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
        return activePortableCount(false, phase);
    }

    std::size_t activeConfusionCount(int phase) const {
        return activePortableCount(true, phase);
    }

    std::size_t activePortableCount(bool confusion, int phase) const {
        return std::count_if(portableStates_.begin(), portableStates_.end(),
            [confusion, phase](const auto& state) { return state->confusion == confusion && state->phase == phase && state->active; });
    }

private:
    bool loadBiteEffect(int phase) {
        auto& effect = biteEffects_[static_cast<std::size_t>(phase)];
        if (effect) return true;
        const auto root = engine::env::get("PHLOSION_VFX_LIBRARY_ROOT");
        if (!root || root->empty()) return false;
        const char* name = phase == 0 ? "attack.vfx.json" : "damage.vfx.json";
        effect = std::make_shared<vfx::portable::PortableEffect>(
            std::filesystem::path(*root) / "effects/colosseum/bite" / name);
        return true;
    }

    bool loadConfusionEffect(int phase) {
        auto& effect = confusionEffects_[static_cast<std::size_t>(phase)];
        if (effect) return true;
        const auto root = engine::env::get("PHLOSION_VFX_LIBRARY_ROOT");
        if (!root || root->empty()) return false;
        const char* name = phase == 0 ? "attack-3d.vfx.json" : "damage.vfx.json";
        effect = std::make_shared<vfx::portable::PortableEffect>(
            std::filesystem::path(*root) / "effects/colosseum/confusion" / name);
        return true;
    }

    EffectHost host_;
    std::vector<std::shared_ptr<PulseState>> states_;
    std::array<std::shared_ptr<vfx::portable::PortableEffect>, 2> biteEffects_{};
    std::array<std::shared_ptr<vfx::portable::PortableEffect>, 2> confusionEffects_{};
    std::vector<std::shared_ptr<PortableState>> portableStates_;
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

bool render(void* context, const BattleVfxFrame* frame) noexcept {
    if (!context || !frame || !std::isfinite(frame->presentationRemainderSeconds) ||
        frame->presentationRemainderSeconds < 0.0 ||
        frame->presentationRemainderSeconds > 1.0 / 60.0) return false;
    try { static_cast<BattleVfxAdapter*>(context)->render(*frame); return true; }
    catch (...) { return false; }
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

void destroy(void* context) noexcept { delete static_cast<BattleVfxAdapter*>(context); }

} // namespace

#if defined(_WIN32)
#define BATTLE_VFX_EXPORT extern "C" __declspec(dllexport)
#else
#define BATTLE_VFX_EXPORT extern "C" __attribute__((visibility("default")))
#endif

BATTLE_VFX_EXPORT bool phlosionBattleVfxPluginCreate(
    std::uint32_t requestedAbi, BattleVfxPluginApi* out) noexcept {
    if (requestedAbi != cyberpunk::preview::battleVfxPluginAbi || !out)
        return false;
    auto* adapter = new (std::nothrow) BattleVfxAdapter();
    if (!adapter) return false;
    *out = {
        cyberpunk::preview::battleVfxPluginAbi,
        sizeof(BattleVfxPluginApi),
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
    };
    return true;
}
