#pragma once
#include "engine/camera/BattleCamera.h"
#include "game/battle/BattleFaintTiming.h"
#include "game/battle/presentation/BattleFaintVisuals.h"
#include "engine/audio/AudioMixer.h"
#include "engine/vfx/portable/PortableEffect.h"
#include "engine/vfx/portable/PortableAudio.h"

namespace cyberpunk::battle::presentation {

// Shared ingredients with separate DOWNIN color, pose attachment and lifetime.
class BattleRecall {
public:
    explicit BattleRecall(const std::filesystem::path& library);
    static constexpr int durationTicks = 210;
    static float scale(double tick);
    void reset() { faintVoices_={}; }
    void faintAudioAt(std::size_t slot, int tick, const battle::FaintPresentation*,
                      engine::audio::AudioMixer&, bool sharedCue=false);
    void prewarm(IRenderBackend& renderer) const { effect_.prewarm(renderer); }
    FaintVisualState faintVisual(double age,const battle::FaintPresentation* plan) const {
        return faintVisuals_.at(age,plan);
    }
    void renderFaint(IRenderBackend&,double tick,const glm::mat4& attachment,
        const battle::FaintPresentation&,const engine::camera::BattleCameraPose&,
        const float* viewProjection,int width,int height) const;
    void audioAt(int tick, engine::audio::AudioMixer&) const;
    void render(IRenderBackend&, double tick, const glm::mat4& placement,
        const engine::camera::BattleCameraPose&, const float* viewProjection,
        int width, int height) const;
private:
    vfx::portable::PortableEffect effect_;
    std::vector<vfx::portable::AudioCue> audio_;
    BattleFaintVisuals faintVisuals_;
    std::array<std::array<engine::audio::AudioVoiceId,2>,4> faintVoices_{};
};
}
