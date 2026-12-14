#pragma once

#include "engine/editor/EditorSceneTransforms.h"
#include "game/field/presentation/StationStaticMeshes.h"

#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

namespace cyberpunk::editor {

using field::presentation::stationContactSlop;

// A tilted shelf can pass above the lowest world-space corner at the ray
// center. Shallow tilts keep a usable bottom-center pivot above that shelf.
inline glm::vec3 stationCastStart(const engine::scene::StaticMesh& mesh,glm::vec3 pivot,glm::vec3 low,glm::vec3 high) {
    const auto up=engine::scene::staticMeshRotation(mesh)*glm::vec3(0,1,0);
    if(up.y>=.98f && (std::abs(up.x)>.00001f||std::abs(up.z)>.00001f))
        return pivot+glm::vec3(0,.001f,0);
    return field::presentation::stationSnapStart(low,high);
}

inline glm::vec3 stationSupportNormal(const engine::render::gltf::scene::PaintSurfaceHit* hit,
                                      std::optional<glm::vec3> terrain) {
    if(hit&&hit->normal.y>=.98f&&(!terrain||terrain->y<=hit->position.y)) return hit->normal;
    return {0,1,0};
}

// Lowest projected vertex, expressed as a height at the center ray. Sliding
// vertically by the gap brings the lowest contact to the support plane.
inline float stationContactHeight(const field::presentation::StationImport& model,
        const engine::scene::StaticMesh& mesh,glm::vec3 pivot,float low,glm::vec3 from,glm::vec3 normal) {
    if(normal.x==0&&normal.z==0) return low;
    const auto axes=glm::mat3_cast(engine::scene::staticMeshRotation(mesh))*mesh.scale;
    const auto local=glm::transpose(axes)*normal;
    const auto origin=field::presentation::stationImportOrigin(model);
    float projection=std::numeric_limits<float>::max();
    for(const auto& part:model.asset->primitives) {
        for(const auto index:part.indices) {
            const auto& v=part.vertices[index];
            projection=std::min(projection,glm::dot(local,glm::vec3(v.x,v.y,v.z)-origin));
        }
    }
    return from.y+(projection+glm::dot(pivot-from,normal))/normal.y;
}

// Clip obstacles in the item's local axes. A world-aligned box around
// a tilted bottle would cut through the very shelf it rests on.
struct StationClearanceBox {
    glm::mat4 fromWorld;
    glm::vec3 low,high;
    engine::render::gltf::scene::PaintMeshView item;
    std::optional<engine::render::gltf::scene::MeshSurfaceIndex> index;
    bool crosses(engine::render::gltf::scene::PaintMeshView view) {
        view.placement=fromWorld*view.placement;
        if(view.asset==item.asset) {
            bool same=true;
            for(int i=0;i<4;++i) same&=glm::length(view.placement[i]-item.placement[i])<.00001f;
            if(same) return true;
        }
        if(!meshSurfaceIntersectsBox(view,low,high)) return false;
        if(!index) index.emplace(item);
        return index->crosses(view);
    }
};

inline StationClearanceBox stationClearanceBox(const field::presentation::StationImport& model,
        const engine::scene::StaticMesh& mesh,glm::vec3 pivot) {
    const auto inverse=glm::transpose(glm::mat4_cast(engine::scene::staticMeshRotation(mesh)));
    const auto origin=field::presentation::stationImportOrigin(model);
    const auto inset=glm::min(glm::vec3(stationContactSlop),(model.maximum-model.minimum)*mesh.scale*.1f);
    static constexpr std::array<glm::mat4,1> unit{glm::mat4(1)};
    const auto local=glm::scale(glm::mat4(1),glm::vec3(mesh.scale))*glm::translate(glm::mat4(1),-origin);
    return {inverse*glm::translate(glm::mat4(1),-pivot),(model.minimum-origin)*mesh.scale+inset,
            (model.maximum-origin)*mesh.scale-inset,{model.asset.get(),unit,local,{}},{}};
}

// Test the measured silhouette and the spans between its extremes against
// the same support as the center. Other shelves below a lip do not count.
inline void checkStationRim(const std::array<glm::vec3,8>& rim,glm::vec3 center,float bottom,
        const engine::render::gltf::scene::PaintMeshView& view,engine::editor::ScenePlacementCheck& result,
        glm::vec3 normal={0,1,0},const engine::scene::LandscapeTerrain* terrain=nullptr) {
    std::array<engine::render::gltf::scene::PaintSurfaceRay,16> storage;
    result.samples=result.supported=0;
    const float gap=bottom-center.y;
    result.gap=std::abs(gap)<=stationContactSlop?0.f:gap;
    auto check=[&](glm::vec3 edge) {
        // Pull the query in by at most a fraction of a millimeter to
        // include a flush shelf edge despite triangle roundoff.
        edge.y=center.y;
        const auto delta=center-edge;
        edge+=delta*std::min(.01f,.00025f/std::max(.00025f,glm::length(delta)));
        edge.y-=glm::dot(edge-center,normal)/normal.y;
        storage[result.samples++]={edge+glm::vec3(0,stationContactSlop,0),{edge.x,-151.f,edge.z}};
    };
    for(std::size_t i=0;i<rim.size();++i) {
        const auto a=rim[i],b=rim[(i+1)%rim.size()];
        const glm::vec2 span{b.x-a.x,b.z-a.z};
        if(glm::dot(span,span)<1e-10f) continue;
        check(a);
        check((a+b)*.5f);
    }
    const auto rays=std::span(storage).first(result.samples);
    if(!terrain) pickPaintSurfaces(view,rays);
    for(const auto& ray:rays) {
        std::optional<glm::vec3> hit;
        if(terrain) hit=terrain->hit(ray.start,ray.end);
        else if(ray.hit&&ray.hit->normal.y>=.98f) hit=ray.hit->position;
        if(hit && std::abs(hit->y-(ray.start.y-stationContactSlop))<=stationContactSlop) ++result.supported;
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
