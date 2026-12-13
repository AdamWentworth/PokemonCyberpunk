#pragma once

#include "engine/camera/BattleCamera.h"
#include "engine/audio/AudioMixer.h"
#include "engine/vfx/portable/PortableEffect.h"
#include "engine/vfx/portable/PortableAudio.h"
#include "engine/vfx/portable/PortableScreen.h"
#include "game/battle/presentation/BattlePokeBall.h"
#include "game/battle/BattlePlacement.h"
#include <nlohmann/json.hpp>
#include <array>
#include <filesystem>

namespace cyberpunk::battle::presentation {

// Encounter choreography belongs to the game; packages supply the ball effects.
class BattleArrival {
public:
    BattleArrival(const std::filesystem::path& evidence, const std::filesystem::path& library,
                  BattlePlacement placement = {});
    void prewarm(IRenderBackend& renderer) const;
    bool needsSnapshot() const { return !screen_->seeded(); }
    void seed(IRenderBackend& renderer) { screen_->seed(renderer); }
    void finish(IRenderBackend& renderer, int tick);
    void reset() { screen_->reset(); }
    int duration() const noexcept { return cameraStart_ + static_cast<int>(camera_.size()); }
    int transitionEnd() const noexcept { return transitionEnd_; }
    int flightTick(std::size_t actor) const { return flight_.at(actor); }
    int throwTick(std::size_t trainer) const { return throw_.at(trainer - 4); }
    float scale(std::size_t actor, double tick) const;
    float idleSeconds(std::size_t actor, double tick) const;
    engine::camera::BattleCameraPose camera(double tick, float aspect) const;
    std::size_t cameraShot(double tick) const;
    void audioAt(int tick, engine::audio::AudioMixer& mixer) const;
    struct Effects {
        std::vector<vfx::portable::Draw> enemy, player;
        bool empty() const noexcept { return enemy.empty() && player.empty(); }
    };
    Effects sampleEffects(double tick, const engine::camera::BattleCameraPose&,
                          const glm::mat4& viewProjection, int height) const;
    void render(IRenderBackend&, const Effects&, const float* viewProjection, int width, int height) const;
    void collectBalls(engine::render::gltf::scene::GltfSceneViewFamily&,double tick,
        std::vector<BattlePokeBall::Collected>&) const;
    void collectHeldBall(engine::render::gltf::scene::GltfSceneViewFamily&,std::size_t trainer,
        double tick,const glm::mat4& hand,std::vector<BattlePokeBall::Collected>&) const;
    glm::vec3 arenaTint(double tick) const;
    nlohmann::json state(double tick) const;
    const nlohmann::json& transitionClock() const { return transition_; }

private:
    BattlePlacement placement_;
    std::vector<std::array<float,7>> camera_;
    std::vector<int> cameraCuts_;
    std::array<int,4> flight_{};
    std::array<int,2> throw_{};
    int cameraStart_ = 0, transitionEnd_ = 0;
    nlohmann::json transition_;
    BattlePokeBall balls_;
    vfx::portable::PortableEffect enemy_, player_;
    struct Cue { int tick; vfx::portable::AudioCue audio; };
    std::vector<Cue> cues_;
    std::unique_ptr<vfx::portable::PortableScreen> screen_;
};
}
