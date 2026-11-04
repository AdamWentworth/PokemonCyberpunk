#include "game/environment/RainArt.h"
#include "engine/core/Environment.h"
#include <stb_image.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>

namespace cyberpunk::environment {
namespace {
std::vector<unsigned char> intensityImage(const std::filesystem::path& path,int extent) {
    int width=0,height=0,channels=0;
    if (!stbi_info(path.string().c_str(),&width,&height,&channels)||width!=extent||height!=extent)
        throw std::runtime_error("Rain Dance texture missing or invalid: "+path.string()+
            ". Restore VFXLibrary or set PHLOSION_VFX_LIBRARY_ROOT.");
    std::unique_ptr<unsigned char,decltype(&stbi_image_free)> pixels(
        stbi_load(path.string().c_str(),&width,&height,&channels,4),stbi_image_free);
    if (!pixels) throw std::runtime_error("Cannot decode Rain Dance texture: "+path.string());
    std::vector<unsigned char> result(pixels.get(),pixels.get()+extent*extent*4);
    // Source I8 is replicated into RGBA. Use it once as coverage with our lit
    // weather tint; ordinary alpha blending must not square the source intensity.
    for (std::size_t i=0;i<result.size();i+=4) {
        if (result[i]!=result[i+1]||result[i]!=result[i+2]||result[i]!=result[i+3])
            throw std::runtime_error("Rain Dance texture is not the expected intensity image: "+path.string());
        result[i+3]=result[i];result[i]=result[i+1]=result[i+2]=255;
    }
    return result;
}
void putTile(std::vector<unsigned char>& atlas,int columns,int column,
    const std::vector<unsigned char>& source,int extent,bool mirror=false) {
    constexpr int tile=64;
    for (int y=0;y<tile;++y) for (int x=0;x<tile;++x) {
        const int sx=(mirror?tile-1-x:x)*extent/tile,sy=y*extent/tile;
        const auto from=(sy*extent+sx)*4,to=(y*tile*columns+column*tile+x)*4;
        std::copy_n(source.data()+from,4,atlas.data()+to);
    }
}
}
void prepareRainArt(engine::render::RainVolume& rain,const std::filesystem::path& library,bool singleImpactMasks) {
    const auto root=library.empty()?std::filesystem::path(engine::env::get("PHLOSION_VFX_LIBRARY_ROOT").value_or(
        (std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT))/"../../VFX/VFXLibrary").lexically_normal().string())):library;
    const auto textures=root/"effects/colosseum/rain-dance/textures";
    const auto load=[&](int index,int extent=64) {return intensityImage(textures/("attack-"+std::to_string(index)+".png"),extent);};
    std::vector<unsigned char> streak(64*3*64*4);
    // Source variants are mixed through depth bands, not native intensity tiers.
    putTile(streak,3,0,load(3),64);putTile(streak,3,1,load(8),64);putTile(streak,3,2,load(7),64);
    // These fine native masks peak below half coverage. Compensate for the
    // ordinary weather shader while retaining their relative strand intensity.
    for (std::size_t i=3;i<streak.size();i+=4) streak[i]=static_cast<unsigned char>(std::min(255,streak[i]*2));
    rain.setStreakAtlas("cyberpunk-rain-dance-streak-v1",64,64,streak);
    std::vector<unsigned char> impacts(64*16*64*4);
    putTile(impacts,16,0,load(2),64);putTile(impacts,16,1,load(4),64);
    const auto sparse=load(1);putTile(impacts,16,2,sparse,64);putTile(impacts,16,3,sparse,64,true);
    // Puddle rings are our authored water response, separate from Rain Dance.
    for (int frame=4;frame<8;++frame) for (int y=0;y<64;++y) for (int x=0;x<64;++x) {
        const float u=(x+.5f)/64-.5f,v=(y+.5f)/64-.5f,progress=((frame%4)+.5f)/4;
        const float radius=std::hypot(u,v),angle=std::atan2(v,u);
        const float ring=.28f+progress*.11f+.008f*std::sin(angle*5);
        float alpha=std::exp(-std::pow((radius-ring)*85,2.f))*(.7f+.3f*std::cos(angle*3+progress*2));
        if (x<2||x>=62||y<2||y>=62) alpha=0;
        const auto offset=(y*64*16+frame*64+x)*4;
        impacts[offset]=impacts[offset+1]=impacts[offset+2]=255;
        impacts[offset+3]=static_cast<unsigned char>(std::lround(std::clamp(alpha,0.f,1.f)*255));
    }
    const auto mist=load(6),glow=load(5,32);
    for (int tile=0;tile<4;++tile) {
        putTile(impacts,16,8+tile,mist,64,tile%2!=0);
        putTile(impacts,16,12+tile,glow,32,tile%2!=0);
    }
    if(singleImpactMasks) {
        // Each crown segment/droplet already has a 3D orientation. A full burst
        // painted on every face multiplies unrelated fleck directions.
        for(int tile=0;tile<16;++tile) if(tile<4||tile>=12) for(int y=0;y<64;++y) for(int x=0;x<64;++x) {
            const float u=(x+.5f)/64,v=(y+.5f)/64;
            const float alpha=tile<4 ? std::exp(-std::pow((u-.5f)/(.07f+.28f*v),2.f))*std::pow(std::sin(v*3.14159265f),.6f) :
                std::exp(-std::pow((u-.5f)/.22f,2.f)-std::pow((v-.5f)/.36f,4.f));
            const auto offset=(y*64*16+tile*64+x)*4;
            impacts[offset]=impacts[offset+1]=impacts[offset+2]=255;
            impacts[offset+3]=(x<2||x>=62||y<2||y>=62)?0:static_cast<unsigned char>(std::lround(alpha*255));
        }
    }
    rain.setImpactAtlas(singleImpactMasks?"cyberpunk-hybrid-contact-v1":"cyberpunk-rain-dance-contact-v1",64,64,impacts,16);
    rain.setMistTexture("cyberpunk-rain-dance-mist-v1",64,64,mist);
}
}
