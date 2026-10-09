cmake_minimum_required(VERSION 3.22)
project(PokemonCyberpunk LANGUAGES CXX)

# Match the engine's optimized Development profile, including assertions.
string(REPLACE "/DNDEBUG" "" CMAKE_CXX_FLAGS_RELWITHDEBINFO "${CMAKE_CXX_FLAGS_RELWITHDEBINFO}")
string(REPLACE "-DNDEBUG" "" CMAKE_CXX_FLAGS_RELWITHDEBINFO "${CMAKE_CXX_FLAGS_RELWITHDEBINFO}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(_engine_default
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Phlosion/PhlosionEngine" ABSOLUTE)
set(PHLOSION_ENGINE_ROOT "${_engine_default}" CACHE PATH "PhlosionEngine source checkout")
get_filename_component(_model_support_default
    "${PHLOSION_ENGINE_ROOT}/../PokemonModelSupport" ABSOLUTE)
set(POKEMON_MODEL_SUPPORT_SOURCE_DIR "${_model_support_default}" CACHE PATH "Shared Pokemon source adapter")
get_filename_component(_vfx_library_default
    "${CMAKE_CURRENT_SOURCE_DIR}/../../VFX/VFXLibrary" ABSOLUTE)
set(PHLOSION_VFX_LIBRARY_SOURCE_DIR "${_vfx_library_default}" CACHE PATH "Independent VFXLibrary source checkout")
include(cmake/VerifyDependencies.cmake)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/dependencies.lock.json")
set(PHLOSION_BUILD_TESTS OFF CACHE BOOL "Engine tests" FORCE)
set(PHLOSION_BUILD_EDITOR OFF CACHE BOOL "Engine editor" FORCE)
set(PHLOSION_BUILD_SCENE_FIXTURE ON CACHE BOOL "Generic scene verification support" FORCE)
set(PHLOSION_BUILD_VFX_LIBRARY_BRIDGE ON CACHE BOOL "Portable VFX playback" FORCE)
add_subdirectory("${PHLOSION_ENGINE_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/phlosion-engine")
set(POKEMON_MODELS_BUILD_TESTS OFF CACHE BOOL "Adapter tests" FORCE)
set(POKEMON_MODELS_BUILD_TOOLS ON CACHE BOOL "Offline model cooker" FORCE)
set(POKEMON_MODELS_BUILD_PLUGINS ON CACHE BOOL "Model providers" FORCE)
add_subdirectory("${POKEMON_MODEL_SUPPORT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/pokemon-model-support")
pokemon_compose_material_profile(TARGET CyberpunkModelMaterialShaders
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/materials/world"
    FIELD_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders/field"
    ENGINE_ROOT "${PHLOSION_ENGINE_ROOT}")
# FXC needs the room color override at the composed shader's final output;
# another texture-sampling early return corrupts unrelated character pixels.
# Fail on a changed upstream output contract instead of silently losing it.
set(_field_d3d12_path "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/materials/world/d3d12_evaluation.hlsl")
file(READ "${_field_d3d12_path}" _field_d3d12)
set(_field_d3d12_return "  return float4(outSrgb, outA);")
string(FIND "${_field_d3d12}" "${_field_d3d12_return}" _field_d3d12_first)
string(FIND "${_field_d3d12}" "${_field_d3d12_return}" _field_d3d12_last REVERSE)
if(_field_d3d12_first LESS 0 OR NOT _field_d3d12_first EQUAL _field_d3d12_last)
    message(FATAL_ERROR "Game field material requires the qualified D3D12 final-output contract")
endif()
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/shaders/field/field_d3d12_output.hlsl" _field_d3d12_output)
string(REPLACE "${_field_d3d12_return}" "${_field_d3d12_output}\n${_field_d3d12_return}" _field_d3d12 "${_field_d3d12}")
file(CONFIGURE OUTPUT "${_field_d3d12_path}" CONTENT "${_field_d3d12}" @ONLY)
add_dependencies(PokemonModelPreviewPlugin CyberpunkModelMaterialShaders)
add_dependencies(PokemonModelRuntime CyberpunkModelMaterialShaders)
set_target_properties(PokemonModelRuntime PokemonModelPreviewPlugin PokemonModelCook PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
configure_file("${POKEMON_MODEL_SUPPORT_SOURCE_DIR}/config/character_materials.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/config/render/world_materials.json" COPYONLY)

set(CYBERPUNK_PREVIEW_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/src/game/preview")
add_library(cyberpunk_preview STATIC
    src/game/field/FieldMenu.cpp
    src/game/field/WorldMapTravel.cpp
    src/game/preview/BattleMenus.cpp
    src/game/preview/FieldMenuOverlay.cpp
    src/game/preview/FieldSummaryModel.cpp
    src/game/preview/FieldMenuAudio.cpp
    src/game/preview/BattleHudAtlas.cpp
    src/game/preview/BattleIdleCamera.cpp
    src/game/preview/BattleWazaCamera.cpp
    src/game/preview/BattleArrival.cpp
    src/game/preview/BattlePokeBall.cpp
    src/game/preview/BattlePluginResources.cpp
    src/game/preview/BattleEncounter.cpp
    src/game/preview/BattleCameraDirector.cpp
    src/game/preview/BattlePreview.cpp
    src/game/preview/BattleRulesOverlay.cpp
    src/game/preview/BattleSequence.cpp
    src/game/preview/BattleVfxPlugin.cpp
    src/game/preview/ExplorationSession.cpp
    src/game/preview/OutskirtStory.cpp
    src/game/preview/OutskirtInterior.cpp
    src/game/preview/ExplorationPresentation.cpp)
target_include_directories(cyberpunk_preview PUBLIC "${CYBERPUNK_PREVIEW_ROOT}")
target_link_libraries(cyberpunk_preview PUBLIC Engine Phlosion::UI Phlosion::Camera Phlosion::AudioSdl Phlosion::VfxLibraryBridge engine_sdl_replay)
target_link_libraries(cyberpunk_preview PUBLIC Phlosion::Narrative)
add_executable(CyberpunkPreviewRuntime src/game/preview/ExplorationRuntimeMain.cpp)
target_link_libraries(CyberpunkPreviewRuntime PRIVATE cyberpunk_preview)
add_library(CyberpunkEditorPlugin MODULE src/game/preview/ExplorationEditorPlugin.cpp
    src/game/preview/BattleAssetPreview.cpp)
target_link_libraries(CyberpunkEditorPlugin PRIVATE cyberpunk_preview engine_editor_core Phlosion::VfxLibraryBridge)
target_compile_definitions(CyberpunkEditorPlugin PRIVATE
    PHLOSION_EDITOR_BUILD_CONFIGURATION="$<CONFIG>")
set_target_properties(CyberpunkEditorPlugin PROPERTIES PREFIX "")
add_executable(CyberpunkPreviewGuard tools/preview/ExplorationGuard.cpp)
target_link_libraries(CyberpunkPreviewGuard PRIVATE cyberpunk_preview scene_fixture_verification)
add_library(CyberpunkBattleVfx MODULE src/game/vfx/BattleVfxPlugin.cpp)
target_include_directories(CyberpunkBattleVfx PRIVATE
    "${CYBERPUNK_PREVIEW_ROOT}")
target_link_libraries(CyberpunkBattleVfx PRIVATE Phlosion::VfxLibraryBridge)
set_target_properties(CyberpunkBattleVfx PROPERTIES PREFIX "")
find_package(nlohmann_json CONFIG REQUIRED)
add_library(CyberpunkBattleRules MODULE
    src/game/battle/BattleSession.cpp src/game/battle/BattleRulesPlugin.cpp)
target_include_directories(CyberpunkBattleRules PRIVATE
    "${CYBERPUNK_PREVIEW_ROOT}")
target_link_libraries(CyberpunkBattleRules PRIVATE nlohmann_json::nlohmann_json)
set_target_properties(CyberpunkBattleRules PROPERTIES PREFIX "")
if(MSVC)
    foreach(target IN ITEMS cyberpunk_preview CyberpunkPreviewRuntime CyberpunkEditorPlugin CyberpunkPreviewGuard CyberpunkBattleVfx CyberpunkBattleRules)
        target_compile_options(${target} PRIVATE /W4 /WX /permissive- /Zc:__cplusplus)
    endforeach()
else()
    foreach(target IN ITEMS cyberpunk_preview CyberpunkPreviewRuntime CyberpunkEditorPlugin CyberpunkPreviewGuard CyberpunkBattleVfx CyberpunkBattleRules)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endforeach()
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(CyberpunkBattleCameraDirectorTests tests/preview/TestBattleCameraDirector.cpp)
    target_link_libraries(CyberpunkBattleCameraDirectorTests PRIVATE cyberpunk_preview)
    add_test(NAME CyberpunkBattleCameraDirector COMMAND CyberpunkBattleCameraDirectorTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_battle_preview.json")
    if(WIN32)
        add_test(NAME CyberpunkPreviewContentPaths COMMAND powershell -NoProfile -File
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/TestPreviewContent.ps1")
        add_test(NAME CyberpunkBattleCameraTimeHarness COMMAND powershell -NoProfile -File
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/TestBattleCameraTime.ps1")
    endif()
    add_executable(CyberpunkBattleEncounterTests tests/preview/TestBattleEncounter.cpp)
    target_link_libraries(CyberpunkBattleEncounterTests PRIVATE cyberpunk_preview)
    if(EXISTS "D:/ProjectData/Research/PokemonColosseum/OutskirtStand/output/outskirt_outdoor_engine.glb")
        add_test(NAME CyberpunkBattleEncounter COMMAND CyberpunkBattleEncounterTests
            "D:/ProjectData/Research/PokemonColosseum" "${CMAKE_CURRENT_SOURCE_DIR}"
            "${CMAKE_CURRENT_BINARY_DIR}/encounter-tests" "D:/ProjectData/Games/PokemonCyberpunk/BattlePreview")
        set_tests_properties(CyberpunkBattleEncounter PROPERTIES TIMEOUT 120)
    endif()
    foreach(_fixture IN ITEMS BattlePluginFixture BattlePluginMissingEntryFixture)
        add_library(${_fixture} MODULE tests/preview/BattlePluginFixture.cpp)
        target_include_directories(${_fixture} PRIVATE "${CYBERPUNK_PREVIEW_ROOT}" "${PHLOSION_ENGINE_ROOT}/src")
        set_target_properties(${_fixture} PROPERTIES PREFIX "")
    endforeach()
    target_compile_definitions(BattlePluginMissingEntryFixture PRIVATE CYBERPUNK_FIXTURE_NO_ENTRY)
    add_executable(CyberpunkBattlePluginTests tests/preview/TestBattlePluginResources.cpp)
    target_link_libraries(CyberpunkBattlePluginTests PRIVATE cyberpunk_preview)
    add_dependencies(CyberpunkBattlePluginTests BattlePluginFixture BattlePluginMissingEntryFixture)
    add_test(NAME CyberpunkBattlePluginLifetimes COMMAND CyberpunkBattlePluginTests
        "$<TARGET_FILE:BattlePluginFixture>" "$<TARGET_FILE:BattlePluginMissingEntryFixture>"
        "${CMAKE_CURRENT_BINARY_DIR}/plugin-lifecycle/events.log")
    set_tests_properties(CyberpunkBattlePluginLifetimes PROPERTIES TIMEOUT 30)
    add_executable(CyberpunkNarrativeTests "${PHLOSION_ENGINE_ROOT}/tests/TestNarrativeSequence.cpp")
    target_link_libraries(CyberpunkNarrativeTests PRIVATE Phlosion::Narrative)
    add_test(NAME CyberpunkNarrativeContracts COMMAND CyberpunkNarrativeTests)
    add_executable(CyberpunkOutskirtStoryTests tests/preview/TestOutskirtStory.cpp)
    add_executable(CyberpunkOutskirtInteriorTests tests/preview/TestOutskirtInterior.cpp)
    target_link_libraries(CyberpunkOutskirtInteriorTests PRIVATE cyberpunk_preview)
    add_test(NAME CyberpunkOutskirtInterior COMMAND CyberpunkOutskirtInteriorTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_interior.json")
    if(EXISTS "D:/ProjectData/Research/PokemonColosseum/OutskirtInterior/interior.json")
        add_test(NAME CyberpunkOutskirtInteriorAssets COMMAND CyberpunkOutskirtInteriorTests
            "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_interior.json"
            "D:/ProjectData/Research/PokemonColosseum/OutskirtInterior")
    endif()
    add_executable(CyberpunkWorldMapTests tests/WorldMapTravelTests.cpp)
    target_link_libraries(CyberpunkWorldMapTests PRIVATE cyberpunk_preview)
    add_test(NAME CyberpunkWorldMapContracts COMMAND CyberpunkWorldMapTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_overworld_preview.json")
    target_link_libraries(CyberpunkOutskirtStoryTests PRIVATE cyberpunk_preview)
    add_test(NAME CyberpunkOutskirtStoryContracts COMMAND CyberpunkOutskirtStoryTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_story.json")
    add_executable(CyberpunkBattleArrivalTests tests/preview/TestBattleArrival.cpp)
    target_link_libraries(CyberpunkBattleArrivalTests PRIVATE cyberpunk_preview)
    add_test(NAME CyberpunkBattleArrival COMMAND CyberpunkBattleArrivalTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_battle_opening.json"
        "${PHLOSION_VFX_LIBRARY_SOURCE_DIR}")
    add_executable(CyberpunkFieldMenuTests tests/FieldMenuTests.cpp src/game/field/FieldMenu.cpp src/game/battle/BattleSession.cpp)
    target_link_libraries(CyberpunkFieldMenuTests PRIVATE Phlosion::UI nlohmann_json::nlohmann_json)
    add_test(NAME CyberpunkFieldMenus COMMAND CyberpunkFieldMenuTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_willie_battle_rules.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_field_menu.json")
    add_executable(CyberpunkBattlePresentationTests tests/preview/TestBattlePresentation.cpp)
    target_include_directories(CyberpunkBattlePresentationTests PRIVATE "${CYBERPUNK_PREVIEW_ROOT}")
    add_test(NAME CyberpunkBattlePresentation COMMAND CyberpunkBattlePresentationTests)
    add_executable(CyberpunkBattleAssetPreviewTests tests/preview/TestBattleAssetPreview.cpp
        src/game/preview/BattleAssetPreview.cpp)
    target_link_libraries(CyberpunkBattleAssetPreviewTests PRIVATE cyberpunk_preview engine_editor_core)
    add_test(NAME CyberpunkBattleAssetPreview COMMAND CyberpunkBattleAssetPreviewTests
        "${PHLOSION_VFX_LIBRARY_SOURCE_DIR}")
    add_executable(CyberpunkBattleIdleCameraTests
        src/game/preview/BattleIdleCamera.cpp tests/battle/BattleIdleCameraTests.cpp)
    target_link_libraries(CyberpunkBattleIdleCameraTests PRIVATE Engine)
    target_include_directories(CyberpunkBattleIdleCameraTests PRIVATE "${CYBERPUNK_PREVIEW_ROOT}")
    add_test(NAME CyberpunkBattleIdleCamera COMMAND CyberpunkBattleIdleCameraTests)
    add_executable(CyberpunkBattleWazaCameraTests
        src/game/preview/BattleIdleCamera.cpp
        src/game/preview/BattleWazaCamera.cpp
        tests/battle/BattleWazaCameraTests.cpp)
    target_link_libraries(CyberpunkBattleWazaCameraTests PRIVATE Engine)
    target_include_directories(CyberpunkBattleWazaCameraTests PRIVATE "${CYBERPUNK_PREVIEW_ROOT}")
    add_test(NAME CyberpunkBattleWazaCamera COMMAND CyberpunkBattleWazaCameraTests)
    add_executable(CyberpunkCameraProfileTests
        src/game/preview/BattleIdleCamera.cpp src/game/preview/BattleWazaCamera.cpp
        tests/battle/CameraProfileTests.cpp)
    target_link_libraries(CyberpunkCameraProfileTests PRIVATE Engine nlohmann_json::nlohmann_json)
    target_include_directories(CyberpunkCameraProfileTests PRIVATE "${CYBERPUNK_PREVIEW_ROOT}")
    add_test(NAME CyberpunkCameraProfiles COMMAND CyberpunkCameraProfileTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_battle_preview.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/battle/fixtures/camera_generalization.json")
    add_executable(CyberpunkCookedModelsTests tests/model/TestCyberpunkCookedModels.cpp)
    target_link_libraries(CyberpunkCookedModelsTests PRIVATE Engine)
    add_test(NAME CyberpunkCookedModels COMMAND CyberpunkCookedModelsTests
        "${CMAKE_CURRENT_SOURCE_DIR}/content/phlosion/objects")
    set_tests_properties(CyberpunkCookedModels PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(CyberpunkBattleRulesTests
        src/game/battle/BattleSession.cpp tests/battle/BattleSessionTests.cpp)
    target_link_libraries(CyberpunkBattleRulesTests PRIVATE nlohmann_json::nlohmann_json)
    target_include_directories(CyberpunkBattleRulesTests PRIVATE src/game/battle)
    target_compile_definitions(CyberpunkBattleRulesTests PRIVATE
        CYBERPUNK_RULES_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/legacy_battle_rules.json")
    add_test(NAME CyberpunkBattleRules COMMAND CyberpunkBattleRulesTests)
    add_executable(CyberpunkStarterMoveTests
        src/game/battle/BattleSession.cpp tests/battle/StarterMoveTests.cpp)
    target_link_libraries(CyberpunkStarterMoveTests PRIVATE nlohmann_json::nlohmann_json)
    target_include_directories(CyberpunkStarterMoveTests PRIVATE src/game/battle)
    target_compile_definitions(CyberpunkStarterMoveTests PRIVATE
        CYBERPUNK_STARTER_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_willie_battle_rules.json")
    add_test(NAME CyberpunkStarterMoves COMMAND CyberpunkStarterMoveTests)
    add_executable(CyberpunkBattleVfxTests
        src/game/vfx/BattleVfxPlugin.cpp tests/vfx/BattleVfxPluginTests.cpp)
    target_include_directories(CyberpunkBattleVfxTests PRIVATE
        "${CYBERPUNK_PREVIEW_ROOT}")
    target_link_libraries(CyberpunkBattleVfxTests PRIVATE Phlosion::VfxLibraryBridge)
    add_test(NAME CyberpunkBattleVfxLifecycle COMMAND CyberpunkBattleVfxTests)
    set_tests_properties(CyberpunkBattleVfxLifecycle PROPERTIES
        ENVIRONMENT "PHLOSION_VFX_LIBRARY_ROOT=${PHLOSION_VFX_LIBRARY_SOURCE_DIR}")
    add_executable(CyberpunkPreviewTests tests/preview/TestExplorationFixture.cpp)
    target_link_libraries(CyberpunkPreviewTests PRIVATE cyberpunk_preview)
    add_test(NAME CyberpunkPreviewContracts COMMAND CyberpunkPreviewTests)
    set_tests_properties(CyberpunkPreviewContracts PROPERTIES TIMEOUT 120)
    add_executable(CyberpunkBattleSequenceTests tests/preview/TestBattleSequence.cpp)
    target_link_libraries(CyberpunkBattleSequenceTests PRIVATE cyberpunk_preview)
    add_test(NAME CyberpunkBattleSequenceContracts COMMAND CyberpunkBattleSequenceTests)
    add_test(NAME CyberpunkPreviewEvidenceContracts
        COMMAND CyberpunkPreviewGuard selftest "${CMAKE_CURRENT_BINARY_DIR}/preview-evidence-tests")
    set_tests_properties(CyberpunkPreviewEvidenceContracts PROPERTIES
        TIMEOUT 120 ENVIRONMENT "SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1")
endif()

if (BUILD_TESTING)
    foreach(_effect IN ITEMS Starter Bite Confusion)
        add_executable(CyberpunkPortable${_effect}Contracts tests/vfx/Portable${_effect}Contracts.cpp)
        target_link_libraries(CyberpunkPortable${_effect}Contracts PRIVATE Phlosion::VfxLibraryBridge)
        string(TOLOWER "${_effect}" _effect_dir)
        if (_effect STREQUAL "Starter")
            set(_effect_dir "")
        endif()
        add_test(NAME CyberpunkPortable${_effect}
            COMMAND CyberpunkPortable${_effect}Contracts "${PHLOSION_VFX_LIBRARY_SOURCE_DIR}/effects/colosseum/${_effect_dir}")
    endforeach()
endif()
