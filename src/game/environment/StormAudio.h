#pragma once
#include "engine/audio/AudioMixer.h"
#include <nlohmann/json.hpp>
#include <filesystem>
#include <vector>
namespace cyberpunk::environment {
std::array<float,2> stormAudioWeights(float windMetresPerSecond);
std::shared_ptr<const engine::audio::AudioClip> prepareStormAudioClip(const engine::audio::AudioClip&,bool sheltered);
class StormAudio {
public:
    StormAudio(const std::filesystem::path&,engine::audio::AudioMixer&,engine::audio::AudioMixer*);
    ~StormAudio();
    static constexpr unsigned maxVoices=10;
    void advance(double seconds,float intensity,float windSpeed,float exposure);
    nlohmann::json state()const;
    float gain()const{return gain_;}
private:
    struct Clip {std::uint32_t id;std::shared_ptr<const engine::audio::AudioClip> dry,muffled;};
    struct Voice {unsigned clip=0;double age=0;std::array<engine::audio::AudioVoiceId,2> live{},capture{};};
    struct Layer {
        std::vector<Clip> clips;
        std::array<unsigned,2> previous{99,99};
        std::uint32_t random=1;
        Voice current{},next{};
        bool started=false,crossfading=false;
    };
    void start(Layer&,Voice&);
    void play(const Clip&,Voice&);
    void stop(Voice&);
    void volume(Voice&,float,float,std::uint32_t);
    engine::audio::AudioMixer& live_;
    engine::audio::AudioMixer* capture_;
    std::array<Layer,2> layers_;
    std::array<Clip,2> accents_;
    Voice accent_{};
    bool onsetPlayed_=false,accentPlaying_=false;
    std::uint32_t accentRandom_=769;
    std::array<std::uint64_t,2> accentSelections_{};
    double seconds_=0,nextAccent_=.25;
    float gain_=0,exposure_=1;
    std::array<float,2> weights_{};
    std::uint64_t selections_=0;
};
}
