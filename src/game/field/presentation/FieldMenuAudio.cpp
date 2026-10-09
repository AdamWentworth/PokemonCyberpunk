#include "game/field/presentation/FieldMenuAudio.h"
#include "engine/core/Environment.h"
#include <SDL.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace cyberpunk::field::presentation {
void FieldMenuAudio::load() {
    if (!clips_.empty()) return;
    const auto root = std::filesystem::path(engine::env::get("PHLOSION_FIELD_UI_ROOT").value_or("")) / "audio";
    std::ifstream f(root / "manifest.json"); nlohmann::json manifest;
    if (!(f >> manifest) || manifest.at("schema") != "cyberpunk-field-audio-v1" ||
        manifest.at("source_sha1") != "870e8b9693ca780782d80f22a6a4572d8ba9458f")
        throw std::runtime_error("Invalid recovered field-menu audio manifest");
    for (const auto* name : {"open", "move", "confirm", "cancel", "close", "pda-open"}) {
        const auto filename = manifest.at("cues").at(name).at("file").get<std::string>();
        if (std::filesystem::path(filename).filename() != filename)
            throw std::runtime_error("Invalid field-menu audio filename");
        SDL_AudioSpec spec{}; Uint8* bytes = nullptr; Uint32 size = 0;
        if (!SDL_LoadWAV((root / filename).string().c_str(), &spec, &bytes, &size))
            throw std::runtime_error("Could not load field-menu WAV: " + std::string(SDL_GetError()));
        const std::unique_ptr<Uint8, decltype(&SDL_FreeWAV)> owner(bytes, SDL_FreeWAV);
        if (spec.format != AUDIO_S16LSB || (spec.channels != 1 && spec.channels != 2) ||
            spec.freq < 8000 || spec.freq > 192000 || !size || size > 4 * 1024 * 1024 || size % (2 * spec.channels))
            throw std::runtime_error("Unsupported field-menu WAV");
        SDL_AudioCVT cvt{};
        if (SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq,
                             AUDIO_F32SYS, spec.channels, engine::audio::sampleRate) < 0)
            throw std::runtime_error(SDL_GetError());
        std::vector<Uint8> converted(size * std::max(1, cvt.len_mult));
        std::memcpy(converted.data(), bytes, size); cvt.buf = converted.data(); cvt.len = static_cast<int>(size);
        if (SDL_ConvertAudio(&cvt) < 0) throw std::runtime_error(SDL_GetError());
        std::vector<float> samples(static_cast<std::size_t>(cvt.len_cvt) / sizeof(float));
        std::memcpy(samples.data(), converted.data(), samples.size() * sizeof(float));
        std::shared_ptr<const engine::audio::AudioClip> clip; std::string error;
        if (!engine::audio::AudioClip::create(engine::audio::sampleRate, spec.channels, samples, clip, &error))
            throw std::runtime_error(error);
        clips_.emplace(name, std::move(clip));
    }
    requested_ = engine::env::get("PHLOSION_FIELD_AUDIO_OUTPUT").value_or(
        engine::env::get("PHLOSION_BATTLE_AUDIO_OUTPUT").value_or("1")) != "0";
}
void FieldMenuAudio::tick(const std::vector<std::string>& cues) {
    if (!cues.empty()) {
        load();
        if (requested_ && !output_.deviceReady()) {
            std::string diagnostic;
            if (!output_.start(&diagnostic)) std::cerr << "[FieldMenu] " << diagnostic << '\n';
            deviceOpened_ |= output_.deviceReady();
        }
        for (const auto& cue : cues) {
            engine::audio::AudioVoiceId voice; std::string error;
            if (!mixer_.play(clips_.at(cue), {}, voice, &error)) throw std::runtime_error(error);
            counts_[cue] = counts_.value(cue, 0) + 1;
        }
    }
    if (mixer_.activeVoices() || output_.queuedFrames()) {
        std::string error;
        if (!output_.pump(800, &error)) std::cerr << "[FieldMenu] " << error << '\n';
        peak_ = std::max(peak_, output_.lastPeak());
    }
    // Release the field device when its tail ends, including before encounters.
    if (!mixer_.activeVoices() && !output_.queuedFrames()) output_.shutdown();
}
void FieldMenuAudio::suspend() { output_.stopAll(); output_.shutdown(); }
nlohmann::json FieldMenuAudio::state() const {
    return {{"counts", counts_}, {"peak", peak_}, {"voices", mixer_.activeVoices()},
        {"device_ready", output_.deviceReady()}, {"device_opened", deviceOpened_},
        {"output_requested", requested_}, {"queued_frames", output_.queuedFrames()}};
}
}
