#pragma once
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>

namespace cyberpunk::environment::cp2077 {
inline float saturate(float v) { return std::clamp(v,0.f,1.f); }
inline float fract(float v) { return v-std::floor(v); }
// DXIL Round_ne: ties to even, including negative cell boundaries.
inline float roundEven(float v) {
    const float lo=std::floor(v), part=v-lo;
    return part<.5f?lo:part>.5f?lo+1:std::fmod(std::abs(lo),2.f)==0?lo:lo+1;
}
inline float anchorHash(glm::vec2 a) {
    const glm::vec2 p{fract(a.x*.1031f),fract(a.y*.1031f)};
    const float d=p.x*(p.y+33.33f)+p.y*(p.x+33.33f)+p.x*(p.x+33.33f);
    return fract((p.x+p.y+2*d)*(p.x+d));
}
inline float phase(float time,float hash,float speed) { return fract(time*2*(.3f+.7f*hash)*speed-hash); }
inline float shelter(float height,float encoded) {
    const float roof=(1-encoded)*16000-8000;
    return saturate((std::max(0.f,height-roof)-.5f)*.5f);
}
inline float softIntersection(float scene,float fragment) {
    return saturate((std::max(0.f,scene-fragment)-.001f)*.8333333134651184f);
}
struct Parameters { float speed,scale,windStrength,windSkew,windMovement,height,distance,radius; bool near; };
inline constexpr Parameters near{1,.209999993f,.00100000005f,.200000003f,.75f,2,5,3,true};
inline constexpr Parameters far{.100000001f,6.64383602f,0,.119999997f,.100000001f,15,30,35,false};
struct Motion { glm::vec3 position,center; float phase; };
struct CardFrame { glm::vec3 anchor,center,front,side,up; float phase,size; };
// Source Z-up coordinates. Wind.xy is b0[9].xy, integratedWind is b0[9].zw.
// CPU port of VS 8167ca6015874cb3, SSA 89-371; MovementStrength=0 in both emitters.
inline CardFrame cardFrame(glm::vec3 anchor,glm::vec3 camera,
                     glm::vec2 wind,glm::vec2 integratedWind,float noiseBlue,float time,const Parameters& p) {
    anchor.x+=wind.x*100*noiseBlue*p.windStrength;
    anchor.y+=wind.y*100*noiseBlue*p.windStrength;
    const float f=phase(time,anchorHash(glm::vec2(anchor)),p.speed);
    float z=anchor.z+(p.height-f)*p.distance;
    z+=p.distance*roundEven((camera.z-z-.5f*p.distance+p.height)/p.distance);
    const float upper=1-(std::clamp(z,camera.z,camera.z+p.height)-camera.z)/p.height;
    const float lower=1-(std::clamp(z,camera.z-p.distance+p.height,camera.z)-camera.z)/(p.distance-p.height);
    const glm::vec2 skew=wind*(-10*p.windSkew);
    const glm::vec2 shift=skew*(p.height*upper+(p.distance-p.height)*lower)-100.f*integratedWind*p.windMovement;
    glm::vec2 xy=glm::vec2(anchor)-shift;
    for(int i=0;i<2;++i) xy[i]+=2*p.radius*roundEven((camera[i]-xy[i])/(2*p.radius));
    const float horizontal=glm::length(xy-glm::vec2(camera));
    const float size=1+(std::clamp(horizontal,1.f,p.radius)-1)*2.5f/(p.radius-1);
    const glm::vec3 up=glm::normalize(glm::vec3(skew*p.height,p.height));
    const glm::vec3 delta=glm::vec3(xy,z)-camera;
    const glm::vec3 view=glm::dot(delta,delta)>1.e-12f?glm::normalize(delta):glm::vec3(0,1,0);
    glm::vec3 side=glm::cross(view,up);
    // Defined adapter for a degenerate camera/anchor alignment (retail is undefined).
    side=glm::dot(side,side)>1.e-12f?glm::normalize(side):glm::vec3(1,0,0);
    const glm::vec3 front=glm::normalize(glm::cross(side,up));
    return {anchor,glm::vec3(xy,z),front,side,up,f,size};
}
inline Motion applyCard(glm::vec3 position,const CardFrame& frame,const Parameters& p) {
    glm::vec3 shape=position-frame.anchor;
    if(p.near) shape*=glm::vec3(.3f,.3f,2.4f)*frame.size;
    shape=(frame.front*shape.x+frame.side*shape.y+frame.up*shape.z)*(p.near?.007f:.015f)*p.scale;
    return {frame.center+shape,frame.center,frame.phase};
}
inline Motion motion(glm::vec3 position,glm::vec3 anchor,glm::vec3 camera,
                     glm::vec2 wind,glm::vec2 integratedWind,float noiseBlue,float time,const Parameters& p) {
    return applyCard(position,cardFrame(anchor,camera,wind,integratedWind,noiseBlue,time,p),p);
}
}
