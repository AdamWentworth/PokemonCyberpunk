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
    constexpr int impactTile=64,impactWidth=impactTile*8;
    std::array<unsigned char,impactWidth*impactTile*4> impacts{};
    for (int frame=0;frame<8;++frame) for (int y=0;y<impactTile;++y) for (int x=0;x<impactTile;++x) {
        const float u=(x+.5f)/impactTile-.5f,v=(y+.5f)/impactTile;
        const float progress=((frame%4)+.5f)/4;
        float alpha=0;
        if (frame<4) {
            for (int drop=0;drop<5;++drop) {
                const float headX=(drop-2)*(.13f+progress*.045f);
                const float headY=.79f-std::sin(progress*3.14159265f)*(.52f-std::abs(drop-2)*.07f);
                const float bead=std::exp(-std::pow((u-headX)*38,2.f)-std::pow((v-headY)*25,2.f));
                const float trailX=headX*(.90f-v)/(.90f-headY);
                const float trail=v>headY&&v<.90f ? std::exp(-std::pow((u-trailX)*65,2.f))*(1-progress)*.45f : 0;
                alpha=std::max(alpha,std::max(bead,trail));
            }
        } else {
            const float radius=std::hypot(u,v-.5f),angle=std::atan2(v-.5f,u);
            const float ring=.28f+progress*.11f+.008f*std::sin(angle*5);
            alpha=std::exp(-std::pow((radius-ring)*85,2.f))*(.7f+.3f*std::cos(angle*3+progress*2));
        }
        if (x<2||x>=impactTile-2||y<2||y>=impactTile-2) alpha=0;
        const auto offset=static_cast<std::size_t>(y*impactWidth+frame*impactTile+x)*4;
        impacts[offset]=impacts[offset+1]=impacts[offset+2]=255;
        impacts[offset+3]=static_cast<unsigned char>(std::lround(std::clamp(alpha,0.f,1.f)*255));
    }
    rain.setImpactAtlas("cyberpunk-rain-impact-atlas-v3",impactTile,impactTile,impacts);
}
}
