#pragma once

#include "engine/render/gltf/CookedStaticScene.h"
#include "engine/scene/ActorComponents.h"

#include <filesystem>
#include <string_view>

namespace cyberpunk::field::presentation {

inline bool isStationImport(std::string_view id) {
    constexpr std::string_view folder = "content/phlosion/Imported/objects/";
    if (!id.starts_with(folder) || !id.ends_with(".phlo") || !engine::scene::actorReference(id)) return false;
    const auto relative = id.substr(folder.size());
    const auto slash = relative.find('/');
    return slash != std::string_view::npos && slash != 0 && slash + 6 < relative.size() &&
           relative.rfind('/') == slash && relative.find('.') == relative.size() - 5;
}

using StationImport = engine::render::gltf::scene::CookedStaticScene;

inline glm::vec3 stationImportOrigin(const StationImport& model, bool hinged = false) {
    const glm::vec3 center = (model.maximum + model.minimum) * .5f;
    return {hinged ? model.minimum.x : center.x, model.minimum.y, center.z};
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
