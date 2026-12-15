cmake_minimum_required(VERSION 3.22)
project(PokemonCyberpunk LANGUAGES CXX)

# Match the engine's optimized Development profile, including assertions.
string(REPLACE "/DNDEBUG" "" CMAKE_CXX_FLAGS_RELWITHDEBINFO "${CMAKE_CXX_FLAGS_RELWITHDEBINFO}")
string(REPLACE "-DNDEBUG" "" CMAKE_CXX_FLAGS_RELWITHDEBINFO "${CMAKE_CXX_FLAGS_RELWITHDEBINFO}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (UNIX)
    # The game's modules link static engine and asset libraries on Linux.
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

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
include("${PHLOSION_ENGINE_ROOT}/cmake/ComposeMaterialProfile.cmake")
include(cmake/ComposeWorldMaterials.cmake)
phlosion_compose_material_profile(TARGET CyberpunkModelMaterialShaders
    POST_COMPOSE cyberpunk_compose_world_materials
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/materials/world"
    FIELD_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders/field"
    SOURCE_DIRECTORY "${POKEMON_MODEL_SUPPORT_SOURCE_DIR}/shaders/character")
include(cmake/ComposeRainFamily.cmake)
phlosion_compose_material_profile(TARGET CyberpunkRainMaterialShaders DIRECT_TRANSPARENT
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/materials/rain"
    SOURCE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/shaders/rain"
    POST_COMPOSE cyberpunk_compose_rain_family)
add_dependencies(CyberpunkModelMaterialShaders CyberpunkRainMaterialShaders)
include(cmake/ComposeDustFamily.cmake)
phlosion_compose_material_profile(TARGET CyberpunkDustMaterialShaders DIRECT_TRANSPARENT
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/materials/dust"
    SOURCE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dust"
    POST_COMPOSE cyberpunk_compose_dust_family)
add_dependencies(CyberpunkModelMaterialShaders CyberpunkDustMaterialShaders)

add_dependencies(PokemonModelPreviewPlugin CyberpunkModelMaterialShaders)
add_dependencies(PokemonModelRuntime CyberpunkModelMaterialShaders)
set_target_properties(PokemonModelRuntime PokemonModelPreviewPlugin PokemonModelCook PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
configure_file("${POKEMON_MODEL_SUPPORT_SOURCE_DIR}/config/character_materials.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/config/render/world_materials.json" COPYONLY)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/config/render/world_materials.json" _fol_profile)
string(REPLACE "\"vulkan\": {" "\"vulkan\": {\n    \"motion_vertex\": \".phlosion/materials/world/world_motion.vert.spv\",\n    \"surface\": \".phlosion/materials/world/world_surface.frag.spv\","
    _fol_profile "${_fol_profile}")
string(REPLACE "\"modes\": {" "\"modes\": {\n    \"238\": {\n      \"pbr_packing\": false,\n      \"opengl_debug_parameter\": false,\n      \"d3d12_debug_parameter\": false\n    }," _fol_profile "${_fol_profile}")
string(JSON _fol_profile SET "${_fol_profile}" modes 237 "{\"pbr_packing\":false,\"opengl_debug_parameter\":false,\"d3d12_debug_parameter\":false}")
# Standard PBR has no pixel discard or depth offset on fully opaque casters.
string(JSON _fol_profile SET "${_fol_profile}" modes 2 "{\"opaque_shadow_depth_only\":true}")
string(JSON _fol_profile SET "${_fol_profile}" modes 238 shared_local_lighting true)
string(JSON _fol_profile SET "${_fol_profile}" modes 238 foliage_composition true)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/config/render/pipeline_warmup.json" _pipeline_warmup)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/config/render/pipeline_warmup.json")
string(JSON _fol_profile SET "${_fol_profile}" d3d12_pipeline_warmup "${_pipeline_warmup}")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/config/render/vulkan_pipeline_warmup.json" _vulkan_pipeline_warmup)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/config/render/vulkan_pipeline_warmup.json")
string(JSON _fol_profile SET "${_fol_profile}" vulkan_pipeline_warmup "${_vulkan_pipeline_warmup}")
string(JSON _fol_profile SET "${_fol_profile}" version 3)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/config/render/transparent_families.json" _transparent_families)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/config/render/transparent_families.json")
string(JSON _fol_profile SET "${_fol_profile}" transparent_families "${_transparent_families}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_SOURCE_DIR}/config/render/world_materials.json" CONTENT "${_fol_profile}\n" @ONLY)

set(CYBERPUNK_GAME_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/src")
add_library(cyberpunk_game STATIC
    src/game/settings/GraphicsSettings.cpp
    src/game/settings/GraphicsMenu.cpp
    src/game/environment/RainPresets.cpp
    src/game/environment/RainArt.cpp
    src/game/environment/Cp2077Rain.cpp
    src/game/environment/Cp2077RainV2.cpp
    src/game/environment/WeatherControls.cpp
    src/game/environment/WorldEnvironment.cpp
    src/game/environment/StormSimulation.cpp
    src/game/environment/StormAudio.cpp
    src/game/environment/SandstormProfile.cpp
    src/game/environment/OutdoorDust.cpp
    src/game/environment/OutdoorWind.cpp
    src/game/environment/OutdoorRain.cpp
    src/game/environment/OutdoorProfile.cpp
    src/game/environment/OutdoorSurfaces.cpp
    src/game/environment/FoliageWind.cpp
    src/game/environment/OutdoorFoliage.cpp
    src/game/environment/DesertVegetation.cpp
    src/game/environment/WeatherAudio.cpp
    src/game/environment/WeatherAcoustics.cpp
    src/game/environment/OutskirtLighting.cpp
    src/game/environment/OutskirtDiffuse.cpp
    src/game/field/FieldMenu.cpp
    src/game/field/WorldMapTravel.cpp
    src/game/battle/presentation/BattleMenus.cpp
    src/game/field/presentation/FieldUiAssets.cpp
    src/game/field/presentation/DialogueOverlay.cpp
    src/game/field/presentation/WorldMapOverlay.cpp
    src/game/field/presentation/FieldMenuOverlay.cpp
    src/game/field/presentation/FieldSummaryModel.cpp
    src/game/field/presentation/FieldMenuAudio.cpp
    src/game/battle/presentation/BattleHudAtlas.cpp
    src/game/battle/presentation/BattleIdleCamera.cpp
    src/game/battle/presentation/BattleWazaCamera.cpp
    src/game/battle/presentation/BattleArrival.cpp
    src/game/battle/presentation/BattleRecall.cpp
    src/game/battle/presentation/BattlePokeBall.cpp
    src/game/battle/presentation/BattlePluginResources.cpp
    src/game/battle/BattleEncounter.cpp
    src/game/battle/presentation/BattleCameraDirector.cpp
    src/game/battle/presentation/BattleAnimation.cpp
    src/game/battle/presentation/BattleAssets.cpp
    src/game/battle/presentation/BattleAudio.cpp
    src/game/battle/presentation/BattleDisplay.cpp
    src/game/battle/presentation/BattleMoveEffects.cpp
    src/game/battle/presentation/BattlePresentation.cpp
    src/game/battle/presentation/BattleUiAssets.cpp
    src/game/battle/presentation/BattleRulesOverlay.cpp
    src/game/battle/BattleSequence.cpp
    src/game/battle/presentation/BattleVfxPlugin.cpp
    src/game/field/ExplorationScene.cpp
    src/game/field/StationLayout.cpp
    src/game/field/StationActorRuntime.cpp
    src/game/field/presentation/StationBoundary.cpp
    src/game/field/ExplorationCourse.cpp
    src/game/field/ExplorationSession.cpp
    src/game/field/OutskirtStory.cpp
    src/game/field/OutskirtInterior.cpp
    src/game/field/presentation/StationSurfacePaint.cpp
    src/game/field/presentation/OutskirtCloth.cpp
    src/game/field/presentation/OutskirtHairWind.cpp
    src/game/field/presentation/ExplorationPresentation.cpp)
target_include_directories(cyberpunk_game PUBLIC "${CYBERPUNK_GAME_ROOT}")
target_compile_definitions(cyberpunk_game PRIVATE CYBERPUNK_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
include("${PHLOSION_ENGINE_ROOT}/cmake/ProjectRenderers.cmake")
phlosion_project_renderers(cyberpunk_game "${CMAKE_CURRENT_SOURCE_DIR}/phlosion.project.json")
target_link_libraries(cyberpunk_game PUBLIC Engine Phlosion::UI Phlosion::Camera Phlosion::AudioSdl Phlosion::VfxLibraryBridge engine_sdl_replay)
target_link_libraries(cyberpunk_game PUBLIC Phlosion::Narrative Phlosion::Collision)
add_executable(CyberpunkRuntime src/runtime/CyberpunkRuntimeMain.cpp)
add_dependencies(CyberpunkRuntime CyberpunkModelMaterialShaders)
target_link_libraries(CyberpunkRuntime PRIVATE cyberpunk_game)
add_library(CyberpunkEditorPlugin MODULE src/editor/CyberpunkEditorPlugin.cpp
    src/editor/BattleAssetPreview.cpp src/editor/OutskirtOutliner.cpp
    src/editor/RainComparisonControls.cpp src/editor/StationLayoutEditor.cpp)
add_dependencies(CyberpunkEditorPlugin CyberpunkModelMaterialShaders)
target_link_libraries(CyberpunkEditorPlugin PRIVATE cyberpunk_game engine_editor_core Phlosion::VfxLibraryBridge)
target_compile_definitions(CyberpunkEditorPlugin PRIVATE
    PHLOSION_EDITOR_BUILD_CONFIGURATION="$<CONFIG>")
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # The project descriptor resolves editor modules with the lib prefix.
    set_target_properties(PokemonModelPreviewPlugin PROPERTIES PREFIX "lib")
else()
    set_target_properties(CyberpunkEditorPlugin PROPERTIES PREFIX "")
endif()
add_executable(CyberpunkExplorationGuard tools/field/ExplorationGuard.cpp)
target_link_libraries(CyberpunkExplorationGuard PRIVATE cyberpunk_game scene_fixture_verification)
# Research launchers retain these filenames until their owning repo migrates.
foreach(_compat IN ITEMS "CyberpunkRuntime;CyberpunkPreviewRuntime" "CyberpunkExplorationGuard;CyberpunkPreviewGuard")
    list(GET _compat 0 _current_target)
    list(GET _compat 1 _legacy_target)
    set(_legacy_path "$<TARGET_FILE_DIR:${_current_target}>/${_legacy_target}${CMAKE_EXECUTABLE_SUFFIX}")
    add_custom_command(TARGET ${_current_target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:${_current_target}>" "${_legacy_path}"
        VERBATIM)
    add_custom_target(${_legacy_target}
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:${_current_target}>" "${_legacy_path}"
        DEPENDS ${_current_target} VERBATIM)
endforeach()
find_package(Threads REQUIRED)
add_library(CyberpunkBattleVfx MODULE src/game/vfx/BattleVfxPlugin.cpp)
target_include_directories(CyberpunkBattleVfx PRIVATE
    "${CYBERPUNK_GAME_ROOT}")
target_link_libraries(CyberpunkBattleVfx PRIVATE Phlosion::VfxLibraryBridge Threads::Threads)
set_target_properties(CyberpunkBattleVfx PROPERTIES PREFIX "")
find_package(nlohmann_json CONFIG REQUIRED)
add_library(CyberpunkBattleRules MODULE
    src/game/battle/BattleSession.cpp src/game/battle/BattleRulesPlugin.cpp)
target_include_directories(CyberpunkBattleRules PRIVATE
    "${CYBERPUNK_GAME_ROOT}")
target_link_libraries(CyberpunkBattleRules PRIVATE nlohmann_json::nlohmann_json)
set_target_properties(CyberpunkBattleRules PROPERTIES PREFIX "")
# These modules exchange renderer interfaces with the hosts. Build them with the
# same headers; stale model/VFX DLLs must never survive a normal host rebuild.
add_dependencies(CyberpunkRuntime PokemonModelRuntime CyberpunkBattleVfx CyberpunkBattleRules)
add_dependencies(CyberpunkEditorPlugin PokemonModelRuntime PokemonModelPreviewPlugin CyberpunkBattleVfx CyberpunkBattleRules)
add_dependencies(CyberpunkExplorationGuard PokemonModelRuntime CyberpunkBattleVfx CyberpunkBattleRules)
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(_editor_stage "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/editor/$<CONFIG>")
    install(TARGETS CyberpunkRuntime CyberpunkBattleVfx CyberpunkBattleRules PokemonModelRuntime
        DESTINATION . COMPONENT CyberpunkReviewRuntime)
    install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/phlosion-engine/generated/vulkan/"
        DESTINATION shaders/vulkan COMPONENT CyberpunkReviewRuntime FILES_MATCHING PATTERN "*.spv")
    add_custom_target(CyberpunkStageEditorModules
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${_editor_stage}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:CyberpunkEditorPlugin>"
            "$<TARGET_FILE:PokemonModelPreviewPlugin>"
            "$<TARGET_FILE:PokemonModelRuntime>"
            "$<TARGET_FILE:CyberpunkBattleVfx>"
            "$<TARGET_FILE:CyberpunkBattleRules>"
            "$<TARGET_FILE:CyberpunkRuntime>"
            "${_editor_stage}"
        COMMAND "${CMAKE_COMMAND}" --install "${CMAKE_CURRENT_BINARY_DIR}" --config "$<CONFIG>"
            --component CyberpunkReviewRuntime --prefix "${_editor_stage}/review-runtime" --strip
        DEPENDS CyberpunkEditorPlugin PokemonModelPreviewPlugin PokemonModelRuntime
            CyberpunkBattleVfx CyberpunkBattleRules CyberpunkRuntime
        VERBATIM)
endif()
if(MSVC)
    target_sources(CyberpunkRuntime PRIVATE src/runtime/CyberpunkRuntime.manifest)
    foreach(target IN ITEMS cyberpunk_game CyberpunkRuntime CyberpunkEditorPlugin CyberpunkExplorationGuard CyberpunkBattleVfx CyberpunkBattleRules)
        target_compile_options(${target} PRIVATE /W4 /WX /permissive- /Zc:__cplusplus)
    endforeach()
else()
    foreach(target IN ITEMS cyberpunk_game CyberpunkRuntime CyberpunkEditorPlugin CyberpunkExplorationGuard CyberpunkBattleVfx CyberpunkBattleRules)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endforeach()
endif()

include(CTest)
option(CYBERPUNK_ENABLE_PRIVATE_TESTS "Register tests that require prepared private content" ON)
if(BUILD_TESTING)
    set(_vfx_test_environment "PHLOSION_VFX_LIBRARY_ROOT=${PHLOSION_VFX_LIBRARY_SOURCE_DIR}")
    set(_rain_test_audio_root "$ENV{PHLOSION_RAIN_AUDIO_ROOT}")
    if(NOT _rain_test_audio_root)
        set(_rain_test_audio_root "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/weather/rain-dance/v1")
    endif()
    find_package(Python3 3.11 COMPONENTS Interpreter QUIET)
    add_executable(CyberpunkStationLayoutTests tests/field/TestStationLayout.cpp src/editor/StationLayoutEditor.cpp)
    target_link_libraries(CyberpunkStationLayoutTests PRIVATE cyberpunk_game)
    # The timing test reads the real roster but only checks that the model paths resolve.
    set(_resident_project "${CMAKE_CURRENT_SOURCE_DIR}")
    if(NOT CYBERPUNK_ENABLE_PRIVATE_TESTS OR
       (NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/content/phlosion/Imported/residents" AND
        NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/content/phlosion/Imported/publication-outskirt-interior-v1.json"))
        set(_resident_project "${CMAKE_CURRENT_BINARY_DIR}/station-resident-fixture")
        set(_resident_models "${_resident_project}/content/phlosion/Imported/residents")
        configure_file(config/scenes/outskirt_stand_residents.json
            "${_resident_project}/config/scenes/outskirt_stand_residents.json" COPYONLY)
        file(MAKE_DIRECTORY "${_resident_models}")
        foreach(_model IN ITEMS Bartender BoothVisitorMan BoothVisitorWoman CounterPatron)
            file(TOUCH "${_resident_models}/${_model}.glb")
        endforeach()
    endif()
    target_compile_definitions(CyberpunkStationLayoutTests PRIVATE CYBERPUNK_TEST_RESIDENT_PROJECT="${_resident_project}")
    add_test(NAME CyberpunkStationLayout COMMAND CyberpunkStationLayoutTests "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_station_layout.json")
    add_executable(CyberpunkOutdoorProfileTests tests/environment/TestOutdoorProfile.cpp)
    target_link_libraries(CyberpunkOutdoorProfileTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkOutdoorProfile COMMAND CyberpunkOutdoorProfileTests)
    add_executable(CyberpunkBattlePerformanceTests tests/battle/TestBattlePerformance.cpp)
    target_link_libraries(CyberpunkBattlePerformanceTests PRIVATE cyberpunk_game)
    foreach(mode IN ITEMS disabled immediate deferred overflow)
        add_test(NAME CyberpunkBattlePerformance-${mode} COMMAND CyberpunkBattlePerformanceTests ${mode})
    endforeach()
    add_executable(CyberpunkGraphicsSettingsTests tests/settings/TestGraphicsSettings.cpp)
    target_link_libraries(CyberpunkGraphicsSettingsTests PRIVATE cyberpunk_game)
    foreach(mode IN ITEMS menu legacy environment cli)
        add_test(NAME CyberpunkGraphicsSettings-${mode} COMMAND CyberpunkGraphicsSettingsTests ${mode})
    endforeach()
    add_executable(CyberpunkDustNative tests/environment/TestDustNative.cpp)
    target_link_libraries(CyberpunkDustNative PRIVATE cyberpunk_game engine_platform engine_render)
    add_executable(CyberpunkSandstormAudioReview tools/audio/RenderSandstormAudio.cpp)
    target_link_libraries(CyberpunkSandstormAudioReview PRIVATE cyberpunk_game)
    add_executable(CyberpunkSandstormTests tests/environment/TestSandstorm.cpp)
    target_link_libraries(CyberpunkSandstormTests PRIVATE cyberpunk_game)
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/sandstorm/v1/environment.json")
        add_test(NAME CyberpunkSandstormPrivate COMMAND CyberpunkSandstormTests
            "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/sandstorm/v1/environment.json")
    endif()
    add_executable(CyberpunkWeatherControlsTests tests/environment/TestWeatherControls.cpp)
    target_link_libraries(CyberpunkWeatherControlsTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkWeatherControls COMMAND CyberpunkWeatherControlsTests)
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/sandstorm/v1/environment.json")
        add_test(NAME CyberpunkWeatherControlsSandstorm COMMAND CyberpunkWeatherControlsTests --sandstorm)
    endif()
    add_executable(CyberpunkWorldEnvironmentTests tests/environment/TestWorldEnvironment.cpp)
    target_link_libraries(CyberpunkWorldEnvironmentTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkWorldEnvironment COMMAND CyberpunkWorldEnvironmentTests)
    add_executable(CyberpunkRainComparisonTests tests/environment/TestRainComparisons.cpp src/editor/RainComparisonControls.cpp)
    target_link_libraries(CyberpunkRainComparisonTests PRIVATE cyberpunk_game)
    add_executable(CyberpunkRainHybridExperimentTests tests/environment/TestRainHybridExperiment.cpp)
    target_link_libraries(CyberpunkRainHybridExperimentTests PRIVATE cyberpunk_game)
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/v4/v4.json")
        add_test(NAME CyberpunkRainHybridExperimentPrivate COMMAND CyberpunkRainHybridExperimentTests "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/audio-v1/audio.json")
        add_test(NAME CyberpunkRainComparisonsPrivate COMMAND CyberpunkRainComparisonTests)
    endif()
    add_executable(CyberpunkFoliageTests tests/environment/TestFoliage.cpp)
    target_link_libraries(CyberpunkFoliageTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkFoliage COMMAND CyberpunkFoliageTests)
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/outskirt-station/v1/vegetation/manifest.json")
        add_test(NAME CyberpunkVegetationPrivate COMMAND CyberpunkFoliageTests
            "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/outskirt-station/v1/foliage"
            "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/outskirt-station/v1/vegetation")
    endif()
    add_executable(CyberpunkRainPresetsTests tests/environment/TestRainPresets.cpp)
    target_link_libraries(CyberpunkRainPresetsTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkRainPresets COMMAND CyberpunkRainPresetsTests)
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${_rain_test_audio_root}/light.wav")
        add_test(NAME CyberpunkRainPresetsPrivate COMMAND CyberpunkRainPresetsTests --prepared-audio)
        set_tests_properties(CyberpunkRainPresetsPrivate PROPERTIES ENVIRONMENT "${_vfx_test_environment}")
    endif()
    add_executable(CyberpunkCp2077RainAudioTests tests/environment/TestCp2077RainAudio.cpp)
    target_link_libraries(CyberpunkCp2077RainAudioTests PRIVATE cyberpunk_game)
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/audio-v1/audio.json")
        add_test(NAME CyberpunkCp2077RainAudioPrivate COMMAND CyberpunkCp2077RainAudioTests
            "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/audio-v1"
            "${CMAKE_CURRENT_SOURCE_DIR}/artifacts/cp2077-only-preview/audio-contracts")
    endif()
    add_executable(CyberpunkCp2077RainTests tests/environment/TestCp2077Rain.cpp)
    add_executable(CyberpunkCp2077RainV2Tests tests/environment/TestCp2077RainV2.cpp)
    target_link_libraries(CyberpunkCp2077RainV2Tests PRIVATE cyberpunk_game)

    find_package(SDL2 CONFIG REQUIRED)
    find_package(glad CONFIG REQUIRED)
    find_package(Vulkan REQUIRED)
    add_executable(CyberpunkRainLightingNativeTests tests/environment/TestRainLightingNative.cpp)
    target_include_directories(CyberpunkRainLightingNativeTests PRIVATE "${PHLOSION_ENGINE_ROOT}/tests")
    target_link_libraries(CyberpunkRainLightingNativeTests PRIVATE Phlosion::Render SDL2::SDL2 glad::glad Vulkan::Vulkan)
    if(WIN32)
        target_link_libraries(CyberpunkRainLightingNativeTests PRIVATE d3d12 d3dcompiler dxgi)
    endif()
    set(_rain_native_spv "${CMAKE_CURRENT_BINARY_DIR}/generated/rain_lighting_fixture.comp.spv")
    target_compile_definitions(CyberpunkRainLightingNativeTests PRIVATE
        CYBERPUNK_RAIN_HLSL="${CMAKE_CURRENT_SOURCE_DIR}/shaders/field/cp2077_rain.hlsl"
        CYBERPUNK_RAIN_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/environment/rain_native/lighting_hlsl.txt"
        CYBERPUNK_RAIN_SPV="${_rain_native_spv}")
    add_custom_command(OUTPUT "${_rain_native_spv}"
        COMMAND "${PHLOSION_GLSLANG_VALIDATOR}" -V --target-env vulkan1.1
            "-I${CMAKE_CURRENT_SOURCE_DIR}/shaders/field"
            -o "${_rain_native_spv}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/environment/rain_native/lighting.comp"
        DEPENDS tests/environment/rain_native/lighting.comp shaders/field/cp2077_rain.glsl)
    target_sources(CyberpunkRainLightingNativeTests PRIVATE "${_rain_native_spv}")


    add_executable(CyberpunkRainMotionNativeTests tests/environment/TestRainMotionNative.cpp)
    target_include_directories(CyberpunkRainMotionNativeTests PRIVATE "${PHLOSION_ENGINE_ROOT}/tests" "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(CyberpunkRainMotionNativeTests PRIVATE Phlosion::Render SDL2::SDL2 glad::glad Vulkan::Vulkan)
    if(WIN32)
        target_link_libraries(CyberpunkRainMotionNativeTests PRIVATE d3d12 d3dcompiler dxgi)
    endif()
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/shaders/field/cp2077_motion.glsl" _rain_motion_body)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/environment/rain_native/motion.glsl")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/tests/environment/rain_native/motion.glsl" _rain_motion_fixture)
    string(REPLACE "// PRODUCTION_MOTION" "${_rain_motion_body}" _rain_motion_fixture "${_rain_motion_fixture}")
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/motion_expanded.glsl" CONTENT "${_rain_motion_fixture}" @ONLY)
    set(_rain_motion_spv "${CMAKE_CURRENT_BINARY_DIR}/generated/rain_motion_fixture.comp.spv")
    target_compile_definitions(CyberpunkRainMotionNativeTests PRIVATE
        CYBERPUNK_RAIN_MOTION="${CMAKE_CURRENT_SOURCE_DIR}/shaders/field/cp2077_motion.glsl"
        CYBERPUNK_RAIN_MOTION_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/environment/rain_native/motion.glsl"
        CYBERPUNK_RAIN_MOTION_SPV="${_rain_motion_spv}")
    add_custom_command(OUTPUT "${_rain_motion_spv}"
        COMMAND "${PHLOSION_GLSLANG_VALIDATOR}" -V --target-env vulkan1.1
            "-I${CMAKE_CURRENT_BINARY_DIR}/generated"
            -o "${_rain_motion_spv}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/environment/rain_native/motion.comp"
        DEPENDS tests/environment/rain_native/motion.comp "${CMAKE_CURRENT_BINARY_DIR}/generated/motion_expanded.glsl")
    target_sources(CyberpunkRainMotionNativeTests PRIVATE "${_rain_motion_spv}")

    add_executable(CyberpunkCp2077RainGpuTests tests/environment/TestCp2077RainGpu.cpp)
    target_link_libraries(CyberpunkCp2077RainGpuTests PRIVATE cyberpunk_game engine_platform engine_render)
    if(WIN32)
        target_link_libraries(CyberpunkCp2077RainGpuTests PRIVATE d3d11 d3dcompiler dxgi)
    endif()
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/v4/v4.json")
        add_test(NAME CyberpunkCp2077RainV4GpuPrivate COMMAND CyberpunkCp2077RainGpuTests
            "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/v2"
            "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/v3"
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/field/cp2077_motion.glsl"
            "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/v4")
    endif()
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/v3/v3.json")
        add_test(NAME CyberpunkCp2077RainGpuPrivate COMMAND CyberpunkCp2077RainGpuTests
            "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/v2"
            "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/v3"
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/field/cp2077_motion.glsl")
    endif()
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/v2/v2.json")
        add_test(NAME CyberpunkCp2077RainV2Private COMMAND CyberpunkCp2077RainV2Tests
            "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/v2"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/environment/cp2077_motion_vectors.json")
    endif()
    target_link_libraries(CyberpunkCp2077RainTests PRIVATE cyberpunk_game)
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/v1/manifest.json")
        add_test(NAME CyberpunkCp2077RainPrivate COMMAND CyberpunkCp2077RainTests
            "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/cp2077-rain/v1")
    endif()
    add_executable(CyberpunkWeatherSurfacesTests tests/environment/TestWeatherSurfaces.cpp)
    add_executable(CyberpunkWeatherAcousticsTests tests/environment/TestWeatherAcoustics.cpp)
    target_link_libraries(CyberpunkWeatherAcousticsTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkWeatherAcoustics COMMAND CyberpunkWeatherAcousticsTests)
    target_link_libraries(CyberpunkWeatherSurfacesTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkWeatherSurfaces COMMAND CyberpunkWeatherSurfacesTests)
    set_tests_properties(CyberpunkWorldEnvironment CyberpunkRainPresets
        CyberpunkWeatherAcoustics CyberpunkWeatherSurfaces
        PROPERTIES ENVIRONMENT "${_vfx_test_environment}")
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${_rain_test_audio_root}/light.wav")
        add_test(NAME CyberpunkWeatherAcousticsPrivate COMMAND CyberpunkWeatherAcousticsTests --prepared-audio)
        set_tests_properties(CyberpunkWeatherAcousticsPrivate PROPERTIES ENVIRONMENT "${_vfx_test_environment}")
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.phlosion/wet-surfaces/v1/wet.json")
            add_test(NAME CyberpunkWeatherSurfacesPrivate COMMAND CyberpunkWeatherSurfacesTests --prepared-surfaces)
            set_tests_properties(CyberpunkWeatherSurfacesPrivate PROPERTIES
                ENVIRONMENT "${_vfx_test_environment};PHLOSION_BATTLE_POKEMON_ROOT=${CMAKE_CURRENT_SOURCE_DIR}")
        endif()
    endif()
    add_executable(CyberpunkUiAssetsTests tests/field/TestUiAssets.cpp)
    target_link_libraries(CyberpunkUiAssetsTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkUiAssets COMMAND CyberpunkUiAssetsTests)
    add_executable(CyberpunkFieldFlowTests tests/field/TestFieldFlow.cpp src/game/battle/BattleSession.cpp)
    target_link_libraries(CyberpunkFieldFlowTests PRIVATE cyberpunk_game)
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "D:/ProjectData/Games/PokemonCyberpunk/FieldMenus/field_ui.json")
        add_test(NAME CyberpunkFieldFlowPrivate COMMAND CyberpunkFieldFlowTests
            "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/field-flow-tests/$<CONFIG>"
            "D:/ProjectData/Games/PokemonCyberpunk/FieldMenus" "D:/Projects/Research/Pokemon/Colosseum")
        set_tests_properties(CyberpunkFieldFlowPrivate PROPERTIES TIMEOUT 600)
    endif()
    add_executable(CyberpunkMoveDefinitionsTests tests/battle/TestMoveDefinitions.cpp)
    target_link_libraries(CyberpunkMoveDefinitionsTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkMoveDefinitions COMMAND CyberpunkMoveDefinitionsTests
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/move_presentations.json")
    add_executable(CyberpunkBattleStateTests
        tests/battle/TestBattleState.cpp src/game/battle/BattleSession.cpp)
    target_link_libraries(CyberpunkBattleStateTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkBattleState COMMAND CyberpunkBattleStateTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_willie_battle_rules.json"
        "${CMAKE_CURRENT_BINARY_DIR}/battle-state-tests/$<CONFIG>")
    add_executable(CyberpunkBattleCameraDirectorTests tests/battle/TestBattleCameraDirector.cpp)
    target_link_libraries(CyberpunkBattleCameraDirectorTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkBattleCameraDirector COMMAND CyberpunkBattleCameraDirectorTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_battle_preview.json")
    if(WIN32)
        find_program(CYBERPUNK_POWERSHELL NAMES pwsh powershell REQUIRED)
        add_test(NAME CyberpunkContentPaths
            COMMAND "${CYBERPUNK_POWERSHELL}" -NoProfile -ExecutionPolicy Bypass -File
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/TestCyberpunkContent.ps1")
        set(_camera_test_python)
        if(Python3_Interpreter_FOUND)
            list(APPEND _camera_test_python -PythonExecutable "${Python3_EXECUTABLE}")
        endif()
        add_test(NAME CyberpunkBattleCameraTimeHarness
            COMMAND "${CYBERPUNK_POWERSHELL}" -NoProfile -ExecutionPolicy Bypass -File
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/TestBattleCameraTime.ps1" ${_camera_test_python})
    endif()
    add_executable(CyberpunkBattleEncounterTests tests/battle/TestBattleEncounter.cpp)
    target_link_libraries(CyberpunkBattleEncounterTests PRIVATE cyberpunk_game)
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "D:/Projects/Research/Pokemon/Colosseum/OutskirtStand/output/outskirt_outdoor_engine.glb")
        add_test(NAME CyberpunkBattleEncounter COMMAND CyberpunkBattleEncounterTests
            "D:/Projects/Research/Pokemon/Colosseum" "${CMAKE_CURRENT_SOURCE_DIR}"
            "${CMAKE_CURRENT_BINARY_DIR}/encounter-tests" "D:/ProjectData/Games/PokemonCyberpunk/BattlePreview")
        set_tests_properties(CyberpunkBattleEncounter PROPERTIES TIMEOUT 120)
    endif()
    foreach(_fixture IN ITEMS BattlePluginFixture BattlePluginMissingEntryFixture)
        add_library(${_fixture} MODULE tests/battle/BattlePluginFixture.cpp)
        target_include_directories(${_fixture} PRIVATE "${CYBERPUNK_GAME_ROOT}" "${PHLOSION_ENGINE_ROOT}/src")
        set_target_properties(${_fixture} PROPERTIES PREFIX "")
    endforeach()
    target_compile_definitions(BattlePluginMissingEntryFixture PRIVATE CYBERPUNK_FIXTURE_NO_ENTRY)
    add_executable(CyberpunkBattlePluginTests tests/battle/TestBattlePluginResources.cpp)
    target_link_libraries(CyberpunkBattlePluginTests PRIVATE cyberpunk_game)
    add_dependencies(CyberpunkBattlePluginTests BattlePluginFixture BattlePluginMissingEntryFixture)
    add_test(NAME CyberpunkBattlePluginLifetimes COMMAND CyberpunkBattlePluginTests
        "$<TARGET_FILE:BattlePluginFixture>" "$<TARGET_FILE:BattlePluginMissingEntryFixture>"
        "${CMAKE_CURRENT_BINARY_DIR}/plugin-lifecycle/events.log")
    set_tests_properties(CyberpunkBattlePluginLifetimes PROPERTIES TIMEOUT 30)
    add_executable(CyberpunkBattleAssetsTests tests/battle/TestBattleAssets.cpp)
    add_library(BattleFlowVfxFixture MODULE tests/battle/BattleFlowVfxFixture.cpp)
    target_link_libraries(BattleFlowVfxFixture PRIVATE cyberpunk_game)
    set_target_properties(BattleFlowVfxFixture PROPERTIES PREFIX "")
    add_executable(CyberpunkBattleFlowTests tests/battle/TestBattleFlow.cpp)
    target_link_libraries(CyberpunkBattleFlowTests PRIVATE cyberpunk_game)
    add_dependencies(CyberpunkBattleFlowTests BattleFlowVfxFixture CyberpunkBattleRules)
    add_test(NAME CyberpunkBattleFlow COMMAND CyberpunkBattleFlowTests
        "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/battle-flow-tests/$<CONFIG>"
        "$<TARGET_FILE:CyberpunkBattleRules>" "$<TARGET_FILE:BattleFlowVfxFixture>"
        "${PHLOSION_VFX_LIBRARY_SOURCE_DIR}")
    set_tests_properties(CyberpunkBattleFlow PROPERTIES TIMEOUT 600)
    add_executable(CyberpunkBattleDisplayTests tests/battle/TestBattleDisplay.cpp)
    target_link_libraries(CyberpunkBattleDisplayTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkBattleDisplay COMMAND CyberpunkBattleDisplayTests)
    add_executable(CyberpunkBattleAudioTests tests/battle/TestBattleAudio.cpp)
    target_link_libraries(CyberpunkBattleAudioTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkBattleAudio COMMAND CyberpunkBattleAudioTests
        "${CMAKE_CURRENT_BINARY_DIR}/battle-audio-tests/$<CONFIG>")
    add_executable(CyberpunkBattleAnimationTests tests/battle/TestBattleAnimation.cpp)
    target_link_libraries(CyberpunkBattleAnimationTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkBattleAnimation COMMAND CyberpunkBattleAnimationTests
        "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/battle-animation-tests/$<CONFIG>"
        "${PHLOSION_VFX_LIBRARY_SOURCE_DIR}")
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/SV_PokeBall/pokeball.glb")
        add_test(NAME CyberpunkBattleAnimationArrival COMMAND CyberpunkBattleAnimationTests
            "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/battle-animation-arrival-tests/$<CONFIG>"
            "${PHLOSION_VFX_LIBRARY_SOURCE_DIR}" --arrival)
    endif()
    target_link_libraries(CyberpunkBattleAssetsTests PRIVATE cyberpunk_game)
    add_dependencies(CyberpunkBattleAssetsTests BattlePluginFixture)
    add_test(NAME CyberpunkBattleAssets COMMAND CyberpunkBattleAssetsTests
        "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/battle-asset-tests/$<CONFIG>"
        "$<TARGET_FILE:BattlePluginFixture>" "${PHLOSION_VFX_LIBRARY_SOURCE_DIR}")
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "D:/ProjectData/Games/PokemonCyberpunk/BattlePreview/Wes")
        add_dependencies(CyberpunkBattleAnimationTests PokemonModelRuntime)
        add_test(NAME CyberpunkBattleAnimationPrivate COMMAND CyberpunkBattleAnimationTests
            "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/battle-animation-private-tests/$<CONFIG>"
            "${PHLOSION_VFX_LIBRARY_SOURCE_DIR}" "$<TARGET_FILE:PokemonModelRuntime>")
        set_tests_properties(CyberpunkBattleAnimationPrivate PROPERTIES TIMEOUT 120)
        add_test(NAME CyberpunkBattleAssetsPrivate COMMAND CyberpunkBattleAssetsTests
            "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/battle-asset-private-tests/$<CONFIG>"
            "$<TARGET_FILE:BattlePluginFixture>" "${PHLOSION_VFX_LIBRARY_SOURCE_DIR}" --private)
        set_tests_properties(CyberpunkBattleAssetsPrivate PROPERTIES TIMEOUT 120)
    endif()
    add_executable(CyberpunkNarrativeTests "${PHLOSION_ENGINE_ROOT}/tests/TestNarrativeSequence.cpp")
    target_link_libraries(CyberpunkNarrativeTests PRIVATE Phlosion::Narrative)
    add_test(NAME CyberpunkNarrativeContracts COMMAND CyberpunkNarrativeTests)
    add_executable(CyberpunkOutskirtStoryTests tests/field/TestOutskirtStory.cpp)
    add_executable(CyberpunkOutskirtInteriorTests tests/field/TestOutskirtInterior.cpp)
    target_link_libraries(CyberpunkOutskirtInteriorTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkOutskirtInterior COMMAND CyberpunkOutskirtInteriorTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_interior.json")
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "D:/Projects/Research/Pokemon/Colosseum/OutskirtInterior/interior.json")
        add_test(NAME CyberpunkOutskirtInteriorAssets COMMAND CyberpunkOutskirtInteriorTests
            "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_interior.json"
            "D:/Projects/Research/Pokemon/Colosseum/OutskirtInterior")
    endif()
    add_executable(CyberpunkWorldMapTests tests/WorldMapTravelTests.cpp)
    target_link_libraries(CyberpunkWorldMapTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkWorldMapContracts COMMAND CyberpunkWorldMapTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_overworld_preview.json")
    target_link_libraries(CyberpunkOutskirtStoryTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkOutskirtStoryContracts COMMAND CyberpunkOutskirtStoryTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_story.json")
    add_executable(CyberpunkBattleArrivalTests tests/battle/TestBattleArrival.cpp)
    target_link_libraries(CyberpunkBattleArrivalTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkBattleArrival COMMAND CyberpunkBattleArrivalTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_battle_opening.json"
        "${PHLOSION_VFX_LIBRARY_SOURCE_DIR}")
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/SV_PokeBall/pokeball.glb")
        add_test(NAME CyberpunkBattleArrivalPrivate COMMAND CyberpunkBattleArrivalTests
            "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_battle_opening.json"
            "${PHLOSION_VFX_LIBRARY_SOURCE_DIR}" --native)
    endif()
    add_executable(CyberpunkFieldMenuTests tests/FieldMenuTests.cpp src/game/field/FieldMenu.cpp src/game/battle/BattleSession.cpp)
    target_include_directories(CyberpunkFieldMenuTests PRIVATE "${CYBERPUNK_GAME_ROOT}")
    target_link_libraries(CyberpunkFieldMenuTests PRIVATE Phlosion::UI nlohmann_json::nlohmann_json)
    add_test(NAME CyberpunkFieldMenus COMMAND CyberpunkFieldMenuTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_willie_battle_rules.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_field_menu.json")
    add_executable(CyberpunkBattlePresentationTests tests/battle/TestBattlePresentation.cpp)
    target_include_directories(CyberpunkBattlePresentationTests PRIVATE "${CYBERPUNK_GAME_ROOT}")
    add_test(NAME CyberpunkBattlePresentation COMMAND CyberpunkBattlePresentationTests)
    add_executable(CyberpunkBattleAssetPreviewTests tests/editor/TestBattleAssetPreview.cpp
        src/editor/BattleAssetPreview.cpp)
    target_link_libraries(CyberpunkBattleAssetPreviewTests PRIVATE cyberpunk_game engine_editor_core)
    add_test(NAME CyberpunkBattleAssetPreview COMMAND CyberpunkBattleAssetPreviewTests
        "${PHLOSION_VFX_LIBRARY_SOURCE_DIR}")
    add_executable(CyberpunkBattleIdleCameraTests
        src/game/battle/presentation/BattleIdleCamera.cpp tests/battle/BattleIdleCameraTests.cpp)
    target_link_libraries(CyberpunkBattleIdleCameraTests PRIVATE Engine)
    target_include_directories(CyberpunkBattleIdleCameraTests PRIVATE "${CYBERPUNK_GAME_ROOT}")
    add_test(NAME CyberpunkBattleIdleCamera COMMAND CyberpunkBattleIdleCameraTests)
    add_executable(CyberpunkBattleWazaCameraTests
        src/game/battle/presentation/BattleIdleCamera.cpp
        src/game/battle/presentation/BattleWazaCamera.cpp
        tests/battle/BattleWazaCameraTests.cpp)
    target_link_libraries(CyberpunkBattleWazaCameraTests PRIVATE Engine)
    target_include_directories(CyberpunkBattleWazaCameraTests PRIVATE "${CYBERPUNK_GAME_ROOT}")
    add_test(NAME CyberpunkBattleWazaCamera COMMAND CyberpunkBattleWazaCameraTests)
    add_executable(CyberpunkCameraProfileTests
        src/game/battle/presentation/BattleIdleCamera.cpp src/game/battle/presentation/BattleWazaCamera.cpp
        tests/battle/CameraProfileTests.cpp)
    target_link_libraries(CyberpunkCameraProfileTests PRIVATE Engine nlohmann_json::nlohmann_json)
    target_include_directories(CyberpunkCameraProfileTests PRIVATE "${CYBERPUNK_GAME_ROOT}")
    add_test(NAME CyberpunkCameraProfiles COMMAND CyberpunkCameraProfileTests
        "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_battle_preview.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/battle/fixtures/camera_generalization.json")
    add_executable(CyberpunkCookedModelsTests tests/model/TestCyberpunkCookedModels.cpp)
    target_link_libraries(CyberpunkCookedModelsTests PRIVATE Engine)
    if(CYBERPUNK_ENABLE_PRIVATE_TESTS AND IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/content/phlosion/objects")
        add_test(NAME CyberpunkCookedModels COMMAND CyberpunkCookedModelsTests
            "${CMAKE_CURRENT_SOURCE_DIR}/content/phlosion/objects")
        set_tests_properties(CyberpunkCookedModels PROPERTIES SKIP_RETURN_CODE 77)
    endif()
    add_executable(CyberpunkBattleRulesTests
        src/game/battle/BattleSession.cpp tests/battle/BattleSessionTests.cpp)
    target_link_libraries(CyberpunkBattleRulesTests PRIVATE nlohmann_json::nlohmann_json)
    target_include_directories(CyberpunkBattleRulesTests PRIVATE "${CYBERPUNK_GAME_ROOT}")
    target_compile_definitions(CyberpunkBattleRulesTests PRIVATE
        CYBERPUNK_RULES_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/legacy_battle_rules.json")
    add_test(NAME CyberpunkBattleRules COMMAND CyberpunkBattleRulesTests)
    add_executable(CyberpunkStarterMoveTests
        src/game/battle/BattleSession.cpp tests/battle/StarterMoveTests.cpp)
    target_link_libraries(CyberpunkStarterMoveTests PRIVATE nlohmann_json::nlohmann_json)
    target_include_directories(CyberpunkStarterMoveTests PRIVATE "${CYBERPUNK_GAME_ROOT}")
    target_compile_definitions(CyberpunkStarterMoveTests PRIVATE
        CYBERPUNK_STARTER_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_willie_battle_rules.json")
    add_test(NAME CyberpunkStarterMoves COMMAND CyberpunkStarterMoveTests)
    add_executable(CyberpunkSequenceTimingTests tests/battle/TestSequenceTiming.cpp)
    target_link_libraries(CyberpunkSequenceTimingTests PRIVATE nlohmann_json::nlohmann_json)
    target_include_directories(CyberpunkSequenceTimingTests PRIVATE "${CYBERPUNK_GAME_ROOT}")
    add_test(NAME CyberpunkSequenceTiming COMMAND CyberpunkSequenceTimingTests)
    add_executable(CyberpunkBattleVfxTests
        src/game/vfx/BattleVfxPlugin.cpp tests/vfx/BattleVfxPluginTests.cpp)
    target_include_directories(CyberpunkBattleVfxTests PRIVATE
        "${CYBERPUNK_GAME_ROOT}")
    target_link_libraries(CyberpunkBattleVfxTests PRIVATE Phlosion::VfxLibraryBridge Threads::Threads)
    add_test(NAME CyberpunkBattleVfxLifecycle COMMAND CyberpunkBattleVfxTests)
    set_tests_properties(CyberpunkBattleVfxLifecycle PROPERTIES
        ENVIRONMENT "${_vfx_test_environment}")
    add_executable(CyberpunkShadowCacheTests tests/field/TestOutskirtShadowCache.cpp)
    target_link_libraries(CyberpunkShadowCacheTests PRIVATE Engine)
    target_include_directories(CyberpunkShadowCacheTests PRIVATE "${CYBERPUNK_GAME_ROOT}")
    add_test(NAME CyberpunkShadowCacheContracts COMMAND CyberpunkShadowCacheTests)

    add_executable(CyberpunkExplorationTests tests/field/TestExplorationFixture.cpp)
    target_link_libraries(CyberpunkExplorationTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkExplorationContracts COMMAND CyberpunkExplorationTests)
    set_tests_properties(CyberpunkExplorationContracts PROPERTIES TIMEOUT 120)
    add_executable(CyberpunkBattleSequenceTests tests/battle/TestBattleSequence.cpp)
    target_link_libraries(CyberpunkBattleSequenceTests PRIVATE cyberpunk_game)
    add_test(NAME CyberpunkBattleSequenceContracts COMMAND CyberpunkBattleSequenceTests)
    add_test(NAME CyberpunkExplorationEvidenceContracts
        COMMAND CyberpunkExplorationGuard selftest "${CMAKE_CURRENT_BINARY_DIR}/preview-evidence-tests")
    set_tests_properties(CyberpunkExplorationEvidenceContracts PROPERTIES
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
    if (Python3_Interpreter_FOUND)
        add_test(NAME CyberpunkMoveSequencePackages
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/verify_move_sequences.py"
                "${CMAKE_CURRENT_SOURCE_DIR}/config/scenes/outskirt_willie_battle_rules.json"
                "${PHLOSION_VFX_LIBRARY_SOURCE_DIR}")
        if (WIN32)
            add_test(NAME CyberpunkPublishedEditorBuild
                COMMAND "${Python3_EXECUTABLE}" -m unittest discover
                    -s "${CMAKE_CURRENT_SOURCE_DIR}/tests/tools" -p test_published_editor_build.py -v)
            set_tests_properties(CyberpunkPublishedEditorBuild PROPERTIES
                ENVIRONMENT "CYBERPUNK_POWERSHELL=${CYBERPUNK_POWERSHELL}")
        endif()
        add_test(NAME CyberpunkReviewImports
            COMMAND "${Python3_EXECUTABLE}" -m unittest discover
                -s "${CMAKE_CURRENT_SOURCE_DIR}/tests/tools" -p test_review_imports.py -v)
        add_test(NAME CyberpunkStationDensity
            COMMAND "${Python3_EXECUTABLE}" -m unittest discover
                -s "${CMAKE_CURRENT_SOURCE_DIR}/tests/tools" -p test_station_density.py -v)
        add_test(NAME CyberpunkWesDetail
            COMMAND "${Python3_EXECUTABLE}" -m unittest discover
                -s "${CMAKE_CURRENT_SOURCE_DIR}/tests/tools" -p test_wes_detail.py -v)
        add_test(NAME CyberpunkGameAssets
            COMMAND "${Python3_EXECUTABLE}" -m unittest discover
                -s "${CMAKE_CURRENT_SOURCE_DIR}/tests/tools" -p test_game_assets.py -v)
        add_test(NAME CyberpunkEnvironmentPackages
            COMMAND "${Python3_EXECUTABLE}" -m unittest discover
                -s "${CMAKE_CURRENT_SOURCE_DIR}/tests/tools" -p test_asset_packages.py -v)
    else()
        message(STATUS "Python 3.11+ unavailable; run the documented environment package tests separately")
    endif()
endif()
