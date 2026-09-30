#include "BattleAssetPreview.h"

#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>

int main(int argc, char** argv) {
    using namespace cyberpunk::preview;
    const auto check = [](bool ok, const char* reason) { if (!ok) throw std::runtime_error(reason); };
    try {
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
        check(effects == 13 && models == 6, "Incomplete starter moves or Colosseum cast");
        check(std::string_view(preview.asset(0).path) == "vfxlibrary://bite/attack", "Existing VFX path changed");
        check(preview.asset(999).id == nullptr, "Invalid catalog index");
        check(!preview.select("colosseum/../../private", &error) && !preview.info().ready,
            "Unknown selection retained a misleading preview");
        preview.configure(argv[1], "missing-preview-directory");
        check(!preview.select("colosseum/umbreon", &error) && error.find("missing") != std::string::npos,
            "Missing optional model must fail at selection");
        std::cout << "PASS 13 VFX assets, 6 model entries, selection/errors and playback controls"
                  << (argc > 2 ? "; six original model rigs loaded\n" : "; private model loading checked separately\n");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
}
