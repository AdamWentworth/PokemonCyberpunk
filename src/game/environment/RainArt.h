#pragma once
#include "engine/render/RainVolume.h"
#include <filesystem>

namespace cyberpunk::environment {
void prepareRainArt(engine::render::RainVolume&,const std::filesystem::path& library={},bool singleImpactMasks=false);
}
