#include "game/battle/presentation/BattleRecall.h"
#define SDL_MAIN_HANDLED
#include "game/battle/presentation/BattleAudio.h"
#include "game/battle/MovePresentation.h"
#include <SDL.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

using namespace cyberpunk::battle::presentation;
namespace fs = std::filesystem;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__) + ": " #x); } while (false)

int main(int argc, char** argv) try {
    CHECK(argc == 2);
    const auto root = fs::absolute(argv[1]);
    const auto package = root / "effects/colosseum/bite";
    fs::create_directories(package);
    // Public, constant PCM keeps cue timing independent of private assets.
    std::ofstream wav(package / "tone.wav", std::ios::binary);
    auto put = [&](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) wav.put(static_cast<char>(value >> (8 * i)));
    };
    wav.write("RIFF", 4); put(24036, 4); wav.write("WAVEfmt ", 8);
    put(16, 4); put(1, 2); put(1, 2); put(48000, 4); put(96000, 4);
    put(2, 2); put(16, 2); wav.write("data", 4); put(24000, 4);
    for (int i = 0; i < 12000; ++i) put(8192, 2);
    wav.close(); CHECK(wav.good());
    nlohmann::json manifest = {{"schema", "vfxlibrary.effect/v1"},
        {"coordinateSystem", "right-handed-y-up-local-units"},
        {"renderContract", "ordered-legacy-intensity/v1"},
        {"id", "test.audio"}, {"name", "Audio contract"}, {"phase", "attack"},
        {"provenance", {{"representation", "animation-only"}}}, {"durationMs", 1000},
        {"clock", {{"fps", 30}, {"visualStartMs", 0}, {"tickBiasNumerator", 15}}},
        {"previewCamera", {{"distance", 4.5}, {"yaw", 0}, {"pitch", 8}, {"fovY", 55}, {"target", {0, 0, 0}}}},
        {"materials", nlohmann::json::array()}, {"frames", nlohmann::json::array()},
        {"audio", nlohmann::json::array()}};
    for (int ms : {0, 1, 16, 17}) manifest["audio"].push_back(
        {{"encoding", "pcm-wav"}, {"file", "tone.wav"}, {"startMs", ms}});
    { std::ofstream file(package / "attack.vfx.json"); file << manifest.dump(); CHECK(file.good()); }
    {
        BattleAudio audio(root.string(), false);
        audio.prepare(); audio.setListener({0, 0, 0}, {1, 0, 0});
        audio.preloadMove("bite", 0);
        fs::remove(package / "attack.vfx.json");
        audio.startMove("bite", 0, {0, 0, 1});
        CHECK(audio.activeVoices() == 0);
        audio.tickMoves(); CHECK(audio.activeVoices() == 1);
        audio.tickMoves(); CHECK(audio.activeVoices() == 3);
        audio.tickMoves(); CHECK(audio.activeVoices() == 4);
        audio.pumpBattle(); audio.capturePeak();
        CHECK(audio.lastPeak() > 0 && !audio.deviceReady() && audio.queuedFrames() == 0);
        audio.stopOutput(); audio.clearScheduled(); audio.resetMixer(); audio.clearPeak();
        audio.startMove("bite", 0, {0, 0, 1});
        audio.tickMoves(); CHECK(audio.activeVoices() == 1);
        audio.stopOutput(); audio.clearScheduled();
        for (int i = 0; i < 3; ++i) audio.tickMoves();
        CHECK(audio.activeVoices() == 0);
        audio.pumpOpening(); audio.capturePeak(); CHECK(audio.lastPeak() == 0);
    }
    // Source entry-stop owns only that sequence's sounds, including delayed cues.
    manifest["audio"] = nlohmann::json::array();
    for (int ms : {0, 500}) manifest["audio"].push_back(
        {{"encoding", "pcm-wav"}, {"file", "tone.wav"}, {"startMs", ms}});
    for (const char* id : {"bite", "confusion"}) {
        const auto directory = root / "effects/colosseum" / id;
        fs::create_directories(directory);
        if (directory != package) fs::copy_file(package / "tone.wav", directory / "tone.wav",
                                                fs::copy_options::overwrite_existing);
        for (const char* phase : {"attack", "damage"}) {
            manifest["phase"] = phase;
            const auto* move = cyberpunk::battle::findMovePresentation(id);
            std::ofstream file(directory / move->packages[std::string_view(phase) == "attack" ? 0 : 1]);
            file << manifest.dump(); CHECK(file.good());
        }
    }
    {
        BattleAudio audio(root.string(), false);
        audio.prepare();
        audio.startMove("bite", 0, {});
        audio.startMove("bite", 1, {});
        audio.startMove("confusion", 0, {});
        audio.playImpact({});
        audio.tickMoves(); CHECK(audio.activeVoices() == 4);
        audio.stopMove("bite", 0); CHECK(audio.activeVoices() == 3);
        for (int i = 0; i < 30; ++i) audio.tickMoves();
        CHECK(audio.activeVoices() == 5); // Two surviving late cues, no stopped attack cue.
        audio.stopMove("bite", 1); CHECK(audio.activeVoices() == 3);
        audio.stopMove("confusion", 0); CHECK(audio.activeVoices() == 1);
        audio.stopMove("confusion", 0); CHECK(audio.activeVoices() == 1);
        for (int i = 0; i < 20; ++i) audio.pumpBattle();
        CHECK(audio.activeVoices() == 0);
        audio.startMove("bite", 0, {});
        audio.tickMoves();
        for (int i = 0; i < 20; ++i) audio.pumpBattle();
        CHECK(audio.activeVoices() == 0);
        audio.stopMove("bite", 0); // Expired one-shots and the unplayed late cue.
        for (int i = 0; i < 35; ++i) audio.tickMoves();
        CHECK(audio.activeVoices() == 0);
        audio.startMove("bite", 0, {});
        audio.tickMoves();
        audio.stopOutput(); audio.clearScheduled(); audio.resetMixer();
        audio.playImpact({});
        audio.stopMove("bite", 0); CHECK(audio.activeVoices() == 1); // Reused mixer IDs are safe.
    }
    // Shared result sounds use the same queue, with completion owned by actual
    // playback (including delayed cues), never a fitted animation duration.
    for (const char* id : {"stat-down-red", "stat-down-green", "stat-up-gray", "item-recovery"}) {
        const auto directory=root/"effects/colosseum"/id;
        fs::create_directories(directory);
        fs::copy_file(package/"tone.wav",directory/"tone.wav",fs::copy_options::overwrite_existing);
        manifest["audio"]=nlohmann::json::array({
            {{"encoding","pcm-wav"},{"file","tone.wav"},{"startMs",0}},
            {{"encoding","pcm-wav"},{"file","tone.wav"},{"startMs",500}}});
        {std::ofstream file(directory/"status.vfx.json");file<<manifest.dump();}
        BattleAudio audio(root.string(),false);audio.prepare();
        audio.preloadMove(id,0);fs::remove(directory/"status.vfx.json");
        CHECK(!audio.movePending(id,0));
        audio.startMove(id,0,{});
        CHECK(audio.movePending(id,0) && !audio.movePending(id,1));
        audio.tickMoves();CHECK(audio.activeVoices()==1);
        for(int tick=0;tick<15;++tick)audio.pumpBattle();
        CHECK(audio.activeVoices()==0 && audio.movePending(id,0)); // Delayed cue still owns the wait.
        for(int tick=0;tick<30;++tick)audio.tickMoves();
        CHECK(audio.activeVoices()==1 && audio.movePending(id,0));
        for(int tick=0;tick<14;++tick)audio.pumpBattle();
        CHECK(audio.movePending(id,0));
        audio.pumpBattle();CHECK(!audio.movePending(id,0)); // Exact final PCM frame.
        audio.playImpact({});CHECK(!audio.movePending(id,0)); // Other voices cannot hold the action.
        audio.startMove(id,0,{});audio.stopMove(id,0);
        CHECK(!audio.movePending(id,0) && audio.activeVoices()==1);
        audio.startMove(id,0,{});audio.tickMoves();audio.stopMove(id,0);
        CHECK(!audio.movePending(id,0) && audio.activeVoices()==1);
        audio.startMove(id,0,{});audio.stopOutput();audio.clearScheduled();audio.resetMixer();
        CHECK(!audio.movePending(id,0));
    }
    {
        const auto directory=root/"effects/colosseum/pokemon-recall/poke-ball";
        fs::create_directories(directory);
        fs::copy_file(package/"tone.wav",directory/"tone.wav",fs::copy_options::overwrite_existing);
        manifest["durationMs"]=3500;
        manifest["audio"]=nlohmann::json::array();
        for(int ms:{0,1233})manifest["audio"].push_back(
            {{"encoding","pcm-wav"},{"file","tone.wav"},{"startMs",ms}});
        {std::ofstream f(directory/"recall.vfx.json");f<<manifest.dump();}
        nlohmann::json visual={{"schema","colosseum-faint-visuals-v1"},
            {"visual","effects/colosseum/pokemon-recall/poke-ball/recall.vfx.json"},
            {"attachment",{{"part",0},{"components","position-rotation"},{"sample","recall-start"},{"scale","effect"}}},
            {"filters",nlohmann::json::array()}};
        for(int target=0;target<3;++target)visual["filters"].push_back({
            {"target",target},{"origin",target==0?"contact":"recall"},
            {"keys",nlohmann::json::array({{{"ticks",1},{"start",{128,128,128,0}},{"end",{128,128,128,0}}}})}});
        {std::ofstream f(directory/"faint.json");f<<visual.dump();}
        BattleRecall recall(root);BattleAudio audio({},false);audio.prepare();
        const cyberpunk::battle::FaintPresentation plan{230,287,307,306,337,{230,306}};
        audio.playImpact({}); // Unrelated voice must survive recall teardown.
        recall.faintAudioAt(2,0,&plan,audio.mixer(),false);
        recall.faintAudioAt(3,0,&plan,audio.mixer(),true);
        CHECK(audio.activeVoices()==2);
        recall.faintAudioAt(2,74,&plan,audio.mixer(),false);
        CHECK(audio.activeVoices()==2); // Ordinary IN's captured cue is not the KO cue.
        recall.faintAudioAt(2,76,&plan,audio.mixer(),false);
        CHECK(audio.activeVoices()==3);
        recall.faintAudioAt(2,106,&plan,audio.mixer(),false);
        CHECK(audio.activeVoices()==3);
        recall.faintAudioAt(2,107,&plan,audio.mixer(),false);
        CHECK(audio.activeVoices()==1);
        recall.faintAudioAt(2,108,&plan,audio.mixer(),false);
        CHECK(audio.activeVoices()==1);
        recall.faintAudioAt(0,0,&plan,audio.mixer(),false);
        recall.reset();audio.resetMixer();audio.playImpact({});
        recall.faintAudioAt(0,-1,&plan,audio.mixer(),false);
        CHECK(audio.activeVoices()==1); // Reset cannot stop a reused voice ID.
    }
    {
        BattleAudio audio({},false);audio.prepare();
        const auto cry=(package/"tone.wav").string();
        audio.preloadCry(cry);audio.preloadCry(cry);
        fs::remove(cry); // A cry cannot decode from disk on the faint frame.
        audio.playCry(cry);audio.playCry(cry);
        CHECK(audio.activeVoices()==2 && audio.criesPlayed()==2);
        audio.stopMove("bite",0);CHECK(audio.activeVoices()==2);
        audio.pumpBattle();audio.capturePeak();CHECK(audio.lastPeak()>0);
        audio.resetMixer();CHECK(audio.activeVoices()==0 && audio.criesPlayed()==0);
        audio.playCry(cry);CHECK(audio.criesPlayed()==1);
        audio.stopOutput();CHECK(audio.activeVoices()==0);
    }
    CHECK(SDL_setenv("SDL_AUDIODRIVER", "phlosion-invalid-driver", 1) == 0);
    {
        BattleAudio audio({}, true); audio.prepare();
        CHECK(audio.outputRequested() && !audio.deviceReady());
        audio.playImpact({0, 0, 1}); audio.pumpBattle(); audio.capturePeak();
        CHECK(audio.lastPeak() > 0 && audio.queuedFrames() == 0);
        audio.stopOutput(); audio.clearPeak(); CHECK(audio.activeVoices() == 0);
    }
    CHECK(SDL_setenv("SDL_AUDIODRIVER", "dummy", 1) == 0);
    {
        BattleAudio audio({}, true); audio.prepare(); CHECK(audio.deviceReady());
        audio.playImpact({0, 0, 1}); audio.pumpBattle(); audio.capturePeak();
        CHECK(audio.lastPeak() > 0 && audio.queuedFrames() > 0);
        audio.stopOutput(); CHECK(audio.activeVoices() == 0 && audio.queuedFrames() == 0);
    }
    SDL_Quit();
    std::cout << "PASS cue boundaries, preloaded cache, cancellation, null sink and output cleanup\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
