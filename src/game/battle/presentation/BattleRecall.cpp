#include "game/battle/presentation/BattleRecall.h"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <fstream>

namespace cyberpunk::battle::presentation {
BattleRecall::BattleRecall(const std::filesystem::path& library)
    : effect_(library / "effects/colosseum/pokemon-recall/poke-ball/recall.vfx.json"),
      audio_(vfx::portable::loadAudio(effect_.effect())),
      faintVisuals_(nlohmann::json::parse(std::ifstream(library /
          "effects/colosseum/pokemon-recall/poke-ball/faint.json"))) {}

float BattleRecall::scale(double tick) {
    // The native IN package supplies the particles; the game owns model shrink.
    const auto t = std::clamp((tick - 12.0) / 48.0, 0.0, 1.0);
    return static_cast<float>(1.0 - t * t * (3.0 - 2.0 * t));
}

void BattleRecall::audioAt(int tick, engine::audio::AudioMixer& mixer) const {
    if (tick < 0 || tick >= durationTicks) return;
    for (const auto& cue : audio_)
        if (tick == static_cast<int>(std::lround(cue.startMs * .06))) {
            engine::audio::AudioVoiceId voice = 0;
            std::string error;
            if (!mixer.play(cue.clip, {}, voice, &error)) throw std::runtime_error(error);
        }
}

void BattleRecall::faintAudioAt(std::size_t slot,int tick,const battle::FaintPresentation* plan,
    engine::audio::AudioMixer& mixer,bool sharedCue) {
    auto& voices=faintVoices_.at(slot);
    if(!plan) { if(!sharedCue) audioAt(tick,mixer); return; }
    if(tick<0 || tick>=plan->complete-plan->recallStart) {
        for(auto& voice:voices) { if(voice) mixer.stop(voice);voice=0; }
        return;
    }
    if(sharedCue) return;
    if(audio_.size()!=2) throw std::runtime_error("Faint recall needs two qualified audio cues");
    for(std::size_t i=0;i<2;++i) if(tick==plan->sounds[i]-plan->recallStart) {
        std::string error;
        if(!mixer.play(audio_[i].clip,{},voices[i],&error)) throw std::runtime_error(error);
    }
}

void BattleRecall::render(IRenderBackend& renderer, double tick, glm::vec3 position,
    const engine::camera::BattleCameraPose& camera, const float* vp, int width, int height) const {
    if (tick < 0 || tick >= durationTicks) return;
    effect_.render(renderer, static_cast<std::int64_t>(std::llround(tick * 1000.0 / 60.0)),
        glm::translate(glm::mat4(1), position), camera.right, camera.up, vp, width, height);
}
void BattleRecall::renderFaint(IRenderBackend& renderer,double tick,const glm::mat4& attachment,
    const battle::FaintPresentation& plan,const engine::camera::BattleCameraPose& camera,
    const float* vp,int width,int height) const {
    if(tick<0 || tick>=plan.complete-plan.recallStart)return;
    effect_.render(renderer,static_cast<std::int64_t>(std::llround(tick*1000.0/60.0)),
        attachment,camera.right,camera.up,vp,width,height);
}

}
