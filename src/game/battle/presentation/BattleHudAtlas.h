#pragma once

#include "engine/render/IRenderBackend.h"

#include <cstdint>
#include <string>
#include <vector>

namespace cyberpunk::battle::presentation {
using namespace engine;

class BattleHudAtlas {
public:
    explicit BattleHudAtlas(const std::string& path);
    bool available() const noexcept { return !rgba_.empty(); }
    const std::string& path() const noexcept { return path_; }
    void draw(IRenderBackend& renderer, int width, int height) const;

private:
    std::string path_;
    std::vector<std::uint8_t> rgba_;
};

} // namespace cyberpunk::battle::presentation
