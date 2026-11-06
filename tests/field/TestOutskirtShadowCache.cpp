#include "game/environment/OutskirtShadowCache.h"
#include "game/environment/OutskirtReflections.h"
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace engine::render;
using namespace engine::render::gltf::scene;
void check(bool ok,const char* text){if(!ok)throw std::runtime_error(text);}
int main() try {
    GltfSceneAsset asset;asset.generation=1;asset.sourceIdentity="shadow-fixture";asset.nodes.resize(2);
    asset.primitives.resize(2);
    GltfScenePose pose;pose.assetGeneration=1;pose.assetIdentity=asset.sourceIdentity;
    pose.global={glm::mat4(1),glm::translate(glm::mat4(1),glm::vec3(100,0,0))};
    for(int i=0;i<2;++i){auto& p=asset.primitives[i];p.nodeIndex=i;p.boundsValid=true;p.boundsMin={-.5f,-.5f,-.5f};p.boundsMax={.5f,.5f,.5f};}
    WorldRectLight light{{0,4,0},20,{2,0,0},{0,0,.2f},{4,0,0}};
    const auto view=rectLightShadowView(light);
    const auto key=[&](std::span<const int> excluded={}) {
        return cyberpunk::environment::outskirtShadowCacheKey(7,asset,pose,excluded,&view);
    };
    cyberpunk::environment::OutskirtShadowCache cache;
    const auto cached=[&](const WorldDirectionalShadowView& projection) {
        const auto contents=cyberpunk::environment::outskirtShadowCacheKey(7,asset,pose,{});
        return cache.key(0,contents,asset,pose,{},projection);
    };
    const auto probeRevision=[&](std::uint64_t scope=7,std::span<const int> excluded={}) {
        return cyberpunk::environment::outskirtProbeRevision(scope,asset,pose,excluded);
    };
    const auto prepared=prepareGltfSceneContentRevision(asset,pose,{});
    check(cyberpunk::environment::outskirtShadowCacheKey(7,prepared)==
        cyberpunk::environment::outskirtShadowCacheKey(7,asset,pose,{}),"Prepared static revision changed identity");
    check(cyberpunk::environment::outskirtProbeRevision(7,prepared)==probeRevision(),
        "Prepared probe revision changed identity");
    // A moving primary view crosses a rock LOD threshold without changing the
    // scene captured by persistent lighting. Actual authored edits still do.
    auto lodAsset=asset;auto lodPose=pose;
    lodPose.global[0]=lodPose.global[1]=glm::translate(glm::mat4(1),glm::vec3(-8,2,-22));
    lodAsset.lodGroups={{{0,1},{10},{{-.5f,-.5f,-.5f},{-.5f,-.5f,-.5f}},{{.5f,.5f,.5f},{.5f,.5f,.5f}}}};
    const auto cachedScene=[&](std::span<const int> authored=std::span<const int>{}) {
        const auto excluded=cyberpunk::environment::outskirtCachedSceneExclusions(lodAsset,lodPose,authored,1);
        return cyberpunk::environment::outskirtProbeRevision(7,lodAsset,lodPose,excluded);
    };
    const auto stable=cachedScene();
    std::vector<int> nearLod,farLod;
    appendGltfSceneLodExclusions(lodAsset,lodPose,{-8,2,-22},1,nearLod);
    appendGltfSceneLodExclusions(lodAsset,lodPose,{100,2,-22},1,farLod);
    check(nearLod!=farLod && cachedScene()==stable,"Player LOD invalidated persistent lighting");
    check(cyberpunk::environment::outskirtCachedSceneExclusions(lodAsset,lodPose,{},1)==nearLod,
        "Station cache selected the player distant LOD");
    check(cachedScene(std::array<int,1>{0})!=stable,"Authored hide did not invalidate persistent lighting");
    lodPose.global[0][3][0]+=2;
    check(cachedScene()!=stable,"Authored movement did not invalidate persistent lighting");
    const auto originalPoseHash=prepared.pose;
    pose.global[0][3][0]=3;
    const auto movedPrepared=prepareGltfSceneContentRevision(asset,pose,{});
    check(prepared.pose==originalPoseHash && movedPrepared.pose!=prepared.pose,
        "Prepared value mutated or missed same-address pose change");
    check(cyberpunk::environment::outskirtProbeRevision(7,movedPrepared)==probeRevision(),
        "New frame reused prior probe content");
    pose.global[0]=glm::mat4(1);
    std::array<int,1> exclusions{0};
    const auto hidden=prepareGltfSceneContentRevision(asset,pose,exclusions);
    check(hidden.exclusions!=prepared.exclusions &&
        cyberpunk::environment::outskirtShadowCacheKey(7,hidden)==
        cyberpunk::environment::outskirtShadowCacheKey(7,asset,pose,exclusions),
        "Prepared exclusions not shared correctly");
    exclusions[0]=1;
    check(prepareGltfSceneContentRevision(asset,pose,exclusions).exclusions!=hidden.exclusions,
        "In-place exclusion edit was missed");
    ++pose.assetGeneration;
    check(!prepareGltfSceneContentRevision(asset,pose,{}).staticCompatible,
        "Prepared revision accepted mismatched generation");
    --pose.assetGeneration;
    const auto probeInitial=probeRevision();
    check(probeRevision(8)!=probeInitial,"Probe scene owner not distinguished");
    check(probeRevision(7,std::array<int,1>{1})!=probeInitial,"Probe exclusion not invalidated");
#ifdef _WIN32
    _putenv_s("PHLOSION_DISABLE_STATIC_SHADOW_CACHE","1");
#else
    setenv("PHLOSION_DISABLE_STATIC_SHADOW_CACHE","1",1);
#endif
    check(probeRevision()==probeInitial,"Probe revision depends on shadow-cache policy");
    check(!cyberpunk::environment::outskirtShadowCacheKey(7,prepared).scene,
        "Prepared shadow ignored current cache-disable policy");
    check(cyberpunk::environment::outskirtProbeRevision(7,prepared)==probeInitial,
        "Shared content coupled probes to shadow-cache policy");
#ifdef _WIN32
    _putenv_s("PHLOSION_DISABLE_STATIC_SHADOW_CACHE","");
#else
    unsetenv("PHLOSION_DISABLE_STATIC_SHADOW_CACHE");
#endif
    const auto initial=key();
    check(cached(view)==initial && cached(view)==initial,"Stable memoized key changed");
    auto movedLight=light;movedLight.position[0]=100;
    const auto movedView=rectLightShadowView(movedLight);
    check(cached(movedView)==cyberpunk::environment::outskirtShadowCacheKey(7,asset,pose,{},&movedView),
        "Projection change retained stale spatial membership");
    check(cached(view)==initial,"Restored projection lost membership");
    check(cache.key(0,{},asset,pose,{},view).scene==0,"Unsupported content reused cached key");
    check(initial.scene==7&&initial.revision,"Missing valid key");
    pose.global[1]=glm::translate(glm::mat4(1),glm::vec3(110,0,0));
    check(key()==initial,"Distant transform invalidated unrelated light");
    check(probeRevision()!=probeInitial,"Probe scene transform not invalidated");
    pose.global[1]=glm::translate(glm::mat4(1),glm::vec3(1,0,0));
    check(!(key()==initial),"Entering caster not invalidated");
    check(cached(view)==key(),"Memoized entry missed changed scene contents");
    pose.global[1]=glm::translate(glm::mat4(1),glm::vec3(100,0,0));
    check(key()==initial,"Leaving caster retained stale membership");
    check(cached(view)==initial,"Memoized entry retained a departed caster");
    pose.global[0]=glm::translate(glm::mat4(1),glm::vec3(1,0,0));
    check(!(key()==initial),"Visible caster motion not invalidated");
    pose.global[0]=glm::mat4(1);
    check(key(std::array<int,1>{1})==initial,"Excluded distant node changed key");
    check(!(key(std::array<int,1>{0})==initial),"Removing visible caster kept old key");
    asset.primitives[1].boundsValid=false;
    const auto unknown=key();pose.global[1]=glm::translate(glm::mat4(1),glm::vec3(110,0,0));
    check(!(key()==unknown),"Unknown bounds were optimistically excluded");
    asset.primitives[1].boundsValid=true;asset.primitives[1].boundsMin[0]=std::numeric_limits<float>::quiet_NaN();
    const auto nonfinite=key();pose.global[1]=glm::translate(glm::mat4(1),glm::vec3(120,0,0));
    check(!(key()==nonfinite),"Nonfinite bounds were excluded");
    asset.primitives[1].skinIndex=0;check(key().scene==0,"Untracked deforming caster accepted");
    asset.primitives[1].skinIndex=-1;asset.primitives[1].boundsMin[0]=-.5f;
    ++asset.generation;++pose.assetGeneration;check(!(key()==initial),"Asset reload not invalidated");
    --pose.assetGeneration;check(key().scene==0,"Mismatched snapshot cached");
    check(cached(view).scene==0,"Memoized entry accepted mismatched snapshot");
    std::cout<<"PASS spatial static caster membership, transforms, unknown bounds and reload\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
