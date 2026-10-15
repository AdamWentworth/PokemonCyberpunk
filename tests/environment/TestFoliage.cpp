#define SDL_MAIN_HANDLED
#include "game/environment/OutdoorFoliage.h"
#include "game/environment/WorldEnvironment.h"
#include "game/environment/FoliageVisibility.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void check(bool v,const char* message){if(!v)throw std::runtime_error(message);}
template<class F> void rejected(F action){bool failed=false;try{action();}catch(const std::exception&){failed=true;}check(failed,"Invalid foliage input accepted");}
}
int main(int argc,char** argv) {
    try {
        using namespace cyberpunk::environment;
        const glm::mat4 identity(1);const FoliageViewBounds cube(glm::value_ptr(identity));
        check(cube.intersects({0,0,0},.1f)&&cube.intersects({1.05f,0,0},.1f),"Clipped an intersecting foliage bound");
        check(!cube.intersects({1.2f,0,0},.1f)&&!cube.intersects({0,0,-1.2f},.1f),"Foliage frustum plane sign");
        const auto projection=glm::perspective(glm::radians(60.f),16.f/9,.1f,160.f);
        const FoliageViewBounds perspective(glm::value_ptr(projection));
        check(perspective.intersects({0,0,-10},2)&&!perspective.intersects({0,0,10},2)&&!perspective.intersects({0,0,-170},2),"Perspective foliage bounds");
        std::array<float,20> c{};for(int i=0;i<20;++i)c[i]=i;
        check(foliageCurve(c,0)==0&&foliageCurve(c,1)==19&&foliageCurve(c,.5f)==9.5f,"Curve endpoints/interpolation");
        const std::array<glm::vec4,4> noise{glm::vec4(0),glm::vec4(1),glm::vec4(2),glm::vec4(3)};
        check(foliageNoise(noise,2,2,{.25f,.25f}).x==0&&foliageNoise(noise,2,2,{.5f,.5f}).x==1.5f,"Noise texel centers/interpolation");
        check(foliageNoise(noise,2,2,{-.25f,1.75f})==foliageNoise(noise,2,2,{.75f,.75f}),"Wrapped negative noise coordinates");
        for(int hz:{15,30,60,144}) {
            WorldEnvironment world;world.configure("noon");world.configureWeather("clear");
            for(int i=0;i<hz*10;++i)world.advance(1./hz,true);
            const auto s=world.snapshot();check(std::abs(s.animationSeconds-10)<1e-9,"Wind clock depends on frame rate");
            world.advance(3,false);check(world.snapshot().animationSeconds==s.animationSeconds,"Paused wind moved");
            check(std::abs(world.snapshot(.005,true).animationSeconds-10.005)<1e-9&&world.snapshot().animationSeconds==s.animationSeconds,"Interpolation mutated clock");
            world.advance(8200,true);check(std::abs(world.snapshot().animationSeconds-8210)<1e-8,"Wind clock wrapped with precipitation");
            world.reset();check(world.snapshot().animationSeconds==0,"Reset retained wind phase");
        }
        if(argc>1) {
            const std::filesystem::path root=argv[1];const auto asset=loadFoliageAsset(root);
            check(std::abs(asset.alphaCutoff-.3f)<1e-6f,"Source sagebrush cutoff lost");
            check(asset.color.size()+asset.colorMipData.size()<=6*1024*1024,"Foliage texture budget exceeded");
            const auto coverage=[&](const unsigned char* data,std::size_t pixels) {
                std::size_t visible=0;for(std::size_t i=0;i<pixels;++i)visible+=data[4*i+3]/255.f>=asset.alphaCutoff;
                return double(visible)/pixels;
            };
            const double nearCoverage=coverage(asset.color.data(),asset.color.size()/4);
            std::size_t offset=0;
            for(int w=asset.colorWidth/2,h=asset.colorHeight/2;w&&h;w/=2,h/=2) {
                const auto pixels=std::size_t(w)*h;
                check(offset+pixels*4<=asset.colorMipData.size(),"Incomplete foliage mip chain");
                if(w>=16&&h>=16)check(coverage(asset.colorMipData.data()+offset,pixels)>.9*nearCoverage,"Distant foliage alpha coverage collapsed");
                offset+=pixels*4;
            }
            check(offset==asset.colorMipData.size(),"Trailing foliage mip data");
            std::ifstream manifest(root/"manifest.json");const auto j=nlohmann::json::parse(manifest);
            std::ifstream reference(root/"reference.f32",std::ios::binary);check(bool(reference),"Missing independent shader reference");
            float worst=0;std::size_t comparisons=0;
            for(const auto& c:j.at("reference_cases")) {
                const auto s=asset.wind.state(c.at("strength"),c.at("seconds"),{.35f,.93675f,0});
                for(const auto& v:asset.vertices) {
                    std::array<float,3> expected{};check(bool(reference.read(reinterpret_cast<char*>(expected.data()),12)),"Short shader reference");
                    const auto p=deformFoliage(v,s,{213.217f,-176.321f},asset.noise,asset.noiseWidth,asset.noiseHeight);
                    for(int i=0;i<3;++i){check(std::isfinite(p[i]),"Nonfinite deformed vertex");worst=std::max(worst,std::abs(p[i]-expected[i]));}
                    ++comparisons;
                }
            }
            check(reference.peek()==std::char_traits<char>::eof(),"Trailing shader reference bytes");
            check(worst<3e-5f,"C++ deformation differs from retained DXIL instruction evaluator");
            rejected([&]{asset.wind.state(.5,std::numeric_limits<double>::quiet_NaN(),{0,1,0});});
            rejected([&]{asset.wind.state(2,0,{0,1,0});});rejected([&]{asset.wind.state(.5,0,{0,0,0});});
            std::cout<<"Source shader comparisons: "<<comparisons<<", max coordinate error: "<<worst<<" m\n";
        }
        if(argc>2) {
            DesertVegetation vegetation(argv[2]);const auto state=vegetation.state();
            check(state.at("plants").get<int>()>100&&state.at("plants").get<int>()<=2048,"Mixed vegetation instance budget");
            check(state.at("species").size()==4&&state.at("texture_payload_bytes").get<std::size_t>()<24*1024*1024,"Vegetation texture/species contract");
            check(!state.at("distance_cull").get<bool>(),"Unexpected short foliage cutoff");
        }
        std::cout<<"Foliage CPU contracts passed\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
