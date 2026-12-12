#pragma once

#include "engine/render/gltf/GltfSceneAsset.h"
#include <cmath>
#include <filesystem>
#include <numbers>
#include <fstream>
#include <stdexcept>
#include <nlohmann/json.hpp>

namespace cyberpunk::field::presentation {
inline engine::render::gltf::scene::GltfSceneLoadOptions loadCharacterLodProfile(
    const std::filesystem::path& path) {
    using engine::render::gltf::scene::GltfSceneLoadOptions;
    const auto require = [](bool ok, const std::string& error) {
        if (!ok) throw std::runtime_error(error);
    };
    GltfSceneLoadOptions options;
    const auto bytes = std::filesystem::file_size(path);
    require(bytes > 0 && bytes <= 64 * 1024, "Invalid character LOD file size.");
    std::ifstream file(path, std::ios::binary);
    require(bool(file), "Could not read character LOD file: " + path.string());
    const auto document = nlohmann::json::parse(file);
    require(document.at("schema") == "phlosion-gltf-lod-v1", "Unsupported character LOD file.");
    const auto& groups = document.at("groups");
    require(groups.is_array() && !groups.empty() && groups.size() <= 128, "Invalid character LOD groups.");
    float referenceFocalPixels = 0.f;
    if (document.contains("reference_view")) {
        const auto& reference = document.at("reference_view");
        require(reference.is_object() && reference.contains("height_px") && reference.at("height_px").is_number_integer() &&
                reference.contains("vertical_fov_degrees") && reference.at("vertical_fov_degrees").is_number(),
                "Invalid character LOD reference view.");
        const auto height = reference.at("height_px").get<float>();
        const auto fov = reference.at("vertical_fov_degrees").get<float>();
        require(height > 0.f && fov > 0.f && fov < 180.f, "Invalid character LOD reference view.");
        referenceFocalPixels = .5f * height / std::tan(fov * std::numbers::pi_v<float> / 360.f);
        require(std::isfinite(referenceFocalPixels) && referenceFocalPixels > 0.f, "Invalid character LOD reference view.");
    }
    for (const auto& group : groups) {
        options.lodGroups.push_back({group.at("nodes").get<std::vector<std::string>>(),
            group.at("distances").get<std::vector<float>>(), group.value("anchor", ""),
            group.value("preserve_motion_history", false), referenceFocalPixels});
        require(referenceFocalPixels == 0.f || !options.lodGroups.back().distanceAnchor.empty(),
                "Projected character LOD groups need an anchor.");
    }
    // The combined source contains the close and gameplay index buffers.
    options.maxIndices = 1u << 23;
    return options;
}

} // namespace cyberpunk::field::presentation
