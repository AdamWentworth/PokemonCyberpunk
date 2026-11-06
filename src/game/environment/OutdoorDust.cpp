#include "game/environment/OutdoorDust.h"
#include "engine/render/IWorldDepthControl.h"
#include "engine/render/RenderPhaseProfile.h"
#include <glm/gtc/type_ptr.hpp>
#include <fstream>
#include <iomanip>
#include <numeric>
#include <map>
#include "engine/render/WeatherShelter.h"
#include <sstream>
namespace cyberpunk::environment {
namespace {
glm::vec3 source(glm::vec3 p){return {p.x,-p.z,p.y};}
glm::vec3 world(glm::vec3 p){return {p.x,p.z,-p.y};}
std::string read(const std::filesystem::path& p,std::uintmax_t max){
    if(!std::filesystem::is_regular_file(p)||std::filesystem::file_size(p)>max)throw std::runtime_error("Missing/oversized storm input: "+p.string());
    std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};
}
std::string fingerprint(std::string_view data){
    std::uint64_t h=14695981039346656037ull;for(unsigned char c:data){h^=c;h*=1099511628211ull;}
    std::ostringstream s;s<<std::hex<<std::setw(16)<<std::setfill('0')<<h;return s.str();
}
float linear(float x){return x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);}
}
OutdoorDust::OutdoorDust(const std::filesystem::path& root){
    const auto j=nlohmann::json::parse(read(root/"particles.json",4000000));
    program_=engine::render::parseWeatherParticles(j);
    if(j.at("textures").size()>32)throw std::runtime_error("Storm texture count");
    for(const auto& [name,v]:j.at("textures").items()){
        const std::filesystem::path file=v.at("file").get<std::string>();
        if(file.has_parent_path()||file.extension()!=".rgba")throw std::runtime_error("Storm texture path");
        auto& image=images_[name];image.width=v.at("width");image.height=v.at("height");image.srgb=v.at("srgb");
        const unsigned levels=v.at("levels");
        if(image.width<1||image.height<1||image.width>4096||image.height>4096||levels<1||levels>13)
            throw std::runtime_error("Storm texture dimensions");
        const auto bytes=read(root/file,90000000);
        if(fingerprint(bytes)!=v.at("fnv64").get<std::string>())throw std::runtime_error("Storm texture fingerprint");
        image.key="weather-dust/"+name+"/"+v.at("sha256").get<std::string>();
        image.bytes.assign(bytes.begin(),bytes.end());std::size_t offset=0;
        for(unsigned level=0;level<levels;++level){
            const int w=std::max(1,image.width>>level),h=std::max(1,image.height>>level);
            const auto size=std::size_t(w)*std::size_t(h)*4;
            if(offset+size>image.bytes.size())throw std::runtime_error("Storm texture truncated mip");
            image.mips.push_back({image.bytes.data()+offset,w,h});offset+=size;
        }
        if(offset!=image.bytes.size())throw std::runtime_error("Storm texture trailing bytes");
    }
    for(const auto& v:j.at("emitters")){
        Batch b;b.material=v.at("material");b.texture=b.material.at("FireScatterAlpha");b.mask=b.material.at("MaskTexture");
        if(!images_.contains(b.texture)||!images_.contains(b.mask))throw std::runtime_error("Storm material texture");
        for(const auto& key:{"subUVWidth","subUVHeight","maxAlpha","AlphaExponent","SoftAlpha","EatUpOrStraightAlpha","DotWithLookAt","MaskIntensity","InvertMask","DoNotApplyLighting"})
            if(!std::isfinite(b.material.at(key).get<float>()))throw std::runtime_error("Storm material value");
        batches_.push_back(std::move(b));
    }
}
void OutdoorDust::build(const engine::render::WorldEnvironmentLighting& e,std::shared_ptr<const engine::render::WeatherParticleFrame> frame,glm::vec3 camera,const float* vp,unsigned /*quality*/,const engine::render::RainCoverQuery& query){
    seconds_=e.animationSeconds;quads_=0;light_.clear();
    frame_=std::move(frame);
    if(!frame_||frame_->count()==0){for(auto& b:batches_){b.vertices.clear();b.indices.clear();}return;}
    if(frame_->emitters.size()!=batches_.size())throw std::runtime_error("Storm frame/program mismatch");
    std::map<std::array<int,3>,float> shelter;
    const glm::vec3 wind(e.wind.velocity[0],0,e.wind.velocity[1]);
    const auto exposure=[&](glm::vec3 p){
        // Bounded 4 m cells; grain particles share scene queries.
        const std::array<int,3> key{int(std::floor(p.x/4)),int(std::floor(p.y/4)),int(std::floor(p.z/4))};
        if(auto it=shelter.find(key);it!=shelter.end())return it->second;
        const auto value=engine::render::windExposure(p,wind,query,false);
        if(shelter.size()<1024)shelter.emplace(key,value);
        return value;
    };
    const auto matrix=glm::make_mat4(vp);
    const glm::vec3 z(vp[2],vp[6],vp[10]),w(vp[3],vp[7],vp[11]);
    const bool perspective=glm::dot(w,w)>1e-10f;
    const glm::vec3 forward=glm::normalize(perspective?w:z);
    const glm::vec3 right=glm::normalize(glm::vec3(vp[0],vp[4],vp[8]));
    const glm::vec3 up=glm::normalize(glm::cross(right,forward));
    if(perspective){
        const float a=glm::dot(z,w)/glm::dot(w,w);
        projection_={(a+1)*.5f,(vp[14]-a*vp[15])*.5f,0,0};
    }else{
        // Orthographic editor views have linear depth and no perspective W row.
        projection_={0,0,1,2/glm::length(z)};
    }
    for(std::size_t k=0;k<batches_.size();++k){
        auto& b=batches_[k];b.vertices.clear();b.indices.clear();
        const auto& def=program_[k];const auto& ps=frame_->emitters[k];
        std::vector<std::size_t> order(ps.size());std::iota(order.begin(),order.end(),0);
        if(def.sort)std::stable_sort(order.begin(),order.end(),[&](auto x,auto y){return glm::dot(world(ps[x].position)-camera,forward)>glm::dot(world(ps[y].position)-camera,forward);});
        for(auto id:order){
            const auto& p=ps[id];if(p.alpha<.001f||p.size.x<=0||p.size.y<=0)continue;
            const auto center=world(p.position);
            const float cover=def.local?1.f:exposure(center);
            if(cover==0)continue;
            const auto geometry=engine::render::weatherParticleGeometry(center,camera,forward,right,up,
                p.size,p.rotation,world(p.velocity),def.stretch,0,def.spherical);
            const auto clip=matrix*glm::vec4(center,1);
            if(clip.w+2*std::max(p.size.x,p.size.y)*(1+glm::length(p.velocity)*def.stretch)<=0)continue;
            const std::uint32_t base=std::uint32_t(b.vertices.size());
            for(const glm::vec2 uv:std::array<glm::vec2,4>{{{0,0},{1,0},{1,1},{0,1}}}){
                const auto pos=geometry.corners[b.vertices.size()-base];
                Vertex v;v.x=pos.x;v.y=pos.y;v.z=pos.z;v.u=uv.x;v.v=uv.y;
                const float distance=glm::distance(center,camera);
                const float nearFade=std::clamp((distance-.75f)/1.25f,0.f,1.f);
                v.a=std::floor(std::clamp(p.alpha*cover*nearFade,0.f,1.f)*255)/255;v.sourceUv1U=p.frame;v.sourceUv1V=glm::dot(geometry.binormal,forward);
                b.vertices.push_back(v);
            }
            b.indices.insert(b.indices.end(),{base,base+1,base+2,base,base+2,base+3});++quads_;
        }
    }
}
void OutdoorDust::appendLighting(std::vector<engine::render::WorldParticleQuad>& q)const{
    for(std::size_t i=0;i<batches_.size();++i){
        const auto start=q.size();engine::render::appendParticleLightingQuads(q,batches_[i].vertices,true);
        for(std::size_t k=start;k<q.size();++k){q[k].backLighting=program_[i].backLighting;q[k].wrap=program_[i].wrap;q[k].lightingMipBias=unsigned(program_[i].lightingMipBias);}
    }
}
void OutdoorDust::useLighting(const std::string& key,std::span<const std::array<glm::vec2,4>> uv){
    if(uv.size()!=quads_)throw std::invalid_argument("Storm lighting count");light_=key;std::size_t at=0;
    for(auto& b:batches_){const auto n=b.vertices.size()/4;engine::render::applyParticleLightingCoordinates(b.vertices,uv.subspan(at,n));at+=n;}
}
IRenderBackend::WorldTextureData OutdoorDust::texture(const Batch& b)const{
    const auto& image=images_.at(b.texture);const auto& mask=images_.at(b.mask);const auto& m=b.material;
    IRenderBackend::WorldTextureData t;t.key=t.cacheKey=image.key.c_str();t.rgba=image.bytes.data();t.width=image.width;t.height=image.height;
    t.mipLevels=image.mips.data();t.mipLevelCount=std::uint32_t(image.mips.size());t.textureSrgb=image.srgb?1:0;t.linearMipSampling=2;
    t.normalKey=t.normalCacheKey=mask.key.c_str();t.normalRgba=mask.bytes.data();t.normalWidth=mask.width;t.normalHeight=mask.height;
    t.normalMipLevels=mask.mips.data();t.normalMipLevelCount=std::uint32_t(mask.mips.size());t.normalTextureSrgb=mask.srgb?1:0;
    t.emissiveKey=light_.c_str();t.emissiveTextureSrgb=0;t.lightProjectionKey=IWorldDepthControl::snapshotTextureKey;
    t.materialMode=237;t.alphaMode=2;t.blendMode=3;t.directionalShadowCaster=t.directionalShadowReceiver=0;t.materialTimeSec=float(seconds_);
    t.materialRect0U=m.at("subUVWidth");t.materialRect0V=m.at("subUVHeight");t.materialRect0W=m.at("maxAlpha");t.materialRect0H=m.at("AlphaExponent");
    t.materialRect1U=linear(m.at("DarkSmoke")[0]);t.materialRect1V=linear(m.at("DarkSmoke")[1]);t.materialRect1W=linear(m.at("DarkSmoke")[2]);t.materialRect1H=m.at("SoftAlpha");
    t.materialFlipbook0Cols=linear(m.at("LightSmoke")[0]);t.materialFlipbook0Rows=linear(m.at("LightSmoke")[1]);t.materialFlipbook0Frames=linear(m.at("LightSmoke")[2]);t.materialFlipbook0Fps=m.at("MaskIntensity");
    t.materialFlipbook1Cols=m.at("MaskTilingAndSpeed")[0];t.materialFlipbook1Rows=m.at("MaskTilingAndSpeed")[1];t.materialFlipbook1Frames=m.at("MaskTilingAndSpeed")[2];t.materialFlipbook1Fps=m.at("MaskTilingAndSpeed")[3];
    t.lightProjectionUvRowU={m.at("InvertMask"),m.at("DotWithLookAt"),m.at("DoNotApplyLighting"),m.at("EatUpOrStraightAlpha")};
    t.lightProjectionUvRowV={projection_.x,projection_.y,projection_.z,projection_.w};
    return t;
}
void OutdoorDust::prewarm(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope)const{
    auto* owner=dynamic_cast<IWorldResourceScope*>(&renderer);
    if(!owner||!owner->beginWorldResourceScope(scope))throw std::runtime_error("Storm preparation scope");
    try{
        for(const auto& b:batches_){auto t=texture(b);t.emissiveKey=nullptr;t.lightProjectionKey=nullptr;
            renderer.prewarmWorldTextureData(&t);}
    }catch(...){owner->endWorldResourceScope();throw;}
    if(!owner->endWorldResourceScope())throw std::runtime_error("Storm preparation failed");
}
void OutdoorDust::draw(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope,const float* vp,int width,int height){
    if(!quads_)return;
    if(light_.empty())throw std::runtime_error("Storm dust requires shared particle lighting");
    engine::render::RenderPhaseScope phase(renderer,"weather-dust");
    auto* depth=dynamic_cast<IWorldDepthControl*>(&renderer);
    if(!depth||!depth->captureWorldDepthSnapshot())throw std::runtime_error("Storm requires opaque depth");
    auto* owner=dynamic_cast<IWorldResourceScope*>(&renderer);
    if(!owner||!owner->beginWorldResourceScope(scope))throw std::runtime_error("Storm resource scope");
    try{
        for(const auto& b:batches_){
            if(b.indices.empty())continue;
            const auto t=texture(b);
            renderer.drawWorldIndexedMeshTextured(b.vertices.data(),b.vertices.size(),b.indices.data(),b.indices.size(),&t,vp,width,height);
        }
    }catch(...){owner->endWorldResourceScope();throw;}
    if(!owner->endWorldResourceScope())throw std::runtime_error("Storm draw admission");
}
nlohmann::json OutdoorDust::state()const{
    nlohmann::json counts=nlohmann::json::array();if(frame_)for(const auto& s:frame_->emitters)counts.push_back(s.size());
    return {{"particles",frame_?frame_->count():0},{"quads",quads_},{"emitter_counts",counts},{"lighting",!light_.empty()},
        {"clock_discontinuities",frame_?frame_->discontinuities:0},{"simulation_seconds",frame_?frame_->seconds:0},
        {"simulation_generation",frame_?frame_->generation:0}};
}
}
