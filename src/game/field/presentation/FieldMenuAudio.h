#pragma once
#include "engine/audio/AudioMixer.h"
#include "engine/audio/SdlAudioOutput.h"
#include <nlohmann/json.hpp>
#include <unordered_map>

namespace cyberpunk::field::presentation {
class FieldMenuAudio {
public:
    void tick(const std::vector<std::string>& cues);
    void suspend();
    nlohmann::json state() const;
private:
    void load();
    engine::audio::AudioMixer mixer_;
    engine::audio::SdlAudioOutput output_{mixer_};
    std::unordered_map<std::string, std::shared_ptr<const engine::audio::AudioClip>> clips_;
    nlohmann::json counts_ = nlohmann::json::object();
    float peak_ = 0;
    bool requested_ = false, deviceOpened_ = false;
};
}
