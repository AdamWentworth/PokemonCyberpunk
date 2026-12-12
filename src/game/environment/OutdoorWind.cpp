#include "game/environment/OutdoorWind.h"
#include "engine/render/RenderPhaseProfile.h"
#include <algorithm>
#include <cmath>
#include <limits>
namespace cyberpunk::environment {
void OutdoorWind::bind(const engine::render::gltf::scene::GltfSceneAsset& asset){
    shelters_.clear();
    for(unsigned node=0;node<asset.nodes.size();++node){
        const auto& n=asset.nodes[node];
        if(n.name!="Generated shell | preserved topology"&&n.name!="Bar shell repaired")continue;
        glm::vec3 low(std::numeric_limits<float>::max()),high(-std::numeric_limits<float>::max());bool found=false;
        for(const auto& p:asset.primitives)if(p.nodeIndex==int(node)&&p.boundsValid){
            for(unsigned corner=0;corner<8;++corner){
                glm::vec3 v;for(unsigned axis=0;axis<3;++axis)v[axis]=(corner&(1u<<axis))?p.boundsMax[axis]:p.boundsMin[axis];
                v=glm::vec3(n.defaultGlobal*glm::vec4(v,1));low=glm::min(low,v);high=glm::max(high,v);
            }found=true;
        }
        if(found&&glm::all(glm::greaterThan(high,low)))shelters_.push_back({low,high,.15f,8});
    }
}
void OutdoorWind::prepare(IRenderBackend& renderer,std::uint64_t owner,const engine::render::WorldEnvironmentLighting& e,
        std::array<float,3> camera,std::array<float,3> forward,const glm::vec3* actor,const glm::vec3* velocity){
    auto* field=dynamic_cast<engine::render::IWorldWindField*>(&renderer);
    if(!field)return;
    if(!e.enabled||!e.sharedWind){field->clearWorldWindField();return;}
    engine::render::WorldWindFieldInput input;input.owner=owner;input.wind=e.wind;
    input.camera={camera[0],camera[1],camera[2]};input.forward={forward[0],forward[1],forward[2]};input.shelters=shelters_;
    if(actor){
        engine::render::WorldWindImpulse body;
        body.a=*actor+glm::vec3(0,-.5f,0);body.b=*actor+glm::vec3(0,.7f,0);body.radius=1.2f;body.persistent=true;
        const float speed=velocity?glm::length(glm::vec2(velocity->x,velocity->z)):0;
        body.intensity=.2f+std::min(speed,8.f)*.2f;
        if(velocity&&speed>.001f)body.anchor=-glm::vec3(velocity->x,0,velocity->z)/speed*.25f;
        input.impulses.push_back(body);
    }
    engine::render::RenderPhaseScope phase(renderer,"wind");
    field->prepareWorldWindField(input);last_=e.wind;impulses_=input.impulses.size();
}
glm::vec2 OutdoorWind::characterWind(const engine::render::WorldWindSnapshot& wind, glm::vec3 position) const {
    const glm::vec2 velocity{wind.velocity[0], wind.velocity[1]};
    const float speed = glm::length(velocity);
    if (speed < 1e-6f) return {};

    // Sample the same upwind shelter and wake used for foliage. This avoids
    // reading the renderer's GPU wind volume back for a gameplay actor.
    const glm::vec3 ray = -glm::vec3(velocity.x, 0.f, velocity.y) / speed;
    float exposure = 1.f;
    for (const auto& shelter : shelters_) {
        float first = 0.f, last = shelter.wake;
        for (int axis = 0; axis < 3 && first <= last; ++axis) {
            if (std::abs(ray[axis]) < 1e-6f) {
                if (position[axis] < shelter.low[axis] || position[axis] > shelter.high[axis])
                    last = -1.f;
                continue;
            }
            const float a = (shelter.low[axis] - position[axis]) / ray[axis];
            const float b = (shelter.high[axis] - position[axis]) / ray[axis];
            first = std::max(first, std::min(a, b));
            last = std::min(last, std::max(a, b));
        }
        if (first <= last)
            exposure = std::min(exposure, std::lerp(shelter.transmission, 1.f,
                glm::smoothstep(0.f, std::max(shelter.wake, .001f), first)));
    }
    return velocity * exposure;
}

nlohmann::json OutdoorWind::state() const {
    return {{"seconds",last_.seconds},{"strength",last_.strength},{"gust",last_.gust},
        {"velocity",last_.velocity},{"generation",last_.generation},{"shelters",shelters_.size()},
        {"local_impulses",impulses_},{"volume_cells",64},{"volume_metres",32},
        {"producer","shared-flow-and-persistent-local-field"}};
}
}
