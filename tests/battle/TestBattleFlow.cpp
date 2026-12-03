#define SDL_MAIN_HANDLED
#include "../TestEnvironment.h"
#include "game/battle/presentation/BattlePresentation.h"
#include "engine/render/IWorldDepthControl.h"
#include "engine/render/IWorldSceneRadiance.h"
#include "engine/render/IWorldLocalShadow.h"
#include "engine/render/WorldShadowSchedule.h"
#include "engine/render/IWorldWetSurfaces.h"
#include "engine/render/WorldIndirectLighting.h"
#include "engine/render/IWorldSurfaceBuffer.h"
#include "engine/render/IWorldResourceScope.h"
#include "BattleAssetFixture.h"
#include <SDL.h>
#include <iostream>

using namespace cyberpunk::battle::presentation;
using namespace engine::render;
using Json=nlohmann::json;
namespace fs=std::filesystem;
#define CHECK(x) do { if(!(x))throw std::runtime_error(std::to_string(__LINE__)+": " #x); } while(false)
namespace {
Json read(const fs::path& path){std::ifstream f(path);return Json::parse(f);}
void write(const fs::path& path,const Json& value){std::ofstream f(path);f<<value.dump();CHECK(f.good());}
void environment(const char* name,const std::string& value){CHECK(test_environment::set(name,value.c_str()));}
void record(const Json& event){
    const char* path=std::getenv("CYBERPUNK_FLOW_TRACE");if(!path || !*path)return;
    static std::string current;static std::ofstream file;
    if(current!=path){file.close();file.clear();current=path;file.open(path,std::ios::app);}
    file<<event.dump()<<'\n';file.flush();CHECK(file.good());
}
struct Backend final : IRenderBackend,IWorldDepthControl,IWorldResourceScope,IWorldSceneRadiance,IWorldLocalShadow,IWorldDirectionalShadow,IWorldShadowScheduling,IWorldLocalShadowCache,IWorldWetSurfaces,IWorldIndirectLighting,IWorldSurfaceBuffer {
    bool scopeActive=false;
    bool beginWorldSurfaceBuffer(const float*,int,int)override{return true;}
    bool endWorldSurfaceBuffer()override{return true;}
    void clearWorldSurfaceBuffer()override{}
    bool resolveWorldSurfaceContact(const WorldContactUniforms&)override{return true;}
    bool resolveWorldSurfaceScreenReflection()override{return true;}
    bool showWorldSurfaceBuffer(unsigned)override{return false;}
    bool beginWorldSurfaceCompositionCapture(const float*,int,int,const WorldClusteredLightingView&)override{return true;}
    bool setWorldSurfaceMotion(const WorldMotionMatrix&,std::span<const WorldMotionSample>)override{return true;}
    bool resolveWorldClusteredLighting(const WorldClusteredLightingView&)override{return true;}
    bool beginWorldTemporalScene(const WorldTemporalView&)override{return true;}
    bool resolveWorldTemporalScene()override{return true;}
    bool resolveWorldTemporalReflection(const WorldTemporalReflectionView&)override{return true;}
    bool restoreWorldSurfaceDepth(const WorldContactUniforms&)override{return true;}
    bool beginWorldSurfaceComposition(const WorldContactUniforms&,const WorldClusteredLightingView&)override{return true;}

    bool updateWorldIndirectLighting(const WorldIndirectLightingUpdate&)override{return false;}
    bool prepareWorldIndirectLighting(std::span<const WorldIndirectLightingUpdate>,std::uint64_t)override{return false;}
    bool bindWorldIndirectLighting(const WorldIndirectLightingUpdate&)override{return false;}
    void clearWorldIndirectLighting()override{}
    bool captureWorldIndirectLighting()override{return false;}
    WorldIndirectLightingDiagnostic readWorldIndirectLighting()override{return {};}
    void bindWorldWetSurfaces(const WorldWetSurfaceView* view)override{CHECK(view==nullptr);}
    WorldShadowCacheResult beginWorldStaticShadow(std::uint32_t,const WorldDirectionalShadowView&,WorldShadowCacheKey)override{return WorldShadowCacheResult::Unavailable;}
    bool endWorldStaticShadow()override{return true;}
    void invalidateWorldStaticShadows()override{}
    WorldShadowUpdateQuery queryWorldShadowUpdate(std::span<const std::uint32_t>,std::uint32_t,const WorldDirectionalShadowView&,WorldShadowUpdateKey)const override{return {};}
    bool reuseWorldShadowUpdate(std::uint32_t,const WorldDirectionalShadowView&,WorldShadowUpdateKey)override{return false;}
    void commitWorldShadowUpdate(std::uint32_t,const WorldDirectionalShadowView&,WorldShadowUpdateKey)override{}
    void prewarmWorldLocalShadows() override{}
    void clearWorldLocalShadows() override{}
    bool beginWorldLocalShadow(std::uint32_t,const WorldDirectionalShadowView&) override{return true;}
    bool endWorldLocalShadow() override{return true;}
    bool setWorldSunShadowPlan(const WorldSunShadowPlan&)override{return true;}
    void prewarmWorldDirectionalShadow(std::uint32_t) override{}
    void clearWorldDirectionalShadow() override{}
    bool beginWorldDirectionalShadow(const WorldDirectionalShadowView&) override{return true;}
    bool endWorldDirectionalShadow() override{return true;}
    bool bindWorldResourceAssetGroup(WorldResourceScopeId id,std::uint64_t identity,std::uint64_t limit) override {
        record({"asset-group",id,limit});return identity!=0;
    }
    WorldResourceScopeId createWorldResourceScope(std::uint64_t limit) override{record({"scope-create",limit});return 1;}
    bool beginWorldResourceScope(WorldResourceScopeId id) override{CHECK(id==1 && !scopeActive);scopeActive=true;record({"scope-begin"});return true;}
    bool endWorldResourceScope() override{CHECK(scopeActive);scopeActive=false;record({"scope-end"});return true;}
    bool requestWorldResourceScopeRelease(WorldResourceScopeId id) override{CHECK(id==1 && !scopeActive);record({"scope-release"});return true;}
    bool getWorldResourceScopeStats(WorldResourceScopeId id,WorldResourceScopeStats& out) const override{if(id!=1)return false;out={};out.id=id;return true;}
    WorldResourceStats getWorldResourceStats() const override{return {};}
    const char* backendId() const override{return "flow-recorder";}
    void beginFrame(float,float,float,float) override{} void endFrame() override{}
    void onResize(int,int) override{} void shutdown() override{}
    bool requiresOpenGLContext() const override{return false;}
    bool handlesPresentation() const override{return false;}
    bool clearWorldDepth() override{record({"depth-clear"});return true;}
    void drawWorldIndexedMeshTextured(const WorldMeshVertex*,std::size_t,
        const std::uint32_t*,std::size_t count,const WorldTextureData*,const float*,int,int) override{record({"geometry",count});}
};
std::size_t occurrences(const fs::path& path,const char* kind){
    std::ifstream f(path);std::size_t n=0;for(std::string line;std::getline(f,line);)if(Json::parse(line)[0]==kind)++n;return n;
}
void select(BattlePresentation& battle,const std::string& move){
    battle.menuConfirm();if(move=="struggle")battle.menuNavigate(1);battle.menuConfirm();
    if(move=="bite" || move=="confusion" || move=="quick-attack" || move=="tackle" || move=="headbutt" || move=="struggle")battle.menuConfirm();
    battle.menuConfirm();battle.menuConfirm();battle.menuConfirm();
}
}
int main(int argc,char** argv) try {
    CHECK(argc==6);CHECK(SDL_Init(SDL_INIT_EVENTS)==0);
    const fs::path project=fs::absolute(argv[1]),out=fs::absolute(argv[2]);fs::create_directories(out);
    cyberpunk::battle::test::writeDryWetSurfacePackage(out);
    environment("PHLOSION_BATTLE_POKEMON_ROOT",out.string());
    environment("PHLOSION_VFX_LIBRARY_ROOT",fs::absolute(argv[5]).string());
    auto model=cyberpunk::battle::test::model(out);model["accessors"][1]["max"]={4};
    {std::fstream f(out/"model.bin",std::ios::binary|std::ios::in|std::ios::out);f.seekp(40);
        const auto bits=std::bit_cast<std::uint32_t>(4.f);for(int shift=0;shift<32;shift+=8)f.put(static_cast<char>(bits>>shift));CHECK(f.good());}
    write(out/"model.gltf",model);
    auto scene=read(project/"config/scenes/outskirt_battle_preview.json");
    write(out/"camera.json",read(project/"config/scenes/outskirt_confusion_camera.json"));scene["confusion_camera"]="camera.json";
    for(std::size_t i=0;i<6;++i){auto& actor=scene["actors"][i];
        for(const char* key:{"cry_file","native_object","native_sha256","native_stats","move_animations","confusion_damage_camera_root"})actor.erase(key);
        actor["faint_recall_node_name"]="mesh";
        actor["model"]="model.gltf";actor["idle_animation"]="idle";
        if(i<4){for(const char* name:{"physical","special","damage","faint"})actor[std::string(name)+"_animation"]=name;
            actor["attack_camera_end_seconds"]={{"physical",1}};}
        else if(i==4)actor["gesture_animation"]="gesture";
        if(i<4) actor["cry_file"]="cry.wav";
    }write(out/"scene.json",scene);
    {
        std::ofstream wav(out/"cry.wav",std::ios::binary);
        auto put=[&](unsigned v,int n){for(int i=0;i<n;++i)wav.put(static_cast<char>(v>>(8*i)));};
        wav.write("RIFF",4);put(2436,4);wav.write("WAVEfmt ",8);
        put(16,4);put(1,2);put(1,2);put(48000,4);put(96000,4);
        put(2,2);put(16,2);wav.write("data",4);put(2400,4);
        for(int i=0;i<1200;++i)put(4096,2);
    }
    {std::ofstream f(out/"hud.fixture");f<<"path-validation fixture";}
    for(const char* name:{"umbreon.png","espeon.png","zigzagoon.png","poochyena.png"}){std::ofstream f(out/name);f<<"portrait-path fixture";}
    BattleConstructionInputs input;
    input.fieldPath=(out/"model.gltf").string();input.wesPath=input.fieldPath;input.castScene=(out/"scene.json").string();input.castRoot=out.string();
    input.pokemonRoot=out.string();
    input.rulesPlugin=argv[3];input.vfxPlugin=argv[4];input.vfxLibraryRoot=argv[5];input.automation="1";input.skipArrival="1";
    input.portraitRoot=out.string();input.battleFontAtlas=input.portraitFrameAtlas=input.statusDetailAtlas=input.commandFrameAtlas=
        input.commandFontAtlas=input.moveFontAtlas=input.messageFontAtlas=input.moveTypeAtlas=(out/"hud.fixture").string();
    // Public five-second PCM intentionally outlasts the fixture's four-second
    // particles, proving the action listens to live audio completion.
    const auto sound=out/"utility.wav";
    {
        std::ofstream wav(sound,std::ios::binary);
        auto put=[&](std::uint32_t value,int bytes){
            for(int i=0;i<bytes;++i)wav.put(static_cast<char>(value>>(8*i)));
        };
        wav.write("RIFF",4);put(480036,4);wav.write("WAVEfmt ",8);
        put(16,4);put(1,2);put(1,2);put(48000,4);put(96000,4);
        put(2,2);put(16,2);wav.write("data",4);put(480000,4);
        for(int i=0;i<240000;++i)put(4096,2);
        CHECK(wav.good());
    }
    environment("CYBERPUNK_FLOW_UTILITY_WAV",sound.string());
    const auto shipped=read(project/"config/scenes/outskirt_willie_battle_rules.json");
    Backend backend;
    for(const std::string name:{"bite","confusion","quick-attack","swift","moonlight","morning-sun","reflect","helping-hand","growl","tail-whip","tackle-miss","bite-faint","bite-miss","confusion-miss","confusion-faint","opponent-bite","headbutt","struggle","confusion-immune","swift-mixed","growl-miss","tail-whip-miss","growl-partial","tail-whip-partial"}){
        const std::string move=name=="tackle-miss"?"tackle":
            name=="bite-faint" || name=="bite-miss" || name=="opponent-bite"?"bite":
            name=="confusion-miss" || name=="confusion-faint" || name=="confusion-immune"?"confusion":
            name=="swift-mixed"?"swift":name=="growl-miss" || name=="growl-partial"?"growl":
            name=="tail-whip-miss" || name=="tail-whip-partial"?"tail-whip":name;
        auto rules=shipped;Json selected;
        for(const auto& pokemon:shipped["pokemon"])for(const auto& m:pokemon["moves"])
            if(const auto* cue=cyberpunk::battle::findMovePresentation(m["name"].get<std::string>());cue && cue->id==move)selected=m;
        if(move=="tackle")selected={{"name","Tackle"},{"type","normal"},{"category","physical"},{"power",35},{"accuracy",1},{"pp",99},{"priority",0}};
        if(move=="struggle")selected={{"name","Tackle"},{"type","normal"},{"category","physical"},{"power",35},{"accuracy",100},{"pp",99},{"current_pp",0},{"priority",0}};
        CHECK(!selected.is_null());
        if (name=="bite-miss" || name=="confusion-miss" || name=="growl-miss" || name=="tail-whip-miss") selected["accuracy"]=1;
        const bool partialStat=name=="growl-partial" || name=="tail-whip-partial";
        if(partialStat) selected["accuracy"]=30;
        for(auto& p:rules["pokemon"]){p["max_hp"]=999;p["hp"]=400;p["speed"]=1;
            p["moves"]=Json::array({{{"name","Wait"},{"type","normal"},{"category","physical"},{"power",1},{"accuracy",100},{"pp",99},{"priority",-6}}});}
        const int attacker=name=="opponent-bite"?2:0;
        rules["pokemon"][attacker]["moves"]=Json::array({selected});rules["pokemon"][attacker]["speed"]=999;
        if(name=="bite-faint" || name=="confusion-faint")rules["pokemon"][2]["hp"]=1;
        if(name=="confusion-immune" || name=="swift-mixed") {
            rules["pokemon"][attacker]["moves"][0]["type"]="psychic";
            rules["pokemon"][2]["type"]="dark";rules["pokemon"][3]["type"]="normal";
        }
        write(out/(name+"-rules.json"),rules);input.rulesConfig=(out/(name+"-rules.json")).string();
        const auto events=out/(name+"-events.jsonl");{std::ofstream f(events);}environment("CYBERPUNK_FLOW_TRACE",events.string());
        std::ofstream states(out/(name+"-states.jsonl"));
        {
            BattlePresentation battle(input,false);select(battle,move);
            CHECK(battle.state(0,{0,0,832,468})["rules"]["current_action"]["vfx_cue"]==move);
            CHECK(battle.state(0,{0,0,832,468})["rules"]["current_action"]["actor"]==attacker);
            Json previous=battle.state(0,{0,0,832,468})["rules"];
            const BattleRulesView initial(previous);
            CHECK(initial.move);
            const auto cue = *initial.move;
            if (move=="bite" && cue.playsSuccessSequence()) {
                // Independently qualified PKX/WZX: Umbreon marker100, Zigzagoon130;
                // model starts18 earlier, phase stop control5 later.
                CHECK(cue.attackTick==(attacker==0?154:184));
                CHECK(cue.damageTick==(attacker==0?177:207));
            }
            bool verifiedHandoff=false, verifiedRecipients=false, verifiedFaint=false, verifiedRecall=false;
            bool verifiedAudioTail=false;
            const bool knockout=name=="bite-faint" || name=="confusion-faint";
            const int lastTick=knockout?800:900;
            for(int tick=0;tick<=lastTick;++tick){record({"frame",tick});battle.draw(backend,tick,832,468,false);
                const auto state=battle.state(tick,{0,0,832,468});states<<state.dump()<<'\n';
                const auto& current=state["rules"];
                if(previous["action_index"]!=current["action_index"] || previous["turn"]!=current["turn"]) {
                    CHECK(!state["encounter"]["vfx_active"].get<bool>());
                    if (!verifiedHandoff) {
                        // Source owner/control waits remain binding; live portable effects
                        // can extend resource-driven completion, never explicit stops.
                        if (name=="bite") CHECK(tick==557);
                        if (name=="confusion") CHECK(tick==579);
                        if (knockout) {
                            CHECK(verifiedFaint && verifiedRecall);
                            CHECK(!state["actors"][2]["visible"].get<bool>());
                            CHECK(!state["actors"][2]["faint_recall_active"].get<bool>());
                        }
                        if (!cue.playsSuccessSequence()) CHECK(tick==(cue.failure==cyberpunk::battle::SupportFailure::Miss?176:144));
                        if (cue.playsSuccessSequence() && (move=="reflect" || move=="tail-whip"))
                            CHECK(tick>cue.completionTick);
                    }
                    verifiedHandoff=true;
                }
                if(current["action_index"]==0 && current["action_delay"]==cue.damageTick) {
                    const bool missed=!cue.playsSuccessSequence();
                    CHECK(current["last_move_succeeded"].get<bool>()!=missed);
                    CHECK(state["encounter"]["vfx_active"].get<bool>()!=missed);
                    verifiedRecipients=true;
                }
                if(current["action_index"]==0 && !cue.playsSuccessSequence()) {
                    CHECK(state["actors"][attacker]["animation"]=="idle");
                    CHECK(state["actors"][2]["animation"]=="idle");
                    CHECK(!state["encounter"]["vfx_active"].get<bool>());
                    CHECK(state["encounter"]["audio_voices"]==0);
                    const bool resultCamera=current["action_delay"].get<int>()>=cue.recipientStartTick &&
                        current["current_action"]["targets"].size()==1;
                    CHECK(state["move_camera_phases"].size()==(resultCamera?1:0));
                    if(resultCamera) {
                        const auto& camera=state["move_camera_phases"][0];
                        CHECK(camera["phase"]==2 && camera["subject"]==2 && camera["template_index"]==0);
                        CHECK(camera["start_delay"]==cue.recipientStartTick);
                    }
                }

                if(current["action_index"]==0 && current["utility_effect"].is_object()) {
                    const auto& utility=current["utility_effect"];
                    const auto id=utility["id"].get<std::string>();
                    if(current["action_delay"]==utility["start_tick"]) {
                        CHECK(state["utility_audio_pending"][id].get<bool>());
                        CHECK(state["encounter"]["audio_voices"]==1); // Group recipients share one cue.
                    }
                    if(current["action_delay"].get<int>()==utility["start_tick"].get<int>()+250) {
                        CHECK(state["utility_effects"][id]==0);
                        CHECK(state["utility_audio_pending"][id].get<bool>());
                        CHECK(state["encounter"]["audio_peak"].get<float>()>0);
                        verifiedAudioTail=true;
                    }
                }
                if(partialStat && current["action_index"]==0 && current["utility_effect"].is_object()) {
                    CHECK(current["utility_effect"]["targets"]==Json::array({2}));
                    CHECK(state["actors"][3]["animation"]=="idle");
                    CHECK(state["camera_subject"]==2);
                    CHECK(state["move_camera_phases"].back()["phase"]==2);
                    CHECK(state["move_camera_phases"].back()["template_index"]==0);
                    const int start=current["utility_effect"]["start_tick"];
                    if(current["action_delay"].get<int>()<start+64)
                        CHECK(current["result_message"].get<std::string>().find("missed Poochyena!")!=std::string::npos);
                    else CHECK(current["result_message"]=="");
                }
                if(name=="swift-mixed" && current["action_index"]==0 &&
                   current["action_delay"]==cue.damageTick) {
                    CHECK(current["party"][2]["hp"]==400 && current["party"][3]["hp"]<400);
                    CHECK(state["move_effects"]["swift"]==Json::array({0,1}));
                    CHECK(state["actors"][2]["animation"]=="idle");
                }
                if (knockout && current["party"][2]["hp"].get<int>()==0) {
                    const auto& actor=state["actors"][2];
                    if (current["action_index"]==0 && current["action_delay"].get<int>()<cue.recoilTick) {
                        CHECK(actor["animation"]!="faint");
                        CHECK(actor["visible"].get<bool>());
                    }
                    if (current["action_index"]==0 && current["action_delay"]==cue.recoilTick) {
                        CHECK(actor["animation"]=="faint" && actor["damage_reaction"].get<bool>());
                        CHECK(actor["animation_time"].get<double>()==0);
                        CHECK(state["camera_mode"]=="knockout");
                        CHECK(state["camera"]["position"][1].get<float>()>2.0f);
                        verifiedFaint=true;
                    }
                    CHECK(actor["animation"]!="damage");
                    if (actor["faint_recall_active"].get<bool>()) {
                        CHECK(actor["animation"]=="faint");
                        const double recallTick=actor["faint_recall_tick"];
                        CHECK(std::abs(actor["arrival_scale"].get<float>()-
                            float(1-std::clamp((recallTick-57)/20.,0.,1.)))<1e-5f);
                        CHECK(actor["visible"].get<bool>()==(recallTick<76));
                        CHECK(state["camera_mode"]=="knockout");
                        verifiedRecall=true;
                    }
                }
                if (knockout) {
                    const int faintStart=current.value("faint_message_start",-1);
                    if(current["action_index"]==0) {
                        const bool cried=faintStart>=0 && current["action_delay"].get<int>()>=faintStart;
                        CHECK(state["encounter"]["cries_played"]==(cried?1:0));
                    } else CHECK(state["encounter"]["cries_played"]==1);
                    const auto& actor=state["actors"][2];
                    if(actor.contains("faint_recall_tick")) {
                        const auto& plan=current["party"][2]["faint_presentation"];
                        const int duration=plan["complete"].get<int>()-plan["recall_start"].get<int>();
                        CHECK(state["status_visible"][2]==(current["party"][2].value("status_requested",true) &&
                            actor["faint_recall_tick"].get<double>()<duration));
                    }
                }
                previous=current;
                if(tick==180){const auto spawns=occurrences(events,"spawn"),steps=occurrences(events,"step");
                    battle.draw(backend,tick,832,468,false,1.0/240.0);
                    auto paused=battle.state(tick,{0,0,832,468});CHECK(paused["rules"]==state["rules"]);
                    CHECK(paused["move_camera_random"]==state["move_camera_random"]);
                    CHECK(paused["encounter"]["cries_played"]==state["encounter"]["cries_played"]);
                    CHECK(occurrences(events,"spawn")==spawns && occurrences(events,"step")==steps);
                    record({"fractional",tick});states<<paused.dump()<<'\n';
                }
            }
            CHECK(verifiedHandoff && verifiedRecipients);
            if(move=="growl" || move=="tail-whip") {
                std::ifstream f(events);int utilities=0;
                const std::string id=move=="growl"?"stat-down-red":"stat-down-green";
                for(std::string line;std::getline(f,line);) {
                    const auto event=Json::parse(line);
                    if(event[0]=="spawn" && event[1]==id) ++utilities;
                }
                CHECK(utilities==(cue.playsSuccessSequence()?(partialStat?1:2):0));
                CHECK(verifiedAudioTail==cue.playsSuccessSequence());
            }
            CHECK((occurrences(events,"spawn")==0)==(!cue.playsSuccessSequence()));
            battle.reset();CHECK(battle.state(0,{0,0,832,468})["encounter"]["audio_voices"]==0);
            CHECK(battle.state(0,{0,0,832,468})["encounter"]["audio_peak"]==0);
            select(battle,move);battle.draw(backend,120,832,468,false);states<<battle.state(120,{0,0,832,468}).dump()<<'\n';
            battle.draw(backend,240,832,468,false);states<<battle.state(240,{0,0,832,468}).dump()<<'\n';
            battle.cancel();const auto cancelled=battle.state(240,{0,0,832,468});CHECK(cancelled["rules"]["outcome"]=="aborted");
            CHECK(cancelled["encounter"]["audio_voices"]==0);CHECK(cancelled["encounter"]["audio_peak"]==0);states<<cancelled.dump()<<'\n';
        }
        CHECK(states.good());std::cout<<"PASS ordered flow "<<name<<'\n';
    }
    input.rulesPlugin.reset();input.rulesConfig.reset();
    for(const std::string action:{"normal","cancel","skip"}){
        input.automationAction=action=="normal"?"":action;input.automationActionTick="95";
        const auto events=out/("scripted-"+action+"-events.jsonl");{std::ofstream f(events);}environment("CYBERPUNK_FLOW_TRACE",events.string());
        std::ofstream states(out/("scripted-"+action+"-states.jsonl"));
        {BattlePresentation battle(input,false);
            for(int tick=0;tick<=160;++tick){record({"frame",tick});battle.draw(backend,tick,832,468,false);states<<battle.state(tick,{0,0,832,468}).dump()<<'\n';}
            CHECK(battle.complete());CHECK(battle.state(160,{0,0,832,468})["encounter"]["audio_voices"]==0);
            CHECK(battle.state(160,{0,0,832,468})["encounter"]["audio_peak"]==0);
        }CHECK(states.good());std::cout<<"PASS ordered scripted "<<action<<'\n';
    }
    environment("CYBERPUNK_FLOW_TRACE","");environment("CYBERPUNK_FLOW_UTILITY_WAV","");SDL_Quit();return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
