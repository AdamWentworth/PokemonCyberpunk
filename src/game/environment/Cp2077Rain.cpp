#include "game/environment/Cp2077Rain.h"
#include "engine/core/Environment.h"
#include <stb_image.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace cyberpunk::environment {
namespace {
using Json=nlohmann::json;
using Vertex=IRenderBackend::WorldMeshVertex;
bool finite(glm::vec3 p) { return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z); }
std::uint32_t hash(std::uint32_t n) { n^=n>>16;n*=0x7feb352du;n^=n>>15;n*=0x846ca68bu;return n^(n>>16); }
float random(std::uint32_t n) { return static_cast<float>(hash(n)>>8)/16777216.f; }
float smooth(float a,float b,float x) { const float t=std::clamp((x-a)/(b-a),0.f,1.f);return t*t*(3-2*t); }
float fract(double x) { return static_cast<float>(x-std::floor(x)); }
std::string bytes(const std::filesystem::path& p) {
    if (!std::filesystem::is_regular_file(p)||std::filesystem::file_size(p)>16000000)
        throw std::runtime_error("Missing/oversized CP2077 rain asset: "+p.string()+". Run tools/Prepare-Cp2077-Rain.ps1.");
    std::ifstream in(p,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};
}
std::string fingerprint(const std::string& data) {
    std::uint64_t value=14695981039346656037ull;
    for (unsigned char c:data) {value^=c;value*=1099511628211ull;}
    std::ostringstream out;out<<std::hex<<std::setfill('0')<<std::setw(16)<<value;return out.str();
}
Vertex vertex(glm::vec3 p,glm::vec2 uv,glm::vec3 color,float alpha,glm::vec3 normal={0,1,0},glm::vec3 tangent={1,0,0}) {
    Vertex v;v.x=p.x;v.y=p.y;v.z=p.z;v.u=uv.x;v.v=uv.y;
    v.r=color.r;v.g=color.g;v.b=color.b;v.a=alpha;
    v.nx=normal.x;v.ny=normal.y;v.nz=normal.z;v.tx=tangent.x;v.ty=tangent.y;v.tz=tangent.z;return v;
}
glm::vec3 illumination(const engine::render::WorldEnvironmentLighting& e,glm::vec3 p) {
    glm::vec3 c;
    for(int i=0;i<3;++i) c[i]=e.ambientRadiance[i]*1.4f+(e.sunRadiance[i]+e.moonRadiance[i])*.12f+.06f;
    for(const auto& light:e.pointLights) {
        if(!(light.participation&engine::render::WorldLightParticles)||!(light.channels&e.lightChannels))continue;
        if(light.radius<=0) continue;
        const float d=glm::length(p-glm::vec3(light.position[0],light.position[1],light.position[2]));
        if(d>=light.radius) continue;
        const float a=std::pow(1-d/light.radius,2.f)/(1+d*d);
        for(int i=0;i<3;++i) c[i]+=light.intensity[i]*a;
    }
    return glm::clamp(c,glm::vec3(.025f),glm::vec3(1.f));
}
}
bool configuredCp2077Rain() {
    const auto name=engine::env::get("PHLOSION_RAIN_STYLE").value_or("current");
    if(name!="current"&&name!="cp2077"&&name!="cp2077-v2"&&name!="cp2077-v3"&&name!="cp2077-v4") throw std::runtime_error("PHLOSION_RAIN_STYLE: expected current, cp2077, cp2077-v2, cp2077-v3 or cp2077-v4");
    return name=="cp2077";
}
std::filesystem::path configuredCp2077RainPackage() {
    return engine::env::get("PHLOSION_CP2077_RAIN_ROOT").value_or(
        (std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT))/".phlosion/cp2077-rain/v1").string());
}
Cp2077Rain::Cp2077Rain(const std::filesystem::path& package) {
    const auto manifest=Json::parse(bytes(package/"manifest.json"));
    if(manifest.at("schema")!="cyberpunk.cp2077-rain/v1") throw std::runtime_error("Unsupported CP2077 rain package schema");
    const auto& files=manifest.at("files");
    if(!files.is_array()||files.size()!=9) throw std::runtime_error("Incomplete CP2077 rain package");
    const auto checked=[&](const std::string& name) {
        const auto it=std::find_if(files.begin(),files.end(),[&](const auto& f){return f.at("file")==name;});
        if(it==files.end()) throw std::runtime_error("CP2077 rain manifest missing "+name);
        auto data=bytes(package/name);
        if(fingerprint(data)!=it->at("fnv64").template get<std::string>()) throw std::runtime_error("CP2077 rain integrity mismatch: "+name);
        return data;
    };
    for(const auto& f:files) {
        const auto name=f.at("file").get<std::string>();
        if(name.empty()||name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.")!=std::string::npos||name.find("..")!=std::string::npos)
            throw std::runtime_error("Invalid CP2077 package filename");
        checked(name);
    }
    const auto loadMesh=[&](const char* name,SourceMesh& mesh,std::size_t count,std::size_t indexCount) {
        const auto data=Json::parse(checked(name));
        if(data.at("vertices").size()!=count||data.at("indices").size()!=indexCount)
            throw std::runtime_error("Incompatible CP2077 rain geometry");
        mesh.vertices.reserve(count);mesh.indices.reserve(indexCount);
        for(const auto& row:data.at("vertices")) {
            if(!row.is_array()||row.size()!=5) throw std::runtime_error("Invalid CP2077 vertex");
            SourceVertex v{{row[0].get<float>(),row[1].get<float>(),row[2].get<float>()},{row[3].get<float>(),row[4].get<float>()}};
            if(!finite(v.position)||glm::length(v.position)>1000||!std::isfinite(v.uv.x)||!std::isfinite(v.uv.y)||
                v.uv.x<0||v.uv.x>1||v.uv.y<0||v.uv.y>1) throw std::runtime_error("Invalid CP2077 vertex values");
            mesh.vertices.push_back(v);
        }
        for(const auto& value:data.at("indices")) {
            if(!value.is_number_unsigned()||value.get<std::uint64_t>()>=count) throw std::runtime_error("Invalid CP2077 index");
            mesh.indices.push_back(value.get<std::uint32_t>());
        }
    };
    const auto loadImage=[&](const char* name,Image& image,int w,int h) {
        const auto data=checked(name);int channels=0;
        if(!stbi_info_from_memory(reinterpret_cast<const unsigned char*>(data.data()),static_cast<int>(data.size()),&image.width,&image.height,&channels)||image.width!=w||image.height!=h)
            throw std::runtime_error("Invalid CP2077 rain texture dimensions");
        std::unique_ptr<unsigned char,decltype(&stbi_image_free)> pixels(stbi_load_from_memory(
            reinterpret_cast<const unsigned char*>(data.data()),static_cast<int>(data.size()),&image.width,&image.height,&channels,4),stbi_image_free);
        if(!pixels) throw std::runtime_error("Invalid CP2077 rain texture");
        image.pixels.assign(pixels.get(),pixels.get()+w*h*4);image.key="cp2077-rain/v1/"+std::string(name)+"/"+fingerprint(data);
    };
    loadMesh("rain_cards_new.json",nearSource_,65535,65535);loadMesh("rain_distant_cards.json",farSource_,9900,45000);
    loadImage("rain_system_drop_coverage.png",near_.image,128,128);
    loadImage("rain_system_cylinder_coverage.png",far_.image,1024,512);
    loadImage("fx_water_splash_small_2x2_coverage.png",splash_.image,256,256);
    loadImage("fx_water_splash_small_2x2.png",splashNormal_,256,256);
    const auto& r=manifest.at("reconstruction");
    const auto setting=[&](const char* key,float lo,float hi) {
        const float v=r.at(key).get<float>();if(!std::isfinite(v)||v<lo||v>hi) throw std::runtime_error(std::string("Invalid CP2077 reconstruction setting: ")+key);return v;
    };
    density_=setting("near_density",.001f,1);width_=setting("near_width",.001f,.1f);length_=setting("near_length",.01f,1);
    speed_=setting("fall_speed",1,100);nearOpacity_=setting("near_opacity",0,1);farOpacity_=setting("far_opacity",0,1);splashOpacity_=setting("splash_opacity",0,1);
    near_.vertices.reserve(65535);near_.indices.reserve(65535);
    far_.vertices.reserve(9900);far_.indices.reserve(45000);
    splash_.vertices.reserve(480);splash_.indices.reserve(720);
}
float Cp2077Rain::roof(glm::vec3 p,float cell,const engine::render::RainCoverQuery& cover) {
    const int x=static_cast<int>(std::floor(p.x/cell)),z=static_cast<int>(std::floor(p.z/cell));
    const auto key=hash(static_cast<std::uint32_t>(x)*73856093u^static_cast<std::uint32_t>(z)*19349663u^(cell==1?1u:2u));
    // Two disjoint caches prevent coarse far columns from aliasing near columns.
    auto& col=columns_[(key&1023u)+(cell==1?0:1024)];
    if(!col.used||col.x!=x||col.z!=z) {
        const auto hit=cover({(x+.5f)*cell,p.y+48,(z+.5f)*cell},{0,-128,0});++queries_;
        col={x,z,true,hit.has_value(),hit?hit->point.y:0};
        if(hit&&(!finite(hit->point)||!finite(hit->normal)||!std::isfinite(hit->fraction)||hit->fraction<0||hit->fraction>1))
            throw std::runtime_error("Invalid CP2077 rain cover result");
    }
    return col.hit?col.height:-100000.f;
}
void Cp2077Rain::build(const engine::render::WorldEnvironmentLighting& e,glm::vec3 camera,const float* vp,const engine::render::RainCoverQuery& cover) {
    near_.vertices.clear();near_.indices.clear();far_.vertices.clear();far_.indices.clear();splash_.vertices.clear();splash_.indices.clear();
    queries_=covered_=splashes_=0;columns_.fill({});
    if(!finite(camera)||glm::length(camera)>1000000||!std::isfinite(e.precipitationSeconds)||e.precipitationSeconds<0||
        e.precipitationSeconds>1000000000||!std::isfinite(e.rainIntensity)||!vp||!cover)
        throw std::runtime_error("Invalid CP2077 rain view");
    for(int i=0;i<16;++i)if(!std::isfinite(vp[i]))throw std::runtime_error("Invalid CP2077 rain camera matrix");
    seconds_=e.precipitationSeconds;intensity_=std::clamp(e.rainIntensity,0.f,1.f);
    if(!e.enabled||intensity_<=0) return;
    // Row zero of the view-projection retains the horizontal view-right direction.
    glm::vec3 right(vp[0],0,vp[8]);if(!finite(right)||glm::length(right)<.0001f) throw std::runtime_error("Invalid CP2077 rain camera matrix");
    right=glm::normalize(right);const glm::vec3 forward(-right.z,0,right.x);
    const glm::vec3 wind(e.precipitationWind[0],0,e.precipitationWind[1]);
    if(!finite(wind)||glm::length(wind)>150) throw std::runtime_error("Invalid CP2077 rain wind");
    const auto light=illumination(e,camera);
    // Preserve each source triangle's UV topology and source-distributed X/Z seed.
    // The missing REDengine vertex material is reconstructed explicitly here.
    for(std::size_t i=0;i<nearSource_.indices.size();i+=3) {
        const auto seed=static_cast<std::uint32_t>(i/3)^e.precipitationSeed;
        if(random(seed)>density_*intensity_) continue;
        glm::vec3 center{};for(int j=0;j<3;++j) center+=nearSource_.vertices[nearSource_.indices[i+j]].position/3.f;
        auto p=camera+forward*(center.x*.21f)+right*(center.z*.21f);
        const float phase=fract(seconds_*speed_/4+random(seed+19));p.y=camera.y+2-phase*4;
        p+=wind*(phase*.035f);
        const float distance=glm::length(p-camera);
        if(distance>5||distance<.4f) continue;
        if(p.y-length_*.5f<=roof({p.x,camera.y,p.z},1,cover)+.04f) {++covered_;continue;}
        const float alpha=nearOpacity_*intensity_*smooth(.4f,1.f,distance)*(1-smooth(4,5,distance))*
            smooth(0,.07f,phase)*(1-smooth(.93f,1,phase));
        const float stretch=.65f+random(seed+3)*.7f;
        const auto dropLight=illumination(e,p);
        for(int j=0;j<3;++j) {
            const auto uv=nearSource_.vertices[nearSource_.indices[i+j]].uv;
            const auto point=p+right*((uv.x-.5f)*width_*2)+glm::vec3(0,(.5f-uv.y)*length_*stretch,0)+wind*((.5f-uv.y)*.005f);
            near_.indices.push_back(static_cast<std::uint32_t>(near_.vertices.size()));
            near_.vertices.push_back(vertex(point,uv,dropLight,alpha));
        }
    }
    std::array<bool,9900> farAboveCover{};
    for(const auto& source:farSource_.vertices) {
        auto p=camera+right*(source.position.z*.18f)+forward*(source.position.x*.35f);
        p.y+=source.position.y*.1f;
        const float distance=glm::length(glm::vec2(p.x-camera.x,p.z-camera.z));
        // Approximate the missing material's depth fade at the supporting surface.
        const float support=roof({p.x,camera.y,p.z},4,cover);
        farAboveCover[far_.vertices.size()]=p.y>support+.08f;
        const float alpha=farOpacity_*intensity_*smooth(6,12,distance)*(1-smooth(30,40,distance))*
            smooth(.08f,3.f,p.y-support);
        auto uv=source.uv;uv.y+=fract(seconds_*.1);
        far_.vertices.push_back(vertex(p,uv,light,alpha));
    }
    for(std::size_t i=0;i<farSource_.indices.size();i+=3) {
        bool visible=true;float alpha=0;
        for(int j=0;j<3;++j) {
            const auto& v=far_.vertices[farSource_.indices[i+j]];alpha+=v.a;
            if(!farAboveCover[farSource_.indices[i+j]]) visible=false;
        }
        if(visible&&alpha>.001f) far_.indices.insert(far_.indices.end(),farSource_.indices.begin()+i,farSource_.indices.begin()+i+3);
    }
    const glm::ivec2 origin(glm::floor(glm::vec2(camera.x,camera.z)/1.2f));
    for(int i=0;i<120;++i) {
        const int x=origin.x+i%11-5,z=origin.y+i/11-5;
        const auto seed=hash(static_cast<std::uint32_t>(x)*73856093u^static_cast<std::uint32_t>(z)*19349663u^e.precipitationSeed);
        const double period=.3+random(seed)*.5;
        const float age=static_cast<float>(std::fmod(seconds_+random(seed+1)*period,period));
        const float lifetime=.1f+random(seed+2)*.05f;
        if(age>lifetime||random(seed+4)>intensity_) continue;
        const auto hit=cover({(x+.2f+random(seed+5)*.6f)*1.2f,camera.y+48,(z+.2f+random(seed+6)*.6f)*1.2f},{0,-128,0});++queries_;
        if(!hit) continue;
        if(!finite(hit->point)||!finite(hit->normal)||!std::isfinite(hit->fraction)||hit->fraction<0||hit->fraction>1)
            throw std::runtime_error("Invalid CP2077 splash support");
        if(std::abs(hit->point.y-camera.y)>3||glm::length(hit->normal)<.001f) continue;
        auto up=glm::normalize(hit->normal);if(up.y<0)up=-up;if(up.y<.7f)continue;
        auto side=right-up*glm::dot(right,up);if(glm::length(side)<.001f)side={1,0,0};side=glm::normalize(side);
        const float radius=.12f*(.5f+random(seed+7)*.5f),height=.12f*(.2f+random(seed+8)*.2f);
        const auto p=hit->point+up*.008f;const int frame=static_cast<int>(seed%4);
        const float alpha=splashOpacity_*intensity_*std::sin(age/lifetime*3.14159265f);
        const std::array points{p-side*radius,p+side*radius,p+side*radius+up*height,p-side*radius+up*height};
        const auto base=static_cast<std::uint32_t>(splash_.vertices.size());
        const auto normal=glm::normalize(glm::cross(side,up));
        for(int j=0;j<4;++j) {
            const glm::vec2 uv((frame%2+((j==1||j==2)?.99f:.01f))*.5f,(frame/2+(j<2?.99f:.01f))*.5f);
            splash_.vertices.push_back(vertex(points[j],uv,{1,1,1},alpha,normal,side));
        }
        for(auto j:{0u,1u,2u,0u,2u,3u})splash_.indices.push_back(base+j);
        ++splashes_;
    }
}
IRenderBackend::WorldTextureData Cp2077Rain::texture(const Batch& batch,bool normal) const {
    IRenderBackend::WorldTextureData t;t.key=t.cacheKey=batch.image.key.c_str();t.rgba=batch.image.pixels.data();
    t.width=batch.image.width;t.height=batch.image.height;t.alphaMode=2;t.materialMode=255;t.textureSrgb=0;
    t.wrapS=t.wrapT=&batch==&far_?10497:33071;t.directionalShadowCaster=t.directionalShadowReceiver=0;
    if(normal) {
        t.materialMode=0;t.normalKey=t.normalCacheKey=splashNormal_.key.c_str();t.normalRgba=splashNormal_.pixels.data();
        t.normalWidth=splashNormal_.width;t.normalHeight=splashNormal_.height;t.normalWrapS=t.normalWrapT=33071;
        t.metallicFactor=0;t.roughnessFactor=.18f;
    }
    return t;
}
void Cp2077Rain::prewarm(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope) const {
    auto* scopes=dynamic_cast<IWorldResourceScope*>(&renderer);
    if(!scopes||!scopes->beginWorldResourceScope(scope)) throw std::runtime_error("CP2077 rain resource scope unavailable");
    try { for(const auto* batch:{&far_,&near_,&splash_}) {const auto t=texture(*batch,batch==&splash_);renderer.prewarmWorldTextureData(&t);} }
    catch(...) {scopes->endWorldResourceScope();throw;}
    if(!scopes->endWorldResourceScope()) throw std::runtime_error("CP2077 rain resource prewarm failed");
}
void Cp2077Rain::draw(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope,const float* vp,int width,int height,unsigned mask) const {
    auto* scopes=dynamic_cast<IWorldResourceScope*>(&renderer);
    if(!scopes||!scopes->beginWorldResourceScope(scope)) throw std::runtime_error("CP2077 rain resource scope unavailable");
    try { for(const auto* batch:{&far_,&near_,&splash_}) {
        if(!(mask&(batch==&splash_?2:1))||batch->indices.empty()) continue;
        const auto t=texture(*batch,batch==&splash_);
        renderer.drawWorldIndexedMeshTextured(batch->vertices.data(),batch->vertices.size(),batch->indices.data(),batch->indices.size(),&t,vp,width,height);
    } } catch(...) {scopes->endWorldResourceScope();throw;}
    if(!scopes->endWorldResourceScope()) throw std::runtime_error("CP2077 rain resource draw failed");
}
nlohmann::json Cp2077Rain::state() const {
    return {{"style","cp2077"},{"fidelity","source-derived reconstruction; REDengine parity unmeasured"},
        {"source_near_triangles",21845},{"source_far_triangles",15000},{"drops",near_.indices.size()/3},
        {"far_triangles",far_.indices.size()/3},{"impacts",splashes_},{"queries",queries_},{"covered",covered_},
        {"clock",seconds_},{"intensity",intensity_},{"mist_quads",0},{"spray_quads",0},{"glow_quads",0},
        {"impact_quads",splashes_},{"total_contact_quads",splashes_},{"max_drops",21845},{"max_impacts",120},
        {"streak_atlas","cp2077-source-drop-and-cylinder"},{"impact_atlas","cp2077-source-splash-2x2"},
        {"motion","reconstructed-material"},{"surfaces","shared-phlosion-wetness"},{"audio","shared-or-muted; not source-audio"}};
}
}
