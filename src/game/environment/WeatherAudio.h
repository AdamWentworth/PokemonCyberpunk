#pragma once
#include "engine/audio/SdlAudioOutput.h"
#include "engine/render/WorldEnvironmentLighting.h"
#include "game/environment/RainPresets.h"
#include <nlohmann/json.hpp>
#include <fstream>

namespace cyberpunk::environment {
// One host-owned ambience layer, retained across field/battle/indoor transitions.
class WeatherAudio {
public:
    explicit WeatherAudio(bool outputRequested);
    ~WeatherAudio();
    void advance(double seconds,const engine::render::WorldEnvironmentLighting&,float shelter,bool active,
        const RainAudioSettings& = {});
    void suspend();
    void reset();
    nlohmann::json state() const;
private:
    void voices();
    void capture(std::size_t frames);
    engine::audio::AudioMixer mixer_;
    engine::audio::SdlAudioOutput output_{mixer_};
    std::array<std::shared_ptr<const engine::audio::AudioClip>,5> clips_;
    std::array<engine::audio::AudioVoiceId,5> voices_{};
    // Review PCM follows simulation exactly; device playback may read ahead 125 ms.
    std::unique_ptr<engine::audio::AudioMixer> captureMixer_;
    std::array<engine::audio::AudioVoiceId,5> captureVoices_{};
    std::vector<float> captureBlock_;
    std::ofstream capture_;
    std::uint64_t frames_=0, capturedFrames_=0;
    double sampleRemainder_=0;
    float shelter_=0,rainGain_=0,muffledGain_=0,windGain_=0,washGain_=0,muffledWashGain_=0,peak_=0;
    bool requested_=false, attempted_=false, active_=false;
};
} // namespace cyberpunk::environment
