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
        using namespace engine::editor;
        SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
        check(preview.select("vfx/growl-attack", &error), "Growl preview unavailable");
        auto sound = preview.sound(EditorAssetPreviewSoundAction::Query);
        check(sound.cueCount > 0 && !sound.enabled && !sound.deviceReady, "Paired audio must start muted");
        preview.update(.05f);
        check(preview.sound(EditorAssetPreviewSoundAction::Query).peak == 0, "Muted effect produced PCM");
        sound = preview.sound(EditorAssetPreviewSoundAction::Enable);
        check(sound.enabled && sound.deviceReady, "Could not start the SDL dummy output");
        for (int i = 0; i < 12; ++i) preview.update(.02f);
        check(preview.sound(EditorAssetPreviewSoundAction::Query).peak > .01f, "Authored Growl audio was silent");
        EditorProjectAssetPreviewOptions transport{.playbackSpeed = .5f, .seekTimeSeconds = .1f,
            .seekRequested = true, .animationPlaying = false};
        preview.setOptions(transport);
        preview.update(.05f);
        check(preview.sound(EditorAssetPreviewSoundAction::Query).peak == 0 &&
            std::abs(preview.info().animationTimeSeconds - .1f) < .0001f, "Pausing or seeking left stale audio");
        transport.seekRequested = false;
        transport.animationPlaying = true;
        preview.setOptions(transport);
        preview.update(.05f);
        check(std::abs(preview.info().animationTimeSeconds - .125f) < .0001f, "Sound preview changed the playback rate");
        sound = preview.sound(EditorAssetPreviewSoundAction::Disable);
        check(!sound.enabled && !sound.deviceReady && sound.peak == 0, "Mute did not release preview audio");
        const auto wav = std::filesystem::path(argv[1]) / "effects/colosseum/growl/audio/attack.wav";
        check(preview.selectSound("test/sound", "Preview clip", wav, &error), "Sound-only preview failed to load");
        check(preview.info().kind == EditorProjectAssetPreviewKind::Sound && preview.info().animationCount == 0,
            "Sound-only asset used a model preview");
        preview.sound(EditorAssetPreviewSoundAction::Enable);
        preview.update(.1f);
        check(preview.info().animationTimeSeconds == 0, "Opening a sound played without a transport action");
        preview.setOptions(EditorProjectAssetPreviewOptions{});
        for (int i = 0; i < 100; ++i) preview.update(.04f);
        check(preview.info().animationTimeSeconds == preview.info().animationDurationSeconds &&
            preview.sound(EditorAssetPreviewSoundAction::Query).peak > .01f, "One-shot playback looped or remained silent");
        preview.setOptions(EditorProjectAssetPreviewOptions{});
        preview.update(.04f);
        check(std::abs(preview.info().animationTimeSeconds - .04f) < .0001f, "Finished sound did not restart");
        check(preview.select("vfx/tackle-damage", &error) &&
            !preview.sound(EditorAssetPreviewSoundAction::Query).deviceReady, "Switching assets left a sound device open");
        preview.configure(argv[1], "missing-preview-directory");
        check(!preview.select("colosseum/umbreon", &error) && error.find("missing") != std::string::npos,
            "Missing optional model must fail at selection");
        std::cout << "PASS 16 VFX assets, 10 models, synchronized preview sound and one-shot playback"
                  << (argc > 2 ? "; original and shiny model rigs loaded\n" : "; private model loading checked separately\n");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
}
