#pragma once

#include "game/field/presentation/StationStaticMeshes.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include <algorithm>
#include <map>
#include <limits>

namespace cyberpunk::field::presentation {

// A case can contain individually colored placements. Retain only effective
// linear multipliers, keyed by placement and authored material number.
using FreezerTints=std::map<std::pair<std::size_t,std::uint32_t>,glm::vec3>;
inline void collectFreezerTints(FreezerTints& result,std::size_t placement,const StationImport& model,
                                glm::vec3 whole,const StationActor& actor) {
    if(whole==glm::vec3(1)&&actor.slotTints.empty()) return;
    for(std::uint32_t i=0;i<model.asset->materials.size();++i) {
        const auto slot=actor.slotTints.find(i);
        auto color=whole;
        if(slot!=actor.slotTints.end()) color*=slot->second.color;
        if(color!=glm::vec3(1)) result.emplace(std::pair{placement,i},color);
    }
}

inline constexpr std::size_t freezerGeometryBudget=60ull*1024*1024;
inline constexpr std::string_view marketPanelRevision="forge/static/13640527160378593186";

inline bool isFreezerDrink(std::string_view id) {
    return id.ends_with("/stand-fresh-water.phlo") || id.ends_with("/stand-lemonade.phlo") ||
           id.ends_with("/stand-soda-pop.phlo");
}

inline bool isStandStock(std::string_view id) {
    return isStandRemedy(id) || isFreezerDrink(id) || id.ends_with("/potion-lite.phlo") ||
           id.ends_with("/super-potion-lite.phlo");
}

// Only the exact full-detail Forge revision can opt into its companion.
// Keep these out of the editor's placeable object mount.
inline bool loadStockLod(const StationImport& full,StationImport& small,std::string* error) {
    namespace fs=std::filesystem;
    const auto& asset=*full.asset;
    const fs::path path(asset.sourcePath);
    const auto folder=path.parent_path().parent_path().parent_path();
    const auto revision=fs::path(asset.sourceIdentity).filename();
    const auto companion=folder/"stock-lod"/"objects"/revision/path.filename();
    small={};
    std::error_code ec;
    if(!fs::exists(companion,ec) && !ec) return true;
    if(fs::canonical(companion,ec)!=companion || ec) {
        if(error) *error="Invalid stock LOD path for "+asset.sourcePath;
        return false;
    }
    if(!engine::render::gltf::scene::loadCookedStaticScene(companion,small,error)) return false;
    const auto sameSurface=[](const auto& a,const auto& b) {
        return a.alphaMode==b.alphaMode && a.alphaCutoff==b.alphaCutoff &&
            a.baseColor.contentHash==b.baseColor.contentHash && a.hasBaseColorMap==b.hasBaseColorMap &&
            a.roughnessFactor==b.roughnessFactor && a.metallicFactor==b.metallicFactor;
    };
    if(small.asset->stats.indexCount>=asset.stats.indexCount ||
       !std::ranges::equal(small.asset->materials,asset.materials,sameSurface) ||
       glm::distance(small.minimum,full.minimum)>.00001f || glm::distance(small.maximum,full.maximum)>.00001f) {
        if(error) *error="Invalid stock LOD for "+asset.sourcePath;
        return false;
    }
    return true;
}

// Measure the complete projected box, even when partly outside the viewport.
// An item crossing the eye plane always retains its close-up model.
inline float stockPixels(const StationImport& model,const glm::mat4& clip,int width,int height) {
    glm::vec2 low(std::numeric_limits<float>::max()), high(-low);
    for(float x:{model.minimum.x,model.maximum.x})
    for(float y:{model.minimum.y,model.maximum.y})
    for(float z:{model.minimum.z,model.maximum.z}) {
        const auto p=clip*glm::vec4(x,y,z,1);
        if(p.w<=0.f) return std::numeric_limits<float>::max();
        const auto screen=glm::vec2(p)/p.w;
        low=glm::min(low,screen);
        high=glm::max(high,screen);
    }
    return .5f*std::max((high.x-low.x)*width,(high.y-low.y)*height);
}

inline bool useSmallStock(float pixels,bool previouslySmall) {
    return pixels<(previouslySmall?64.f:52.f);
}

// The original island's two opaque backing faces span +/-1.450 m and
// Y 0.132..1.491 m. Inset the blocker and require all eight sight lines
// to cross it. The top row and any exposed edge remain visible.
inline bool behindMarketPanel(glm::vec3 eye,const StationImport& model,const glm::mat4& panelFromModel) {
    if(std::abs(eye.z)<=.026f) return false;
    for(float x:{model.minimum.x,model.maximum.x})
    for(float y:{model.minimum.y,model.maximum.y})
    for(float z:{model.minimum.z,model.maximum.z}) {
        const auto p=glm::vec3(panelFromModel*glm::vec4(x,y,z,1));
        if(p.z*eye.z>=0.f) return false;
        const auto hit=glm::mix(eye,p,eye.z/(eye.z-p.z));
        if(std::abs(hit.x)>1.44f || hit.y<.142f || hit.y>1.481f) return false;
    }
    return true;
}

} // namespace cyberpunk::field::presentation
