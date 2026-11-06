#include "game/environment/StormAudio.h"
#include "engine/core/Environment.h"
#include "engine/vfx/portable/PortableAudio.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <span>
#include <vector>
using namespace cyberpunk::environment;
namespace {
void put(std::ostream& out,std::uint32_t v,int bytes){for(int i=0;i<bytes;++i)out.put(static_cast<char>(v>>(8*i)));}
void wav(const std::filesystem::path& path,std::span<const float> samples,float gain=1){
    std::ofstream out(path,std::ios::binary);
    const auto bytes=static_cast<std::uint32_t>(samples.size()*2);
    out.write("RIFF",4);put(out,36+bytes,4);out.write("WAVEfmt ",8);put(out,16,4);
    put(out,1,2);put(out,2,2);put(out,48000,4);put(out,192000,4);put(out,4,2);put(out,16,2);
    out.write("data",4);put(out,bytes,4);
    for(float x:samples)put(out,static_cast<std::uint16_t>(std::lround(std::clamp(x*gain,-1.f,1.f)*32767)),2);
    if(!out)throw std::runtime_error("Cannot write audio review: "+path.string());
}
}
int main(int argc,char** argv)try{
    if(argc!=3)throw std::runtime_error("Usage: CyberpunkSandstormAudioReview prepared-audio-root output-directory; set PHLOSION_VFX_LIBRARY_ROOT");
    const std::filesystem::path root=argv[1],output=argv[2];
    const auto library=engine::env::get("PHLOSION_VFX_LIBRARY_ROOT");
    if(!library)throw std::runtime_error("PHLOSION_VFX_LIBRARY_ROOT is required");
    std::filesystem::create_directories(output);
    engine::audio::AudioMixer mixer;
    StormAudio storm(root,mixer,nullptr);
    std::vector<float> pcm,block(1600);pcm.reserve(60*48000*2);
    nlohmann::json timeline=nlohmann::json::array(),previous;
    for(unsigned tick=0;tick<3600;++tick){
        storm.advance(1./60.,1,20,1);
        std::string error;if(!mixer.render(800,block,&error))throw std::runtime_error(error);
        pcm.insert(pcm.end(),block.begin(),block.end());
        const auto state=storm.state();
        nlohmann::json cue={{"clips",state["clips"][0]},{"accent",state["accent"]}};
        if(cue!=previous){previous=cue;cue["seconds"]=double(tick)/60;timeline.push_back(cue);}
    }
    wav(output/"current-mix.wav",pcm);
    auto rows=nlohmann::json::array();
    const auto bank=nlohmann::json::parse(std::ifstream(root/"audio.json"));
    for(unsigned layer=0;layer<2;++layer)for(unsigned index=0;index<bank.at("layers").at(layer).at("clips").size();++index){
        const auto& entry=bank.at("layers").at(layer).at("clips").at(index);
        const auto label=std::string(layer?"B":"A")+std::to_string(index+1);
        const auto clip=vfx::portable::loadPcmWav(root/entry.at("file").get<std::string>());
        const float gain=layer?.7f:.32f;
        wav(output/(label+".wav"),prepareStormAudioClip(*clip,false)->samples(),gain);
        wav(output/(label+"-sheltered.wav"),prepareStormAudioClip(*clip,true)->samples(),gain*.22f);
        rows.push_back({{"label",label},{"id",entry.at("id")},{"bank",layer?"Badlands outdoor wind":"Badlands storm"},{"gain",gain}});
    }
    for(unsigned i=0;i<2;++i){
        const std::string label=i?"D":"C",name=i?"all.wav":"attack.wav";
        const auto clip=vfx::portable::loadPcmWav(std::filesystem::path(*library)/"effects/colosseum/sandstorm/audio"/name);
        const float gain=i?.20f:.16f;
        wav(output/(label+".wav"),clip->samples(),gain);
        wav(output/(label+"-sheltered.wav"),prepareStormAudioClip(*clip,true)->samples(),gain*.22f);
        rows.push_back({{"label",label},{"bank",i?"Colosseum sustain":"Colosseum arrival"},{"gain",gain}});
    }
    std::ofstream(output/"components.json")<<nlohmann::json{{"components",rows},{"timeline",timeline},{"seconds",60},{"wind_mps",20},{"exposure",1},{"mix","production StormAudio + AudioMixer; no gain changes"}}.dump(2);
    std::cout<<"Rendered current production mix and Badlands and Colosseum outdoor / sheltered components.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
