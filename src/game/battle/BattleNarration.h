#pragma once

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace cyberpunk::battle {

enum class NarrationKind { Announcement, Result, Effectiveness, Faint };

inline const char* narrationKindName(NarrationKind kind) {
    switch (kind) {
    case NarrationKind::Announcement: return "announcement";
    case NarrationKind::Result: return "result";
    case NarrationKind::Effectiveness: return "effectiveness";
    case NarrationKind::Faint: return "faint";
    }
    return "none";
}

inline std::vector<std::string> narrationLines(const std::string& text) {
    std::vector<std::string> lines;
    if (text.empty()) return lines;
    std::size_t start = 0;
    do {
        const auto end = text.find('\n', start);
        lines.push_back(text.substr(start, end == std::string::npos ? end : end-start));
        if (end == std::string::npos) break;
        start = end + 1;
    } while (true);
    return lines;
}

// One action owns these windows. Reads cannot open/reopen them or advance time.
class BattleNarration {
public:
    struct Window {
        NarrationKind kind;
        std::string text;
        std::vector<std::string> lines;
        int begin, end;
    };
    void clear() { windows_.clear(); }
    void open(NarrationKind kind, std::string text, int tick, int duration,
              std::vector<std::string> lines = {}) {
        // wsCmd12 skips its wait when no message was opened.
        if (text.empty() || duration <= 0) return;
        const int begin = std::max(tick, completionTick());
        if (lines.empty()) lines = narrationLines(text);
        windows_.push_back({kind, std::move(text), std::move(lines), begin, begin+duration});
    }
    const Window* active(int tick) const {
        for (const auto& window : windows_)
            if (tick >= window.begin && tick < window.end) return &window;
        return nullptr;
    }
    int completionTick() const { return windows_.empty() ? 0 : windows_.back().end; }
private:
    std::vector<Window> windows_;
};

} // namespace cyberpunk::battle
