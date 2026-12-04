#include "engine/assets/ResourceBank.h"
#include "game/settings/GraphicsMenu.h"
#include "game/battle/BattleEncounter.h"
#include "game/battle/presentation/BattlePerformance.h"
#include "editor/BattleAssetPreview.h"
#include "editor/RainComparisonControls.h"
#include "editor/StationLayoutEditor.h"
#include <glm/gtc/matrix_transform.hpp>
#include "game/field/presentation/ExplorationPresentation.h"
#include "engine/core/Environment.h"
#include "game/environment/WorldEnvironmentInput.h"
#include "game/environment/WeatherControls.h"
#include "game/environment/WorldEnvironmentDiagnostics.h"
#include "game/environment/WeatherAudio.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/editor/EditorSceneView.h"
#include "engine/vfx/portable/PortableEffect.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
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
constexpr glm::vec3 stationPlanTarget{-7,0,-10};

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
    minimum.x=std::max(minimum.x,stationPlanTarget.x-13.f);
    maximum.x=std::min(maximum.x,stationPlanTarget.x+13.f);
    minimum.z=std::max(minimum.z,stationPlanTarget.z-13.f);
    maximum.z=std::min(maximum.z,stationPlanTarget.z+8.f);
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
std::vector<std::string> battleCastAssetIds(const cyberpunk::battle::presentation::BattleConstructionInputs& inputs,
                                           const std::filesystem::path& projectRoot) {
    if(!inputs.castScene) return {};
    std::ifstream file(*inputs.castScene);
    if(!file) return {};
    const auto document=nlohmann::json::parse(file,nullptr,false);
    if(!document.is_object()||!document.contains("actors")||!document["actors"].is_array()) return {};
    std::vector<std::string> ids;
    for(const auto& actor:document["actors"]) {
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
constexpr std::array dressingFields{
    CommandField{"center-x","Center X","East/west center in metres.",FieldKind::Float,false,-5,-150,150,.5f},
    CommandField{"center-z","Center Z","North/south center in metres.",FieldKind::Float,false,-20,-150,150,.5f},
    CommandField{"width","Width","East/west size in metres.",FieldKind::Float,false,38,1,100,1},
    CommandField{"depth","Depth","North/south size in metres.",FieldKind::Float,false,26,1,100,1},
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
                const auto& locations=locations_.at("locations");
                if (const auto reference=locations.find("outskirt/colosseum"); reference!=locations.end()) {
                    referenceAssets_=referenceAssets(*reference);
                }
                for (const auto& scene:context.descriptor->scenes) {
                    if (locations_.at("locations").contains(scene.sceneId))
                        previews_.push_back({scene.sceneId=="fixture/scene"?"exploration":
                            scene.sceneId=="outskirt/colosseum"?"colosseum-exploration":scene.sceneId,
                            scene.sceneId,scene.displayName,scene.category});
                }
                activeScene_=context.descriptor->startupSceneId;
                return loadLocation(activeScene_,outError);
            }
        }
        weatherAudio_=std::make_unique<cyberpunk::environment::WeatherAudio>(env::get("PHLOSION_WEATHER_AUDIO_OUTPUT").value_or(env::get("PHLOSION_BATTLE_AUDIO_OUTPUT").value_or("1"))!="0");
        if(!battleMode_) {
            const auto settings = cyberpunk::field::configuredCameraSettings();
            session_ = encounterMode_ ?
                std::make_unique<cyberpunk::field::ExplorationSession>(cyberpunk::field::loadOutskirtEncounterScene(), automation_) :
                std::make_unique<cyberpunk::field::ExplorationSession>(caseName, automation_, settings);
            session_->setTrace(env::get("PHLOSION_EXPLORATION_TRACE").value_or(""));
            presentation_=std::make_unique<cyberpunk::field::presentation::ExplorationPresentation>(
                session_->caseName()=="outskirt" || encounterMode_, session_->encounterScene());
        }
        if(battleMode_ || encounterMode_) {
            auto inputs=cyberpunk::battle::presentation::BattleConstructionInputs::fromEnvironment();
            if(presentation_) inputs.rainCover=presentation_->rainCover();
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
        if(layoutEditor_.available()) {
            auto pose=session_->cameraPose();
            glm::mat4 vp(1);
            const bool planView=layoutEditor_.planView&&!viewingActorCamera_;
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
                const float pitch=glm::radians(glm::mix(20.f,90.f,overhead));
                const glm::vec3 back{0,std::sin(pitch),std::cos(pitch)};
                pose.lookTarget={target.x,glm::mix(target.y,0.f,overhead),target.z};
                pose.position=pose.lookTarget+back*glm::mix(distance,75.f,overhead);
                pose.forward=-back;pose.up={0,back.z,-back.y};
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
            presentation_->draw(*c.renderer,*session_,c.surfaceWidth,c.surfaceHeight,environment,worldEnvironment_->rainSnapshot(),
                &pose,glm::value_ptr(vp),true,1,layoutEditor_.propsDraft(),std::span(layoutEditor_.draft().actors));
            if(!viewingActorCamera_) layoutEditor_.drawGuides(*c.renderer,vp,c.surfaceWidth,c.surfaceHeight);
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
        if(selected_)resetGamePreview();
        selected_=true;return true;
    }
    bool gamePreviewReady() const noexcept override {return ready_;}
    const char* sceneParent(std::string_view id) const noexcept {
        const auto parts=editorStationAssembly();
        const auto child=std::ranges::find(parts,id,[](const auto& part){return std::string_view(part.id);});
        return child==parts.end()?nullptr:child->parentId;
    }
    bool beginEditorSceneView(engine::editor::EditorSceneCameraPose& pose) const {
        if(activeScene_!="fixture/scene"||!layoutEditor_.available()) return false;
        pose.position=coordinates(stationHomePosition());
        pose.target=coordinates(stationPlanTarget);
        pose.verticalFovDegrees=stationPlanFov;
        return true;
    }
    bool editorBounds(std::string_view id,engine::editor::EditorSceneWorldBounds& bounds) const {
        for(std::size_t i=0;i<layoutObjectCount();++i) {
            const auto object=layoutObject(i);
            if(object.stableId&&id==object.stableId) {
                bounds.minimum=object.boundsMinimum;
                bounds.maximum=object.boundsMaximum;
                return true;
            }
        }
        return false;
    }
    std::size_t layoutObjectCount() const noexcept override { return layoutEditor_.count()+editorStationAssembly().size(); }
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
        const auto parts=editorStationAssembly();
        if(i-editableCount>=parts.size()) return {};
        const auto& part=parts[i-editableCount];
        const auto bounds=localTerrainBounds(part).value_or(std::pair{part.minimum,part.maximum});
        engine::editor::EditorProjectLayoutObject object{
            .stableId=part.id,.displayName=part.label,.typeName="Static Mesh",
            .coordinateSystem="World metres (X / height / Z)",
            .reason="Part of the prepared station assembly.",
            .categoryPath=part.folder,.prefabAssetId=part.assetId,
            .inspectorTitle=part.label,.inspectorSummary="Original station part from the prepared environment.",
            .viewportHint="Frame this part or browse its reusable source asset.",.capabilities=0u,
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
    bool reparentLayoutObject(const engine::editor::EditorProjectLayoutObjectCommand& command,std::string* error) override {
        return layoutEditor_.stageFolderMove(command,error)&&saveLayoutDraft(error);
    }
    bool canUndoSceneEdit() const noexcept override { return layoutEditor_.canUndo(); }
    bool canRedoSceneEdit() const noexcept override { return layoutEditor_.canRedo(); }
    bool undoSceneEdit(std::string* error) override { return layoutEditor_.stageHistory(false,error)&&saveLayoutDraft(error); }
    bool redoSceneEdit(std::string* error) override { return layoutEditor_.stageHistory(true,error)&&saveLayoutDraft(error); }
    engine::editor::EditorProjectCommand actorDetails(const char* id) const {
        actorFields_=layoutEditor_.actorFields(id?id:"");
        return {.fields=actorFields_.data(),.fieldCount=actorFields_.size()};
    }
    bool setActorDetail(const char* id,const engine::editor::EditorProjectCommandValue& value,std::string* error) {
        return layoutEditor_.stageActorField(id?id:"",value,error)&&saveLayoutDraft(error);
    }
    bool actorCameraPose(const char* id,engine::editor::EditorSceneCameraPose& pose) const {
        const auto* actor=layoutEditor_.actor(id?id:"");
        const auto* camera=actor&&actor->enabled?std::get_if<cyberpunk::field::StationCamera>(&actor->settings):nullptr;
        if(!camera) return false;
        pose.position=coordinates(actor->position);
        pose.target=coordinates(actor->position+cyberpunk::field::stationCameraForward(*camera)*8.f);
        pose.verticalFovDegrees=camera->fieldOfView;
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
            }
            if(scene->story) for(const auto& actor:scene->story->actors) add(actor.model);
            for(const auto& asset:referenceAssets_)
                if(models.contains(std::filesystem::path(asset.path).lexically_normal())) used.push_back(asset.id);
        }
        records=nlohmann::json{{"library_ids",library},{"used_ids",used}}.dump();
    }
    std::size_t assetCount() const noexcept override {
        const auto parts=editorStationAssembly();
        return cyberpunk::editor::battlePreviewAssets().size()+soundAssets_.size()+referenceAssets_.size()+std::size_t(scrubSource()!=nullptr)
            +std::size_t(canPlaceStationProp())
            +(canPlaceStationProp()?cyberpunk::field::stationActorPresets().size():0)
            +stationSurfaces_.size()+std::size_t(hasStationEnvironment())+static_cast<std::size_t>(std::ranges::count_if(parts,[this](const auto& part) {
                return presentation_->stationAssetPart(part.assetId)==&part;
            }));
    }
    engine::editor::EditorProjectAsset asset(std::size_t index) const noexcept override {
        const auto previewCount=cyberpunk::editor::battlePreviewAssets().size();
        if(index<previewCount) return assetPreview_.asset(index);
        index-=previewCount;
        if(canPlaceStationProp()) {
            const auto presets=cyberpunk::field::stationActorPresets();
            if(index<presets.size()) {
                const auto& preset=presets[index];
                const bool camera=std::holds_alternative<cyberpunk::field::StationCamera>(preset.settings);
                const bool light=std::holds_alternative<cyberpunk::field::StationAreaLight>(preset.settings);
                return {preset.id,preset.name,camera?"Camera Rig":light?"Area Light":"Weather Preset",preset.folder,
                    preset.id,camera?"Place a camera and view the scene through it.":light?"Place an adjustable rectangular light.":
                    "Apply starting weather and time to the World Environment actor.",false,true};
            }
            index-=presets.size();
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
                        entry.description,true,cyberpunk::field::stationMeshPropKind(entry.id).has_value()};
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
        if(asset==stationScrub.id&&scrubSource()) {
            return assetPreview_.selectScene(stationScrub,presentation_->scrubPreview(),{},error);
        }
        if(asset==stationEnvironmentAssetId && hasStationEnvironment()) {
            // Frame the authored station buildings and forecourt inside the larger terrain export.
            const cyberpunk::editor::ScenePreviewBounds stationBounds{{-7,1,-22},23};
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
        if (encounter_) {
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
        if(encounter_ && encounter_->prewarmView(*c.renderer,c.surfaceWidth,c.surfaceHeight,environment,rain)) {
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
            if(encounterMode_)cyberpunk::field::presentation::writeEncounterHandshake(env::get("PHLOSION_EXPLORATION_HANDSHAKE").value_or(""),"editor",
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
    bool canPlaceStationProp() const noexcept { return activeScene_=="fixture/scene" && layoutEditor_.available(); }
    bool hasStationEnvironment() const noexcept { return canPlaceStationProp() && presentation_ && presentation_->outdoorAsset(); }
    const char* scrubSource() const noexcept { return hasStationEnvironment()?presentation_->scrubSource():nullptr; }
    bool canDressForecourt() const noexcept {
        return scrubSource()&&presentation_->stationAssetPart(cyberpunk::field::stationDesertStoneAssetId);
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

    bool placeStationProp(const char* id,std::optional<glm::vec2> position,std::string* created,std::string* error) {
        if(created) created->clear();
        const std::string_view asset=id?id:"";
        if(canPlaceStationProp()) if(const auto* preset=cyberpunk::field::stationActorPreset(asset)) {
            std::string placed;
            if(!layoutEditor_.stageActor(*preset,position,&placed,error)||!saveLayoutDraft(error)) return false;
            if(created) *created=std::move(placed);
            return true;
        }
        const auto kind=cyberpunk::field::stationMeshPropKind(asset);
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

    bool saveLayoutDraft(std::string* error) {
        if(!layoutEditor_.hasDraft()) { if(error) error->clear();return true; }
        const auto* current=session_?session_->encounterScene():nullptr;
        if(layoutEditor_.onlyPropsChanged() && current && current->layout && layoutEditor_.savesTo(current->layoutPath))
            return savePropDraft(error);
        if(layoutEditor_.onlyActorsChanged()&&current&&current->layout&&layoutEditor_.savesTo(current->layoutPath))
            return saveActorDraft(*current->layout,error);
        if(loadLocation(activeScene_,error,&layoutEditor_.draft())) return true;
        layoutEditor_.cancel();
        return false;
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

    bool loadLocation(const std::string& id,std::string* error,const cyberpunk::field::StationLayout* unsavedLayout=nullptr) {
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
            const auto sessionStarted = loadTimestamp();
            auto session=std::make_unique<cyberpunk::field::ExplorationSession>(
                cyberpunk::field::loadOutskirtEncounterScene(inputs,unsavedLayout),automation_);
            session->setTrace(env::get("PHLOSION_EXPLORATION_TRACE").value_or(""));
            const auto sessionReady = loadTimestamp();
            auto presentation=std::make_unique<cyberpunk::field::presentation::ExplorationPresentation>(
                true,session->encounterScene(),rainStyle,presentation_?presentation_->rainCover():nullptr);
            std::vector<cyberpunk::editor::StationSurfaceAsset> stationSurfaces;
            const auto& outdoor=presentation->outdoorAsset();
            if(id=="fixture/scene"&&outdoor) {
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
            auto castAssets=battleCastAssetIds(battleInputs,projectRoot_);
            const bool eagerBattle=env::flagEnabled("PHLOSION_CYBERPUNK_EAGER_BATTLE_PREPARATION");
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
            if(id!=activeScene_) layoutEditor_.planView=!comparison;
            // Keep the current scene usable if any replacement input fails to load.
            encounter_.reset();
            presentation_.reset();
            session_.reset();
            session_=std::move(session);
            presentation_=std::move(presentation);
            stationSurfaces_=std::move(stationSurfaces);
            battleCastAssets_=std::move(castAssets);
            encounter_=std::move(encounter);
            pendingEncounter_.reset();
            if (!eagerBattle) pendingEncounter_.emplace(std::move(battleInputs));
            ready_=false;
            weatherAudio_=std::move(audio);worldEnvironment_=std::move(world);
            comparison_=comparison;comparisonSource_=std::move(source);
            activeScene_=std::move(loadedId);
            locationName_=std::move(locationName);
            resetPreviewControls();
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
        return encounter_ ? encounter_->activeBattle() : nullptr;
    }
    std::array<int,4> battleViewport_{0,0,0,0};
    bool automation_=false,ready_=false,selected_=false,battleMode_=false,encounterMode_=false;
    int frames_=0;
    std::chrono::steady_clock::time_point cameraUpdateTime_{};
    cyberpunk::editor::BattleAssetPreview assetPreview_;
    std::vector<SoundAsset> soundAssets_;
    std::vector<ReferenceAsset> referenceAssets_;
    std::filesystem::path projectRoot_;
    std::vector<std::string> battleCastAssets_;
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
PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorSceneActorTools* phlosionEditorSceneActorToolsV1(){return &sceneActorTools;}
PHLOSION_EDITOR_PROJECT_EXPORT const char* phlosionEditorSceneParentV1(const engine::editor::IEditorProjectRuntime* runtime,const char* id) {
    return id?static_cast<const Runtime*>(runtime)->sceneParent(id):nullptr;
}
PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionDescribeEditorAssetPartsV1(const engine::editor::IEditorProjectRuntime* runtime,
    const char* id,std::string* records) {
    return id&&records&&static_cast<const Runtime*>(runtime)->describeAssetParts(id,*records);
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
