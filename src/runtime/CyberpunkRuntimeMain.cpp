#define SDL_MAIN_HANDLED
#include "engine/assets/ResourceBank.h"
#include "game/settings/GraphicsMenu.h"
#include "engine/render/ShaderPreparation.h"
#include "engine/render/IWorldSurfaceBuffer.h"
#include <fstream>
#include "ProjectRendererPolicy.h"
#include "engine/render/LegacyOpenGL.h"
#include "engine/platform/SdlPreparationProgress.h"
#include "game/battle/BattleEncounter.h"
#include "game/battle/presentation/BattlePerformance.h"
#include "game/field/presentation/ExplorationPresentation.h"
#include "engine/input/SdlInputReplay.h"
#include "game/environment/WorldEnvironmentInput.h"
#include "game/environment/WeatherControls.h"
#include "game/environment/OutskirtReflections.h"
#include "game/environment/WorldEnvironmentDiagnostics.h"
#include "game/environment/WeatherAudio.h"
#include "engine/core/Environment.h"
#include "engine/platform/Window.h"
#include "engine/render/D3D12RenderBackend.h"
#include "engine/render/OpenGLRenderBackend.h"
#include "engine/render/VulkanRenderBackend.h"
#include <glad/glad.h>
#include <chrono>
#include <iostream>

namespace {
struct Arguments { std::string api="auto",caseName="walk",replay,handshake,trace,quality,poseTrace; int width=960,height=540,frames=0;bool hidden=false; };
struct Graphics {
    std::unique_ptr<Window> window;
    std::unique_ptr<IRenderBackend> renderer;
};

Graphics createGraphics(const Arguments& arguments, const engine::render::WorldMaterialProfile& profile) {
    Graphics graphics;
    if (arguments.api == "d3d12") {
#if defined(_WIN32)
        graphics.window = std::make_unique<Window>("Phlosion Exploration",
                                                   arguments.width,
                                                   arguments.height,
                                                   Window::GraphicsApi::Native,
                                                   false,
                                                   !arguments.hidden);
        int width = 0;
        int height = 0;
        graphics.window->getDrawableSize(width, height);
        engine::render::PreparationProgressScope progress(engine::platform::preparationWindowProgress(graphics.window->getSDLWindow()));
        graphics.renderer = std::make_unique<D3D12RenderBackend>(
            graphics.window->getSDLWindow(), std::max(1, width),
            std::max(1, height), false, std::string{}, profile);
        return graphics;
#else
        throw std::runtime_error("D3D12 is only available on Windows.");
#endif
    }
    if (arguments.api == "vulkan") {
        graphics.window = std::make_unique<Window>("Phlosion Exploration",
                                                   arguments.width,
                                                   arguments.height,
                                                   Window::GraphicsApi::Vulkan,
                                                   false,
                                                   !arguments.hidden);
        int width = 0;
        int height = 0;
        graphics.window->getDrawableSize(width, height);
        engine::render::PreparationProgressScope progress(engine::platform::preparationWindowProgress(graphics.window->getSDLWindow()));
        graphics.renderer = std::make_unique<VulkanRenderBackend>(
            graphics.window->getSDLWindow(), std::max(1, width),
            std::max(1, height), false, std::string{}, profile);
        return graphics;
    }
    if (arguments.api != "opengl") {
        throw std::runtime_error("unknown exploration backend: " +
                                 arguments.api);
    }
    graphics.window = std::make_unique<Window>("Phlosion Exploration",
                                               arguments.width,
                                               arguments.height,
                                               Window::GraphicsApi::OpenGL,
                                               false,
                                               !arguments.hidden);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(SDL_GL_GetProcAddress))) {
        throw std::runtime_error(
            "Failed to initialize GLAD for the exploration runtime.");
    }
    graphics.renderer = engine::render::createLegacyOpenGLBackend();
    return graphics;
}



}
int main(int argc,char** argv) {
    const auto startupBegin=std::chrono::steady_clock::now();
    try {
        Arguments a;
        if (const auto renderer = engine::env::get("PHLOSION_EXPLORATION_API"); renderer && !renderer->empty()) {
            a.api = *renderer;
        }
        for(int i=1;i<argc;++i) {
            const std::string v=argv[i]; auto value=[&](const char* prefix){return v.substr(std::strlen(prefix));};
            if(v.starts_with("--api="))a.api=value("--api=");
            else if(v.starts_with("--quality="))a.quality=value("--quality=");
            else if(v.starts_with("--case="))a.caseName=value("--case=");
            else if(v.starts_with("--input-replay="))a.replay=value("--input-replay=");
            else if(v.starts_with("--handshake="))a.handshake=value("--handshake=");
            else if(v.starts_with("--trace="))a.trace=value("--trace=");
            else if(v.starts_with("--pose-trace="))a.poseTrace=value("--pose-trace=");
            else if(v.starts_with("--width="))a.width=std::stoi(value("--width="));
            else if(v.starts_with("--height="))a.height=std::stoi(value("--height="));
            else if(v.starts_with("--frames="))a.frames=std::stoi(value("--frames="));
            else if(v=="--hidden")a.hidden=true;
            else throw std::runtime_error("Unknown argument: "+v);
        }
        if(a.width<64||a.width>4096||a.height<64||a.height>4096||a.frames<0||a.frames>10000)throw std::runtime_error("Invalid window/frame bounds");
        std::ofstream poseTrace;
        if (!a.poseTrace.empty()) {
            poseTrace.open(a.poseTrace);
            if (!poseTrace) throw std::runtime_error("Cannot open field pose trace");
        }
        cyberpunk::settings::initializeGraphicsSettings(a.quality.empty()?std::nullopt:std::optional(a.quality));
        const auto candidates = engine::render::rendererCandidates(projectRendererPolicy(), a.api);
        engine::render::WorldMaterialProfile initialProfile;
        if (a.caseName == "outskirt-battle" || a.caseName == "outskirt-encounter") {
            engine::render::ShaderPreparationScope trace("startup", "material-profile");
            const auto projectRoot = engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT");
            const auto materialPath = engine::env::get("PHLOSION_BATTLE_WORLD_MATERIAL_PROFILE");
            if (projectRoot && !materialPath)
                throw std::runtime_error("Native battle Pokemon need the project material profile");
            if (materialPath) {
                if (!projectRoot) throw std::runtime_error("Battle material profile needs the project root");
                initialProfile = engine::render::loadWorldMaterialProfile(
                    *projectRoot, *materialPath);
            }
        }
        cyberpunk::settings::configureGraphicsMaterialProfile(initialProfile);
        Graphics graphics;
        std::string errors;
        for (const auto& candidate : candidates) {
            a.api = candidate;
            try { engine::render::ShaderPreparationScope trace("startup", "renderer"); graphics = createGraphics(a, initialProfile); break; }
            catch (const engine::render::PreparationCancelled&) { throw; }
            catch (const std::exception& error) { errors += candidate + ": " + error.what() + "; "; }
        }
        if (!graphics.renderer) throw std::runtime_error("No requested/enrolled renderer could start: " + errors);
        if (!errors.empty()) std::cerr << "[Renderer] " << errors << "using enrolled renderer " << a.api << '\n';
        auto& renderer=*graphics.renderer;
        engine::render::PreparationProgressScope progress(engine::platform::preparationWindowProgress(graphics.window->getSDLWindow()));
        renderer.setVSyncEnabled(!a.hidden);
        if(a.api!=renderer.backendId())throw std::runtime_error("Unexpected renderer fallback");
        int width=a.width,height=a.height;renderer.onResize(width,height);renderer.prewarmWorldRenderAssets();
        {
            engine::assets::ResourceBank assetBank;
            engine::assets::ResourceBankScope assetPreparation(assetBank);
            std::unique_ptr<engine::input::SdlInputReplay> replay;
            if(!a.replay.empty())replay=std::make_unique<engine::input::SdlInputReplay>(a.replay);
            const bool battleMode = a.caseName == "outskirt-battle";
            const bool encounterMode = a.caseName == "outskirt-encounter";
            if (battleMode && replay) throw std::runtime_error("Battle preview does not accept an input replay");
            std::unique_ptr<cyberpunk::field::ExplorationSession> session;
            std::unique_ptr<cyberpunk::field::presentation::ExplorationPresentation> presentation;
            if (!battleMode) {
                engine::render::ShaderPreparationScope trace("startup", "field-assets");
                const auto settings = cyberpunk::field::configuredCameraSettings();
                session = encounterMode ?
                    std::make_unique<cyberpunk::field::ExplorationSession>(cyberpunk::field::loadOutskirtEncounterScene(), replay != nullptr) :
                    std::make_unique<cyberpunk::field::ExplorationSession>(a.caseName, replay != nullptr, settings);
                session->setTrace(a.trace);
                const auto localRoot = std::filesystem::current_path();
                const auto projectRoot = std::filesystem::is_directory(localRoot/"config/landscape-materials")
                    ? localRoot : std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or("."));
                presentation = std::make_unique<cyberpunk::field::presentation::ExplorationPresentation>(
                    a.caseName == "outskirt" || encounterMode, session->encounterScene(),
                    cyberpunk::environment::configuredRainStyle(), nullptr, projectRoot);
            }
            std::unique_ptr<cyberpunk::battle::BattleEncounter> encounter;
            if (battleMode || (encounterMode && !session->encounterScene()->authoredOnly())) {
                engine::render::ShaderPreparationScope trace("startup", "battle-assets-prewarm");
                auto inputs=cyberpunk::battle::presentation::BattleConstructionInputs::fromEnvironment();
                if (presentation) inputs.rainCover=presentation->rainCover();
                encounter = std::make_unique<cyberpunk::battle::BattleEncounter>(session.get(),
                    !a.hidden || engine::env::get("PHLOSION_BATTLE_AUDIO_OUTPUT").value_or("0") == "1",inputs);
                encounter->prewarm(renderer);
            }
            auto worldEnvironment=cyberpunk::environment::configuredWorldEnvironment();
            if(session&&session->encounterScene()&&session->encounterScene()->layout)
                if(const auto* weather=cyberpunk::field::stationWeather(session->encounterScene()->layout->actors))
                    cyberpunk::environment::applyStationWeather(worldEnvironment,*weather);
            cyberpunk::environment::WeatherAudio weatherAudio(engine::env::get("PHLOSION_WEATHER_AUDIO_OUTPUT").value_or(a.hidden?"0":"1")!="0");
            if (presentation) { engine::render::ShaderPreparationScope trace("startup", "atmosphere-prewarm"); presentation->prewarmAtmosphere(renderer); }
            auto* battle = encounter ? encounter->activeBattle() : nullptr;
            engine::editor::EditorSdlGameInputContext context;context.windowId=SDL_GetWindowID(graphics.window->getSDLWindow());
            context.windowFocused=(SDL_GetWindowFlags(graphics.window->getSDLWindow())&SDL_WINDOW_INPUT_FOCUS)!=0;
            context.activeGameViewport=true;context.viewportFocused=true;context.viewportHovered=true;context.playing=true;
            cyberpunk::settings::GraphicsMenu graphicsMenu;
            cyberpunk::environment::WeatherControls weatherControls;
            const bool graphicsControls=battleMode||encounterMode||a.caseName=="outskirt";
            bool running=true;int frame=0;
            double accumulator=0;auto previous=std::chrono::steady_clock::now();
            if (battle && !a.hidden)
                graphics.window->setTitle("Outskirt Battle | WASD move | Q/E down/up | RMB look | Shift fast | wheel dolly | R reset | P pause");
            const int capture=std::stoi(engine::env::get("PHLOSION_BACKEND_SCREENSHOT_FRAME").value_or("160"));
            const int drawFrom = std::stoi(engine::env::get("PHLOSION_EXPLORATION_CAPTURE_DRAW_FROM").value_or("0"));
            auto lastAssetTrim=std::chrono::steady_clock::now();
            while(running && (a.frames==0||frame<a.frames)) {
                const auto loadingNow=std::chrono::steady_clock::now();
                if(loadingNow-lastAssetTrim>std::chrono::seconds(1)){assetBank.trim();lastAssetTrim=loadingNow;}
                cyberpunk::battle::presentation::BattlePerformance frameTrace("host-frame", frame+1);
                ++frame; const auto now=std::chrono::steady_clock::now();
                const double elapsed=std::chrono::duration<double>(now-previous).count();
                constexpr auto tickSeconds = cyberpunk::field::fixedDeltaSeconds;
                double delta=(replay || (battle && a.hidden)) ? tickSeconds : elapsed;
                bool worldChanged = frame == 1;
                if (worldChanged && !replay && !a.hidden) delta = 0;
                previous=now;
                {
                cyberpunk::battle::presentation::BattlePerformance inputTrace("host-input",frame);
                graphicsMenu.setBattleMode(bool(battle));weatherControls.setBattleMode(bool(battle));
                context.viewport={0,0,width,height}; if(replay)replay->frame(context);if(session&&!battle)session->begin(weatherControls.inputContext(graphicsMenu.inputContext(context)));
                if(battle)battle->beginMenuInput(weatherControls.inputContext(graphicsMenu.inputContext(context)));
                if(battle)battle->setNavigationEnabled(!graphicsMenu.isOpen()&&!weatherControls.isOpen()&&context.windowFocused&&
                    (!battle->usesRules()||!context.paused));
                SDL_Event e{};while(SDL_PollEvent(&e)) {
                    if(replay && !replay->acceptsEvent(e))continue;
                    if(e.type==SDL_QUIT)running=false;
                    if(e.type==SDL_WINDOWEVENT && e.window.windowID==context.windowId) {
                        if(e.window.event==SDL_WINDOWEVENT_FOCUS_LOST)context.windowFocused=false;
                        if(e.window.event==SDL_WINDOWEVENT_FOCUS_GAINED)context.windowFocused=true;
                        if(e.window.event==SDL_WINDOWEVENT_SIZE_CHANGED) {graphics.window->getDrawableSize(width,height);width=std::max(1,width);height=std::max(1,height);renderer.onResize(width,height);}
                    }
                    if(graphicsControls&&!graphicsMenu.isOpen()&&weatherControls.event(worldEnvironment,context,e))continue;
                    if(graphicsControls&&graphicsMenu.event(context,e)) {
                        if(graphicsMenu.isOpen())weatherControls.close();
                        continue;
                    }
                    if(graphicsMenu.isOpen())continue;
                    if(weatherControls.isOpen())continue;
                    const auto gameContext=weatherControls.inputContext(graphicsMenu.inputContext(context));
                    if (cyberpunk::environment::environmentEvent(worldEnvironment,gameContext,e)) continue;
                    if(battle)battle->menuInputEvent(context,e);
                    if(e.type==SDL_KEYDOWN && !e.key.repeat && e.key.windowID==context.windowId) {
                        if(e.key.keysym.sym==SDLK_ESCAPE) {
                            if(battle){if(!battle->usesRules()&&context.windowFocused)battle->cancel();}else if (!session || !session->fieldMenu()) running=false;
                        }
                        if(battle&&!battle->usesRules()&&context.windowFocused&&!context.paused&&
                           (e.key.keysym.sym==SDLK_SPACE||e.key.keysym.sym==SDLK_RETURN))battle->skip();
                        if(battle&&context.windowFocused&&(!battle->usesRules()||!context.paused)&&
                           e.key.repeat==0&&e.key.keysym.sym==SDLK_r){
                            encounter->restartBattle();accumulator=0;delta=0;
                            worldChanged=true;
                        }
                        if(!replay&&e.key.keysym.sym==SDLK_p)context.paused=!context.paused;
                    }
                    if(battle&&!battle->usesRules()&&context.windowFocused&&!context.paused&&e.type==SDL_CONTROLLERBUTTONDOWN) {
                        if(e.cbutton.button==SDL_CONTROLLER_BUTTON_B)battle->cancel();
                        if(e.cbutton.button==SDL_CONTROLLER_BUTTON_A)battle->skip();
                    }
                    if(battle) {
                        battle->setNavigationEnabled(!graphicsMenu.isOpen()&&!weatherControls.isOpen()&&context.windowFocused&&
                            (!battle->usesRules()||!context.paused));
                        const bool inside = e.type==SDL_MOUSEBUTTONDOWN || e.type==SDL_MOUSEBUTTONUP
                            ? e.button.x>=0&&e.button.y>=0&&e.button.x<width&&e.button.y<height
                            : e.type==SDL_MOUSEMOTION
                                ? e.motion.x>=0&&e.motion.y>=0&&e.motion.x<width&&e.motion.y<height
                                : true;
                        battle->navigationEvent(e,context.windowId,inside);
                    }
                    if(session&&!battle)session->event(gameContext,e);
                }
                if(session&&!battle)session->end(weatherControls.inputContext(graphicsMenu.inputContext(context)));
                if(battle)battle->endMenuInput(weatherControls.inputContext(graphicsMenu.inputContext(context)));
                if(battle&&!graphicsMenu.isOpen()&&!weatherControls.isOpen())battle->navigationFrame(static_cast<float>(std::min(.05, delta)));
                }
                {
                cyberpunk::battle::presentation::BattlePerformance updateTrace("host-update",frame);
                if(graphicsMenu.isOpen()||!engine::editor::gameInputEnabled(context))weatherAudio.suspend();
                if(context.playing&&!context.paused&&!graphicsMenu.isOpen()) {
                    accumulator+=delta;int ticks=0;
                    const int catchupLimit=battle?120:4;
                    while(accumulator+1e-12>=tickSeconds&&ticks<catchupLimit) {
                        const float shelter=session && session->indoors()?1.f: battle?battle->weatherShelter():
                            presentation && session?presentation->weatherShelter(session->cameraPose().position):0.f;
                        const auto stormWind=worldEnvironment.windMetresPerSecond();
                        const glm::vec3 acousticWind(stormWind[0],0,stormWind[1]);
                        const auto acousticFrame=battle?battle->weatherAudioFrame(acousticWind):
                            presentation && session?presentation->weatherAudioFrame(session->cameraPose(),session->indoors(),acousticWind):cyberpunk::environment::WeatherAudioFrame{};
                        worldEnvironment.setWeatherObserver({acousticFrame.position.x,acousticFrame.position.y,acousticFrame.position.z},
                            acousticFrame.indoors,cyberpunk::settings::graphicsSettings().particleLighting);
                        worldEnvironment.advance(tickSeconds,engine::editor::gameInputEnabled(context));
                        weatherAudio.advance(tickSeconds,worldEnvironment.snapshot(),shelter,engine::editor::gameInputEnabled(context),worldEnvironment.rainSnapshot().profile.audio,acousticFrame);
                        if (encounter) {
                            const bool changed = encounter->tick({0,0,width,height});
                            battle = encounter->activeBattle();
                            if (changed) {
                                presentation->invalidateMotionHistory();
                                worldChanged=true;accumulator=0;break;
                            }
                        } else session->tick();
                        accumulator=std::max(0.0,accumulator-tickSeconds);++ticks;
                    }
                    if(ticks==4&&!battle)accumulator=0;
                }
                }
                if(presentation||battle)dynamic_cast<IWorldDirectionalShadow&>(renderer).prewarmWorldSunShadows(cyberpunk::settings::graphicsSettings().sunShadows);
                renderer.beginFrame(.035f,.05f,.085f,1);
                if (replay && !battle && frame < drawFrom) { renderer.endFrame(); continue; }
                renderer.beginWorldSceneColorPass(width,height);
                const auto environment = worldEnvironment.snapshot((replay || a.hidden) ? 0 :
                    std::clamp(accumulator,0.0,tickSeconds),engine::editor::gameInputEnabled(context));
                const auto rain = worldEnvironment.rainSnapshot((replay || a.hidden) ? 0 :
                    std::clamp(accumulator,0.0,tickSeconds),engine::editor::gameInputEnabled(context));
                if(encounter && encounter->prewarmView(renderer,width,height,environment,rain)) {
                    renderer.endWorldSceneColorPass();
                    renderer.beginWorldSceneColorPass(width,height);
                    renderer.endWorldSceneColorPass();
                    renderer.endFrame();
                    previous=std::chrono::steady_clock::now();
                    continue; // Finish this loading frame before drawing the playable field.
                }
                if(battle && presentation && battle->needsSceneSnapshot()) {
                    // Keep the outgoing snapshot on the ordinary shared-surface renderer.
                    presentation->draw(renderer,*session,width,height,environment,rain);
                    battle->seedSceneSnapshot(renderer);
                    renderer.endFrame();
                    previous=std::chrono::steady_clock::now();
                    continue; // The next frame starts playback from this completed snapshot.
                }
                if(battle)battle->draw(renderer,encounter->ticks(),width,height,true,
                    (replay || a.hidden) ? 0.0 : std::clamp(accumulator,0.0,tickSeconds),environment,rain);
                else presentation->draw(renderer,*session,width,height,environment,rain);

                if (!a.poseTrace.empty() && !battle) {
                    const auto state = presentation->animationState(true);
                    if (!state.empty() && !state.at("state").get_ref<const std::string&>().empty()) {
                        if (state.at("pose_layers") != 0)
                            throw std::runtime_error("Field pose trace requires animation without override layers");
                        nlohmann::json pose{{"frame", frame}, {"base", state.at("base_clip_name")},
                            {"seconds", state.at("base_seconds")}};
                        if (state.at("target_clip").get<int>() >= 0) {
                            pose["target"] = state.at("target_clip_name");
                            pose["target_seconds"] = state.at("target_seconds");
                            pose["weight"] = state.at("weight");
                        }
                        if (state.contains("cloth")) pose["cloth"] = state.at("cloth");
                        if (state.contains("hair_wind")) pose["hair_wind"] = state.at("hair_wind");
                        poseTrace << pose.dump() << '\n';
                    }
                }
                if(!battle)session->drawFieldMenuWorld(renderer,width,height);
                const auto temporalPath=engine::env::get("PHLOSION_TEMPORAL_READBACK_PATH").value_or("");
                const bool temporalReadback=frame==capture && !temporalPath.empty();
                auto* temporalSurface=temporalReadback?dynamic_cast<engine::render::IWorldSurfaceBuffer*>(&renderer):nullptr;
                if(temporalReadback && (!temporalSurface || !temporalSurface->resolveWorldTemporalScene() || !temporalSurface->captureWorldTemporalScene()))
                    throw std::runtime_error("Temporal image readback unavailable");
                const auto motionPath=engine::env::get("PHLOSION_MOTION_READBACK_PATH").value_or("");
                const bool motionReadback=frame==capture && !motionPath.empty();
                auto* motionSurface=motionReadback?dynamic_cast<engine::render::IWorldSurfaceBuffer*>(&renderer):nullptr;
                if(motionReadback && (!motionSurface || !motionSurface->captureWorldSurfaceMotion()))
                    throw std::runtime_error("Motion image readback unavailable");
                {
                cyberpunk::battle::presentation::BattlePerformance presentTrace("host-compose-present",frame);
                if(battle)battle->finishScenePass(renderer,encounter->ticks());
                else renderer.endWorldSceneColorPass();
                if(battle)battle->drawOverlay(renderer,width,height);
                else session->drawFieldOverlay(renderer,width,height);
                if(graphicsControls&&!graphicsMenu.isOpen())weatherControls.draw(renderer,width,height,worldEnvironment);
                if(graphicsControls&&!weatherControls.isOpen()){graphicsMenu.setBattleMode(bool(battle));graphicsMenu.draw(renderer,width,height);}
                renderer.endFrame();
                if(frame == 1) std::clog << "[Startup] first_frame_ms="
                    << std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-startupBegin).count() << '\n';
                }
                cyberpunk::battle::presentation::BattlePerformance diagnosticsTrace("host-diagnostics",frame);
                if(temporalReadback) {
                    const auto image=temporalSurface->readWorldTemporalScene();
                    if(image.color.empty()||image.mask.empty()||image.feedback.empty())throw std::runtime_error("Empty temporal diagnostic");
                    std::size_t reactive=0,rejected=0,fullyReactive=0;float maximum=0,minReactive=1;double meanReactive=0;
                    for(const auto& pixel:image.color) {
                        for(float v:pixel)if(!std::isfinite(v))throw std::runtime_error("Nonfinite temporal scene");
                        reactive+=pixel[3]>.1f;fullyReactive+=pixel[3]>=.99f;minReactive=std::min(minReactive,pixel[3]);meanReactive+=pixel[3];maximum=std::max(maximum,std::max({pixel[0],pixel[1],pixel[2]}));
                    }
                    for(const auto& pixel:image.mask)rejected+=pixel[2]>.5f;
                    for(const auto& pixel:image.feedback)for(float v:pixel)if(!std::isfinite(v))throw std::runtime_error("Nonfinite temporal feedback");
                    std::size_t reflectionHits=0;float reflectionMaximum=0;double reflectionConfidence=0;
                    for(const auto& pixel:image.reflection) {
                        for(float v:pixel)if(!std::isfinite(v)||v<0)throw std::runtime_error("Invalid temporal reflection");
                        reflectionHits+=pixel[3]>.05f;reflectionConfidence+=pixel[3];
                        reflectionMaximum=std::max(reflectionMaximum,std::max({pixel[0],pixel[1],pixel[2]}));
                    }
                    std::ofstream out(temporalPath);
                    if(!out)throw std::runtime_error("Cannot write temporal diagnostic");
                    out<<nlohmann::json{{"width",image.width},{"height",image.height},{"pixels",image.color.size()},
                        {"mask_pixels",image.mask.size()},{"history_rejected",rejected},{"reactive_pixels",reactive},{"fully_reactive_pixels",fullyReactive},
                        {"minimum_reactivity",minReactive},{"mean_reactivity",meanReactive/image.color.size()},
                        {"reflection_pixels",image.reflection.size()},{"reflection_hits",reflectionHits},
                        {"reflection_mean_confidence",image.reflection.empty()?0:reflectionConfidence/image.reflection.size()},
                        {"reflection_maximum_radiance",reflectionMaximum},
                        {"reflection_depth_width",image.reflectionDepthWidth},{"reflection_depth_height",image.reflectionDepthHeight},
                        {"maximum_radiance",maximum},{"display_exposure",image.exposure},{"feedback_width",image.feedbackWidth},{"feedback_height",image.feedbackHeight}}.dump(2);
                }
                if(motionReadback) {
                    const auto image=motionSurface->readWorldSurfaceMotion();
                    if(image.identity.empty())throw std::runtime_error("Empty motion readback");
                    nlohmann::json ids=nlohmann::json::object();
                    std::size_t valid=0,moving=0,covered=0;
                    std::array<std::size_t,4> surfaceClasses{},surfaceModels{};
                    for(std::size_t pixel=0;pixel<image.albedo.size();++pixel)
                        if(image.materialClass[pixel]==1 || image.materialClass[pixel]==2)
                            ++surfaceModels.at(image.albedo[pixel]>>30);
                    for(auto c:image.materialClass)++surfaceClasses.at(c);
                    for(std::size_t pixel=0;pixel<image.identity.size();++pixel) {
                        if(!image.identity[pixel])continue;
                        ++covered;const auto& v=image.velocity[pixel];
                        for(float c:v)if(!std::isfinite(c))throw std::runtime_error("Nonfinite native motion");
                        valid+=v[3]>.5f;
                        const bool moved=v[3]>.5f && (std::abs(v[0])+std::abs(v[1])>1e-7f);
                        moving+=moved;
                        auto& row=ids[std::to_string(image.identity[pixel])];
                        if(row.is_null())row={{"pixels",0},{"valid",0},{"moving",0},{"surface_classes",std::array<int,4>{}},{"surface_models",std::array<int,4>{}}};
                        auto& classCount=row["surface_classes"][image.materialClass[pixel]];
                        classCount=classCount.get<int>()+1;
                        if(image.materialClass[pixel]==1 || image.materialClass[pixel]==2) {
                            auto& modelCount=row["surface_models"][image.albedo[pixel]>>30];
                            modelCount=modelCount.get<int>()+1;
                        }
                        row["pixels"]=row["pixels"].get<int>()+1;
                        row["valid"]=row["valid"].get<int>()+int(v[3]>.5f);
                        row["moving"]=row["moving"].get<int>()+int(moved);
                    }
                    std::ofstream out(motionPath);
                    if(!out)throw std::runtime_error("Cannot write motion diagnostic");
                    out<<nlohmann::json{{"width",image.width},{"height",image.height},{"covered",covered},
                        {"valid",valid},{"moving",moving},{"identities",ids},
                        {"surface_classes",surfaceClasses},{"surface_models",surfaceModels},{"surface_texel_bytes",image.surfaceTexelBytes}}.dump(2);
                }
                cyberpunk::environment::traceEnvironment(worldEnvironment,renderer,frame,engine::editor::gameInputEnabled(context),
                    battle ? "battle" : session && session->indoors() ? "interior" : "field",&weatherAudio);
                if(frame==capture) {
                    if(encounterMode&&encounter)cyberpunk::field::presentation::writeEncounterHandshake(a.handshake,"runtime",a.api,
                        *session,*presentation,battle,encounter->ticks(),encounter->count(),encounter->lastOutcome(),
                        renderer,width,height,frame,{0,0,width,height},weatherAudio.state());
                    else if(battle)cyberpunk::battle::presentation::writeBattleHandshake(a.handshake,"runtime",a.api,*battle,renderer,encounter->ticks(),width,height,frame,{0,0,width,height},weatherAudio.state());
                    else cyberpunk::field::presentation::writeHandshake(a.handshake,"runtime",a.api,*session,*presentation,renderer,width,height,frame,weatherAudio.state());
                }
                if(!renderer.handlesPresentation())graphics.window->swapBuffers();
                // Loading and the first present precede the new world's clock.
                // Ordinary slow-frame debt is retained.
                if (worldChanged) previous=std::chrono::steady_clock::now();
                if(!replay&&!battle&&!battleMode&&frame%30==0) {
                    const std::string title=encounterMode
                        ? "Outskirt Stand | WASD / left stick move | Shift / L3 run | E / A talk | Escape / Start menu | P pause"
                        : "Exploration | WASD / left stick | Shift / L3 run | RMB / right stick orbit | wheel / bumpers zoom | R / Back reset | Tab / Start select pad | P pause";
                    graphics.window->setTitle(title+(encounterMode ? (session->canInteract()?" | Talk: E / A":"") :
                        (session->sensorActive()?" | Sensor active":"")));
                }
            }
            if(battle)battle->release();
            if(presentation)presentation->release();
            cyberpunk::battle::presentation::BattlePerformance::flush();
            if (cyberpunk::environment::environmentTraceEnabled()) {
                renderer.beginFrame(0,0,0,1);renderer.endFrame();
                cyberpunk::environment::traceEnvironment(worldEnvironment,renderer,frame,false,"released");
            }
        }
        if (!a.poseTrace.empty()) {
            poseTrace.close();
            if (!poseTrace) throw std::runtime_error("Cannot write field pose trace");
        }
        renderer.shutdown();graphics.renderer.reset();graphics.window.reset();SDL_Quit();return 0;
    }catch(const std::exception& e){cyberpunk::battle::presentation::BattlePerformance::flush();std::cerr<<"[Exploration] FAILED "<<e.what()<<'\n';SDL_Quit();return 1;}
}
