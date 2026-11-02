#include "support/ShaderFixture.h"
#undef near
#undef far
#include "game/environment/Cp2077RainMath.h"
int main(int argc,char** argv)try{
    using namespace shader_fixture;namespace cp=cyberpunk::environment::cp2077;
    check(argc==2,"Expected d3d12 or vulkan");
    auto source=read(CYBERPUNK_RAIN_MOTION_FIXTURE);
    const std::string marker="// PRODUCTION_MOTION";const auto at=source.find(marker);
    check(at!=std::string::npos,"Fixture injection marker");source.replace(at,marker.size(),read(CYBERPUNK_RAIN_MOTION));
    const auto replace=[&](const std::string& from,const std::string& to){std::size_t n=0;while((n=source.find(from,n))!=std::string::npos){source.replace(n,from.size(),to);n+=to.size();}};
    replace("ivec2(63)","ivec2(63,63)");replace("ivec2(0)","ivec2(0,0)");
    source="#define ivec2 int2\n#define uvec4 uint4\n#define fract frac\n#define mix lerp\n"+source;
    const auto values=run(argv[1],source,CYBERPUNK_RAIN_MOTION_SPV);
    double worst=0;
    for(unsigned i=0;i<32;++i){
        const bool near=i%2==0;const auto& p=near?cp::near:cp::far;
        const glm::vec3 anchor(.2f*i+1,.13f*i-2,.4f),camera(0,0,2);
        const auto result=cp::motion(anchor+glm::vec3(.12f,.07f,-.04f),anchor,camera,{.18f,.05f},{-.7f+.01f*i,.55f},.125f,7.125f,p);
        const glm::vec3 world(result.position.x,result.position.z,-result.position.y);
        float hash=cp::fract(float(i*17+3)*.1031f);hash=hash*(hash+33.33f);hash=cp::fract(2*(hash*hash));
        const float depth=std::abs(world.z)+3,opacity=near?.6f+.4f*hash:.75f;
        float scalar=cp::saturate((depth-(near?.01f:2.5f))*(near?.40160644f:.03076923f))*.8f*opacity;
        if(!near)scalar*=cp::saturate((result.center.z-(camera.z-3+p.height))/(3-p.height));
        const float encoded=32768.f/65535.f,cover=cp::shelter(world.y,encoded);
        const std::array<float,8> expected{world.x,world.y,world.z,cp::saturate(scalar),cover,depth,hash,result.phase};
        for(unsigned c=0;c<8;++c){
            const double error=std::abs(double(values[i*8+c])-expected[c]);
            check(std::isfinite(values[i*8+c])&&error<.001,"Rain motion case "+std::to_string(i)+" component "+std::to_string(c)+" actual "+std::to_string(values[i*8+c])+" expected "+std::to_string(expected[c]));
            worst=std::max(worst,error);
        }
    }
    std::cout<<"PASS 32 native near/far card cases: group hash, integrated wind, billboard frame, quantized shelter, depth coverage; max error "<<worst<<"\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
