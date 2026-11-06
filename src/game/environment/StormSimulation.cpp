#include "game/environment/StormSimulation.h"
#include <fstream>
namespace cyberpunk::environment {
namespace {
std::vector<engine::render::WeatherParticleEmitter> load(const std::filesystem::path& p,bool local){
    if(!std::filesystem::is_regular_file(p)||std::filesystem::file_size(p)>4000000)
        throw std::runtime_error("Missing or oversized prepared storm particles: "+p.string());
    std::ifstream f(p);nlohmann::json j;f>>j;
    auto all=engine::render::parseWeatherParticles(j);
    std::erase_if(all,[local](const auto& e){return e.local!=local;});
    // Retain the prepared effect's particles and timing, but fit its near layers
    // to an on-foot camera instead of the source's 30–60 m desert shell.
    for(auto& e:all)if(e.name.starts_with("e_sandstorm_inside/")){
        const auto name=e.name.substr(e.name.find('/')+1);
        float inner=3,outer=16,size=.55f;
        if(name=="desert_dust_ground"){inner=2;outer=12;size=.8f;}
        else if(name.starts_with("desert_dust_soft_blur")){inner=14;outer=24;size=.45f;}
        else if(name=="desert_dust_main"){inner=7;outer=18;size=.45f;}
        else if(name=="desert_dust_floaters"){inner=2;outer=14;size=1;}
        for(auto& m:e.modules){
            if(m.op==engine::render::WeatherParticleOp::Sphere){
                for(auto& v:m.a.values)v.x=inner;
                for(auto& v:m.b.values)v.x=outer;
            }else if(m.op==engine::render::WeatherParticleOp::Size){
                for(auto& v:m.a.values)v*=size;
            }else if(m.op==engine::render::WeatherParticleOp::Box){
                for(auto& v:m.a.values)v*=.35f;
            }
        }
    }
    return all;
}
}
StormSimulation::StormSimulation(const std::filesystem::path& p,
        const engine::render::WorldEnvironmentLighting& e,glm::vec3 camera,bool indoors,unsigned quality)
    :particles_(load(p,false)),front_(load(p,true)){advance(e,camera,indoors,quality);}
void StormSimulation::advance(const engine::render::WorldEnvironmentLighting& e,
        glm::vec3 camera,bool indoors,unsigned quality){
    const glm::vec3 observer(camera.x,-camera.z,camera.y);
    const glm::vec3 wind(e.wind.velocity[0],-e.wind.velocity[1],0);
    if(generation_!=e.dustGeneration){
        generation_=e.dustGeneration;start_=last_=e.animationSeconds;anchor_=observer;anchor_.z=0;
        direction_=glm::length(wind)>1e-5f?glm::normalize(wind):glm::vec3(0,-1,0);
        rotation_=glm::mat3(direction_,glm::vec3(-direction_.y,direction_.x,0),glm::vec3(0,0,1));
        frontClock_.start();
    }
    const double elapsed=e.animationSeconds-start_;
    // The source effect is independently placed. Outskirt Stand binds a front
    // 1 km upwind, advancing with the storm's 20 m/s wind through this location.
    const auto origin=anchor_+direction_*float(-1000+std::min(elapsed,100.)*20);
    if(!e.dustEffectActive||(e.blowingDustWeight<=0&&elapsed>1)||elapsed>=80)frontClock_.finish();
    frontClock_.advance(e.animationSeconds-last_);last_=e.animationSeconds;
    front_.advanceView(e.animationSeconds,e.dustGeneration,float(frontClock_.seconds()),
        frontClock_.active(),glm::vec3(0),glm::transpose(rotation_)*(observer-origin),
        glm::transpose(rotation_)*wind,quality);
    particles_.advance(e.animationSeconds,e.dustGeneration,float(e.dustEffectSeconds),
        e.dustEffectActive&&!indoors,{camera.x,-camera.z,camera.y},
        {e.wind.velocity[0],-e.wind.velocity[1],0},quality);
    auto f=std::make_shared<engine::render::WeatherParticleFrame>();
    f->seconds=e.animationSeconds;f->generation=e.dustGeneration;f->discontinuities=particles_.discontinuities();
    f->emitters.reserve(particles_.states().size());
    for(const auto& s:particles_.states())f->emitters.push_back(s.particles);
    for(const auto& state:front_.states()){
        auto& output=f->emitters.emplace_back(state.particles);
        for(auto& p:output){p.position=origin+rotation_*p.position;p.velocity=rotation_*p.velocity;}
    }
    f->discontinuities+=front_.discontinuities();
    frame_=std::move(f);
}
}
