#pragma once
#include "game/field/ExplorationScene.h"
#include <nlohmann/json.hpp>

namespace cyberpunk::field {
// Public synthetic course and the legacy isolated Outskirt regression course.
const std::vector<CourseBox>& course();
const std::vector<CourseBox>& outskirtCourse();
const std::vector<std::string>& cases();
const std::vector<std::string>& supplementalCases();
glm::vec3 caseSpawn(const std::string& name);
nlohmann::json replayScript(const std::string& name);
inline constexpr int targetTick = 120;
} // namespace cyberpunk::field
