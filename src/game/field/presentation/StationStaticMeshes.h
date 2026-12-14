#pragma once

#include "engine/render/gltf/CookedStaticScene.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include "engine/render/gltf/GltfSurfacePaint.h"
#include "game/field/StationLayout.h"

#include <array>
#include <filesystem>
#include <string_view>
#include <vector>

namespace cyberpunk::field::presentation {

using StationImport = engine::render::gltf::scene::CookedStaticScene;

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

inline glm::vec3 stationImportOrigin(const StationImport& model, bool hinged = false) {
    const glm::vec3 center = (model.maximum + model.minimum) * .5f;
    return {hinged ? model.minimum.x : center.x, model.minimum.y, center.z};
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
