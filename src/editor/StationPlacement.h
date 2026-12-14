#pragma once

#include "engine/editor/EditorSceneTransforms.h"
#include "game/field/presentation/StationStaticMeshes.h"

#include <algorithm>
#include <cmath>

namespace cyberpunk::editor {

inline constexpr float placementSlop=.002f;

// Test the measured silhouette and the spans between its extremes against
// the same support as the center. Other shelves below a lip do not count.
template<class Sample>
void checkStationRim(const std::array<glm::vec3,8>& rim,glm::vec3 center,float bottom,
                     Sample sample,engine::editor::ScenePlacementCheck& result) {
    const float gap=bottom-center.y;
    result.gap=std::abs(gap)<=placementSlop?0.f:gap;
    auto check=[&](glm::vec3 edge) {
        // Pull the query in by at most a fraction of a millimeter to
        // include a flush shelf edge despite triangle roundoff.
        edge.y=center.y;
        const auto delta=center-edge;
        edge+=delta*std::min(.01f,.00025f/std::max(.00025f,glm::length(delta)));
        const auto hit=sample(edge+glm::vec3(0,placementSlop,0));
        ++result.samples;
        if(hit && std::abs(*hit-center.y)<=placementSlop) ++result.supported;
    };
    for(std::size_t i=0;i<rim.size();++i) {
        const auto a=rim[i],b=rim[(i+1)%rim.size()];
        const glm::vec2 span{b.x-a.x,b.z-a.z};
        if(glm::dot(span,span)<1e-10f) continue;
        check(a);
        check((a+b)*.5f);
    }
}

// Follow StationActorRuntime's hinge pivot, scale and yaw. Expand between
// samples by the largest arc a point can travel to the closest sample.
inline bool stationDoorCrosses(const field::StationActor& door,glm::vec3 low,glm::vec3 high) {
    const auto* parts=std::get_if<engine::scene::ActorComponents>(&door.settings);
    if(!door.enabled || !parts || !parts->hinge || !parts->mesh) return false;
    const auto& mesh=*parts->mesh;
    const auto half=mesh.half*mesh.scale;
    const auto center=(low+high)*.5f,extent=(high-low)*.5f;
    const float reach=glm::length(half*2.f);
    if(glm::distance(center,door.position)>reach+glm::length(extent)) return false;
    const float sweep=parts->hinge->swing;
    const int steps=std::max(1,int(std::ceil(std::abs(sweep)/2.f)));
    const float pad=reach*glm::radians(std::abs(sweep)/float(steps))*.5f;
    for(int step=0;step<=steps;++step) {
        const auto axes=glm::mat3_cast(engine::scene::staticMeshRotation(mesh,sweep*float(step)/float(steps)));
        const auto local=glm::transpose(axes)*(center-door.position)-glm::vec3(half.x,half.y,0);
        const auto projected=glm::transpose(glm::mat3(glm::abs(axes[0]),glm::abs(axes[1]),glm::abs(axes[2])))*extent;
        if(glm::all(glm::lessThanEqual(glm::abs(local),half+projected+glm::vec3(pad)))) return true;
    }
    return false;
}

} // namespace cyberpunk::editor
