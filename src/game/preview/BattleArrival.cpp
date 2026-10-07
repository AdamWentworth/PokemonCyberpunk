#include "BattleArrival.h"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace cyberpunk::preview {
BattleArrival::BattleArrival(const std::filesystem::path& evidence,
                             const std::filesystem::path& library)
    : enemy_(library / "effects/colosseum/pokemon-sendout/poke-ball/double-enemy-native.vfx.json"),
      player_(library / "effects/colosseum/pokemon-sendout/poke-ball/double-player-native.vfx.json"),
      recall_(library / "effects/colosseum/pokemon-recall/poke-ball/recall.vfx.json"),
      recallAudio_(vfx::portable::loadAudio(library / "effects/colosseum/pokemon-recall/poke-ball/recall.vfx.json")) {
    std::ifstream stream(evidence);
    const auto data = nlohmann::json::parse(stream);
    if (data.at("schema") != "cyberpunk.battle-opening/v1" || data.at("cameraTicksPerSecond") != 60)
        throw std::runtime_error("Unsupported battle opening evidence");
    camera_ = data.at("camera").get<decltype(camera_)>();
    cameraCuts_ = data.at("cameraCuts").get<decltype(cameraCuts_)>();
    transition_ = data.at("transition");
    const auto updates = transition_.at("updateTicks").get<std::vector<int>>();
    const int hold = transition_.at("holdUpdates").get<int>();
    if (camera_.empty() || hold <= 0 || static_cast<std::size_t>(hold) >= updates.size())
        throw std::runtime_error("Incomplete battle opening evidence");
    transitionEnd_ = updates.back();
    cameraStart_ = updates[static_cast<std::size_t>(hold-1)];
    auto screen=vfxlibrary::loadScreenEffect(library / "effects/colosseum/battle-entry/expanding-mask.screen.json");
    screen.updateTicks=updates;screen.holdUpdates=hold;screen.revealUpdates=transition_.at("revealUpdates");
    cues_.push_back({0,{0,vfx::portable::loadPcmWav(screen.audio)}});
    screen_=std::make_unique<vfx::portable::PortableScreen>(std::move(screen));
    const int firstDraw = data.at("cameraFirstDraw");
    flight_ = data.at("ballFlightDraws").get<decltype(flight_)>();
    throw_ = data.at("trainerThrowDraws").get<decltype(throw_)>();
    for (auto& tick : flight_) tick += cameraStart_ - firstDraw;
    for (auto& tick : throw_) tick += cameraStart_ - firstDraw;
    for (const auto& sample : camera_) {
        for (float value : sample) if (!std::isfinite(value))
            throw std::runtime_error("Non-finite battle opening camera");
        if (sample[6] <= 0 || sample[6] >= 179)
            throw std::runtime_error("Invalid battle opening lens");
    }
    auto addAudio = [&](const std::filesystem::path& manifest, int start, bool firstOnly=false) {
        const auto audio = vfx::portable::loadAudio(manifest);
        for (const auto& cue : audio) {
            if (firstOnly && cue.startMs != 0) continue;
            cues_.push_back({start + static_cast<int>(std::lround(cue.startMs * .06)), cue});
        }
    };
    const auto root = library / "effects/colosseum/pokemon-sendout";
    addAudio(root / "poke-ball/double-enemy-native.vfx.json", flight_[2]);
    addAudio(root / "poke-ball/double-player-native.vfx.json", flight_[0]);
    addAudio(root / "trainer-throw/player-sendout.vfx.json", throw_[0], true);
    auto held=vfxlibrary::load(root / "trainer-throw/trainer.vfx.json");
    std::erase_if(held.meshes,[](const auto& mesh){return !mesh.id.starts_with("trainer/trainer-04/");});
    if(held.meshes.size()!=2)throw std::runtime_error("Missing recovered held-ball passes");
    held.materials.clear();held.frames.clear();held.cardSpans.clear();held.cardStyles.clear();held.bursts.clear();held.audio.clear();
    heldPlayer_=std::make_unique<vfx::portable::PortableEffect>(held);
    glm::vec3 low(1000),high(-1000);
    for(const auto& v:held.meshes.front().vertices){const glm::vec3 p(v[0],v[1],v[2]);low=glm::min(low,p);high=glm::max(high,p);}
    const auto center=(low+high)*.5f;
    for(auto& mesh:held.meshes) {
        for(auto& vertex:mesh.vertices) for(std::size_t i=0;i<3;++i)vertex[i]-=center[static_cast<int>(i)];
        mesh.vertexFrames.clear();mesh.visibilityFrames.clear();
    }
    heldProp_=std::make_unique<vfx::portable::PortableEffect>(std::move(held));
}

void BattleArrival::finish(IRenderBackend& renderer,int tick) {
    if(!screen_->seeded()) {screen_->seed(renderer);return;}
    if(tick<=transitionEnd_)screen_->compose(renderer,tick);
    else renderer.endWorldSceneColorPass();
}

float BattleArrival::scale(std::size_t actor, double tick) const {
    if (actor >= 4) return 1;
    const auto age = std::clamp((tick - flight_[actor] - 50.0) / 22.0, 0.0, 1.0);
    return static_cast<float>(age * age * (3.0 - 2.0 * age));
}

float BattleArrival::idleSeconds(std::size_t actor, double tick) const {
    return static_cast<float>((16.0 + std::max(0.0, tick-flight_.at(actor)-50.0)*.5)/30.0);
}

engine::camera::BattleCameraPose BattleArrival::camera(double tick, float aspect) const {
    const double frame = std::clamp(tick-cameraStart_, 0.0, double(camera_.size()-1));
    const auto first = static_cast<std::size_t>(frame);
    auto second = std::min(first+1, camera_.size()-1);
    // Cuts are discontinuities, never a one-frame flight through the arena.
    if (std::binary_search(cameraCuts_.begin(), cameraCuts_.end(), static_cast<int>(second))) second=first;
    const float alpha = static_cast<float>(frame-first);
    std::array<float,7> sample{};
    for (std::size_t i=0;i<sample.size();++i) sample[i]=std::lerp(camera_[first][i],camera_[second][i],alpha);
    engine::camera::BattleCameraPose pose;
    pose.position=glm::vec3(sample[0],sample[1],sample[2])*.1f;
    pose.lookTarget=glm::vec3(sample[3],sample[4],sample[5])*.1f;
    pose.forward=glm::normalize(pose.lookTarget-pose.position);
    pose.right=glm::normalize(glm::cross(pose.forward,glm::vec3(0,1,0)));
    pose.up=glm::normalize(glm::cross(pose.right,pose.forward));
    pose.distance=glm::length(pose.lookTarget-pose.position);
    pose.aspectRatio=aspect; pose.verticalFovDegrees=sample[6];
    pose.nearPlane=.01f; pose.farPlane=3276.8f;
    return pose;
}

void BattleArrival::audioAt(int tick, engine::audio::AudioMixer& mixer) const {
    for (const auto& cue : cues_) if (cue.tick==tick) {
        engine::audio::AudioVoiceId voice=0; std::string error;
        if (!mixer.play(cue.audio.clip,{},voice,&error)) throw std::runtime_error(error);
    }
}

void BattleArrival::render(IRenderBackend& renderer, double tick,
    const engine::camera::BattleCameraPose& camera, const float* vp, int width, int height) const {
    const auto draw = [&](const vfx::portable::PortableEffect& effect,int start,float x) {
        const auto ms=static_cast<std::int64_t>(std::llround((tick-start)*1000.0/60.0));
        if (ms < 0 || ms >= effect.effect().durationMs) return;
        effect.render(renderer,ms,glm::translate(glm::mat4(1),glm::vec3(x,0,0)),
            camera.right,camera.up,vp,width,height);
    };
    draw(enemy_,flight_[2],3.5f); draw(player_,flight_[0],-3.5f);
}

void BattleArrival::renderHeldBall(IRenderBackend& renderer,std::size_t trainer,double tick,
    const glm::mat4& hand,const engine::camera::BattleCameraPose& camera,const float* vp,int width,int height) const {
    const double age=tick-throwTick(trainer);
    if(age<0 || tick>=flight_[trainer==4?0:2])return;
    if(trainer==4) heldPlayer_->render(renderer,static_cast<std::int64_t>(std::llround(age*1000.0/60.0)),
        glm::translate(glm::mat4(1),glm::vec3(-5.6875f,0,0)),camera.right,camera.up,vp,width,height);
    else heldProp_->render(renderer,0,hand,camera.right,camera.up,vp,width,height);
}

glm::vec3 BattleArrival::arenaTint(double tick) const {
    double strength=0;
    for(int flight:flight_) {
        const double age=tick-flight;
        const double rise=std::clamp((age-28.0)/12.0,0.0,1.0);
        const double fall=std::clamp((196.0-age)/46.0,0.0,1.0);
        strength=std::max(strength,rise*fall);
    }
    // Host lighting adaptation, fitted to the captured release shots. The
    // library intentionally supplies particles independently of scene lighting.
    return glm::mix(glm::vec3(1),glm::vec3(.30f,.36f,.55f),static_cast<float>(strength));
}

nlohmann::json BattleArrival::state(double tick) const {
    auto actors=nlohmann::json::array();
    for (std::size_t i=0;i<4;++i) {
        const double age=tick-flight_[i];
        actors.push_back({{"slot",i},{"launch_tick",flight_[i]},
            {"phase",age<0?"waiting":age<28?"flight":age<50?"opening":age<72?"emerging":"settled"},
            {"scale",scale(i,tick)},{"visible",scale(i,tick)>0}});
    }
    return {{"active",tick<duration()},{"tick",tick},{"duration_ticks",duration()},
        {"transition_end",transitionEnd_},{"camera_start",cameraStart_},{"actors",actors},
        {"arena_tint",{arenaTint(tick).x,arenaTint(tick).y,arenaTint(tick).z}},
        {"held_balls",{tick>=throw_[0] && tick<flight_[0],tick>=throw_[1] && tick<flight_[2]}},
        {"evidence","accepted-opening/2026-10-07"}};
}

float BattleArrival::recallScale(double tick) {
    // Game-authored model envelope; the native IN package contains the effect,
    // not the creature's shrink controller. Finish before its closing cue.
    const auto t=std::clamp((tick-12.0)/48.0,0.0,1.0);
    return static_cast<float>(1.0-t*t*(3.0-2.0*t));
}

void BattleArrival::recallAudioAt(int tick,engine::audio::AudioMixer& mixer) const {
    for(const auto& cue:recallAudio_) if(tick==static_cast<int>(std::lround(cue.startMs*.06))) {
        engine::audio::AudioVoiceId voice=0;std::string error;
        if(!mixer.play(cue.clip,{},voice,&error))throw std::runtime_error(error);
    }
}

void BattleArrival::renderRecall(IRenderBackend& renderer,double tick,
    const std::array<glm::vec3,2>& positions,const std::array<bool,2>& visible,
    const engine::camera::BattleCameraPose& camera,const float* vp,int width,int height) const {
    const auto ms=static_cast<std::int64_t>(std::llround(tick*1000.0/60.0));
    for(std::size_t i=0;i<2;++i)if(visible[i])
        recall_.render(renderer,ms,glm::translate(glm::mat4(1),positions[i]),
            camera.right,camera.up,vp,width,height);
}
}
