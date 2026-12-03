#include "game/environment/StormAudio.h"
#include "engine/core/Environment.h"
#include "engine/vfx/portable/PortableAudio.h"
#include <fstream>
#include <iomanip>
#include <sstream>
#include <cmath>
#include <algorithm>
namespace cyberpunk::environment {
namespace {
void require(bool v,const std::string& message){if(!v)throw std::runtime_error(message);}
float curve(float t){
    if(t<=0)return 0;
    if(t>=1)return 1;
    const float x=3.1415927f*t,q=x*x;
    // The polynomial approximation can overshoot at the curve ends.
    return std::clamp(((.00048483399f*q-.01961384f)*q+.24767479f)*q+.00069670216f,0.f,1.f);
}
std::string bytes(const std::filesystem::path& p,std::uintmax_t maximum){
    require(std::filesystem::is_regular_file(p)&&std::filesystem::file_size(p)<=maximum,"Storm audio input: "+p.string());
    std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};
}
std::string fnv(const std::string& b){
    std::uint64_t h=14695981039346656037ull;for(unsigned char c:b){h^=c;h*=1099511628211ull;}
    std::ostringstream s;s<<std::hex<<std::setfill('0')<<std::setw(16)<<h;return s.str();
}
std::shared_ptr<const engine::audio::AudioClip> filtered(const engine::audio::AudioClip& clip,bool sheltered){
    auto s=std::vector<float>(clip.samples().begin(),clip.samples().end());std::array<float,2> low{};
    for(std::size_t i=0;i<s.size();++i){
        low[i%2]+=(s[i]-low[i%2])*(sheltered?.035f:.18f);
        s[i]=sheltered?low[i%2]:.6f*low[i%2]+.4f*s[i];
    }
    std::shared_ptr<const engine::audio::AudioClip> result;std::string error;
    require(engine::audio::AudioClip::create(48000,2,s,result,&error),error);return result;
}
}
std::shared_ptr<const engine::audio::AudioClip> prepareStormAudioClip(const engine::audio::AudioClip& clip,bool sheltered){return filtered(clip,sheltered);}
std::array<float,2> stormAudioWeights(float speed){
    if(!std::isfinite(speed)||speed<0)throw std::invalid_argument("Storm audio wind");
    const float rtpc=speed/5.f;
    const float strong=curve((rtpc-.5f)/(3.999500036f-.5f));
    const float light=rtpc<.5f?curve(rtpc/.5f):1.f;
    return {strong,light};
}
StormAudio::StormAudio(const std::filesystem::path& root,engine::audio::AudioMixer& live,engine::audio::AudioMixer* capture)
    :live_(live),capture_(capture){
    const auto j=nlohmann::json::parse(bytes(root/"audio.json",65536));
    require(j.at("schema")=="phlosion.sandstorm-audio/v2"&&j.at("event_name")=="amb_bl_g_wind_quad_01_FL"&&
        j.at("rtpc")==38032056&&j.at("crossfade_seconds")==1&&j.at("avoid_repeat")==2&&j.at("layers").size()==2,
        "Storm audio manifest contract");
    for(unsigned l=0;l<2;++l){
        auto& layer=layers_[l];layer.random=417+l*17161;
        const auto& rows=j.at("layers").at(l).at("clips");require(rows.size()==(l==0?3u:4u),"Badlands storm clip count");
        layer.clips.resize(rows.size());
        for(unsigned k=0;k<rows.size();++k){
            auto& clip=layer.clips[k];const auto& v=rows.at(k);clip.id=v.at("id");
            const std::string name=std::to_string(clip.id)+".wav";
            require(v.at("file")==name,"Storm audio path");
            require(fnv(bytes(root/name,8000000))==v.at("fnv64").get<std::string>(),"Storm audio fingerprint");
            clip.dry=vfx::portable::loadPcmWav(root/name);
            require(clip.dry->channels()==2&&clip.dry->frameCount()==v.at("frames").get<std::size_t>()&&
                clip.dry->frameCount()>96000&&clip.dry->frameCount()<1920000,"Storm audio dimensions");
            clip.muffled=filtered(*clip.dry,true);
            // Soften outdoor wind; sheltered playback uses the separate low-pass version.
            clip.dry=filtered(*clip.dry,false);
        }
    }
    const auto library=std::filesystem::path(engine::env::get("PHLOSION_VFX_LIBRARY_ROOT").value_or(
        (std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT))/
            "../../VFX/VFXLibrary").lexically_normal().string()));
    const std::array names{"attack.wav","all.wav"};
    for(unsigned i=0;i<accents_.size();++i){
        auto& clip=accents_[i];
        clip.dry=vfx::portable::loadPcmWav(library/"effects/colosseum/sandstorm/audio"/names[i]);
        require(clip.dry->channels()==2&&clip.dry->frameCount()>48000&&clip.dry->frameCount()<240000,
            "Colosseum sandstorm cue dimensions");
        clip.muffled=filtered(*clip.dry,true);
    }
}
StormAudio::~StormAudio(){for(auto& l:layers_){stop(l.current);stop(l.next);}stop(accent_);}
void StormAudio::start(Layer& layer,Voice& voice){
    unsigned index;
    do{auto& x=layer.random;x^=x<<13;x^=x>>17;x^=x<<5;index=x%unsigned(layer.clips.size());}while(index==layer.previous[0]||index==layer.previous[1]);
    layer.previous={index,layer.previous[0]};voice={};voice.clip=index;++selections_;
    play(layer.clips[index],voice);
}
void StormAudio::play(const Clip& clip,Voice& voice){
    engine::audio::AudioPlayOptions options;options.bus=engine::audio::AudioBus::Ambient;
    options.loop=true;options.retainWhenSilent=true;options.gain=0;std::string error;
    for(unsigned k=0;k<2;++k){
        const auto& source=k?clip.muffled:clip.dry;
        require(live_.play(source,options,voice.live[k],&error),error);
        if(capture_)require(capture_->play(source,options,voice.capture[k],&error),error);
    }
}
void StormAudio::stop(Voice& v){
    for(auto id:v.live)if(id)live_.stop(id);
    if(capture_)for(auto id:v.capture)if(id)capture_->stop(id);
    v={};
}
void StormAudio::volume(Voice& v,float gain,float exposure,std::uint32_t frames){
    std::string error;const std::array levels{gain*std::sqrt(exposure),gain*.22f*std::sqrt(1-exposure)};
    for(unsigned k=0;k<2;++k){
        require(live_.fadeVoice(v.live[k],levels[k],frames,&error),error);
        if(capture_)require(capture_->fadeVoice(v.capture[k],levels[k],frames,&error),error);
    }
}
void StormAudio::advance(double seconds,float intensity,float speed,float exposure){
    require(std::isfinite(seconds)&&seconds>=0&&seconds<=1&&std::isfinite(intensity)&&intensity>=0&&intensity<=1&&
        std::isfinite(exposure)&&exposure>=0&&exposure<=1,"Storm audio update");
    if(seconds==0)return;
    const float decay=float(std::exp(-seconds/.45));
    gain_=intensity+(gain_-intensity)*decay;exposure_=exposure+(exposure_-exposure)*decay;
    weights_=stormAudioWeights(speed);
    if(intensity==0&&gain_<.0001f){
        gain_=0;
        for(auto& l:layers_){stop(l.current);stop(l.next);l.started=l.crossfading=false;}
        stop(accent_);accentPlaying_=onsetPlayed_=false;seconds_=0;nextAccent_=.25;
        return;
    }
    seconds_+=seconds;
    const float gust=.8f+.12f*std::sin(float(seconds_*.7))+.08f*std::sin(float(seconds_*.31));
    const auto frames=std::uint32_t(std::round(seconds*48000));
    if(accentPlaying_){
        accent_.age+=seconds;
        if(accent_.age>=double(accents_[accent_.clip].dry->frameCount())/48000){
            stop(accent_);accentPlaying_=false;
        }
    }
    if(!accentPlaying_&&intensity>0&&seconds_>=nextAccent_){
        accent_={};accent_.clip=onsetPlayed_?1:0;
        play(accents_[accent_.clip],accent_);accentPlaying_=true;++accentSelections_[accent_.clip];
        if(!onsetPlayed_){onsetPlayed_=true;nextAccent_=seconds_+5.95;}
        else{
            auto& x=accentRandom_;x^=x<<13;x^=x>>17;x^=x<<5;
            nextAccent_=seconds_+11.+double(x%8001)/1000.;
        }
    }
    if(accentPlaying_){
        // Explicit lifetime stops these retained voices before any repeat.
        // A short tail fade also handles weather/shelter changes without clicks.
        const auto duration=double(accents_[accent_.clip].dry->frameCount())/48000;
        const auto remaining=std::uint32_t(std::max(0.,std::round((duration-accent_.age)*48000)));
        const float tail=std::clamp(float((duration-accent_.age-seconds)/.08),0.f,1.f);
        volume(accent_,(accent_.clip?.20f:.16f)*gain_*tail,exposure_,std::min(frames,remaining));
    }
    for(unsigned i=0;i<2;++i){
        auto& l=layers_[i];
        if(!l.started){start(l,l.current);l.started=true;}
        l.current.age+=seconds;if(l.crossfading)l.next.age+=seconds;
        const double duration=double(l.clips[l.current.clip].dry->frameCount())/48000;
        if(l.current.age>=duration-1&&!l.crossfading){start(l,l.next);l.crossfading=true;}
        if(l.current.age>=duration&&l.crossfading){stop(l.current);l.current=l.next;l.next={};l.crossfading=false;}
        const float t=l.crossfading?std::clamp(float(l.next.age),0.f,1.f):0;
        // One second equal-power crossfade and avoidance of the previous two
        // samples keep the selected Badlands recordings from repeating immediately.
        volume(l.current,(i==0?.32f:.7f)*gain_*weights_[i]*gust*std::max(0.f,std::cos(t*1.5707963268f)),exposure_,frames);
        if(l.crossfading)volume(l.next,(i==0?.32f:.7f)*gain_*weights_[i]*gust*std::sin(t*1.5707963268f),exposure_,frames);
    }
}
nlohmann::json StormAudio::state()const{
    nlohmann::json clips=nlohmann::json::array();
    for(const auto& l:layers_)clips.push_back({l.started?l.clips[l.current.clip].id:0,l.crossfading?l.clips[l.next.clip].id:0});
    return {{"source","badlands-wind-colosseum-sandstorm"},{"gain",gain_},{"wind_weights",weights_},
        {"exposure",exposure_},{"tone","badlands-wind"},{"gust_seconds",seconds_},{"clips",clips},{"selections",selections_},{"max_voices",maxVoices},
        {"accent",accentPlaying_?(accent_.clip?"sustain":"arrival"):"none"},
        {"accent_selections",accentSelections_},{"next_accent_seconds",nextAccent_}};
}
}
