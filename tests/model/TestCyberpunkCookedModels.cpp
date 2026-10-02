#include "engine/assets/phlosion/PhlosionCookedModelPackage.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    if (argc != 2) return 2;
    const fs::path root = argv[1];
    if (!fs::exists(root)) return 77;

    struct Expected {
        const char* id;
        std::uint32_t vertices;
        std::uint32_t animations;
    };
    constexpr std::array expected{
        Expected{"0196_Espeon_SV", 9002u, 77u},
        Expected{"0196_Espeon_SV_Shiny", 9002u, 77u},
        Expected{"0196_Espeon_SV_Colosseum", 9002u, 81u},
        Expected{"0196_Espeon_SV_Shiny_Colosseum", 9002u, 81u},
        Expected{"0197_Umbreon_SV", 5472u, 77u},
        Expected{"0197_Umbreon_SV_Shiny", 5472u, 77u},
        Expected{"0197_Umbreon_SV_Colosseum", 5472u, 83u},
        Expected{"0197_Umbreon_SV_Shiny_Colosseum", 5472u, 83u},
        Expected{"0261_Poochyena_SV", 5258u, 49u},
        Expected{"0261_Poochyena_SV_Shiny", 5258u, 49u},
        Expected{"0262_Mightyena_SV", 8548u, 53u},
        Expected{"0262_Mightyena_SV_Shiny", 8548u, 53u},
    };
    std::array<unsigned, expected.size()> seen{};
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".phlo") continue;
        engine::assets::phlosion::CookedModelPackage model;
        std::string error;
        if (!engine::assets::phlosion::loadCookedModelPackage(entry.path(), model, &error)) {
            std::cerr << entry.path() << ": " << error << '\n';
            return 1;
        }
        const auto found = std::find_if(expected.begin(), expected.end(), [&](const Expected& item) {
            return model.objectId == item.id;
        });
        if (found == expected.end() || model.vertexCount != found->vertices ||
            model.animationCount != found->animations || model.clips.size() != found->animations ||
            ++seen[static_cast<std::size_t>(found - expected.begin())] != 1u) {
            std::cerr << "Unexpected cooked model metadata: " << model.objectId << '\n';
            return 1;
        }
        if (model.objectId == "0197_Umbreon_SV_Colosseum" ||
            model.objectId == "0197_Umbreon_SV_Shiny_Colosseum") {
            for (const char* name : {"GC_Umbreon_Idle", "GC_Umbreon_Physical", "GC_Umbreon_Damage",
                                    "GC_Umbreon_Faint", "GC_Umbreon_Special_A", "GC_Umbreon_Special_B"})
                if (std::none_of(model.clips.begin(), model.clips.end(), [&](const auto& clip) {
                    return clip.name == name && clip.durationSeconds > 1.9f;
                })) {
                    std::cerr << "Umbreon is missing battle retarget clip " << name << '\n';
                    return 1;
                }
        }
        if (model.objectId == "0196_Espeon_SV_Colosseum" ||
            model.objectId == "0196_Espeon_SV_Shiny_Colosseum") {
            for (const char* name : {"GC_Espeon_Idle", "GC_Espeon_Attack", "GC_Espeon_Damage", "GC_Espeon_Faint"})
                if (std::none_of(model.clips.begin(), model.clips.end(), [&](const auto& clip) {
                    return clip.name == name && clip.durationSeconds > 2.9f;
                })) {
                    std::cerr << "Espeon is missing battle retarget clip " << name << '\n';
                    return 1;
                }
        }
        if (model.objectId == "0196_Espeon_SV" &&
            std::none_of(model.clips.begin(), model.clips.end(), [](const auto& clip) {
                return clip.name == "pm0196_00_00_00450_rangeattack01" &&
                    clip.durationSeconds > 1.9f;
            })) {
            std::cerr << "Espeon is missing rangeattack01 for Confusion\n";
            return 1;
        }
    }
    if (std::any_of(seen.begin(), seen.end(), [](unsigned count) { return count != 1u; })) {
        std::cerr << "Expected eight original models and four Eeveelution retargets\n";
        return 1;
    }
    return 0;
}
