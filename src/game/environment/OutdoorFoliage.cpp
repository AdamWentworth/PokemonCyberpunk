#include "game/environment/OutdoorFoliage.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace cyberpunk::environment {
namespace {
void check(bool value,const char* what) {if (!value) throw std::runtime_error(std::string("Foliage: ")+what);}
std::vector<unsigned char> bytes(const std::filesystem::path& path,std::size_t size) {
    check(std::filesystem::is_regular_file(path)&&std::filesystem::file_size(path)==size,"missing/incorrect package payload; run Prepare-Outskirt-Foliage.ps1");
    std::vector<unsigned char> data(size);std::ifstream in(path,std::ios::binary);
    check(static_cast<bool>(in.read(reinterpret_cast<char*>(data.data()),size)),"payload read failed");return data;
}
float finite(const nlohmann::json& v,float low=-10000,float high=10000) {
    const float x=v.get<float>();check(std::isfinite(x)&&x>=low&&x<=high,"invalid finite parameter");return x;
}
double option(const char* name,double fallback,double low,double high) {
    const auto text=engine::env::get(name);if (!text) return fallback;
    std::size_t used=0;const double value=std::stod(*text,&used);
    check(used==text->size()&&std::isfinite(value)&&value>=low&&value<=high,"invalid wind review option");return value;
}
glm::vec3 engineVector(glm::vec3 p) {return {p.x,p.z,-p.y};}
}
FoliageAsset loadFoliageAsset(const std::filesystem::path& root) {
    static_assert(std::endian::native==std::endian::little);
    std::ifstream in(root/"manifest.json");check(static_cast<bool>(in),"package manifest missing; run Prepare-Outskirt-Foliage.ps1");
    const auto j=nlohmann::json::parse(in);check(j.at("schema")=="cyberpunk-foliage-v1","unsupported package schema");
    FoliageAsset a;a.identity=j.at("id").get<std::string>();check(!a.identity.empty()&&a.identity.size()<100,"invalid identity");
    const auto n=j.at("vertices").get<std::size_t>(),count=j.at("indices").get<std::size_t>();
    check(n>0&&n<=32768&&count>0&&count<=196608&&count%3==0,"mesh outside one-shrub budget");
    const auto raw=bytes(root/"vertices.f32",n*23*sizeof(float));a.vertices.resize(n);
    for (std::size_t i=0;i<n;++i) {
        std::array<float,23> f;std::memcpy(f.data(),raw.data()+i*92,92);
        for (float x:f) check(std::isfinite(x)&&std::abs(x)<10000,"invalid vertex");
        auto& v=a.vertices[i];v.position={f[0],f[1],f[2]};v.normal={f[3],f[4],f[5]};v.tangent={f[6],f[7],f[8]};v.uv={f[9],f[10]};
        for (int k=0;k<3;++k) v.extra[k]={f[11+k*4],f[12+k*4],f[13+k*4],f[14+k*4]};
        check(glm::length(v.normal)>.5f&&glm::length(v.tangent)>.5f&&glm::length(glm::vec3(v.extra[2]))>1e-6f,"degenerate wind basis");
    }
    const auto ib=bytes(root/"indices.u32",count*4);a.indices.resize(count);std::memcpy(a.indices.data(),ib.data(),ib.size());
    for (auto i:a.indices) check(i<n,"index outside mesh");
    a.colorWidth=j.at("color_size").at(0);a.colorHeight=j.at("color_size").at(1);
    a.noiseWidth=j.at("noise_size").at(0);a.noiseHeight=j.at("noise_size").at(1);
    check(a.colorWidth>0&&a.colorWidth<=1024&&a.colorHeight>0&&a.colorHeight<=1024,"color exceeds 6 MiB texture budget");
    check(a.noiseWidth==512&&a.noiseHeight==512,"unqualified noise dimensions");
    a.color=bytes(root/"color.rgba",std::size_t(a.colorWidth)*a.colorHeight*4);
    a.alphaCutoff=finite(j.at("alpha_cutoff"),.01f,.99f);
    std::size_t mipBytes=0,mipCount=1;
    for(int w=a.colorWidth,h=a.colorHeight;w>1||h>1;++mipCount) {
        w=std::max(1,w/2);h=std::max(1,h/2);mipBytes+=std::size_t(w)*h*4;
    }
    check(j.at("color_mips").size()==mipCount&&a.color.size()+mipBytes<=6*1024*1024,"invalid mip chain/budget");
    a.colorMipData=bytes(root/"color-mips.rgba",mipBytes);
    const auto noise=bytes(root/"noise.rgba",std::size_t(a.noiseWidth)*a.noiseHeight*4);a.noise.resize(noise.size()/4);
    for (std::size_t i=0;i<a.noise.size();++i) for (int c=0;c<4;++c) {
        const float x=noise[i*4+c]/255.f;a.noise[i][c]=c==3?x:x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);
    }
    check(j.at("state").size()==13,"invalid state size");
    for (int r=0;r<13;++r) {check(j.at("state")[r].size()==4,"invalid state row");for(int c=0;c<4;++c) a.wind.initial[r][c]=finite(j.at("state")[r][c]);}
    check(a.wind.initial[1].x>0&&a.wind.initial[12].w==0,"unqualified shrub wind state");
    const std::array<const char*,3> names{"shared","branch","ripple"};
    for (int i=0;i<3;++i) {
        const auto& p=j.at("profile").at(names[i]);auto& curve=a.wind.curves[i];
        const auto read=[&](const char* key,std::array<float,20>& output) {
            check(p.at(key).size()==20,"invalid wind curve length");for(int k=0;k<20;++k) output[k]=finite(p.at(key)[k],0,100);
        };
        read("speed",curve.speed);read("bend",curve.bend);read("turbulence",curve.turbulence);if (i!=2) read("flex",curve.flex);
    }
    check(j.at("placement").size()==3,"invalid placement");for(int i=0;i<3;++i) a.placement[i]=finite(j.at("placement")[i],-1000,1000);
    a.strength=finite(j.at("strength"),0,1);return a;
}
OutdoorFoliage::OutdoorFoliage(const std::string& scene,const std::string& profile) {
    disabled_=engine::env::flagEnabled("PHLOSION_DISABLE_FOLIAGE");
    if (profile!="outskirt-station-v01") return;
    if(!engine::env::flagEnabled("PHLOSION_FOLIAGE_PILOT")) {
        vegetation_=std::make_unique<DesertVegetation>(std::filesystem::path(scene).parent_path()/"vegetation");return;
    }
    asset_=loadFoliageAsset(std::filesystem::path(scene).parent_path()/"foliage");
    strength_=static_cast<float>(option("PHLOSION_FOLIAGE_STRENGTH",asset_.strength,0,1));
    overrideSeconds_=option("PHLOSION_FOLIAGE_TIME",-1,0,86400);
    reference_=engine::env::flagEnabled("PHLOSION_FOLIAGE_REFERENCE");
    vertices_.resize(asset_.vertices.size());positions_.resize(vertices_.size());normals_.resize(vertices_.size());
    colorMips_.push_back({asset_.color.data(),asset_.colorWidth,asset_.colorHeight});
    std::size_t offset=0;
    for(int w=asset_.colorWidth,h=asset_.colorHeight;w>1||h>1;) {
        w=std::max(1,w/2);h=std::max(1,h/2);
        colorMips_.push_back({asset_.colorMipData.data()+offset,w,h});offset+=std::size_t(w)*h*4;
    }
    textureKey_="foliage/"+asset_.identity+"/color";
}
IRenderBackend::WorldTextureData OutdoorFoliage::texture() const {
    IRenderBackend::WorldTextureData t;t.key=t.cacheKey=textureKey_.c_str();t.rgba=asset_.color.data();
    t.width=asset_.colorWidth;t.height=asset_.colorHeight;t.alphaMode=1;t.alphaCutoff=asset_.alphaCutoff;
    t.mipLevels=colorMips_.data();t.mipLevelCount=static_cast<std::uint32_t>(colorMips_.size());
    t.materialMode=2;t.metallicFactor=0;t.roughnessFactor=.86f;return t;
}
void OutdoorFoliage::prewarm(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope) const {
    if(vegetation_){vegetation_->prewarm(renderer,scope);return;}
    if (vertices_.empty()||disabled_) return;
    auto* scopes=dynamic_cast<IWorldResourceScope*>(&renderer);check(scopes&&scopes->beginWorldResourceScope(scope),"scope admission failed");
    const auto t=texture();renderer.prewarmWorldTextureData(&t);check(scopes->endWorldResourceScope(),"scope close failed");
}
void OutdoorFoliage::update(const engine::render::WorldEnvironmentLighting& e) {
    const double seconds=overrideSeconds_>=0?overrideSeconds_:e.animationSeconds;
    glm::vec3 direction(e.precipitationWind[0],-e.precipitationWind[1],0);
    if (reference_) direction={.35f,.93675f,0};
    if (glm::length(direction)<1e-6f) direction={0,1,0};
    if (seconds==lastSeconds_&&direction==lastDirection_) return;
    const auto wind=e.sharedWind&&!reference_&&overrideSeconds_<0?asset_.wind.state(e.wind):asset_.wind.state(strength_,seconds,direction);
    const glm::vec2 world=reference_?glm::vec2(213.217f,-176.321f):glm::vec2(asset_.placement.x,-asset_.placement.z);
    maxTravel_=0;std::fill(normals_.begin(),normals_.end(),glm::vec3(0));
    for (std::size_t i=0;i<vertices_.size();++i) {
        positions_[i]=deformFoliage(asset_.vertices[i],wind,world,asset_.noise,asset_.noiseWidth,asset_.noiseHeight);
        maxTravel_=std::max(maxTravel_,glm::length(positions_[i]-asset_.vertices[i].position));
    }
    // Rotate authored smooth normals with each deformed triangle, preserving
    // the source normal field rather than replacing it with flat card normals.
    for (std::size_t i=0;i<asset_.indices.size();i+=3) {
        const auto a=asset_.indices[i],b=asset_.indices[i+1],c=asset_.indices[i+2];
        auto n0=glm::cross(asset_.vertices[b].position-asset_.vertices[a].position,asset_.vertices[c].position-asset_.vertices[a].position);
        auto n1=glm::cross(positions_[b]-positions_[a],positions_[c]-positions_[a]);
        const float area=glm::length(n0);if(area<1e-8f||glm::length(n1)<1e-8f) continue;
        n0/=area;n1=glm::normalize(n1);const auto k=glm::cross(n0,n1);const float d=1+glm::dot(n0,n1);
        for (auto index:{a,b,c}) {auto n=asset_.vertices[index].normal;if(d>1e-5f)n+=glm::cross(k,n)+glm::cross(k,glm::cross(k,n))/d;normals_[index]+=n*area;}
    }
    checksum_=14695981039346656037ull;
    for (std::size_t i=0;i<vertices_.size();++i) {
        auto& v=vertices_[i];const auto& input=asset_.vertices[i];const auto p=engineVector(positions_[i])+asset_.placement;
        const auto n=engineVector(glm::length(normals_[i])>1e-6f?glm::normalize(normals_[i]):input.normal);
        const auto tangent=engineVector(input.tangent);v.x=p.x;v.y=p.y;v.z=p.z;v.u=input.uv.x;v.v=input.uv.y;
        v.nx=n.x;v.ny=n.y;v.nz=n.z;v.tx=tangent.x;v.ty=tangent.y;v.tz=tangent.z;
        for(int c=0;c<3;++c){checksum_^=std::bit_cast<std::uint32_t>(p[c]);checksum_*=1099511628211ull;}
    }
    lastSeconds_=seconds;lastDirection_=direction;
}
void OutdoorFoliage::collect(const engine::render::WorldEnvironmentLighting& e) {
    if(vegetation_){vegetation_->collect(e);return;}
    if(!vertices_.empty() && !disabled_ && e.enabled)update(e);
}
void OutdoorFoliage::prepareView(const engine::render::WorldEnvironmentLighting& e,glm::vec3 camera,const float* vp) {
    if(vegetation_)vegetation_->prepareView(e,camera,vp);
}
void OutdoorFoliage::prepareDeformations(IRenderBackend& renderer) {
    if(vegetation_)vegetation_->prepareDeformations(renderer);
}
void OutdoorFoliage::draw(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope,
    const engine::render::WorldEnvironmentLighting& e,glm::vec3 camera,glm::vec3 cameraForward,const float* vp,int width,int height,bool shadow,engine::render::WorldMotionHistory* motion) {
    if(vegetation_){vegetation_->draw(renderer,scope,e,camera,cameraForward,vp,width,height,shadow,motion);return;}
    if (vertices_.empty()||disabled_||!e.enabled) return;
    update(e);
    if(shadow) shadowChecksum_=checksum_;else visibleChecksum_=checksum_;
    auto* scopes=dynamic_cast<IWorldResourceScope*>(&renderer);check(scopes&&scopes->beginWorldResourceScope(scope),"draw scope admission failed");
    auto t=texture();t.environment=e;t.cameraPosX=camera.x;t.cameraPosY=camera.y;t.cameraPosZ=camera.z;t.cameraForwardX=cameraForward.x;t.cameraForwardY=cameraForward.y;t.cameraForwardZ=cameraForward.z;
    renderer.drawWorldIndexedMeshTextured(vertices_.data(),vertices_.size(),asset_.indices.data(),asset_.indices.size(),&t,vp,width,height);
    check(scopes->endWorldResourceScope(),"draw scope close failed");
}
nlohmann::json OutdoorFoliage::state() const {
    if(vegetation_)return vegetation_->state();
    return {{"enabled",!vertices_.empty()&&!disabled_},{"plants",vertices_.empty()?0:1},{"vertices",vertices_.size()},
        {"triangles",asset_.indices.size()/3},{"seconds",lastSeconds_},{"strength",strength_},{"pose_checksum",std::to_string(checksum_)},
        {"shadow_pose_checksum",std::to_string(shadowChecksum_)},{"visible_pose_checksum",std::to_string(visibleChecksum_)},
        {"max_displacement",maxTravel_},{"placement",{asset_.placement.x,asset_.placement.y,asset_.placement.z}},
        {"texture_bytes",asset_.color.size()},{"texture_mip_bytes",asset_.color.size()+asset_.colorMipData.size()},
        {"texture_mip_levels",colorMips_.size()},{"alpha_cutoff",asset_.alphaCutoff},
        {"wind_model","source-derived-cpu"},{"gust_controller","shared-integrated-weather"}};
}
}

namespace cyberpunk::environment {
std::uint64_t OutdoorFoliage::shadowRevision(const engine::render::WorldEnvironmentLighting& e,glm::vec3 camera,const float* vp) {
    if(vegetation_)return vegetation_->shadowRevision(e,camera,vp);
    if(vertices_.empty()||disabled_||!e.enabled)return 1;
    update(e);return checksum_;
}
}
