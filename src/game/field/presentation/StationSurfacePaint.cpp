#include "game/field/presentation/ExplorationPresentation.h"
#include "engine/render/gltf/PrimitiveSceneAssets.h"

#include <algorithm>
#include <array>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <ranges>
#include <stdexcept>

namespace cyberpunk::field::presentation {
namespace {
using namespace render::gltf::scene;

constexpr std::array<std::string_view,4> preparedPaintSurfaces{
    "station/forecourt-ground","station/road","station/stand-shell","station/stand-apron"
};

const engine::scene::StaticMesh* paintableMesh(const StationActor& actor) {
    const auto* parts=std::get_if<engine::scene::ActorComponents>(&actor.settings);
    return actor.enabled&&parts&&parts->mesh&&!parts->hinge?&*parts->mesh:nullptr;
}

const auto& brushMask() {
    static const auto mask=[] {
        constexpr int extent=64;
        std::array<unsigned char,extent*extent*4> pixels{};
        for(int y=0;y<extent;++y) for(int x=0;x<extent;++x) {
            const float u=(x+.5f)/extent*2-1,v=(y+.5f)/extent*2-1;
            const float distance=std::sqrt(u*u+v*v);
            const auto grain=.75f+.25f*float(((x*73)^(y*151)^(x*y*17))&255)/255;
            const auto feather=1-glm::smoothstep(.25f,.99f,distance);
            const auto offset=4*(y*extent+x);
            pixels[offset]=pixels[offset+1]=pixels[offset+2]=255;
            pixels[offset+3]=static_cast<unsigned char>(255*feather*grain);
        }
        return pixels;
    }();
    return mask;
}
}

render::gltf::scene::PaintMeshView ExplorationPresentation::paintTarget(std::string_view target,std::string_view asset,
    std::span<const StationActor> actors) const {
    using namespace render::gltf::scene;
    if(target.starts_with("outskirt/")) {
        if(authoredOnly_) return {};
        if(std::ranges::find(preparedPaintSurfaces,asset)==preparedPaintSurfaces.end()) return {};
        const auto* part=stationAssetPart(asset);
        if(!part||target!=part->id) return {};
        return {outskirt_.get(),outskirtPose_.global,glm::mat4(1),part->excludedNodes};
    }
    const auto found=std::ranges::find(actors,target,&StationActor::id);
    if(found==actors.end()) return {};
    const auto* mesh=paintableMesh(*found);
    if(!mesh||asset!=mesh->asset) return {};
    const auto* part=stationAssetPart(asset);
    const auto primitive=primitiveSceneAsset(asset);
    const auto* imported = stationImport(asset);
    if (!part && !primitive && !imported) return {};
    const auto origin = imported ? stationImportOrigin(*imported) : (part ? part->origin : glm::vec3(0));
    const glm::mat4 placement=glm::translate(glm::mat4(1),found->position)*
        glm::mat4_cast(engine::scene::staticMeshRotation(*mesh))*
        glm::scale(glm::mat4(1),primitive?engine::scene::primitiveMeshDimensions(*mesh):glm::vec3(mesh->scale))*
        glm::translate(glm::mat4(1),-origin);
    static constexpr std::array<glm::mat4,1> unit{glm::mat4(1)};
    if (imported) return {imported->asset.get(),unit,placement,{}};
    if(primitive) return {primitive.get(),unit,placement,{}};
    return {outskirt_.get(),outskirtPose_.global,placement,part->excludedNodes};
}

std::optional<ExplorationPresentation::MeshSurfacePick> ExplorationPresentation::pickMeshSurface(
    std::span<const StationActor> actors,glm::vec3 from,glm::vec3 to,std::string_view ignore) const {
    SurfaceRay ray{from,to,ignore};
    pickMeshSurfaces(actors,{&ray,1});
    return std::move(ray.picked);
}

void ExplorationPresentation::pickMeshSurfaces(std::span<const StationActor> actors,std::span<SurfaceRay> rays) const {
    using namespace render::gltf::scene;
    if(rays.empty()) return;
    std::vector<PaintSurfaceRay> tests;
    tests.reserve(rays.size());
    for(auto& ray:rays) {
        ray.picked.reset();
        tests.push_back({ray.from,ray.to});
    }
    // Even a part that cannot receive paint can hide a farther surface.
    std::vector<float> distances(rays.size(),1.f);
    if(!authoredOnly_&&outskirt_) {
        pickPaintSurfaces({outskirt_.get(),outskirtPose_.global,glm::mat4(1),atmosphereBackdropNodes_},tests);
        for(std::size_t i=0;i<tests.size();++i) if(const auto& base=tests[i].hit) {
            distances[i]=base->fraction;
            for(const auto asset:preparedPaintSurfaces) {
                const auto* part=stationAssetPart(asset);
                if(!part||std::ranges::binary_search(part->excludedNodes,base->nodeIndex)) continue;
                rays[i].picked=MeshSurfacePick{*base,glm::mat4(1),part->id,part->assetId};
                break;
            }
        }
    }
    for(const auto& actor:actors) {
        const auto* mesh=paintableMesh(actor);
        if(!mesh) continue;
        const auto view=paintTarget(actor.id,mesh->asset,{&actor,1});
        if(!view.asset) continue;
        pickPaintSurfaces(view,tests);
        for(std::size_t i=0;i<tests.size();++i) {
            const auto& hit=tests[i].hit;
            if(!hit||hit->fraction>=distances[i]||actor.id==rays[i].ignore) continue;
            distances[i]=hit->fraction;
            rays[i].picked=MeshSurfacePick{*hit,view.placement,actor.id,mesh->asset};
        }
    }
}

void ExplorationPresentation::releasePaint() {
    if(paintScope_) {
        if(!scopes_->requestWorldResourceScopeRelease(paintScope_)) std::terminate();
        paintScope_=0;
    }
}

void ExplorationPresentation::drawSurfacePaint(IRenderBackend& renderer,const glm::mat4& vp,int width,int height,
    const camera::ExplorationCameraPose& camera,std::span<const engine::scene::MeshPaintStamp> stamps,
    std::span<const StationActor> actors,bool live) {
    using namespace render::gltf::scene;
    const bool sameActors=std::ranges::equal(actors,paintActors_);
    if(!std::ranges::equal(stamps,paintSnapshot_)||!sameActors) {
        releasePaint();
        const bool adding=sameActors&&stamps.size()>=paintSnapshot_.size()&&
            std::ranges::equal(stamps.first(paintSnapshot_.size()),paintSnapshot_);
        if(!adding) {
            paintVertices_.clear();
            paintIndices_.clear();
        }
        for(const auto& stamp:stamps.subspan(adding?paintSnapshot_.size():0)) {
            const auto target=paintTarget(stamp.target,stamp.materialSource,actors);
            if(target.asset) appendPaintGeometry(target,stamp,paintVertices_,paintIndices_);
        }
        paintSnapshot_.assign(stamps.begin(),stamps.end());
        if(!sameActors) paintActors_.assign(actors.begin(),actors.end());
    }
    if(paintIndices_.empty()) return;
    if(!live&&!paintScope_) paintScope_=scopes_->createWorldResourceScope(16*1024*1024);
    const auto scope=live?scope_:paintScope_;
    if(!scope||!scopes_->beginWorldResourceScope(scope)) throw std::runtime_error("Mesh paint scope admission failed");

    IRenderBackend::WorldTextureData material;
    material.key=material.cacheKey="station-mesh-paint-soft-mask-v1";
    material.rgba=brushMask().data();
    material.width=material.height=64;
    material.wrapS=material.wrapT=33071;
    material.alphaMode=2;
    material.metallicFactor=0;
    material.roughnessFactor=.92f;
    material.directionalShadowCaster=false;
    material.environment=lastEnvironment_;
    material.environment.surfaceWeatherEnabled=false;
    material.cameraPosX=camera.position.x;
    material.cameraPosY=camera.position.y;
    material.cameraPosZ=camera.position.z;
    material.cameraForwardX=camera.forward.x;
    material.cameraForwardY=camera.forward.y;
    material.cameraForwardZ=camera.forward.z;
    if(live)
        renderer.drawWorldIndexedMeshTextured(paintVertices_.data(),paintVertices_.size(),
            paintIndices_.data(),paintIndices_.size(),&material,glm::value_ptr(vp),width,height);
    else
        renderer.drawWorldIndexedMeshTexturedCached("station-mesh-paint-geometry",paintVertices_.data(),paintVertices_.size(),
            paintIndices_.data(),paintIndices_.size(),&material,glm::value_ptr(vp),width,height);
    if(!scopes_->endWorldResourceScope()) throw std::runtime_error("Mesh paint scope close failed");
}

} // namespace cyberpunk::field::presentation
