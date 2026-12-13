#pragma once

#include "engine/render/gltf/CookedStaticScene.h"
#include "engine/render/gltf/GltfSurfacePaint.h"
#include "game/field/StationLayout.h"

#include <filesystem>
#include <string_view>

namespace cyberpunk::field::presentation {

using StationImport = engine::render::gltf::scene::CookedStaticScene;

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
