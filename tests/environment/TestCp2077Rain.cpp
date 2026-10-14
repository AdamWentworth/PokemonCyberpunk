#include "game/environment/Cp2077Rain.h"
#include "game/environment/WorldEnvironment.h"
#include <glm/gtc/type_ptr.hpp>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace cyberpunk::environment;
#define CHECK(x) do {if(!(x))throw std::runtime_error(std::to_string(__LINE__)+": " #x);} while(false)
template<class F> void rejects(F function) {bool failed=false;try{function();}catch(const std::exception&){failed=true;}CHECK(failed);}
int main(int argc,char** argv) {
    try {
        CHECK(argc==2);const std::filesystem::path package=argv[1];Cp2077Rain rain(package);
        const glm::mat4 vp(1);const glm::vec3 camera(0,1.6f,0);
        engine::render::WorldEnvironmentLighting e;e.enabled=true;e.rainIntensity=1;e.precipitationSeconds=3;
        e.precipitationSeed=417;e.ambientRadiance={.2f,.2f,.2f};
        const auto plane=[](float height){return [height](glm::vec3 p,glm::vec3 d)->std::optional<engine::render::RainHit>{
            const float t=(height-p.y)/d.y;if(t<0||t>1)return {};
            return engine::render::RainHit{p+d*t,{0,1,0},t};
        };};
        rain.build(e,camera,glm::value_ptr(vp),plane(0));
        CHECK(rain.state()["source_near_triangles"]==21845);CHECK(rain.state()["source_far_triangles"]==15000);
        CHECK(rain.state()["drops"].get<int>()>100);CHECK(rain.state()["far_triangles"].get<int>()>0);
        CHECK(rain.state()["impacts"].get<int>()>0);CHECK(rain.state()["queries"].get<int>()<2500);
        const std::vector<IRenderBackend::WorldMeshVertex> frozen(rain.nearVertices().begin(),rain.nearVertices().end());
        rain.build(e,camera,glm::value_ptr(vp),plane(0));
        CHECK(rain.nearVertices().size()==frozen.size());CHECK(std::memcmp(frozen.data(),rain.nearVertices().data(),frozen.size()*sizeof(frozen[0]))==0);
        for(const auto& v:rain.nearVertices())CHECK(v.y>0&&std::isfinite(v.x)&&v.a>=0&&v.a<=1);
        for(const auto& v:rain.splashVertices())CHECK(v.y>=.007f&&v.y<.07f);
        e.precipitationSeconds+=1./60;rain.build(e,camera,glm::value_ptr(vp),plane(0));
        CHECK(rain.nearVertices().size()!=frozen.size()||std::memcmp(frozen.data(),rain.nearVertices().data(),frozen.size()*sizeof(frozen[0]))!=0);
        rain.build(e,camera,glm::value_ptr(vp),plane(10));CHECK(rain.nearVertices().empty());CHECK(rain.splashVertices().empty());
        e.rainIntensity=0;rain.build(e,camera,glm::value_ptr(vp),plane(0));CHECK(rain.nearVertices().empty());CHECK(rain.state()["far_triangles"]==0);
        e.rainIntensity=1;e.enabled=false;rain.build(e,camera,glm::value_ptr(vp),plane(0));CHECK(rain.nearVertices().empty());
        e.enabled=true;
        for(int n=0;n<100;++n){e.precipitationSeconds=n*180.37;rain.build(e,{float(n%7),1.6f,float(n%9)},glm::value_ptr(vp),plane(0));
            CHECK(rain.nearVertices().size()<=65535);CHECK(rain.splashVertices().size()<=480);}
        WorldEnvironment world;world.configure("noon");world.configureWeather("clear");
        const auto rebuild=[&]{rain.build(world.snapshot(),camera,glm::value_ptr(vp),plane(0));};
        rebuild();CHECK(rain.nearVertices().empty());
        world.transitionWeather("overcast",2);
        float previousIntensity=0;
        for(int n=0;n<8;++n){world.advance(.25,true);rebuild();const float intensity=rain.state()["intensity"];
            CHECK(intensity>=previousIntensity);previousIntensity=intensity;}
        CHECK(rain.state()["intensity"]==1);CHECK(rain.state()["drops"].get<int>()>100);
        const auto paused=rain.state();world.advance(8,false);rebuild();CHECK(rain.state()==paused);
        world.transitionWeather("clear",2);world.advance(2,true);rebuild();CHECK(rain.nearVertices().empty());
        world.reset();rebuild();CHECK(rain.state()["clock"]==0);CHECK(rain.nearVertices().empty());
        world.configureWeather("cycle",417,180);int wetSamples=0,drySamples=0;
        for(int n=0;n<36;++n){world.advance(5,true);rebuild();
            if(rain.state()["intensity"].get<float>()>.5f)++wetSamples;
            if(rain.state()["intensity"]==0)++drySamples;}
        CHECK(wetSamples>0&&drySamples>0);
        e.precipitationSeconds=std::numeric_limits<double>::quiet_NaN();rejects([&]{rain.build(e,camera,glm::value_ptr(vp),plane(0));});
        rejects([&]{Cp2077Rain missing(package/"missing");});
        const auto temp=std::filesystem::temp_directory_path()/("cp2077-rain-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directory(temp);
        try {
            for(const auto& file:std::filesystem::directory_iterator(package))if(file.is_regular_file())std::filesystem::copy_file(file.path(),temp/file.path().filename());
            {std::ofstream corrupt(temp/"rain_system_drop_coverage.png",std::ios::binary|std::ios::app);corrupt.put('!');}
            rejects([&]{Cp2077Rain corrupt(temp);});
            std::filesystem::remove_all(temp);
        } catch(...) {std::filesystem::remove_all(temp);throw;}
        std::cout<<"PASS CP2077 source geometry, support, dry, pause, motion, weather transitions/cycle/reset, bounds, finite inputs and corrupt package\n";
        return 0;
    } catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
