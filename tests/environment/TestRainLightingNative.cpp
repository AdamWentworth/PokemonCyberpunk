#include "support/ShaderFixture.h"
int main(int argc,char** argv)try{
    using namespace shader_fixture;
    check(argc==2,"Expected d3d12 or vulkan");
    auto body=read(CYBERPUNK_RAIN_HLSL);
    const auto replace=[&](const std::string& from,const std::string& to){
        std::size_t at=0;check(body.find(from)!=std::string::npos,"Production rain sampling contract changed: "+from);
        while((at=body.find(from,at))!=std::string::npos){body.replace(at,from.size(),to);at+=to.size();}
    };
    // Keep production equations intact; analytic texture samples isolate the
    // consumer from the independently qualified native lighting/map producers.
    replace("gTex.Sample(gSampCC,","fixtureMask(");replace("gTex.Sample(gSampRR,","fixtureMask(");
    replace("gTex.SampleLevel(gLinearCC,","fixtureMask(");replace("gTex.SampleLevel(gLinearRR,","fixtureMask(");
    replace("gLightProjectionTex.Load(","fixtureDepth(");
    replace("gEmissiveTex.SampleLevel(gLinearCC,","fixtureVolume(");
    auto source=read(CYBERPUNK_RAIN_FIXTURE);
    const std::string marker="// PRODUCTION_RAIN";const auto at=source.find(marker);
    check(at!=std::string::npos,"Fixture injection marker");
    source.replace(at,marker.size(),body);
    const auto values=run(argv[1],source,CYBERPUNK_RAIN_SPV);
    double worst=0;
    for(unsigned i=0;i<32;++i){
        const double depth=double(i%8)*4+.1,day=double(i/8)/3.;
        std::array<double,3> light{1,1,1};double gain=.1;
        if(i<24){
            const double slice=std::clamp(std::sqrt(depth/32.)*8-.5,0.,7.);
            // Four-by-four slices, eight across. Bilinear XY and explicit Z
            // interpolation of this affine texture has a closed-form value.
            const std::array<double,3> energy{((1.+4*slice)/32)*.001*.8,.75*.002*.8,.003*.8};
            double norm=0,total=0;for(double x:energy){norm+=x*x;total+=x;}norm=std::sqrt(norm);
            for(unsigned c=0;c<3;++c)light[c]=energy[c]/norm;
            gain=std::min(total*(3+147*std::pow(std::abs(2*(day-.5)),5)),.1);
        }
        const bool isNear=(i%2)==0;const double mask=isNear?std::array<double,3>{.2,.4,.8}[i%3]:1.;
        const double alpha=mask*std::max(.005,std::clamp(.6*gain,0.,1.))*.9;
        for(unsigned c=0;c<4;++c){
            const double expected=c==3?alpha:std::max(light[c]*(isNear?9.5:1.64383602),.01)*alpha;
            const double actual=values[i*8+c],error=std::abs(expected-actual);
            check(std::isfinite(actual)&&error<2e-6,"Rain lighting/alpha case "+std::to_string(i)+" channel "+std::to_string(c)+": "+std::to_string(actual)+" expected "+std::to_string(expected));
            worst=std::max(worst,error);
        }
    }
    std::cout<<"PASS 32 independent rain pixel cases: spatial lookup, Z interpolation, time of day, near/far masks, coverage and legacy isolation; max error "<<worst<<"\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
