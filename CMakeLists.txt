cmake_minimum_required(VERSION 3.22)
project(PokemonCyberpunk LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(PHLOSION_ENGINE_ROOT
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Phlosion/PhlosionEngine" ABSOLUTE)
get_filename_component(PHLOSION_VFX_ROOT
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Phlosion/PhlosionVFX" ABSOLUTE)
set(PHLOSION_VFX_ENGINE_SOURCE_DIR "${PHLOSION_ENGINE_ROOT}" CACHE PATH "Local engine" FORCE)
set(PHLOSION_BUILD_TESTS OFF CACHE BOOL "Engine tests" FORCE)
set(PHLOSION_BUILD_EDITOR OFF CACHE BOOL "Engine editor" FORCE)
set(PHLOSION_BUILD_EXPLORATION_FIXTURE OFF CACHE BOOL "Engine sample" FORCE)
set(PHLOSION_VFX_BUILD_TESTS OFF CACHE BOOL "VFX tests" FORCE)
add_subdirectory("${PHLOSION_VFX_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/phlosion-vfx")

add_library(CyberpunkBattleVfx MODULE src/game/vfx/BattleVfxPlugin.cpp)
target_include_directories(CyberpunkBattleVfx PRIVATE
    "${PHLOSION_ENGINE_ROOT}/examples/exploration_fixture")
target_link_libraries(CyberpunkBattleVfx PRIVATE PhlosionVFX::Runtime)
set_target_properties(CyberpunkBattleVfx PROPERTIES PREFIX "")
find_package(nlohmann_json CONFIG REQUIRED)
add_library(CyberpunkBattleRules MODULE
    src/game/battle/BattleSession.cpp src/game/battle/BattleRulesPlugin.cpp)
target_include_directories(CyberpunkBattleRules PRIVATE
    "${PHLOSION_ENGINE_ROOT}/examples/exploration_fixture")
target_link_libraries(CyberpunkBattleRules PRIVATE nlohmann_json::nlohmann_json)
set_target_properties(CyberpunkBattleRules PROPERTIES PREFIX "")
if(MSVC)
    target_compile_options(CyberpunkBattleVfx PRIVATE /W4 /WX /permissive- /Zc:__cplusplus)
    target_compile_options(CyberpunkBattleRules PRIVATE /W4 /WX /permissive- /Zc:__cplusplus)
else()
    target_compile_options(CyberpunkBattleVfx PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(CyberpunkBattleRules PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(CyberpunkBattleRulesTests
        src/game/battle/BattleSession.cpp tests/battle/BattleSessionTests.cpp)
    target_link_libraries(CyberpunkBattleRulesTests PRIVATE nlohmann_json::nlohmann_json)
    target_include_directories(CyberpunkBattleRulesTests PRIVATE src/game/battle)
    target_compile_definitions(CyberpunkBattleRulesTests PRIVATE
        CYBERPUNK_RULES_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_willie_battle_rules.json")
    add_test(NAME CyberpunkBattleRules COMMAND CyberpunkBattleRulesTests)
    add_executable(CyberpunkBattleVfxTests
        src/game/vfx/BattleVfxPlugin.cpp tests/vfx/BattleVfxPluginTests.cpp)
    target_include_directories(CyberpunkBattleVfxTests PRIVATE
        "${PHLOSION_ENGINE_ROOT}/examples/exploration_fixture")
    target_link_libraries(CyberpunkBattleVfxTests PRIVATE PhlosionVFX::Runtime)
    add_test(NAME CyberpunkBattleVfxLifecycle COMMAND CyberpunkBattleVfxTests)
endif()
