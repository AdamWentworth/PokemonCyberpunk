#pragma once

#include "game/field/StationLayout.h"
#include "engine/audio/AudioMixer.h"
#include "engine/audio/SdlAudioOutput.h"
#include "engine/collision/CollisionWorld.h"

namespace cyberpunk::field {

// Shared by Play and the editor's collision preview. Hinges pivot at the
// lower side of a door. Their approach sensor stays in world axes.
inline glm::vec3 stationBoxCenter(glm::vec3 position,glm::quat rotation,glm::vec3 half,bool hinge) {
    return position+rotation*glm::vec3(hinge?half.x:0,half.y,0);
}
inline glm::vec3 stationTriggerCenter(glm::vec3 position,const engine::scene::ActorComponents& c) {
    return position+(c.hinge?glm::vec3(0,c.trigger->half.y,0):glm::vec3{});
}

class StationActorRuntime {
public:
    void bind(std::span<const StationActor> actors,engine::collision::CollisionWorld& world,
        std::string_view controlledPawn={});
    void refreshHinges(std::span<const StationActor> actors) noexcept;
    void reset(engine::collision::CollisionWorld& world);
    static bool prepareBlockout(std::span<const StationActor>,engine::collision::CollisionWorld&,
        std::vector<engine::collision::ColliderId>& prepared,std::string* error);
    static void discardBlockout(engine::collision::CollisionWorld&,std::span<const engine::collision::ColliderId>);
    void replaceBlockout(engine::collision::CollisionWorld&,std::vector<engine::collision::ColliderId>);
    bool step(engine::collision::CollisionWorld& world,const engine::collision::CharacterTriggerSample& sample,
        glm::vec3 position,bool interact,float delta);
    void listen(glm::vec3 position,glm::vec3 right,float ambientGain);
    void suspend();
    struct TriggerNotification { std::string_view source; bool entered; };
    std::span<const TriggerNotification> triggerNotifications() const { return notifications_; }
    float hingeAngle(std::string_view id) const;
    bool emitting(std::string_view id) const;
    std::optional<StationCameraView> camera() const;
    const StationActor* followZone() const;
    nlohmann::json state() const;
private:
    struct Instance {
        StationActor actor;
        engine::collision::ColliderId trigger, solid;
        std::shared_ptr<const engine::audio::AudioClip> clip;
        engine::audio::AudioVoiceId voice=0;
        float yaw=0, insideSeconds=0;
        unsigned enters=0, exits=0;
        bool inside=false, fired=false, activated=false, opened=false, requestedOpen=false;
    };
    void updateBody(Instance&,engine::collision::CollisionWorld&);
    void startSound(Instance&,bool loop);
    std::vector<Instance> instances_;
    std::vector<engine::collision::ColliderId> blockoutColliders_;
    std::vector<StationActor> cameras_, cameraTargets_;
    std::vector<TriggerNotification> notifications_;
    engine::audio::AudioMixer mixer_;
    engine::audio::SdlAudioOutput output_{mixer_};
    bool audioStarted_=false;
};

float stationExposureAt(std::span<const StationActor>,glm::vec3 eye);
const engine::scene::EnvironmentVolume* stationEnvironmentAt(std::span<const StationActor>,glm::vec3,
    engine::scene::EnvironmentVolumeMode mode=engine::scene::EnvironmentVolumeMode::Combined);

} // namespace cyberpunk::field
