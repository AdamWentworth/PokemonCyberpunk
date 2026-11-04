#include "game/environment/FoliageWind.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace cyberpunk::environment {
float foliageCurve(const std::array<float,20>& c,float strength) {
    const float p=std::clamp(strength,0.f,1.f)*19;
    const auto i=std::min(18,static_cast<int>(p));
    return c[i]+(c[i+1]-c[i])*(p-i);
}
FoliageWindState FoliageWindModel::state(float strength,double seconds,glm::vec3 direction) const {
    if (!std::isfinite(strength)||strength<0||strength>1||!std::isfinite(seconds)||seconds<0||
        !std::isfinite(glm::length(direction))||glm::length(direction)<1e-6f)
        throw std::runtime_error("Invalid foliage wind input");
    direction=glm::normalize(direction);
    auto s=initial;s[0]=glm::vec4(direction,strength);
    for (int i=0;i<3;++i) {
        const int r=4+i*2,phaseComponent=i==2 ? 2 : 3;
        const float phase=static_cast<float>(static_cast<double>(initial[r+1][phaseComponent])-foliageCurve(curves[i].speed,strength)*seconds);
        s[r]=glm::vec4(direction*phase,s[r].w);
        s[r+1].x=foliageCurve(curves[i].bend,strength);
        s[r+1].y=foliageCurve(curves[i].turbulence,strength);
        if (i!=2) s[r+1].z=foliageCurve(curves[i].flex,strength);
        s[r+1][phaseComponent]=phase;
    }
    return s;
}
FoliageWindState FoliageWindModel::state(const engine::render::WorldWindSnapshot& wind) const {
    glm::vec3 direction(wind.velocity[0],-wind.velocity[1],0);
    if(glm::length(direction)<1e-6f)direction={1,0,0};
    auto result=state(wind.strength,0,direction);
    for(unsigned i=0;i<3;++i) {
        const unsigned row=4+i*2,phaseComponent=i==2?2:3;
        double phase=0,x=0,y=0;
        for(unsigned point=0;point<20;++point) {
            const double speed=curves[i].speed[point];
            phase+=speed*wind.phaseTime[point];
            x+=speed*wind.phaseDirection[point][0];
            y-=speed*wind.phaseDirection[point][1];
        }
        result[row].x=initial[row].x-float(x);
        result[row].y=initial[row].y-float(y);
        result[row].z=initial[row].z;
        result[row+1][phaseComponent]=initial[row+1][phaseComponent]-float(phase);
    }
    return result;
}

glm::vec4 foliageNoise(std::span<const glm::vec4> pixels,int width,int height,glm::vec2 uv) {
    const glm::vec2 point=glm::fract(uv)*glm::vec2(width,height)-.5f;
    const glm::ivec2 cell(glm::floor(point));const glm::vec2 f=point-glm::vec2(cell);
    const auto wrap=[](int x,int n){return (x%n+n)%n;};
    const int x=wrap(cell.x,width),y=wrap(cell.y,height),xx=(x+1)%width,yy=(y+1)%height;
    return (pixels[y*width+x]*(1-f.x)+pixels[y*width+xx]*f.x)*(1-f.y)+
        (pixels[yy*width+x]*(1-f.x)+pixels[yy*width+xx]*f.x)*f.y;
}
FoliageDeformation deformFoliageFrame(const FoliageVertex& v,const FoliageWindState& s,glm::vec2 world,
    std::span<const glm::vec4> noise,int width,int height) {
    const auto sample=[&](glm::vec2 uv){return foliageNoise(noise,width,height,uv);};
    auto p=v.position;const glm::vec3 direction(s[0]);const float inv=s[1].x;
    const auto shared=sample(glm::vec2(s[4])+world);
    if (s[12].w>0) {
        float h=std::max(inv*p.z,0.f);h=(h*h+h)*.5f;
        auto uv=glm::vec2(s[6])+world+s[6].w*glm::vec2(v.extra[2]);uv.x+=(1/inv)*s[7].z*h;
        const auto branch=sample(uv);
        const float amount=h/inv*(s[7].x+s[5].x+(shared.x-.5f)*s[5].y+(branch.x-.5f)*s[7].y);
        p+=amount*direction;p.z-=amount*.87f;
        return {p,glm::normalize(v.normal-glm::vec3(direction.x*amount,direction.y*amount,0)),v.tangent};
    }
    const float h=std::max(p.z-(1/inv)*s[4].w,0.f)*inv;
    const float angle=((s[5].z*2)*(shared.w-.5f)-s[5].z)*h;
    const float bend=((h*h)*(.5f/inv))*((shared.x-.5f)*s[5].y+s[5].x);
    // Match the captured fixed-point instance-X phase conversion.
    float phase=static_cast<float>(static_cast<std::int32_t>(world.x*131072.f))*0x1.83ab86p-8f;
    phase-=std::floor(phase);
    const float side=(((s[5].y*.5f)*(h*h))*(.5f/inv))*std::sin((phase+s[5].w)*7);
    const float x=p.x-side*direction.y+bend*direction.x,y=p.y+side*direction.x+bend*direction.y;
    p.x=x*std::cos(angle)+y*std::sin(angle);p.y=y*std::cos(angle)-x*std::sin(angle);p.z-=bend*.25f;
    const float wave=std::sin(v.position.z*6.28f*inv);
    const auto ripple=sample(glm::vec2(s[8])+world+glm::vec2(p)*s[8].w);
    const float rippleAmount=((s[9].y*v.extra[2].w)*s[1].z)*(ripple.y+.5f);
    p+=rippleAmount*(v.tangent+s[9].x*direction);
    const auto branchDirection=glm::normalize(glm::vec3(v.extra[2]));
    const float alignment=std::abs(glm::dot(branchDirection,direction));
    const float stiffness=1+(alignment*s[10].w-1)*(1-s[2].w);
    auto uv=glm::vec2(s[6])+world+s[6].w*glm::vec2(v.extra[1]);uv.x+=wave*s[7].z;
    const auto branch=sample(uv);
    auto adjusted=direction;const float factor=alignment*s[2].w;
    adjusted.x-=factor*direction.x;adjusted.y-=factor*direction.y;adjusted.z+=factor*(s[3].w-direction.z);
    adjusted=glm::normalize(adjusted);
    const float amount=((v.extra[1].w*s[1].y)*stiffness)*(branch.y*s[7].y+s[7].x);
    p+=amount*adjusted;
    p+=glm::cross(glm::cross(branchDirection,adjusted),adjusted)*(amount*.57f);
    const auto tangent=glm::normalize(v.tangent+glm::vec3(direction.x,direction.y,0)*(s[11].w*rippleAmount));
    return {p,v.normal,tangent};
}
glm::vec3 deformFoliage(const FoliageVertex& v,const FoliageWindState& s,glm::vec2 world,
    std::span<const glm::vec4> noise,int width,int height) {
    return deformFoliageFrame(v,s,world,noise,width,height).position;
}
}
