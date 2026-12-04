#include "editor/BattleAssetPreview.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>
#include <nlohmann/json.hpp>

int main(int argc, char** argv) {
    using namespace cyberpunk::editor;
    const auto check = [](bool ok, const char* reason) { if (!ok) throw std::runtime_error(reason); };
    try {
        // Synthetic source-color track: fractional sampling is independent of
        // display FPS, and clip changes restore unaffected material defaults.
        engine::render::gltf::scene::GltfSceneAsset colorAsset;
        colorAsset.materials.resize(1);
        colorAsset.materials[0].name = "ring";
        colorAsset.animations.resize(1);
        colorAsset.animations[0].name = "idle";
        colorAsset.animations[0].durationSec = 1;
        auto partsAsset = colorAsset;
        partsAsset.nodes.resize(2);
        partsAsset.nodes[0].name = "Shown mesh";
        partsAsset.nodes[1].name = "Excluded mesh";
        partsAsset.skins.resize(1);
        partsAsset.skins[0].joints = {0};
        partsAsset.primitives.resize(2);
        partsAsset.primitives[0].nodeIndex = 0;
        partsAsset.primitives[0].skinIndex = 0;
        partsAsset.primitives[0].materialIndex = 0;
        partsAsset.primitives[1].nodeIndex = 1;
        auto& material = partsAsset.materials[0];
        material.hasBaseColorMap = true;
        material.baseColor.width = material.baseColor.height = 1;
        material.baseColor.rgba = {20, 30, 40, 255};
        const int excluded[]{1};
        const auto parts = nlohmann::json::parse(describeModelParts(partsAsset, excluded));
        check(parts.size() == 5 && parts[0].at("name") == "Shown mesh" && parts[0].at("type") == "Skeletal Mesh" &&
            parts[1].at("type") == "Skeleton" && parts[2].at("name") == "ring" && parts[3].at("type") == "Texture" &&
            parts[4].at("name") == "idle", "Model parts did not respect the selected geometry, rig and material bindings");
        const auto pixels = modelPartImage(partsAsset, parts[3].at("image_key").get<std::string>());
        check(pixels.width == 1 && pixels.height == 1 && pixels.rgba8 && pixels.rgba8[1] == 30 &&
            !modelPartImage(partsAsset, "99/0").rgba8 && !modelPartImage(partsAsset, "0/0tail").rgba8,
            "Asset part texture could not resolve its embedded image");
        partsAsset.materials[0].baseColor.contentHash = 42;
        auto sharedMaterial = partsAsset.materials[0];
        sharedMaterial.name = "Fittings";
        partsAsset.materials.push_back(std::move(sharedMaterial));
        const auto surfaces = stationSurfaceAssets(partsAsset, {
            {0, {{"Front Door", "Environment/Outskirt Stand"}}}, {1, {{"Fuel Pump", "Environment/Fuel Station"}}}});
        const auto image = std::ranges::find(surfaces, true, &StationSurfaceAsset::texture);
        const auto linkedParts = nlohmann::json::parse(describeModelParts(partsAsset, excluded, true));
        const auto sharedPixels = image != surfaces.end() ? modelPartImage(partsAsset, image->imageKey)
            : engine::editor::EditorAssetPartImage{};
        check(surfaces.size() == 3 && image != surfaces.end() &&
            image->id == linkedParts[3].at("asset_id").get<std::string>() && image->folder == "Environment/Surfaces" &&
            image->detail.find("Front Door") != std::string::npos && image->detail.find("Fuel Pump") != std::string::npos &&
            sharedPixels.rgba8 && sharedPixels.rgba8[1] == 30 &&
            std::ranges::find(surfaces, linkedParts[2].at("asset_id").get<std::string>(), &StationSurfaceAsset::id) != surfaces.end(),
            "Shared station images must keep one linked catalog identity and both model uses");
        const auto colorPath = std::filesystem::temp_directory_path() / "cyberpunk-material-color-test.json";
        { std::ofstream file(colorPath); file << R"({"schema":"colosseum-material-colors-v1","materials":[
            {"name":"ring","clips":[{"name":"idle","sample_rate":2,"colors":[
            [0,0,0,1],[1,1,0,1],[0,0,0,1]]}]}]})"; }
        struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code e; std::filesystem::remove(path,e); } } cleanup{colorPath};
        ColosseumMaterialColors colors;
        colors.load(colorPath, colorAsset);
        for (int rate : {15,60,240}) {
            const float at = (.25f * rate) / rate;
            check(std::abs(colors.sample(0,at)[0][0] - .5f) < 1e-6, "Material color depends on render FPS");
        }
        check(colors.sample(-1,.25f)[0][0] == 1, "Unanimated clip retained another clip's color");
        colorAsset.materials[0].name = "mismatch";
        bool rejected = false;
        try { colors.load(colorPath, colorAsset); } catch (const std::exception&) { rejected = true; }
        check(rejected, "Stale material track must fail explicitly");
        check(argc >= 2, "VFXLibrary path required");
        BattleAssetPreview preview;
        std::string error;
        check(!preview.select("vfx/moonlight", &error) && !error.empty() && !preview.info().ready,
            "Missing configuration must fail explicitly");
        preview.configure(argv[1], argc > 2 ? argv[2] : "");
        std::set<std::string> ids;
        int effects = 0, models = 0;
        for (std::size_t i = 0; i < battlePreviewAssets().size(); ++i) {
            const auto& item = battlePreviewAssets()[i];
            check(ids.insert(item.id).second, "Duplicate catalog identity");
            const auto asset = preview.asset(i);
            check(asset.previewable && !asset.sceneInstantiable, "Inspector asset flags");
            check(std::string_view(asset.category).find('/') != std::string_view::npos, "Missing collection");
            if (item.model) {
                ++models;
                if (argc < 3) continue;
            } else ++effects;
            check(preview.select(item.id, &error), error.c_str());
            const auto info = preview.info();
            check(info.ready && std::string_view(info.assetId) == item.id && info.animationCount > 0,
                "Selected asset did not publish its own animations");
            check(info.boundsRadius > 0 && std::isfinite(info.boundsCenterY), "Invalid framing");
            auto options = engine::editor::EditorProjectAssetPreviewOptions{};
            options.animationIndex = info.animationIndex;
            options.animationPlaying = false;
            options.seekRequested = true;
            options.seekTimeSeconds = info.animationDurationSeconds * .4f;
            preview.setOptions(options);
            preview.update(2);
            check(std::abs(preview.info().animationTimeSeconds - options.seekTimeSeconds) < .0001,
                "Paused scrub changed with wall time");
            options.seekRequested = false;
            options.animationPlaying = true;
            options.playbackSpeed = .5f;
            preview.setOptions(options);
            preview.update(.1f);
            check(std::abs(preview.info().animationTimeSeconds - options.seekTimeSeconds - .05f) < .0001,
                "Playback speed is not time based");
            if (item.model && info.animationCount > 1) {
                options.animationIndex = info.animationIndex == 0 ? 1 : 0;
                options.animationPlaying = false;
                preview.setOptions(options);
                check(preview.info().animationIndex == options.animationIndex &&
                    preview.info().animationTimeSeconds == 0, "Clip switching must reset the playhead");
                check(preview.animation(options.animationIndex).name != nullptr, "Missing original clip name");
                check(info.boneCount > 0 && info.vertexCount > 0, "Original rig/geometry missing");
            }
        }
        check(effects == 16 && models == 10 && ids.contains("vfx/tackle-damage") &&
            ids.contains("vfx/growl-attack") && ids.contains("vfx/tail-whip-attack"),
            "Incomplete move effects or Colosseum cast/shinies");
        check(std::string_view(preview.asset(0).path) == "vfxlibrary://bite/attack", "Existing VFX path changed");
        check(preview.asset(999).id == nullptr, "Invalid catalog index");
        check(!preview.select("colosseum/../../private", &error) && !preview.info().ready,
            "Unknown selection retained a misleading preview");
        preview.configure(argv[1], "missing-preview-directory");
        check(!preview.select("colosseum/umbreon", &error) && error.find("missing") != std::string::npos,
            "Missing optional model must fail at selection");
        std::cout << "PASS 13 VFX assets, 10 model entries, selection/errors and playback controls"
                  << (argc > 2 ? "; original and shiny model rigs loaded\n" : "; private model loading checked separately\n");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
}
