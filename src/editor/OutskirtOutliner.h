#pragma once

#include "engine/editor/EditorProjectPlugin.h"

#include <glm/vec3.hpp>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>
#include <vector>

namespace cyberpunk::field {
class ExplorationSession;
struct OutskirtEncounterScene;
struct StationLayout;
namespace presentation { class ExplorationPresentation; }
}

namespace cyberpunk::editor {

struct OutskirtOutlinerRow {
    enum class Character { None, Wes, Willie };
    struct Placement {
        glm::vec3 position, half;
        float yawDegrees = 0;
        bool pickable = false;
        float scale = 1;
    };

    std::string id, name, reason;
    const char* type;
    const char* folder;
    std::optional<Placement> placement;
    Character character = Character::None;
    const char* sourceAsset = nullptr;
    const char* targetKind = nullptr;
    const char* detailCategory = nullptr;
    std::vector<engine::editor::EditorProjectCommandField> details;

    engine::editor::EditorProjectLayoutObject object(const field::ExplorationSession&) const;
};

std::vector<OutskirtOutlinerRow> outskirtOutlinerRows(
    const field::OutskirtEncounterScene&, const nlohmann::json& battleCast, bool hasBattle);
void appendOutskirtDressing(std::vector<OutskirtOutlinerRow>&, const field::StationLayout&,
    const field::presentation::ExplorationPresentation&);

} // namespace cyberpunk::editor
