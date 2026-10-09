#define SDL_MAIN_HANDLED
#include "game/battle/presentation/BattleAudio.h"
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
