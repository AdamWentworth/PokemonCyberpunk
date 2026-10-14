#include "game/environment/Cp2077RainV2.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cstring>
#include <chrono>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace cyberpunk::environment;
#define CHECK(x) do { if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+": " #x); } while(false)
template<class F> void rejects(F function) { bool failed=false;try { function(); } catch(const std::exception&) {failed=true;}CHECK(failed); }
glm::vec3 vector(const nlohmann::json& value) { return {value[0].get<float>(),value[1].get<float>(),value[2].get<float>()}; }
int main(int argc,char** argv) {
    try {
        CHECK(argc==3||argc==4);
        CHECK(cp2077::roundEven(.5f)==0&&cp2077::roundEven(1.5f)==2&&cp2077::roundEven(2.5f)==2);
        CHECK(cp2077::roundEven(-.5f)==0&&cp2077::roundEven(-1.5f)==-2&&cp2077::roundEven(-2.5f)==-2);
        CHECK(cp2077::shelter(.5f,.5f)==0&&cp2077::shelter(2.5f,.5f)==1&&cp2077::shelter(1.5f,.5f)==.5f);
        CHECK(cp2077::softIntersection(1,2)==0&&cp2077::softIntersection(3.202f,2)==1);
        CHECK(std::abs(cp2077::softIntersection(2.601f,2)-.5f)<.00001f);
        std::ifstream vectors(argv[2]);nlohmann::json fixture;vectors>>fixture;
        for(const auto& c:fixture.at("cases")) {
            const auto& p=c.at("parameters");
            const cp2077::Parameters parameters{p["speed"],p["scale"],p["windStrength"],p["windSkew"],p["windMovement"],p["height"],p["distance"],p["radius"],p["near"]};
            const auto moved=cp2077::motion(vector(c["position"]),vector(c["anchor"]),vector(c["camera"]),
                {c["wind"][0],c["wind"][1]},{c["integratedWind"][0],c["integratedWind"][1]},c["noiseBlue"],c["time"],parameters);
            const auto expected=vector(c["expected"]);
            if(glm::length(moved.position-expected)>.001f) {
                std::cerr<<"DXIL vector mismatch "<<c.dump()<<" actual="<<moved.position.x<<","<<moved.position.y<<","<<moved.position.z<<'\n';
                return 1;
            }
        }
        const std::filesystem::path package(argv[1]);Cp2077RainV2 rain(package);
        const glm::vec3 camera(0,1.6f,0);
        const auto vp=glm::perspective(glm::radians(60.f),16.f/9,.1f,200.f)*glm::lookAt(camera,camera+glm::vec3(0,0,-1),{0,1,0});
        engine::render::WorldEnvironmentLighting e;e.enabled=true;e.rainIntensity=1;e.precipitationSeconds=3;e.ambientRadiance={.2f,.2f,.2f};
        const auto plane=[](float height) {return [height](glm::vec3 p,glm::vec3 d)->std::optional<engine::render::RainHit> {
            const float t=(height-p.y)/d.y;if(t<0||t>1) return {};return engine::render::RainHit{p+d*t,{0,1,0},t};
        };};
        rain.build(e,camera,glm::value_ptr(vp),plane(0));
        CHECK(rain.state()["drops"]==21845&&rain.state()["far_triangles"]==15000&&rain.state()["queries"]==2048);
        if(argc==4&&std::string(argv[3])=="--benchmark") {
            const auto start=std::chrono::steady_clock::now();
            for(int i=0;i<200;++i) { e.precipitationSeconds+=1./60;rain.build(e,camera,glm::value_ptr(vp),plane(0)); }
            std::cout<<"CPU build mean ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/200<<'\n';
            return 0;
        }
        CHECK(rain.state()["impacts"]==0&&rain.state()["wind_lod"]==3);
        const std::vector<IRenderBackend::WorldMeshVertex> frozen(rain.nearVertices().begin(),rain.nearVertices().end());
        rain.build(e,camera,glm::value_ptr(vp),plane(0));CHECK(rain.state()["queries"]==0);
        CHECK(std::memcmp(frozen.data(),rain.nearVertices().data(),frozen.size()*sizeof(frozen[0]))==0);
        std::size_t visible=0,covered=0;
        for(const auto& v:rain.nearVertices()) {
            CHECK(std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z)&&std::isfinite(v.sourceUv2U));
            CHECK(v.sourceUv1V>=0&&v.sourceUv1V<=1&&v.sourceUv2V==0);
            if(v.sourceUv1V>0) ++visible;else ++covered;
        }
        CHECK(visible>100&&covered>100);
        e.precipitationSeconds+=1./60;rain.build(e,camera,glm::value_ptr(vp),plane(0));
        CHECK(std::memcmp(frozen.data(),rain.nearVertices().data(),frozen.size()*sizeof(frozen[0]))!=0);
        Cp2077RainV2 roof(package);roof.build(e,camera,glm::value_ptr(vp),plane(20));
        for(const auto& v:roof.nearVertices()) CHECK(v.sourceUv1V==0);
        e.rainIntensity=0;rain.build(e,camera,glm::value_ptr(vp),plane(0));CHECK(rain.state()["drops"]==0&&rain.state()["queries"]==0);
        e.rainIntensity=.0005f;rain.build(e,camera,glm::value_ptr(vp),plane(0));CHECK(rain.state()["drops"]==0);
        e.rainIntensity=1;e.enabled=false;rain.build(e,camera,glm::value_ptr(vp),plane(0));CHECK(rain.state()["far_triangles"]==0);
        e.enabled=true;e.precipitationSeconds=std::numeric_limits<double>::quiet_NaN();
        rejects([&] {rain.build(e,camera,glm::value_ptr(vp),plane(0));});
        rejects([&] {Cp2077RainV2 missing(package/"missing");});
        std::cout<<"PASS v2: six independent DXIL vectors; wrap ties; depth/shelter ramps; geometry; authored wind; dry/pause/motion; roof; finite inputs\n";
        return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
