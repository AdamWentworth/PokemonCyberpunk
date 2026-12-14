#pragma once

#include "engine/editor/EditorCollisionPreview.h"
#include "engine/render/gltf/PrimitiveSceneAssets.h"
#include "game/field/StationActorRuntime.h"
#include "game/field/presentation/StationStaticMeshes.h"
#include <glm/gtc/constants.hpp>
#include <array>
#include <cmath>
#include <map>
#include <memory>

namespace cyberpunk::editor {

class StationCollisionPreview {
    using Kind=engine::editor::CollisionEdgeKind;
    using Edge=engine::editor::CollisionEdge;
    using Asset=engine::render::gltf::scene::GltfSceneAsset;
    struct Outline {
        std::weak_ptr<const Asset> asset;
        std::vector<Edge> creases;
    };
    std::array<Outline,2> outlines_;

    // A placement conflict shows both meshes every frame. Keep the pair
    // in local space without extending either imported asset's lifetime.
    const std::vector<Edge>& prepare(const std::shared_ptr<const Asset>& asset) {
        auto& [current,previous]=outlines_;
        if(current.asset.lock()==asset) return current.creases;
        std::swap(current,previous);
        if(current.asset.lock()==asset) return current.creases;
        // Join split UV vertices by position and omit flat triangle edges.
        using Point=std::array<float,3>;
        struct Face {glm::vec3 normal;bool flat=false;};
        std::map<std::pair<Point,Point>,Face> edges;
        for(const auto& part:asset->primitives) {
            auto point=[&](std::size_t index) {
                const auto& v=part.vertices[part.indices[index]];
                return glm::vec3(v.x,v.y,v.z);
            };
            for(std::size_t i=0;i+2<part.indices.size();i+=3) {
                const std::array p{point(i),point(i+1),point(i+2)};
                const auto n=glm::cross(p[1]-p[0],p[2]-p[0]);
                if(glm::dot(n,n)<1e-18f) continue;
                const auto normal=glm::normalize(n);
                for(int j=0;j<3;++j) {
                    const auto a=p[j],b=p[(j+1)%3];
                    Point left{a.x,a.y,a.z},right{b.x,b.y,b.z};
                    if(right<left) std::swap(left,right);
                    auto [it,fresh]=edges.try_emplace(std::pair{left,right},Face{normal});
                    if(!fresh) it->second.flat=glm::dot(normal,it->second.normal)>.99999f;
                }
            }
        }
        current.creases.clear();
        for(const auto& [edge,face]:edges) if(!face.flat) {
            const auto& [a,b]=edge;
            current.creases.push_back({{a[0],a[1],a[2]},{b[0],b[1],b[2]}});
        }
        current.asset=asset;
        return current.creases;
    }

public:
    std::vector<Edge> inspect(const field::StationActor& actor,float yaw,
                             const field::presentation::StationImport* imported=nullptr) {
        std::vector<Edge> out;
        const auto* c=std::get_if<engine::scene::ActorComponents>(&actor.settings);
        if(!actor.enabled||!c) return out;
        auto box=[&](glm::vec3 center,glm::vec3 half,glm::quat rotation,Kind kind) {
            const auto corner=[&](int i) {
                return center+rotation*glm::vec3(i&1?half.x:-half.x,i&2?half.y:-half.y,i&4?half.z:-half.z);
            };
            for(int i=0;i<8;++i) for(int axis:{1,2,4}) if(!(i&axis))
                out.push_back({corner(i),corner(i|axis),kind});
        };
        auto capsule=[&](glm::vec3 center,float radius,float cylinder,Kind kind) {
            const glm::vec3 up(0,1,0),x(1,0,0),z(0,0,1);
            auto arc=[&](glm::vec3 pivot,glm::vec3 a,glm::vec3 b,int steps) {
                auto previous=pivot+a*radius;
                for(int i=1;i<=steps;++i) {
                    const auto angle=glm::two_pi<float>()*i/32.f;
                    const auto next=pivot+radius*(a*std::cos(angle)+b*std::sin(angle));
                    out.push_back({previous,next,kind});
                    previous=next;
                }
            };
            arc(center+up*cylinder,x,z,32);
            if(cylinder>0) arc(center-up*cylinder,x,z,32);
            for(auto axis:{x,z}) {
                arc(center+up*cylinder,axis,up,16);
                arc(center-up*cylinder,axis,-up,16);
                if(cylinder>0) for(float sign:{1.f,-1.f}) {
                    const auto at=center+axis*(sign*radius);
                    out.push_back({at+up*cylinder,at-up*cylinder,kind});
                }
            }
        };
        if(c->trigger) {
            const auto at=field::stationTriggerCenter(actor.position,*c);
            if(c->trigger->radius) capsule(at,*c->trigger->radius,0,Kind::Trigger);
            else box(at,c->trigger->half,{1,0,0,0},Kind::Trigger);
        }
        if(c->character&&c->character->solid) {
            const auto& body=*c->character;
            capsule(actor.position+glm::vec3(0,body.capsuleHalfHeight,0),body.capsuleRadius,
                    body.capsuleHalfHeight-body.capsuleRadius,Kind::Solid);
        } else if(c->mesh&&c->mesh->solid) {
            const auto& mesh=*c->mesh;
            const auto rotation=engine::scene::staticMeshRotation(mesh,yaw);
            const auto primitive=engine::render::gltf::scene::primitiveSceneAsset(mesh.asset);
            if(actor.meshCollision||primitive) {
                if(!primitive&&(!imported||!imported->asset)) return out;
                const auto& creases=prepare(primitive?primitive:imported->asset);
                const auto origin=primitive?glm::vec3{}:field::presentation::stationImportOrigin(*imported);
                const auto scale=primitive?engine::scene::primitiveMeshDimensions(mesh):glm::vec3(mesh.scale);
                auto world=[&](glm::vec3 p) { return actor.position+rotation*((p-origin)*scale); };
                for(const auto& edge:creases) out.push_back({world(edge.a),world(edge.b)});
            } else {
                const auto half=mesh.half*mesh.scale;
                box(field::stationBoxCenter(actor.position,rotation,half,c->hinge.has_value()),half,rotation,Kind::Solid);
                if(c->hinge) {
                    const float swing=c->hinge->swing;
                    const auto opened=engine::scene::staticMeshRotation(mesh,swing);
                    box(field::stationBoxCenter(actor.position,opened,half,true),half,opened,Kind::Travel);
                    const int steps=std::max(1,int(std::ceil(std::abs(swing)/5.f)));
                    const auto tip=[&](float angle) {
                        return actor.position+engine::scene::staticMeshRotation(mesh,angle)*glm::vec3(half.x*2,0,0);
                    };
                    for(int i=0;i<steps;++i) out.push_back({tip(swing*i/steps),tip(swing*(i+1)/steps),Kind::Travel});
                }
            }
        }
        return out;
    }
};

} // namespace cyberpunk::editor
