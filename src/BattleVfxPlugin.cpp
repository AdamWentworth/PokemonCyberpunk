#include "BattleVfxPlugin.h"

#include "vfx/runtime/EffectHost.h"
#include "vfx/runtime/shared/SharedAuthoredVfxBatches.h"
#include "vfx/runtime/shared/SharedAuthoredVfxSubmission.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <new>
#include <vector>

namespace {

using engine::exploration_fixture::BattleVfxFrame;
using engine::exploration_fixture::BattleVfxPluginApi;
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
    bool spawnImpact(float x, float y, float z) {
        auto state = std::make_shared<PulseState>();
        const glm::mat4 world = glm::translate(glm::mat4(1.0f), glm::vec3(x, y, z));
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
            const float t = std::clamp(state->age / effectLifetime, 0.0f, 1.0f);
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
    }

    void stopAll() {
        host_.stopAll();
        states_.clear();
    }

    std::size_t activeCount() const { return host_.activeCount(); }

private:
    EffectHost host_;
    std::vector<std::shared_ptr<PulseState>> states_;
};

bool spawnImpact(void* context, float x, float y, float z) noexcept {
    try { return static_cast<BattleVfxAdapter*>(context)->spawnImpact(x, y, z); }
    catch (...) { return false; }
}

bool step(void* context, float dt) noexcept {
    try { return static_cast<BattleVfxAdapter*>(context)->step(dt); }
    catch (...) { return false; }
}

bool render(void* context, const BattleVfxFrame* frame) noexcept {
    if (!frame) return false;
    try { static_cast<BattleVfxAdapter*>(context)->render(*frame); return true; }
    catch (...) { return false; }
}

void stopAll(void* context) noexcept {
    static_cast<BattleVfxAdapter*>(context)->stopAll();
}

std::size_t activeCount(void* context) noexcept {
    return static_cast<BattleVfxAdapter*>(context)->activeCount();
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
    if (requestedAbi != engine::exploration_fixture::battleVfxPluginAbi || !out)
        return false;
    auto* adapter = new (std::nothrow) BattleVfxAdapter();
    if (!adapter) return false;
    *out = {
        engine::exploration_fixture::battleVfxPluginAbi,
        sizeof(BattleVfxPluginApi),
        adapter,
        &spawnImpact,
        &step,
        &render,
        &stopAll,
        &activeCount,
        &destroy,
    };
    return true;
}
