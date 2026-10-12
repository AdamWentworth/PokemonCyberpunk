#include "game/environment/WeatherAudio.h"
#include "engine/core/Environment.h"
#include "engine/vfx/portable/PortableAudio.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace cyberpunk::environment {
namespace {
constexpr std::size_t loopFrames=engine::audio::sampleRate*10, overlap=4800;
constexpr float recordingMasterGain=4;
void check(bool ok,const std::string& error) { if (!ok) throw std::runtime_error(error); }
std::shared_ptr<const engine::audio::AudioClip> makeWindClip() {
    std::vector<float> samples((loopFrames+overlap)*2);
    std::array<float,2> low{},slow{};
    std::uint32_t seed=891u;
    for (std::size_t frame=0;frame<loopFrames+overlap+48000;++frame) for (int channel=0;channel<2;++channel) {
        seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
        const float noise=static_cast<float>(seed&65535u)/32768.f-1;
        low[channel]+=(noise-low[channel])*.012f;
        slow[channel]+=(low[channel]-slow[channel])*.002f;
        const float time=static_cast<float>(frame-std::min<std::size_t>(frame,48000))/engine::audio::sampleRate;
        const float gust=.65f+.25f*std::sin(time*1.2566370614f)+.1f*std::sin(time*3.7699111843f);
        if (frame>=48000) samples[(frame-48000)*2+channel]=(low[channel]-slow[channel])*.75f*gust;
    }
    for (std::size_t i=0;i<overlap;++i) for (int c=0;c<2;++c) {
        const float t=static_cast<float>(i)/overlap;
        samples[i*2+c]=samples[i*2+c]*t+samples[(loopFrames+i)*2+c]*(1-t);
    }
    samples.resize(loopFrames*2);
    std::shared_ptr<const engine::audio::AudioClip> clip;std::string error;
    check(engine::audio::AudioClip::create(engine::audio::sampleRate,2,samples,clip,&error),error);
    return clip;
}
std::shared_ptr<const engine::audio::AudioClip> muffled(const engine::audio::AudioClip& source) {
    auto samples=std::vector<float>(source.samples().begin(),source.samples().end());
    std::array<float,2> low{};
    // Prime the low-pass from the loop tail, retaining the outdoor loop's phase.
    for (std::size_t i=samples.size()-9600;i<samples.size();++i) low[i%2]+=(samples[i]-low[i%2])*.035f;
    for (std::size_t i=0;i<samples.size();++i) {low[i%2]+=(samples[i]-low[i%2])*.035f;samples[i]=low[i%2];}
    std::shared_ptr<const engine::audio::AudioClip> clip;std::string error;
    check(engine::audio::AudioClip::create(engine::audio::sampleRate,2,samples,clip,&error),error);return clip;
}
std::shared_ptr<const engine::audio::AudioClip> mastered(const engine::audio::AudioClip& source) {
    auto samples=std::vector<float>(source.samples().begin(),source.samples().end());
    for (auto& value : samples) value*=recordingMasterGain;
    std::shared_ptr<const engine::audio::AudioClip> clip;std::string error;
    check(engine::audio::AudioClip::create(engine::audio::sampleRate,2,samples,clip,&error),error);
    return clip;
}
void put(std::ostream& out,std::uint32_t v,int bytes) { for (int i=0;i<bytes;++i) out.put(static_cast<char>(v>>(i*8))); }
void header(std::ostream& out,std::uint32_t frames) {
    out.seekp(0);out.write("RIFF",4);put(out,36+frames*4,4);out.write("WAVEfmt ",8);
    put(out,16,4);put(out,1,2);put(out,2,2);put(out,48000,4);put(out,192000,4);put(out,4,2);put(out,16,2);
    out.write("data",4);put(out,frames*4,4);
}
}
WeatherAudio::WeatherAudio(bool requested) : requested_(requested) {
    const auto projectRoot=engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT);
    const auto root=std::filesystem::path(projectRoot)/"content/audio/weather";
    clips_[0]=vfx::portable::loadPcmWav(root/"patter.wav");
    clips_[3]=vfx::portable::loadPcmWav(root/"wash.wav");
    for (const auto i : {0,3}) {
        check(clips_[i]->channels()==2 && clips_[i]->frameCount()==loopFrames,
            "Weather recording must be ten-second 48 kHz stereo PCM");
        clips_[i]=mastered(*clips_[i]);
    }
    clips_[1]=muffled(*clips_[0]);clips_[2]=makeWindClip();clips_[4]=muffled(*clips_[3]);
    if (const auto path=engine::env::get("PHLOSION_WEATHER_AUDIO_CAPTURE");path && !path->empty()) {
        capture_.open(std::filesystem::path(*path),std::ios::binary|std::ios::trunc);
        check(capture_.good(),"Cannot open weather PCM capture");header(capture_,0);
        captureMixer_=std::make_unique<engine::audio::AudioMixer>();
    }
}
WeatherAudio::~WeatherAudio() { if (capture_.is_open()) header(capture_,static_cast<std::uint32_t>(capturedFrames_)); }
void WeatherAudio::voices() {
    if (mixer_.activeVoices()) return;
    for (std::size_t i=0;i<clips_.size();++i) {
        engine::audio::AudioPlayOptions options;options.bus=engine::audio::AudioBus::Ambient;
        options.loop=true;options.gain=0;options.retainWhenSilent=true;std::string error;
        check(mixer_.play(clips_[i],options,voices_[i],&error),error);
        if (captureMixer_) check(captureMixer_->play(clips_[i],options,captureVoices_[i],&error),error);
    }
}
void WeatherAudio::advance(double seconds,const engine::render::WorldEnvironmentLighting& e,float shelter,bool active,
    const RainAudioSettings& settings) {
    if (!std::isfinite(seconds) || seconds<0 || seconds>1 || !std::isfinite(shelter))
        throw std::runtime_error("Invalid weather audio update");
    if (!active || !e.enabled) { suspend();return; }
    active_=true;voices();
    shelter_=std::clamp(shelter,0.f,1.f)+(shelter_-std::clamp(shelter,0.f,1.f))*static_cast<float>(std::exp(-seconds/(settings.shelterSeconds==.45f?.45:settings.shelterSeconds)));
    const float rain=std::clamp(e.rainIntensity,0.f,1.f);
    const float detail=settings.detailExponent==1?rain:std::pow(rain,settings.detailExponent);
    const float body=settings.bodyExponent==2?rain*rain:std::pow(rain,settings.bodyExponent);
    rainGain_=detail*(1-shelter_)*settings.detailGain*settings.mixGain;muffledGain_=detail*shelter_*settings.muffledDetailGain*settings.mixGain;
    // Let stronger rain feel fuller through its body, with patter audible in light showers.
    washGain_=body*(1-shelter_)*settings.bodyGain*settings.mixGain;muffledWashGain_=body*shelter_*settings.muffledBodyGain*settings.mixGain;
    windGain_=std::clamp(std::hypot(e.precipitationWind[0],e.precipitationWind[1])/20.f,0.f,1.f)*
        (.025f+e.cloudCoverage*.025f)*(1-shelter_*.92f)*settings.windScale;
    if (requested_ && !attempted_ && rainGain_+muffledGain_+windGain_+washGain_+muffledWashGain_>.001f) {
        attempted_=true;std::string error;
        if (!output_.start(&error)) std::cerr<<"[WeatherAudio] Null sink: "<<error<<'\n';
    }
    const double frames=sampleRemainder_+seconds*engine::audio::sampleRate;
    auto remaining=static_cast<std::size_t>(frames+1.e-8);sampleRemainder_=frames-remaining;
    const std::array gains{rainGain_,muffledGain_,windGain_,washGain_,muffledWashGain_};std::string error;
    const auto fadeFrames=static_cast<std::uint32_t>(std::min<std::size_t>(remaining,800));
    for (std::size_t i=0;i<voices_.size();++i) {
        const float voiceGain=i==2?gains[i]:gains[i]/recordingMasterGain;
        check(mixer_.fadeVoice(voices_[i],voiceGain,fadeFrames,&error),error);
        if (captureMixer_) check(captureMixer_->fadeVoice(captureVoices_[i],voiceGain,fadeFrames,&error),error);
    }
    while (remaining) {
        const auto chunk=std::min<std::size_t>(remaining,4096);
        if (!output_.pump(chunk,&error) && !error.starts_with("SDL audio queue failed:")) throw std::runtime_error(error);
        frames_+=chunk;remaining-=chunk;peak_=output_.lastPeak();capture(chunk);
    }
}
void WeatherAudio::capture(std::size_t frames) {
    if (!capture_.is_open() || capturedFrames_>=48000*120) return;
    captureBlock_.resize(frames*2);std::string error;
    check(captureMixer_->render(frames,captureBlock_,&error),error);
    const std::span<const float> block=captureBlock_;
    peak_=0;for (const auto sample : block) peak_=std::max(peak_,std::abs(sample));
    const auto count=std::min<std::size_t>(block.size()/2,48000*120-capturedFrames_);
    for (std::size_t i=0;i<count*2;++i) put(capture_,static_cast<std::uint16_t>(std::lround(std::clamp(block[i],-1.f,1.f)*32767)),2);
    capturedFrames_+=count;check(capture_.good(),"Weather PCM capture write failed");
}
void WeatherAudio::suspend() { if (active_) output_.suspend();active_=false;peak_=0; }
void WeatherAudio::reset() {
    output_.shutdown();mixer_.reset();voices_={};frames_=0;sampleRemainder_=0;
    if (captureMixer_) captureMixer_->reset();
    captureVoices_={};captureBlock_.clear();
    shelter_=rainGain_=muffledGain_=windGain_=washGain_=muffledWashGain_=peak_=0;active_=attempted_=false;
}
nlohmann::json WeatherAudio::state() const {
    return {{"active",active_},{"rain_gain",rainGain_},{"muffled_gain",muffledGain_},{"wind_gain",windGain_},
        {"wash_gain",washGain_},{"muffled_wash_gain",muffledWashGain_},
        {"shelter",shelter_},{"sample_frames",frames_},{"peak",peak_},{"voices",mixer_.activeVoices()},
        {"output_requested",requested_},{"device_ready",output_.deviceReady()},{"queued_frames",output_.queuedFrames()},
        {"source","recorded-rain/v1"},{"queue_mode","buffered"},{"queue_underruns",output_.underrunCount()},
        {"clip_frames",loopFrames},{"max_voices",clips_.size()},{"captured_frames",capturedFrames_}};
}
} // namespace cyberpunk::environment
