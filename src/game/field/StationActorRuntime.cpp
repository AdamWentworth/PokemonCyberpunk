#include "game/field/StationActorRuntime.h"
#include "game/field/presentation/StationStaticMeshes.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include "engine/render/gltf/PrimitiveSceneAssets.h"
#include "engine/core/Environment.h"
#include "engine/vfx/portable/PortableAudio.h"
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <limits>

namespace cyberpunk::field {
namespace {
using namespace engine;
const scene::ActorComponents& parts(const StationActor& actor) {
    return std::get<scene::ActorComponents>(actor.settings);
}
void require(bool ok,const std::string& error) {
    if(!ok) throw std::runtime_error(error);
}

std::shared_ptr<const audio::AudioClip> clip(std::string_view asset) {
    if(asset.empty()) return {};
    const auto project=std::filesystem::path(env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT));
    std::filesystem::path path;
    if(asset.starts_with("sound/weather/"))
        path=project/"content/audio/weather"/(std::string(asset.substr(14))+".wav");
    else if(asset=="sound/actor/hinge") path=project/"content/audio/actors/hinge.wav";
    else if(asset=="sound/actor/freezer") path=project/"content/phlosion/Imported/audio/freezer.wav";
    else throw std::runtime_error("Unknown placed actor sound "+std::string(asset));
    return vfx::portable::loadPcmWav(path);
}
}

namespace {
bool meshCollider(const StationActor& actor,float extraYaw,collision::CollisionWorld& world,
                  collision::ColliderId& out,std::string* error) {
    const auto& c=parts(actor);
    const auto half=c.mesh->half*c.mesh->scale;
    collision::StaticColliderDesc d;
    d.rotation=scene::staticMeshRotation(*c.mesh,extraYaw);
    if(actor.meshCollision) {
        // A box across the stockroom partition would seal the doorway.
        presentation::StationImport model;
        const auto project=env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT);
        if(!presentation::loadStationImport(project,c.mesh->asset,model,error)) return false;
        const auto origin=presentation::stationImportOrigin(model);
        std::vector<glm::vec3> vertices;
        std::vector<std::uint32_t> indices;
        for(const auto& part:model.asset->primitives) {
            const auto first=static_cast<std::uint32_t>(vertices.size());
            for(const auto& v:part.vertices)
                vertices.emplace_back((glm::vec3(v.x,v.y,v.z)-origin)*c.mesh->scale);
            for(auto index:part.indices) indices.push_back(first+index);
        }
        d.position=actor.position;
        return world.addTriangleMesh(d,vertices,indices,out,error);
    }
    if(const auto primitive=render::gltf::scene::primitiveSceneAsset(c.mesh->asset)) {
        const auto dimensions=scene::primitiveMeshDimensions(*c.mesh);
        const auto& mesh=primitive->primitives.front();
        std::vector<glm::vec3> vertices;
        vertices.reserve(mesh.vertices.size());
        for(const auto& vertex:mesh.vertices) vertices.push_back(dimensions*glm::vec3(vertex.x,vertex.y,vertex.z));
        d.position=actor.position;
        return world.addTriangleMesh(d,vertices,mesh.indices,out,error);
    }
    d.position=stationBoxCenter(actor.position,d.rotation,half,c.hinge.has_value());
    return world.addBox(d,half,out,error);
}

const StationActor* volumeAt(std::span<const StationActor> actors,glm::vec3 position,scene::EnvironmentVolumeMode mode) {
    const StationActor* best=nullptr;
    for(const auto& actor:actors) {
        const auto* c=std::get_if<scene::ActorComponents>(&actor.settings);
        if(actor.enabled&&c&&c->environment&&
           (c->environment->mode==scene::EnvironmentVolumeMode::Combined||c->environment->mode==mode)&&
           scene::actorContains(actor.position,c->environment->half,position)&&
           (!best||c->environment->priority>parts(*best).environment->priority)) best=&actor;
    }
    return best;
}
}
const scene::EnvironmentVolume* stationEnvironmentAt(std::span<const StationActor> actors,glm::vec3 position,
    scene::EnvironmentVolumeMode mode) {
    const auto* actor=volumeAt(actors,position,mode);
    return actor?&*parts(*actor).environment:nullptr;
}
float stationExposureAt(std::span<const StationActor> actors,glm::vec3 eye) {
    const auto* actor=volumeAt(actors,eye,scene::EnvironmentVolumeMode::Exposure);
    if(!actor) return 0;
    const auto& volume=*parts(*actor).environment;
    if(actor->id!="actor/stand-exposure") return volume.exposure;
    // The camera crosses the two doors along X. Fade in stops within
    // the authored volume, without changing the audio region.
    const float depth=volume.half.x-std::abs(eye.x-actor->position.x);
    return volume.exposure*glm::smoothstep(0.f,std::min(.5f,volume.half.x),depth);
}

void StationActorRuntime::bind(std::span<const StationActor> actors,collision::CollisionWorld& world,
    std::string_view controlledPawn) {
    std::string blockoutError;
    require(prepareBlockout(actors,world,blockoutColliders_,&blockoutError),blockoutError);
    for(const auto& actor:actors) {
        if(!actor.enabled||actor.id==controlledPawn||isStationStaticGeometry(actor)) continue;
        if(std::holds_alternative<StationCamera>(actor.settings)) cameras_.push_back(actor);
        if(isStationCameraTarget(actor)) cameraTargets_.push_back(actor);
        const auto* c=std::get_if<scene::ActorComponents>(&actor.settings);
        if(!c) continue;
        auto& instance=instances_.emplace_back();
        instance.actor=actor;
        const auto position=actor.position;
        if(c->trigger) {
            collision::StaticColliderDesc d;
            d.position=stationTriggerCenter(position,*c);
            d.sensor=true;
            std::string error;
            const bool added=c->trigger->radius
                ?world.addSphere(d,*c->trigger->radius,instance.trigger,&error)
                :world.addBox(d,c->trigger->half,instance.trigger,&error);
            require(added,error);
        }
        if(c->emitter) {
            instance.clip=clip(c->emitter->sound);
            instance.activated=c->emitter->autoplay;
        }
        if(c->character&&c->character->solid) {
            collision::StaticColliderDesc collider;
            const auto& character=*c->character;
            collider.position=actor.position+glm::vec3(0,character.capsuleHalfHeight,0);
            std::string error;
            require(world.addCapsule(collider,character.capsuleRadius,character.capsuleHalfHeight,instance.solid,&error),error);
        } else updateBody(instance,world);
    }
}

void StationActorRuntime::updateBody(Instance& instance,collision::CollisionWorld& world) {
    const auto& c=parts(instance.actor);
    if(!c.mesh||!c.mesh->solid) return;
    collision::ColliderId replacement;
    std::string error;
    require(meshCollider(instance.actor,instance.yaw,world,replacement,&error),error);
    if(instance.solid) world.remove(instance.solid);
    instance.solid=replacement;
}

bool StationActorRuntime::prepareBlockout(std::span<const StationActor> actors,collision::CollisionWorld& world,
    std::vector<collision::ColliderId>& prepared,std::string* error) {
    std::vector<collision::ColliderId> pending;
    try {
        pending.reserve(actors.size());
        for(const auto& actor:actors) {
            if(!actor.enabled||!isStationStaticGeometry(actor)||!parts(actor).mesh->solid) continue;
            collision::ColliderId collider;
            if(!meshCollider(actor,0,world,collider,error)) {
                discardBlockout(world,pending);
                return false;
            }
            pending.push_back(collider);
        }
    } catch(const std::exception& exception) {
        discardBlockout(world,pending);
        if(error) *error=exception.what();
        return false;
    }
    prepared=std::move(pending);
    return true;
}

void StationActorRuntime::discardBlockout(collision::CollisionWorld& world,std::span<const collision::ColliderId> colliders) {
    for(auto collider:colliders) world.remove(collider);
}

void StationActorRuntime::replaceBlockout(collision::CollisionWorld& world,std::vector<collision::ColliderId> colliders) {
    discardBlockout(world,blockoutColliders_);
    blockoutColliders_=std::move(colliders);
}

void StationActorRuntime::refreshHinges(std::span<const StationActor> actors) noexcept {
    // The editor can tune a hinge without rebuilding its panel or sensor.
    // Leave live trigger, collision and audio state for the normal Play reset.
    for(auto& item:instances_) {
        auto& hinge=std::get<scene::ActorComponents>(item.actor.settings).hinge;
        if(!hinge) continue;
        const auto source=std::ranges::find(actors,item.actor.id,&StationActor::id);
        if(source==actors.end()) continue;
        const auto* components=std::get_if<scene::ActorComponents>(&source->settings);
        if(components&&components->hinge) *hinge=*components->hinge;
    }
}

void StationActorRuntime::reset(collision::CollisionWorld& world) {
    output_.stopAll();
    notifications_.clear();
    for(auto& instance:instances_) {
        const auto& c=parts(instance.actor);
        if(instance.yaw!=0) {instance.yaw=0;updateBody(instance,world);}
        instance.voice=0;
        instance.activated=c.emitter&&c.emitter->autoplay;
        instance.inside=instance.fired=instance.opened=instance.requestedOpen=false;
        instance.enters=instance.exits=0;
        instance.insideSeconds=0;
    }
}

void StationActorRuntime::startSound(Instance& instance,bool loop) {
    const auto& sound=parts(instance.actor).emitter;
    if(!sound||!sound->audioEnabled||!instance.clip) return;
    if(instance.voice&&mixer_.isVoiceActive(instance.voice)) return;
    audio::AudioPlayOptions options;
    options.gain=sound->gain;options.maxDistance=sound->range;options.loop=loop;
    options.bus=audio::AudioBus::Ambient;
    options.spatial=true;options.emitterPosition=instance.actor.position;
    options.retainWhenSilent=true;
    std::string error;
    require(mixer_.play(instance.clip,options,instance.voice,&error),error);
}

bool StationActorRuntime::step(collision::CollisionWorld& world,const collision::CharacterTriggerSample& sample,
    glm::vec3 position,bool interact,float delta) {
    notifications_.clear();
    bool battle=false;
    Instance* interaction=nullptr;
    float distance=std::numeric_limits<float>::max();
    for(auto& item:instances_) {
        const auto& c=parts(item.actor);
        if(!c.trigger) continue;
        const bool inside=std::ranges::any_of(sample.overlaps,[&](const auto& overlap){
            return overlap.id==item.trigger;
        });
        const bool enter=inside&&!item.inside, exit=!inside&&item.inside;
        item.insideSeconds=inside&&!enter?item.insideSeconds+delta:0;
        if(enter) ++item.enters;
        if(exit) ++item.exits;
        if(enter||exit) notifications_.push_back({item.actor.id,enter});
        if(c.trigger->onExit?exit:enter) {
            if(!c.trigger->once||!item.fired) {
                item.fired=true;
                battle|=c.trigger->action=="battle";
                if(c.trigger->action=="door"||c.trigger->action=="emitter") {
                    const auto target=std::ranges::find_if(instances_,[&](const auto& candidate){
                        return candidate.actor.id==c.trigger->target;
                    });
                    if(target!=instances_.end()) {
                        if(c.trigger->action=="door") target->requestedOpen=!target->requestedOpen;
                        else {
                            target->activated=true;
                            startSound(*target,parts(target->actor).emitter&&parts(target->actor).emitter->looping);
                        }
                    }
                }
            }
        }
        item.inside=inside;
        if(interact&&inside&&c.hinge&&!c.hinge->automatic) {
            const float dist=glm::distance(item.actor.position,position);
            if(dist<distance) { distance=dist;interaction=&item; }
        }
    }
    if(interaction) interaction->requestedOpen=!interaction->requestedOpen;
    for(auto& item:instances_) {
        const auto& c=parts(item.actor);
        if(!c.hinge) continue;
        const bool open=item.requestedOpen||(c.hinge->automatic&&item.inside);
        if(open!=item.opened) { item.opened=open;startSound(item,false); }
        const auto target=open?c.hinge->swing:0.f;
        const auto step=std::abs(c.hinge->swing)*delta/c.hinge->duration;
        const auto yaw=item.yaw+std::clamp(target-item.yaw,-step,step);
        if(yaw!=item.yaw) { item.yaw=yaw;updateBody(item,world); }
    }
    return battle;
}

void StationActorRuntime::listen(glm::vec3 position,glm::vec3 right,float ambientGain) {
    if(std::ranges::none_of(instances_,[](const auto& i){return bool(i.clip);})) return;
    std::string error;
    mixer_.setListener(position,right,&error);
    mixer_.setBusGain(audio::AudioBus::Ambient,ambientGain,&error);
    for(auto& item:instances_) {
        const auto& c=parts(item.actor);
        if(!c.emitter||!item.activated||!c.emitter->audioEnabled) continue;
        if(!item.voice||(c.emitter->looping&&!mixer_.isVoiceActive(item.voice))) startSound(item,c.emitter->looping);
    }
    if(!audioStarted_&&env::get("PHLOSION_BATTLE_AUDIO_OUTPUT").value_or("1")!="0") {
        output_.start(&error);
        audioStarted_=true;
    }
    output_.pump(audio::sampleRate/60,&error);
}

void StationActorRuntime::suspend() { output_.suspend(); }
float StationActorRuntime::hingeAngle(std::string_view id) const {
    const auto item=std::ranges::find_if(instances_,[&](const auto& i){return i.actor.id==id;});
    return item==instances_.end()?0.f:item->yaw;
}
bool StationActorRuntime::emitting(std::string_view id) const {
    const auto item=std::ranges::find_if(instances_,[&](const auto& i){return i.actor.id==id;});
    return item!=instances_.end()&&item->activated;
}
const StationActor* StationActorRuntime::followZone() const {
    const StationActor* best=nullptr;
    for(const auto& item:instances_) {
        const auto& zone=item.actor.followZone;
        if(item.inside && zone && (!best || zone->priority>best->followZone->priority)) best=&item.actor;
    }
    return best;
}

std::optional<StationCameraView> StationActorRuntime::camera() const {
    for(const auto& item:instances_) {
        const auto& trigger=parts(item.actor).trigger;
        if(!item.inside||!trigger||trigger->action!="camera") continue;
        const auto target=std::ranges::find(cameras_,trigger->target,&StationActor::id);
        if(target!=cameras_.end()) return stationCameraView(*target,cameraTargets_,item.insideSeconds);
    }
    return std::nullopt;
}
nlohmann::json StationActorRuntime::state() const {
    nlohmann::json actors=nlohmann::json::object();
    for(const auto& item:instances_)
        actors[item.actor.id]={{"inside",item.inside},{"enter",item.enters},{"exit",item.exits},
            {"hinge_degrees",item.yaw},{"emitting",item.activated},{"voice",item.voice}};
    const auto* zone=followZone();
    return {{"placed",std::move(actors)},{"audio_peak",output_.lastPeak()},{"follow_zone",zone?zone->id:""}};
}

} // namespace cyberpunk::field
