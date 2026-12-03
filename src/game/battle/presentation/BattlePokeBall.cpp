#include "game/battle/presentation/BattlePokeBall.h"
#include <nlohmann/json.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace cyberpunk::battle::presentation {
namespace {
using namespace engine::render::gltf::scene;
glm::vec3 point(const vfxlibrary::Vec3& v) { return {v[0],v[1],v[2]}; }
void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error("SV battle ball: " + message);
}
std::array<std::size_t,3> landmarks(const vfxlibrary::Mesh& mesh) {
    require(mesh.vertices.size()==mesh.uvs.size(),"missing source UV landmarks");
    const std::array<vfxlibrary::Vec2,3> uv{{{.013089f,.733724f},{.78708553f,.73350692f},{.5f,0}}};
    std::array<std::size_t,3> result{};
    for (std::size_t axis=0;axis<3;++axis) {
        bool found=false; float furthest=-1;
        for(std::size_t i=0;i<mesh.uvs.size();++i) {
            if(std::abs(mesh.uvs[i][0]-uv[axis][0])>1e-5f ||
               std::abs(mesh.uvs[i][1]-uv[axis][1])>1e-5f) continue;
            // The native atlas reuses this UV for several equator vertices.
            // The antipode is the candidate furthest from the button pole.
            const float distance=axis==1 ? glm::length(point(mesh.vertices[i])-
                point(mesh.vertices[result[0]])) : 0;
            if(!found || distance>furthest) {result[axis]=i;furthest=distance;found=true;}
        }
        require(found,"source ball atlas changed: " + mesh.id);
    }
    return result;
}
glm::mat4 placement(std::span<const vfxlibrary::Vec3> vertices,
                    const std::array<std::size_t,3>& markers, bool centered) {
    for(auto marker:markers)require(marker<vertices.size(),"source topology changed");
    const auto front=point(vertices[markers[0]]), back=point(vertices[markers[1]]);
    const auto center=(front+back)*.5f;
    const auto x=(front-back)*.5f;
    auto y=point(vertices[markers[2]])-center;
    const float radius=glm::length(x);
    require(std::isfinite(radius) && radius>1e-5f &&
        std::abs(glm::length(y)/radius-1)<.002f &&
        std::abs(glm::dot(x,y)/(radius*radius))<.002f,"degenerate ball registration");
    y=glm::normalize(y-x*(glm::dot(x,y)/(radius*radius)))*radius;
    const auto z=glm::normalize(glm::cross(x,y))*radius;
    return {glm::vec4(x,0),glm::vec4(y,0),glm::vec4(z,0),
            glm::vec4(centered ? glm::vec3(0) : center,1)};
}
glm::mat4 sourceFrame(std::span<const vfxlibrary::Vec3> vertices,
                      std::span<const vfxlibrary::Vec2> uvs) {
    const std::array<vfxlibrary::Vec2,3> keys{{{.013089f,.733724f},{.99345547f,.733724f},{.5f,0}}};
    std::array<glm::vec3,3> points;
    require(vertices.size()==uvs.size(),"source frame UV count changed");
    for(std::size_t k=0;k<keys.size();++k) {
        auto found=std::find_if(uvs.begin(),uvs.end(),[&](auto uv) {
            return std::abs(uv[0]-keys[k][0])<1e-5f && std::abs(uv[1]-keys[k][1])<1e-5f;
        });
        require(found!=uvs.end(),"source frame is missing a registration landmark");
        points[k]=point(vertices[std::distance(uvs.begin(),found)]);
    }
    const auto x=points[1]-points[0];
    auto y=points[2]-points[0];
    const float length=glm::length(x);
    require(length>1e-5f && glm::length(glm::cross(x,y))>1e-7f,"degenerate source frame");
    y=glm::normalize(y-x*(glm::dot(x,y)/(length*length)))*length;
    return {glm::vec4(x,0),glm::vec4(y,0),
            glm::vec4(glm::normalize(glm::cross(x,y))*length,0),glm::vec4(points[0],1)};
}
}

BattlePokeBall::BattlePokeBall(const std::filesystem::path& manifest) {
    std::ifstream stream(manifest);
    const auto config=nlohmann::json::parse(stream);
    require(config.at("schema")=="cyberpunk.battle-pokeball/v1","unsupported manifest");
    const auto path=(manifest.parent_path()/config.at("model").get<std::string>()).lexically_normal();
    std::string error;
    if (!loadGltfSceneAsset(path.string(),model_,&error)) {
        throw std::runtime_error("SV battle ball: could not load " + path.string() + ": " +
                                 error + " (restore the private model depot)");
    }
    require(model_->sourceIdentity==config.at("identity").get<std::string>(),"model identity differs from publication");
    require(model_->stats.vertexCount==733 && model_->stats.indexCount==3078 &&
        model_->materials.size()==1 && model_->primitives.size()==2,"model topology changed");
    const auto& material=model_->materials.front();
    require(material.hasBaseColorMap && material.hasNormalMap && material.hasMetallicRoughnessMap &&
        material.hasOcclusionMap && material.baseColor.width==512 && material.normal.width==512,
        "missing source surface maps");
    const auto poseReady=sampleGltfScenePose(model_,0,kBindPoseClip,pose_,&error);
    require(poseReady,error);
}

vfxlibrary::Effect BattlePokeBall::replace(vfxlibrary::Effect effect,std::size_t group) {
    require(group<tracks_.size() && tracks_[group].empty(),"duplicate choreography group");
    clocks_[group].durationMs=effect.durationMs;
    std::erase_if(effect.meshes,[&](auto& mesh) {
        const bool surface=group==2 ? mesh.id=="trainer/trainer-04/ef44789f/0" :
            mesh.id.ends_with("/optional-poke-ball");
        const bool specular=group==2 ? mesh.id=="trainer/trainer-04/ef44789f/0/specular" :
            mesh.id.ends_with("/optional-poke-ball-specular");
        if(surface) {
            const auto markers=landmarks(mesh);
            const auto local=glm::inverse(sourceFrame(mesh.vertices,mesh.uvs))*
                placement(mesh.vertices,markers,false) *
                // Captured atlas registers its button on +X; the SV prop uses +Z.
                glm::mat4(glm::vec4(0,0,-1,0),glm::vec4(0,1,0,0),
                          glm::vec4(1,0,0,0),glm::vec4(0,0,0,1));
            // Held-ball submissions change topology as native culling changes.
            // Resolve landmarks from each frame's UVs, never stale vertex indices.
            for(std::size_t i=0;i<mesh.vertexFrames.size();++i)if(!mesh.vertexFrames[i].empty())
                sourceFrame(mesh.vertexFrames[i],mesh.uvFrames.empty() ? mesh.uvs : mesh.uvFrames.at(i));
            tracks_[group].push_back({std::move(mesh),local});
        }
        return surface || specular;
    });
    require(tracks_[group].size()==(group==2 ? 1u : 2u),"incomplete captured ball paths");
    return effect;
}

std::vector<glm::mat4> BattlePokeBall::placements(std::size_t group,std::int64_t ms,bool centered) const {
    std::vector<glm::mat4> result;
    for(const auto& track:tracks_.at(group)) {
        const auto sample=clocks_[group].sampleMesh(track.mesh,ms,false);
        if(!sample.vertices.empty()) {
            auto transform=sourceFrame(sample.vertices,sample.uvs)*track.localFromFrame;
            if(centered)transform[3]=glm::vec4(0,0,0,1);
            result.push_back(transform);
        }
    }
    return result;
}

void BattlePokeBall::collect(GltfSceneViewFamily& family,std::size_t group,std::int64_t ms,
    const glm::mat4& world,std::uint64_t motionBase,std::vector<Collected>& result,bool centered) const {
    // Keep authored track identity even when another ball becomes invisible.
    for(std::size_t trackIndex=0;trackIndex<tracks_.at(group).size();++trackIndex) {
        const auto& track=tracks_[group][trackIndex];
        const auto sample=clocks_[group].sampleMesh(track.mesh,ms,false);
        if(sample.vertices.empty())continue;
        auto transform=sourceFrame(sample.vertices,sample.uvs)*track.localFromFrame;
        if(centered)transform[3]=glm::vec4(0,0,0,1);
        const auto placed=world*transform;
        std::array<float,16> placement;std::copy_n(glm::value_ptr(placed),16,placement.begin());
        std::size_t object;std::string error;
        require(family.collect(model_,pose_,placement,object,&error),error);
        result.push_back({object,motionBase+trackIndex,placement});
    }
}

void BattlePokeBall::prewarm(IRenderBackend& renderer) const {
    GltfSceneDrawOptions options;options.prewarmOnly=true;options.surfaceWidth=1;options.surfaceHeight=1;
    GltfSceneDrawStats stats;std::string error;
    require(drawGltfSceneAsset(renderer,*model_,pose_,options,stats,&error),error);
}

void BattlePokeBall::render(IRenderBackend& renderer,std::size_t group,std::int64_t ms,
    const glm::mat4& world,const engine::camera::BattleCameraPose& camera,const float* vp,
    int width,int height,bool centered,const engine::render::WorldEnvironmentLighting& environment) const {
    GltfSceneDrawOptions options;
    std::copy_n(vp,16,options.viewProjectionMatrix.begin());
    options.surfaceWidth=width;options.surfaceHeight=height;
    std::copy_n(glm::value_ptr(camera.position),3,options.cameraPosition.begin());
    std::copy_n(glm::value_ptr(camera.lookTarget),3,options.cameraTarget.begin());
    std::copy_n(glm::value_ptr(camera.forward),3,options.cameraForward.begin());
    options.environment=environment;
    for(const auto& transform:placements(group,ms,centered)) {
        const auto placed=world*transform;
        std::copy_n(glm::value_ptr(placed),16,options.instanceTransform.begin());
        GltfSceneDrawStats stats;std::string error;
        require(drawGltfSceneAsset(renderer,*model_,pose_,options,stats,&error),error);
    }
}
}
