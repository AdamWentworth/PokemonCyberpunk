#include "engine/assets/ResourceBank.h"
#include "engine/render/WorldShadowSchedule.h"
#include "engine/render/IWorldDeformationPreparation.h"
#include "engine/render/IWorldSurfaceBuffer.h"
#include "game/environment/DesertVegetation.h"
#include "game/environment/FoliageWind.h"
#include "game/environment/FoliageVisibility.h"
#include "game/environment/OutskirtReflections.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include "engine/render/gltf/GltfSceneAsset.h"
#include <cstring>
#include <fstream>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <stdexcept>

namespace cyberpunk::environment {
namespace {
using Vertex=IRenderBackend::WorldMeshVertex;
using Instance=IRenderBackend::WorldMeshInstance;
using Texture=IRenderBackend::WorldTextureData;
using Mip=IRenderBackend::WorldTextureMipLevel;
constexpr std::string_view kScrubSpecies="atriplex_b";
constexpr float kScrubScale=.65f;
void require(bool ok,const char* message) {if(!ok)throw std::runtime_error(std::string("Vegetation: ")+message);}
float number(const nlohmann::json& j,float lo=-10000,float hi=10000) {
    const float v=j.get<float>();require(std::isfinite(v)&&v>=lo&&v<=hi,"invalid finite parameter");return v;
}
double option(const char* key,double fallback,double lo,double hi) {
    const auto s=engine::env::get(key);if(!s)return fallback;
    std::size_t n=0;const double v=std::stod(*s,&n);
    require(n==s->size()&&std::isfinite(v)&&v>=lo&&v<=hi,"invalid review option");return v;
}
std::shared_ptr<const std::vector<unsigned char>> read(const std::filesystem::path& path,std::size_t size) {
    require(size>0&&size<16*1024*1024,"invalid vegetation payload size");
    const auto load=[path,size](engine::assets::ResourceLoadContext& context){
        auto bytes=context.read(path,16ull<<20);
        require(bytes.size()==size,"invalid payload; run Prepare-Outskirt-Foliage.ps1");
        auto out=std::make_shared<const std::vector<unsigned char>>(std::move(bytes));
        return engine::assets::ResourceValue<std::vector<unsigned char>>{out,out->size()};
    };
    if(auto* bank=engine::assets::currentResourceBank())
        return bank->acquire<std::vector<unsigned char>>("vegetation:"+engine::assets::canonicalResourcePath(path)+"/"+std::to_string(size),load);
    engine::assets::ResourceLoadContext context;return load(context).value;
}
struct Image {
    std::string key;
    int width=0,height=0;
    std::shared_ptr<const std::vector<unsigned char>> base,lower;
    std::vector<Mip> mips;
    void load(const std::filesystem::path& root,const std::string& name,int w,int h,bool chain) {
        require(w>0&&h>0&&w<=1024&&h<=1024,"texture dimensions exceed budget");
        key="vegetation/v2/"+name;width=w;height=h;base=read(root/(name+".rgba"),std::size_t(w)*h*4);
        mips.push_back({base->data(),w,h});if(!chain)return;
        std::size_t size=0;for(int x=w,y=h;x>1||y>1;){x=std::max(1,x/2);y=std::max(1,y/2);size+=std::size_t(x)*y*4;}
        lower=read(root/(name+"-mips.rgba"),size);std::size_t offset=0;
        for(;w>1||h>1;){w=std::max(1,w/2);h=std::max(1,h/2);mips.push_back({lower->data()+offset,w,h});offset+=std::size_t(w)*h*4;}
    }
};
struct Maps {Image color,normal,surface;};
struct Mesh {std::size_t maps=0;bool billboard=false;std::string key;std::vector<Vertex> vertices;std::vector<std::uint32_t> indices;};
struct Plant {glm::vec3 position;Instance instance;std::uint64_t motionId=0;float radius=4;};
struct Species {
    std::string id;std::size_t maps=0;float cutoff=.3f;FoliageWindModel wind;
    std::shared_ptr<engine::render::WorldDeformationSet> deformations=std::make_shared<engine::render::WorldDeformationSet>();
    engine::render::WorldDeformation deformation;
    std::array<float,64> palette{};std::vector<Mesh> lods;std::vector<Plant> plants;
    FoliageWindState state{};
    nlohmann::json appearance;
    float terrainHeight=0,crown=0,views=0;
    glm::vec3 tint(glm::vec3 position) const {
        const auto& gradient=appearance.at("gradient_samples");if(gradient.empty())return glm::vec3(-1);
        glm::vec2 xy=glm::trunc(glm::vec2(position.x,-position.z)*25.f)/25.f;
        auto p=glm::fract(glm::vec3(xy.x,xy.y,xy.x)*.1031f);
        p+=glm::dot(p,glm::vec3(p.y,p.z,p.x)+33.33f);
        const float preserve=appearance.at("preserveOriginalColor").get<float>();
        float t=.5f*glm::fract((p.x+p.y)*p.z)+.50001f-preserve;
        if(t<0||preserve>=1)return glm::vec3(-1);
        t/=1-preserve;
        const auto color=[](const auto& row){auto c=row.template get<std::array<float,3>>();return glm::vec3(c[0],c[1],c[2]);};
        const float u=glm::clamp(t*128.f-.5f,0.f,127.f);
        const auto lo=std::size_t(u),hi=std::min(lo+1,std::size_t(127));
        return glm::mix(color(gradient.at(lo)),color(gradient.at(hi)),u-float(lo));
    }
};

Plant makePlant(const Species& species,glm::vec3 position,float yaw,float scale,std::uint64_t identity) {
    const auto c=std::cos(yaw)*scale,s=std::sin(yaw)*scale;
    Plant plant{.position=position,.instance={},.motionId=identity,.radius=(4+species.crown)*scale};
    plant.instance.modelMatrix={c,0,-s,0,-s,0,-c,0,0,scale,0,0,position.x,position.y,position.z,1};
    const auto tint=species.tint(position);
    plant.instance.vertexColorMulR=tint.x;plant.instance.vertexColorMulG=tint.y;plant.instance.vertexColorMulB=tint.z;
    return plant;
}
}
struct DesertVegetation::Data {
    struct Selection {
        std::array<std::vector<Instance>,8> groups;
        std::array<std::vector<std::uint64_t>,8> motionIds;
    };
    struct View {
        glm::vec3 camera;
        std::array<float,16> matrix;
        std::vector<Selection> species;
        std::array<std::size_t,4> lodCounts{};
    };
    std::vector<View> views;
    std::size_t activeViews=0;
    glm::vec3 direction{};
    bool collected=false;
    std::size_t viewBuilds=0,viewReuses=0,windEvaluations=0;
    std::vector<Maps> maps;std::vector<Species> species;
    std::string sourcePath;
    std::vector<ScrubPlacement> placedScrub;
    std::size_t plants=0,textureBytes=0;std::array<float,6> distances{20,26,42,54,60,72};
    std::array<std::size_t,4> lodCounts{};std::size_t draws=0,triangles=0;
    unsigned frame=0,quality=1;
    float lodScale=1;
    float strength=.35f;double seconds=-1,overrideSeconds=-1;
    std::uint64_t checksum=0,shadowChecksum=0,visibleChecksum=0;
    bool disabled=false,reference=false,single=false,cpuReference=false;
    std::vector<glm::vec4> noise;
    std::vector<Vertex> referenceVertices;
    Texture texture(const Species& s,const Mesh& mesh) const {
        const auto& m=maps[mesh.maps];Texture t;const auto& a=s.appearance;
        t.key=t.cacheKey=m.color.key.c_str();t.rgba=m.color.base->data();t.width=m.color.width;t.height=m.color.height;
        t.mipLevels=m.color.mips.data();t.mipLevelCount=static_cast<std::uint32_t>(m.color.mips.size());
        t.normalKey=t.normalCacheKey=m.normal.key.c_str();t.normalRgba=m.normal.base->data();t.normalWidth=m.normal.width;t.normalHeight=m.normal.height;
        t.normalMipLevels=m.normal.mips.data();t.normalMipLevelCount=static_cast<std::uint32_t>(m.normal.mips.size());t.normalTextureSrgb=1;
        t.metallicRoughnessKey=t.metallicRoughnessCacheKey=m.surface.key.c_str();t.metallicRoughnessRgba=m.surface.base->data();t.metallicRoughnessWidth=m.surface.width;t.metallicRoughnessHeight=m.surface.height;
        t.metallicRoughnessMipLevels=m.surface.mips.data();t.metallicRoughnessMipLevelCount=static_cast<std::uint32_t>(m.surface.mips.size());
        t.materialFlipbook0Cols=a.at("cutoffAlphaMinMip");t.materialFlipbook0Rows=a.at("cutoffAlphaMaxMip");
        t.materialFlipbook0Frames=a.at("colorGradientWeight");t.materialFlipbook0Fps=a.at("colorGradientDarkenWeight");
        t.materialFlipbook1Cols=a.at("billboardCutoffAlpha");t.materialFlipbook1Rows=a.at("billboardRoughnessBias");
        t.materialFlipbook1Frames=a.at("billboardDepthScale");t.materialFlipbook1Fps=a.at("flip_normal").get<bool>()?1.f:0.f;
        t.materialRect1U=s.terrainHeight;t.materialAtlasWidth=300*lodScale;t.materialAtlasHeight=0;
        t.alphaMode=1;t.alphaCutoff=s.cutoff;t.materialMode=238;t.metallicFactor=0;t.roughnessFactor=1;
        t.gpuSkinning=1;t.skinMatrixCount=4;t.skinMatrices=s.palette.data();t.deformation=s.deformation;t.materialFlags=(reference?1.f:0.f)+(cpuReference?2.f:0.f);
        return t;
    }
};
DesertVegetation::DesertVegetation(const std::filesystem::path& root):data_(std::make_unique<Data>()) {
    auto& d=*data_;d.disabled=engine::env::flagEnabled("PHLOSION_DISABLE_FOLIAGE");
    d.sourcePath=(root/"manifest.json").generic_string();
    d.reference=engine::env::flagEnabled("PHLOSION_FOLIAGE_REFERENCE");d.single=engine::env::flagEnabled("PHLOSION_FOLIAGE_SINGLE");
    d.cpuReference=engine::env::flagEnabled("PHLOSION_FOLIAGE_CPU_REFERENCE");if(d.cpuReference)d.single=true;
    d.overrideSeconds=option("PHLOSION_FOLIAGE_TIME",-1,0,86400);
    require(!d.cpuReference||d.overrideSeconds>=0,"CPU image oracle requires a frozen PHLOSION_FOLIAGE_TIME");
    std::ifstream file(root/"manifest.json");require(static_cast<bool>(file),"package missing; run Prepare-Outskirt-Foliage.ps1");
    const auto j=nlohmann::json::parse(file);require(j.at("schema")=="cyberpunk-vegetation-v2","unsupported schema");
    d.strength=static_cast<float>(option("PHLOSION_FOLIAGE_STRENGTH",number(j.at("strength"),0,1),0,1));
    require(j.at("textures").size()==5&&j.at("species").size()==4,"unexpected collection size");
    d.maps.resize(5);std::vector<std::string> atlasNames;
    for(const auto& [name,v]:j.at("textures").items()) {
        require(name=="atriplex"||name=="ephedra"||name=="atlas"||name=="atriplex_a-billboard"||name=="atriplex_b-billboard","unknown atlas");
        auto& m=d.maps[atlasNames.size()];atlasNames.push_back(name);
        m.color.load(root,name+"-color",v.at("color_size")[0],v.at("color_size")[1],true);
        m.normal.load(root,name+"-normal",512,1024,true);
        m.surface.load(root,name+"-surface",v.at("surface_size")[0],v.at("surface_size")[1],true);
        for(const Image* p:{&m.color,&m.normal,&m.surface})d.textureBytes+=p->base->size()+p->lower->size();
    }
    require(d.textureBytes<=32*1024*1024,"texture budget exceeded");
    if(d.cpuReference) {
        const auto& raw=d.maps[std::find(atlasNames.begin(),atlasNames.end(),"atriplex")-atlasNames.begin()].normal.base;
        d.noise.resize(512*512);
        for(std::size_t i=0;i<d.noise.size();++i)for(int c=0;c<4;++c) {
            const float x=(*raw)[4*i+c]/255.f;d.noise[i][c]=c==3?x:x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);
        }
    }
    d.species.reserve(4);
    for(const auto& v:j.at("species")) {
        Species s;s.id=v.at("id").get<std::string>();s.cutoff=number(v.at("alpha_cutoff"),.01f,.99f);
        const auto it=std::find(atlasNames.begin(),atlasNames.end(),v.at("texture").get<std::string>());
        require(it!=atlasNames.end(),"missing atlas");s.maps=it-atlasNames.begin();
        s.appearance=v.at("appearance");const auto& appearance=s.appearance;
        s.crown=appearance.value("crown_radius",0.f);s.views=appearance.value("billboard_views",0.f);
        s.terrainHeight=appearance.at("terrain_blend").get<bool>()?
            number(appearance.at("mesh_height"),0,10)*number(appearance.at("terrainBlendScale"),0,2)+number(appearance.at("terrainBlendBias"),0,3):0;
        const float ao=std::round(number(appearance.at("aoScale"),0,1)*15)/15;
        s.palette[56]=s.crown;s.palette[57]=s.views;
        require(v.at("state").size()==13,"invalid wind state");
        for(int r=0;r<13;++r)for(int c=0;c<4;++c)s.wind.initial[r][c]=number(v.at("state")[r][c]);
        require(s.wind.initial[1].x>0,"invalid wind height");
        for(int i=0;i<3;++i) {
            const auto& p=v.at("profile").at(std::array{"shared","branch","ripple"}[i]);auto& curve=s.wind.curves[i];
            const auto load=[&](const char* key,std::array<float,20>& values){require(p.at(key).size()==20,"invalid curve");for(int k=0;k<20;++k)values[k]=number(p.at(key)[k],0,100);};
            load("speed",curve.speed);load("bend",curve.bend);load("turbulence",curve.turbulence);if(i!=2)load("flex",curve.flex);
        }
        require(v.at("lods").size()>=1&&v.at("lods").size()<=4,"invalid LOD count");
        for(const auto& l:v.at("lods")) {
            const auto prefix=l.at("prefix").get<std::string>();require(prefix==s.id+"-lod"+std::to_string(s.lods.size()),"invalid mesh filename");
            const auto n=l.at("vertices").get<std::size_t>(),count=l.at("indices").get<std::size_t>();
            require(n>0&&n<=4096&&count>0&&count<=12000&&count%3==0,"mesh budget exceeded");
            Mesh mesh;mesh.key="vegetation/v2/"+prefix;
            mesh.billboard=l.at("billboard").get<bool>();
            const auto map=std::find(atlasNames.begin(),atlasNames.end(),l.at("texture").get<std::string>());
            require(map!=atlasNames.end(),"missing LOD atlas");mesh.maps=map-atlasNames.begin();mesh.vertices.resize(n);mesh.indices.resize(count);
            auto raw=read(root/(prefix+".f32"),n*112);
            for(std::size_t i=0;i<n;++i) {
                std::array<float,28> f;std::memcpy(f.data(),raw->data()+i*112,112);
                for(float x:f)require(std::isfinite(x)&&std::abs(x)<10000,"invalid vertex");
                auto& x=mesh.vertices[i];x.x=f[0];x.y=f[1];x.z=f[2];x.nx=f[3];x.ny=f[4];x.nz=f[5];
                x.tx=f[6];x.ty=f[7];x.tz=f[8];x.tw=f[23];x.u=f[9];x.v=f[10];x.sourceUv1U=s.cutoff;x.sourceUv1V=mesh.billboard?1.f:0.f;
                x.r=mesh.billboard?1.f:1.f+ao*(f[24]-1.f);x.g=mesh.billboard?1.f:1.f+ao*(f[25]-1.f);x.b=mesh.billboard?1.f:1.f+ao*(f[26]-1.f);
                require(std::abs(x.tw)==1.f,"invalid tangent handedness");
                x.joint0=f[15];x.joint1=f[16];x.joint2=f[17];x.joint3=f[18];
                x.weight0=f[19];x.weight1=f[20];x.weight2=f[21];x.weight3=f[22];
            }
            raw=read(root/(prefix+".u32"),count*4);std::memcpy(mesh.indices.data(),raw->data(),raw->size());
            for(auto i:mesh.indices)require(i<n,"index outside mesh");
            s.lods.push_back(std::move(mesh));
        }
        d.species.push_back(std::move(s));
    }
    require(j.at("placements").size()>0&&j.at("placements").size()<=2048,"instance budget exceeded");
    for(const auto& p:j.at("placements")) {
        const auto it=std::find_if(d.species.begin(),d.species.end(),[&](const auto& s){return s.id==p.at("species").get<std::string>();});require(it!=d.species.end(),"unknown plant species");
        glm::vec3 position;
        for(int i=0;i<3;++i)position[i]=number(p.at("position")[i],-500,500);
        const float yaw=number(p.at("yaw"),-4,4),scale=number(p.at("scale"),.25f,2);
        // Twice the largest sampled source-wind radius, including strength 1.
        it->plants.push_back(makePlant(*it,position,yaw,scale,(1ull<<32)+(d.plants+1)));
        ++d.plants;if(d.single)break;
    }

}
DesertVegetation::~DesertVegetation()=default;

const char* DesertVegetation::scrubSource() const noexcept {
    return std::ranges::find(data_->species,kScrubSpecies,&Species::id)!=data_->species.end()
        ? data_->sourcePath.c_str():nullptr;
}

std::vector<ScrubPlacement> DesertVegetation::authoredShrubs() const {
    const auto& data = *data_;
    std::vector<ScrubPlacement> authored;
    if (data.disabled) return authored;
    for (const auto& species : data.species) {
        if (species.id == "grass") continue;
        const auto addedCopies = species.id == kScrubSpecies ? data.placedScrub.size() : 0;
        for (const auto& plant : std::span(species.plants).first(species.plants.size()-addedCopies)) {
            authored.push_back({plant.motionId,plant.position});
        }
    }
    return authored;
}

void DesertVegetation::setPlacedScrub(std::span<const ScrubPlacement> placed) {
    auto& d=*data_;
    if(std::ranges::equal(placed,d.placedScrub)) return;
    const auto shrub=std::ranges::find(d.species,kScrubSpecies,&Species::id);
    if(shrub==d.species.end()) return;
    const auto authoredCount=shrub->plants.size()-d.placedScrub.size();
    d.plants-=d.placedScrub.size();
    d.placedScrub.assign(placed.begin(),placed.end());
    shrub->plants.resize(authoredCount);
    for(const auto& copy:d.placedScrub) {
        shrub->plants.push_back(makePlant(*shrub,copy.position,copy.yaw,kScrubScale*copy.scale,copy.identity));
    }
    d.plants+=d.placedScrub.size();
    d.activeViews=0;
}

std::shared_ptr<const engine::render::gltf::scene::GltfSceneAsset> DesertVegetation::scrubPreview() const {
    using namespace engine::render::gltf::scene;
    const auto& d=*data_;
    const auto shrub=std::ranges::find(d.species,kScrubSpecies,&Species::id);
    if(shrub==d.species.end()) return {};
    const auto& mesh=shrub->lods.front();
    const auto& atlas=d.maps[mesh.maps].color;
    auto asset=std::make_shared<GltfSceneAsset>();
    asset->sourcePath=d.sourcePath;
    asset->sourceIdentity=d.sourcePath+"/scrub-preview";
    auto& material=asset->materials.emplace_back();
    material.name="Atriplex Leaves";
    material.bindKey=asset->sourceIdentity;
    material.alphaMode=1;
    material.alphaCutoff=shrub->cutoff;
    material.metallicFactor=0;
    material.hasBaseColorMap=true;
    material.baseColor.rgba=*atlas.base;
    material.baseColor.width=atlas.width;
    material.baseColor.height=atlas.height;
    material.baseColor.authored=true;
    material.baseColor.key=material.baseColor.cacheKey=asset->sourceIdentity+"/color";
    auto& node=asset->nodes.emplace_back();
    node.name="Desert Scrub";
    node.meshIndex=0;
    asset->sceneRoots={0};
    asset->nodesDefault={node.local};
    asset->nodeNames={node.name};
    asset->nodeChildren.resize(1);
    auto& geometry=asset->primitives.emplace_back();
    geometry.nodeIndex=geometry.meshIndex=geometry.primitiveIndex=geometry.materialIndex=0;
    geometry.geometryKey=asset->sourceIdentity;
    geometry.vertices=mesh.vertices;
    geometry.indices=mesh.indices;
    geometry.triangleCount=geometry.indices.size()/3;
    // Match the runtime plant's Z-up to Y-up transform and placement scale at yaw zero.
    for(auto& vertex:geometry.vertices) {
        vertex.x*=kScrubScale;
        const auto y=vertex.y;
        vertex.y=vertex.z*kScrubScale;
        vertex.z=-y*kScrubScale;
        const auto ny=vertex.ny;
        vertex.ny=vertex.nz;
        vertex.nz=-ny;
        const auto ty=vertex.ty;
        vertex.ty=vertex.tz;
        vertex.tz=-ty;
    }
    asset->stats={.nodeCount=1,.primitiveCount=1,.vertexCount=geometry.vertices.size(),
        .indexCount=geometry.indices.size(),.materialCount=1,.textureCount=1};
    return asset;
}
void DesertVegetation::prewarm(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope) const {
    const auto& d=*data_;if(d.disabled)return;
    auto* scopes=dynamic_cast<IWorldResourceScope*>(&renderer);require(scopes&&scopes->beginWorldResourceScope(scope),"scope admission failed");
    for(const auto& s:d.species)for(const auto& mesh:s.lods){const auto t=d.texture(s,mesh);renderer.prewarmWorldTextureData(&t);}
    renderer.prewarmWorldIndexedMeshInstances(d.plants);require(scopes->endWorldResourceScope(),"scope close failed");
}
void DesertVegetation::collect(const engine::render::WorldEnvironmentLighting& e) {
    auto& d=*data_;d.activeViews=0;d.viewBuilds=0;d.viewReuses=0;d.windEvaluations=0;
    d.collected=true;
    d.quality=settings::graphicsSettings().foliage;
    d.lodScale=std::array{.75f,1.f,1.25f,1.5f}.at(d.quality);
    const std::array<float,6> base{20,26,42,54,60,72};
    for(std::size_t i=0;i<base.size();++i)d.distances[i]=base[i]*d.lodScale;
    if(d.disabled||!e.enabled)return;
    if(d.seconds!=(d.overrideSeconds>=0?d.overrideSeconds:e.animationSeconds))d.frame=(d.frame+1)%4;
    d.seconds=d.overrideSeconds>=0?d.overrideSeconds:e.animationSeconds;
    glm::vec3 direction(e.precipitationWind[0],-e.precipitationWind[1],0);
    if(d.reference)direction={.35f,.93675f,0};
    if(glm::length(direction)<1e-6f)direction={0,1,0};
    d.direction=direction;d.checksum=14695981039346656037ull;
    for(auto& s:d.species) {
        s.state=e.sharedWind&&!d.reference&&d.overrideSeconds<0?s.wind.state(e.wind):
            s.wind.state(d.strength,d.seconds,direction);++d.windEvaluations;
        std::memcpy(s.palette.data(),s.state.data(),52*sizeof(float));
        s.palette[55]=e.sharedWind&&!d.reference&&d.overrideSeconds<0?float(e.wind.seconds):-1.f;
        s.deformation=s.deformations->publish(0,s.palette);
        for(float f:s.palette){d.checksum^=std::bit_cast<std::uint32_t>(f);d.checksum*=1099511628211ull;}
    }
}
void DesertVegetation::prepareView(const engine::render::WorldEnvironmentLighting& e,
    glm::vec3 camera,const float* vp) {
    auto& d=*data_;if(d.disabled||!e.enabled)return;
    const auto seconds=d.overrideSeconds>=0?d.overrideSeconds:e.animationSeconds;
    glm::vec3 direction(e.precipitationWind[0],-e.precipitationWind[1],0);
    if(d.reference)direction={.35f,.93675f,0};
    if(glm::length(direction)<1e-6f)direction={0,1,0};
    if(!d.collected || d.seconds!=seconds || d.direction!=direction)collect(e);
    const auto activeEnd=d.views.begin()+d.activeViews;
    auto found=std::find_if(d.views.begin(),activeEnd,[&](const auto& view) {
        return view.camera==camera && std::equal(view.matrix.begin(),view.matrix.end(),vp);
    });
    if(found==activeEnd) {
        // Reuse bounded storage, but invalidate camera/selection contents each family.
        if(d.activeViews==16)d.activeViews=0;
        if(d.activeViews==d.views.size())d.views.emplace_back();
        found=d.views.begin()+d.activeViews++;
        auto& view=*found;view.camera=camera;std::copy_n(vp,16,view.matrix.begin());
        view.species.resize(d.species.size());view.lodCounts={};
        for(auto& selection:view.species) {
            for(auto& group:selection.groups)group.clear();
            for(auto& ids:selection.motionIds)ids.clear();
        }
        const FoliageViewBounds bounds(vp);
        for(std::size_t index=0;index<d.species.size();++index) {
            const auto& s=d.species[index];auto& selection=view.species[index];
        for(const auto& p:s.plants) {
            // Cull against this pass's matrix: light view for shadows, camera
            // view for color. Off-camera shrubs may still cast visible shadows.
            if(!bounds.intersects(p.position,p.radius))continue;
            const float distance=glm::length(camera-p.position);
            int lod=0;float blend=0;
            for(std::size_t level=0;level+1<s.lods.size();++level) {
                const float begin=d.distances[level*2],end=d.distances[level*2+1];
                if(distance>=end){lod=int(level+1);blend=0;}
                else if(distance>begin){lod=int(level);blend=(distance-begin)/(end-begin);break;}
                else break;
            }
            auto instance=p.instance;instance.vertexColorMulA=1-blend;selection.groups[lod*2].push_back(instance);selection.motionIds[lod*2].push_back(p.motionId);++view.lodCounts[lod];
            if(blend>0){instance.vertexColorMulA=blend;selection.groups[(lod+1)*2+1].push_back(instance);selection.motionIds[(lod+1)*2+1].push_back(p.motionId);++view.lodCounts[lod+1];}
        }
        }
        ++d.viewBuilds;
    } else ++d.viewReuses;
}
void DesertVegetation::prepareDeformations(IRenderBackend& renderer) {
    const auto& d=*data_;if(d.disabled || !d.collected)return;
    std::vector<engine::render::WorldSkinPalette> palettes;
    for(std::size_t i=0;i<d.species.size();++i) {
        bool admitted=false;
        for(std::size_t v=0;v<d.activeViews && !admitted;++v)
            for(const auto& group:d.views[v].species[i].groups)admitted|=!group.empty();
        if(admitted)palettes.emplace_back(d.species[i].deformation);
    }
    engine::render::prepareWorldDeformations(renderer,palettes);
}
void DesertVegetation::draw(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope,
    const engine::render::WorldEnvironmentLighting& e,glm::vec3 camera,glm::vec3 cameraForward,const float* vp,int width,int height,bool shadow,engine::render::WorldMotionHistory* motion) {
    auto& d=*data_;if(d.disabled||!e.enabled)return;
    prepareView(e,camera,vp);
    const auto found=std::find_if(d.views.begin(),d.views.begin()+d.activeViews,[&](const auto& view) {
        return view.camera==camera && std::equal(view.matrix.begin(),view.matrix.end(),vp);
    });
    auto* scopes=dynamic_cast<IWorldResourceScope*>(&renderer);require(scopes&&scopes->beginWorldResourceScope(scope),"draw scope admission failed");
    d.lodCounts=found->lodCounts;d.draws=0;d.triangles=0;
    renderer.beginWorldIndexedBatchSubmission();
    for(std::size_t index=0;index<d.species.size();++index) {
        const auto& s=d.species[index];const auto& selection=found->species[index];
        for(std::size_t g=0;g<s.lods.size()*2;++g) {
            if(selection.groups[g].empty())continue;
            const auto& mesh=s.lods[g/2];auto t=d.texture(s,mesh);t.environment=e;
            t.cameraPosX=camera.x;t.cameraPosY=camera.y;t.cameraPosZ=camera.z;
            t.cameraForwardX=cameraForward.x;t.cameraForwardY=cameraForward.y;t.cameraForwardZ=cameraForward.z;
            const glm::vec3 rowW(vp[3],vp[7],vp[11]),rowZ(vp[2],vp[6],vp[10]);
            const bool perspective=glm::dot(rowW,rowW)>.1f;
            const auto forward=glm::normalize(perspective?rowW:rowZ);
            auto reference=-forward;
            if(perspective) {
                // The projective center belongs to this view, including a light
                // or probe view whose LOD-selection camera may be different.
                const auto center=glm::inverse(glm::make_mat4(vp))*glm::vec4(0,0,1,0);
                require(std::abs(center.w)>1e-8f,"invalid perspective foliage view");
                reference=glm::vec3(center)/center.w;
            }
            t.materialRect0U=forward.x;t.materialRect0V=forward.y;t.materialRect0W=forward.z;t.materialRect0H=perspective?1.f:0.f;
            t.materialRect1V=reference.x;t.materialRect1W=reference.y;t.materialRect1H=reference.z;
            const float projectionA=perspective?glm::dot(rowZ,rowW)/glm::dot(rowW,rowW):glm::length(rowZ);
            const float projectionB=perspective?vp[14]-projectionA*vp[15]:vp[14];
            t.lightProjectionUvRowU={forward.x,forward.y,forward.z,0};
            t.lightProjectionUvRowV={projectionA,projectionB,perspective?1.f:0.f,shadow?1.f:0.f};
            t.materialTimeSec=float(d.frame*2+g%2);
            const Vertex* vertices=mesh.vertices.data();auto key=mesh.key;
            if(d.cpuReference) {
                d.referenceVertices=mesh.vertices;key+="/cpu/"+std::to_string(d.seconds);
                const auto& plant=s.plants.front();const glm::vec2 seed=d.reference?glm::vec2(213.217f,-176.321f):glm::vec2(plant.position.x,-plant.position.z);
                for(auto& v:d.referenceVertices) {
                    FoliageVertex source;source.position={v.x,v.y,v.z};source.normal={v.nx,v.ny,v.nz};source.tangent={v.tx,v.ty,v.tz};
                    source.extra[1]={v.joint0,v.joint1,v.joint2,v.joint3};source.extra[2]={v.weight0,v.weight1,v.weight2,v.weight3};
                    const auto frame=deformFoliageFrame(source,s.state,seed,d.noise,512,512);
                    v.x=frame.position.x;v.y=frame.position.y;v.z=frame.position.z;
                    v.nx=frame.normal.x;v.ny=frame.normal.y;v.nz=frame.normal.z;
                    v.tx=frame.tangent.x;v.ty=frame.tangent.y;v.tz=frame.tangent.z;
                }
                vertices=d.referenceVertices.data();
            }
            std::vector<engine::render::WorldMotionSample> motionSamples;
            if(motion && !d.cpuReference)motionSamples.reserve(selection.groups[g].size());
            if(motion && !d.cpuReference) for(std::size_t i=0;i<selection.groups[g].size();++i) {
                engine::render::WorldMotionObject object;
                object.identity={selection.motionIds[g][i],g/2};
                object.revision=2;object.materialMode=238;
                object.model=t.modelMatrix;object.instance=selection.groups[g][i].modelMatrix;
                object.matrixCount=4;object.deformation=s.palette;object.deformationVersion=s.deformation;
                object.materialParameters={t.materialTimeSec,t.materialFlags,t.materialAtlasWidth,t.materialAtlasHeight,
                    t.materialRect0U,t.materialRect0V,t.materialRect0W,t.materialRect0H,
                    t.materialRect1U,t.materialRect1V,t.materialRect1W,t.materialRect1H};
                motionSamples.push_back(motion->submit(object));
            }
            engine::render::WorldSurfaceMotionDraw motionDraw(renderer,motion,motionSamples);
            renderer.drawWorldIndexedMeshTexturedCachedInstanced(key.c_str(),vertices,mesh.vertices.size(),mesh.indices.data(),mesh.indices.size(),&t,selection.groups[g].data(),selection.groups[g].size(),vp,width,height);
            ++d.draws;d.triangles+=mesh.indices.size()/3*selection.groups[g].size();
        }
    }
    renderer.endWorldIndexedBatchSubmission();
    if(shadow)d.shadowChecksum=d.checksum;else d.visibleChecksum=d.checksum;
    require(scopes->endWorldResourceScope(),"draw scope close failed");
}
nlohmann::json DesertVegetation::state() const {
    const auto& d=*data_;nlohmann::json species=nlohmann::json::object();for(const auto& s:d.species)species[s.id]=s.plants.size();
    return {{"enabled",!d.disabled},{"plants",d.plants},{"placed_scrub",d.placedScrub.size()},{"species",species},{"seconds",d.seconds},{"strength",d.strength},
        {"wind_model",d.cpuReference?"source-derived-cpu-oracle":"source-derived-gpu-instanced"},{"gust_controller","shared-integrated-weather"},{"draws",d.draws},{"triangles",d.triangles},
        {"lod_instances",d.lodCounts},{"texture_payload_bytes",d.textureBytes},{"distance_cull",false},{"quality",d.quality},{"lod_distance_scale",d.lodScale},
        {"collection",{{"wind_evaluations",d.windEvaluations},{"view_builds",d.viewBuilds},{"view_reuses",d.viewReuses}}},
        {"pose_checksum",std::to_string(d.checksum)},{"shadow_pose_checksum",std::to_string(d.shadowChecksum)},{"visible_pose_checksum",std::to_string(d.visibleChecksum)}};
}
}

namespace cyberpunk::environment {
std::uint64_t DesertVegetation::shadowRevision(const engine::render::WorldEnvironmentLighting& e,glm::vec3 camera,const float* vp) {
    auto& d=*data_;engine::render::WorldShadowContent hash;
    if(d.disabled || !e.enabled)return hash.value;
    prepareView(e,camera,vp);
    const auto found=std::find_if(d.views.begin(),d.views.begin()+d.activeViews,[&](const auto& v){
        return v.camera==camera && std::equal(v.matrix.begin(),v.matrix.end(),vp);});
    if(found==d.views.begin()+d.activeViews)throw std::logic_error("Missing foliage shadow selection");
    hash.add(d.frame);
    for(unsigned i=0;i<d.species.size();++i)for(unsigned lod=0;lod<found->species[i].groups.size();++lod) {
        const auto& group=found->species[i].groups[lod];if(group.empty())continue;
        hash.add(i);hash.add(lod);hash.add(d.species[i].palette);
        hash.bytes(group.data(),group.size()*sizeof(Instance));
    }
    return hash.value;
}
}
