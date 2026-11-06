#include "game/environment/WeatherAudio.h"
#include "engine/core/Environment.h"
#include "engine/vfx/portable/PortableAudio.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace cyberpunk::environment {
namespace {
constexpr std::size_t loopFrames=engine::audio::sampleRate*10, overlap=4800;
constexpr std::array<std::size_t,3> profileFrames{loopFrames,loopFrames,engine::audio::sampleRate*60};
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
std::string audioBytes(const std::filesystem::path& path,std::uintmax_t limit) {
    check(std::filesystem::is_regular_file(path) && std::filesystem::file_size(path)<=limit,
        "Missing/oversized CP2077 rain audio: "+path.string());
    std::ifstream input(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(input),{}};
}
std::string audioFingerprint(const std::string& data) {
    std::uint64_t value=14695981039346656037ull;
    for (unsigned char byte : data) {value^=byte;value*=1099511628211ull;}
    std::ostringstream out;out<<std::hex<<std::setfill('0')<<std::setw(16)<<value;return out.str();
}
}
WeatherAudio::WeatherAudio(bool requested, WeatherAudioStyle style) : requested_(requested) {
    cp2077_=style==WeatherAudioStyle::Cp2077;
    localEnabled_=!engine::env::flagEnabled("PHLOSION_DISABLE_LOCAL_RAIN_AUDIO");
    const auto projectRoot=engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT);
    if (cp2077_) {
        localEnabled_=false;
        const auto prepared=std::filesystem::path(engine::env::get("PHLOSION_CP2077_RAIN_AUDIO_ROOT").value_or(
            (std::filesystem::path(projectRoot)/".phlosion/cp2077-rain/audio-v1").string()));
        const auto manifest=nlohmann::json::parse(audioBytes(prepared/"audio.json",65536));
        check(manifest.at("schema")=="cyberpunk.cp2077-rain-audio/v1" && manifest.at("layers").size()==2,
            "Invalid CP2077 rain audio manifest");
        constexpr std::array ids{75260803,115524181};
        constexpr std::array<std::size_t,2> frames{576000,696000};
        for (std::size_t i=0;i<ids.size();++i) {
            const auto& layer=manifest.at("layers").at(i);
            const auto name=std::to_string(ids[i])+".wav";
            check(layer.at("id")==ids[i] && layer.at("file")==name && layer.at("frames")==frames[i],
                "Unexpected CP2077 rain sound identity");
            const auto path=prepared/name;
            check(audioFingerprint(audioBytes(path,3000000))==layer.at("fnv64").get<std::string>(),
                "CP2077 rain sound fingerprint differs: "+name);
            clips_[i]=vfx::portable::loadPcmWav(path);
            check(clips_[i]->channels()==1 && clips_[i]->frameCount()==frames[i],
                "Invalid original CP2077 rain PCM dimensions");
        }
    } else {
    const auto root=std::filesystem::path(projectRoot)/"content/audio/weather";
    const auto prepared=std::filesystem::path(engine::env::get("PHLOSION_RAIN_AUDIO_ROOT").value_or(
        (std::filesystem::path(projectRoot)/".phlosion/weather/rain-dance/v1").string()));
    const std::array names{"light.wav","steady.wav","heavy.wav"};
    const std::array slots{0,3,5};
    for (std::size_t profile=0;profile<3;++profile) {
        const auto path=prepared/names[profile];
        check(std::filesystem::is_regular_file(path),"Missing Rain Dance weather audio: "+path.string()+
            ". Run py -3.13 tools/Prepare-Rain-Audio.py with the restored source export.");
        const int i=slots[profile];clips_[i]=vfx::portable::loadPcmWav(path);
        check(clips_[i]->channels()==2 && clips_[i]->frameCount()==profileFrames[profile],
            "Weather recording must be 48 kHz stereo PCM: light/steady 10 seconds, heavy 60 seconds");
        clips_[i]=mastered(*clips_[i]);
        clips_[i+1]=muffled(*clips_[i]);
    }
    clips_[2]=makeWindClip();
    localClips_[0]=vfx::portable::loadPcmWav(root/"roof.wav");
    localClips_[2]=vfx::portable::loadPcmWav(root/"drip.wav");
    for (const auto i : {0,2}) {
        check(localClips_[i]->channels()==1 && localClips_[i]->frameCount()==loopFrames,
            "Local rain recording must be ten-second 48 kHz mono PCM");
        // Stagger paired sources without extra voices or correlated mono doubling.
        auto samples=std::vector<float>(localClips_[i]->samples().begin(),localClips_[i]->samples().end());
        std::rotate(samples.begin(),samples.begin()+engine::audio::sampleRate*3,samples.end());
        std::string error;
        check(engine::audio::AudioClip::create(engine::audio::sampleRate,1,samples,localClips_[i+1],&error),error);
    }
    }
    if (const auto path=engine::env::get("PHLOSION_WEATHER_AUDIO_CAPTURE");path && !path->empty()) {
        capture_.open(std::filesystem::path(*path),std::ios::binary|std::ios::trunc);
        check(capture_.good(),"Cannot open weather PCM capture");header(capture_,0);
        captureMixer_=std::make_unique<engine::audio::AudioMixer>();
    }
}
WeatherAudio::~WeatherAudio() { if (capture_.is_open()) header(capture_,static_cast<std::uint32_t>(capturedFrames_)); }
void WeatherAudio::voices() {
    if (voices_[0]) return;
    for (std::size_t i=0;i<clips_.size();++i) {
        if (!clips_[i]) continue;
        engine::audio::AudioPlayOptions options;options.bus=engine::audio::AudioBus::Ambient;
        options.loop=true;options.gain=0;options.retainWhenSilent=true;std::string error;
        check(mixer_.play(clips_[i],options,voices_[i],&error),error);
        if (captureMixer_) check(captureMixer_->play(clips_[i],options,captureVoices_[i],&error),error);
    }
}
void WeatherAudio::advance(double seconds,const engine::render::WorldEnvironmentLighting& e,float shelter,bool active,
    const RainAudioSettings& settings,const WeatherAudioFrame& frame) {
    if (!std::isfinite(seconds) || seconds<0 || seconds>1 || !std::isfinite(shelter))
        throw std::runtime_error("Invalid weather audio update");
    if (!active || !e.enabled) { suspend();return; }
    if (seconds==0) return;
    if(e.blowingDustWeight>0&&!stormAudio_){
        const auto root=std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT));
        stormAudio_=std::make_unique<StormAudio>(root/".phlosion/sandstorm/v1/audio",mixer_,captureMixer_.get());
    }
    if(stormAudio_)stormAudio_->advance(seconds,e.blowingDustWeight,
        std::hypot(e.wind.velocity[0],e.wind.velocity[1]),frame.indoors?0.f:frame.windExposure);
    if(stormAudio_&&e.blowingDustWeight==0&&stormAudio_->gain()==0)stormAudio_.reset();
    if(requested_&&!attempted_&&stormAudio_&&stormAudio_->gain()>.001f){
        attempted_=true;std::string error;
        if(!output_.start(&error))std::cerr<<"[WeatherAudio] Null sink: "<<error<<'\n';
    }
    if (cp2077_) {advanceCp2077(seconds,e,shelter);return;}
    const std::array weights{settings.lightWeight,settings.steadyWeight,settings.heavyWeight};
    float weightSum=0;
    for (const float weight : weights) {
        check(std::isfinite(weight)&&weight>=0&&weight<=1,"Invalid rain audio profile weight");weightSum+=weight;
    }
    check(std::abs(weightSum-1)<.0001f,"Rain audio profile weights must sum to one");
    active_=true;voices();
    shelter_=std::clamp(shelter,0.f,1.f)+(shelter_-std::clamp(shelter,0.f,1.f))*static_cast<float>(std::exp(-seconds/(settings.shelterSeconds==.45f?.45:settings.shelterSeconds)));
    const float rain=std::clamp(e.rainIntensity,0.f,1.f);
    const float detail=settings.detailExponent==1?rain:std::pow(rain,settings.detailExponent);
    const float body=settings.bodyExponent==2?rain*rain:std::pow(rain,settings.bodyExponent);
    rainGain_=detail*(1-shelter_)*settings.detailGain*settings.mixGain;muffledGain_=detail*shelter_*settings.muffledDetailGain*settings.mixGain;
    // Let stronger rain feel fuller through its body, with patter audible in light showers.
    washGain_=body*(1-shelter_)*settings.bodyGain*settings.mixGain;muffledWashGain_=body*shelter_*settings.muffledBodyGain*settings.mixGain;
    windGain_=std::clamp(std::hypot(e.precipitationWind[0],e.precipitationWind[1])/20.f,0.f,1.f)*
        (.025f+e.cloudCoverage*.025f)*(1-shelter_*.92f)*settings.windScale*(1-e.blowingDustWeight);
    const double frames=sampleRemainder_+seconds*engine::audio::sampleRate;
    auto remaining=static_cast<std::size_t>(frames+1.e-8);sampleRemainder_=frames-remaining;
    for (std::size_t i=0;i<3;++i) {
        profileGains_[i]=weights[i]*(rainGain_+washGain_);
        muffledProfileGains_[i]=weights[i]*(muffledGain_+muffledWashGain_);
    }
    const std::array gains{profileGains_[0],muffledProfileGains_[0],windGain_,
        profileGains_[1],muffledProfileGains_[1],profileGains_[2],muffledProfileGains_[2]};std::string error;
    const auto fadeFrames=static_cast<std::uint32_t>(std::min<std::size_t>(remaining,800));
    locals(seconds,rain,settings,frame,fadeFrames);
    if (requested_ && !attempted_ && rainGain_+muffledGain_+windGain_+washGain_+muffledWashGain_+
        localGains_[0]+localGains_[1]+localGains_[2]+localGains_[3]>.001f) {
        attempted_=true;
        if (!output_.start(&error)) std::cerr<<"[WeatherAudio] Null sink: "<<error<<'\n';
    }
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
void WeatherAudio::advanceCp2077(double seconds,const engine::render::WorldEnvironmentLighting& e,float shelter) {
    check(std::isfinite(e.rainIntensity),"Invalid CP2077 rain audio intensity");
    active_=true;voices();
    const float target=std::clamp(shelter,0.f,1.f);
    shelter_=target+(shelter_-target)*static_cast<float>(std::exp(-seconds/.45));
    // Original two-layer recording, with explicit preview gain/cover adapters.
    rainGain_=std::clamp(e.rainIntensity,0.f,1.f)*(1-.8f*shelter_);
    const double frames=sampleRemainder_+seconds*engine::audio::sampleRate;
    auto remaining=static_cast<std::size_t>(frames+1.e-8);sampleRemainder_=frames-remaining;
    const auto fadeFrames=static_cast<std::uint32_t>(std::min<std::size_t>(remaining,800));
    std::string error;
    if (requested_ && !attempted_ && rainGain_>.001f) {
        attempted_=true;
        if (!output_.start(&error)) std::cerr<<"[WeatherAudio] Null sink: "<<error<<'\n';
    }
    for (std::size_t i=0;i<2;++i) {
        check(mixer_.fadeVoice(voices_[i],rainGain_,fadeFrames,&error),error);
        if (captureMixer_) check(captureMixer_->fadeVoice(captureVoices_[i],rainGain_,fadeFrames,&error),error);
    }
    while (remaining) {
        const auto chunk=std::min<std::size_t>(remaining,4096);
        if (!output_.pump(chunk,&error) && !error.starts_with("SDL audio queue failed:")) throw std::runtime_error(error);
        frames_+=chunk;remaining-=chunk;peak_=output_.lastPeak();capture(chunk);
    }
}
void WeatherAudio::locals(double seconds,float rain,const RainAudioSettings& settings,
    const WeatherAudioFrame& frame,std::uint32_t fadeFrames) {
    check(frame.sources.size()<=4,"Too many local rain sources");
    std::string error;
    check(mixer_.setListener(frame.position,frame.right,&error),error);
    if (captureMixer_) check(captureMixer_->setListener(frame.position,frame.right,&error),error);
    listenerPosition_=frame.position;listenerRight_=glm::normalize(frame.right);
    if (!localEnabled_) return;
    if (!frame.sources.empty() && !localVoices_[0]) for (std::size_t i=0;i<4;++i) {
        engine::audio::AudioPlayOptions options;options.bus=engine::audio::AudioBus::Ambient;
        options.loop=true;options.gain=0;options.retainWhenSilent=true;options.spatial=true;
        options.spatialFadeFrames=2400;
        check(mixer_.play(localClips_[i],options,localVoices_[i],&error),error);
        if (captureMixer_) check(captureMixer_->play(localClips_[i],options,captureLocalVoices_[i],&error),error);
    }
    const float target=frame.indoors?0.f:1.f;
    localExposure_=target+(localExposure_-target)*static_cast<float>(std::exp(-seconds/.15));
    for (std::size_t i=0;i<4;++i) {
        const auto source=i<frame.sources.size()?frame.sources[i]:RainSoundSource{};
        const auto kind=i<2?RainSound::Roof:RainSound::Drip;
        check(!source.id || source.kind==kind,"Local rain source in wrong clip slot");
        localSources_[i]=source;
        localGains_[i]=source.id?rain*localExposure_*(kind==RainSound::Roof?settings.roofGain:settings.dripGain):0;
        if (!localVoices_[i]) continue;
        if (source.id) {
            check(mixer_.setEmitter(localVoices_[i],source.position,source.radius,&error),error);
            if (captureMixer_) check(captureMixer_->setEmitter(captureLocalVoices_[i],source.position,source.radius,&error),error);
        }
        check(mixer_.fadeVoice(localVoices_[i],localGains_[i],fadeFrames,&error),error);
        if (captureMixer_) check(captureMixer_->fadeVoice(captureLocalVoices_[i],localGains_[i],fadeFrames,&error),error);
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
    stormAudio_.reset();
    output_.shutdown();mixer_.reset();voices_={};frames_=0;sampleRemainder_=0;
    if (captureMixer_) captureMixer_->reset();
    captureVoices_={};captureBlock_.clear();
    localVoices_={};captureLocalVoices_={};localSources_={};localGains_={};localExposure_=1;
    listenerPosition_={};listenerRight_={1,0,0};
    profileGains_={};muffledProfileGains_={};
    shelter_=rainGain_=muffledGain_=windGain_=washGain_=muffledWashGain_=peak_=0;active_=attempted_=false;
}
nlohmann::json WeatherAudio::state() const {
    if (cp2077_) return {{"sandstorm_audio",stormAudio_?stormAudio_->state():nlohmann::json{}},{"source","cp2077-original-rain/v1"},
        {"event","amb_g_weather_rain_generic_city_01_EXT_INT_EM_far"},
        {"sound_ids",{75260803,115524181}},{"clip_frames",{576000,696000}},
        {"mix","phlosion-intensity-shelter-adapter"},{"active",active_},
        {"rain_gain",rainGain_},{"muffled_gain",0},{"wind_gain",0},{"wash_gain",0},{"muffled_wash_gain",0},
        {"shelter",shelter_},{"sample_frames",frames_},{"peak",peak_},{"voices",mixer_.activeVoices()},
        {"output_requested",requested_},{"device_ready",output_.deviceReady()},{"queued_frames",output_.queuedFrames()},
        {"queue_mode","generated"},{"playback_peak",output_.lastPeak()},{"queue_underruns",output_.underrunCount()},
        {"max_voices",2+(stormAudio_?StormAudio::maxVoices:0)},{"bed_voices",voices_[0]?2:0},{"local_voices",0},{"local_enabled",false},
        {"captured_frames",capturedFrames_}};
    auto sources=nlohmann::json::array();
    for (std::size_t i=0;i<4;++i) {
        const auto& s=localSources_[i];
        sources.push_back({{"id",s.id},{"kind",i<2?"roof":"drip"},
            {"position",{s.position.x,s.position.y,s.position.z}},{"radius",s.radius},{"gain",localGains_[i]}});
    }
    return {{"sandstorm_audio",stormAudio_?stormAudio_->state():nlohmann::json{}},{"active",active_},{"rain_gain",rainGain_},{"muffled_gain",muffledGain_},{"wind_gain",windGain_},
        {"wash_gain",washGain_},{"muffled_wash_gain",muffledWashGain_},
        {"shelter",shelter_},{"sample_frames",frames_},{"peak",peak_},{"voices",mixer_.activeVoices()},
        {"output_requested",requested_},{"device_ready",output_.deviceReady()},{"queued_frames",output_.queuedFrames()},
        {"source","colosseum-rain-dance/v1"},{"queue_mode","generated"},{"playback_peak",output_.lastPeak()},{"queue_underruns",output_.underrunCount()},
        {"profile_gains",profileGains_},{"muffled_profile_gains",muffledProfileGains_},
        {"clip_frames",loopFrames},{"profile_clip_frames",profileFrames},{"max_voices",11+(stormAudio_?StormAudio::maxVoices:0)},{"bed_voices",voices_[0]?7:0},
        {"local_voices",localVoices_[0]?4:0},{"local_sources",sources},{"local_exposure",localExposure_},
        {"local_enabled",localEnabled_},
        {"listener_position",{listenerPosition_.x,listenerPosition_.y,listenerPosition_.z}},
        {"listener_right",{listenerRight_.x,listenerRight_.y,listenerRight_.z}},
        {"captured_frames",capturedFrames_}};
}
} // namespace cyberpunk::environment
