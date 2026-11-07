#include "game/battle/presentation/BattleAudio.h"
#include "game/battle/MovePresentation.h"
#include "game/battle/BattleUtilityEffects.h"
#include <algorithm>
#include "vfxlibrary/Effect.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace cyberpunk::battle::presentation {
namespace {
void require(bool passed, const std::string& error) {
    if (!passed)
        throw std::runtime_error(error);
}
} // namespace
BattleAudio::BattleAudio(std::optional<std::string> libraryRoot, bool outputRequested)
    : libraryRoot_(std::move(libraryRoot)), output_(mixer_), outputRequested_(outputRequested) {}
void BattleAudio::prepare() {
    std::string error;
    std::array<float, 9600> tone{};
    for (std::size_t index = 0; index < tone.size(); ++index) {
        const float time = static_cast<float>(index) / engine::audio::sampleRate;
        const float falloff = 1.0f - static_cast<float>(index) / tone.size();
        tone[index] = .2f * falloff * std::sin(2.0f * 3.14159265f * 330.0f * time);
    }
    require(
        engine::audio::AudioClip::create(engine::audio::sampleRate, 1u, tone, impactClip_, &error),
        error);
    if (outputRequested_ && !output_.start(&error))
        std::cerr << "[BattlePreview] Audio device unavailable; using null sink: " << error << '\n';
}
void BattleAudio::preloadMove(const char* id, int phase) {
    require(phase == 0 || phase == 1, "Invalid move audio phase");
    const auto packages = battle::battleEffectPackages(id);
    require(packages && (*packages)[phase], "Missing battle effect audio package");
    auto& loaded = loaded_[id];
    auto& audio = moves_[id];
    if (!loaded[static_cast<std::size_t>(phase)]) {
        const auto& root = libraryRoot_;
        require(root && !root->empty(), "Move audio needs PHLOSION_VFX_LIBRARY_ROOT");
        audio[static_cast<std::size_t>(phase)] = vfx::portable::loadAudio(
            std::filesystem::path(*root) / "effects/colosseum" / id / (*packages)[phase]);
        loaded[static_cast<std::size_t>(phase)] = true;
    }
}
void BattleAudio::preloadMove(const char* id,int phase,const std::vector<BattleMoveAudioCue>& cues) {
    require(phase==0||phase==1,"Invalid move audio phase");
    const auto packages=battle::battleEffectPackages(id);
    require(packages&&(*packages)[phase],"Missing battle effect audio package");
    if(loaded_[id][static_cast<std::size_t>(phase)])return;
    vfxlibrary::Effect definition;
    for(const auto& cue:cues){
        vfxlibrary::AudioCue value;value.file=cue.file;value.startMs=cue.startMs;
        value.sourceStartMs=cue.sourceStartMs;value.sourceEndMs=cue.sourceEndMs;
        definition.audio.push_back(std::move(value));
    }
    auto audio=vfx::portable::loadAudio(definition);
    moves_[id][static_cast<std::size_t>(phase)]=std::move(audio);
    loaded_[id][static_cast<std::size_t>(phase)]=true;
}
void BattleAudio::startMove(const char* id, int phase, const glm::vec3& position) {
    if (outputRequested_ && !output_.deviceReady()) {
        std::string error;
        if (!output_.start(&error))
            std::cerr << "[BattlePreview] Move audio device unavailable: " << error << '\n';
    }
    preloadMove(id, phase);
    const auto& audio = moves_.at(id);
    for (const auto& cue : audio[static_cast<std::size_t>(phase)])
        scheduled_.push_back({id, phase, (cue.startMs * 60 + 999) / 1000 + 1, cue.clip, position});
}
void BattleAudio::stopMove(const char* id, int phase) {
    require(id && (phase == 0 || phase == 1), "Invalid move audio phase");
    std::erase_if(scheduled_, [&](const ScheduledCue& cue) {
        return cue.move == id && cue.phase == phase;
    });
    std::erase_if(moveVoices_, [&](const MoveVoice& voice) {
        if (voice.move != id || voice.phase != phase) return false;
        // Completed one-shots may already have left the mixer.
        mixer_.stop(voice.voice);
        return true;
    });
}
bool BattleAudio::movePending(const char* id, int phase) const {
    require(id && (phase == 0 || phase == 1), "Invalid move audio phase");
    return std::any_of(scheduled_.begin(), scheduled_.end(), [&](const ScheduledCue& cue) {
        return cue.move == id && cue.phase == phase;
    }) || std::any_of(moveVoices_.begin(), moveVoices_.end(), [&](const MoveVoice& voice) {
        return voice.move == id && voice.phase == phase && mixer_.isVoiceActive(voice.voice);
    });
}
void BattleAudio::tickMoves() {
    std::erase_if(moveVoices_, [&](const MoveVoice& voice) { return !mixer_.isVoiceActive(voice.voice); });
    for (auto& cue : scheduled_) {
        if (cue.ticks > 0)
            --cue.ticks;
        if (cue.ticks != 0)
            continue;
        engine::audio::AudioPlayOptions options;
        options.bus = engine::audio::AudioBus::Sfx;
        options.spatial = cue.clip->channels() == 1u;
        options.emitterPosition = cue.position;
        engine::audio::AudioVoiceId voice = 0;
        std::string error;
        require(mixer_.play(cue.clip, options, voice, &error), error);
        moveVoices_.push_back({cue.move, cue.phase, voice});
        cue.ticks = -1;
    }
    std::erase_if(scheduled_, [](const ScheduledCue& cue) { return cue.ticks < 0; });
}
void BattleAudio::preloadCry(const std::string& file) {
    if (!file.empty() && !cries_.contains(file)) cries_.emplace(file,vfx::portable::loadPcmWav(file));
}
void BattleAudio::playCry(const std::string& file) {
    if (file.empty()) return; // Public stand-in fixtures need no private sound.
    // wsCmd56 uses the species sound with its bank's default pitch and center pan.
    engine::audio::AudioPlayOptions options;
    options.bus=engine::audio::AudioBus::Sfx;
    engine::audio::AudioVoiceId voice=0;
    std::string error;
    require(mixer_.play(cries_.at(file),options,voice,&error),error);
    ++criesPlayed_;
}
void BattleAudio::playImpact(const glm::vec3& position) {
    engine::audio::AudioVoiceId voice = 0;
    engine::audio::AudioPlayOptions options;
    options.bus = engine::audio::AudioBus::Sfx;
    options.spatial = true;
    options.emitterPosition = position;
    std::string error;
    require(mixer_.play(impactClip_, options, voice, &error), error);
}
void BattleAudio::setListener(const glm::vec3& position, const glm::vec3& right) {
    std::string error;
    require(mixer_.setListener(position, right, &error), error);
}
void BattleAudio::pumpBattle() {
    std::string error;
    if (!output_.pump(800u, &error)) {
        require(error.starts_with("SDL audio queue failed:"), error);
        std::cerr << "[BattlePreview] Audio device lost; using null sink: " << error << '\n';
    }
}
void BattleAudio::pumpOpening() {
    std::string error;
    if (!output_.pump(800u, &error) && !error.starts_with("SDL audio queue failed:"))
        throw std::runtime_error(error);
}
} // namespace cyberpunk::battle::presentation
