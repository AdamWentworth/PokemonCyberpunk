#include "game/field/presentation/StationBoundary.h"
#include <glm/gtc/matrix_transform.hpp>
#include <stdexcept>

namespace cyberpunk::field::presentation {
using namespace engine::render::gltf::scene;
StationBoundary::StationBoundary(const StationLayout& layout) {
    std::uint64_t hash=1469598103934665603ull;
    for(unsigned char c:layout.json().dump()) hash=(hash^c)*1099511628211ull;
    asset_.sourceIdentity="station-boundary-"+std::to_string(hash);asset_.generation=1;
    asset_.nodes.resize(1);asset_.nodes[0].name="Station perimeter";
    pose_.assetIdentity=asset_.sourceIdentity;pose_.assetGeneration=1;pose_.global={glm::mat4(1)};
    pose_.palettes.resize(2);
    const std::array<std::array<float,4>,2> colors{{{.09f,.075f,.065f,1},{.65f,.48f,.15f,1}}};
    for(int m=0;m<2;++m) {
        GltfSceneMaterial mat;mat.name="Boundary material "+std::to_string(m);
        mat.baseColorFactor=colors[m];mat.roughnessFactor=.88f;mat.metallicFactor=m==0?.5f:0.f;
        mat.baseColor={};mat.baseColor.rgba={255,255,255,255};mat.baseColor.width=mat.baseColor.height=1;
        mat.baseColor.key=mat.baseColor.cacheKey="station-boundary-white-v1";
        mat.bindKey="station-boundary-material-"+std::to_string(m);
        asset_.materials.push_back(mat);
        GltfScenePrimitive primitive;primitive.nodeIndex=0;primitive.materialIndex=m;
        primitive.geometryKey=asset_.sourceIdentity+"/"+std::to_string(m);
        asset_.primitives.push_back(primitive);
    }
    // Outward-facing independent faces keep crisp industrial edges and correct normals.
    const glm::vec3 corners[]={{-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}};
    const int faces[][4]={{0,3,2,1},{4,5,6,7},{0,4,7,3},{1,2,6,5},{3,7,6,2},{0,1,5,4}};
    int serial=0;
    for(const auto& box:layout.boxes()) {
        auto& primitive=asset_.primitives[box.material];
        const auto rotation=glm::rotate(glm::mat4(1),box.yaw,glm::vec3(0,1,0));
        const float weather=.80f+.04f*(serial++%6);
        for(const auto& face:faces) {
            const auto n=glm::vec3(rotation*glm::vec4(glm::normalize(glm::cross(corners[face[1]]-corners[face[0]],corners[face[2]]-corners[face[0]])),0));
            auto start=static_cast<std::uint32_t>(primitive.vertices.size());
            for(int index:face) {
                const auto p=box.center+glm::vec3(rotation*glm::vec4(corners[index]*box.half,0));
                WorldMeshVertex v;v.x=p.x;v.y=p.y;v.z=p.z;v.nx=n.x;v.ny=n.y;v.nz=n.z;
                v.r=v.g=v.b=weather;primitive.vertices.push_back(v);
            }
            for(auto index:{0u,1u,2u,0u,2u,3u}) primitive.indices.push_back(start+index);
        }
    }
    for(auto& p:asset_.primitives) p.triangleCount=p.indices.size()/3;
}
void StationBoundary::draw(IRenderBackend& renderer,GltfSceneDrawOptions options) const {
    options.excludedNodes={};options.emissiveFactors={};options.baseColorFactors={};
    options.materialMode=2;
    GltfSceneDrawStats stats;std::string error;
    if(!drawGltfSceneAsset(renderer,asset_,pose_,options,stats,&error)) throw std::runtime_error(error);
}
}
