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
if(MSVC)
    target_compile_options(CyberpunkBattleVfx PRIVATE /W4 /WX /permissive- /Zc:__cplusplus)
else()
    target_compile_options(CyberpunkBattleVfx PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(CyberpunkBattleVfxTests
        src/game/vfx/BattleVfxPlugin.cpp tests/vfx/BattleVfxPluginTests.cpp)
    target_include_directories(CyberpunkBattleVfxTests PRIVATE
        "${PHLOSION_ENGINE_ROOT}/examples/exploration_fixture")
    target_link_libraries(CyberpunkBattleVfxTests PRIVATE PhlosionVFX::Runtime)
    add_test(NAME CyberpunkBattleVfxLifecycle COMMAND CyberpunkBattleVfxTests)
endif()
