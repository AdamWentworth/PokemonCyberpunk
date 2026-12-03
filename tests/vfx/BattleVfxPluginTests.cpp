#include "engine/assets/ResourceBank.h"
#include "engine/core/Environment.h"
#include "engine/vfx/portable/PortableAudio.h"
#include "vfxlibrary/Effect.h"
#include "game/battle/presentation/BattleVfxPlugin.h"
#include "game/battle/MovePresentation.h"
#include "game/battle/MoveEnvironment.h"
#include "game/battle/BattleUtilityEffects.h"

#include <cstdint>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <memory>
#include <source_location>
#include <stdexcept>
#include <vector>

extern "C" bool phlosionBattleVfxPluginCreate(
    std::uint32_t requestedAbi,
    cyberpunk::battle::presentation::BattleVfxPluginApi* out) noexcept;
extern "C" std::size_t phlosionBattleVfxPrewarmMoves(
    void* context, const char* const* ids, std::size_t count) noexcept;
extern "C" bool phlosionBattleVfxBeginPrewarmMoves(void*, const char* const*, std::size_t) noexcept;
extern "C" std::size_t phlosionBattleVfxFinishPrewarmMoves(void*) noexcept;

namespace {
class RecordingBackend final : public IRenderBackend {
public:
    std::vector<WorldMeshVertex> vertices;
    const char* backendId() const override { return "recording"; }
    void beginFrame(float, float, float, float) override {}
    void endFrame() override {}
    void onResize(int, int) override {}
    bool requiresOpenGLContext() const override { return false; }
    bool handlesPresentation() const override { return true; }
    void shutdown() override {}
    void drawWorldIndexedMeshTextured(const WorldMeshVertex* data, std::size_t count,
        const std::uint32_t*, std::size_t, const WorldTextureData*,
        const float*, int, int) override {
        vertices.insert(vertices.end(), data, data + count);
    }
};
}

int main() try {
    using namespace cyberpunk::battle::presentation;
    const auto require = [](bool value,
        const std::source_location location = std::source_location::current()) {
        if (!value) throw std::runtime_error("Battle VFX lifecycle contract failed at line " +
                                            std::to_string(location.line()));
    };
    BattleVfxPluginApi api{};
    require(!phlosionBattleVfxPluginCreate(0, &api));
    require(!phlosionBattleVfxPluginCreate(11, &api));
    require(!phlosionBattleVfxPluginCreate(13, &api));
    require(!phlosionBattleVfxPluginCreate(14, &api));
    require(!phlosionBattleVfxPluginCreate(15, &api));
    require(!phlosionBattleVfxPluginCreate(16, &api));
    require(!phlosionBattleVfxPluginCreate(12, &api));
    require(!phlosionBattleVfxPluginCreate(battleVfxPluginAbi, nullptr));
    require(phlosionBattleVfxPluginCreate(battleVfxPluginAbi, &api));
    require(api.abi == battleVfxPluginAbi && api.size == sizeof(api));
    require(api.activeCount(api.context) == 0);
    require(api.spawnMove && api.prewarmMove && api.stopMove && api.activeMoveCount);
    require(!api.prewarmMove(api.context, nullptr));
    require(!api.prewarmMove(api.context, "missing-move"));
    require(!api.stopMove(api.context, "Bite", 0));
    require(!api.stopMove(api.context, "missing-move", 0));
    require(!api.spawnMove(api.context, "../bite", 0, 0, 0, 0, 0, 1));
    require(!api.spawnMove(api.context, "bite", 2, 0, 0, 0, 0, 1));
    {
        namespace fs = std::filesystem;
        constexpr auto rootVariable = "PHLOSION_VFX_LIBRARY_ROOT";
        const auto libraryRoot = engine::env::get(rootVariable);
        require(libraryRoot.has_value());
        const auto setRoot = [&](const char* root) {
#ifdef _WIN32
            require(_putenv_s(rootVariable, root) == 0);
#else
            require(setenv(rootVariable, root, 1) == 0);
#endif
        };
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto scratch = fs::temp_directory_path() / ("cyberpunk-vfx-batch-" + std::to_string(stamp));
        require(fs::create_directory(scratch));
        struct RemoveFixture {
            const fs::path& path;
            ~RemoveFixture() { std::error_code ignored; fs::remove_all(path, ignored); }
        } cleanup{scratch};
        const auto packages = scratch / "effects/colosseum";
        fs::create_directories(packages);
        fs::copy(fs::path(*libraryRoot) / "effects/colosseum/stat-down-red",
                 packages / "stat-down-red", fs::copy_options::recursive);

        const char* batch[]{"stat-down-red", "confusion", "stat-down-red"};
        const auto acceptCue = [](void*, const BattleMoveAudioCueView*) noexcept { return true; };
        setRoot(scratch.string().c_str());
        const auto rejected = phlosionBattleVfxPrewarmMoves(api.context, batch, std::size(batch));
        setRoot(libraryRoot->c_str());
        require(rejected == 1);
        require(!api.visitMoveAudio(api.context, batch[0], 0, nullptr, acceptCue));
        require(phlosionBattleVfxPrewarmMoves(api.context, batch, std::size(batch)) == std::size(batch));
        require(api.visitMoveAudio(api.context, batch[0], 0, nullptr, acceptCue));
        require(api.visitMoveAudio(api.context, batch[1], 0, nullptr, acceptCue));

        const char* unknown[]{"stat-down-red", "missing-move"};
        require(phlosionBattleVfxPrewarmMoves(api.context, unknown, std::size(unknown)) == 1);
        require(api.visitMoveAudio(api.context, unknown[0], 0, nullptr, acceptCue));

        BattleVfxPluginApi async{};
        require(phlosionBattleVfxPluginCreate(battleVfxPluginAbi, &async));
        const std::unique_ptr<void, decltype(async.destroy)> adapter(async.context, async.destroy);
        setRoot(scratch.string().c_str());
        require(phlosionBattleVfxBeginPrewarmMoves(async.context, batch, std::size(batch)));
        require(!phlosionBattleVfxBeginPrewarmMoves(async.context, batch, std::size(batch)));
        require(!async.visitMoveAudio(async.context, batch[0], 0, nullptr, acceptCue));
        require(phlosionBattleVfxFinishPrewarmMoves(async.context) == 1);
        require(!async.visitMoveAudio(async.context, batch[0], 0, nullptr, acceptCue));
        setRoot(libraryRoot->c_str());
        std::string move = "stat-down-red";
        const char* retry[]{move.c_str(), "confusion", move.c_str()};
        require(phlosionBattleVfxBeginPrewarmMoves(async.context, retry, std::size(retry)));
        move.assign(200, 'x');
        require(phlosionBattleVfxFinishPrewarmMoves(async.context) == std::size(retry));
        require(async.visitMoveAudio(async.context, batch[0], 0, nullptr, acceptCue));
        require(async.visitMoveAudio(async.context, batch[1], 0, nullptr, acceptCue));
        const char* pending[]{"bite"};
        require(phlosionBattleVfxBeginPrewarmMoves(async.context, pending, std::size(pending)));
    }
    require(api.prewarmMove(api.context, "bite"));
    require(api.prewarmMove(api.context, "confusion"));
    require(api.visitMoveAudio);
    const auto collect=[](void* context,const BattleMoveAudioCueView* view) noexcept -> bool {
        if(!context||!view||!view->file)return false;
        try{static_cast<std::vector<BattleMoveAudioCue>*>(context)->push_back(
            {view->file,view->startMs,view->sourceStartMs,view->sourceEndMs});return true;}
        catch(...){return false;}
    };
    std::vector<BattleMoveAudioCue> cues;
    require(!api.visitMoveAudio(api.context,"bite",-1,&cues,collect));
    require(!api.visitMoveAudio(api.context,"bite",2,&cues,collect));
    require(!api.visitMoveAudio(api.context,"missing",0,&cues,collect));
    require(!api.visitMoveAudio(api.context,"bite",0,&cues,nullptr));
    engine::assets::ResourceBank audioBank;
    engine::assets::ResourceBankScope audioContext(audioBank);
    unsigned audioCount=0;
    for(const char* id:{"bite","confusion"})for(int phase=0;phase<2;++phase) {
        const auto* move=cyberpunk::battle::findMovePresentation(id);
        if(!move->packages[phase])continue;
        cues.clear();require(api.visitMoveAudio(api.context,id,phase,&cues,collect));
        const auto root=engine::env::get("PHLOSION_VFX_LIBRARY_ROOT");
        require(root.has_value());
        const auto old=vfxlibrary::loadAudioCues(std::filesystem::path(*root)/"effects/colosseum"/id/move->packages[phase]);
        require(cues.size()==old.size());
        vfxlibrary::Effect definition;
        for(std::size_t i=0;i<cues.size();++i) {
            require(std::filesystem::path(cues[i].file)==old[i].file &&
                cues[i].startMs==old[i].startMs && cues[i].sourceStartMs==old[i].sourceStartMs &&
                cues[i].sourceEndMs==old[i].sourceEndMs);
            definition.audio.push_back(old[i]);++audioCount;
        }
        const auto first=vfx::portable::loadAudio(definition),second=vfx::portable::loadAudio(definition);
        require(first.size()==second.size());
        for(std::size_t i=0;i<first.size();++i)
            require(first[i].clip==second[i].clip && first[i].startMs==second[i].startMs &&
                !first[i].clip->samples().empty());
    }
    require(audioCount>0 && audioBank.stats().hits>0);

    require(api.sampleMoveEnvironment != nullptr);
    BattleEnvironmentColor environment;
    const auto environmentAt = [&](double tick, bool enabled = true, bool hit = true,
                                    const char* moveId = "bite") {
        const auto phase = cyberpunk::battle::moveEnvironmentPhase(
            cyberpunk::battle::findMovePresentation(moveId), tick, hit, enabled);
        environment = {};
        if (phase) require(api.sampleMoveEnvironment(api.context, moveId, phase->phase,
                                                    phase->timeMs, enabled, &environment));
        return environment;
    };
    require(!environmentAt(55).active);
    require(environmentAt(56).multiplier == std::array<float,3>{1,1,1});
    require(environmentAt(86).multiplier == std::array<float,3>{93/128.f,93/128.f,93/128.f});
    require(environmentAt(160.999).multiplier == environmentAt(161).multiplier);
    require(environmentAt(221).multiplier == std::array<float,3>{58/128.f,58/128.f,58/128.f});
    require(environmentAt(280).active); // Damage particles already expired.
    require(!environmentAt(321).active && environment.multiplier == std::array<float,3>{1,1,1});
    require(!environmentAt(180, false).active && !environmentAt(180, true, false).active);
    require(!environmentAt(180, true, true, "confusion").active);
    require(!environmentAt(0).active); // Reset returns to no request.
    require(!cyberpunk::battle::moveEnvironmentPhase(nullptr,180,true,true));
    require(api.sampleMoveEnvironment(api.context,"bite",0,1000,false,&environment) && !environment.active);
    require(api.sampleMoveEnvironment(api.context,"missing",0,1000,true,&environment) && !environment.active);
    require(api.sampleMoveEnvironment(api.context,"bite",-1,1000,true,&environment) && !environment.active);
    require(!api.sampleMoveEnvironment(api.context,"bite",0,std::numeric_limits<double>::quiet_NaN(),true,&environment));
    require(!environment.active && environment.multiplier == std::array<float,3>{1,1,1});
    require(!api.sampleMoveEnvironment(api.context,"bite",0,1000,true,nullptr));
    require(api.activeCount(api.context) == 0); // Sampling never spawns or mutates a lifetime.
    require(api.spawnMove(api.context, "bite", 0, -3.5f, .45f, -2.625f, 1.57f, .4f));
    require(api.spawnMove(api.context, "bite", 0, 3.5f, .45f, -2.625f, -1.57f, .4f));
    require(api.spawnMove(api.context, "confusion", 0, 3.5f, .45f, 2.625f, -1.57f, 1.05f));
    require(api.activeMoveCount(api.context, "bite", 0) == 2);
    require(api.stopMove(api.context, "bite", 0));
    require(api.activeMoveCount(api.context, "bite", 0) == 0);
    require(api.activeMoveCount(api.context, "confusion", 0) == 1);
    api.stopAll(api.context);
    require(api.activeCount(api.context) == 0);

    require(api.spawnBite != nullptr && api.prewarmBite != nullptr && api.stopBite != nullptr &&
            api.activeBiteCount != nullptr);
    require(api.spawnConfusion && api.prewarmConfusion && api.stopConfusion &&
            api.activeConfusionCount);
    require(!api.stopBite(api.context, -1));
    require(!api.spawnBite(api.context, -1, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f));
    require(!api.spawnBite(api.context, 0, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f));
    require(api.prewarmBite(api.context));
    require(api.prewarmConfusion(api.context));
    require(api.activeCount(api.context) == 0);
    const auto firstStart = std::chrono::steady_clock::now();
    require(api.spawnBite(api.context, 0, -0.8f, 1.0f, 2.0f, 1.57f, 0.4f));
    const auto firstEnd = std::chrono::steady_clock::now();
    require(api.spawnBite(api.context, 1, 0.8f, 1.0f, 2.0f, -0.9f, 1.0f));
    const auto secondEnd = std::chrono::steady_clock::now();
    const double attackMs =
        std::chrono::duration<double, std::milli>(firstEnd - firstStart).count();
    const double damageMs =
        std::chrono::duration<double, std::milli>(secondEnd - firstEnd).count();
    std::cout << "prewarmed Bite attack spawn ms=" << attackMs <<
        " damage spawn ms=" << damageMs << '\n';
    require(attackMs < 100.0 && damageMs < 100.0);
    require(api.activeCount(api.context) == 2);
    require(api.activeBiteCount(api.context, 0) == 1);
    require(api.activeBiteCount(api.context, 1) == 1);
    require(api.spawnConfusion(api.context, 0, -0.8f, 1.0f, 2.0f, 0.0f, 0.8f));
    require(api.spawnConfusion(api.context, 1, 0.8f, 1.0f, 2.0f, 0.0f, 0.8f));
    require(api.activeConfusionCount(api.context, 0) == 1);
    require(api.activeConfusionCount(api.context, 1) == 1);
    require(api.stopConfusion(api.context, 0));
    require(api.activeConfusionCount(api.context, 0) == 0);
    require(api.stopConfusion(api.context, 1));
    for (int i = 0; i < 18; ++i)
        require(api.step(api.context, 1.0f / 60.0f));
    require(api.activeCount(api.context) == 2);
    require(api.spawnImpact(api.context, 0.0f, 1.0f, 2.0f));
    require(api.activeCount(api.context) == 3);
    require(api.stopBite(api.context, 0));
    require(api.activeCount(api.context) == 2);
    require(api.activeBiteCount(api.context, 0) == 0);
    require(api.activeBiteCount(api.context, 1) == 1);
    require(api.stopBite(api.context, 0));
    require(api.activeCount(api.context) == 2);
    require(api.stopBite(api.context, 1));
    require(api.activeCount(api.context) == 1);
    api.stopAll(api.context);
    require(api.activeCount(api.context) == 0);
    require(api.spawnImpact(api.context, -0.8f, 1.0f, 2.0f));
    require(api.activeCount(api.context) == 1);
    RecordingBackend renderer;
    const float identity[16]{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    BattleVfxFrame frame;
    frame.renderer = &renderer;
    frame.viewProjection = identity;
    frame.cameraRight[0] = frame.cameraUp[1] = 1.0f;
    frame.width = 640;
    frame.height = 360;
    const auto sample = [&](double remainder) {
        renderer.vertices.clear();
        frame.presentationRemainderSeconds = remainder;
        require(api.render(api.context, &frame));
        require(!renderer.vertices.empty());
        require(api.activeCount(api.context) == 1);
        return renderer.vertices.front();
    };
    const auto initial = sample(0.0);
    const auto quarter = sample(1.0 / 240.0);
    const auto halfway = sample(1.0 / 120.0);
    require(std::abs(quarter.x - initial.x) > 1e-5f &&
            std::abs(halfway.x - quarter.x) > 1e-5f);
    require(sample(0.0).x == initial.x); // Drawing cannot advance the effect.
    const auto endOfStep = sample(1.0 / 60.0);
    for (double bad : {-0.001, 1.0, std::numeric_limits<double>::quiet_NaN()}) {
        frame.presentationRemainderSeconds = bad;
        require(!api.render(api.context, &frame));
    }
    require(api.step(api.context, 1.0f / 60.0f));
    require(std::abs(sample(0.0).x - endOfStep.x) < 1e-6f);
    require(api.activeCount(api.context) == 1);
    api.stopAll(api.context);
    require(api.activeCount(api.context) == 0);
    require(api.spawnImpact(api.context, -0.8f, 1.0f, 2.0f));
    for (int i = 0; i < 21; ++i)
        require(api.step(api.context, 1.0f / 60.0f));
    require(api.activeCount(api.context) == 0);
    for (const auto& move : cyberpunk::battle::movePresentations) {
        require(api.prewarmMove(api.context, move.id.data()));
        for (int phase = 0; phase < 2; ++phase) {
            const bool spawned = api.spawnMove(api.context, move.id.data(), phase, 1,0,2,0,1);
            require(spawned == (move.packages[phase] != nullptr));
            if (!spawned) continue;
            require(api.activeMoveCount(api.context, move.id.data(), phase) == 1);
            const int steps = (move.id == "quick-attack" || move.id == "headbutt") ? 18 : 60;
            for (int i = 0; i < steps; ++i) require(api.step(api.context, 1.0f/60));
            renderer.vertices.clear();
            frame.presentationRemainderSeconds = 0;
            require(api.render(api.context, &frame));
            require(renderer.vertices.empty() == (move.id == "quick-attack" && phase == 0));
            if (move.id == "morning-sun") {
                // The first captured mesh is the broad camera-facing glow.
                // Its finite outer boundary must vanish in a dark scene.
                require(renderer.vertices.size() >= 13);
                bool centerVisible = false;
                for (std::size_t i = 0; i < 13; ++i) {
                    const auto& v = renderer.vertices[i];
                    if (i == 2 || i == 7 || i == 9) centerVisible |= v.a > 0;
                    else require(v.a == 0);
                }
                require(centerVisible);
            }
            if (cyberpunk::battle::lowersOpponentStat(move.behavior) || move.id == "tackle") {
                const auto original = renderer.vertices;
                frame.casterMoveId = move.id.data();
                frame.casterPosition[0] = 4; frame.casterPosition[1] = 2; frame.casterPosition[2] = 1;
                renderer.vertices.clear(); require(api.render(api.context, &frame));
                require(renderer.vertices.size() == original.size());
                for (std::size_t i = 0; i < original.size(); ++i) {
                    const auto& v = renderer.vertices[i]; const auto& o = original[i];
                    require(std::abs(v.x-o.x-(phase == 0 ? 3.0f : 0.0f)) < 1e-4f &&
                            std::abs(v.y-o.y-(phase == 0 ? 2.0f : 0.0f)) < 1e-4f &&
                            std::abs(v.z-o.z-(phase == 0 ? -1.0f : 0.0f)) < 1e-4f);
                }
                frame.casterMoveId = "unrelated-move";
                renderer.vertices.clear(); require(api.render(api.context, &frame));
                require(renderer.vertices.size() == original.size());
                for (std::size_t i = 0; i < original.size(); ++i)
                    require(renderer.vertices[i].x == original[i].x &&
                            renderer.vertices[i].y == original[i].y &&
                            renderer.vertices[i].z == original[i].z);
                frame.casterPosition[0] = std::numeric_limits<float>::quiet_NaN();
                require(!api.render(api.context, &frame));
                frame.casterMoveId = nullptr;
                require(api.activeMoveCount(api.context, move.id.data(), phase) == 1);
            }
            for (int i = steps; i < 600; ++i) require(api.step(api.context, 1.0f/60));
            require(api.activeMoveCount(api.context, move.id.data(), phase) == 0);
            api.stopAll(api.context);
        }
    }
    for(const auto* id:cyberpunk::battle::utilityEffectIds) {
        api.stopAll(api.context);
        require(api.prewarmMove(api.context,id));
        require(!api.spawnMove(api.context,id,1,0,0,0,0,1));
        require(api.spawnMove(api.context,id,0,0,1,0,0,.5f));
        require(api.spawnMove(api.context,id,0,3,1,0,0,.5f));
        require(api.activeMoveCount(api.context,id,0)==2);
        require(api.step(api.context,.2f));
        const auto root=engine::env::get("PHLOSION_VFX_LIBRARY_ROOT");
        const auto effect=vfxlibrary::load(std::filesystem::path(*root)/"effects/colosseum"/id/"status.vfx.json");
        const bool recovery=std::string_view(id)=="item-recovery";
        const bool accuracy=std::string_view(id)=="stat-up-gray";
        require(effect.durationMs==(recovery?2167:accuracy?1134:867));
        std::size_t count=0;
        for(int tick=0;tick<(recovery?65:accuracy?34:26);++tick) {
            const int ms=(tick*1000+29)/30;
            const auto cards=effect.sampleCardStream(ms);
            count+=cards.cards.size();
            require(cards.cards.size()==effect.sampleCardStream(ms+effect.durationMs,true).cards.size());
        }
        require(count==(recovery?32326u:accuracy?17412u:3504u));
        require(effect.sampleCardStream(-1).cards.empty() && effect.sampleCardStream(effect.durationMs).cards.empty());
        require(api.stopMove(api.context,id,0));
        require(api.activeMoveCount(api.context,id,0)==0);
        require(api.spawnMove(api.context,id,0,0,0,0,0,1));
        for(int i=0;i<180;++i)require(api.step(api.context,1.f/60));
        require(api.activeMoveCount(api.context,id,0)==0);
    }
    api.destroy(api.context);
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
