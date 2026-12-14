#include "engine/assets/ResourceBank.h"
#include "engine/assets/phlosion/PhlosionBinaryCodec.h"
#include "engine/assets/phlosion/PhlosionResourceContainer.h"
#include "game/settings/GraphicsMenu.h"
#include "game/battle/BattleEncounter.h"
#include "game/battle/presentation/BattlePerformance.h"
#include "editor/BattleAssetPreview.h"
#include "editor/OutskirtOutliner.h"
#include "editor/RainComparisonControls.h"
#include "editor/StationCollisionPreview.h"
#include "editor/StationScenePick.h"
#include "editor/StationPlacement.h"
#include "editor/StationLayoutEditor.h"
#include "editor/WesDetailsReference.h"
#include <tuple>
#include <glm/gtc/color_space.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include "game/field/presentation/ExplorationPresentation.h"
#include "game/field/LandscapeSurfaceLibrary.h"
#include "engine/core/ConditionalFileWrite.h"
#include "engine/core/Environment.h"
#include "game/environment/WorldEnvironmentInput.h"
#include "game/environment/WeatherControls.h"
#include "game/environment/WorldEnvironmentDiagnostics.h"
#include "game/environment/WeatherAudio.h"
#include "engine/editor/EditorGameScenario.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/editor/EditorSceneView.h"
#include "engine/editor/EditorFoliage.h"
#include "engine/vfx/portable/PortableEffect.h"

#include <algorithm>
#include "engine/editor/EditorMeshMaterial.h"
#include "game/field/presentation/StationStaticMeshes.h"
#include <set>
#include "engine/editor/EditorMeshPaint.h"
#include <ranges>
#include <chrono>
#include <cmath>
#include <deque>
#include <filesystem>
#include <fstream>
#include <format>
#include <iostream>
#include <optional>
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace {
using namespace engine;
using cyberpunk::field::stationMarkerAssetId;
using cyberpunk::field::stationFuelPumpAssetId;
using cyberpunk::field::stationEnvironmentAssetId;
using cyberpunk::field::stationFuelCanopyAssetId;
using cyberpunk::field::stationPumpIslandAssetId;
using cyberpunk::field::StationPropKind;
using LoadClock = std::chrono::steady_clock;
constexpr cyberpunk::editor::BattlePreviewAsset stationEnvironment{
    stationEnvironmentAssetId,"Outskirt Stand","Environment/Outskirt Stand",nullptr,
    "Prepared Outskirt Stand environment with its authored materials.",true};
constexpr cyberpunk::editor::BattlePreviewAsset wesCharacterMesh{
    "outskirt/wes-model","Wes Gameplay Mesh","Characters/Wes",nullptr,
    "The skeletal mesh and locomotion clips used by Wes in Outskirt gameplay.",true};
constexpr char fuelStationCategory[]="Environment/Fuel Station";
constexpr char groundCategory[]="Environment/Ground";
constexpr cyberpunk::editor::BattlePreviewAsset stationScrub{
    cyberpunk::field::stationDesertScrubAssetId,"Desert Scrub",groundCategory,nullptr,
    "Atriplex shrub from the prepared forecourt vegetation. Place copies in the station layout.",true};
struct ReferenceAsset {
    std::string id, name, path;
    const char* folder;
    const char* type;
    const char* description;
    int clip = engine::render::gltf::scene::kBindPoseClip;

    cyberpunk::editor::BattlePreviewAsset preview() const {
        return {id.c_str(), name.c_str(), folder, nullptr, description, true};
    }
};

struct SoundAsset {
    std::string id, name, path;
    const char* folder;
    const char* description;
};

std::vector<SoundAsset> projectSounds(const std::filesystem::path& projectRoot) {
    std::vector<SoundAsset> assets;
    const auto add = [&](const std::filesystem::path& path, std::string id, std::string name,
                         const char* folder, const char* description) {
        std::error_code error;
        if (std::filesystem::is_regular_file(path, error) &&
            std::ranges::find(assets, id, &SoundAsset::id) == assets.end()) {
            assets.push_back({std::move(id), std::move(name), path.generic_string(), folder, description});
        }
    };
    const auto cast = env::get("PHLOSION_BATTLE_SCENE_JSON");
    const auto modelRoot = env::get("PHLOSION_BATTLE_POKEMON_ROOT");
    std::ifstream input(cast ? std::filesystem::path(*cast) : projectRoot / "config/scenes/outskirt_battle_preview.json");
    if (input) {
        const auto scene = nlohmann::json::parse(input, nullptr, false);
        if (scene.is_object() && scene.contains("actors") && scene["actors"].is_array()) {
            for (const auto& actor : scene["actors"]) {
                if (!actor.is_object()) continue;
                const auto file = actor.find("cry_file"), name = actor.find("display_name");
                if (file == actor.end() || !file->is_string() || name == actor.end() || !name->is_string()) continue;
                const std::filesystem::path path(file->get<std::string>());
                if (path.empty() || path.has_root_path() ||
                    std::ranges::find(path, std::filesystem::path("..")) != path.end()) continue;
                add((modelRoot ? std::filesystem::path(*modelRoot) : projectRoot) / path,
                    "sound/cry/" + path.stem().string(), name->get<std::string>() + " Cry",
                    "Sound Effects/Pokemon Cries", "Species cry used in the Outskirt battle.");
            }
        }
    }
    constexpr std::array weather{std::pair{"wash", "Rain Wash"}, std::pair{"patter", "Rain Patter"},
                                std::pair{"drip", "Rain Drips"}, std::pair{"roof", "Rain on Roof"}};
    for (const auto& [file, name] : weather) {
        add(projectRoot / "content/audio/weather" / (std::string(file) + ".wav"), "sound/weather/" + std::string(file),
            name, "Sound Effects/Weather", "Recorded rain layer used by the weather mixer.");
    }
    add(projectRoot/"content/audio/actors/hinge.wav","sound/actor/hinge","Door Hinge",
        "Sound Effects/Props","Dry hinge squeak and latch click.");
    if(std::filesystem::is_regular_file(projectRoot/"content/phlosion/Imported/audio/freezer.wav"))
        add(projectRoot/"content/phlosion/Imported/audio/freezer.wav","sound/actor/freezer","Freezer Compressor",
            "Sound Effects/Props","Compressor loop for the display freezers.");
    return assets;
}

std::vector<ReferenceAsset> referenceAssets(const nlohmann::json& location) {
    using namespace cyberpunk::field;
    std::vector<ReferenceAsset> assets;
    const auto add = [&](ReferenceAsset asset) {
        if (std::filesystem::is_regular_file(asset.path)) assets.push_back(std::move(asset));
    };
    add({"outskirt/reference/exterior", "Outskirt Stand (Colosseum Exterior)", location.value("environment", ""),
         "Environment/Outskirt Stand/Colosseum Reference", "Environment", "The recovered Colosseum outdoor location."});
    if (!location.value("interior", "").empty()) {
        try {
            const auto interior = loadOutskirtInterior(location.at("interior").get<std::string>(),
                location.at("interior_root").get<std::string>());
            add({"outskirt/reference/interior", "Outskirt Stand Interior", interior->environment,
                 "Environment/Outskirt Stand/Interior", "Environment", "The recovered playable bar and shop interior."});
            constexpr std::pair<std::string_view, const char*> names[]{
                {"patron", "Counter Patron"}, {"shopkeeper", "Shopkeeper"}, {"visitor", "Male Visitor"},
                {"visitor-woman", "Female Visitor"}, {"rider", "Rider Willie (Seated)"}};
            for (const auto& actor : interior->residents) {
                const auto name = std::ranges::find_if(names, [&](const auto& item) { return item.first == actor.id; });
                add({"outskirt/reference/residents/" + actor.id, name == std::end(names) ? actor.id : name->second,
                     actor.model, "Characters/Outskirt Stand/Residents", "Animated Model",
                     "Interior resident with the animation used in the playable room.", actor.clip});
            }
        } catch (const std::exception& error) {
            // The detailed exterior can still open if optional reference content is unavailable.
            std::clog << "[Cyberpunk Editor] Interior catalog unavailable. " << error.what() << '\n';
        }
    }
    if (!location.value("story", "").empty()) {
        try {
            const auto story = loadOutskirtStory(location.at("story").get<std::string>(),
                location.at("story_root").get<std::string>());
            for (const auto& actor : story->actors) {
                const bool truck = actor.id == "truck";
                const auto* name = truck ? "Outskirt Departure Truck" : actor.id == "folly" ? "Folly" : "Trudly";
                auto clip = engine::render::gltf::scene::kBindPoseClip;
                for (const auto& step : story->steps) {
                    const auto track = std::ranges::find(step.actors, actor.id, &StoryActorTrack::actor);
                    if (track != step.actors.end() && !track->keys.empty()) {
                        clip = track->keys.front().clip;
                        break;
                    }
                }
                add({"outskirt/reference/opening/" + actor.id, name, actor.model,
                     truck ? "Environment/Outskirt Stand/Opening" : "Characters/Outskirt Stand/Opening",
                     "Animated Model", "Recovered asset used in the Outskirt departure sequence.", clip});
            }
        } catch (const std::exception& error) {
            std::clog << "[Cyberpunk Editor] Opening catalog unavailable. " << error.what() << '\n';
        }
    }
    return assets;
}

constexpr cyberpunk::editor::BattlePreviewAsset stationPreviewAssets[]{
    {stationFuelPumpAssetId,"Outskirt Fuel Pump",fuelStationCategory,nullptr,
        "Fuel pump assembly from the prepared station. Place decorative copies in the station layout.",true},
    {stationFuelCanopyAssetId,"Outskirt Fuel Canopy",fuelStationCategory,nullptr,
        "The prepared fuel station canopy, its frame, and trim.",true},
    {stationPumpIslandAssetId,"Outskirt Pump Island",fuelStationCategory,nullptr,
        "The concrete island supporting the station pumps.",true},
    {cyberpunk::field::stationDesertStoneAssetId,"Desert Stone",groundCategory,
        nullptr,"A low rock from the prepared forecourt. Place and move individual copies in the station layout.",true},
};

cyberpunk::editor::BattlePreviewAsset stationPartAsset(const cyberpunk::field::presentation::StationAssemblyPart& part) {
    const auto entry=std::ranges::find_if(stationPreviewAssets,[&part](const auto& item) {
        return std::string_view(item.id)==part.assetId;
    });
    if(entry!=std::end(stationPreviewAssets)) return *entry;
    const std::string_view group=part.folder;
    const std::string_view id=part.assetId;
    const auto* category=stationEnvironment.category;
    if(group.starts_with("Fuel Station")) category=fuelStationCategory;
    if(group==cyberpunk::field::presentation::stationTerrainFolder) {
        category=id.starts_with("station/road")||id=="station/shoulder-drifts"?"Environment/Road":groundCategory;
    }
    return {part.assetId,part.label,category,nullptr,"Exterior geometry from the prepared Outskirt Stand.",true};
}
constexpr float stationPlanHalfHeight=32.f;
constexpr float stationPlanFov=45.f;
constexpr glm::vec3 stationPlanTarget{0,0,-6.5f};
constexpr char walkthroughId[]="station-walkthrough";
constexpr std::string_view rebuildSceneId="outskirt/rebuild";
using cyberpunk::editor::landscapeId;

struct LandscapeColorProperty {
    const char* section;
    const char* id;
    const char* label;
    std::array<int,3> engine::scene::LandscapeSurface::*color;
    std::size_t channel;
};

constexpr std::array landscapeColorProperties{
    LandscapeColorProperty{"Sand albedo (sRGB)","sand-red","Red",&engine::scene::LandscapeSurface::sandRgb,0},
    LandscapeColorProperty{"Sand albedo (sRGB)","sand-green","Green",&engine::scene::LandscapeSurface::sandRgb,1},
    LandscapeColorProperty{"Sand albedo (sRGB)","sand-blue","Blue",&engine::scene::LandscapeSurface::sandRgb,2},
    LandscapeColorProperty{"Gravel albedo (sRGB)","gravel-red","Red",&engine::scene::LandscapeSurface::gravelRgb,0},
    LandscapeColorProperty{"Gravel albedo (sRGB)","gravel-green","Green",&engine::scene::LandscapeSurface::gravelRgb,1},
    LandscapeColorProperty{"Gravel albedo (sRGB)","gravel-blue","Blue",&engine::scene::LandscapeSurface::gravelRgb,2},
};

bool detailedStation(std::string_view scene) {
    return scene=="fixture/scene" || scene==rebuildSceneId;
}

float stationPlanHeightAtDistance(float distance) {
    return distance*std::tan(glm::radians(stationPlanFov*.5f));
}

glm::vec3 stationHomePosition() {
    return stationPlanTarget+glm::vec3(0,.6f,.8f)*(stationPlanHalfHeight/stationPlanHeightAtDistance(1.f));
}

std::array<float,3> coordinates(glm::vec3 v) { return {v.x,v.y,v.z}; }

std::optional<std::pair<glm::vec3,glm::vec3>> localTerrainBounds(const cyberpunk::field::presentation::StationAssemblyPart& part) {
    if(std::string_view(part.folder)!=cyberpunk::field::presentation::stationTerrainFolder) return {};
    auto minimum=part.minimum,maximum=part.maximum;
    minimum.x=std::max(minimum.x,stationPlanTarget.x-20.f);
    maximum.x=std::min(maximum.x,stationPlanTarget.x+20.f);
    minimum.z=std::max(minimum.z,stationPlanTarget.z-19.f);
    maximum.z=std::min(maximum.z,stationPlanTarget.z+19.f);
    if(minimum.x>=maximum.x||minimum.z>=maximum.z) return {};
    return std::pair{minimum,maximum};
}

double loadMilliseconds(LoadClock::time_point first, LoadClock::time_point last) {
    return std::chrono::duration<double, std::milli>(last - first).count();
}

bool battleNavigationEnabled(const engine::editor::EditorSdlGameInputContext& c) {
    return c.windowFocused && c.activeGameViewport && c.viewportFocused &&
           !c.textEditing && c.viewport.width > 0 && c.viewport.height > 0;
}
nlohmann::json editorBattleCast(const std::optional<std::string>& path) {
    if(!path) return nlohmann::json::array();
    std::ifstream file(*path);
    if(!file) return nlohmann::json::array();
    auto document=nlohmann::json::parse(file,nullptr,false);
    if(!document.is_object()||!document.contains("actors")||!document["actors"].is_array()) return nlohmann::json::array();
    return std::move(document["actors"]);
}
std::vector<std::string> battleCastAssetIds(const cyberpunk::battle::presentation::BattleConstructionInputs& inputs,
                                           const nlohmann::json& cast,const std::filesystem::path& projectRoot) {
    std::vector<std::string> ids;
    for(const auto& actor:cast) {
        if(!actor.is_object()) continue;
        if (const auto cry = actor.find("cry_file"); cry != actor.end() && cry->is_string()) {
            ids.push_back("sound/cry/" + std::filesystem::path(cry->get<std::string>()).stem().string());
        }
        if(const auto native=actor.find("native_object");native!=actor.end()&&native->is_string()&&inputs.pokemonRoot) {
            const auto path=(std::filesystem::path(*inputs.pokemonRoot)/native->get<std::string>()).lexically_normal();
            const auto relative=path.lexically_relative(projectRoot);
            if(!relative.empty()&&*relative.begin()!="..") ids.push_back(relative.generic_string());
            continue;
        }
        // The shared station trainer is already listed as Wes Gameplay Mesh.
        if(inputs.usesStationCharacter(actor)) continue;
        const auto model=actor.find("model");
        if(model==actor.end()||!model->is_string()) continue;
        const auto catalog=cyberpunk::editor::battlePreviewAssets();
        const auto match=std::ranges::find_if(catalog,[&](const auto& asset) {
            return asset.model&&*model==asset.relativePath;
        });
        if(match!=catalog.end()) ids.emplace_back(match->id);
    }
    return ids;
}

using CommandField=engine::editor::EditorProjectCommandField;
using FieldKind=engine::editor::EditorProjectCommandFieldKind;
constexpr cyberpunk::editor::ForecourtDressing defaultDressing;
constexpr std::array dressingFields{
    CommandField{"center-x","Center X","East/west center in metres.",FieldKind::Float,false,defaultDressing.center.x,-150,150,.5f},
    CommandField{"center-z","Center Z","North/south center in metres.",FieldKind::Float,false,defaultDressing.center.y,-150,150,.5f},
    CommandField{"width","Width","East/west size in metres.",FieldKind::Float,false,defaultDressing.size.x,1,100,1},
    CommandField{"depth","Depth","North/south size in metres.",FieldKind::Float,false,defaultDressing.size.y,1,100,1},
    CommandField{"count","Target copies","The desired number of rocks and shrubs in this area.",FieldKind::Float,false,12,1,64,1},
    CommandField{"seed","Seed","Reuse a seed to reproduce a preview with the same saved layout.",FieldKind::Float,false,2026,0,1000000,1},
};

class Runtime final : public engine::editor::IEditorProjectRuntime {
    engine::assets::ResourceBank assetBank_;
    std::chrono::steady_clock::time_point lastAssetTrim_{};
public:
    ~Runtime() override {assetBank_.stop();}
    bool open(const engine::editor::EditorProjectOpenContext& context,std::string* outError) override {
        try {
        engine::assets::ResourceBankScope assetPreparation(assetBank_);
        if(context.projectRoot) projectRoot_=std::filesystem::path(context.projectRoot).lexically_normal();
        soundAssets_=projectSounds(projectRoot_);
        loadActorPrefabs();
        try {
            wesReference_=cyberpunk::editor::loadWesDetailsReference(projectRoot_);
        } catch(const nlohmann::json::exception& error) {
            std::cerr<<"Wes Details reference could not be loaded: "<<error.what()<<'\n';
            wesReference_.clear();
        }
        traceEditorLoad_ = env::flagEnabled("PHLOSION_EDITOR_LOAD_TIMINGS");
        assetPreview_.configure(env::get("PHLOSION_VFX_LIBRARY_ROOT").value_or(""),
            env::get("PHLOSION_COLOSSEUM_MODEL_ROOT").value_or(""));
        worldEnvironment_.emplace(cyberpunk::environment::configuredWorldEnvironment());
        automation_=env::get("PHLOSION_EXPLORATION_AUTOMATION").value_or("0")=="1";
        traceBattleClock_=automation_ && env::get("PHLOSION_BATTLE_STARTUP_TRACE").value_or("0")=="1";
        const auto caseName=env::get("PHLOSION_EXPLORATION_CASE").value_or("walk");
        const auto location=env::get("PHLOSION_OUTSKIRT_LOCATION").value_or("");
        locationName_=location=="station" ? "Outskirt Stand" : location=="blockout" ?
            "Outskirt Stand (blockout)" : "Outskirt Stand (Colosseum reference)";
        battleMode_=caseName=="outskirt-battle";
        encounterMode_=caseName=="outskirt-encounter";
        if (encounterMode_) {
            if (const auto catalog=env::get("PHLOSION_EDITOR_LOCATIONS_JSON")) {
                std::ifstream file(*catalog);
                if (!file) throw std::runtime_error("Cannot read editor locations: "+*catalog);
                locations_=nlohmann::json::parse(file);
                if (locations_.at("schema")!="cyberpunk-editor-locations-v1")
                    throw std::runtime_error("Unexpected editor location catalog");
                auto& locations=locations_.at("locations");
                if(const auto rebuild=std::ranges::find(context.descriptor->scenes,rebuildSceneId,
                        &engine::editor::ProjectScene::sceneId);
                   rebuild!=context.descriptor->scenes.end() && locations.contains("fixture/scene")) {
                    auto entry=locations.at("fixture/scene");
                    entry["layout_override"]=(projectRoot_/rebuild->authoredScenePath).lexically_normal().generic_string();
                    entry["display_name"]=rebuild->displayName;
                    locations[rebuildSceneId]=std::move(entry);
                }
                if (const auto reference=locations.find("outskirt/colosseum"); reference!=locations.end()) {
                    referenceAssets_=referenceAssets(*reference);
                }
                for (const auto& scene:context.descriptor->scenes) {
                    if (locations_.at("locations").contains(scene.sceneId))
                        previews_.push_back({scene.sceneId=="fixture/scene"?"exploration":
                            scene.sceneId=="outskirt/colosseum"?"colosseum-exploration":scene.sceneId,
                            scene.sceneId,scene.displayName,scene.category});
                }
                if(std::ranges::any_of(previews_,[](const auto& row){return row.id=="exploration";}))
                    previews_.push_back({walkthroughId,"fixture/scene","Walkthrough (no battles)","Layout"});
                activeScene_=context.descriptor->startupSceneId;
                return loadLocation(activeScene_,outError);
            }
        }
        if(context.descriptor && context.descriptor->startupSceneId==rebuildSceneId)
            throw std::runtime_error("Open Pokémon Cyberpunk with its normal project launcher to load the rebuild's station assets.");
        weatherAudio_=std::make_unique<cyberpunk::environment::WeatherAudio>(env::get("PHLOSION_WEATHER_AUDIO_OUTPUT").value_or(env::get("PHLOSION_BATTLE_AUDIO_OUTPUT").value_or("1"))!="0");
        if(!battleMode_) {
            const auto settings = cyberpunk::field::configuredCameraSettings();
            session_ = encounterMode_ ?
                std::make_unique<cyberpunk::field::ExplorationSession>(cyberpunk::field::loadOutskirtEncounterScene(), automation_) :
                std::make_unique<cyberpunk::field::ExplorationSession>(caseName, automation_, settings);
            session_->setTrace(env::get("PHLOSION_EXPLORATION_TRACE").value_or(""));
            presentation_=std::make_unique<cyberpunk::field::presentation::ExplorationPresentation>(
                session_->caseName()=="outskirt" || encounterMode_, session_->encounterScene(),
                cyberpunk::environment::configuredRainStyle(), nullptr, projectRoot_);
        }
        loadLandscapeRecipes();
        if(battleMode_ || encounterMode_) {
            auto inputs=cyberpunk::battle::presentation::BattleConstructionInputs::fromEnvironment();
            if(presentation_) inputs.rainCover=presentation_->rainCover();
            if(const auto* scene=session_?session_->encounterScene():nullptr)
                outlinerRows_=cyberpunk::editor::outskirtOutlinerRows(*scene,editorBattleCast(inputs.castScene),true);
            encounter_=std::make_unique<cyberpunk::battle::BattleEncounter>(session_.get(),
                env::get("PHLOSION_BATTLE_AUDIO_OUTPUT").value_or("1")=="1",inputs);
        }
        if(outError)outError->clear();
        return true;
        } catch(const std::exception& exception) {
            if(outError)*outError=exception.what();
            encounter_.reset();
            session_.reset();
            presentation_.reset();
            return false;
        }
    }
    bool openScene(const engine::editor::EditorProjectSceneContext& context,std::string* error) override {
        if (!locations_.is_object()) {
            if (error) *error="Use Launch-Editor.ps1 to configure both Outskirt locations.";
            return false;
        }
        return loadLocation(context.sceneId ? context.sceneId : "",error);
    }
    void prewarm(IRenderBackend& renderer,const engine::editor::EditorProjectCameraContext&) override {
        const auto started = loadTimestamp();
        auto profile=renderer.worldMaterialProfile();
        cyberpunk::settings::configureGraphicsMaterialProfile(profile);
        renderer.setWorldMaterialProfile(profile);
        renderer.prewarmWorldRenderAssets();
        const auto worldReady = loadTimestamp();
        if(presentation_)presentation_->prewarmAtmosphere(renderer);
        const auto atmosphereReady = loadTimestamp();
        if(encounter_)encounter_->prewarm(renderer);
        if (traceEditorLoad_) {
            const auto ready = LoadClock::now();
            const nlohmann::json report{
                {"scene", activeScene_}, {"world_render_assets_ms", loadMilliseconds(started, worldReady)},
                {"atmosphere_ms", loadMilliseconds(worldReady, atmosphereReady)},
                {"encounter_ms", loadMilliseconds(atmosphereReady, ready)},
                {"total_ms", loadMilliseconds(started, ready)}
            };
            std::cout << "[Cyberpunk Editor] Scene prewarm timing " << report.dump() << '\n' << std::flush;
        }
    }
    void prepareFrame(IRenderBackend& renderer) override {
        dynamic_cast<IWorldDirectionalShadow&>(renderer).prewarmWorldSunShadows(cyberpunk::settings::graphicsSettings().sunShadows);
    }
    void update(float) override {
        const auto loadingNow=std::chrono::steady_clock::now();
        if(loadingNow-lastAssetTrim_>std::chrono::seconds(1)){assetBank_.trim();lastAssetTrim_=loadingNow;}
        if (!battle()||graphicsMenu_.isOpen()) {cameraUpdateTime_={};return;}
        const auto now = std::chrono::steady_clock::now();
        const float delta = cameraUpdateTime_ == std::chrono::steady_clock::time_point{}
            ? 0.0f : std::chrono::duration<float>(now - cameraUpdateTime_).count();
        cameraUpdateTime_ = now;
        battle()->navigationFrame(delta);
    }
    void render(const engine::editor::EditorProjectRenderContext& c) override {
        engine::assets::ResourceBankScope assetContext(assetBank_);
        if(!c.renderer)return;
        if(const auto* scene=session_?session_->encounterScene():nullptr;
           scene&&(layoutEditor_.available()||!battle())) {
            auto pose=session_->cameraPose();
            glm::mat4 vp(1);
            const bool planView=layoutEditor_.available()&&layoutEditor_.planView&&!viewingActorCamera_;
            if(planView) {
                auto position=c.cameraWorldPosition3?glm::make_vec3(c.cameraWorldPosition3):stationHomePosition();
                auto target=c.cameraTarget3?glm::make_vec3(c.cameraTarget3):stationPlanTarget;
                // Older Qt workspaces saved the generic camera while the station used a fixed overview.
                if(position==glm::vec3(0,2,6)&&target==glm::vec3(0)) {
                    position=stationHomePosition();
                    target=stationPlanTarget;
                }
                const float distance=glm::distance(position,target);
                const float halfHeight=std::clamp(stationPlanHeightAtDistance(distance),.25f,160.f);
                // Tilt close views below the canopy so a framed pump is visible in the plan.
                const float overhead=glm::smoothstep(4.f,16.f,distance);
                const glm::vec3 offset=position-target;
                const float horizontal=glm::length(glm::vec2(offset.x,offset.z));
                const auto radial=horizontal>1e-4f?glm::vec3(offset.x,0,offset.z)/horizontal:glm::vec3(0,0,1);
                const float homeElevation=std::atan2(.6f,.8f);
                const float closePitch=std::clamp(glm::radians(20.f)+std::atan2(offset.y,horizontal)-homeElevation,
                    glm::radians(5.f),glm::radians(85.f));
                const float pitch=glm::mix(closePitch,glm::half_pi<float>(),overhead);
                const auto back=radial*std::cos(pitch)+glm::vec3(0,std::sin(pitch),0);
                pose.lookTarget={target.x,glm::mix(target.y,0.f,overhead),target.z};
                pose.position=pose.lookTarget+back*glm::mix(distance,75.f,overhead);
                pose.forward=-back;
                pose.up=-radial*std::sin(pitch)+glm::vec3(0,std::cos(pitch),0);
                const float halfX=halfHeight*c.surfaceWidth/std::max(1,c.surfaceHeight);
                vp=glm::ortho(-halfX,halfX,-halfHeight,halfHeight,.1f,200.f)*glm::lookAt(pose.position,pose.lookTarget,pose.up);
            } else {
                if(c.cameraWorldPosition3) pose.position=glm::make_vec3(c.cameraWorldPosition3);
                if(c.cameraTarget3) pose.lookTarget=glm::make_vec3(c.cameraTarget3);
                pose.forward=glm::normalize(pose.lookTarget-pose.position);pose.up={0,1,0};
                vp=c.viewProjectionMatrix4x4?glm::make_mat4(c.viewProjectionMatrix4x4):cyberpunk::field::presentation::viewProjection(pose,c.surfaceWidth,c.surfaceHeight);
            }
            layoutEditor_.project(vp,c.surfaceWidth,c.surfaceHeight);
            auto environment=worldEnvironment_->snapshot();
            // The overhead authoring view is orthographic; source rain requires
            // perspective depth. Keep the layout readable without changing weather.
            if(planView) environment.rainIntensity=0;
            std::optional<std::span<const cyberpunk::field::StationActor>> actorDraft;
            if(layoutEditor_.available()) actorDraft=std::span(layoutEditor_.draft().actors);
            presentation_->draw(*c.renderer,*session_,c.surfaceWidth,c.surfaceHeight,environment,worldEnvironment_->rainSnapshot(),
                &pose,glm::value_ptr(vp),true,1,layoutEditor_.propsDraft(),actorDraft,
                layoutEditor_.available()?&layoutEditor_.draft().landscape:nullptr,
                layoutEditor_.available()?&layoutEditor_.draft().meshPaint:nullptr,meshPaintDragging_);
            if(!viewingActorCamera_) {
                layoutEditor_.drawGuides(*c.renderer,vp,c.surfaceWidth,c.surfaceHeight,*scene);
                layoutEditor_.drawModelingGuide(*c.renderer,vp,c.surfaceWidth,c.surfaceHeight);
                drawMeshPaintCursor(*c.renderer,vp,c.surfaceWidth,c.surfaceHeight);
            }
            traceLocation(*c.renderer);
            return;
        }
        if(battle())battle()->draw(*c.renderer,encounter_->ticks(),c.surfaceWidth,c.surfaceHeight,false,
            c.fixedUpdateRemainderSeconds,worldEnvironment_->snapshot(),worldEnvironment_->rainSnapshot(),1);
        else presentation_->draw(*c.renderer,*session_,c.surfaceWidth,c.surfaceHeight,worldEnvironment_->snapshot(),worldEnvironment_->rainSnapshot(),nullptr,nullptr,true,1);
        traceLocation(*c.renderer);
    }
    engine::editor::EditorProjectStats stats() const override {
        if(battle() || (session_ && (session_->caseName()=="outskirt" || encounterMode_))) {
            engine::editor::EditorProjectStats result{.sceneCount=1};
            std::size_t assetIndex=0;
            for(const auto& item : battle() ? battle()->imports() : presentation_->imports()) {
                result.materialCount += item.at("materials").get<std::uint32_t>();
                const std::uint32_t instances =
                    battle() && !battle()->usesAuthoredCast() && assetIndex == 1 ? 4u : 1u;
                result.drawClassCount += item.at("primitives").get<std::uint32_t>()*instances;
                result.visibleTriangleCount += item.at("indices").get<std::uint64_t>()/3*instances;
                ++assetIndex;
            }
            return result;
        }
        return {.sceneCount=1,.materialCount=10,.drawClassCount=14,.visibleTriangleCount=168};
    }
    const char* status() const noexcept override {
        if (comparison_) return "Rain comparison: drag the rain slider from dry to heavy; Auto sweep runs a three-minute cycle. "
            "All comparison scenes share the station and 22:00 lighting. Select Game and Play after changing scenes.";
        if (session_ && session_->indoors())
            return "Outskirt interior: WASD / left stick move; face a resident and press E / A to talk. "
                "Enter / E / A advances; arrows / D-pad choose; Escape / B cancels. Walk through the doorway to leave.";
        if (walkthrough_)
            return "Walkthrough. Use WASD or the left stick to move. Walk through the door to check the room. "
                   "Stop and choose Outskirt Stand to test battles.";
        if (session_ && session_->story())
            return "Outskirt opening: walk toward the stand to trigger it. Enter / E / A advances dialogue; "
                "F6 resets the approach; F7 skips. Enter the stand to talk to its residents; E / A talks to Willie outside.";
        if (encounterMode_) return "Outskirt: WASD / left stick move; Shift / L3 run; E / A talk to Willie nearby; Escape / Start opens the field menu. "
            "Battle: arrows / D-pad / left stick choose, Enter / A confirm, Escape / B back; WASD / RMB camera; R reset.";
        if (battleMode_ && battle() && battle()->usesAuthoredCast())
            return "Battle camera: WASD move, Q/E down/up, RMB look, Shift fast, "
                   "wheel dolly, R reset.";
        if (battleMode_)
            return "Provisional Outskirt battle camera and four Wes actor stand-ins.";
        return "WASD / left stick move; Shift / L3 run; RMB / right stick orbit; "
               "wheel / bumpers zoom; R / Back reset; Tab / Start select pad.";
    }
    std::size_t gamePreviewCount() const noexcept override {return locations_.is_object() ? previews_.size() : 1;}
    engine::editor::EditorProjectGamePreview gamePreview(std::size_t index) const noexcept override {
        if (locations_.is_object()) {
            if (index>=previews_.size()) return {};
            const auto& preview=previews_[index];
            return {preview.id.c_str(),preview.name.c_str(),preview.category.c_str(),
                preview.id==walkthroughId?"Test the layout, collision and lighting without preparing encounters.":
                    "Explore the selected environment and rain setup.",preview.scene.c_str()};
        }
        if (encounterMode_) return {"exploration",locationName_.c_str(),
            "Prototypes",status(),"fixture/scene"};
        if (battleMode_) {
            const bool cast = battle() && battle()->usesAuthoredCast();
            return {"battle", cast ? "Wes vs Rider Willie (temporary)" :
                    "Outskirt battle (provisional)",
                    cast ? "Prototypes" : "Samples", status(), "fixture/scene"};
        }
        if(session_ && session_->caseName()=="outskirt")return {"exploration","Outskirt Stand (provisional)","Samples",status(),"fixture/scene"};
        return {"exploration","Public exploration course","Samples",status(),"fixture/scene"};
    }
    bool prepareScenario(const char* id,const engine::editor::EditorProjectGamePreviewContext& context,std::string* error) {
        if(id&&std::string_view(id)==walkthroughId&&activeScene_=="fixture/scene") {
            if(error) error->clear();
            ready_=true;
            return true;
        }
        return initializeGamePreview(context,error);
    }
    bool initializeGamePreview(const engine::editor::EditorProjectGamePreviewContext& context,std::string* error) override {
        try {
            if (pendingEncounter_) {
                if (!context.renderer) throw std::runtime_error("Battle preparation needs the Game renderer.");
                engine::assets::ResourceBankScope resources(assetBank_);
                const auto started=loadTimestamp();
                auto encounter=createEncounter(*session_,*pendingEncounter_);
                const auto constructed=loadTimestamp();
                encounter->prewarm(*context.renderer);
                encounter->resetPreview();
                encounter_=std::move(encounter);
                pendingEncounter_.reset();
                if (traceEditorLoad_) {
                    const auto finished=loadTimestamp();
                    const nlohmann::json report{
                        {"scene",activeScene_}, {"construction_ms",loadMilliseconds(started,constructed)},
                        {"prewarm_ms",loadMilliseconds(constructed,finished)}, {"total_ms",loadMilliseconds(started,finished)}};
                    std::cout<<"[Cyberpunk Editor] Game preparation timing "<<report.dump()<<'\n'<<std::flush;
                }
            }
            if (error) error->clear();
            ready_=true;
            return true;
        } catch (const std::exception& exception) {
            if (error) *error=std::string("Could not prepare the battle. ")+exception.what();
            return false;
        }
    }
    bool selectGamePreview(const char* id,std::string* error) override {
        const std::string requested=id ? id : "";
        if (locations_.is_object()) {
            const auto found=std::find_if(previews_.begin(),previews_.end(),[&](const auto& p){return p.id==requested;});
            if (found==previews_.end() || found->scene!=activeScene_) {
                if (error) *error="Choose the preview's Scene / location first.";
                return false;
            }
        } else if(requested!=(battleMode_?"battle":"exploration"))return false;
        const auto* scene=session_?session_->encounterScene():nullptr;
        if(scene&&scene->authoredOnly()) {
            if(scene->placedPlayerPawn.empty()) {
                if(error) *error="Place a Wes Pawn and enable Use as player on Play in the Inspector.";
                return false;
            }
            if(!session_->playerSpawnHasGround()) {
                if(error) *error="Place the player spawn above an authored walkable surface.";
                return false;
            }
        }
        if(selected_)resetGamePreview();
        walkthrough_=requested==walkthroughId;
        selected_=true;return true;
    }
    bool gamePreviewReady() const noexcept override {return ready_;}
    const char* sceneParent(std::string_view id) const noexcept {
        if(id.starts_with("actor/")) {
            const auto* actor=layoutEditor_.actor(id);
            return actor&&!actor->attachedTo.empty()?actor->attachedTo.c_str():nullptr;
        }
        const auto parts=editorStationAssembly();
        const auto child=std::ranges::find(parts,id,[](const auto& part){return std::string_view(part.id);});
        return child==parts.end()?nullptr:child->parentId;
    }
    bool beginEditorSceneView(engine::editor::EditorSceneCameraPose& pose) {
        if(!session_||!session_->encounterScene()) return false;
        layoutEditor_.planView=false;
        if(session_->encounterScene()->authoredOnly()) {
            pose.position={0,9,16};
            pose.target={0,0,0};
            pose.verticalFovDegrees=stationPlanFov;
        } else if(detailedStation(activeScene_)&&layoutEditor_.available()) {
            pose.position=coordinates(stationPlanTarget+glm::vec3(-18,23,30));
            pose.target=coordinates(stationPlanTarget+glm::vec3(1,1,0));
            pose.verticalFovDegrees=stationPlanFov;
        } else {
            const auto& home=session_->cameraPose();
            pose.position=coordinates(home.position);
            pose.target=coordinates(home.actualDistance>1e-3f?home.pivot:home.lookTarget);
            pose.verticalFovDegrees=home.verticalFovDegrees;
            pose.nearPlane=home.nearPlane;
            pose.farPlane=home.farPlane;
        }
        return true;
    }
    engine::editor::EditorSceneProjection sceneProjection() const {
        using Projection=engine::editor::EditorSceneProjection;
        if(!layoutEditor_.available()) return Projection::Unsupported;
        return layoutEditor_.planView ? Projection::Plan : Projection::Perspective;
    }
    bool setSceneProjection(engine::editor::EditorSceneProjection projection) {
        using Projection=engine::editor::EditorSceneProjection;
        if(!layoutEditor_.available() || projection==Projection::Unsupported) return false;
        layoutEditor_.planView=projection==Projection::Plan;
        return true;
    }
    bool editorBounds(std::string_view id,engine::editor::EditorSceneWorldBounds& bounds) const {
        for(std::size_t i=0;i<layoutObjectCount();++i) {
            const auto object=layoutObject(i);
            if(object.stableId&&id==object.stableId) {
                if(object.boundsMinimum==object.boundsMaximum&&object.viewportMask==engine::editor::EditorProjectLayoutViewportNone)
                    return false;
                bounds.minimum=object.boundsMinimum;
                bounds.maximum=object.boundsMaximum;
                return true;
            }
        }
        return false;
    }
    std::size_t layoutObjectCount() const noexcept override {
        const auto* scene=session_?session_->encounterScene():nullptr;
        const bool hasStarts=scene&&!scene->authoredOnly();
        const bool authoredLandscape=layoutEditor_.available()&&layoutEditor_.draft().landscape.has_value();
        return layoutEditor_.count()+(hasStarts?editorStationAssembly().size()+2+outlinerRows_.size():0)+authoredLandscape;
    }
    engine::editor::EditorProjectLayoutObject layoutObject(std::size_t i) const noexcept override {
        const auto editableCount=layoutEditor_.count();
        if(i<editableCount) {
            auto object=layoutEditor_.object(i);
            const auto kind=object.prefabAssetId?cyberpunk::field::stationMeshPropKind(object.prefabAssetId):std::nullopt;
            if(presentation_&&kind) {
                if(const auto* part=presentation_->stationAssetPart(object.prefabAssetId)) {
                    const auto offset=glm::vec3(object.translation[0],cyberpunk::field::stationMeshPropHeight(*kind),object.translation[2])-part->origin;
                    object.boundsMinimum=coordinates(part->minimum+offset);
                    object.boundsMaximum=coordinates(part->maximum+offset);
                }
            }
            return object;
        }
        if(layoutEditor_.available()&&layoutEditor_.draft().landscape) {
            if(i==editableCount) {
                const auto info=landscapeInfo();
                engine::editor::EditorProjectLayoutObject landscape{.stableId=info.objectId,
                    .displayName="Landscape",.typeName="Landscape",.coordinateSystem="World metres",
                    .targetKind="terrain",.categoryPath=layoutEditor_.draft().landscapeFolder.c_str(),
                    .inspectorSummary="Edit the surface here. Use Landscape mode to sculpt and paint.",
                    .capabilities=engine::editor::EditorProjectLayoutDelete|engine::editor::EditorProjectLayoutBatchDelete|
                        engine::editor::EditorProjectLayoutReparent,
                    .translation={info.origin[0],info.origin[1],info.origin[2]},
                    .boundsMinimum={info.minimum[0],info.minimum[1],info.minimum[2]},
                    .boundsMaximum={info.maximum[0],info.maximum[1],info.maximum[2]}};
                layoutEditor_.projectHandle(landscape);
                return landscape;
            }
            --i;
        }
        if(!session_||!session_->encounterScene()||session_->encounterScene()->authoredOnly()) return {};
        const auto parts=editorStationAssembly();
        const auto index=i-editableCount;
        if(index>=parts.size()) {
            const auto* scene=session_?session_->encounterScene():nullptr;
            const auto startIndex=index-parts.size();
            if(!scene) return {};
            if(startIndex>=2) {
                const auto rowIndex=startIndex-2;
                if(rowIndex>=outlinerRows_.size()) return {};
                auto row=outlinerRows_[rowIndex].object(*session_);
                const std::string_view actor(row.stableId);
                if(actor=="outskirt/wes") {
                    row.inspectorSummary="Playable trainer with a skeletal mesh, grounded controller and third-person camera.";
                    row.prefabAssetId=hasWesMesh()?wesCharacterMesh.id:nullptr;
                    const std::array half{scene->player.controller.radius,scene->player.capsuleHalfHeight,scene->player.controller.radius};
                    for(std::size_t axis=0;axis<half.size();++axis) {
                        row.boundsMinimum[axis]=row.translation[axis]-half[axis];
                        row.boundsMaximum[axis]=row.translation[axis]+half[axis];
                    }
                }
                if(actor=="outskirt/wes"||actor=="outskirt/willie") {
                    const bool player=actor=="outskirt/wes";
                    if(canPlaceStationProp()&&!comparison_&&(player||!scene->williePrefab.path.empty()))
                        row.capabilities &= ~engine::editor::EditorProjectLayoutReadOnlyDetails;
                    if(!player) {
                        const auto radius=scene->willie.controller.radius;
                        const std::array half{radius,scene->willie.capsuleHalfHeight,radius};
                        for(std::size_t axis=0;axis<half.size();++axis) {
                            row.boundsMinimum[axis]=row.translation[axis]-half[axis];
                            row.boundsMaximum[axis]=row.translation[axis]+half[axis];
                        }
                    }
                }
                if(actor=="outskirt/day-night"||actor=="outskirt/rain") {
                    if(stationWeatherEditorActor()) {
                        row.capabilities &= ~engine::editor::EditorProjectLayoutReadOnlyDetails;
                        row.reason="Changes save to the scene's active World Environment.";
                    }
                }
                if(row.viewportMask&engine::editor::EditorProjectLayoutViewportScene) layoutEditor_.projectHandle(row);
                return row;
            }
            const bool player=startIndex==0;
            if(player&&canEditPlayerStart()) return layoutEditor_.playerStartObject();
            const auto center=player?scene->playerSpawn:scene->willieSpawn;
            const auto yaw=player?scene->playerYawRadians:scene->willieYawRadians;
            engine::editor::EditorProjectLayoutObject start{
                .stableId=player?cyberpunk::editor::playerStartId:"outskirt/willie-start",
                .displayName=player?"Player Start":"Willie Start",
                .typeName=player?"Player Start":"Character Start",
                .coordinateSystem="World metres (X / height / Z)",
                .reason=scene->story?"Set by the Outskirt opening story.":scene->layout?
                    "Follows Field approach under Characters.":"Set by the encounter scene.",
                .categoryPath=player?"":"Characters",
                .inspectorSummary=player?"Wes spawns here when the Outskirt opening loads.":"Willie starts here when the Outskirt opening loads.",
                .viewportHint="Frame this start to see its position and facing.",
                .capabilities=engine::editor::EditorProjectLayoutReadOnlyDetails,.sourceTranslation=coordinates(center),
                .sourceRotationDegrees={0,glm::degrees(yaw),0},.translation=coordinates(center),
                .rotationDegrees={0,glm::degrees(yaw),0},
                .boundsMinimum=coordinates(center-glm::vec3(.45f,.9f,.45f)),
                .boundsMaximum=coordinates(center+glm::vec3(.45f,.9f,.45f))};
            layoutEditor_.projectHandle(start);
            return start;
        }
        const auto& part=parts[index];
        const auto bounds=localTerrainBounds(part).value_or(std::pair{part.minimum,part.maximum});
        const std::string_view partId(part.id),group(part.folder);
        const bool door=partId=="outskirt/front-door"||partId=="outskirt/rear-door";
        const char* label=partId=="outskirt/front-door"?"Front Door Assembly":
            partId=="outskirt/rear-door"?"Rear Door Assembly":part.label;
        const bool forecourt=partId=="outskirt/forecourt-ground";
        const char* role=nullptr;
        if(partId.starts_with("outskirt/road")) role="road";
        else if(group==cyberpunk::field::presentation::stationTerrainFolder) role="terrain";
        else if(partId=="outskirt/stand-shell"||partId=="outskirt/fuel-canopy") role="building";
        else if(partId.starts_with("outskirt/fuel-pump-")) role="fuel-pump";
        else if(partId.starts_with("outskirt/window-")) role="window";
        else if(partId.ends_with("-sign")) role="sign";
        else if(partId.starts_with("outskirt/porch-light-")||group=="Fuel Station/Canopy Fixtures") role="light-fixture";
        else if(partId=="outskirt/desert-stone") role="rock";
        const char* folder=part.folder;
        if(forecourt) folder="";
        else if(group==cyberpunk::field::presentation::stationTerrainFolder) folder="Road";
        else if(group=="Exterior/Outskirt Stand") folder="Outskirt Stand";
        else if(partId=="outskirt/desert-stone") folder="Environment/Forecourt Detail";
        engine::editor::EditorProjectLayoutObject object{
            .stableId=part.id,.displayName=forecourt?"Forecourt Ground":label,.typeName=door?"Door Mesh":"Static Mesh",
            .coordinateSystem="World metres (X / height / Z)",
            .reason="Part of the prepared station assembly.",.targetKind=role,
            .categoryPath=folder,.prefabAssetId=part.assetId,
            .inspectorTitle=label,.inspectorSummary=door?
                "Prepared frame and closed door source. Select Stand Front Door or Stand Rear Door to edit the moving leaf.":
                "Original station part from the prepared environment.",
            .viewportHint="Frame this part or browse its reusable source asset.",
            .capabilities=engine::editor::EditorProjectLayoutReadOnlyDetails,
            .sourceTranslation=coordinates(part.origin),.translation=coordinates(part.origin),
            .boundsMinimum=coordinates(bounds.first),.boundsMaximum=coordinates(bounds.second)};
        layoutEditor_.projectHandle(object);
        return object;
    }
    bool previewLayoutObjectOverride(const engine::editor::EditorProjectLayoutEdit& e,std::string* error) override { return layoutEditor_.preview(e,error); }
    bool commitLayoutObjectOverride(const char*,std::string* error) override {
        return !layoutEditor_.dressingPreviewCount()&&saveLayoutDraft(error);
    }
    bool setLayoutObjectOverride(const engine::editor::EditorProjectLayoutEdit& e,std::string* error) override {
        return layoutEditor_.preview(e,error)&&commitLayoutObjectOverride(e.stableId,error);
    }
    bool measureSceneMesh(const char* id,engine::editor::SceneMeshBounds* out) const {
        if(!id||!out||!presentation_||!canPlaceStationProp()||comparison_) return false;
        const auto* actor=layoutEditor_.actor(id);
        if(!actor||!cyberpunk::field::isStationStaticGeometry(*actor)) return false;
        const auto& mesh=*std::get<engine::scene::ActorComponents>(actor->settings).mesh;
        const auto* source=presentation_->stationImport(mesh.asset);
        if(!source) return false;
        const auto bounds=cyberpunk::field::presentation::stationMeshExtents(*source,mesh,actor->position);
        if(!bounds) return false;
        *out={coordinates(bounds->first),coordinates(bounds->second)};
        return true;
    }
    bool inspectCollision(const char* id,engine::editor::CollisionPreview& out) const {
        if(!id||!presentation_||!canPlaceStationProp()||comparison_||!session_||viewingActorCamera_) return false;
        const auto* item=layoutEditor_.actor(id);
        if(!item) return false;
        const auto* c=std::get_if<engine::scene::ActorComponents>(&item->settings);
        if(!c) return false;
        const auto* source=item->meshCollision&&c->mesh?presentation_->stationImport(c->mesh->asset):nullptr;
        const auto yaw=c->hinge?session_->placedActors().hingeAngle(id):0.f;
        out.clipFromWorld=layoutEditor_.sceneProjection();
        out.edges=collisionPreview_.inspect(*item,yaw,source);
        return !out.edges.empty();
    }
    bool queryStart(const engine::editor::EditorSceneAssetDrop& pixel,engine::editor::SceneGameStart& request) const {
        if(activeScene_!="fixture/scene"||!session_||!canPlaceStationProp()||comparison_) return false;
        const auto ray=layoutEditor_.viewportSegment(pixel);
        if(!ray) return false;
        request.label="Walk From Here";
        request.scenario=walkthroughId;
        const auto start=session_->walkthroughStart(ray->first,ray->second,&request.blockedReason);
        if(start) {
            request.position={start->center.x,start->center.y,start->center.z};
            request.yawRadians=start->yaw;
        }
        return true;
    }
    bool placeStart(const engine::editor::SceneGameStart& request,std::string* error) {
        if(!walkthrough_||request.scenario!=walkthroughId||activeScene_!="fixture/scene"||
           !request.blockedReason.empty()||!session_||!presentation_) {
            if(error) *error="Choose a clear starting point in the main station.";
            return false;
        }
        if(!session_->startWalkthroughAt({glm::make_vec3(request.position.data()),request.yawRadians},error)) return false;
        presentation_->invalidateMotionHistory();
        return true;
    }
    bool pickScene(const engine::editor::EditorSceneAssetDrop& pixel,const char* marker,
                   std::vector<engine::editor::ScenePick>& choices) const {
        if(!presentation_||!canPlaceStationProp()||comparison_||!session_) return false;
        const auto ray=layoutEditor_.viewportSegment(pixel);
        if(!ray) return false;
        const auto* handle=marker?layoutEditor_.actor(marker):nullptr;
        const auto view=[&](const auto& actor,const auto& c) {
            if(c.hinge) {
                if(const auto* imported=presentation_->stationImport(c.mesh->asset))
                    return cyberpunk::field::presentation::stationImportSurface(*imported,*c.mesh,actor.position,
                        session_->placedActors().hingeAngle(actor.id));
            }
            return presentation_->paintTarget(actor.id,c.mesh->asset,{&actor,1});
        };
        choices=cyberpunk::editor::stationScenePicks(layoutEditor_.draft().actors,ray->first,ray->second,
            presentation_->roomVisible(),layoutEditor_.overlay&&handle?handle->id:std::string_view{},view);
        if(marker&&!handle&&layoutEditor_.overlay) {
            for(std::size_t i=layoutEditor_.count();i<layoutObjectCount();++i) {
                const auto object=layoutObject(i);
                if(object.stableId&&std::string_view(marker)==object.stableId) {
                    choices.insert(choices.begin(),{marker,object.displayName?object.displayName:marker,
                        engine::editor::ScenePickKind::Marker});
                    break;
                }
            }
            if(choices.empty()) return false;
        }
        return true;
    }
    bool inspectPlacement(std::span<const char* const> ids,std::array<float,3>* positions,
                          engine::editor::ScenePlacementCheck* results,std::string* error) const {
        using namespace cyberpunk::field;
        using namespace cyberpunk::editor;
        using namespace cyberpunk::field::presentation;
        using namespace engine::render::gltf::scene;
        const auto reject=[&](std::string why) {
            if(error) *error=std::move(why);
            return false;
        };
        if(!presentation_||!canPlaceStationProp()||comparison_||ids.empty()) return false;
        const auto& layout=layoutEditor_.draft();
        struct Item {
            const StationActor* actor;
            const StationImport* source;
            glm::vec3 low,high;
            std::array<glm::vec3,8> rim{};
        };
        std::vector<Item> items;
        std::vector<ExplorationPresentation::SurfaceRay> rays;
        if(positions||results) {
            items.reserve(ids.size());
            rays.reserve(ids.size());
        }
        for(const char* id:ids) {
            const auto* actor=id?layoutEditor_.actor(id):nullptr;
            if(!actor||!actor->enabled||!isStationStaticGeometry(*actor)||isStationBlockoutActor(*actor))
                return reject("Select enabled static imports to snap to a surface.");
            if(!positions&&!results) continue;
            const auto& mesh=*std::get<engine::scene::ActorComponents>(actor->settings).mesh;
            const auto* source=presentation_->stationImport(mesh.asset);
            auto& item=items.emplace_back();
            item.actor=actor;
            item.source=source;
            const auto bounds=source?stationMeshExtents(*source,mesh,actor->position,results?&item.rim:nullptr):std::nullopt;
            if(!bounds) return reject("Cannot measure "+actor->name+".");
            std::tie(item.low,item.high)=*bounds;
            const auto from=stationCastStart(mesh,actor->position,item.low,item.high);
            if(-151.f>=from.y) return reject(actor->name+" is below the station bounds.");
            rays.push_back({from,{from.x,-151.f,from.z},actor->id});
        }
        if(items.empty()) return true;
        const std::set<std::string_view> moving(ids.begin(),ids.end());
        struct Obstacle { const StationActor* actor; PaintMeshView view; };
        std::vector<Obstacle> nearby;
        for(const auto& other:layout.actors) {
            if(positions&&!other.attachedTo.empty()&&moving.contains(other.attachedTo))
                return reject("Select individual props. "+other.name+" follows one of the selected objects.");
            if(!results) continue;
            const auto* parts=std::get_if<engine::scene::ActorComponents>(&other.settings);
            if(!other.enabled||!parts||!parts->mesh) continue;
            if(parts->hinge) nearby.push_back({&other,{}});
            else if(auto view=presentation_->paintTarget(other.id,parts->mesh->asset,{&other,1});view.asset)
                nearby.push_back({&other,view});
        }
        presentation_->pickMeshSurfaces(layout.actors,rays);
        for(std::size_t i=0;i<items.size();++i) {
            const auto& actor=*items[i].actor;
            const auto& mesh=*std::get<engine::scene::ActorComponents>(actor.settings).mesh;
            const auto& source=*items[i].source;
            const auto& low=items[i].low;
            const auto& high=items[i].high;
            const auto& rim=items[i].rim;
            const auto& from=rays[i].from;
            const auto& picked=rays[i].picked;
            const auto* hit=picked?&picked->hit:nullptr;
            const auto terrain=layout.landscape?layout.landscape->hit(from,rays[i].to):std::nullopt;
            const auto normal=stationSupportNormal(hit,terrain);
            const auto bottom=stationContactHeight(source,mesh,actor.position,low.y,from,normal);
            if(positions) {
                const auto at=stationSnapPosition(actor.position,bottom,from,hit,picked&&moving.contains(picked->target),terrain);
                if(!at) return reject("No stable surface below "+actor.name+". Keep its support out of the selection.");
                positions[i]=coordinates(*at);
            }
            if(!results) continue;
            auto& result=results[i];
            result={};
            result.name=actor.name;
            if(const auto at=stationMeshLanding(from,hit,terrain)) {
                const bool ground=terrain&&(!picked||terrain->y>picked->hit.position.y);
                PaintMeshView support;
                if(ground) {
                    result.supportId=cyberpunk::editor::landscapeId;
                    result.supportName="Landscape";
                } else {
                    result.supportId=picked->target;
                    const auto* parent=layoutEditor_.actor(picked->target);
                    result.supportName=parent?parent->name:picked->target;
                    support=presentation_->paintTarget(picked->target,picked->source,layout.actors);
                }
                checkStationRim(rim,*at,bottom,support,result,normal,ground?&*layout.landscape:nullptr);
            }
            auto box=stationClearanceBox(source,mesh,actor.position);
            for(const auto& [other,view]:nearby) {
                if(other->id==actor.id) continue;
                if(!view.asset) {
                    if(cyberpunk::editor::stationDoorCrosses(*other,low,high))
                        result.conflicts.push_back({other->id,other->name,"Door swing"});
                } else if(box.crosses(view)) {
                    result.conflicts.push_back({other->id,other->name,"Surface"});
                }
            }
        }
        return true;
    }
    bool applyLayoutTransforms(std::span<const engine::editor::EditorProjectLayoutEdit> edits,std::string* error) {
        return layoutEditor_.stageBatch(edits,error)&&saveLayoutDraft(error);
    }
    bool previewLayoutTransforms(std::span<const engine::editor::EditorProjectLayoutEdit> edits,std::string* error) {
        if(!edits.empty()) return layoutEditor_.stageBatch(edits,error);
        if(!layoutEditor_.dressingPreviewCount()) layoutEditor_.cancel();
        return true;
    }
    void cancelLayoutObjectOverride(const char*) override {
        if(!layoutEditor_.dressingPreviewCount()) layoutEditor_.cancel();
    }
    bool resetLayoutObjectOverride(const char* id,std::string* error) override {
        return layoutEditor_.stageReset(id,error)&&saveLayoutDraft(error);
    }
    bool renameLayoutObject(const engine::editor::EditorProjectLayoutObjectCommand& command,std::string* error) override {
        return layoutEditor_.stageActorName(command,error)&&saveLayoutDraft(error);
    }
    std::uint32_t repeatLimit(const char* const* ids,std::size_t count) const {
        return layoutEditor_.repeatLimit(ids,count);
    }
    bool previewRepeat(const engine::editor::EditorSceneRepeat* repeat,std::string* error) {
        if(!repeat) { layoutEditor_.cancel();return true; }
        return layoutEditor_.stageRepeat(*repeat,nullptr,error);
    }
    bool applyRepeat(const engine::editor::EditorSceneRepeat& repeat,std::vector<std::string>* created,std::string* error) {
        std::vector<std::string> copies;
        if(!layoutEditor_.stageRepeat(repeat,&copies,error)||!saveLayoutDraft(error)) return false;
        if(created) *created=std::move(copies);
        return true;
    }
    bool duplicateLayoutObject(const char* id,std::string* created,std::string* error) override {
        if(created) created->clear();
        std::string duplicate;
        if(!layoutEditor_.stageDuplicate(id,&duplicate,error)||!saveLayoutDraft(error)) return false;
        if(created) *created=std::move(duplicate);
        return true;
    }
    bool deleteLayoutObject(const char* id,std::string* error) override {
        return layoutEditor_.stageRemove(id,error)&&saveLayoutDraft(error);
    }
    bool deleteLayoutObjects(const char* const* ids,std::size_t count,std::string* error) override {
        if(!ids&&count!=0) {
            if(error) *error="Select one or more objects to delete.";
            return false;
        }
        return layoutEditor_.stageRemove(std::span(ids,count),error)&&saveLayoutDraft(error);
    }
    bool supportsSharedProperties(const char* id) const {
        return id&&canPlaceStationProp()&&!comparison_&&layoutEditor_.actor(id);
    }
    bool previewSharedProperties(const char* key,std::span<const engine::editor::SharedPropertyChange> edits,
                                 std::vector<std::string>* affected,std::string* error) {
        if(edits.empty()) {
            if(propertyPreview_) layoutEditor_.cancel();
            propertyPreview_=false;
            return true;
        }
        if(!affected||!canPlaceStationProp()||comparison_||propertyPreview_) return false;
        propertyPreview_=layoutEditor_.stageSharedProperties(key,edits,*affected,error);
        return propertyPreview_;
    }
    bool saveSharedProperties(const char* key,std::span<const engine::editor::SharedPropertyChange> edits,
                              std::span<const std::string> expected,std::string* error) {
        if(!propertyPreview_||!layoutEditor_.hasDraft()||!canPlaceStationProp()||comparison_) return false;
        previewSharedProperties(nullptr,{},nullptr,nullptr);
        std::vector<std::string> affected;
        if(!layoutEditor_.stageSharedProperties(key,edits,affected,error)) return false;
        if(!std::ranges::equal(affected,expected)) {
            if(error) *error="The affected attachments changed. Preview the edit again.";
            layoutEditor_.cancel();
            return false;
        }
        return saveLayoutDraft(error);
    }
    bool inspectFixtureLights(std::vector<engine::editor::SceneFixtureLight>* lights) const {
        if(!canPlaceStationProp()||comparison_) return false;
        if(lights) *lights=layoutEditor_.fixtureLights();
        return true;
    }
    bool changeFixtureLights(std::span<const engine::editor::SceneFixtureLightEdit> edits,bool save,std::string* error) {
        if(!canPlaceStationProp()||comparison_) return false;
        if(!save && edits.empty()) {
            layoutEditor_.cancel();
            return true;
        }
        return layoutEditor_.stageFixtureLights(edits,error)&&(!save||saveLayoutDraft(error));
    }
    bool inspectAttachments(engine::editor::SceneAttachmentIds ids,engine::editor::SceneAttachmentSelection* out,
                            std::string* error) const {
        return canPlaceStationProp()&&!comparison_&&layoutEditor_.inspectAttachments(ids,out,error);
    }
    bool applyAttachments(engine::editor::SceneAttachmentIds ids,const engine::editor::SceneAttachmentSelection& expected,
                          const char* parent,std::string* error) {
        return canPlaceStationProp()&&!comparison_&&layoutEditor_.stageAttachments(ids,expected,parent,error)&&
               saveLayoutDraft(error);
    }
    bool reparentLayoutObject(const engine::editor::EditorProjectLayoutObjectCommand& command,std::string* error) override {
        return layoutEditor_.stageFolderMove(command,error)&&saveLayoutDraft(error);
    }
    bool canUndoSceneEdit() const noexcept override { return layoutEditor_.canUndo(); }
    bool canRedoSceneEdit() const noexcept override { return layoutEditor_.canRedo(); }
    bool undoSceneEdit(std::string* error) override { return layoutEditor_.stageHistory(false,error)&&saveLayoutDraft(error); }
    bool redoSceneEdit(std::string* error) override { return layoutEditor_.stageHistory(true,error)&&saveLayoutDraft(error); }
    engine::editor::EditorProjectCommand actorDetails(const char* id) const {
        const std::string_view actor=id?id:"";
        actorFields_=layoutEditor_.actorFields(actor);
        const char* category=nullptr;
        if(const auto* item=layoutEditor_.actor(actor)) {
            category=std::holds_alternative<cyberpunk::field::StationCamera>(item->settings)?"Camera":
                std::holds_alternative<cyberpunk::field::StationAreaLight>(item->settings)?"Light":"Weather Override";
        }
        const auto numeric=[](const char* key,const char* label,float value) {
            return CommandField{.id=key,.displayName=label,.kind=FieldKind::Float,.defaultFloat=value};
        };
        const auto toggle=[](const char* key,const char* label,bool value) {
            return CommandField{.id=key,.displayName=label,.defaultBoolean=value};
        };
        const auto result=[&] {
            return engine::editor::EditorProjectCommand{.category=category,.fields=actorFields_.data(),
                .fieldCount=actorFields_.size()};
        };
        if(!actorFields_.empty()||!actor.starts_with("outskirt/")) return result();
        if(actor=="outskirt/day-night"||actor=="outskirt/rain") {
            if(const auto* weather=stationWeatherEditorActor()) {
                const bool rain=actor=="outskirt/rain";
                category=rain?"Precipitation":"World Clock";
                actorFields_=layoutEditor_.actorFields(weather->id);
                std::erase_if(actorFields_,[rain](const CommandField& field) {
                    const std::string_view key(field.id);
                    return (key=="rain"||key=="mist")!=rain;
                });
                return result();
            }
        }
        if(const auto row=std::ranges::find(outlinerRows_,actor,&cyberpunk::editor::OutskirtOutlinerRow::id);
           row!=outlinerRows_.end()&&!row->details.empty()) {
            category=row->detailCategory;
            actorFields_=row->details;
            return result();
        }
        if(const auto* scene=session_?session_->encounterScene():nullptr) {
            if(actor==cyberpunk::editor::playerStartId||actor=="outskirt/willie-start") {
                category="Spawn";
                if(actor==cyberpunk::editor::playerStartId&&canEditPlayerStart()) {
                    actorFields_={{.id="facing",.displayName="Starting yaw (degrees)",.kind=FieldKind::Float,
                        .defaultFloat=layoutEditor_.draft().playerStart.yawDegrees,.minimumFloat=-360,
                        .maximumFloat=360,.stepFloat=1}};
                } else {
                    const auto yaw=actor==cyberpunk::editor::playerStartId?scene->playerYawRadians:scene->willieYawRadians;
                    actorFields_={numeric("facing","Starting yaw (degrees)",glm::degrees(yaw))};
                }
                return result();
            }
            if(actor=="outskirt/wes") {
                category="Movement";
                actorFields_={numeric("walk-speed","Walk speed (m/s)",scene->player.controller.walkSpeed),
                    numeric("run-speed","Run speed (m/s)",scene->player.controller.runSpeed)};
                return result();
            }
            if(actor=="outskirt/willie") {
                category="Interaction";
                actorFields_={numeric("interaction-radius","Interaction radius (m)",scene->interactionRadius)};
                return result();
            }
        }
        const auto parts=editorStationAssembly();
        if(const auto part=std::ranges::find_if(parts,[&](const auto& entry){return actor==entry.id;});part!=parts.end()) {
            category=actor=="outskirt/front-door"||actor=="outskirt/rear-door"?"Door Mesh Bounds":"Mesh Bounds";
            const auto bounds=localTerrainBounds(*part).value_or(std::pair{part->minimum,part->maximum});
            const auto size=bounds.second-bounds.first;
            actorFields_={numeric("width","Width along X (m)",size.x),numeric("height","Height (m)",size.y),
                numeric("depth","Depth along Z (m)",size.z)};
            return result();
        }
        if(!worldEnvironment_) return result();
        const auto& world=*worldEnvironment_;
        if(actor=="outskirt/day-night") {
            category="World Clock";
            actorFields_={numeric("time","Time of day (hours)",static_cast<float>(world.hour())),
                toggle("cycling","Day/night cycle",world.cycling())};
        } else if(actor=="outskirt/rain") {
            category="Precipitation";
            actorFields_={numeric("rain","Rain intensity",static_cast<float>(world.rainIntensity())),
                numeric("wetness","Surface wetness",static_cast<float>(world.surfaceWetness())),
                numeric("puddles","Puddle amount",static_cast<float>(world.puddleAmount())),
                toggle("mist","Mist enabled",world.mistEnabled())};
        } else if(actor=="outskirt/weather-audio"&&presentation_&&session_) {
            category="Weather Audio";
            const auto wind=world.windMetresPerSecond();
            const auto frame=presentation_->weatherAudioFrame(session_->cameraPose(),session_->indoors(),{wind[0],0,wind[1]});
            actorFields_={numeric("sources","Resolved rain sources",static_cast<float>(frame.sources.size())),
                numeric("wind-exposure","Wind exposure",frame.windExposure),
                toggle("indoors","Listener indoors",frame.indoors)};
        } else if(actor=="outskirt/sky"||actor=="outskirt/skylight"||actor=="outskirt/sun"||
                  actor=="outskirt/moonlight"||actor=="outskirt/moon"||actor=="outskirt/exposure") {
            const auto state=world.snapshot();
            if(actor=="outskirt/exposure") {
                category="Exposure";
                actorFields_={numeric("exposure","Exposure",state.exposure)};
            } else if(actor=="outskirt/sky") {
                category="Atmosphere";
                actorFields_={numeric("sky-intensity","Sky intensity",state.skyIntensity),
                    numeric("cloud-coverage","Cloud coverage",state.cloudCoverage),
                    numeric("haze-density","Haze density",state.hazeDensity)};
            } else if(actor=="outskirt/skylight") {
                category="Ambient Lighting";
                actorFields_={numeric("ambient-r","Ambient red",state.ambientRadiance[0]),
                    numeric("ambient-g","Ambient green",state.ambientRadiance[1]),
                    numeric("ambient-b","Ambient blue",state.ambientRadiance[2])};
            } else if(actor=="outskirt/moon") {
                category="Moon Appearance";
                actorFields_={numeric("angular-radius","Angular radius (degrees)",glm::degrees(state.moonAngularRadius))};
            } else {
                category="Directional Lighting";
                const bool sun=actor=="outskirt/sun";
                const auto& direction=sun?state.sunDirection:state.moonDirection;
                const auto& radiance=sun?state.sunRadiance:state.moonRadiance;
                actorFields_={numeric("direction-x","Direction X",direction[0]),
                    numeric("direction-y","Direction Y",direction[1]),numeric("direction-z","Direction Z",direction[2]),
                    numeric("red","Linear radiance R",radiance[0]),numeric("green","Linear radiance G",radiance[1]),
                    numeric("blue","Linear radiance B",radiance[2])};
            }
        }
        return result();
    }
    engine::editor::EditorSceneActorPrefab actorPrefab(std::string_view id) const {
        const bool player=id=="outskirt/wes";
        if((!player&&id!="outskirt/willie")||!canPlaceStationProp()||comparison_||!session_) return {};
        const auto* scene=session_->encounterScene();
        if(!scene||!scene->layout) return {};
        const auto& prefab=player?scene->playerPrefab:scene->williePrefab;
        const auto& overrides=player?scene->layout->wesOverrides:scene->layout->willieOverrides;
        return prefab.path.empty()?engine::editor::EditorSceneActorPrefab{}:engine::editor::EditorSceneActorPrefab{
            player?"prefab/wes":"prefab/willie",prefab.name.c_str(),!overrides.empty()};
    }

    engine::editor::EditorSceneInspectorFields actorInspector(std::string_view id) const {
        if(id==landscapeId&&canPlaceStationProp()&&!comparison_&&layoutEditor_.draft().landscape) {
            const auto& terrain=*layoutEditor_.draft().landscape;
            const auto& surface=terrain.surface;
            componentInspector_.clear();
            componentInspector_.push_back({"Landscape surface",{.id="landscape-material",.displayName="Material"},
                landscapeMaterialName()?landscapeMaterialName():"None",true});
            if(terrain.paintsProjectMaterials()) return {componentInspector_.data(),componentInspector_.size()};
            componentInspector_.push_back({"Landscape surface",{.id="use-sand-and-gravel",
                .displayName="Use Sand and Gravel",.defaultBoolean=terrain.hasPaintMaterial&&!surface.custom}});
            if(!terrain.hasPaintMaterial||surface.custom) return {componentInspector_.data(),componentInspector_.size()};
            for(const auto& property:landscapeColorProperties) {
                componentInspector_.push_back({property.section,{.id=property.id,.displayName=property.label,
                    .kind=FieldKind::Float,.defaultFloat=static_cast<float>((surface.*property.color)[property.channel]),
                    .minimumFloat=0,.maximumFloat=255,.stepFloat=1}});
            }
            componentInspector_.push_back({"Landscape surface",{.id="surface-roughness",.displayName="Roughness",
                .kind=FieldKind::Float,.defaultFloat=surface.roughness,.minimumFloat=.05f,.maximumFloat=1,.stepFloat=.01f}});
            return {componentInspector_.data(),componentInspector_.size()};
        }
        if(const auto* item=layoutEditor_.actor(id)) if(const auto* c=std::get_if<engine::scene::ActorComponents>(&item->settings)) {
            using engine::editor::EditorSceneInspectorField;
            componentInspector_.clear();
            engine::scene::actorProperties(*c,[&](auto group,auto key,auto label,float v,float low,float high,float step){
                if(item->meshCollision&&std::string_view(key).starts_with("collision-half-")) return;
                componentInspector_.push_back({group,{.id=key,.displayName=label,.kind=FieldKind::Float,
                    .defaultFloat=v,.minimumFloat=low,.maximumFloat=high,.stepFloat=step}});
            },[&](auto group,auto key,auto label,bool v){
                componentInspector_.push_back({group,{.id=key,.displayName=label,.defaultBoolean=v}});
            });
            const auto text=[&](const char* section,const char* id,const char* label,const std::string& value){
                componentInspector_.push_back(EditorSceneInspectorField{section,{.id=id,.displayName=label},value.c_str(),true});
            };
            if(c->mesh) {
                if(!item->sharedTint.empty()) {
                    text("Material","shared-tint","Shared tint",item->sharedTint);
                    for(auto& property:componentInspector_)
                        if(std::string_view(property.field.id).starts_with("tint-")) property.readOnly=true;
                }
                text("Static Mesh","mesh-asset","Mesh asset",c->mesh->asset);
                const auto* source=presentation_?presentation_->stationImport(c->mesh->asset):nullptr;
                if(source&&source->asset) {
                    const auto& model=*source->asset;
                    const auto number=[&](const char* key,const char* label,std::size_t value) {
                        componentInspector_.push_back({"Static Mesh",{.id=key,.displayName=label,.kind=FieldKind::Float,
                            .defaultFloat=static_cast<float>(value)},nullptr,true});
                    };
                    number("source-triangles","Source triangles",model.stats.indexCount/3);
                    number("source-slots","Material slots",model.materials.size());
                    const auto triangles=slotTriangles(model);
                    materialSlots_.clear();
                    materialSlots_.reserve(model.materials.size());
                    for(std::size_t i=0;i<model.materials.size();++i) {
                        const auto& slot=model.materials[i];
                        const auto index=std::to_string(i);
                        auto label=(slot.name.empty()?"Unnamed":slot.name)+" ("+std::to_string(triangles[i])+" triangles)";
                        if(const auto found=item->materialOverrides.find(static_cast<std::uint32_t>(i));
                           found!=item->materialOverrides.end()) {
                            const auto& binding=found->second;
                            label+=std::format(" - {} from {} [{}]",binding.baseColorOnly?"color map":"material",
                                std::filesystem::path(binding.source).stem().string(),binding.sourceSlot);
                            if(!cyberpunk::field::presentation::stationMaterialActive(c->mesh->asset,*source,
                                    found->first,binding,presentation_->stationImport(binding.source)))
                                label+=" (inactive after reimport)";
                        }
                        const auto tint=item->slotTints.find(static_cast<std::uint32_t>(i));
                        if(tint!=item->slotTints.end()) label+=tint->second.sharedTint.empty()
                            ?" - local tint":" - "+tint->second.sharedTint;
                        const auto& row=materialSlots_.emplace_back("source-slot-"+index,"Slot "+index,std::move(label));
                        text("Source materials",row.id.c_str(),row.label.c_str(),row.value);
                    }
                } else if(!cyberpunk::field::isStationImport(c->mesh->asset)&&!engine::scene::isPrimitiveMesh(*c->mesh)) {
                    text("Material","material-asset","Opaque material override",c->mesh->material);
                }
            }
            if(c->trigger) {text("Trigger","trigger-action","Action",c->trigger->action);text("Trigger","trigger-target","Target actor",c->trigger->target);}
            if(c->emitter) {text("Emitter","sound-asset","Sound asset",c->emitter->sound);text("Emitter","effect-asset","Effect asset",c->emitter->effect);}
            if(item->preset.starts_with("resident/")) {
                componentInspector_.push_back({"Animation",cyberpunk::editor::residentIdleOffset(item->idleOffsetSeconds)});
                text("Animation","resident-preset","Resident preset",item->preset);
            }
            if(c->marker) text("Marker","marker-role","Role",c->marker->role);
            if(c->character) text("Character","character-model","Model",c->character->model);
            return {componentInspector_.data(),componentInspector_.size()};
        }
        const bool player=id=="outskirt/wes"||id=="prefab/wes";
        const bool defaults=id.starts_with("prefab/");
        if((!player&&id!="outskirt/willie"&&id!="prefab/willie")||!session_||!session_->encounterScene()) return {};
        const auto& scene=*session_->encounterScene();
        const auto& prefab=player?scene.playerPrefab:scene.williePrefab;
        if((defaults&&prefab.path.empty())||(!player&&prefab.path.empty())) return {};
        const auto& tuning=defaults?prefab.defaults:(player?scene.player:scene.willie);
        wesInspector_.clear();
        using engine::editor::EditorSceneInspectorField;
        const auto text=[&](const char* section,const char* key,const char* label,const char* value) {
            wesInspector_.push_back(EditorSceneInspectorField{section,{.id=key,.displayName=label},value,true});
        };
        const auto number=[&](const char* section,const char* key,const char* label,float value) {
            wesInspector_.push_back(EditorSceneInspectorField{section,{.id=key,.displayName=label,
                .kind=FieldKind::Float,.defaultFloat=value},nullptr,true});
        };
        constexpr auto mesh="Skeletal Mesh";
        constexpr auto animation="Animation";
        if(!prefab.name.empty())
            text("Character Prefab","prefab-name",defaults?"Editing shared defaults":"Source prefab",prefab.name.c_str());
        if(!defaults&&presentation_&&(player?presentation_->wesAsset():presentation_->willieAsset())) {
            const auto& model=*(player?presentation_->wesAsset():presentation_->willieAsset());
            wesMeshName_=std::filesystem::path(model.sourcePath).filename().string();
            text(mesh,"mesh-source","Mesh package",wesMeshName_.c_str());
            number(mesh,"mesh-sections","Mesh primitives",static_cast<float>(model.primitives.size()));
            number(mesh,"mesh-materials","Materials",static_cast<float>(model.materials.size()));
            number(mesh,"mesh-skins","Skins",static_cast<float>(model.skins.size()));
            if(!model.skins.empty())
                number(mesh,"mesh-joints","Joints in primary skin",static_cast<float>(model.skins.front().joints.size()));
            text(animation,"locomotion-driver","Locomotion",player?"Speed-driven idle, walk and run blend":"Stationary character");
            if(!player) text(animation,"idle-clip","Idle",scene.willieIdleAnimation.c_str());
            number(animation,"animation-clips","Imported clips",static_cast<float>(model.animations.size()));
            if(player&&model.animations.size()>=4) {
                constexpr std::array names{"Idle","Walk","Run"};
                constexpr std::array keys{"idle-clip","walk-clip","run-clip"};
                for(std::size_t i=0;i<names.size();++i)
                    text(animation,keys[i],names[i],model.animations[i+1].name.c_str());
            }
        }
        namespace character=engine::character;
        const auto addField=[&](const char* section,const char* id,const char* label,float value,
            float minimum,float maximum,float step) {
            const char* description=defaults?"Shared default used by instances of this prefab.":
                "Current instance value. Editing saves a scene override.";
            wesInspector_.push_back(EditorSceneInspectorField{section,{.id=id,.displayName=label,
                .description=description,.kind=FieldKind::Float,.defaultFloat=value,
                .minimumFloat=minimum,.maximumFloat=maximum,.stepFloat=step}});
        };
        if(!defaults) text(character::capsuleSection,"collision-response","Collision response","Blocks world geometry and other characters");
        if(player&&!defaults) text(character::movementSection,"facing-mode","Facing","Orient toward movement");
        for(const auto& property:character::characterProperties) {
            if(!cyberpunk::field::hasCharacterProperty(property,player)) continue;
            const auto raw=character::characterPropertyValue(tuning,property);
            addField(property.section,property.id,property.label,property.angleDegrees?glm::degrees(raw):raw,
                property.minimum,property.maximum,property.step);
        }
        if(!player) return {wesInspector_.data(),wesInspector_.size()};
        addField("Interaction","interaction-radius","Willie interaction radius (m)",
            defaults?prefab.interactionRadius:scene.interactionRadius,.51f,4.99f,.05f);
        if(defaults) return {wesInspector_.data(),wesInspector_.size()};
        number(character::cameraSection,"aspect-ratio","Current aspect ratio",session_->cameraPose().aspectRatio);
        text("Input","move-binding","Move","W / A / S / D  |  Left stick");
        text("Input","run-binding","Run","Left Shift  |  Push left stick fully");
        text("Input","look-binding","Look","Right mouse drag  |  Right stick");
        text("Input","interact-binding","Interact","E  |  Controller south button");
        const auto nativeCount=wesInspector_.size();
        wesInspector_.reserve(nativeCount+wesReference_.size());
        for(const auto& reference:wesReference_) {
            const auto nativeEnd=wesInspector_.begin()+nativeCount;
            const auto match=reference.nativeId.empty()?nativeEnd:
                std::find_if(wesInspector_.begin(),nativeEnd,[&](const EditorSceneInspectorField& entry) {
                    return reference.nativeId==entry.field.id;
                });
            if(match!=nativeEnd) {
                auto mapped=*match;
                mapped.section=reference.section.c_str();
                mapped.field.id=reference.id.c_str();
                mapped.field.displayName=reference.label.c_str();
                mapped.field.description=reference.description.c_str();
                wesInspector_.push_back(mapped);
            } else {
                wesInspector_.push_back(EditorSceneInspectorField{reference.section.c_str(),
                    {.id=reference.id.c_str(),.displayName=reference.label.c_str(),.description=reference.description.c_str()},
                    reference.referenceValue.c_str(),true});
            }
        }
        return {wesInspector_.data(),wesInspector_.size()};
    }

    const engine::scene::ActorComponents* engineActor(std::string_view id) const {
        const auto* item=layoutEditor_.actor(id);
        return item&&canPlaceStationProp()&&!comparison_?std::get_if<engine::scene::ActorComponents>(&item->settings):nullptr;
    }

    bool inspectMeshTint(engine::editor::MeshTintTargets ids,engine::editor::MeshTintSelection* out) const {
        return out&&canPlaceStationProp()&&!comparison_&&layoutEditor_.inspectMeshTint(ids,*out);
    }
    static std::vector<std::size_t> slotTriangles(const render::gltf::scene::GltfSceneAsset& model) {
        std::vector<std::size_t> triangles(model.materials.size());
        for(const auto& part:model.primitives)
            if(part.materialIndex>=0 && static_cast<std::size_t>(part.materialIndex)<triangles.size())
                triangles[part.materialIndex]+=part.indices.size()/3;
        return triangles;
    }
    static void previewMaterial(const render::gltf::scene::GltfSceneAsset& model,engine::editor::MeshSlotTint& entry) {
        constexpr auto side=engine::editor::MeshSlotTint::previewSize;
        const auto& material=model.materials[entry.index];
        const auto& map=material.baseColor;
        if(!map.empty()) {
            entry.preview.resize(side*side*3);
            for(std::size_t y=0;y<side;++y) for(std::size_t x=0;x<side;++x) {
                const auto u=(2*x+1)*map.width/(2*side),v=(2*y+1)*map.height/(2*side);
                std::copy_n(map.rgba.data()+(v*map.width+u)*4,3,entry.preview.data()+(y*side+x)*3);
            }
            return;
        }
        // Forge bakes base color into vertices. Sample even large parts at
        // bounded cost and display the untinted linear average in sRGB.
        glm::vec3 total(0);
        std::size_t count=0;
        for(const auto& part:model.primitives) {
            if(part.materialIndex!=static_cast<int>(entry.index)) continue;
            const auto step=(part.vertices.size()+255)/256;
            for(std::size_t i=0;i<part.vertices.size();i+=step) {
                const auto& vertex=part.vertices[i];
                total+=glm::vec3(vertex.r,vertex.g,vertex.b);
                ++count;
            }
        }
        if(!count) return;
        const auto rgb=glm::convertLinearToSRGB(glm::clamp(total/static_cast<float>(count),0.f,1.f));
        const auto sample=glm::u8vec3(rgb*255.f+.5f);
        entry.label+=" - vertex color";
        entry.preview.resize(side*side*3);
        for(std::size_t i=0;i<side*side;++i) {
            entry.preview[3*i]=sample.r;
            entry.preview[3*i+1]=sample.g;
            entry.preview[3*i+2]=sample.b;
        }
    }
    bool materialsAvailable(engine::editor::MeshTintTargets ids) const {
        using namespace cyberpunk::field::presentation;
        if(!presentation_||!canPlaceStationProp()||comparison_||ids.empty()) return false;
        std::string_view path;
        bool hasAssignments=false;
        for(const auto* id:ids) {
            const auto* actor=id?layoutEditor_.actor(id):nullptr;
            const auto* c=actor?std::get_if<engine::scene::ActorComponents>(&actor->settings):nullptr;
            if(!c||!c->mesh||(!path.empty()&&path!=c->mesh->asset)) return false;
            path=c->mesh->asset;
            hasAssignments|=!actor->materialOverrides.empty();
        }
        const auto* source=presentation_->stationImport(path);
        if(!source||!source->asset) return false;
        if(hasAssignments) return true;
        for(std::uint32_t i=0;i<source->asset->materials.size();++i)
            if(stationMaterialEditable(path,*source,i)) return true;
        return false;
    }
    static void appendMaterials(std::string_view path,const cyberpunk::field::presentation::StationImport& source,
                                std::vector<engine::editor::MeshMaterialSource>& sources) {
        using namespace cyberpunk::field::presentation;
        using engine::editor::MeshSlotTint;
        const auto& asset=*source.asset;
        const auto triangles=slotTriangles(asset);
        for(std::uint32_t i=0;i<asset.materials.size();++i) {
            if(!triangles[i]||!stationMaterialEditable(path,source,i)) continue;
            const auto& material=asset.materials[i];
            auto& entry=sources.emplace_back();
            entry.asset=path;
            entry.revision=asset.sourceIdentity;
            entry.slot=i;
            if(!material.name.empty()&&material.name!="Slot "+std::to_string(i)) entry.label=material.name+" · ";
            if(!material.metallicRoughness.empty()) entry.label+="Texture factors · ";
            entry.label+=std::format("Roughness {:.2f} · Metallic {:.2f}",material.roughnessFactor,material.metallicFactor);
            entry.hasBaseColorMap=stationMaterialHasColorMap(source,i);
            if(entry.hasBaseColorMap) {
                MeshSlotTint thumbnail;
                thumbnail.index=i;
                previewMaterial(asset,thumbnail);
                entry.preview=std::move(thumbnail.preview);
            }
        }
    }
    bool inspectPublishedMaterials(const char* path,std::vector<engine::editor::MeshMaterialSource>* out,
                                   std::string* error) const {
        using namespace cyberpunk::field::presentation;
        if(!path||!presentation_||!cyberpunk::field::isStationImport(path)||!stationMaterialMesh(path)||
           presentation_->stationImport(path)) return false;
        if(!out) return true;
        StationImport model;
        if(!loadStationImport(projectRoot_,path,model,error)) return false;
        out->clear();
        appendMaterials(path,model,*out);
        return true;
    }
    bool inspectMaterials(engine::editor::MeshTintTargets ids,engine::editor::MeshMaterialSelection* out) const {
        using namespace engine::editor;
        using namespace cyberpunk::field::presentation;
        MeshTintSelection whole;
        if(!out||!materialsAvailable(ids)||!inspectMeshTint(ids,&whole)||whole.sameMeshIds.empty()) return false;
        MeshMaterialSelection result;
        result.targets.assign(ids.begin(),ids.end());
        std::vector<const cyberpunk::field::StationActor*> actors;
        std::set<std::uint32_t> indices;
        for(const auto* id:ids) {
            const auto* actor=layoutEditor_.actor(id);
            actors.push_back(actor);
            for(const auto& [index,_]:actor->materialOverrides) indices.insert(index);
        }
        result.asset=std::get<engine::scene::ActorComponents>(actors.front()->settings).mesh->asset;
        const auto& model=*presentation_->stationImport(result.asset);
        result.revision=model.asset->sourceIdentity;
        for(std::uint32_t i=0;i<model.asset->materials.size();++i)
            if(stationMaterialEditable(result.asset,model,i)) indices.insert(i);
        const auto targetTriangles=slotTriangles(*model.asset);
        for(const auto index:indices) {
            auto& slot=result.slotsByIndex.emplace_back();
            slot.index=index;
            slot.editable=stationMaterialEditable(result.asset,model,index);
            if(slot.editable) {
                const auto& material=model.asset->materials[index];
                if(!material.name.empty()&&material.name!="Slot "+std::to_string(index)) slot.label=material.name+" · ";
                slot.label+=std::format("{} triangles · {}",targetTriangles[index],
                    stationMaterialHasColorMap(model,index)?"Color map":"Vertex color");
            } else slot.label="Unavailable slot";
            for(const auto* actor:actors) {
                auto& current=slot.assignments.emplace_back();
                if(const auto it=actor->materialOverrides.find(index);it!=actor->materialOverrides.end()) {
                    const auto& binding=it->second;
                    const auto* donor=presentation_->stationImport(binding.source);
                    current=MeshMaterialLink{binding.source,binding.sourceSlot,binding.baseColorOnly,
                        !stationMaterialActive(result.asset,model,index,binding,donor)};
                }
            }
        }
        // The initial list includes just scene dependencies. Browsing another
        // publication must not turn it into a resident mesh or a dependency.
        std::set<std::string_view> paths;
        for(const auto& actor:layoutEditor_.draft().actors) {
            const auto* c=std::get_if<engine::scene::ActorComponents>(&actor.settings);
            if(c&&c->mesh) paths.insert(c->mesh->asset);
            for(const auto& [_,binding]:actor.materialOverrides) paths.insert(binding.source);
        }
        for(const auto path:paths) {
            const auto* source=presentation_->stationImport(path);
            if(!source||!source->asset) continue;
            appendMaterials(path,*source,result.sources);
        }
        *out=std::move(result);
        return true;
    }
    bool applyMaterial(engine::editor::MeshTintTargets ids,const engine::editor::MeshMaterialSelection& expected,
                       const engine::editor::MeshMaterialEdit& edit,std::string* error) {
        using namespace engine::editor;
        const auto fail=[&](const char* message){if(error)*error=message;return false;};
        MeshMaterialSelection current;
        if(!inspectMaterials(ids,&current)) return fail("Selection changed. Reopen Assign Material.");
        using namespace cyberpunk::field::presentation;
        ExplorationPresentation::StationImports ready;
        if(edit.assignment&&!presentation_->stationImport(edit.assignment->asset)) {
            const auto& path=edit.assignment->asset;
            if(!inspectPublishedMaterials(path.c_str(),nullptr,nullptr))
                return fail("Choose a published mesh in the project.");
            auto& model=ready[path];
            if(!loadStationImport(projectRoot_,path,model,error)) return false;
            appendMaterials(path,model,current.sources);
        }
        if(current!=expected) return fail("Selection or materials changed. Reopen Assign Material.");
        const auto slot=std::ranges::find(current.slotsByIndex,edit.slot,&MeshMaterialSlot::index);
        if(slot==current.slotsByIndex.end()) return fail("Unknown target slot.");
        std::optional<cyberpunk::field::StationMaterialOverride> binding;
        if(edit.assignment) {
            const auto& link=*edit.assignment;
            if(!slot->editable||(link.asset==current.asset&&link.slot==edit.slot))
                return fail("Choose a different source slot or restore the imported material.");
            if(!std::ranges::any_of(current.sources,[&](const auto& source){
                return source.asset==link.asset&&source.slot==link.slot&&(!link.baseColorOnly||source.hasBaseColorMap);
            })) return fail("That source material or base color map is unavailable.");
            const auto& target=presentation_->stationImport(current.asset)->slotGeometry;
            const auto& donor=ready.empty()?presentation_->stationImport(link.asset)->slotGeometry:
                                            ready.at(link.asset).slotGeometry;
            if(link.needsReview||edit.slot>=target.size()||link.slot>=donor.size())
                return fail("Reopen Assign Material to review the current surfaces.");
            binding=cyberpunk::field::StationMaterialOverride{link.asset,link.slot,link.baseColorOnly,
                target[edit.slot],donor[link.slot]};
        }
        if(std::ranges::all_of(slot->assignments,[&](const auto& value){return value==edit.assignment;}))
            return fail("The selection already uses that material.");
        if(!layoutEditor_.stageMeshMaterial(ids,edit.slot,binding,error)) return false;
        return saveLayoutDraft(error,std::move(ready));
    }
    bool inspectMeshSlots(engine::editor::MeshTintTargets ids,engine::editor::MeshTintSurfaces* out) const {
        using namespace engine::editor;
        MeshTintSelection whole;
        if(!out||!presentation_||!inspectMeshTint(ids,&whole)||whole.sameMeshIds.empty()) return false;
        const auto* actor=layoutEditor_.actor(ids.front());
        const auto& path=std::get<engine::scene::ActorComponents>(actor->settings).mesh->asset;
        const auto* source=presentation_->stationImport(path);
        if(!source||!source->asset) return false;
        const auto& model=*source->asset;
        MeshTintSurfaces result;
        result.asset=path;
        result.revision=model.sourceIdentity;
        result.targets.assign(ids.begin(),ids.end());
        const auto triangles=slotTriangles(model);
        result.materials.reserve(model.materials.size());
        for(std::size_t i=0;i<model.materials.size();++i) {
            const auto& material=model.materials[i];
            auto& entry=result.materials.emplace_back();
            entry.index=static_cast<std::uint32_t>(i);
            if(!layoutEditor_.inspectMeshTint(ids,entry.state,entry.index)) return false;
            entry.label=material.name+"  ("+std::to_string(triangles[i])+" triangles)";
            const auto assignment=[&](const char* id) -> std::optional<cyberpunk::field::StationMaterialOverride> {
                const auto& bindings=layoutEditor_.actor(id)->materialOverrides;
                if(const auto it=bindings.find(entry.index);it!=bindings.end()) return it->second;
                return std::nullopt;
            };
            const auto active=assignment(ids.front());
            if(!std::ranges::all_of(ids,[&](const char* id){return assignment(id)==active;})) {
                entry.label+=" - mixed materials";
                continue;
            }
            if(active) {
                using namespace cyberpunk::field::presentation;
                const auto* assigned=presentation_->stationImport(active->source);
                if(stationMaterialActive(path,*source,entry.index,*active,assigned)) {
                    entry.label+=std::format(" - {} [{}]",std::filesystem::path(active->source).stem().string(),active->sourceSlot);
                    if(stationMaterialHasColorMap(*assigned,active->sourceSlot)) {
                        MeshSlotTint thumbnail;
                        thumbnail.index=active->sourceSlot;
                        previewMaterial(*assigned->asset,thumbnail);
                        entry.preview=std::move(thumbnail.preview);
                    } else if(material.baseColor.empty()) previewMaterial(model,entry);
                    continue;
                }
                entry.label+=" - inactive assignment, imported surface";
            }
            previewMaterial(model,entry);
        }
        *out=std::move(result);
        return true;
    }
    bool setMeshSlotTint(engine::editor::MeshTintTargets ids,const engine::editor::MeshTintSurfaces& expected,
                         std::uint32_t slot,const engine::editor::MeshTintEdit& edit,std::string* error) {
        engine::editor::MeshTintSurfaces current;
        if(!inspectMeshSlots(ids,&current)||current!=expected||slot>=current.materials.size()) {
            if(error) *error="The mesh, selection or material slots changed. Reopen Material Tint.";
            return false;
        }
        return layoutEditor_.stageMeshTint(ids,edit,error,slot)&&saveLayoutDraft(error);
    }
    bool setMeshTint(engine::editor::MeshTintTargets ids,const engine::editor::MeshTintEdit& edit,std::string* error) {
        if(!canPlaceStationProp()||comparison_) {
            if(error) *error="Select meshes in an editable station scene.";
            return false;
        }
        return layoutEditor_.stageMeshTint(ids,edit,error)&&saveLayoutDraft(error);
    }
    bool actorLinks(std::string_view id,std::string& records) const {
        if(!canPlaceStationProp()||comparison_) return false;
        const auto* selected=layoutEditor_.actor(id);
        if(!selected) return false;
        const auto* c=std::get_if<engine::scene::ActorComponents>(&selected->settings);
        const auto* camera=std::get_if<cyberpunk::field::StationCamera>(&selected->settings);
        if(!c&&!camera) return false;
        using nlohmann::json;
        const auto choice=[](std::string_view id,std::string_view label){return json{{"id",id},{"label",label}};};
        auto links=json::array();
        const auto add=[&](const char* id,const char* label,const std::string& value,json options){
            links.push_back({{"id",id},{"label",label},{"value",value},{"options",std::move(options)}});
        };
        if(camera) {
            auto targets=json::array({choice("","None")});
            for(const auto& target:layoutEditor_.draft().actors)
                if(cyberpunk::field::isStationCameraTarget(target)) targets.push_back(choice(target.id,target.name));
            add("look-at","Aim target",camera->lookAt,targets);
            if(camera->railSeconds) add("rail-end","Rail endpoint",camera->railEnd,std::move(targets));
            records=links.dump();
            return true;
        }
        if(c->mesh) {
            auto meshes=json::array();
            for(const auto& preset:cyberpunk::field::stationActorPresets()) {
                const auto* templateComponents=std::get_if<engine::scene::ActorComponents>(&preset.settings);
                if(templateComponents&&templateComponents->mesh&&engine::scene::isPrimitiveMesh(*templateComponents->mesh))
                    meshes.push_back(choice(preset.id,preset.name));
            }
            std::set<std::string_view> seen;
            for(const auto& part:editorStationAssembly())
                if(seen.insert(part.assetId).second) meshes.push_back(choice(part.assetId,part.label));
            const bool imported = cyberpunk::field::isStationImport(c->mesh->asset);
            if (imported) meshes.push_back(choice(c->mesh->asset, std::filesystem::path(c->mesh->asset).stem().string()));
            add("mesh","Mesh asset",c->mesh->asset,std::move(meshes));
            auto materials=json::array({choice("","Authored materials")});
            if(presentation_&&presentation_->outdoorAsset()) {
                const auto& available=presentation_->outdoorAsset()->materials;
                for(std::size_t index=0;index<available.size();++index)
                    if(available[index].alphaMode==0)
                        materials.push_back(choice("station/material/"+std::to_string(index),
                            available[index].name.empty()?"Material "+std::to_string(index):available[index].name));
            }
            if(!imported && !engine::scene::isPrimitiveMesh(*c->mesh))
                add("material","Opaque material override",c->mesh->material,std::move(materials));
        }
        if(c->trigger) {
            auto actions=json::array({choice("event","Emit overlap event"),choice("camera","Switch camera while inside"),
                choice("battle","Start battle"),choice("door","Toggle door on entry"),choice("emitter","Activate emitter on entry")});
            add("action","Trigger action",c->trigger->action,std::move(actions));
            auto targets=json::array({choice("","None")});
            for(const auto& actor:layoutEditor_.draft().actors) {
                const auto* parts=std::get_if<engine::scene::ActorComponents>(&actor.settings);
                if(actor.id!=id&&((c->trigger->action=="camera"&&std::holds_alternative<cyberpunk::field::StationCamera>(actor.settings))||
                   (parts&&((c->trigger->action=="door"&&parts->hinge)||(c->trigger->action=="emitter"&&parts->emitter)))))
                    targets.push_back(choice(actor.id,actor.name));
            }
            if(c->trigger->action=="camera"||c->trigger->action=="door"||c->trigger->action=="emitter")
                add("target","Trigger target",c->trigger->target,std::move(targets));
        }
        if(c->character)
            add("model","Character model",c->character->model,json::array({choice("wes","Wes"),choice("willie","Willie")}));
        if(c->emitter) {
            auto sounds=json::array({choice("","None")});
            for(const auto& sound:soundAssets_)
                if(sound.id.starts_with("sound/weather/")||sound.id.starts_with("sound/actor/"))
                    sounds.push_back(choice(sound.id,sound.name));
            add("sound","Sound asset",c->emitter->sound,std::move(sounds));
            add("effect","Effect asset",c->emitter->effect,json::array({choice("","None"),choice("steam","Steam")}));
        }
        records=links.dump();
        return true;
    }

    bool setActorLink(std::string_view id,std::string_view key,std::string_view value,std::string* error) {
        if(!canPlaceStationProp()||comparison_||!layoutEditor_.actor(id)) {
            if(error) *error="Select an editable scene actor.";
            return false;
        }
        return layoutEditor_.stageActorLink(id,key,value,error)&&saveLayoutDraft(error);
    }

    bool saveActorPrefab(std::span<const char* const> ids,std::string_view name,std::string* error) {
        try {
            if(ids.empty()||ids.size()>24||name.empty()||name.size()>70||projectRoot_.empty())
                throw std::runtime_error("Select 1 to 24 actors and choose a short prefab name.");
            std::string slug="actor-";
            for(const unsigned char ch:name) {
                if(ch==' '||ch=='-'||ch=='_') slug+='-';
                else if((ch>='a'&&ch<='z')||(ch>='0'&&ch<='9')) slug+=char(ch);
                else if(ch>='A'&&ch<='Z') slug+=char(ch-'A'+'a');
                else throw std::runtime_error("Use letters, numbers, spaces, hyphens or underscores in the prefab name.");
            }
            auto actors=nlohmann::json::array();
            glm::vec3 base(0);
            for(const auto* id:ids) {
                const auto* c=id?engineActor(id):nullptr;
                const auto* actor=c?layoutEditor_.actor(id):nullptr;
                if(!actor) throw std::runtime_error("Select only scene component actors");
                if(actors.empty()) base={actor->position.x,0,actor->position.z};
                auto components=*c;
                if(components.trigger&&!components.trigger->target.empty()&&
                    std::ranges::none_of(ids,[&](const char* target){return target&&components.trigger->target==target;}))
                    components.trigger->target.clear();
                const auto offset=actor->position-base;
                actors.push_back({{"id",actor->id},{"name",actor->name},{"offset",{offset.x,offset.y,offset.z}},
                    {"components",engine::scene::encodeActorComponents(components)}});
            }
            const auto folder=projectRoot_/"config/actor-prefabs";
            std::filesystem::create_directories(folder);
            const auto file=folder/(slug+".actor.json");
            const nlohmann::json data={{"schema","phlosion.actor-prefab/v1"},{"name",name},{"actors",std::move(actors)}};
            if(engine::files::writeTextFileIfUnchanged(file,std::nullopt,data.dump(2)+"\n")!=engine::files::ConditionalWriteResult::Saved)
                throw std::runtime_error("The prefab already exists or cannot be saved.");
            loadActorPrefabs();
            if(error) error->clear();
            return true;
        } catch(const std::exception& e) {if(error) *error=e.what();return false;}
    }

    bool setActorDetail(const char* id,const engine::editor::EditorProjectCommandValue& value,std::string* error) {
        const std::string_view actor=id?id:"";
        const std::string_view key=value.id?value.id:"";
        if(actor==landscapeId&&canPlaceStationProp()&&!comparison_&&layoutEditor_.draft().landscape) {
            auto patch=*layoutEditor_.draft().landscape;
            if(key=="use-sand-and-gravel") {
                if(patch.projectPaint) patch.projectPaint->active=false;
                patch.hasPaintMaterial=value.booleanValue;
                if(value.booleanValue) patch.surface.custom=false;
                return layoutEditor_.stageLandscape(std::move(patch),error)&&saveLayoutDraft(error);
            }
            if(!patch.hasPaintMaterial) {
                if(error) *error="Choose a Landscape paint material before editing its colors.";
                return false;
            }
            const float number=value.floatValue;
            if(key=="surface-roughness") {
                patch.surface.roughness=number;
            } else {
                const auto property=std::ranges::find(landscapeColorProperties,key,&LandscapeColorProperty::id);
                if(property==landscapeColorProperties.end()||!(number>=0&&number<=255)||std::floor(number)!=number) {
                    if(error) *error="Choose an RGB channel value from 0 to 255.";
                    return false;
                }
                (patch.surface.*property->color)[property->channel]=static_cast<int>(number);
            }
            return layoutEditor_.stageLandscape(std::move(patch),error)&&saveLayoutDraft(error);
        }
        if(canPlaceStationProp()&&!comparison_&&session_&&session_->encounterScene()&&
            (actor=="outskirt/wes"||actor=="outskirt/willie"||actor=="prefab/wes"||actor=="prefab/willie")) {
            const bool player=actor=="outskirt/wes"||actor=="prefab/wes";
            const auto& scene=*session_->encounterScene();
            const auto& prefab=player?scene.playerPrefab:scene.williePrefab;
            if(!actor.starts_with("prefab/")&&key==engine::editor::kEditorSceneResetActorOverrides)
                return layoutEditor_.stageResetCharacterOverrides(player,error)&&saveLayoutDraft(error);
            auto native=key;
            if(key.starts_with("ue/")) {
                const auto mapped=std::ranges::find(wesReference_,key,&cyberpunk::editor::WesDetailsReference::id);
                if(mapped!=wesReference_.end()) native=mapped->nativeId;
            }
            if(cyberpunk::field::validCharacterOverride(native,value.floatValue,player)) {
                if(!actor.starts_with("prefab/"))
                    return layoutEditor_.stageCharacterOverride(player,native,value.floatValue,error)&&saveLayoutDraft(error);
                if(!prefab.path.empty()&&!layoutEditor_.hasDraft()) {
                    auto payload=nlohmann::json::parse(prefab.bytes);
                    payload.at("defaults")[std::string(native)]=value.floatValue;
                    const cyberpunk::field::CharacterPrefabEdit edit{prefab,payload.dump(2)+"\n"};
                    return loadLocation(activeScene_,error,nullptr,&edit);
                }
            }
            if(error) *error="Invalid character property or a layout edit is still pending.";
            return false;
        }
        if(actor==cyberpunk::editor::playerStartId&&canEditPlayerStart()&&key=="facing")
            return layoutEditor_.stagePlayerStartYaw(value.floatValue,error)&&saveLayoutDraft(error);
        if((actor=="outskirt/rain"&&(key=="rain"||key=="mist"))||
           (actor=="outskirt/day-night"&&(key=="hour"||key=="cycle"))) {
            if(const auto* weather=stationWeatherEditorActor())
                return layoutEditor_.stageActorField(weather->id,value,error)&&saveLayoutDraft(error);
        }
        if(actor.starts_with("outskirt/")) {
            if(error) *error="These values are supplied by the active scene.";
            return false;
        }
        return layoutEditor_.stageActorField(actor,value,error)&&saveLayoutDraft(error);
    }
    bool actorCameraPose(const char* id,engine::editor::EditorSceneCameraPose& pose) const {
        if(id&&std::string_view(id)=="outskirt/wes"&&session_&&session_->encounterScene()) {
            const auto& follow=session_->cameraPose();
            pose.position=coordinates(follow.position);
            pose.target=coordinates(follow.lookTarget);
            pose.verticalFovDegrees=follow.verticalFovDegrees;
            pose.nearPlane=follow.nearPlane;
            pose.farPlane=follow.farPlane;
            return true;
        }
        const auto* actor=layoutEditor_.actor(id?id:"");
        const auto* camera=actor&&actor->enabled?std::get_if<cyberpunk::field::StationCamera>(&actor->settings):nullptr;
        if(!camera) return false;
        pose.position=coordinates(actor->position);
        const auto view=cyberpunk::field::stationCameraView(*actor,layoutEditor_.draft().actors);
        pose.target=coordinates(view.position+view.forward*8.f);
        pose.verticalFovDegrees=view.fieldOfView;
        return true;
    }
    void setCameraViewing(bool viewing) { viewingActorCamera_=viewing; }
    bool layoutOverlayVisible() const noexcept override { return layoutEditor_.overlay; }
    void setLayoutOverlayVisible(bool visible) override { layoutEditor_.overlay=visible; }
    bool graphicsControls() const noexcept { return encounterMode_||battleMode_||(session_&&session_->caseName()=="outskirt"); }
    std::size_t projectCommandCount() const noexcept override {
        return graphicsControls() ? 1+unsigned(!comparison_)+unsigned(layoutEditor_.available())+
            (canDressForecourt() ? 3 : 0) : 0;
    }
    engine::editor::EditorProjectCommand projectCommand(std::size_t i) const noexcept override {
        if(i==0 && graphicsControls()) return {.id="graphics-settings",.displayName="Graphics settings",.category="Game",
            .description="Open the graphics panel in the Game viewport.",.buttonLabel="Open graphics"};
        if(i==1 && graphicsControls() && !comparison_)return {.id="weather-controls",.displayName="Weather controls",.category="Game",
            .description="See current weather and change weather, mist or time in the Game viewport.",.buttonLabel="Open weather"};
        const std::size_t layoutCommand=comparison_?1:2;
        if(i==layoutCommand && layoutEditor_.available()) return {.id="station-layout-view",.displayName="Layout plan / free camera",.category="Outskirt layout",
            .description="Switch the Scene viewport between the overhead layout and the editor camera.",.buttonLabel="Switch view"};
        if(canDressForecourt()) {
            if(i==layoutCommand+1) return {.id="forecourt-preview",.displayName="Preview Forecourt Dressing",.category="Outskirt layout",
                .description="Preview rocks and shrubs inside a rectangular area. Apply commits the preview as one edit.",
                .buttonLabel="Preview dressing",.fields=dressingInputs_.data(),.fieldCount=dressingInputs_.size()};
            if(i==layoutCommand+2) return {.id="forecourt-apply",.displayName="Apply Forecourt Dressing",.category="Outskirt layout",
                .description="Keep the preview as individually editable actors in the scene.",.buttonLabel="Apply dressing"};
            if(i==layoutCommand+3) return {.id="forecourt-cancel",.displayName="Cancel Forecourt Dressing",.category="Outskirt layout",
                .description="Discard the preview and return to the saved layout.",.buttonLabel="Cancel dressing"};
        }
        return {};
    }
    bool executeProjectCommand(const char* id,const engine::editor::EditorProjectCommandValue* values,std::size_t count,
        engine::editor::EditorProjectCommandResult& result,std::string* error) override {
        if(!id)return false;
        if(std::string_view(id)=="graphics-settings" && graphicsControls()) {
            weatherControls_.close();graphicsMenu_.open();result={.status="Graphics settings opened in the Game viewport"};return true;
        }
        if(std::string_view(id)=="weather-controls" && graphicsControls() && !comparison_) {
            graphicsMenu_.cancel();weatherControls_.open();result={.status="Weather controls opened in the Game viewport"};return true;
        }
        if(!layoutEditor_.available()) return false;
        if(std::string(id)=="station-layout-view") {
            layoutEditor_.planView=!layoutEditor_.planView;result={.status="Layout view changed",.sceneChanged=true};return true;
        }
        if(canDressForecourt()) {
            const std::string_view command(id);
            if(command=="forecourt-preview") return previewForecourt({values,count},result,error);
            if(command=="forecourt-apply"||command=="forecourt-cancel") {
                const auto copies=layoutEditor_.dressingPreviewCount();
                if(!copies) {
                    if(error) *error="Preview forecourt dressing first.";
                    return false;
                }
                if(command=="forecourt-apply") {
                    if(!saveLayoutDraft(error)) return false;
                    commandStatus_="Placed "+std::to_string(copies)+" forecourt actors. Use Undo to remove the batch.";
                } else {
                    layoutEditor_.cancel();
                    commandStatus_="Forecourt dressing preview discarded.";
                }
                result={.status=commandStatus_.c_str(),.sceneChanged=true};
                return true;
            }
        }
        return false;
    }
    void describeAssetBrowser(std::string& records) const {
        std::vector<std::string> library;
        for(const auto& asset:cyberpunk::editor::battlePreviewAssets()) library.emplace_back(asset.id);
        for(const auto& asset:referenceAssets_) library.push_back(asset.id);

        auto used=battleCastAssets_;
        if(hasStationEnvironment()) {
            used.emplace_back(stationEnvironmentAssetId);
            if(scrubSource()) used.emplace_back(stationScrub.id);
            for(const auto& part:stationSurfaces_) used.push_back(part.id);
        }
        if(const auto* scene=session_?session_->encounterScene():nullptr) {
            std::set<std::filesystem::path> models;
            const auto add=[&](const std::string& path) {
                if(!path.empty()) models.insert(std::filesystem::path(path).lexically_normal());
            };
            add(scene->environmentPath);
            if(scene->interior) {
                add(scene->interior->environment);
                for(const auto& resident:scene->interior->residents) add(resident.model);
            } else if(scene->standResidents) {
                for(const auto& resident:scene->standResidents->residents) add(resident.model);
            }
            if(scene->story) for(const auto& actor:scene->story->actors) add(actor.model);
            for(const auto& asset:referenceAssets_)
                if(models.contains(std::filesystem::path(asset.path).lexically_normal())) used.push_back(asset.id);
        }
        if(hasWesMesh()) used.emplace_back(wesCharacterMesh.id);
        nlohmann::json context{{"library_ids",library},{"used_ids",used}};
        if (canPlaceStationProp() && !comparison_) context["placeable_static_mounts"] = {"fixture"};
        records = context.dump();
    }
    bool refreshStaticImport(const char* path, std::string* error) {
        return !presentation_ || presentation_->refreshStaticImport(path, error);
    }
    engine::editor::EditorLandscapeInfo landscapeInfo() const {
        engine::editor::EditorLandscapeInfo info;
        info.available=canPlaceStationProp()&&!comparison_;
        if(!info.available) return info;
        const auto& terrain=layoutEditor_.draft().landscape;
        if(!terrain) {
            if(layoutEditor_.draft().authoredOnly) {
                info.columns=33;info.rows=33;info.spacing=1.f;
                info.origin[0]=-16;info.origin[1]=0;info.origin[2]=-16;
                return info;
            }
            // A small, open patch east of the existing fuel station.
            info.columns=11;info.rows=17;info.spacing=.5f;
            info.origin[0]=8.5f;info.origin[1]=.45f;info.origin[2]=-31;
            return info;
        }
        info.exists=true;info.objectId=landscapeId;info.columns=terrain->columns;info.rows=terrain->rows;info.spacing=terrain->spacing;
        const auto extrema=std::ranges::minmax_element(terrain->heights);
        const auto maximum=terrain->upperCorner();
        const auto copy=[](glm::vec3 value,float* out){out[0]=value.x;out[1]=value.y;out[2]=value.z;};
        copy(terrain->origin,info.origin);
        copy(terrain->origin+glm::vec3(0,*extrema.min,0),info.minimum);
        copy(maximum+glm::vec3(0,*extrema.max,0),info.maximum);
        return info;
    }

    const char* landscapeMaterialName() const {
        if(!layoutEditor_.available()) return nullptr;
        const auto& terrain=layoutEditor_.draft().landscape;
        if(!terrain||!terrain->hasPaintMaterial) return nullptr;
        if(terrain->paintsProjectMaterials()) {
            if(const auto* recipe=landscapeRecipe(terrain->projectPaint->recipe)) return recipe->name.c_str();
            return "Project Landscape Materials";
        }
        return terrain->surface.custom?"Custom two-layer material":"Sand and Gravel";
    }

    engine::editor::EditorLandscapeProjectMaterials landscapeProjectMaterials() const {
        engine::editor::EditorLandscapeProjectMaterials info;
        if(!layoutEditor_.available()||!presentation_) return info;
        info.catalog=landscapeSurfaceChoices_;
        const auto& terrain=layoutEditor_.draft().landscape;
        if(terrain&&terrain->projectPaint) {
            const auto& layers=terrain->projectPaint->layers;
            for(std::size_t i=0;i<std::min(info.assigned.size(),layers.size());++i)
                info.assigned[i]=layers[i].material.c_str();
        }
        return info;
    }

    engine::editor::EditorLandscapeMaterialStack landscapeMaterialStack() const {
        const auto library=landscapeProjectMaterials();
        if(!layoutEditor_.available()) return {};
        landscapeRecipeChoices_.clear();
        for(const auto& recipe:landscapeRecipes_)
            landscapeRecipeChoices_.push_back({recipe.id.c_str(),recipe.name.c_str()});
        landscapeTargets_.clear();
        const auto& terrain=layoutEditor_.draft().landscape;
        const char* recipe=nullptr;
        if(terrain&&terrain->projectPaint) {
            recipe=terrain->projectPaint->recipe.c_str();
            for(const auto& layer:terrain->projectPaint->layers)
                landscapeTargets_.push_back({layer.id.c_str(),layer.name.c_str(),layer.material.c_str(),
                    layer.blend,layer.overlay,layer.scale,layer.tint});
        }
        return {library.catalog,landscapeRecipeChoices_,landscapeTargets_,recipe};
    }

    engine::editor::EditorLandscapePaintInfo landscapePaintInfo() const {
        using Material=engine::editor::EditorLandscapePaintMaterial;
        engine::editor::EditorLandscapePaintInfo info{};
        if(!layoutEditor_.available()||!layoutEditor_.draft().landscape) return info;
        const auto& terrain=*layoutEditor_.draft().landscape;
        const auto& surface=terrain.surface;
        info.material=terrain.hasPaintMaterial?(surface.custom?Material::Custom:Material::SandAndGravel):Material::None;
        if(terrain.paintsProjectMaterials()) info.material=Material::ProjectMaterials;
        info.blend=terrain.paintsProjectMaterials()?terrain.projectPaint->layers.front().blend:surface.blend;
        info.roughness=surface.roughness;
        if(surface.custom) {
            for(std::size_t i=0;i<surface.layers.size();++i) {
                const auto& layer=surface.layers[i];
                info.layers[i]={layer.name.c_str(),layer.color,!layer.albedo.empty(),!layer.relief.empty()};
            }
        } else info.layers={{{"Sand",surface.sandRgb,false,false},{"Gravel",surface.gravelRgb,false,false}}};
        return info;
    }

    bool editLandscapePaint(const engine::editor::EditorLandscapePaintEdit& edit,std::string* error) {
        using Material=engine::editor::EditorLandscapePaintMaterial;
        using Operation=engine::editor::EditorLandscapePaintOperation;
        try {
            if(edit.operation==Operation::ImportPalette||edit.operation==Operation::ExportPalette||
                edit.operation==Operation::ImportSurface) {
                editLandscapePalette(edit);
                if(error) error->clear();
                return true;
            }
            if(!landscapeInfo().exists) throw std::runtime_error("Select an editable Landscape layer.");
            auto terrain=*layoutEditor_.draft().landscape;
            auto& surface=terrain.surface;
            const bool project=terrain.paintsProjectMaterials();
            if(edit.operation==Operation::SaveRecipe) {
                if(!project||!edit.name) throw std::runtime_error("Choose a project Landscape material to save.");
                saveLandscapeRecipe(*terrain.projectPaint,edit.name);
                if(error) error->clear();
                return true;
            }
            if(edit.operation!=Operation::Material&&edit.operation!=Operation::AssignRecipe) {
                if(!terrain.hasPaintMaterial) throw std::runtime_error("Choose a Landscape paint material first.");
                if(edit.layer>=(project?terrain.projectPaint->layers.size():surface.layers.size()))
                    throw std::runtime_error("Select an editable Landscape layer.");
            }
            auto* target=project&&edit.layer<terrain.projectPaint->layers.size()?&terrain.projectPaint->layers[edit.layer]:nullptr;
            switch(edit.operation) {
            case Operation::Material:
                if(edit.material==Material::ProjectMaterials) {
                    if(!terrain.projectPaint)
                        terrain.projectPaint=engine::scene::LandscapeProjectPaint::make(terrain.columns,terrain.rows);
                    terrain.projectPaint->active=true;
                } else {
                    if(edit.material!=Material::None&&edit.material!=Material::SandAndGravel&&edit.material!=Material::Custom)
                        throw std::runtime_error("Unknown Landscape paint material.");
                    if(terrain.projectPaint) terrain.projectPaint->active=false;
                    if(edit.material!=Material::None) surface.custom=edit.material==Material::Custom;
                }
                terrain.hasPaintMaterial=edit.material!=Material::None;
                break;
            case Operation::AssignRecipe:
                if(!edit.name) throw std::runtime_error("Choose a project Landscape material.");
                assignLandscapeRecipe(terrain,edit.name);
                break;
            case Operation::ProjectMaterial:
                if(!target||!edit.name||!presentation_)
                    throw std::runtime_error("Choose a material from the project Landscape library.");
                (void)presentation_->landscapeSurface(edit.name);
                target->material=edit.name;
                break;
            case Operation::Blend:
                if(target) target->blend=edit.blend;
                else surface.blend=edit.blend;
                break;
            case Operation::TargetScale:
                if(!target) throw std::runtime_error("Choose a project Landscape layer.");
                target->scale=edit.scale;
                break;
            case Operation::TargetOverlay:
                if(!target||edit.layer==0) throw std::runtime_error("Choose a non-base Landscape layer.");
                target->overlay=edit.overlay;
                break;
            case Operation::AddTarget: {
                if(!target) throw std::runtime_error("Choose a project Landscape material.");
                auto& paint=*terrain.projectPaint;
                if(paint.layers.size()>=engine::scene::kLandscapeTargetLimit)
                    throw std::runtime_error("This Landscape material already has 16 targets.");
                unsigned number=1;
                while(std::ranges::find(paint.layers,"layer-"+std::to_string(number),&engine::scene::LandscapeProjectLayer::id)
                    !=paint.layers.end()) ++number;
                const auto label=std::to_string(number);
                paint.layers.push_back({.id="layer-"+label,.name="Layer "+label,
                    .weights=std::vector<std::uint8_t>(static_cast<std::size_t>(paint.columns)*paint.rows)});
                break;
            }
            case Operation::RemoveTarget:
            case Operation::MoveTargetUp:
            case Operation::MoveTargetDown: {
                if(!target||edit.layer==0) throw std::runtime_error("The base Landscape layer stays first.");
                auto& layers=terrain.projectPaint->layers;
                auto it=layers.begin()+static_cast<std::ptrdiff_t>(edit.layer);
                if(edit.operation==Operation::RemoveTarget) layers.erase(it);
                else if(edit.operation==Operation::MoveTargetUp&&edit.layer>1) std::iter_swap(it,it-1);
                else if(edit.operation==Operation::MoveTargetDown&&edit.layer+1<layers.size()) std::iter_swap(it,it+1);
                break;
            }
            case Operation::Fill:
            case Operation::Clear: {
                if(project) {
                    if(!terrain.projectPaint->fill(edit.layer,edit.operation==Operation::Clear))
                        throw std::runtime_error("Assign the base and target materials before painting.");
                    break;
                }
                const bool overlay=(edit.layer==1)==(edit.operation==Operation::Fill);
                std::ranges::fill(terrain.gravel,static_cast<std::uint8_t>(overlay?255:0));
                break;
            }
            case Operation::Roughness: surface.roughness=edit.roughness;break;
            case Operation::LayerName:
            case Operation::LayerColor:
            case Operation::Albedo:
            case Operation::Relief: {
                if(target&&(edit.operation==Operation::LayerName||edit.operation==Operation::LayerColor)) {
                    if(edit.operation==Operation::LayerName) {
                        if(!edit.name) throw std::runtime_error("Enter a target layer name.");
                        target->name=edit.name;
                    } else target->tint=edit.color;
                    break;
                }
                if(project||!surface.custom) throw std::runtime_error("Choose Custom two-layer material to edit its target layers.");
                auto& layer=surface.layers[edit.layer];
                if(edit.operation==Operation::LayerName) {
                    if(!edit.name) throw std::runtime_error("Enter a target layer name.");
                    layer.name=edit.name;
                } else if(edit.operation==Operation::LayerColor) layer.color=edit.color;
                else {
                    auto& tile=edit.operation==Operation::Albedo?layer.albedo:layer.relief;
                    constexpr auto edge=engine::scene::LandscapePaintLayer::tileSize;
                    const std::size_t size=edge*edge*(edit.operation==Operation::Albedo?3:1);
                    if(!edit.pixels.empty()&&edit.pixels.size()!=size)
                        throw std::runtime_error("Invalid Landscape image tile dimensions.");
                    if(edit.pixels.empty()) tile.clear();
                    else tile.assign(edit.pixels.begin(),edit.pixels.end());
                }
                break;
            }
            default: throw std::runtime_error("Unknown Landscape paint operation.");
            }
            terrain.validate();
            return layoutEditor_.stageLandscape(std::move(terrain),error)&&saveLayoutDraft(error);
        } catch(const std::exception& failure) {
            if(error) *error=failure.what();
            return false;
        }
    }

    engine::editor::EditorLandscapePlanState landscapePlanState() const {
        auto info=landscapeInfo();
        if(!info.available) return {info,"unavailable"};
        const auto& terrain=layoutEditor_.draft().landscape;
        if(!terrain) return {info,"empty"};
        engine::assets::phrc::BinaryWriter data;
        data.i32(terrain->columns);
        data.i32(terrain->rows);
        for(const float coord:info.origin) data.f32(coord==0 ? 0.f : coord);
        data.f32(terrain->spacing);
        for(const float height:terrain->heights) data.f32(height==0 ? 0.f : height);
        data.raw(terrain->gravel.data(),terrain->gravel.size());
        if(!terrain->hasPaintMaterial) data.i32(0);
        if(terrain->surface!=engine::scene::LandscapeSurface{}) {
            for(const int channel:terrain->surface.sandRgb) data.i32(channel);
            for(const int channel:terrain->surface.gravelRgb) data.i32(channel);
            data.f32(terrain->surface.roughness);
        }
        if(terrain->surface.custom||terrain->surface.blend!=engine::scene::LandscapeBlend::Weight||
            terrain->surface.layers!=engine::scene::LandscapeSurface{}.layers) {
            const auto material=layoutEditor_.draft().json()["landscape"]["surface"].dump();
            data.raw(reinterpret_cast<const std::uint8_t*>(material.data()),material.size());
        }
        if(terrain->projectPaint) {
            const auto paint=layoutEditor_.draft().json()["landscape"]["project_paint"].dump();
            data.raw(reinterpret_cast<const std::uint8_t*>(paint.data()),paint.size());
        }
        return {info,std::format("v1-{:016x}",engine::assets::phrc::contentHash64(data.bytes()))};
    }

    bool applyLandscapePlan(const engine::editor::EditorLandscapePlan& plan,bool write,
                            engine::editor::EditorLandscapePlanState& proposed,std::string* error) {
        const auto state=landscapePlanState();
        if(!state.terrain.available||!plan.expectedRevision||state.revision!=plan.expectedRevision) {
            if(error) *error="Landscape workspace or revision changed. Inspect the active Landscape and prepare a new plan.";
            return false;
        }
        std::function<void(engine::scene::LandscapeTerrain&)> assignMaterial;
        if(plan.materialRecipe) assignMaterial=[this,id=std::string_view(plan.materialRecipe)](auto& terrain) {
            assignLandscapeRecipe(terrain,id);
        };
        if(!layoutEditor_.stageLandscapePlan(plan,error,assignMaterial)) return false;
        proposed=landscapePlanState();
        if(write) return saveLayoutDraft(error);
        layoutEditor_.cancel();
        return true;
    }

    bool createLandscape(const engine::editor::EditorLandscapeCreate& request,std::string* error) {
        try {
            if(!landscapeInfo().available||layoutEditor_.draft().landscape)
                throw std::runtime_error("Open a level with an empty Landscape slot before creating terrain.");
            if((request.heights==nullptr)!=(request.heightCount==0))
                throw std::runtime_error("The heightmap samples are missing.");
            auto terrain=engine::scene::LandscapeTerrain::make(request.columns,request.rows,glm::make_vec3(request.origin),
                request.spacing,std::span<const float>(request.heights,request.heightCount));
            return layoutEditor_.stageLandscape(std::move(terrain),error)&&saveLayoutDraft(error);
        } catch(const std::exception& exception) {
            if(error) *error=exception.what();
            return false;
        }
    }

    bool removeLandscape(std::string* error) {
        if(!landscapeInfo().exists) return false;
        return layoutEditor_.stageLandscape({},error)&&saveLayoutDraft(error);
    }

    bool landscapeStroke(const engine::editor::EditorLandscapeStroke& stroke,std::string* error) {
        using Phase=engine::editor::EditorLandscapeStrokePhase;
        if(stroke.phase==Phase::Cancel) {
            layoutEditor_.cancelLandscapeStroke();
            return true;
        }
        if(!canPlaceStationProp()||comparison_) return false;
        if(stroke.phase==Phase::End) {
            layoutEditor_.endLandscapeStroke();
            return saveLayoutDraft(error);
        }
        return layoutEditor_.previewLandscapeStroke(stroke,error);
    }

    bool meshPaintAvailable() const {
        return modelingAvailable()&&presentation_&&presentation_->outdoorAsset();
    }

    bool meshPaintStroke(const engine::editor::EditorMeshPaintStroke& stroke,std::string* error) {
        using Phase=engine::editor::EditorLandscapeStrokePhase;
        if(error) error->clear();
        meshPaintHover_.reset();
        if(stroke.phase==Phase::Cancel) {
            meshPaintDragging_=false;
            layoutEditor_.cancelMeshPaint();
            return true;
        }
        if(stroke.phase==Phase::Leave) {
            layoutEditor_.leaveMeshPaint();
            return true;
        }
        if(!meshPaintAvailable()) {
            meshPaintDragging_=false;
            layoutEditor_.cancelMeshPaint();
            return false;
        }
        if(stroke.phase==Phase::End) {
            meshPaintDragging_=false;
            layoutEditor_.endMeshPaint();
            return saveLayoutDraft(error);
        }
        const auto& brush=stroke.brush;
        if(!std::isfinite(brush.radius)||brush.radius<.05f||brush.radius>5||
           !std::isfinite(brush.opacity)||brush.opacity<.01f||brush.opacity>1) return false;
        const auto ray=layoutEditor_.viewportSegment(stroke.pixel);
        if(!ray) return false;
        auto picked=presentation_->pickMeshSurface(layoutEditor_.draft().actors,ray->first,ray->second);
        if(picked&&layoutEditor_.draft().landscape) {
            const auto terrain=layoutEditor_.draft().landscape->hit(ray->first,ray->second);
            if(terrain&&glm::distance(ray->first,*terrain)<glm::distance(ray->first,picked->hit.position)) picked.reset();
        }
        if(!picked) {
            layoutEditor_.leaveMeshPaint();
            return false;
        }
        meshPaintHover_=picked->hit;
        meshPaintRadius_=brush.radius;
        meshPaintErasing_=brush.erase;
        if(stroke.phase==Phase::Hover) return true;
        if(stroke.phase==Phase::Begin) {
            if(!brush.erase&&layoutEditor_.draft().meshPaint.size()>=engine::scene::kMeshPaintMaximumStamps) {
                if(error) *error="This scene has 512 mesh paint dabs. Erase some paint to make room.";
                return false;
            }
            if(!layoutEditor_.beginMeshPaint(error)) return false;
            meshPaintDragging_=true;
        }
        if(meshPaintDragging_) layoutEditor_.paintMesh(engine::render::gltf::scene::makePaintStamp(
            picked->hit,picked->placement,std::move(picked->target),std::move(picked->source),
            brush.radius,brush.opacity,brush.pigment),brush.erase);
        return meshPaintDragging_;
    }

    bool modelingAvailable() const {
        return canEditPlayerStart()&&!session_->indoors();
    }

    bool modelingStroke(const engine::editor::EditorModelingStroke& stroke,std::string* created,std::string* error) {
        using Phase=engine::editor::EditorLandscapeStrokePhase;
        if(stroke.phase==Phase::Cancel||stroke.phase==Phase::Leave) {
            layoutEditor_.clearModeling(stroke.phase==Phase::Cancel);
            return true;
        }
        if(!modelingAvailable()) {
            layoutEditor_.clearModeling(true);
            return false;
        }
        if(stroke.phase==Phase::End)
            return layoutEditor_.finishModeling(created,error)&&saveLayoutDraft(error);
        return layoutEditor_.previewModeling(stroke,error);
    }

    engine::editor::EditorFoliageInfo foliageInfo() const {
        foliageTypes_.clear();
        if(!canPlaceStationProp()||comparison_||!session_||!session_->encounterScene()||
           session_->encounterScene()->story||session_->indoors()) return {};
        using namespace cyberpunk::field;
        const auto append=[&](StationPropKind kind,const char* name) {
            const auto count=std::ranges::count_if(layoutEditor_.draft().props,
                [kind](const auto& prop) { return prop.foliage&&prop.propKind==kind; });
            foliageTypes_.push_back({stationPropAssetId(kind),name,static_cast<std::size_t>(count)});
        };
        if(scrubSource()) append(StationPropKind::DesertScrub,"Desert Scrub");
        if(presentation_&&presentation_->stationAssetPart(stationDesertStoneAssetId))
            append(StationPropKind::DesertStone,"Desert Stone");
        return {foliageTypes_,!foliageTypes_.empty()};
    }

    bool foliageStroke(const engine::editor::EditorFoliageStroke& stroke,std::string* error) {
        using Phase=engine::editor::EditorLandscapeStrokePhase;
        if(stroke.phase==Phase::Cancel) {
            layoutEditor_.cancelFoliageStroke();
            return true;
        }
        if(stroke.phase==Phase::Leave)
            return layoutEditor_.previewFoliageStroke(stroke,{},error);
        const auto info=foliageInfo();
        if(!info.available) {
            layoutEditor_.cancelFoliageStroke();
            return false;
        }
        if(stroke.phase==Phase::End) {
            layoutEditor_.endFoliageStroke();
            return saveLayoutDraft(error);
        }
        if(!std::ranges::all_of(stroke.brush.assets,[&](const auto& id) {
            return std::ranges::any_of(info.types,[&](const auto& entry) { return id==entry.assetId; });
        })) return false;
        return layoutEditor_.previewFoliageStroke(stroke,session_->encounterScene()->collisionBoxes,error);
    }

    engine::editor::EditorPlaceActorCatalog placeActorCatalog() const {
        placeActorEntries_.clear();
        if(!canPlaceStationProp()) return {};
        constexpr auto all=engine::editor::kEditorPlaceActorAllClasses;
        for(const auto& preset:cyberpunk::field::stationActorPresets()) {
            if(std::holds_alternative<cyberpunk::field::StationWeather>(preset.settings)) continue;
            const auto* components=std::get_if<engine::scene::ActorComponents>(&preset.settings);
            const char* group="Basic";
            if(std::holds_alternative<cyberpunk::field::StationCamera>(preset.settings)||
                std::string_view(preset.folder).starts_with("Cinematics/")) group="Cinematics";
            else if(std::holds_alternative<cyberpunk::field::StationAreaLight>(preset.settings)) group="Lights";
            else if(components) {
                if(components->mesh) group=engine::scene::isPrimitiveMesh(*components->mesh)?"Shapes":all;
                else if(components->pointLight||components->directionalLight||components->skyLight) group="Lights";
                else if(components->fog) group="Visual Effects";
                else if(components->trigger||components->environment) group="Volumes";
                else if(components->emitter) group=components->emitter->effect.empty()?all:"Visual Effects";
            }
            if(components&&components->character) {
                const std::string_view id=preset.id;
                if((id=="actors/pawn"&&layoutEditor_.draft().authoredOnly)||
                    (id=="actors/wes-pawn"&&!layoutEditor_.draft().authoredOnly)) continue;
                const bool wes=components->character->model=="wes";
                if(!presentation_||(wes?!presentation_->wesAsset():!presentation_->willieAsset())) continue;
                if(std::string_view(preset.id)=="actors/wes-character"||std::string_view(preset.id)=="actors/willie-character")
                    group=all;
            }
            placeActorEntries_.push_back({preset.id,preset.name,group});
            if(components&&((components->pointLight&&!components->pointLight->cone)||
                (components->trigger&&!components->mesh&&components->trigger->action=="event")))
                placeActorEntries_.push_back({preset.id,preset.name,"Basic"});
            if(components&&components->trigger&&components->trigger->action=="camera")
                placeActorEntries_.push_back({preset.id,preset.name,"Cinematics"});
            if(components&&components->fog) placeActorEntries_.push_back({preset.id,preset.name,"Volumes"});
            if(components&&components->environment&&components->environment->mode==engine::scene::EnvironmentVolumeMode::Exposure)
                placeActorEntries_.push_back({preset.id,preset.name,"Visual Effects"});
        }
        for(const auto& prefab:actorPrefabs_)
            placeActorEntries_.push_back({prefab.id.c_str(),prefab.name.c_str(),all});
        return {placeActorEntries_.data(),placeActorEntries_.size()};
    }
    std::size_t assetCount() const noexcept override {
        const auto parts=editorStationAssembly();
        const auto presets=cyberpunk::field::stationActorPresets();
        const auto weather=std::ranges::count_if(presets,[](const auto& item) {
            return std::holds_alternative<cyberpunk::field::StationWeather>(item.settings);
        });
        return cyberpunk::editor::battlePreviewAssets().size()+soundAssets_.size()+referenceAssets_.size()+std::size_t(scrubSource()!=nullptr)
            +std::size_t(hasWesMesh())
            +std::size_t(canPlaceStationProp())
            +(canPlaceStationProp()?static_cast<std::size_t>(weather)+actorPrefabs_.size():0)
            +stationSurfaces_.size()+std::size_t(hasStationEnvironment())+static_cast<std::size_t>(std::ranges::count_if(parts,[this](const auto& part) {
                return presentation_->stationAssetPart(part.assetId)==&part;
            }));
    }
    engine::editor::EditorProjectAsset asset(std::size_t index) const noexcept override {
        const auto previewCount=cyberpunk::editor::battlePreviewAssets().size();
        if(index<previewCount) return assetPreview_.asset(index);
        index-=previewCount;
        if(hasWesMesh()&&index--==0) return {wesCharacterMesh.id,wesCharacterMesh.name,"Skeletal Mesh",
            wesCharacterMesh.category,presentation_->wesAsset()->sourcePath.c_str(),wesCharacterMesh.description,true,false};
        if(canPlaceStationProp()) {
            if(index<actorPrefabs_.size()) {
                const auto& prefab=actorPrefabs_[index];
                return {prefab.id.c_str(),prefab.name.c_str(),"Actor Prefab",
                    prefab.category.c_str(),prefab.path.c_str(),"Place an instance with these prefab defaults.",false,true};
            }
            index-=actorPrefabs_.size();
            for(const auto& preset:cyberpunk::field::stationActorPresets()) {
                if(!std::holds_alternative<cyberpunk::field::StationWeather>(preset.settings)) continue;
                if(index--==0)
                    return {preset.id,preset.name,"Weather Preset",preset.folder,preset.id,
                        "Apply starting weather and time to the World Environment actor.",false,true};
            }
        }
        if (index < soundAssets_.size()) {
            const auto& sound = soundAssets_[index];
            return {sound.id.c_str(), sound.name.c_str(), "Sound Effect", sound.folder, sound.path.c_str(),
                sound.description, true, false};
        }
        index-=soundAssets_.size();
        if(index<referenceAssets_.size()) {
            const auto& entry=referenceAssets_[index];
            return {entry.id.c_str(),entry.name.c_str(),entry.type,entry.folder,entry.path.c_str(),
                entry.description,true,false};
        }
        index-=referenceAssets_.size();
        if(const auto* source=scrubSource()) {
            if(index--==0) return {stationScrub.id,stationScrub.name,"Static Mesh",stationScrub.category,
                source,stationScrub.description,true,true};
        }
        if(index==0 && canPlaceStationProp()) return {.id=stationMarkerAssetId,.displayName="Station Marker Post",
            .typeName="Prop",.category="Environment/Outskirt Stand",.path="config/scenes/outskirt_station_layout.json",
            .description="Place a decorative marker near the field approach, then move it in Scene.",.sceneInstantiable=true};
        if(index==1 && hasStationEnvironment()) return {stationEnvironment.id,stationEnvironment.name,"Environment",
            stationEnvironment.category,presentation_->outdoorAsset()->sourcePath.c_str(),stationEnvironment.description,true,false};
        if(index>=2&&hasStationEnvironment()) {
            index-=2;
            for(const auto& part:editorStationAssembly()) {
                if(presentation_->stationAssetPart(part.assetId)!=&part) continue;
                if(index--==0) {
                    const auto entry=stationPartAsset(part);
                    return {entry.id,entry.name,"Static Mesh",entry.category,presentation_->outdoorAsset()->sourcePath.c_str(),
                        entry.description,true,true};
                }
            }
            if(index<stationSurfaces_.size()) {
                const auto& surface=stationSurfaces_[index];
                return {surface.id.c_str(),surface.name.c_str(),surface.texture?"Texture":"Material",
                    surface.folder.c_str(),
                    presentation_->outdoorAsset()->sourcePath.c_str(),surface.detail.c_str(),false,false};
            }
        }
        return {};
    }
    bool instantiateAsset(const char* id,std::string* created,std::string* error) override {
        return placeStationProp(id,std::nullopt,created,error);
    }
    bool dropAsset(const char* id,const engine::editor::EditorSceneAssetDrop* drop,std::string* created,std::string* error) {
        if(id&&drop) if(const auto* preset=cyberpunk::field::stationActorPreset(id);
            preset&&std::holds_alternative<cyberpunk::field::StationWeather>(preset->settings))
            return placeStationProp(id,std::nullopt,created,error);
        if(id&&drop&&presentation_&&canPlaceStationProp()&&!comparison_&&cyberpunk::field::isStationImport(id)) {
            const auto& layout=layoutEditor_.draft();
            if(const auto ray=layoutEditor_.viewportSegment(*drop)) {
                const auto [from,to]=*ray;
                const auto picked=presentation_->pickMeshSurface(layout.actors,from,to);
                const auto terrain=layout.landscape?layout.landscape->hit(from,to):std::nullopt;
                if(picked||terrain) {
                    if(created) created->clear();
                    const auto at=cyberpunk::field::presentation::stationMeshLanding(from,picked?&picked->hit:nullptr,terrain);
                    if(at) return placeStationImport(id,*at,created,error);
                    if(error) *error="Drop the mesh on a level surface. Aim at the top of the shelf or floor.";
                    return false;
                }
            }
        }
        const auto position=drop?layoutEditor_.dropPosition(*drop):std::nullopt;
        if(!position) {
            if(created) created->clear();
            if(error) *error="Drop the asset on visible station ground.";
            return false;
        }
        return placeStationProp(id,position,created,error);
    }
    bool selectAssetPreview(const char* id,const char*,std::string* error) override {
        const std::string_view asset=id?id:"";
        if (const auto entry = std::ranges::find(soundAssets_, asset, &SoundAsset::id); entry != soundAssets_.end()) {
            engine::assets::ResourceBankScope preparation(assetBank_);
            return assetPreview_.selectSound(entry->id.c_str(), entry->description, entry->path, error);
        }
        if(const auto entry=std::ranges::find(referenceAssets_,asset,&ReferenceAsset::id);entry!=referenceAssets_.end()) {
            engine::assets::ResourceBankScope preparation(assetBank_);
            return assetPreview_.selectSceneFile(entry->preview(),entry->path,entry->clip,error);
        }
        if(asset==wesCharacterMesh.id&&hasWesMesh())
            return assetPreview_.selectScene(wesCharacterMesh,presentation_->wesAsset(),{},error);
        if(asset==stationScrub.id&&scrubSource()) {
            return assetPreview_.selectScene(stationScrub,presentation_->scrubPreview(),{},error);
        }
        if(asset==stationEnvironmentAssetId && hasStationEnvironment()) {
            // Frame the authored station buildings and forecourt inside the larger terrain export.
            const cyberpunk::editor::ScenePreviewBounds stationBounds{{4,1,-8},24};
            return assetPreview_.selectScene(stationEnvironment,presentation_->outdoorAsset(),
                presentation_->outdoorBackdropNodes(),error,stationBounds);
        }
        if(hasStationEnvironment()) {
            if(const auto* part=presentation_->stationAssetPart(asset)) {
                std::optional<cyberpunk::editor::ScenePreviewBounds> framing;
                if(const auto bounds=localTerrainBounds(*part)) {
                    framing=cyberpunk::editor::ScenePreviewBounds{(bounds->first+bounds->second)*.5f,
                        glm::length(bounds->second-bounds->first)*.5f};
                }
                return assetPreview_.selectScene(stationPartAsset(*part),presentation_->outdoorAsset(),part->excludedNodes,error,framing);
            }
        }
        return assetPreview_.select(asset,error);
    }
    engine::editor::EditorProjectAssetPreviewInfo assetPreviewInfo() const noexcept override { return assetPreview_.info(); }
    engine::editor::EditorAssetPreviewSoundInfo assetPreviewSound(engine::editor::EditorAssetPreviewSoundAction action) {
        if (action == engine::editor::EditorAssetPreviewSoundAction::Enable) {
            engine::assets::ResourceBankScope preparation(assetBank_);
            return assetPreview_.sound(action);
        }
        return assetPreview_.sound(action);
    }
    bool describeAssetParts(std::string_view id,std::string& records) const {
        if(id==wesCharacterMesh.id&&hasWesMesh()) {
            records=cyberpunk::editor::describeModelParts(*presentation_->wesAsset(),{});
            return true;
        }
        if(hasStationEnvironment()) {
            if(id==stationEnvironmentAssetId) {
                records=cyberpunk::editor::describeModelParts(*presentation_->outdoorAsset(),presentation_->outdoorBackdropNodes(),true);
                return true;
            }
            if(const auto* part=presentation_->stationAssetPart(id)) {
                records=cyberpunk::editor::describeModelParts(*presentation_->outdoorAsset(),part->excludedNodes,true);
                return true;
            }
        }
        if(const auto* model=assetPreview_.inspectedModel(id)) {
            records=cyberpunk::editor::describeModelParts(*model,{});
            return true;
        }
        return false;
    }
    engine::editor::EditorAssetPartImage assetPartImage(std::string_view id,std::string_view key) const {
        if(id==wesCharacterMesh.id&&hasWesMesh()) return cyberpunk::editor::modelPartImage(*presentation_->wesAsset(),key);
        if(hasStationEnvironment()) {
            if(id==stationEnvironmentAssetId||presentation_->stationAssetPart(id)) {
                return cyberpunk::editor::modelPartImage(*presentation_->outdoorAsset(),key);
            }
            if(key.empty()) {
                const auto surface=std::ranges::find(stationSurfaces_,id,&cyberpunk::editor::StationSurfaceAsset::id);
                if(surface!=stationSurfaces_.end()) {
                    return cyberpunk::editor::modelPartImage(*presentation_->outdoorAsset(),surface->imageKey);
                }
            }
        }
        const auto* model=assetPreview_.inspectedModel(id);
        return model?cyberpunk::editor::modelPartImage(*model,key):engine::editor::EditorAssetPartImage{};
    }
    engine::editor::EditorProjectAssetAnimation assetPreviewAnimation(std::size_t index) const noexcept override {
        return assetPreview_.animation(index);
    }
    void setAssetPreviewOptions(const engine::editor::EditorProjectAssetPreviewOptions& options) override { assetPreview_.setOptions(options); }
    void updateAssetPreview(float seconds) override { assetPreview_.update(seconds); }
    void renderAssetPreview(const engine::editor::EditorProjectRenderContext& context) override { assetPreview_.render(context); }
    void resetGamePreview() override {
        resetPreviewControls();
        worldEnvironment_->reset();
        if(!comparison_) if(const auto* weather=cyberpunk::field::stationWeather(layoutEditor_.draft().actors))
            cyberpunk::environment::applyStationWeather(*worldEnvironment_,*weather);
        weatherAudio_->reset();
        if (encounter_) encounter_->resetPreview();
        else session_->reset();
    }
    void fixedUpdateGamePreview(float dt) override {
        if(graphicsMenu_.isOpen()){weatherAudio_->suspend();return;}
        if(std::abs(dt-cyberpunk::field::fixedDelta)>.00001f)throw std::runtime_error("Fixture requires 60 Hz ticks");
        const float shelter=session_ && session_->indoors()?1.f: battle()?battle()->weatherShelter():
            presentation_ && session_?presentation_->weatherShelter(session_->cameraPose().position):0.f;
        const auto stormWind=worldEnvironment_->windMetresPerSecond();
        const glm::vec3 acousticWind(stormWind[0],0,stormWind[1]);
        const auto acousticFrame=battle()?battle()->weatherAudioFrame(acousticWind):
            presentation_ && session_?presentation_->weatherAudioFrame(session_->cameraPose(),session_->indoors(),acousticWind):cyberpunk::environment::WeatherAudioFrame{};
        worldEnvironment_->setWeatherObserver({acousticFrame.position.x,acousticFrame.position.y,acousticFrame.position.z},
            acousticFrame.indoors,cyberpunk::settings::graphicsSettings().particleLighting);
        constexpr auto tickSeconds = cyberpunk::field::fixedDeltaSeconds;
        worldEnvironment_->advance(tickSeconds,environmentActive_);
        weatherAudio_->advance(tickSeconds,worldEnvironment_->snapshot(),shelter,environmentActive_,worldEnvironment_->rainSnapshot().profile.audio,acousticFrame);
        if (walkthrough_) {
            session_->tick();
            session_->takeEncounterRequest();
        } else if (encounter_) {
            if (encounter_->tick(battleViewport_)) {
                presentation_->invalidateMotionHistory();
                cameraUpdateTime_={};
                gameTimeReset_=true;
            }
        } else session_->tick();
    }
    bool consumeGamePreviewTimeReset() override {
        const bool reset = gameTimeReset_;
        gameTimeReset_ = false;
        return reset;
    }
    void renderGamePreview(const engine::editor::EditorProjectRenderContext& c) override {
        engine::assets::ResourceBankScope assetContext(assetBank_);
        cyberpunk::battle::presentation::BattlePerformance frameTrace("host-render", frames_+1);
        if(!c.renderer)return;
        ++frames_;
        c.renderer->beginWorldSceneColorPass(c.surfaceWidth,c.surfaceHeight);
        if (automation_ && !battle() && frames_ < std::stoi(env::get("PHLOSION_EXPLORATION_CAPTURE_DRAW_FROM").value_or("0"))) {
            c.renderer->endWorldSceneColorPass(); return;
        }
        const auto environment = worldEnvironment_->snapshot(c.fixedUpdateRemainderSeconds,environmentActive_);
        const auto rain = worldEnvironment_->rainSnapshot(c.fixedUpdateRemainderSeconds,environmentActive_);
        if(!walkthrough_ && encounter_ && encounter_->prewarmView(*c.renderer,c.surfaceWidth,c.surfaceHeight,environment,rain)) {
            c.renderer->endWorldSceneColorPass();
            c.renderer->beginWorldSceneColorPass(c.surfaceWidth,c.surfaceHeight);
            c.renderer->endWorldSceneColorPass();
            gameTimeReset_=true;
            return; // Keep preparation on its own loading frame.
        }
        if(battle() && presentation_ && battle()->needsSceneSnapshot()) {
            // Keep the outgoing snapshot on the ordinary shared-surface renderer.
            presentation_->draw(*c.renderer,*session_,c.surfaceWidth,c.surfaceHeight,environment,rain);
            battle()->seedSceneSnapshot(*c.renderer);
            gameTimeReset_=true;
            return; // The next frame starts playback from this completed snapshot.
        }
        if(battle())battle()->draw(*c.renderer,encounter_->ticks(),c.surfaceWidth,c.surfaceHeight,true,
            c.fixedUpdateRemainderSeconds,environment,rain);
        else presentation_->draw(*c.renderer,*session_,c.surfaceWidth,c.surfaceHeight,environment,rain);
        if(!battle())session_->drawFieldMenuWorld(*c.renderer,c.surfaceWidth,c.surfaceHeight);
        if(battle())battle()->finishScenePass(*c.renderer,encounter_->ticks());
        else c.renderer->endWorldSceneColorPass();
        if (traceBattleClock_ && battle() && frames_ <= 120) {
            const auto state = battle()->state(encounter_->ticks(), {0,0,c.surfaceWidth,c.surfaceHeight});
            std::cout << "[BattleStartup] " << nlohmann::json{
                {"frame",frames_}, {"tick",encounter_->ticks()}, {"encounters",encounter_->count()},
                {"mode",state["camera_mode"]}, {"subject",state["camera_subject"]},
                {"random",state["move_camera_random"]}, {"load_ms",encounter_->activationMilliseconds()}}.dump() << '\n';
        }
        if(battle())battle()->drawOverlay(*c.renderer,c.surfaceWidth,c.surfaceHeight);
        else session_->drawFieldOverlay(*c.renderer,c.surfaceWidth,c.surfaceHeight);
        if(graphicsControls()&&!comparison_&&!graphicsMenu_.isOpen())weatherControls_.draw(*c.renderer,c.surfaceWidth,c.surfaceHeight,*worldEnvironment_);
        if(graphicsControls()&&!weatherControls_.isOpen()){graphicsMenu_.setBattleMode(battle()!=nullptr);graphicsMenu_.draw(*c.renderer,c.surfaceWidth,c.surfaceHeight);}
        if (comparison_) rainControls_.draw(*c.renderer,c.surfaceWidth,c.surfaceHeight,*worldEnvironment_,comparisonSource_);
        traceLocation(*c.renderer);
        cyberpunk::environment::traceEnvironment(*worldEnvironment_,*c.renderer,frames_,environmentActive_,
            battle() ? "battle" : session_ && session_->indoors() ? "interior" : "field",weatherAudio_.get());
        const int capture=std::stoi(env::get("PHLOSION_BACKEND_SCREENSHOT_FRAME").value_or("160"));
        if(frames_==capture) {
            if(!walkthrough_&&encounterMode_&&encounter_)cyberpunk::field::presentation::writeEncounterHandshake(env::get("PHLOSION_EXPLORATION_HANDSHAKE").value_or(""),"editor",
                env::get("PHLOSION_EXPLORATION_API").value_or(c.renderer->backendId()),*session_,*presentation_,
                battle(),encounter_->ticks(),encounter_->count(),encounter_->lastOutcome(),*c.renderer,c.surfaceWidth,c.surfaceHeight,frames_,battleViewport_,weatherAudio_->state());
            else if(battle())cyberpunk::battle::presentation::writeBattleHandshake(env::get("PHLOSION_EXPLORATION_HANDSHAKE").value_or(""),"editor",
                env::get("PHLOSION_EXPLORATION_API").value_or(c.renderer->backendId()),*battle(),*c.renderer,encounter_->ticks(),c.surfaceWidth,c.surfaceHeight,frames_,battleViewport_,weatherAudio_->state());
            else cyberpunk::field::presentation::writeHandshake(env::get("PHLOSION_EXPLORATION_HANDSHAKE").value_or(""),"editor",
                env::get("PHLOSION_EXPLORATION_API").value_or(c.renderer->backendId()),*session_,*presentation_,*c.renderer,c.surfaceWidth,c.surfaceHeight,frames_,weatherAudio_->state());
        }
    }
    void begin(const engine::editor::EditorSdlGameInputContext& host){
        graphicsMenu_.setBattleMode(battle()!=nullptr);weatherControls_.setBattleMode(battle()!=nullptr);
        const auto active=graphicsMenu_.inputContext(host);
        const auto c=weatherControls_.inputContext(active);
        if (comparison_) rainControls_.begin(c);
        environmentActive_=engine::editor::gameInputEnabled(active);
        if(!environmentActive_ && weatherAudio_)weatherAudio_->suspend();
        if(battle()){
            battle()->beginMenuInput(c);
            battleViewport_={c.viewport.x,c.viewport.y,c.viewport.width,c.viewport.height};
            battle()->setNavigationEnabled(battleNavigationEnabled(c) &&
                (!battle()->usesRules() || engine::editor::gameInputEnabled(c)));
        }
        else session_->begin(c);
    }
    void event(const engine::editor::EditorSdlGameInputContext& host,const SDL_Event& e){
        if(graphicsControls()&&!comparison_&&!graphicsMenu_.isOpen()&&weatherControls_.event(*worldEnvironment_,host,e))return;
        if((graphicsControls()&&graphicsMenu_.event(host,e))||graphicsMenu_.isOpen()) {
            if(graphicsMenu_.isOpen())weatherControls_.close();
            return;
        }
        const auto c=graphicsMenu_.inputContext(host);
        if(weatherControls_.isOpen())return;
        if (comparison_ && rainControls_.event(*worldEnvironment_,c,e)) return;
        if(cyberpunk::environment::environmentEvent(*worldEnvironment_,c,e))return;
        if(session_ && !battle()){session_->event(c,e);return;}
        if(!battle())return;
        battle()->menuInputEvent(c,e);
        battle()->setNavigationEnabled(battleNavigationEnabled(c) &&
            (!battle()->usesRules() || engine::editor::gameInputEnabled(c)));
        const bool inside = e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP
            ? engine::editor::gamePointerInside(c,e.button.x,e.button.y)
            : e.type == SDL_MOUSEMOTION
                ? engine::editor::gamePointerInside(c,e.motion.x,e.motion.y)
                : c.viewportHovered;
        battle()->navigationEvent(e,c.windowId,inside);
        if(battleNavigationEnabled(c)&&(!battle()->usesRules()||engine::editor::gameInputEnabled(c))&&
           e.type==SDL_KEYDOWN&&e.key.repeat==0&&
           e.key.keysym.sym==SDLK_r){
            gameTimeReset_=true;
            if(battle()->usesRules()){encounter_->restartBattle();cameraUpdateTime_={};}
            else resetGamePreview();
            return;
        }
        if(!engine::editor::gameInputEnabled(c))return;
        if(battle()->usesRules()) return;
        if(e.type==SDL_KEYDOWN&&e.key.repeat==0){
            if(e.key.keysym.sym==SDLK_ESCAPE)battle()->cancel();
            if(e.key.keysym.sym==SDLK_SPACE)battle()->skip();
        }
        if(e.type==SDL_CONTROLLERBUTTONDOWN){
            if(e.cbutton.button==SDL_CONTROLLER_BUTTON_B)battle()->cancel();
            if(e.cbutton.button==SDL_CONTROLLER_BUTTON_A)battle()->skip();
        }
    }
    void end(const engine::editor::EditorSdlGameInputContext& host){
        const auto active=graphicsMenu_.inputContext(host);
        const auto c=weatherControls_.inputContext(active);
        environmentActive_=engine::editor::gameInputEnabled(active);
        if(session_ && !battle())session_->end(c);
        if(battle())battle()->endMenuInput(c);
        if(battle())battle()->setNavigationEnabled(battleNavigationEnabled(c) &&
            (!battle()->usesRules() || engine::editor::gameInputEnabled(c)));
    }
private:
    void drawMeshPaintCursor(IRenderBackend& renderer,const glm::mat4& vp,int width,int height) {
        if(!meshPaintHover_) return;
        const auto center=meshPaintHover_->position+meshPaintHover_->normal*.015f;
        const auto normal=meshPaintHover_->normal;
        const auto up=std::abs(normal.y)<.9f?glm::vec3(0,1,0):glm::vec3(0,0,1);
        const auto u=glm::normalize(glm::cross(up,normal)),v=glm::cross(normal,u);
        constexpr int sides=40;
        std::array<IRenderBackend::WorldMeshVertex,2*sides> vertices{};
        std::array<std::uint32_t,12*sides> indices{};
        const auto color=meshPaintErasing_?glm::vec3(1,.42f,.25f):glm::vec3(.55f,.92f,1);
        for(int i=0;i<sides;++i) {
            const auto angle=6.2831853f*i/sides;
            const auto ray=std::cos(angle)*u+std::sin(angle)*v;
            const auto thickness=std::clamp(meshPaintRadius_*.045f,.003f,.03f);
            for(int j=0;j<2;++j) {
                const auto p=center+(meshPaintRadius_+(j?thickness:-thickness))*ray;
                vertices[2*i+j]={p.x,p.y,p.z,0,0,color.r,color.g,color.b,.9f};
            }
            const auto a=static_cast<std::uint32_t>(2*i),b=static_cast<std::uint32_t>(2*((i+1)%sides));
            const std::array face{a,b,b+1,a,b+1,a+1,b+1,b,a,a+1,b+1,a};
            std::ranges::copy(face,indices.begin()+12*i);
        }
        IRenderBackend::WorldTextureData material;
        material.materialMode=255;
        material.alphaMode=2;
        material.depthTestEnabled=0;
        renderer.drawWorldIndexedMeshTextured(vertices.data(),vertices.size(),indices.data(),indices.size(),
            &material,glm::value_ptr(vp),width,height);
    }

    bool canPlaceStationProp() const noexcept { return detailedStation(activeScene_) && layoutEditor_.available(); }
    bool hasWesMesh() const noexcept { return presentation_&&presentation_->wesAsset(); }
    bool canEditPlayerStart() const noexcept {
        const auto* scene=session_?session_->encounterScene():nullptr;
        return canPlaceStationProp()&&!comparison_&&scene&&scene->layout&&!scene->story;
    }
    const cyberpunk::field::StationActor* stationWeatherEditorActor() const {
        if(!canPlaceStationProp()||comparison_) return nullptr;
        const auto& actors=layoutEditor_.draft().actors;
        const auto weather=std::ranges::find_if(actors,[](const auto& actor) {
            return actor.enabled&&std::holds_alternative<cyberpunk::field::StationWeather>(actor.settings);
        });
        return weather==actors.end()?nullptr:&*weather;
    }
    bool hasStationEnvironment() const noexcept { return canPlaceStationProp() && presentation_ && presentation_->outdoorAsset(); }
    const char* scrubSource() const noexcept { return hasStationEnvironment()?presentation_->scrubSource():nullptr; }
    bool canDressForecourt() const noexcept {
        return canPlaceStationProp()&&!layoutEditor_.draft().authoredOnly&&scrubSource()&&presentation_->stationAssetPart(cyberpunk::field::stationDesertStoneAssetId);
    }
    bool previewForecourt(std::span<const engine::editor::EditorProjectCommandValue> values,
                          engine::editor::EditorProjectCommandResult& result,std::string* error) {
        auto fields=dressingInputs_;
        for(auto& field:fields) {
            const auto input=std::ranges::find_if(values,[&](const auto& value) {
                return value.id&&std::string_view(value.id)==field.id;
            });
            if(input==values.end()) continue;
            const float value=input->floatValue;
            if(!std::isfinite(value)||value<field.minimumFloat||value>field.maximumFloat) {
                if(error) *error=std::string(field.displayName)+" is out of range.";
                return false;
            }
            field.defaultFloat=value;
        }
        const cyberpunk::editor::ForecourtDressing settings{
            {fields[0].defaultFloat,fields[1].defaultFloat},{fields[2].defaultFloat,fields[3].defaultFloat},
            static_cast<unsigned>(std::lround(fields[4].defaultFloat)),
            static_cast<unsigned>(std::lround(fields[5].defaultFloat))};
        if(!layoutEditor_.previewDressing(settings,session_->encounterScene()->collisionBoxes,error)) return false;
        dressingInputs_=fields;
        const auto placed=layoutEditor_.dressingPreviewCount();
        commandStatus_="Previewing "+std::to_string(placed)+" of "+std::to_string(settings.count)+
            " forecourt props. Apply or cancel in Project Tools.";
        result={.status=commandStatus_.c_str(),.sceneChanged=true};
        return true;
    }
    std::span<const cyberpunk::field::presentation::StationAssemblyPart> editorStationAssembly() const noexcept {
        return hasStationEnvironment()?presentation_->stationAssembly():std::span<const cyberpunk::field::presentation::StationAssemblyPart>{};
    }

    struct SavedActorPrefab {
        std::string id,name,path,category;
        std::vector<cyberpunk::field::StationActor> actors;
    };
    void loadActorPrefabs() {
        actorPrefabs_.clear();
        const auto folder=projectRoot_/"config/actor-prefabs";
        if(projectRoot_.empty()||!std::filesystem::is_directory(folder)) return;
        for(const auto& entry:std::filesystem::directory_iterator(folder)) {
            const auto name=entry.path().filename().string();
            if(!entry.is_regular_file()||!name.ends_with(".actor.json")) continue;
            try {
                std::ifstream file(entry.path(),std::ios::binary);
                const auto data=nlohmann::json::parse(file);
                if(data.at("schema")!="phlosion.actor-prefab/v1") throw std::runtime_error("Unknown actor prefab schema");
                auto id="prefab/"+name.substr(0,name.size()-11);
                if(!engine::scene::actorReference(id)) throw std::runtime_error("Invalid portable prefab name");
                SavedActorPrefab prefab{std::move(id),data.at("name").get<std::string>(),entry.path().string(),
                    data.value("category","Prefabs"),{}};
                const auto& actors=data.at("actors");
                if(!actors.is_array()||actors.empty()||actors.size()>24) throw std::runtime_error("Invalid actor prefab size");
                for(const auto& item:actors) {
                    const auto offset=item.at("offset").get<std::array<float,3>>();
                    prefab.actors.push_back({item.at("id").get<std::string>(),item.at("name").get<std::string>(),
                        "",prefab.id,{offset[0],offset[1],offset[2]},true,
                        engine::scene::decodeActorComponents(item.at("components"))});
                }
                actorPrefabs_.push_back(std::move(prefab));
            } catch(const std::exception& error) {
                std::cerr<<"[Cyberpunk Editor] Actor prefab "<<name<<": "<<error.what()<<'\n';
            }
        }
        std::ranges::sort(actorPrefabs_,{},&SavedActorPrefab::id);
    }

    bool placeStationImport(const char* id, glm::vec3 at, std::string* created, std::string* error) {
        const std::string_view asset=id;
        cyberpunk::field::presentation::ExplorationPresentation::StationImports ready;
        auto& model=ready[id];
        if (!cyberpunk::field::presentation::loadStationImport(projectRoot_, asset, model, error)) return false;
        const auto half = glm::clamp((model.maximum - model.minimum) * .5f, glm::vec3(.01f), glm::vec3(30.f));
        const auto name = std::filesystem::path(asset).stem().string();
        engine::scene::ActorComponents components;
        components.mesh = engine::scene::StaticMesh{std::string(asset), half, 0, 1, false};
        const cyberpunk::field::StationActorPreset preset{id, name.c_str(), "Actors/Placed Meshes", at, std::move(components)};
        std::string placed;
        if (!layoutEditor_.stageActor(preset, std::nullopt, &placed, error)) return false;
        const auto* scene=session_?session_->encounterScene():nullptr;
        if (presentation_ && scene && scene->layout && layoutEditor_.savesTo(scene->layoutPath) &&
            layoutEditor_.onlyActorsChanged() && layoutEditor_.canReuseStaticMeshes(scene->layout->actors,asset)) {
            if (!saveStaticGeometryDraft(error)) return false;
            presentation_->adoptStaticImports(std::move(ready));
        } else if (!saveLayoutDraft(error)) return false;
        if (created) *created = std::move(placed);
        return true;
    }

    bool placeStationProp(const char* id,std::optional<glm::vec2> position,std::string* created,std::string* error) {
        if(created) created->clear();
        const std::string_view asset=id?id:"";
        if(const auto saved=std::ranges::find(actorPrefabs_,asset,&SavedActorPrefab::id);canPlaceStationProp()&&saved!=actorPrefabs_.end()) {
            return layoutEditor_.stageActorPrefab(saved->id,saved->actors,position,created,error)&&saveLayoutDraft(error);
        }
        if(canPlaceStationProp()) if(const auto* preset=cyberpunk::field::stationActorPreset(asset)) {
            std::string placed;
            if(!layoutEditor_.stageActor(*preset,position,&placed,error)||!saveLayoutDraft(error)) return false;
            if(created) *created=std::move(placed);
            return true;
        }
        if (canPlaceStationProp() && !comparison_ && cyberpunk::field::isStationImport(asset)) {
            auto at = layoutEditor_.draft().authoredOnly ? glm::vec3(0) : glm::vec3(-4, 0, -16);
            if (position) at = {position->x, 0, position->y};
            return placeStationImport(id, at, created, error);
        }
        const auto kind=cyberpunk::field::stationMeshPropKind(asset);
        if(!kind&&canPlaceStationProp()&&presentation_) if(const auto* part=presentation_->stationAssetPart(asset)) {
            const auto half=glm::clamp((part->maximum-part->minimum)*.5f,glm::vec3(.01f),glm::vec3(30.f));
            engine::scene::ActorComponents components;
            components.mesh=engine::scene::StaticMesh{std::string(asset),half,0,1,glm::all(glm::lessThan(half,glm::vec3(10)))};
            const cyberpunk::field::StationActorPreset preset{part->assetId,part->label,"Actors/Placed Meshes",
                {-4,0,-16},std::move(components)};
            return layoutEditor_.stageActor(preset,position,created,error)&&saveLayoutDraft(error);
        }
        const bool availableMesh=kind&&hasStationEnvironment()&&
            (*kind==StationPropKind::DesertScrub?scrubSource()!=nullptr:presentation_->stationAssetPart(asset)!=nullptr);
        if(!canPlaceStationProp() || (asset!=stationMarkerAssetId && !availableMesh)) {
            if(error) *error="This asset cannot be placed in the active scene.";
            return false;
        }
        std::string placed;
        if(!layoutEditor_.stageProp(&placed,error,position,kind.value_or(StationPropKind::MarkerPost))
            ||!saveLayoutDraft(error)) return false;
        if(created) *created=std::move(placed);
        return true;
    }

    using StationImports=cyberpunk::field::presentation::ExplorationPresentation::StationImports;
    bool saveLayoutDraft(std::string* error,StationImports prepared={}) {
        if(!layoutEditor_.hasDraft()) { if(error) error->clear();return true; }
        const auto* current=session_?session_->encounterScene():nullptr;
        if(layoutEditor_.onlyMeshPaintChanged()&&current&&current->layout&&layoutEditor_.savesTo(current->layoutPath))
            return saveMeshPaintDraft(error);
        if(layoutEditor_.onlyLandscapeChanged()&&current&&current->layout&&layoutEditor_.savesTo(current->layoutPath))
            return saveLandscapeDraft(error);
        if(layoutEditor_.onlyPropsChanged() && current && current->layout && layoutEditor_.savesTo(current->layoutPath))
            return savePropDraft(error);
        const auto hasComponents=[](const auto& actors){
            return std::ranges::any_of(actors,[](const auto& actor){return std::holds_alternative<engine::scene::ActorComponents>(actor.settings);});
        };
        if(layoutEditor_.onlyActorsChanged()&&current&&current->layout&&layoutEditor_.savesTo(current->layoutPath)) {
            const auto& before=current->layout->actors;
            const auto& after=layoutEditor_.draft().actors;
            cyberpunk::editor::StationLayoutEditor::MaterialSources sources;
            if(presentation_&&layoutEditor_.canReuseActorState(before,&sources)) {
                // Assignment may have already verified the new source. Undo
                // and redo instead read its current publication from disk.
                for(const auto& id:sources.added) {
                    if(!prepared.contains(id)&&!cyberpunk::field::presentation::loadStationImport(
                        projectRoot_,id,prepared[id],error)) {
                        layoutEditor_.cancel();
                        return false;
                    }
                }
                if(!saveActorDraft(*current->layout,error)) return false;
                presentation_->adoptStaticImports(std::move(prepared));
                presentation_->retireMaterialSources(sources.removed);
                return true;
            }
            if(layoutEditor_.canReuseStaticMeshes(before)) return saveStaticGeometryDraft(error);
            if(!hasComponents(before)&&!hasComponents(after)) return saveActorDraft(*current->layout,error);
        }
        if(loadLocation(activeScene_,error,&layoutEditor_.draft())) return true;
        layoutEditor_.cancel();
        return false;
    }

    bool saveMeshPaintDraft(std::string* error) {
        try {
            auto paint=layoutEditor_.draft().meshPaint;
            const bool pending=pendingEncounter_&&pendingEncounter_->layout;
            auto pendingPaint=pending?paint:std::vector<engine::scene::MeshPaintStamp>{};
            if(!layoutEditor_.commit(error)) return false;
            session_->setStationMeshPaint(std::move(paint));
            if(pending) pendingEncounter_->layout->meshPaint=std::move(pendingPaint);
            locationDraws_=0;
            return true;
        } catch(const std::exception& exception) {
            layoutEditor_.cancel();
            if(error) *error=exception.what();
            return false;
        }
    }

    bool saveLandscapeDraft(std::string* error) {
        engine::collision::ColliderId replacement;
        try {
            auto terrain=layoutEditor_.draft().landscape;
            auto folder=layoutEditor_.draft().landscapeFolder;
            if(!session_->prepareLandscape(terrain,replacement,error)) {
                layoutEditor_.cancel();
                return false;
            }
            if(!layoutEditor_.commit(error)) {
                session_->discardLandscape(replacement);
                return false;
            }
            session_->replaceLandscape(std::move(terrain),replacement,std::move(folder));
            locationDraws_=0;
            return true;
        } catch(const std::exception& exception) {
            session_->discardLandscape(replacement);
            layoutEditor_.cancel();
            if(error) *error=exception.what();
            return false;
        }
    }

    bool saveStaticGeometryDraft(std::string* error) {
        std::vector<engine::collision::ColliderId> prepared;
        try {
            auto actors=layoutEditor_.draft().actors;
            auto pendingActors=pendingEncounter_&&pendingEncounter_->layout?actors:std::vector<cyberpunk::field::StationActor>{};
            auto battleActors=encounter_?actors:std::vector<cyberpunk::field::StationActor>{};
            if(!session_->prepareBlockout(actors,prepared,error)) {
                layoutEditor_.cancel();
                return false;
            }
            if(!layoutEditor_.commit(error)) {
                session_->discardBlockout(prepared);
                return false;
            }
            session_->replaceBlockout(std::move(prepared));
            session_->setStationActors(std::move(actors));
            if(pendingEncounter_&&pendingEncounter_->layout) pendingEncounter_->layout->actors=std::move(pendingActors);
            if(encounter_) encounter_->replaceStationActors(std::move(battleActors));
            locationDraws_=0;
            return true;
        } catch(const std::exception& exception) {
            session_->discardBlockout(prepared);
            layoutEditor_.cancel();
            if(error) *error=exception.what();
            return false;
        }
    }

    bool saveActorDraft(const cyberpunk::field::StationLayout& current,std::string* error) {
        try {
            auto actors=layoutEditor_.draft().actors;
            auto pendingActors=pendingEncounter_&&pendingEncounter_->layout?actors:std::vector<cyberpunk::field::StationActor>{};
            auto battleActors=encounter_?actors:std::vector<cyberpunk::field::StationActor>{};
            const auto* before=cyberpunk::field::stationWeather(current.actors);
            const auto* after=cyberpunk::field::stationWeather(actors);
            std::optional<cyberpunk::environment::WorldEnvironment> replacement;
            const bool weatherChanged=(before&&after)?*before!=*after:before!=after;
            if(!comparison_&&weatherChanged) {
                replacement.emplace(cyberpunk::environment::configuredWorldEnvironment());
                if(after) cyberpunk::environment::applyStationWeather(*replacement,*after);
            }
            if(!layoutEditor_.commit(error)) return false;
            session_->setStationActors(std::move(actors));
            if(pendingEncounter_&&pendingEncounter_->layout) pendingEncounter_->layout->actors=std::move(pendingActors);
            if(encounter_) encounter_->replaceStationActors(std::move(battleActors));
            if(replacement) {
                worldEnvironment_=std::move(replacement);
                weatherAudio_->reset();
            }
            locationDraws_=0;
            return true;
        } catch(const std::exception& exception) {
            layoutEditor_.cancel();
            if(error) *error=exception.what();
            return false;
        }
    }

    bool savePropDraft(std::string* error) {
        const auto began=loadTimestamp();
        try {
            const auto& draft=layoutEditor_.draft();
            auto fieldPosts=draft.props;
            const bool pendingBattle=pendingEncounter_ && pendingEncounter_->layout.has_value();
            auto pendingPosts=pendingBattle?draft.props:std::vector<cyberpunk::field::StationLayoutPoint>{};
            auto battleBoundary=encounter_?std::make_unique<cyberpunk::field::presentation::StationBoundary>(draft):nullptr;
            if(!layoutEditor_.commit(error)) return false;
            session_->setStationProps(std::move(fieldPosts));
            if(pendingBattle) pendingEncounter_->layout->props=std::move(pendingPosts);
            if(encounter_) encounter_->replaceStationBoundary(std::move(battleBoundary));
            locationDraws_=0;
        } catch(const std::exception& exception) {
            layoutEditor_.cancel();
            if(error) *error=exception.what();
            return false;
        }
        if(traceEditorLoad_) {
            const auto& props=layoutEditor_.draft().props;
            const auto markers=static_cast<std::size_t>(std::ranges::count(props,StationPropKind::MarkerPost,
                &cyberpunk::field::StationLayoutPoint::propKind));
            const nlohmann::json report{{"scene",activeScene_},{"battle_reused",bool(encounter_)},
                {"marker_posts",markers},{"placed_props",props.size()-markers},{"total_ms",loadMilliseconds(began,LoadClock::now())}};
            std::cout<<"[Cyberpunk Editor] Station marker save timing "<<report.dump()<<'\n'<<std::flush;
        }
        return true;
    }

    static std::unique_ptr<cyberpunk::battle::BattleEncounter> createEncounter(cyberpunk::field::ExplorationSession& session,
        const cyberpunk::battle::presentation::BattleConstructionInputs& inputs) {
        return std::make_unique<cyberpunk::battle::BattleEncounter>(&session,
            env::get("PHLOSION_BATTLE_AUDIO_OUTPUT").value_or("1")=="1",inputs);
    }

    void resetPreviewControls() {
        graphicsMenu_.cancel();
        rainControls_.reset();weatherControls_.close();
        gameTimeReset_=true;
        if(encounter_) cameraUpdateTime_={};
    }
    void traceLocation(IRenderBackend& renderer) {
        if (!automation_ || !locations_.is_object()) return;
        const auto path=env::get("PHLOSION_EDITOR_LOCATION_TRACE");
        if (!path || ++locationDraws_!=3) return;
        const auto resources=dynamic_cast<IWorldResourceScope&>(renderer).getWorldResourceStats();
        const auto* scene=session_->encounterScene();
        nlohmann::json sample{{"scene",activeScene_},{"api",renderer.backendId()},
            {"mist_enabled",worldEnvironment_->mistEnabled()},{"weather_label",cyberpunk::environment::currentWeatherLabel(*worldEnvironment_)},{"comparison",comparison_},{"rain_intensity",worldEnvironment_->rainIntensity()},
            {"rain_sweeping",worldEnvironment_->rainSweeping()},{"hour",worldEnvironment_->hour()},
            {"day_cycling",worldEnvironment_->cycling()},
            {"cloud_coverage",worldEnvironment_->weatherCoverage()},{"weather_audio",weatherAudio_->state()},
            {"imports",presentation_->imports()},{"environment",presentation_->environmentState()},
            {"precipitation",presentation_->rainState()},{"surfaces",presentation_->surfaceState()},
            {"authored_only",scene->authoredOnly()},
            {"exploration",session_->state()},{"story_enabled",bool(scene->story)},
            {"interior_enabled",bool(scene->interior)},
            {"resources",{{"live_scopes",resources.liveScopes},{"pending_scopes",resources.pendingReleaseScopes},
                {"payload_bytes",resources.retained.payloadBytes},{"reclaimed_bytes",resources.reclaimed.payloadBytes},
                {"allocation_failures",resources.allocationFailures}}}};
        std::ofstream stream(*path,std::ios::app);
        if (!stream) throw std::runtime_error("Cannot write editor location trace");
        stream<<sample.dump()<<'\n';
    }
    LoadClock::time_point loadTimestamp() const {
        return traceEditorLoad_ ? LoadClock::now() : LoadClock::time_point{};
    }

    bool loadLocation(const std::string& id,std::string* error,const cyberpunk::field::StationLayout* unsavedLayout=nullptr,
                      const cyberpunk::field::CharacterPrefabEdit* unsavedPrefab=nullptr) {
        try {
            const auto started = loadTimestamp();
            engine::assets::ResourceBankScope assetPreparation(assetBank_);
            assetBank_.trim();
            const auto& location=locations_.at("locations").at(id);
            auto world=cyberpunk::environment::configuredWorldEnvironment();
            auto rainStyle=cyberpunk::environment::configuredRainStyle();
            auto audioStyle=cyberpunk::environment::configuredWeatherAudioStyle();
            const bool comparison=location.contains("rain_comparison");
            std::string source;
            if (comparison) {
                const auto& rain=location.at("rain_comparison");
                rainStyle=cyberpunk::environment::parseRainStyle(rain.at("visual").get<std::string>());
                audioStyle=cyberpunk::environment::parseWeatherAudioStyle(rain.at("audio").get<std::string>());
                source=rain.at("source_label");
                if (rain.contains("day_cycle_seconds"))
                    world.configure("cycle",12,rain.at("day_cycle_seconds").get<double>());
                else world.configure("night",22);
                world.configureWeather("overcast",417);world.configureRain("cycle");
                world.configureRainIntensity(rain.at("intensity").get<double>(),rain.at("sweep").get<bool>());
            }
            auto inputs=cyberpunk::field::OutskirtSceneInputs::fromEnvironment();
            inputs.environment=location.at("environment");
            inputs.encounter=location.at("encounter");
            inputs.profile=location.value("profile","");
            inputs.story=location.value("story","");
            inputs.storyRoot=location.value("story_root","");
            inputs.interior=location.value("interior","");
            inputs.interiorRoot=location.value("interior_root","");
            inputs.layoutOverride=location.value("layout_override","");
            const auto sessionStarted = loadTimestamp();
            auto session=std::make_unique<cyberpunk::field::ExplorationSession>(
                cyberpunk::field::loadOutskirtEncounterScene(inputs,unsavedLayout,unsavedPrefab),automation_);
            session->setTrace(env::get("PHLOSION_EXPLORATION_TRACE").value_or(""));
            const auto sessionReady = loadTimestamp();
            auto presentation=std::make_unique<cyberpunk::field::presentation::ExplorationPresentation>(
                true,session->encounterScene(),rainStyle,presentation_?presentation_->rainCover():nullptr,projectRoot_);
            std::vector<cyberpunk::editor::StationSurfaceAsset> stationSurfaces;
            const auto& outdoor=presentation->outdoorAsset();
            if(detailedStation(id)&&outdoor) {
                cyberpunk::editor::StationSurfaceUses materialUses;
                std::set<int> environmentMaterials;
                for(const auto& primitive:outdoor->primitives) {
                    if(primitive.materialIndex<0) continue;
                    for(const auto& part:presentation->stationAssembly()) {
                        if(!std::ranges::binary_search(part.excludedNodes,primitive.nodeIndex)) {
                            const auto item=stationPartAsset(part);
                            materialUses[primitive.materialIndex].emplace(item.name,item.category);
                        }
                    }
                    if(!std::ranges::binary_search(presentation->outdoorBackdropNodes(),primitive.nodeIndex)) {
                        environmentMaterials.insert(primitive.materialIndex);
                    }
                }
                for(const auto index:environmentMaterials) {
                    materialUses.try_emplace(index, std::set{std::pair<std::string_view,std::string_view>{
                        stationEnvironment.name,stationEnvironment.category}});
                }
                stationSurfaces=cyberpunk::editor::stationSurfaceAssets(*outdoor,materialUses);
            }
            const auto presentationReady = loadTimestamp();
            auto battleInputs=cyberpunk::battle::presentation::BattleConstructionInputs::fromEnvironment();
            battleInputs.fieldPath=location.at("battle").get<std::string>();
            battleInputs.outdoorProfile=session->encounterScene()->outdoorProfile;
            battleInputs.layout=session->encounterScene()->layout;
            battleInputs.rainStyle=rainStyle;
            battleInputs.rainCover=presentation->rainCover();
            const auto cast=editorBattleCast(battleInputs.castScene);
            auto castAssets=battleCastAssetIds(battleInputs,cast,projectRoot_);
            const auto& scene=*session->encounterScene();
            std::vector<cyberpunk::editor::OutskirtOutlinerRow> outlinerRows;
            if(!scene.authoredOnly()) {
                outlinerRows=cyberpunk::editor::outskirtOutlinerRows(scene,cast,true);
                if(detailedStation(id)&&scene.layout)
                    cyberpunk::editor::appendOutskirtDressing(outlinerRows,*scene.layout,*presentation);
            } else {
                world.configure("noon",12);
                world.configureWeather("clear",417);
                world.configureRainIntensity(0,false);
            }
            const bool eagerBattle=!scene.authoredOnly()&&env::flagEnabled("PHLOSION_CYBERPUNK_EAGER_BATTLE_PREPARATION");
            auto encounter=eagerBattle ? createEncounter(*session,battleInputs) : nullptr;
            const auto encounterReady = loadTimestamp();
            auto audio=std::make_unique<cyberpunk::environment::WeatherAudio>(
                env::get("PHLOSION_WEATHER_AUDIO_OUTPUT").value_or(env::get("PHLOSION_BATTLE_AUDIO_OUTPUT").value_or("1"))!="0",audioStyle);
            auto locationName=location.value("display_name",id=="fixture/scene" ? "Outskirt Stand" : "Outskirt Stand (Colosseum reference)");
            auto loadedId=id;
            world.reset();audio->reset();
            if(!comparison&&session->encounterScene()->layout)
                if(const auto* weather=cyberpunk::field::stationWeather(session->encounterScene()->layout->actors))
                    cyberpunk::environment::applyStationWeather(world,*weather);
            if (encounter) encounter->resetPreview();
            const auto& layoutPath=session->encounterScene()->layoutPath;
            if(unsavedLayout) {
                if(!layoutEditor_.savesTo(layoutPath)) throw std::runtime_error("The station layout path changed. Reopen the location before editing it.");
                if(!layoutEditor_.commit(error)) return false;
            } else layoutEditor_.bind(layoutPath);
            if(unsavedPrefab) {
                using engine::files::ConditionalWriteResult;
                const auto& original=unsavedPrefab->original;
                const auto& staged=scene.playerPrefab.path==original.path?scene.playerPrefab:scene.williePrefab;
                if(staged.path!=original.path||staged.bytes!=unsavedPrefab->replacement)
                    throw std::runtime_error("The active character prefab changed. Reopen the scene.");
                const auto saved=engine::files::writeTextFileIfUnchanged(original.path,original.bytes,staged.bytes);
                if(saved==ConditionalWriteResult::Changed)
                    throw std::runtime_error("The character prefab changed on disk. Reopen the scene.");
                if(saved!=ConditionalWriteResult::Saved)
                    throw std::runtime_error("Could not save the character prefab.");
            }
            if(id!=activeScene_) layoutEditor_.planView=!comparison;
            // Keep the current scene usable if any replacement input fails to load.
            encounter_.reset();
            presentation_.reset();
            session_.reset();
            session_=std::move(session);
            presentation_=std::move(presentation);
            loadLandscapeRecipes();
            stationSurfaces_=std::move(stationSurfaces);
            outlinerRows_=std::move(outlinerRows);
            battleCastAssets_=std::move(castAssets);
            encounter_=std::move(encounter);
            pendingEncounter_.reset();
            if(!eagerBattle&&!session_->encounterScene()->authoredOnly()) pendingEncounter_.emplace(std::move(battleInputs));
            ready_=false;
            weatherAudio_=std::move(audio);worldEnvironment_=std::move(world);
            comparison_=comparison;comparisonSource_=std::move(source);
            activeScene_=std::move(loadedId);
            locationName_=std::move(locationName);
            resetPreviewControls();
            walkthrough_=false;
            selected_=false;
            environmentActive_=false;
            battleViewport_={0,0,0,0};
            locationDraws_=0;
            if (error) error->clear();
            if (traceEditorLoad_) {
                const auto ready = LoadClock::now();
                const nlohmann::json report{
                    {"scene", activeScene_}, {"field_session_ms", loadMilliseconds(sessionStarted, sessionReady)},
                    {"field_presentation_ms", loadMilliseconds(sessionReady, presentationReady)},
                    {"battle_deferred", !eagerBattle},
                    {"encounter_ms", loadMilliseconds(presentationReady, encounterReady)},
                    {"finalize_ms", loadMilliseconds(encounterReady, ready)}, {"total_ms", loadMilliseconds(started, ready)}
                };
                std::cout << "[Cyberpunk Editor] Location load timing " << report.dump() << '\n' << std::flush;
            }
            return true;
        } catch(const std::exception& exception) {
            if (error) *error=exception.what();
            return false;
        }
    }
    nlohmann::json locations_;
    std::string activeScene_;
    int locationDraws_=0;
    struct Preview { std::string id,scene,name,category; };
    std::vector<Preview> previews_;
    std::string locationName_="Outskirt Stand";
    bool comparison_=false;
    bool viewingActorCamera_=false;
    mutable std::vector<engine::editor::EditorProjectCommandField> actorFields_;
    std::string comparisonSource_;
    cyberpunk::settings::GraphicsMenu graphicsMenu_;
    cyberpunk::editor::RainComparisonControls rainControls_;
    cyberpunk::environment::WeatherControls weatherControls_;
    mutable cyberpunk::editor::StationCollisionPreview collisionPreview_;
    bool propertyPreview_=false;
    cyberpunk::editor::StationLayoutEditor layoutEditor_;
    std::optional<cyberpunk::environment::WorldEnvironment> worldEnvironment_;
    std::unique_ptr<cyberpunk::environment::WeatherAudio> weatherAudio_;
    bool environmentActive_=false;
    bool gameTimeReset_=false;
    bool traceBattleClock_=false;
    bool traceEditorLoad_=false;
    std::unique_ptr<cyberpunk::field::ExplorationSession> session_;
    std::unique_ptr<cyberpunk::field::presentation::ExplorationPresentation> presentation_;
    std::vector<cyberpunk::editor::StationSurfaceAsset> stationSurfaces_;
    std::unique_ptr<cyberpunk::battle::BattleEncounter> encounter_;
    std::optional<cyberpunk::battle::presentation::BattleConstructionInputs> pendingEncounter_;
    cyberpunk::battle::presentation::BattlePresentation* battle() const noexcept {
        return !walkthrough_ && encounter_ ? encounter_->activeBattle() : nullptr;
    }
    std::array<int,4> battleViewport_{0,0,0,0};
    bool walkthrough_=false;
    bool automation_=false,ready_=false,selected_=false,battleMode_=false,encounterMode_=false;
    int frames_=0;
    std::chrono::steady_clock::time_point cameraUpdateTime_{};
    cyberpunk::editor::BattleAssetPreview assetPreview_;
    std::vector<SoundAsset> soundAssets_;
    std::vector<SavedActorPrefab> actorPrefabs_;
    mutable std::vector<engine::editor::EditorPlaceActorEntry> placeActorEntries_;
    struct MaterialSlotRow { std::string id, label, value; };
    mutable std::vector<MaterialSlotRow> materialSlots_;
    mutable std::vector<engine::editor::EditorSceneInspectorField> componentInspector_;
    std::vector<ReferenceAsset> referenceAssets_;
    std::filesystem::path projectRoot_;
    struct LandscapeRecipe {
        std::string id,name;
        engine::scene::LandscapeProjectPaint material;
    };
    std::vector<LandscapeRecipe> landscapeRecipes_;
    std::vector<engine::scene::LandscapeMaterialChoice> landscapeSurfaceChoices_;
    std::deque<std::string> landscapeSurfaceLabels_;
    mutable std::vector<engine::scene::LandscapeMaterialChoice> landscapeRecipeChoices_;
    mutable std::vector<engine::editor::EditorLandscapeTarget> landscapeTargets_;

    const LandscapeRecipe* landscapeRecipe(std::string_view id) const {
        const auto found=std::ranges::find(landscapeRecipes_,id,&LandscapeRecipe::id);
        return found==landscapeRecipes_.end()?nullptr:&*found;
    }

    void editLandscapePalette(const engine::editor::EditorLandscapePaintEdit& edit) {
        using Operation=engine::editor::EditorLandscapePaintOperation;
        using namespace engine::render;
        if(!presentation_ || !layoutEditor_.available() || projectRoot_.empty() || !edit.name)
            throw std::runtime_error("Open an editable Landscape scene first.");
        const auto directory=projectRoot_/"config/landscape-materials";
        if(edit.operation==Operation::ImportSurface) {
            std::array<LandscapePaletteImage,4> maps;
            std::ranges::transform(edit.surfaceImages,maps.begin(),[](const auto& image) {
                return LandscapePaletteImage{image.width,image.height,image.pixels};
            });
            const auto surface=makeLandscapeSurface(edit.name,maps);
            auto paint=engine::scene::LandscapeProjectPaint::make(129,129);
            paint.layers.front().name=edit.name;
            if(!maps[3].rgba.empty()) paint.layers.front().blend=engine::scene::LandscapeBlend::Height;
            // The asset is named by the encoded content, without an intermediate project file.
            saveLandscapePalette(directory,edit.name,paint,std::span{&surface,1});
        } else {
            const auto path=std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(edit.name)));
            if(edit.operation==Operation::ImportPalette) {
                (void)importLandscapePalette(path,directory);
            } else {
                const auto& terrain=layoutEditor_.draft().landscape;
                if(!terrain||!terrain->paintsProjectMaterials())
                    throw std::runtime_error("Assign a layered Landscape material before exporting.");
                std::vector<LandscapeSurfaceSource> sources;
                for(const auto& layer:terrain->projectPaint->layers)
                    sources.push_back(presentation_->landscapeSurface(layer.material));
                const auto label=path.stem().u8string();
                writeLandscapePalette(path,std::string(label.begin(),label.end()),*terrain->projectPaint,sources);
                return;
            }
        }
        loadLandscapeRecipes();
    }

    void loadLandscapeRecipes() {
        landscapeRecipes_.clear();
        landscapeSurfaceChoices_.clear();
        landscapeSurfaceLabels_.clear();
        if(presentation_&&presentation_->hasLandscapeMaterialLibrary())
            landscapeSurfaceChoices_.assign(cyberpunk::field::stationLandscapeMaterials.begin(),
                cyberpunk::field::stationLandscapeMaterials.end());
        if(projectRoot_.empty()) return;
        const auto root=projectRoot_/"config/landscape-materials";
        if(!std::filesystem::is_directory(root)) return;
        for(const auto& entry:std::filesystem::directory_iterator(root)) {
            if(!entry.is_regular_file()) continue;
            try {
                if(presentation_ && entry.path().extension()==engine::render::kLandscapePaletteExtension) {
                    const auto& palette=presentation_->landscapePalette(entry.path().stem().string());
                    landscapeRecipes_.push_back({palette.id,palette.name,palette.paint});
                    for(const auto& target:palette.paint.layers) {
                        const auto& label=landscapeSurfaceLabels_.emplace_back(palette.paint.layers.size()==1
                            ? target.name : palette.name+" / "+target.name);
                        landscapeSurfaceChoices_.push_back({target.material.c_str(),label.c_str()});
                    }
                    continue;
                }
                if(entry.path().extension()!=".json") continue;
                if(entry.file_size()>65536) throw std::runtime_error("Landscape material recipe is too large.");
                std::ifstream input(entry.path());
                const auto json=nlohmann::json::parse(input);
                if(json.at("schema")!="phlosion-landscape-material-v1") throw std::runtime_error("Unsupported Landscape material recipe.");
                LandscapeRecipe recipe{entry.path().stem().string(),json.at("name").get<std::string>(),{}};
                const auto samples=json.value("coverage_samples",129);
                const auto& targets=json.at("layers");
                if(recipe.name.empty()||recipe.name.size()>64||samples<2||samples>engine::scene::LandscapeProjectPaint::maxSamples||
                    !targets.is_array()||targets.empty()||targets.size()>engine::scene::kLandscapeTargetLimit)
                    throw std::runtime_error("Invalid Landscape material recipe.");
                recipe.material.recipe=recipe.id;
                recipe.material.columns=recipe.material.rows=samples;
                for(const auto& target:targets) {
                    auto layer=cyberpunk::field::readLandscapeLayer(target);
                    if(!recipe.material.layers.empty()) layer.weights.resize(static_cast<std::size_t>(samples)*samples);
                    recipe.material.layers.push_back(std::move(layer));
                }
                auto checked=engine::scene::LandscapeTerrain::make(2,2,{},1);
                checked.projectPaint=recipe.material;
                checked.validate();
                landscapeRecipes_.push_back(std::move(recipe));
            } catch(const std::exception& failure) {
                std::cerr<<"[Landscape material] "<<entry.path().filename().string()<<": "<<failure.what()<<'\n';
            }
        }
        std::ranges::sort(landscapeRecipes_,{},&LandscapeRecipe::name);
    }

    void saveLandscapeRecipe(const engine::scene::LandscapeProjectPaint& paint,std::string_view name) {
        const auto legal=[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c==' '||c=='-';};
        if(name.empty()||name.size()>64||!std::ranges::all_of(name,legal)||name.front()==' '||name.back()==' ')
            throw std::runtime_error("Use a material name with letters, digits, spaces or hyphens.");
        std::string id;
        for(char c:name) id.push_back(c==' '?'-':c>='A'&&c<='Z'?static_cast<char>(c-'A'+'a'):c);
        const auto directory=projectRoot_/"config/landscape-materials";
        std::filesystem::create_directories(directory);
        auto layers=nlohmann::json::array();
        for(const auto& layer:paint.layers) layers.push_back(cyberpunk::field::landscapeLayerJson(layer));
        const nlohmann::json recipe={{"schema","phlosion-landscape-material-v1"},{"name",name},
            {"coverage_samples",std::max(paint.columns,paint.rows)},{"layers",std::move(layers)}};
        if(engine::files::writeTextFileIfUnchanged(directory/(id+".json"),std::nullopt,recipe.dump(2)+"\n")
            !=engine::files::ConditionalWriteResult::Saved)
            throw std::runtime_error("A Landscape material with that name already exists or could not be saved.");
        loadLandscapeRecipes();
    }

    void assignLandscapeRecipe(engine::scene::LandscapeTerrain& terrain,std::string_view id) const {
        const auto* recipe=landscapeRecipe(id);
        if(!recipe||!presentation_) throw std::runtime_error("That Landscape material is unavailable.");
        for(const auto& layer:recipe->material.layers)
            (void)presentation_->landscapeSurface(layer.material);
        if(terrain.projectPaint&&terrain.projectPaint->recipe==id) {
            terrain.projectPaint->active=true;
            terrain.hasPaintMaterial=true;
            return;
        }
        auto applied=recipe->material;
        if(terrain.projectPaint) {
            const auto& previous=*terrain.projectPaint;
            std::vector<bool> occupied(applied.layers.size());
            for(std::size_t i=1;i<previous.layers.size();++i) {
                const auto& source=previous.layers[i];
                if(!std::ranges::any_of(source.weights,[](auto value){return value!=0;})) continue;
                std::size_t slot=applied.layers.size();
                for(int byMaterial=0;byMaterial<=1&&slot==applied.layers.size();++byMaterial)
                    for(std::size_t j=1;j<applied.layers.size();++j)
                        if(!occupied[j]&&(byMaterial?source.material==applied.layers[j].material:source.id==applied.layers[j].id)) {
                            slot=j;
                            break;
                        }
                if(slot==applied.layers.size()) throw std::runtime_error("This material has no target for "+source.name+".");
                occupied[slot]=true;
                auto& samples=applied.layers[slot].weights;
                for(int z=0;z<applied.rows;++z) for(int x=0;x<applied.columns;++x)
                    samples[static_cast<std::size_t>(z)*applied.columns+x]=static_cast<std::uint8_t>(std::lround(255.f*
                        previous.coverage(i,{float(x)/float(applied.columns-1),float(z)/float(applied.rows-1)})));
            }
        }
        terrain.projectPaint=std::move(applied);
        terrain.hasPaintMaterial=true;
    }
    std::vector<std::string> battleCastAssets_;
    std::vector<cyberpunk::editor::OutskirtOutlinerRow> outlinerRows_;
    std::vector<cyberpunk::editor::WesDetailsReference> wesReference_;
    mutable std::vector<engine::editor::EditorSceneInspectorField> wesInspector_;
    mutable std::string wesMeshName_;
    std::optional<engine::render::gltf::scene::PaintSurfaceHit> meshPaintHover_;
    float meshPaintRadius_=.65f;
    bool meshPaintErasing_=false,meshPaintDragging_=false;
    mutable std::vector<engine::editor::EditorFoliageType> foliageTypes_;
    std::array<CommandField,dressingFields.size()> dressingInputs_=dressingFields;
    std::string commandStatus_;
};
engine::editor::IEditorProjectRuntime* create(){return new Runtime;}
void destroy(engine::editor::IEditorProjectRuntime* r){delete r;cyberpunk::battle::presentation::BattlePerformance::flush();}
const engine::editor::EditorProjectPluginContract contract{engine::editor::kEditorProjectPluginAbiVersion,sizeof(engine::editor::EditorProjectPluginContract),engine::editor::kEditorProjectPluginLayoutFingerprint,PHLOSION_EDITOR_BUILD_CONFIGURATION,engine::editor::kEditorProjectPluginCompilerAbi,&create,&destroy};
const engine::editor::EditorSdlGameInputExtension extension{1,sizeof(engine::editor::EditorSdlGameInputExtension),engine::editor::kEditorSdlGameInputFingerprint,
    [](engine::editor::IEditorProjectRuntime* r,const engine::editor::EditorSdlGameInputContext* c){static_cast<Runtime*>(r)->begin(*c);},
    [](engine::editor::IEditorProjectRuntime* r,const engine::editor::EditorSdlGameInputContext* c,const SDL_Event* e){static_cast<Runtime*>(r)->event(*c,*e);},
    [](engine::editor::IEditorProjectRuntime* r,const engine::editor::EditorSdlGameInputContext* c){static_cast<Runtime*>(r)->end(*c);}};
const engine::editor::EditorSceneViewExtension sceneView{1,sizeof(engine::editor::EditorSceneViewExtension),engine::editor::kEditorSceneViewFingerprint,
    [](engine::editor::IEditorProjectRuntime* r,engine::editor::EditorSceneCameraPose* pose) {
        return pose&&static_cast<Runtime*>(r)->beginEditorSceneView(*pose);
    },
    [](const engine::editor::IEditorProjectRuntime* r,const char* id,engine::editor::EditorSceneWorldBounds* bounds) {
        return id&&bounds&&static_cast<const Runtime*>(r)->editorBounds(id,*bounds);
    }};
const engine::editor::EditorSceneActorTools sceneActorTools{
    [](const engine::editor::IEditorProjectRuntime* r,const char* id) {return static_cast<const Runtime*>(r)->actorDetails(id);},
    [](engine::editor::IEditorProjectRuntime* r,const char* id,const engine::editor::EditorProjectCommandValue& value,std::string* error) {
        return static_cast<Runtime*>(r)->setActorDetail(id,value,error);
    },
    [](const engine::editor::IEditorProjectRuntime* r,const char* id,engine::editor::EditorSceneCameraPose* pose) {
        return pose&&static_cast<const Runtime*>(r)->actorCameraPose(id,*pose);
    },
    [](engine::editor::IEditorProjectRuntime* r,bool viewing) {static_cast<Runtime*>(r)->setCameraViewing(viewing);}
};
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorProjectPluginContract* phlosionEditorProjectPluginContract(){return &contract;}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorSdlGameInputExtension* phlosionEditorSdlGameInput(){return &extension;}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorSceneViewExtension* phlosionEditorSceneView(){return &sceneView;}

PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionInspectSceneCollisionV1(const engine::editor::IEditorProjectRuntime* runtime,
    const char* id,engine::editor::CollisionPreview* out) {
    return runtime&&out&&static_cast<const Runtime*>(runtime)->inspectCollision(id,*out);
}

PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::SceneGameStartTools* phlosionSceneGameStartToolsV1() {
    using namespace engine::editor;
    static const SceneGameStartTools tools{
        [](const IEditorProjectRuntime* runtime,const EditorSceneAssetDrop& pixel,SceneGameStart& start) {
            return static_cast<const Runtime*>(runtime)->queryStart(pixel,start);
        },
        [](IEditorProjectRuntime* runtime,const SceneGameStart& start,std::string* error) {
            return static_cast<Runtime*>(runtime)->placeStart(start,error);
        }
    };
    return &tools;
}

PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionPickEditorSceneV1(const engine::editor::IEditorProjectRuntime* runtime,
    const engine::editor::EditorSceneAssetDrop* pixel,const char* marker,std::vector<engine::editor::ScenePick>* choices) {
    return runtime&&pixel&&choices&&static_cast<const Runtime*>(runtime)->pickScene(*pixel,marker,*choices);
}
PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionCheckEditorScenePlacementV1(const engine::editor::IEditorProjectRuntime* runtime,
    const char* const* ids,std::size_t count,engine::editor::ScenePlacementCheck* out,std::string* error) {
    return runtime&&ids&&out&&static_cast<const Runtime*>(runtime)->inspectPlacement({ids,count},nullptr,out,error);
}
PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionResolveEditorSurfaceSnapV1(const engine::editor::IEditorProjectRuntime* runtime,
    const char* const* ids,std::size_t count,std::array<float,3>* positions,std::string* error) {
    return runtime&&ids&&static_cast<const Runtime*>(runtime)->inspectPlacement({ids,count},positions,nullptr,error);
}
PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionMeasureEditorSceneMeshV1(const engine::editor::IEditorProjectRuntime* runtime,
    const char* id,engine::editor::SceneMeshBounds* bounds) {
    return runtime && static_cast<const Runtime*>(runtime)->measureSceneMesh(id,bounds);
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorSceneRepeatTools* phlosionEditorSceneRepeatToolsV1() {
    using namespace engine::editor;
    static const EditorSceneRepeatTools tools{
        [](const IEditorProjectRuntime* runtime,const char* const* ids,std::size_t count) {
            return static_cast<const Runtime*>(runtime)->repeatLimit(ids,count);
        },
        [](IEditorProjectRuntime* runtime,const EditorSceneRepeat* repeat,std::string* error) {
            return static_cast<Runtime*>(runtime)->previewRepeat(repeat,error);
        },
        [](IEditorProjectRuntime* runtime,const EditorSceneRepeat& repeat,std::vector<std::string>* created,std::string* error) {
            return static_cast<Runtime*>(runtime)->applyRepeat(repeat,created,error);
        }};
    return &tools;
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorSceneProjectionTools* phlosionEditorSceneProjectionToolsV1() {
    using namespace engine::editor;
    static const EditorSceneProjectionTools tools{
        [](const IEditorProjectRuntime* runtime){return static_cast<const Runtime*>(runtime)->sceneProjection();},
        [](IEditorProjectRuntime* runtime,EditorSceneProjection projection){
            return static_cast<Runtime*>(runtime)->setSceneProjection(projection);
        }};
    return &tools;
}
PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionInitializeGameScenarioV1(engine::editor::IEditorProjectRuntime* runtime,
    const char* id,const engine::editor::EditorProjectGamePreviewContext& context,std::string* error) {
    return static_cast<Runtime*>(runtime)->prepareScenario(id,context,error);
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorSharedPropertyTools* phlosionEditorSharedPropertiesV1() {
    using namespace engine::editor;
    static const EditorSharedPropertyTools tools{
        [](const IEditorProjectRuntime* r,const char* id){
            return static_cast<const Runtime*>(r)->supportsSharedProperties(id);
        },
        [](IEditorProjectRuntime* r,const char* key,std::span<const SharedPropertyChange> edits,
           std::vector<std::string>* affected,std::string* error){
            return static_cast<Runtime*>(r)->previewSharedProperties(key,edits,affected,error);
        },
        [](IEditorProjectRuntime* r,const char* key,std::span<const SharedPropertyChange> edits,
           std::span<const std::string> expected,std::string* error){
            return static_cast<Runtime*>(r)->saveSharedProperties(key,edits,expected,error);
        }};
    return &tools;
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorFixtureLightTools* phlosionEditorFixtureLightToolsV1() {
    using namespace engine::editor;
    static const EditorFixtureLightTools tools{
        [](const IEditorProjectRuntime* r,std::vector<SceneFixtureLight>* out){
            return static_cast<const Runtime*>(r)->inspectFixtureLights(out);
        },
        [](IEditorProjectRuntime* r,std::span<const SceneFixtureLightEdit> edits,std::string* error){
            return static_cast<Runtime*>(r)->changeFixtureLights(edits,false,error);
        },
        [](IEditorProjectRuntime* r,std::span<const SceneFixtureLightEdit> edits,std::string* error){
            return static_cast<Runtime*>(r)->changeFixtureLights(edits,true,error);
        }};
    return &tools;
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorSceneAttachmentTools* phlosionEditorSceneAttachmentToolsV1() {
    using namespace engine::editor;
    static const EditorSceneAttachmentTools tools{
        [](const IEditorProjectRuntime* r,SceneAttachmentIds ids,SceneAttachmentSelection* out,std::string* error){
            return static_cast<const Runtime*>(r)->inspectAttachments(ids,out,error);
        },
        [](IEditorProjectRuntime* r,SceneAttachmentIds ids,const SceneAttachmentSelection& state,
           const char* parent,std::string* error){
            return static_cast<Runtime*>(r)->applyAttachments(ids,state,parent,error);
        }};
    return &tools;
}
PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionInspectPublishedMaterialsV1(
    const engine::editor::IEditorProjectRuntime* r,const char* path,
    std::vector<engine::editor::MeshMaterialSource>* out,std::string* error) {
    return r&&static_cast<const Runtime*>(r)->inspectPublishedMaterials(path,out,error);
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorMeshMaterialTools* phlosionEditorMeshMaterialToolsV2() {
    using namespace engine::editor;
    static const EditorMeshMaterialTools tools{
        [](const IEditorProjectRuntime* r,MeshTintTargets ids){
            return static_cast<const Runtime*>(r)->materialsAvailable(ids);
        },
        [](const IEditorProjectRuntime* r,MeshTintTargets ids,MeshMaterialSelection* out){
            return static_cast<const Runtime*>(r)->inspectMaterials(ids,out);
        },
        [](IEditorProjectRuntime* r,MeshTintTargets ids,const MeshMaterialSelection& expected,
           const MeshMaterialEdit& edit,std::string* error){
            return static_cast<Runtime*>(r)->applyMaterial(ids,expected,edit,error);
        }};
    return &tools;
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorMeshSlotTintTools* phlosionEditorMeshSlotTintToolsV1() {
    using namespace engine::editor;
    static const EditorMeshSlotTintTools tools{
        [](const IEditorProjectRuntime* r,MeshTintTargets ids,MeshTintSurfaces* out){
            return static_cast<const Runtime*>(r)->inspectMeshSlots(ids,out);
        },
        [](IEditorProjectRuntime* r,MeshTintTargets ids,const MeshTintSurfaces& expected,
           std::uint32_t slot,const MeshTintEdit& edit,std::string* error){
            return static_cast<Runtime*>(r)->setMeshSlotTint(ids,expected,slot,edit,error);
        }};
    return &tools;
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorMeshTintTools* phlosionEditorMeshTintToolsV1() {
    using namespace engine::editor;
    static const EditorMeshTintTools tools{
        [](const IEditorProjectRuntime* r,MeshTintTargets ids,MeshTintSelection* out){
            return static_cast<const Runtime*>(r)->inspectMeshTint(ids,out);
        },
        [](IEditorProjectRuntime* r,MeshTintTargets ids,const MeshTintEdit& edit,std::string* error){
            return static_cast<Runtime*>(r)->setMeshTint(ids,edit,error);
        }};
    return &tools;
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorSceneActorTools* phlosionEditorSceneActorToolsV1(){return &sceneActorTools;}
PHLOSION_EDITOR_PROJECT_EXPORT engine::editor::EditorSceneInspectorFields phlosionEditorSceneInspectorV1(
    const engine::editor::IEditorProjectRuntime* runtime,const char* id) {
    return id?static_cast<const Runtime*>(runtime)->actorInspector(id):engine::editor::EditorSceneInspectorFields{};
}
PHLOSION_EDITOR_PROJECT_EXPORT engine::editor::EditorSceneActorPrefab phlosionEditorSceneActorPrefabV1(
    const engine::editor::IEditorProjectRuntime* runtime,const char* id) {
    return id?static_cast<const Runtime*>(runtime)->actorPrefab(id):engine::editor::EditorSceneActorPrefab{};
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorSceneActorAuthoring* phlosionEditorSceneActorAuthoringV1() {
    using namespace engine::editor;
    static const EditorSceneActorAuthoring authoring{
        [](const IEditorProjectRuntime* r,const char* actor){return actor&&static_cast<const Runtime*>(r)->engineActor(actor);},
        [](const IEditorProjectRuntime* r,const char* actor,std::string* out){return actor&&out&&static_cast<const Runtime*>(r)->actorLinks(actor,*out);},
        [](IEditorProjectRuntime* r,const char* actor,const char* id,const char* value,std::string* error){
            return actor&&id&&value&&static_cast<Runtime*>(r)->setActorLink(actor,id,value,error);
        },
        [](IEditorProjectRuntime* r,const char* const* actors,std::size_t count,const char* name,std::string* error){
            return actors&&count&&name&&static_cast<Runtime*>(r)->saveActorPrefab({actors,count},name,error);
        }};
    return &authoring;
}
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorMeshPaintTools* phlosionEditorMeshPaintToolsV1() {
    using namespace engine::editor;
    static const EditorMeshPaintTools tools{
        [](const IEditorProjectRuntime* r) { return static_cast<const Runtime*>(r)->meshPaintAvailable(); },
        [](IEditorProjectRuntime* r,const EditorMeshPaintStroke* stroke,std::string* error) {
            return stroke&&static_cast<Runtime*>(r)->meshPaintStroke(*stroke,error);
        }
    };
    return &tools;
}

PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorModelingTools* phlosionEditorModelingToolsV1() {
    using namespace engine::editor;
    static const EditorModelingTools tools{
        [](const IEditorProjectRuntime* r) { return static_cast<const Runtime*>(r)->modelingAvailable(); },
        [](IEditorProjectRuntime* r,const EditorModelingStroke* stroke,std::string* created,std::string* error) {
            return stroke&&static_cast<Runtime*>(r)->modelingStroke(*stroke,created,error);
        }
    };
    return &tools;
}

PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorFoliageTools* phlosionEditorFoliageToolsV1() {
    using namespace engine::editor;
    static const EditorFoliageTools tools{
        [](const IEditorProjectRuntime* r) { return static_cast<const Runtime*>(r)->foliageInfo(); },
        [](IEditorProjectRuntime* r,const EditorFoliageStroke* stroke,std::string* error) {
            return stroke&&static_cast<Runtime*>(r)->foliageStroke(*stroke,error);
        }
    };
    return &tools;
}

PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorLandscapePlanTools* phlosionEditorLandscapePlanToolsV1() {
    using namespace engine::editor;
    static const EditorLandscapePlanTools tools{
        [](const IEditorProjectRuntime* runtime){return static_cast<const Runtime*>(runtime)->landscapePlanState();},
        [](IEditorProjectRuntime* runtime,const EditorLandscapePlan& plan,bool write,
           EditorLandscapePlanState& proposed,std::string* error) {
            return static_cast<Runtime*>(runtime)->applyLandscapePlan(
                {plan.expectedRevision,plan.create,plan.strokes},write,proposed,error);
        }};
    return &tools;
}

PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorLandscapePlanTools* phlosionEditorLandscapePlanToolsV2() {
    using namespace engine::editor;
    static const EditorLandscapePlanTools tools{
        [](const IEditorProjectRuntime* runtime){return static_cast<const Runtime*>(runtime)->landscapePlanState();},
        [](IEditorProjectRuntime* runtime,const EditorLandscapePlan& plan,bool write,
           EditorLandscapePlanState& proposed,std::string* error) {
            return static_cast<Runtime*>(runtime)->applyLandscapePlan(plan,write,proposed,error);
        }};
    return &tools;
}

PHLOSION_EDITOR_PROJECT_EXPORT const char* phlosionEditorLandscapeMaterialNameV1(
    const engine::editor::IEditorProjectRuntime* runtime) {
    return static_cast<const Runtime*>(runtime)->landscapeMaterialName();
}

PHLOSION_EDITOR_PROJECT_EXPORT engine::editor::EditorLandscapeProjectMaterials phlosionEditorLandscapeProjectMaterialsV1(
    const engine::editor::IEditorProjectRuntime* runtime) {
    return static_cast<const Runtime*>(runtime)->landscapeProjectMaterials();
}

PHLOSION_EDITOR_PROJECT_EXPORT engine::editor::EditorLandscapeMaterialStack phlosionEditorLandscapeMaterialStackV1(
    const engine::editor::IEditorProjectRuntime* runtime) {
    return static_cast<const Runtime*>(runtime)->landscapeMaterialStack();
}

PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorLandscapePaintTools* phlosionEditorLandscapePaintToolsV1() {
    using namespace engine::editor;
    static const EditorLandscapePaintTools tools{
        [](const IEditorProjectRuntime* runtime){return static_cast<const Runtime*>(runtime)->landscapePaintInfo();},
        [](IEditorProjectRuntime* runtime,const EditorLandscapePaintEdit& edit,std::string* error){
            return static_cast<Runtime*>(runtime)->editLandscapePaint(edit,error);
        }};
    return &tools;
}

PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorLandscapePaintTools* phlosionEditorLandscapePaintToolsV2() {
    return phlosionEditorLandscapePaintToolsV1();
}

PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorLandscapeTools* phlosionEditorLandscapeToolsV1() {
    using namespace engine::editor;
    static const EditorLandscapeTools tools{
        [](const IEditorProjectRuntime* r){return static_cast<const Runtime*>(r)->landscapeInfo();},
        [](IEditorProjectRuntime* r,const EditorLandscapeCreate* request,std::string* error){
            return request&&static_cast<Runtime*>(r)->createLandscape(*request,error);
        },
        [](IEditorProjectRuntime* r,std::string* error){return static_cast<Runtime*>(r)->removeLandscape(error);},
        [](IEditorProjectRuntime* r,const EditorLandscapeStroke* stroke,std::string* error){
            return stroke&&static_cast<Runtime*>(r)->landscapeStroke(*stroke,error);
        }};
    return &tools;
}
PHLOSION_EDITOR_PROJECT_EXPORT engine::editor::EditorPlaceActorCatalog phlosionEditorPlaceActorCatalogV1(
    const engine::editor::IEditorProjectRuntime* runtime) {
    return static_cast<const Runtime*>(runtime)->placeActorCatalog();
}
PHLOSION_EDITOR_PROJECT_EXPORT const char* phlosionEditorSceneParentV1(const engine::editor::IEditorProjectRuntime* runtime,const char* id) {
    return id?static_cast<const Runtime*>(runtime)->sceneParent(id):nullptr;
}
PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionDescribeEditorAssetPartsV1(const engine::editor::IEditorProjectRuntime* runtime,
    const char* id,std::string* records) {
    return id&&records&&static_cast<const Runtime*>(runtime)->describeAssetParts(id,*records);
}
PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionRefreshStaticImportV1(engine::editor::IEditorProjectRuntime* runtime,
    const char* path, std::string* error) {
    return runtime && path && static_cast<Runtime*>(runtime)->refreshStaticImport(path, error);
}
PHLOSION_EDITOR_PROJECT_EXPORT void phlosionDescribeEditorAssetBrowserV1(const engine::editor::IEditorProjectRuntime* runtime,
    std::string* records) {
    if(records) static_cast<const Runtime*>(runtime)->describeAssetBrowser(*records);
}
PHLOSION_EDITOR_PROJECT_EXPORT engine::editor::EditorAssetPreviewSoundInfo phlosionEditorAssetPreviewSoundV1(
    engine::editor::IEditorProjectRuntime* runtime, engine::editor::EditorAssetPreviewSoundAction action) {
    return static_cast<Runtime*>(runtime)->assetPreviewSound(action);
}
PHLOSION_EDITOR_PROJECT_EXPORT engine::editor::EditorAssetPartImage phlosionEditorAssetPartImageV1(
    const engine::editor::IEditorProjectRuntime* runtime,const char* id,const char* key) {
    return id&&key?static_cast<const Runtime*>(runtime)->assetPartImage(id,key):engine::editor::EditorAssetPartImage{};
}
PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionApplyEditorSceneTransformsV1(engine::editor::IEditorProjectRuntime* runtime,
    const engine::editor::EditorProjectLayoutEdit* edits,std::size_t count,std::string* error) {
    return static_cast<Runtime*>(runtime)->applyLayoutTransforms({edits,count},error);
}
PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionPreviewEditorSceneTransformsV1(engine::editor::IEditorProjectRuntime* runtime,
    const engine::editor::EditorProjectLayoutEdit* edits,std::size_t count,std::string* error) {
    return static_cast<Runtime*>(runtime)->previewLayoutTransforms({edits,count},error);
}
PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionDropEditorSceneAssetV1(engine::editor::IEditorProjectRuntime* runtime,
    const char* assetId,const engine::editor::EditorSceneAssetDrop* drop,std::string* created,std::string* error) {
    return static_cast<Runtime*>(runtime)->dropAsset(assetId,drop,created,error);
}
