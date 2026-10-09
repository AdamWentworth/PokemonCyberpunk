#pragma once
#include "engine/render/IRenderBackend.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace cyberpunk::presentation {
// Retail fn_8001EC08: half-opacity black interior, feathered at radii 15/30.
inline void appendColosseumMessagePanel(std::vector<IRenderBackend::DebugQuad>& quads,
    float x, float y, float width, float height, float scale) {
    const float inner = 15 * scale, outer = 30 * scale;
    const auto append = [&](float px, float py, float w, float h, float alpha) {
        const float left=std::round(px), top=std::round(py);
        const float right=std::round(px+w), bottom=std::round(py+h);
        if (right>left && bottom>top)
            quads.push_back({left,top,right-left,bottom-top,0,0,0,alpha});
    };
    const int first = static_cast<int>(std::floor(y - outer));
    const int last = static_cast<int>(std::ceil(y + height + outer));
    for (int row = first; row < last; ++row) {
        const float cy = row + .5f;
        const float dy = std::max({y - cy, cy - y - height, 0.0f});
        if (dy >= outer) continue;
        const auto opacity = [&](float px) {
            const float dx = std::max({x - px, px - x - width, 0.0f});
            const float distance = std::sqrt(dx*dx + dy*dy);
            return .5f * std::clamp((outer - distance) / (outer - inner), 0.0f, 1.0f);
        };
        append(x, static_cast<float>(row), width, 1, opacity(x + width*.5f));
        for (int edge = 0; edge < static_cast<int>(std::ceil(outer)); ++edge) {
            const float left = x - edge - 1, right = x + width + edge;
            append(left, static_cast<float>(row), 1,1,opacity(left + .5f));
            append(right, static_cast<float>(row), 1,1,opacity(right + .5f));
        }
    }
}
}
