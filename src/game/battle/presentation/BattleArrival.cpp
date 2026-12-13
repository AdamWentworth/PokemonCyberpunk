#include "game/battle/presentation/BattleArrival.h"
#include "game/battle/presentation/BattlePerformance.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace cyberpunk::battle::presentation {
namespace {
vfxlibrary::Effect timedLoad(const std::filesystem::path& path) {
    const auto name=path.filename().string();
    BattlePerformance trace(name);
    return vfxlibrary::load(path);
}
}

BattleArrival::BattleArrival(const std::filesystem::path& evidence,
                             const std::filesystem::path& library, BattlePlacement placement)
    : placement_(placement), balls_(evidence.parent_path().parent_path()/"assets/battle_pokeball.json"),
      enemy_(balls_.replace(timedLoad(library / "effects/colosseum/pokemon-sendout/poke-ball/double-enemy-native.vfx.json"),1)),
      player_(balls_.replace(timedLoad(library / "effects/colosseum/pokemon-sendout/poke-ball/double-player-native.vfx.json"),0)) {
    std::ifstream stream(evidence);
    const auto data = nlohmann::json::parse(stream);
    if (data.at("schema") != "cyberpunk.battle-opening/v1" || data.at("cameraTicksPerSecond") != 60)
        throw std::runtime_error("Unsupported battle opening evidence");
    camera_ = data.at("camera").get<decltype(camera_)>();
    cameraCuts_ = data.at("cameraCuts").get<decltype(cameraCuts_)>();
    const auto cameraEnd=data.value("cameraEnd",camera_.size());
    if(cameraEnd==0 || cameraEnd>camera_.size())
        throw std::runtime_error("Invalid battle opening camera endpoint");
    // Raw capture includes the beginning of the following routine. Its owner
    // starts that routine at handoff; playing the fragment here adds a stray cut.
    camera_.resize(cameraEnd);
    std::erase_if(cameraCuts_,[&](int cut){return cut>=static_cast<int>(cameraEnd);});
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
    auto addAudio = [&](const std::vector<vfx::portable::AudioCue>& audio, int start, bool firstOnly=false) {
        for (const auto& cue : audio) {
            if (firstOnly && cue.startMs != 0) continue;
            cues_.push_back({start + static_cast<int>(std::lround(cue.startMs * .06)), cue});
        }
    };
    const auto root = library / "effects/colosseum/pokemon-sendout";
    addAudio(vfx::portable::loadAudio(enemy_.effect()), flight_[2]);
    addAudio(vfx::portable::loadAudio(player_.effect()), flight_[0]);
    {
        BattlePerformance trace("load-arrival-throw-audio");
        addAudio(vfx::portable::loadAudio(root / "trainer-throw/player-sendout.vfx.json"), throw_[0], true);
    }
    balls_.replace(timedLoad(root / "trainer-throw/trainer.vfx.json"),2);
}

void BattleArrival::prewarm(IRenderBackend& renderer) const {
    enemy_.prewarm(renderer); player_.prewarm(renderer);
    balls_.prewarm(renderer);
}

void BattleArrival::finish(IRenderBackend& renderer,int tick) {
    BattlePerformance trace("screen-feedback", tick);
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

std::size_t BattleArrival::cameraShot(double tick) const {
    const int frame=static_cast<int>(std::clamp(tick-cameraStart_,0.0,double(camera_.size()-1)));
    return std::upper_bound(cameraCuts_.begin(),cameraCuts_.end(),frame)-cameraCuts_.begin();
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
    pose.position=placement_.point(glm::vec3(sample[0],sample[1],sample[2])*.1f);
    pose.lookTarget=placement_.point(glm::vec3(sample[3],sample[4],sample[5])*.1f);
    pose.forward=glm::normalize(pose.lookTarget-pose.position);
    if(placement_.playerAtNorth) pose.yawRadians=std::atan2(-pose.forward.x,-pose.forward.z);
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

BattleArrival::Effects BattleArrival::sampleEffects(double tick,
    const engine::camera::BattleCameraPose& camera, const glm::mat4& vp, int height) const {
    const auto sample = [&](const vfx::portable::PortableEffect& effect, int start, float x) {
        const auto ms=static_cast<std::int64_t>(std::llround((tick-start)*1000.0/60.0));
        const auto world=placement_.transform({x,0,0});
        auto draws=effect.sample(ms,world,camera.right,camera.up,glm::value_ptr(vp),height);
        std::erase_if(draws,[&](const auto& draw) { return draw.outsideView(vp); });
        return draws;
    };
    return {sample(enemy_,flight_[2],3.5f), sample(player_,flight_[0],-3.5f)};
}

void BattleArrival::render(IRenderBackend& renderer, const Effects& effects,
    const float* vp, int width, int height) const {
    enemy_.renderSample(renderer,effects.enemy,vp,width,height);
    player_.renderSample(renderer,effects.player,vp,width,height);
}

void BattleArrival::collectBalls(engine::render::gltf::scene::GltfSceneViewFamily& family,
    double tick,std::vector<BattlePokeBall::Collected>& result) const {
    const auto collect=[&](const auto& effect,int start,float x,std::size_t group) {
        const auto ms=static_cast<std::int64_t>(std::llround((tick-start)*1000.0/60.0));
        if(ms<0 || ms>=effect.effect().durationMs)return;
        balls_.collect(family,group,ms,placement_.transform({x,0,0}),
            64+group*2,result);
    };
    collect(enemy_,flight_[2],3.5f,1);collect(player_,flight_[0],-3.5f,0);
}

void BattleArrival::collectHeldBall(engine::render::gltf::scene::GltfSceneViewFamily& family,
    std::size_t trainer,double tick,const glm::mat4& hand,
    std::vector<BattlePokeBall::Collected>& result) const {
    const double age=tick-throwTick(trainer);
    if(age<0 || tick>=flight_[trainer==4?0:2])return;
    if(trainer==4)balls_.collect(family,2,static_cast<std::int64_t>(std::llround(age*1000.0/60.0)),
        placement_.transform({-5.6875f,0,0}),68,result);
    else balls_.collect(family,2,0,hand,69,result,true);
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
        {"ball_model",{{"source","scarlet-violet"},{"identity",balls_.model().sourceIdentity},
            {"vertices",balls_.model().stats.vertexCount},{"triangles",balls_.model().stats.indexCount/3},
            {"surface_maps",4}}},
        {"evidence","accepted-opening/2026-10-07"}};
}

}
