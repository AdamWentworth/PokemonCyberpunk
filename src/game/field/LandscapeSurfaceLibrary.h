#pragma once

#include "engine/render/LandscapePalette.h"

#include <string_view>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace cyberpunk::field {

// Entries are in the order of the ground records in the pinned station package.
inline constexpr std::array stationLandscapeMaterials{
    engine::scene::LandscapeMaterialChoice{"outskirt/loose-sand", "Loose Sand"},
    engine::scene::LandscapeMaterialChoice{"outskirt/cracked-ground", "Cracked Ground"},
    engine::scene::LandscapeMaterialChoice{"outskirt/gravel", "Desert Gravel"},
    engine::scene::LandscapeMaterialChoice{"outskirt/sandy-soil", "Sandy Soil"},
    engine::scene::LandscapeMaterialChoice{"outskirt/forecourt-soil", "Compacted Forecourt"},
    engine::scene::LandscapeMaterialChoice{"outskirt/asphalt", "Old Asphalt"},
    engine::scene::LandscapeMaterialChoice{"outskirt/fractured-asphalt", "Fractured Asphalt"},
    engine::scene::LandscapeMaterialChoice{"outskirt/asphalt-patches", "Asphalt Patches"},
};

inline int stationLandscapeMaterialIndex(std::string_view id) {
    for (std::size_t i = 0; i < stationLandscapeMaterials.size(); ++i)
        if (id == stationLandscapeMaterials[i].id) return static_cast<int>(i);
    return -1;
}

inline nlohmann::json landscapeLayerJson(const engine::scene::LandscapeProjectLayer& layer) {
    return {{"id",layer.id},{"name",layer.name},{"material",layer.material},
        {"microblend",layer.blend==engine::scene::LandscapeBlend::Height},{"overlay",layer.overlay},
        {"scale",layer.scale},{"tint",layer.tint}};
}

inline engine::scene::LandscapeProjectLayer readLandscapeLayer(const nlohmann::json& item) {
    engine::scene::LandscapeProjectLayer layer{
        .id=item.at("id").get<std::string>(), .name=item.at("name").get<std::string>(),
        .material=item.at("material").get<std::string>(),
        .blend=item.value("microblend",false)?engine::scene::LandscapeBlend::Height:engine::scene::LandscapeBlend::Weight,
        .overlay=item.value("overlay",false), .scale=item.value("scale",1.f)};
    if(!layer.material.empty()&&stationLandscapeMaterialIndex(layer.material)<0&&
        engine::render::landscapePaletteId(layer.material).empty())
        throw std::invalid_argument("Unknown Landscape project material: "+layer.material);
    if(const auto color=item.find("tint");color!=item.end()) {
        if(!color->is_array()||color->size()!=layer.tint.size()) throw std::invalid_argument("Landscape tint needs RGB channels.");
        for(std::size_t i=0;i<layer.tint.size();++i) {
            const auto& channel=color->at(i);
            if(!channel.is_number_integer()||channel<0||channel>255) throw std::invalid_argument("Invalid Landscape tint channel.");
            layer.tint[i]=channel.get<int>();
        }
    }
    return layer;
}

} // namespace cyberpunk::field
