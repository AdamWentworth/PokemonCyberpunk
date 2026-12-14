#pragma once

#include "engine/render/gltf/CookedStaticScene.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include "engine/render/gltf/GltfSurfacePaint.h"
#include "game/field/StationLayout.h"

#include <glm/gtc/matrix_transform.hpp>
#include <array>
#include <filesystem>
#include <optional>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

namespace cyberpunk::field::presentation {

using StationImport = engine::render::gltf::scene::CookedStaticScene;

inline bool stationGlassOrFilm(std::string_view id) {
    return id.ends_with("/stand-window-glass.phlo") ||
        id.ends_with("/stand-freezer-glazing.phlo") || id.ends_with("-six-pack-wrap.phlo") ||
        id.ends_with("/stand-glass-smudges.phlo");
}

inline bool stationMaterialMesh(std::string_view id) { return !stationGlassOrFilm(id); }

inline bool stationMaterialEditable(std::string_view id,const StationImport& model,std::uint32_t slot) {
    if(!model.asset || model.asset->layeredMaterials || slot>=model.asset->materials.size()) return false;
    const auto& material=model.asset->materials[slot];
    return !material.alphaMode && !material.unlit && stationMaterialMesh(id);
}

inline bool stationMaterialHasColorMap(const StationImport& model,std::uint32_t slot) {
    const auto& material=model.asset->materials.at(slot);
    return material.hasBaseColorMap && !material.baseColor.empty();
}

// Resolve against the original imports, even if this view draws a simplified
// mesh or a combined shelf. Older assignments stored only the slot numbers.
inline bool stationMaterialActive(std::string_view id,const StationImport& target,std::uint32_t slot,
    const StationMaterialOverride& binding,const StationImport* source) {
    if(!source || !stationMaterialEditable(id,target,slot) ||
       !stationMaterialEditable(binding.source,*source,binding.sourceSlot) ||
       (binding.baseColorOnly&&!stationMaterialHasColorMap(*source,binding.sourceSlot))) return false;
    if(binding.targetGeometry.empty()&&binding.sourceGeometry.empty()) return true;
    return slot<target.slotGeometry.size() && binding.sourceSlot<source->slotGeometry.size() &&
        target.slotGeometry[slot]==binding.targetGeometry && source->slotGeometry[binding.sourceSlot]==binding.sourceGeometry;
}

// Keep one case batch per distinct set of assignments. Tints still vary per bottle.
inline std::string stationMaterialKey(const StationActor& actor) {
    std::string result;
    for(const auto& [index,binding]:actor.materialOverrides)
        result+="#"+std::to_string(index)+":"+binding.source+":"+std::to_string(binding.sourceSlot)+
            (binding.baseColorOnly?":c":":m")+binding.targetGeometry+binding.sourceGeometry;
    return result;
}

// The cooked material index survives LOD selection and the bottle glass split.
// Leave missing indices dormant so a reimport never colors a different slot.
inline std::vector<std::array<float,4>> stationMaterialColors(const StationImport& model,const StationActor& actor) {
    std::vector<std::array<float,4>> colors;
    if(actor.slotTints.empty()) return colors;
    colors.reserve(model.asset->materials.size());
    for(const auto& slot:model.asset->materials) colors.push_back(slot.baseColorFactor);
    for(const auto& [index,tint]:actor.slotTints) {
        if(index>=colors.size()) continue;
        auto& color=colors[index];
        color[0]*=tint.color.r;
        color[1]*=tint.color.g;
        color[2]*=tint.color.b;
    }
    return colors;
}

// These five imports reserve the masked slot for the clear reservoir.
inline bool isStandRemedy(std::string_view asset) {
    return asset.ends_with("/antidote-lite.phlo") || asset.ends_with("/paralyze-heal-lite.phlo") ||
           asset.ends_with("/awakening-lite.phlo") || asset.ends_with("/burn-heal-lite.phlo") ||
           asset.ends_with("/ice-heal-lite.phlo");
}

// The baked mesh pivots on its bottom face. Keep precise shelf coordinates
// and reject side/underside hits instead of dropping through to the floor.
inline std::optional<glm::vec3> stationMeshLanding(glm::vec3 from,
    const engine::render::gltf::scene::PaintSurfaceHit* hit, std::optional<glm::vec3> terrain) {
    if (terrain && (!hit || glm::distance(from, *terrain) < glm::distance(from, hit->position))) return terrain;
    if (hit && hit->normal.y >= .98f) return hit->position;
    return std::nullopt;
}

inline constexpr float stationContactSlop=.002f;

// Cast from just above the lowest point to keep an already resting prop
// on its shelf. Resolve only the height so tilted pivots retain their offset.
inline glm::vec3 stationSnapStart(glm::vec3 low,glm::vec3 high) {
    return {(low.x+high.x)*.5f,low.y+.001f,(low.z+high.z)*.5f};
}
inline std::optional<glm::vec3> stationSnapPosition(glm::vec3 pivot,float bottom,glm::vec3 from,
    const engine::render::gltf::scene::PaintSurfaceHit* mesh,bool movingSupport,std::optional<glm::vec3> terrain) {
    if (mesh && movingSupport && (!terrain || mesh->position.y>=terrain->y)) return std::nullopt;
    const auto at=stationMeshLanding(from,mesh,terrain);
    if (!at) return std::nullopt;
    const float drop=bottom-at->y;
    if (drop>stationContactSlop) pivot.y-=drop;
    return pivot;
}

inline glm::vec3 stationImportOrigin(const StationImport& model, bool hinged = false) {
    const glm::vec3 center = (model.maximum + model.minimum) * .5f;
    return {hinged ? model.minimum.x : center.x, model.minimum.y, center.z};
}

inline engine::render::gltf::scene::PaintMeshView stationImportSurface(const StationImport& model,
    const engine::scene::StaticMesh& mesh,glm::vec3 position,std::optional<float> hinge={}) {
    static constexpr std::array<glm::mat4,1> unit{glm::mat4(1)};
    const auto placement=glm::translate(glm::mat4(1),position)*
        glm::mat4_cast(engine::scene::staticMeshRotation(mesh,hinge.value_or(0.f)))*
        glm::scale(glm::mat4(1),glm::vec3(mesh.scale))*
        glm::translate(glm::mat4(1),-stationImportOrigin(model,hinge.has_value()));
    return {model.asset.get(),unit,placement,{}};
}

// Measure the authored triangles on demand. A rotated collision box overstates
// the size of irregular meshes and may have been edited for gameplay.
inline std::optional<std::pair<glm::vec3,glm::vec3>> stationMeshExtents(
        const StationImport& model,const engine::scene::StaticMesh& mesh,glm::vec3 position,
        std::array<glm::vec3,8>* rim=nullptr) {
    if(!model.asset) return std::nullopt;
    const auto axes=glm::mat3_cast(engine::scene::staticMeshRotation(mesh))*mesh.scale;
    const auto pivot=stationImportOrigin(model);
    glm::vec3 low{},high{};
    bool any=false,base=false;
    for(const auto& part:model.asset->primitives) {
        for(const auto index:part.indices) {
            if(index>=part.vertices.size()) return std::nullopt;
            const auto& vertex=part.vertices[index];
            const auto p=position+axes*(glm::vec3(vertex.x,vertex.y,vertex.z)-pivot);
            // Measure the foot separately. A shoulder or nozzle can be much
            // wider than the part of the object that rests on the surface.
            if(rim && (vertex.y-model.minimum.y)*mesh.scale<=stationContactSlop) {
                constexpr std::array<glm::vec3,8> directions{{
                    {1,0,0},{1,0,1},{0,0,1},{-1,0,1},{-1,0,0},{-1,0,-1},{0,0,-1},{1,0,-1}}};
                for(std::size_t i=0;i<directions.size();++i)
                    if(!base || glm::dot(p-(*rim)[i],directions[i])>0) (*rim)[i]=p;
                base=true;
            }
            low=any?glm::min(low,p):p;
            high=any?glm::max(high,p):p;
            any=true;
        }
    }
    if(!any||(rim&&!base)) return std::nullopt;
    return std::pair{low,high};
}

// Test the cooked bounds in their own local frame, including tilted items.
inline bool stationDetailVisible(const StationImport& model, const glm::mat4& clipFromModel) {
    const auto center=(model.minimum+model.maximum)*.5f;
    const auto half=(model.maximum-model.minimum)*.5f;
    const auto rows=glm::transpose(clipFromModel);
    for(int axis=0;axis<3;++axis) {
        for(float sign:{-1.f,1.f}) {
            const auto plane=rows[3]+sign*rows[axis];
            if(glm::dot(plane,glm::vec4(center,1))+glm::dot(glm::abs(glm::vec3(plane)),half)<0) return false;
        }
    }
    return true;
}

inline bool insideStandRoom(glm::vec3 point) {
    return point.x>9.778f && point.x<17.85f && std::abs(point.z)<7.05f &&
        point.y>.15f && point.y<3.1f;
}

// A perspective Scene cutaway can put the visible near plane inside while
// the camera is still behind the wall. Use its center for room visibility
// and lighting only. The real eye still drives shading and picking.
inline glm::vec3 stationReviewPoint(glm::vec3 eye,const glm::mat4& vp) {
    if(insideStandRoom(eye)) return eye;
    const auto nearCenter=glm::inverse(vp)*glm::vec4(0,0,-1,1);
    if(nearCenter.w>1.e-6f) {
        const auto point=glm::vec3(nearCenter)/nearCenter.w;
        if(insideStandRoom(point)) return point;
    }
    return eye;
}

// Sight lines through the storefront form a second frustum. Its depth is
// distance along +X, with the aperture in the YZ plane. No far clip.
inline glm::mat4 stationWindowClip(glm::vec3 eye) {
    constexpr glm::vec3 center{9.778f,1.76f,-1.04f};
    const auto delta=center-eye;
    const glm::vec4 depth(1,0,0,-eye.x);
    const auto horizontal=(delta.x*glm::vec4(0,0,1,-eye.z)-delta.z*depth)/3.64f;
    const auto vertical=(delta.x*glm::vec4(0,1,0,-eye.y)-delta.y*depth)/.87f;
    return glm::transpose(glm::mat4(horizontal,vertical,glm::vec4(0),depth));
}

inline bool loadStationImport(const std::filesystem::path& root, std::string_view id,
                              StationImport& out, std::string* error) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto canonical = fs::canonical(root, ec);
    const auto path = canonical / id;
    if (ec || !isStationImport(id) || fs::canonical(path, ec) != path) {
        if (error) *error = "Choose a published static mesh inside this project's fixture mount.";
        return false;
    }
    return engine::render::gltf::scene::loadCookedStaticScene(path, out, error);
}

} // namespace cyberpunk::field::presentation
