#define SDL_MAIN_HANDLED
#include "game/battle/presentation/BattleAssets.h"
#include "game/field/presentation/CharacterLodProfile.h"
#include "game/battle/presentation/BattlePresentation.h"
#include <SDL.h>
#include "BattleAssetFixture.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace cyberpunk::battle::presentation;
namespace fs = std::filesystem;
using Json = nlohmann::json;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__) + ": " #x); } while (false)

namespace {
Json read(const fs::path& path) { std::ifstream file(path); return Json::parse(file); }
void write(const fs::path& path, const Json& value) {
    std::ofstream file(path); file << value.dump(); CHECK(file.good());
}
template<class F> void fails(F run, const char* expected) {
    try { run(); }
    catch (const std::exception& e) {
        if (std::string_view(e.what()).find(expected) == std::string_view::npos)
            throw std::runtime_error(std::string("Expected ")+expected+", received "+e.what());
        return;
    }
    throw std::runtime_error(std::string("Expected rejection: ") + expected);
}

using cyberpunk::battle::test::model;

void events(const fs::path& path, std::initializer_list<const char*> expected) {
    std::ifstream file(path);
    std::vector<std::string> actual;
    for (std::string line; std::getline(file,line);) actual.push_back(line);
    CHECK(actual == std::vector<std::string>(expected.begin(), expected.end()));
}
}

int main(int argc, char** argv) try {
    CHECK(argc == 5 || argc == 6);
    CHECK(SDL_Init(SDL_INIT_EVENTS) == 0);
    const fs::path project = fs::absolute(argv[1]), output = fs::absolute(argv[2]);
    const std::string fixture = fs::absolute(argv[3]).string();
    const auto library=fs::absolute(argv[4]).string();
    fs::create_directories(output);
    CHECK(SDL_setenv("CYBERPUNK_PLUGIN_TEST_MODE", "valid", 1) == 0);
    const auto log = output / "provider-events.log";
    CHECK(SDL_setenv("CYBERPUNK_PLUGIN_TEST_LOG", log.string().c_str(), 1) == 0);
    const auto gltf = model(output);
    write(output / "model.gltf", gltf);
    auto scene = read(project / "config/scenes/outskirt_battle_preview.json");
    write(output / "camera.json", read(project / "config/scenes/outskirt_confusion_camera.json"));
    scene["confusion_camera"] = "camera.json";
    for (std::size_t i=0;i<6;++i) {
        auto& actor = scene["actors"][i];
        for (const char* key : {"cry_file","native_object","native_sha256","native_stats","confusion_damage_camera_root"})
            actor.erase(key);
        actor["model"] = "model.gltf";
        actor["idle_animation"] = "idle";
        if (i<4) {
            for (const char* key : {"physical","special","damage","faint"})
                actor[std::string(key)+"_animation"] = key;
            actor["attack_camera_end_seconds"] = {{"physical",1}};
            if (actor.contains("move_animations"))
                for (auto& binding : actor["move_animations"]) binding["animation"] = "physical";
        } else if (i==4) actor["gesture_animation"] = "gesture";
    }
    BattleConstructionInputs inputs;
    inputs.fieldPath = (output / "model.gltf").string();
    inputs.wesPath = inputs.fieldPath;
    inputs.castScene = (output / "scene.json").string();
    inputs.castRoot = output.string();
    write(*inputs.castScene, scene);
    BattlePluginResources plugins;
    BattleCameraDirector camera;
    {
        BattleAssets assets(inputs,plugins,camera);
        CHECK(assets.authoredCast() && assets.imports().size()==7);
        CHECK(assets.actors()[0].physicalDuration==10 && assets.actors()[0].physicalClip==2);
        CHECK(assets.idleClips()[0]==0 && assets.gestureClip()==1);
        CHECK(assets.actors()[0].cameraTargetNode==1);
        CHECK(assets.actors()[0].cameraBoundsProvenance==scene["actors"][0].value("camera_bounds_provenance","native"));
        assets.prepareArrivalBindings();
        CHECK(assets.heldBallNodes()[0]==7 && assets.heldBallNodes()[1]==8);
        const auto left = assets.actors()[0], right = assets.actors()[1];
        assets.swapPlayerActors();
        CHECK(assets.actors()[0].displayName==right.displayName);
        CHECK(assets.actors()[0].position==left.position && assets.actors()[0].slot==left.slot);
        CHECK(assets.actors()[0].cameraTargetNode==right.cameraTargetNode);
        assets.swapPlayerActors();
        CHECK(assets.actors()[0].displayName==left.displayName);
    }
    auto trainerModel = gltf;
    trainerModel["nodes"][5]["name"] = "TrainerHead";
    write(output / "trainer.gltf", trainerModel);
    auto namedTrainer = scene;
    namedTrainer["actors"][4]["model"] = "trainer.gltf";
    namedTrainer["actors"][4]["camera_target_node_name"] = "TrainerHead";
    write(*inputs.castScene, namedTrainer);
    CHECK(BattleAssets(inputs,plugins,camera).actors()[4].cameraTargetNode==5);

    {
        using cyberpunk::field::presentation::loadCharacterLodProfile;
        const auto path = output / "detail.json";
        auto profile = Json::parse(R"({"schema":"phlosion-gltf-lod-v1","groups":[
            {"nodes":["Close","Field"],"distances":[2.5],"anchor":"TrainerHead","preserve_motion_history":true}]})");
        write(path, profile);
        CHECK(loadCharacterLodProfile(path).lodGroups.at(0).referenceFocalPixels == 0.f);
        profile["reference_view"] = {{"height_px", 1000}, {"vertical_fov_degrees", 90.0}};
        write(path, profile);
        const auto group = loadCharacterLodProfile(path).lodGroups.at(0);
        CHECK(std::abs(group.referenceFocalPixels - 500.f) < .001f && group.preserveMotionHistory &&
              group.distanceAnchor == "TrainerHead" && group.distances.at(0) == 2.5f);
        for (const auto& invalid : {Json(nullptr), Json(0), Json(180.0)}) {
            profile["reference_view"]["vertical_fov_degrees"] = invalid;
            write(path, profile);
            fails([&] { loadCharacterLodProfile(path); }, "reference view");
        }
        profile["reference_view"] = {{"height_px", 0}, {"vertical_fov_degrees", 45}};
        write(path, profile);
        fails([&] { loadCharacterLodProfile(path); }, "reference view");
        profile["reference_view"]["height_px"] = 1080;
        profile["groups"][0].erase("anchor");
        write(path, profile);
        fails([&] { loadCharacterLodProfile(path); }, "need an anchor");
    }

    // Selecting a location can change the trainer while the launcher roots stay fixed.
    auto station = inputs;
    station.stationWesRoot = (output / "station").string();
    fs::create_directories(*station.stationWesRoot);
    fs::copy_file(output / "model.bin", output / "station/model.bin", fs::copy_options::overwrite_existing);
    write(output / "station/player.gltf", trainerModel);
    auto locations = scene;
    locations["actors"][4]["station_character"] = {
        {"model", "player.gltf"}, {"camera_target_node_name", "TrainerHead"}};
    write(*inputs.castScene, locations);
    CHECK(BattleAssets(station,plugins,camera).actors()[4].model=="model.gltf");
    station.layout.emplace();
    auto review = locations["actors"][4];
    review["hair_motion_profile"] = "custom-hair.json";
    review["character_lod_profile"] = "custom-lod.json";
    CHECK(!station.usesStationCharacter(review));
    {
        BattleAssets assets(station,plugins,camera);
        CHECK(assets.actors()[4].model=="player.gltf" && assets.actors()[4].cameraTargetNode==5);
        CHECK(assets.actors()[5].model=="model.gltf");
        assets.prepareArrivalBindings();
        CHECK(assets.heldBallNodes()[0]==7 && assets.heldBallNodes()[1]==8);
    }
    write(*inputs.castScene, scene);

    auto legacy = inputs; legacy.castScene.reset(); legacy.castRoot.reset();
    CHECK(BattleAssets(legacy,plugins,camera).imports().size()==2);
    auto missing = inputs; missing.fieldPath.reset();
    fails([&]{ BattleAssets assets(missing,plugins,camera); }, "PHLOSION_OUTSKIRT_BATTLE_GLB");
    missing = inputs; missing.castRoot.reset();
    fails([&]{ BattleAssets assets(missing,plugins,camera); }, "Battle cast needs both");
    missing = legacy; missing.wesPath = (output / "absent.gltf").string();
    fails([&]{ BattleAssets assets(missing,plugins,camera); }, "glTF");
    const auto rejectScene = [&](auto mutate, const char* error) {
        auto broken = scene; mutate(broken); write(*inputs.castScene,broken);
        fails([&]{ BattleAssets assets(inputs,plugins,camera); },error);
        write(*inputs.castScene,scene);
    };
    rejectScene([](auto& s){s["actors"][0]["slot"]="opponent-right";}, "Unexpected battle cast slot");
    rejectScene([](auto& s){s["confusion_camera"]="../camera.json";}, "scene-relative");
    rejectScene([](auto& s){s["actors"][0]["model"]="../model.gltf";}, "private cast root");
    rejectScene([](auto& s){s["actors"][0]["idle_animation"]="absent";}, "Missing battle cast clip");
    rejectScene([](auto& s){s["actors"][0]["move_animations"]["bite"]["end_tick"]=36001;}, "Invalid move animation window");
    rejectScene([](auto& s){s["actors"][0]["move_animations"]["bite"]["end_tick"]=2000;}, "exceeds clip");
    rejectScene([](auto& s){s["actors"][0]["attack_camera_end_seconds"]["physical"]=10;}, "outside a bound clip");
    rejectScene([](auto& s){s["actors"][0]["camera_templates"].push_back(s["actors"][0]["camera_templates"][0]);}, "duplicate source camera template");
    rejectScene([](auto& s){s["actors"][0]["camera_templates"].erase(0);}, "lacks shared result-camera template");
    rejectScene([](auto& s){s["actors"][0]["camera_templates"].erase(1);}, "lacks recovered camera template");
    rejectScene([](auto& s){s["actors"][0]["native_object"]="model.phlo";s["actors"][0]["native_sha256"]="bad";s["actors"][0]["native_stats"]=Json::object();}, "SHA-256 identity");
    const auto nativeActor = [](auto& s) {
        auto& actor=s["actors"][0];
        actor["native_object"]="absent.phlo";
        actor["native_sha256"]=std::string(64,'a');
        actor["native_stats"]={{"primitives",1},{"vertices",3},{"indices",3},{"materials",1},{"clips",9}};
    };
    rejectScene([&](auto& s){nativeActor(s);s["actors"][0]["native_stats"]["vertices"]=0;}, "Invalid native battle model stat");
    rejectScene(nativeActor, "PHLOSION_BATTLE_POKEMON_ROOT");
    inputs.pokemonRoot=output.string();
    rejectScene([&](auto& s){nativeActor(s);s["actors"][0]["native_object"]="../absent.phlo";}, "Native battle Pokemon path must be relative");
    rejectScene(nativeActor, "Missing native battle Pokemon");
    auto badModel = gltf; badModel["nodes"][1]["name"]="missing-target";
    write(output / "no-target.gltf",badModel);
    rejectScene([](auto& s){s["actors"][0]["model"]="no-target.gltf";}, "Missing idle camera target part");
    rejectScene([](auto& s){s["actors"][4]["camera_target_node_name"]="missing";}, "Missing idle camera target part missing");
    rejectScene([](auto& s){s["actors"][0]["confusion_damage_camera_root"]="absent";}, "Missing Confusion camera root");
    badModel = gltf; badModel["nodes"][8]["name"]="missing-hand";
    write(output / "no-hand.gltf",badModel);
    auto noHand = scene; noHand["actors"][5]["model"]="no-hand.gltf";
    write(*inputs.castScene,noHand);
    { BattleAssets assets(inputs,plugins,camera);
      fails([&]{assets.prepareArrivalBindings();}, "Missing trainer held-ball attachment");
      CHECK(assets.heldBallNodes()[0]==7 && assets.heldBallNodes()[1]==-1);
      fails([&]{assets.prepareArrivalBindings();}, "Missing trainer held-ball attachment"); }
    write(*inputs.castScene,scene);
    // A real coordinator failure after loading rules must destroy the context
    // while its code remains loaded; the same inputs can then be retried.
    const auto interrupted = [&](const BattleConstructionInputs& prepared, bool hasModel) {
        auto broken = prepared; broken.rulesPlugin=fixture; broken.rulesConfig="valid";
        { std::ofstream clear(log); }
        fails([&]{ BattlePresentation battle(broken); }, "PHLOSION_BATTLE_PORTRAIT_DIR");
        if (hasModel) events(log,{"load","model-create","rules-create","rules-destroy","model-destroy","unload"});
        else events(log,{"load","rules-create","rules-destroy","unload"});
        auto valid = prepared; valid.automation="1"; valid.skipArrival="1";
        { BattlePresentation battle(valid); CHECK(battle.usesAuthoredCast()); battle.release(); battle.release(); }
    };
    cyberpunk::battle::test::writeDryWetSurfacePackage(output);
    const auto environment = [](const char* name,const std::string& value) {
#ifdef _WIN32
        CHECK(_putenv_s(name,value.c_str())==0);
#else
        CHECK(setenv(name,value.c_str(),1)==0);
#endif
    };
    environment("PHLOSION_BATTLE_POKEMON_ROOT",output.string());
    environment("PHLOSION_VFX_LIBRARY_ROOT",library);
    interrupted(inputs,false);
    if (argc==6) {
        auto native = inputs;
        native.fieldPath="D:/Projects/Research/Pokemon/Colosseum/OutskirtStand/output/outskirt_battle_engine.glb";
        native.castScene=(project / "config/scenes/outskirt_battle_preview.json").string();
        native.castRoot="D:/ProjectData/Games/PokemonCyberpunk/BattlePreview";
        native.pokemonRoot=project.string(); native.modelPlugin=fixture;
        interrupted(native,true);
    }
    environment("PHLOSION_OUTSKIRT_BATTLE_GLB","snapshot-one");
    const auto snapshot = BattleConstructionInputs::fromEnvironment();
    environment("PHLOSION_OUTSKIRT_BATTLE_GLB","snapshot-two");
    CHECK(snapshot.fieldPath=="snapshot-one");
    SDL_Quit();
    std::cout << "Battle asset preparation, binding failures, slot ordering and provider unwind/retry passed\n";
    return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
