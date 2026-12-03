#include "game/battle/presentation/BattleVfxPlugin.h"
#include "engine/core/Environment.h"

#include <SDL_loadso.h>

#include <stdexcept>

namespace cyberpunk::battle::presentation {

BattleVfxPlugin::BattleVfxPlugin(const std::string& path) {
    if (path.empty()) return;
    const bool useBatch = !engine::env::flagEnabled("PHLOSION_BATTLE_VFX_SERIAL_PREWARM");
    library_ = SDL_LoadObject(path.c_str());
    if (!library_) throw std::runtime_error("Battle VFX plugin load failed: " + path + ": " + SDL_GetError());
    auto* symbol = SDL_LoadFunction(library_, "phlosionBattleVfxPluginCreate");
    if (!symbol) {
        SDL_UnloadObject(library_);
        library_ = nullptr;
        throw std::runtime_error("Battle VFX plugin lacks phlosionBattleVfxPluginCreate: " + path);
    }
    const auto create = reinterpret_cast<CreateBattleVfxPlugin>(symbol);
    if (!create(battleVfxPluginAbi, &api_) || api_.abi != battleVfxPluginAbi ||
        api_.size != sizeof(BattleVfxPluginApi) || !api_.context ||
        !api_.spawnImpact || !api_.spawnBite || !api_.prewarmBite || !api_.stopBite || !api_.step || !api_.render || !api_.stopAll ||
        !api_.activeCount || !api_.activeBiteCount || !api_.destroy ||
        !api_.spawnConfusion || !api_.prewarmConfusion || !api_.stopConfusion ||
        !api_.activeConfusionCount || !api_.spawnMove || !api_.prewarmMove ||
        !api_.stopMove || !api_.activeMoveCount || !api_.sampleMoveEnvironment || !api_.visitMoveAudio) {
        if (api_.context && api_.destroy) api_.destroy(api_.context);
        SDL_UnloadObject(library_);
        library_ = nullptr;
        throw std::runtime_error("Battle VFX plugin ABI mismatch: " + path);
    }
    if (useBatch) {
        prewarmMoves_ = reinterpret_cast<PrewarmBattleVfxMoves>(
            SDL_LoadFunction(library_, "phlosionBattleVfxPrewarmMoves"));
        if (!prewarmMoves_) SDL_ClearError();
        if (!engine::env::flagEnabled("PHLOSION_BATTLE_VFX_INLINE_PREWARM")) {
            beginPrewarmMoves_ = reinterpret_cast<BeginBattleVfxPrewarm>(
                SDL_LoadFunction(library_, "phlosionBattleVfxBeginPrewarmMoves"));
            finishPrewarmMoves_ = reinterpret_cast<FinishBattleVfxPrewarm>(
                SDL_LoadFunction(library_, "phlosionBattleVfxFinishPrewarmMoves"));
            if (!beginPrewarmMoves_ || !finishPrewarmMoves_) SDL_ClearError();
        }
    }
}

BattleVfxPlugin::~BattleVfxPlugin() {
    if (!library_) return;
    stopAll();
    api_.destroy(api_.context);
    SDL_UnloadObject(library_);
}

void BattleVfxPlugin::spawnImpact(float x, float y, float z) {
    if (library_ && !api_.spawnImpact(api_.context, x, y, z))
        throw std::runtime_error("Battle VFX spawn failed");
}

bool BattleVfxPlugin::spawnBite(int phase, float x, float y, float z,
                                float yawRadians, float scale) {
    return library_ && api_.spawnBite(api_.context, phase, x, y, z,
                                      yawRadians, scale);
}

bool BattleVfxPlugin::prewarmBite() {
    return library_ && api_.prewarmBite(api_.context);
}

bool BattleVfxPlugin::stopBite(int phase) {
    return library_ && api_.stopBite(api_.context, phase);
}

void BattleVfxPlugin::step(float dt) {
    if (library_ && !api_.step(api_.context, dt))
        throw std::runtime_error("Battle VFX update failed");
}

void BattleVfxPlugin::render(const BattleVfxFrame& frame) const {
    if (library_ && !api_.render(api_.context, &frame))
        throw std::runtime_error("Battle VFX render failed");
}

void BattleVfxPlugin::stopAll() noexcept {
    if (library_) api_.stopAll(api_.context);
}

std::size_t BattleVfxPlugin::activeCount() const noexcept {
    return library_ ? api_.activeCount(api_.context) : 0u;
}

std::size_t BattleVfxPlugin::activeBiteCount(int phase) const noexcept {
    return library_ ? api_.activeBiteCount(api_.context, phase) : 0u;
}

bool BattleVfxPlugin::spawnConfusion(int phase, float x, float y, float z,
                                     float yawRadians, float scale) {
    return library_ && api_.spawnConfusion(api_.context, phase, x, y, z,
                                           yawRadians, scale);
}

bool BattleVfxPlugin::prewarmConfusion() {
    return library_ && api_.prewarmConfusion(api_.context);
}

bool BattleVfxPlugin::stopConfusion(int phase) {
    return library_ && api_.stopConfusion(api_.context, phase);
}

std::size_t BattleVfxPlugin::activeConfusionCount(int phase) const noexcept {
    return library_ ? api_.activeConfusionCount(api_.context, phase) : 0u;
}

bool BattleVfxPlugin::spawnMove(const char* id, int phase, float x, float y, float z,
                                float yaw, float scale) {
    return library_ && api_.spawnMove(api_.context, id, phase, x, y, z, yaw, scale);
}
bool BattleVfxPlugin::prewarmMove(const char* id) {
    return library_ && api_.prewarmMove(api_.context, id);
}

std::size_t BattleVfxPlugin::prewarmMoves(std::span<const char* const> ids) {
    if (prewarmMoves_) return prewarmMoves_(api_.context, ids.data(), ids.size());
    for (std::size_t i = 0; i < ids.size(); ++i)
        if (!prewarmMove(ids[i])) return i;
    return ids.size();
}

bool BattleVfxPlugin::beginPrewarmMoves(std::span<const char* const> ids) {
    return beginPrewarmMoves_ && finishPrewarmMoves_ && beginPrewarmMoves_(api_.context, ids.data(), ids.size());
}

std::size_t BattleVfxPlugin::finishPrewarmMoves() {
    return finishPrewarmMoves_(api_.context);
}

std::vector<BattleMoveAudioCue> BattleVfxPlugin::moveAudio(const char* id,int phase) const {
    std::vector<BattleMoveAudioCue> result;
    const auto visitor=[](void* user,const BattleMoveAudioCueView* cue) noexcept {
        try{
            if(!cue||!cue->file)return false;
            static_cast<std::vector<BattleMoveAudioCue>*>(user)->push_back(
                {cue->file,cue->startMs,cue->sourceStartMs,cue->sourceEndMs});
            return true;
        }catch(...){return false;}
    };
    if(!library_||!api_.visitMoveAudio(api_.context,id,phase,&result,visitor))
        throw std::runtime_error("Move audio metadata was not prewarmed");
    return result;
}
bool BattleVfxPlugin::stopMove(const char* id, int phase) {
    return library_ && api_.stopMove(api_.context, id, phase);
}
std::size_t BattleVfxPlugin::activeMoveCount(const char* id, int phase) const noexcept {
    return library_ ? api_.activeMoveCount(api_.context, id, phase) : 0u;
}

BattleEnvironmentColor BattleVfxPlugin::sampleMoveEnvironment(const char* id,
    int phase, double timeMs, bool enabled) const noexcept {
    BattleEnvironmentColor result;
    if (library_) api_.sampleMoveEnvironment(api_.context, id, phase, timeMs, enabled, &result);
    return result;
}

} // namespace cyberpunk::battle::presentation
