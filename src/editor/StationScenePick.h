#pragma once

#include "engine/editor/EditorScenePick.h"
#include "game/field/presentation/StationStaticMeshes.h"

#include <algorithm>

namespace cyberpunk::editor {

// Keep one hit per actor even when the renderer draws the shelf as a batch.
inline std::vector<engine::editor::ScenePick> stationScenePicks(
        std::span<const field::StationActor> actors,glm::vec3 from,glm::vec3 to,bool showRoom,
        std::string_view marker,const auto& viewFor) {
    using namespace engine::editor;
    struct Entry { float fraction; const field::StationActor* actor; ScenePickKind kind; };
    std::vector<Entry> hits;
    const field::StationActor* guide=nullptr;
    for(const auto& actor:actors) {
        if(!actor.enabled||(actor.insideStand&&!showRoom)) continue;
        const auto* c=std::get_if<engine::scene::ActorComponents>(&actor.settings);
        if(!c||!c->mesh) {
            if(actor.id==marker) guide=&actor;
            continue;
        }
        const auto view=viewFor(actor,*c);
        if(!view.asset) continue;
        if(const auto hit=engine::render::gltf::scene::pickRigidSurface(view,from,to)) {
            const bool glass=field::presentation::stationGlassOrFilm(c->mesh->asset);
            hits.push_back({hit->fraction,&actor,glass?ScenePickKind::PassThrough:ScenePickKind::Surface});
        }
    }
    std::ranges::stable_sort(hits,{},&Entry::fraction);
    std::vector<ScenePick> choices;
    if(guide) choices.push_back({guide->id,guide->name,ScenePickKind::Marker});
    for(const auto& hit:hits) choices.push_back({hit.actor->id,hit.actor->name,hit.kind});
    return choices;
}

} // namespace cyberpunk::editor
