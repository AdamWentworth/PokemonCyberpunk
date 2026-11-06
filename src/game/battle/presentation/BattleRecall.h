#pragma once
#include "engine/camera/BattleCamera.h"
#include "engine/audio/AudioMixer.h"
#include "engine/vfx/portable/PortableEffect.h"
#include "engine/vfx/portable/PortableAudio.h"

namespace cyberpunk::battle::presentation {

// One prepared recall package serves individual KOs and the battle departure.
class BattleRecall {
public:
    explicit BattleRecall(const std::filesystem::path& library);
    static constexpr int durationTicks = 210;
    static float scale(double tick);
    void prewarm(IRenderBackend& renderer) const { effect_.prewarm(renderer); }
    void audioAt(int tick, engine::audio::AudioMixer&) const;
    void render(IRenderBackend&, double tick, glm::vec3 position,
        const engine::camera::BattleCameraPose&, const float* viewProjection,
        int width, int height) const;
private:
    vfx::portable::PortableEffect effect_;
    std::vector<vfx::portable::AudioCue> audio_;
};
}
