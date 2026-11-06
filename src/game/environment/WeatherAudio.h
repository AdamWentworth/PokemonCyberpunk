#pragma once
#include "engine/audio/SdlAudioOutput.h"
#include "engine/render/WorldEnvironmentLighting.h"
#include "game/environment/RainPresets.h"
#include "game/environment/RainSelection.h"
#include "game/environment/WeatherAcoustics.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include "game/environment/StormAudio.h"

namespace cyberpunk::environment {
// One host-owned ambience layer, retained across field/battle/indoor transitions.
class WeatherAudio {
public:
    explicit WeatherAudio(bool outputRequested, WeatherAudioStyle style=configuredWeatherAudioStyle());
    ~WeatherAudio();
    void advance(double seconds,const engine::render::WorldEnvironmentLighting&,float shelter,bool active,
        const RainAudioSettings& = {},const WeatherAudioFrame& = {});
    void suspend();
    void reset();
    nlohmann::json state() const;
private:
    void voices();
    void capture(std::size_t frames);
    void advanceCp2077(double seconds,const engine::render::WorldEnvironmentLighting&,float shelter);
    void locals(double seconds,float rain,const RainAudioSettings&,const WeatherAudioFrame&,std::uint32_t fadeFrames);
    engine::audio::AudioMixer mixer_;
    engine::audio::SdlAudioOutput output_{mixer_,engine::audio::AudioQueueMode::Generated};
    std::array<std::shared_ptr<const engine::audio::AudioClip>,7> clips_;
    std::array<engine::audio::AudioVoiceId,7> voices_{};
    std::array<float,3> profileGains_{},muffledProfileGains_{};
    std::array<std::shared_ptr<const engine::audio::AudioClip>,4> localClips_;
    std::array<engine::audio::AudioVoiceId,4> localVoices_{},captureLocalVoices_{};
    std::array<RainSoundSource,4> localSources_{};
    std::array<float,4> localGains_{};
    glm::vec3 listenerPosition_{},listenerRight_{1,0,0};
    float localExposure_=1;
    // Both playback and review consume the same simulation-sized audio blocks.
    std::unique_ptr<engine::audio::AudioMixer> captureMixer_;
    std::array<engine::audio::AudioVoiceId,7> captureVoices_{};
    std::vector<float> captureBlock_;
    std::ofstream capture_;
    std::uint64_t frames_=0, capturedFrames_=0;
    double sampleRemainder_=0;
    float shelter_=0,rainGain_=0,muffledGain_=0,windGain_=0,washGain_=0,muffledWashGain_=0,peak_=0;
    bool requested_=false, attempted_=false, active_=false;
    bool localEnabled_=true;
    bool cp2077_=false;
    std::unique_ptr<StormAudio> stormAudio_;
};
} // namespace cyberpunk::environment
