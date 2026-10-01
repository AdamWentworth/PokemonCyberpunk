#pragma once

#include "engine/render/gltf/GltfSceneAsset.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <span>

namespace cyberpunk::preview {

// Recovered uniform-UV color ramps, sampled offline from the source material
// animation. Geometry and lighting stay in the generic glTF renderer.
class ColosseumMaterialColors {
    using Color = std::array<float, 4>;
    struct Track { std::size_t material; int clip; float rate; std::vector<Color> colors; };
    std::vector<Color> defaults_, sampled_;
    std::vector<Track> tracks_;
public:
    void load(const std::filesystem::path& path,
              const engine::render::gltf::scene::GltfSceneAsset& asset) {
        defaults_.clear(); tracks_.clear();
        for (const auto& material : asset.materials) defaults_.push_back(material.baseColorFactor);
        sampled_ = defaults_;
        if (!std::filesystem::exists(path)) return;
        if (std::filesystem::file_size(path) > 16u * 1024u * 1024u)
            throw std::runtime_error("Colosseum material color file exceeds 16 MiB");
        std::ifstream file(path);
        const auto doc = nlohmann::json::parse(file);
        const auto require = [](bool ok) {
            if (!ok) throw std::runtime_error("Invalid Colosseum material color tracks");
        };
        require(doc.at("schema") == "colosseum-material-colors-v1");
        for (const auto& item : doc.at("materials")) {
            const auto materialName = item.at("name").get<std::string>();
            const auto material = std::find_if(asset.materials.begin(), asset.materials.end(),
                [&](const auto& m) { return m.name == materialName; });
            require(material != asset.materials.end());
            const auto index = static_cast<std::size_t>(material - asset.materials.begin());
            require(!material->hasBaseColorMap);
            for (const auto& entry : item.at("clips")) {
                const auto clipName = entry.at("name").get<std::string>();
                const auto clip = std::find_if(asset.animations.begin(), asset.animations.end(),
                    [&](const auto& c) { return c.name == clipName; });
                require(clip != asset.animations.end());
                Track track{index, static_cast<int>(clip - asset.animations.begin()),
                    entry.at("sample_rate").get<float>(), entry.at("colors").get<std::vector<Color>>()};
                require(std::isfinite(track.rate) && track.rate > 0 && track.rate <= 1000);
                require(track.colors.size() >= 2 && track.colors.size() <= 100000);
                require((track.colors.size() - 1) / track.rate + 1e-4 >= clip->durationSec);
                for (const auto& color : track.colors) for (float v : color)
                    require(std::isfinite(v) && v >= 0 && v <= 1);
                require(std::none_of(tracks_.begin(), tracks_.end(), [&](const Track& t) {
                    return t.material == track.material && t.clip == track.clip;
                }));
                tracks_.push_back(std::move(track));
            }
        }
    }
    std::span<const Color> sample(int clip, float seconds) {
        if (tracks_.empty()) return {};
        if (!std::isfinite(seconds)) throw std::runtime_error("Invalid material sample time");
        sampled_ = defaults_;
        for (const auto& track : tracks_) if (track.clip == clip) {
            const double at = std::clamp(double(seconds) * track.rate, 0.0,
                                        double(track.colors.size() - 1));
            const auto lo = static_cast<std::size_t>(at);
            const auto hi = std::min(lo + 1, track.colors.size() - 1);
            const float mix = static_cast<float>(at - lo);
            for (int c = 0; c < 4; ++c)
                sampled_[track.material][c] = std::lerp(track.colors[lo][c], track.colors[hi][c], mix);
        }
        return sampled_;
    }
};
} // namespace cyberpunk::preview
