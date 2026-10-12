#include "game/environment/RainArt.h"
#include <algorithm>
#include <cmath>

namespace cyberpunk::environment {
void prepareRainArt(engine::render::RainVolume& rain) {
    constexpr int tile=64,height=128,width=tile*3;
    std::array<unsigned char,width*height*4> pixels{};
    for (int band=0;band<3;++band) for (int y=0;y<height;++y) for (int x=0;x<tile;++x) {
        const float u=(x+.5f)/tile-.5f,v=(y+.5f)/height;
        const auto gaussian=[](float value) { return std::exp(-value*value); };
        float alpha;
        if (band==0) {
            const float head=gaussian(u*4)*gaussian((v-.77f)*10);
            const float tail=gaussian(u*(8-4*v))*std::pow(std::sin(v*3.14159265f),2.f)*.55f;
            alpha=std::max(head,tail);
        } else if (band==1) alpha=gaussian(u*6)*std::pow(std::sin(v*3.14159265f),.7f);
        else alpha=gaussian(u*5)*std::sin(v*3.14159265f)*.8f;
        if (x<2||x>=tile-2||y<2||y>=height-2) alpha=0;
        const auto offset=static_cast<std::size_t>(y*width+band*tile+x)*4;
        pixels[offset]=pixels[offset+1]=pixels[offset+2]=255;
        pixels[offset+3]=static_cast<unsigned char>(std::lround(std::clamp(alpha,0.f,1.f)*255));
    }
    rain.setStreakAtlas("cyberpunk-rain-streak-atlas-v2",tile,height,pixels);
}
}
