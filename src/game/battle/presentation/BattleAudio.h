#pragma once
#include "engine/audio/AudioMixer.h"
#include "engine/audio/SdlAudioOutput.h"
#include "engine/vfx/portable/PortableAudio.h"
#include <array>
#include "game/battle/presentation/BattleVfxPlugin.h"
#include <optional>
#include <unordered_map>
#include <vector>

namespace cyberpunk::battle::presentation {
class BattleAudio {
  public:
    BattleAudio(std::optional<std::string> libraryRoot, bool outputRequested);
    BattleAudio(const BattleAudio&) = delete;
    BattleAudio& operator=(const BattleAudio&) = delete;
    void prepare();
    void preloadMove(const char* id, int phase);
    void preloadMove(const char* id,int phase,const std::vector<BattleMoveAudioCue>& cues);
    void startMove(const char* id, int phase, const glm::vec3& position);
    void stopMove(const char* id, int phase);
    void tickMoves();
    bool movePending(const char* id, int phase) const;
    void playImpact(const glm::vec3& position);
    void preloadCry(const std::string& file);
    void playCry(const std::string& file);
    std::size_t criesPlayed() const noexcept { return criesPlayed_; }
    void setListener(const glm::vec3& position, const glm::vec3& right);
    void pumpBattle();
    void pumpOpening();
    void capturePeak() { lastPeak_ = output_.lastPeak(); }
    void stopOutput() { output_.stopAll(); moveVoices_.clear(); }
    void clearScheduled() { scheduled_.clear(); }
    void resetMixer() { mixer_.reset(); moveVoices_.clear(); criesPlayed_=0; }
    void clearPeak() { lastPeak_ = 0.0f; }
    // Arrival owns its packages; its synchronous cue calls borrow this mixer.
    engine::audio::AudioMixer& mixer() noexcept { return mixer_; }
    std::size_t activeVoices() const { return mixer_.activeVoices(); }
    bool outputRequested() const noexcept { return outputRequested_; }
    bool deviceReady() const { return output_.deviceReady(); }
    std::size_t queuedFrames() const { return output_.queuedFrames(); }
    float lastPeak() const noexcept { return lastPeak_; }

  private:
    struct ScheduledCue {
        std::string move;
        int phase = 0;
        int ticks = 0;
        std::shared_ptr<const engine::audio::AudioClip> clip;
        glm::vec3 position{0.0f};
    };
    std::optional<std::string> libraryRoot_;
    engine::audio::AudioMixer mixer_;
    engine::audio::SdlAudioOutput output_;
    bool outputRequested_ = false;
    std::shared_ptr<const engine::audio::AudioClip> impactClip_;
    std::unordered_map<std::string, std::array<std::vector<vfx::portable::AudioCue>, 2>> moves_;
    std::unordered_map<std::string, std::array<bool, 2>> loaded_;
    std::vector<ScheduledCue> scheduled_;
    std::unordered_map<std::string,std::shared_ptr<const engine::audio::AudioClip>> cries_;
    std::size_t criesPlayed_=0;
    struct MoveVoice {
        std::string move;
        int phase;
        engine::audio::AudioVoiceId voice;
    };
    std::vector<MoveVoice> moveVoices_;
    float lastPeak_ = 0.0f;
};
} // namespace cyberpunk::battle::presentation
