#include "game/environment/Cp2077RainV2.h"
#include "game/environment/Cp2077SplashMath.h"
#include "engine/core/Environment.h"
#include "engine/render/IWorldDepthControl.h"
#include "engine/render/WorldSurfaceComposition.h"
#include "engine/render/RenderPhaseProfile.h"
#include <glm/gtc/type_ptr.hpp>
#include <stb_image.h>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <numeric>
#include <sstream>
#include <stdexcept>

namespace cyberpunk::environment {
namespace {
glm::vec3 sourceAxes(glm::vec3 p) { return {p.x,-p.z,p.y}; }
glm::vec3 worldAxes(glm::vec3 p) { return {p.x,p.z,-p.y}; }
bool finite(glm::vec3 p) { return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z); }
// Call only for bounded texture coordinates (-0.5..63.5).
int texelIndex(float p) { const int i=static_cast<int>(p);return p<i?i-1:i; }
std::string read(const std::filesystem::path& path) {
    if(!std::filesystem::is_regular_file(path)||std::filesystem::file_size(path)>16000000)
        throw std::runtime_error("Missing/oversized v2 rain input: "+path.string());
    std::ifstream file(path,std::ios::binary);return {std::istreambuf_iterator<char>(file),{}};
}
std::string fingerprint(const std::string& data) {
    std::uint64_t value=14695981039346656037ull;
    for(unsigned char c:data) { value^=c;value*=1099511628211ull; }
    std::ostringstream result;result<<std::hex<<std::setfill('0')<<std::setw(16)<<value;return result.str();
}
}
bool configuredCp2077RainV2() { const auto style=engine::env::get("PHLOSION_RAIN_STYLE").value_or("current"); return style=="cp2077-v2"||style=="cp2077-v3"||style=="cp2077-v4"; }
std::filesystem::path configuredCp2077RainV2Package() {
    const auto style=engine::env::get("PHLOSION_RAIN_STYLE").value_or("");
    return engine::env::get("PHLOSION_CP2077_RAIN_ROOT").value_or(
        (std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT))/".phlosion/cp2077-rain"/
         (style=="cp2077-v4"?"v4":style=="cp2077-v3"?"v3":"v2")).string());
}
Cp2077RainV2::Cp2077RainV2(const std::filesystem::path& package,bool gpuMotion,bool retailBindings):source_(package),gpuMotion_(gpuMotion),retailBindings_(retailBindings) {
    if(retailBindings&&!gpuMotion) throw std::runtime_error("V4 requires GPU motion");
    const auto manifest=nlohmann::json::parse(read(package/"v2.json"));
    const auto data=read(package/"wind_lod3.bin");
    if(manifest.at("schema")!="cyberpunk.cp2077-rain/v2"||manifest.at("wind_width")!=64||
        manifest.at("wind_height")!=64||manifest.at("wind_lod")!=3||data.size()!=sizeof(wind_)||
        fingerprint(data)!=manifest.at("wind_fnv64").get<std::string>()) throw std::runtime_error("Invalid v2 authored wind mip");
    std::memcpy(wind_.data(),data.data(),data.size());
    for(const auto& pixel:wind_) for(int i=0;i<4;++i)
        if(!std::isfinite(pixel[i])||pixel[i]<0||pixel[i]>1) throw std::runtime_error("Invalid v2 wind texel");
    // V1 validates the original images too; use their RGB, never its baked coverage.
    const auto image=[&](const char* name,Cp2077Rain::Image& out,int width,int height) {
        const auto bytes=read(package/name);int w=0,h=0,c=0;
        auto* pixels=stbi_load_from_memory(reinterpret_cast<const unsigned char*>(bytes.data()),static_cast<int>(bytes.size()),&w,&h,&c,4);
        if(!pixels||w!=width||h!=height) { stbi_image_free(pixels);throw std::runtime_error("Invalid v2 mask"); }
        out.width=w;out.height=h;out.pixels.assign(pixels,pixels+w*h*4);stbi_image_free(pixels);
        out.key="cp2077-rain/v2/"+std::string(name)+"/"+fingerprint(bytes);
    };
    image("rain_system_drop.png",near_.image,128,128);
    image("rain_system_cylinder.png",far_.image,1024,512);
    for(std::size_t index=0;index<2;++index) {
        const auto& entry=manifest.at("masks").at(index);
        const auto name=index==0?"rain_system_drop_mips.bin":"rain_system_cylinder_mips.bin";
        const auto bytes=read(package/name);
        const int width=index==0?128:1024,height=index==0?128:512,count=index==0?8:11;
        if(entry.at("file")!=name||entry.at("width")!=width||entry.at("height")!=height||entry.at("levels")!=count||
            entry.at("fnv64").get<std::string>()!=fingerprint(bytes)) throw std::runtime_error("Invalid v2 mask mips");
        auto& storage=maskBytes_[index];storage.assign(bytes.begin(),bytes.end());std::size_t offset=0;
        (index==0?near_:far_).image.key+="/mips/"+fingerprint(bytes);
        for(int mip=0;mip<count;++mip) {
            const int w=std::max(1,width>>mip),h=std::max(1,height>>mip);
            if(offset+static_cast<std::size_t>(w*h*4)>storage.size()) throw std::runtime_error("Truncated v2 mask mips");
            maskMips_[index].push_back({storage.data()+offset,w,h});offset+=static_cast<std::size_t>(w*h*4);
        }
        if(offset!=storage.size()) throw std::runtime_error("Oversized v2 mask mips");
    }
    // Preserve the v2/v3 centroid adapter for comparison with the retail binding.
    const auto prepare=[&](const Cp2077Rain::SourceMesh& mesh,bool nearRain) {
        std::vector<std::size_t> parent(mesh.vertices.size());std::iota(parent.begin(),parent.end(),0);
        const auto root=[&](std::size_t x) { while(parent[x]!=x) { parent[x]=parent[parent[x]];x=parent[x]; }return x; };
        for(std::size_t i=0;i<mesh.indices.size();i+=3) for(int j=1;j<3;++j) parent[root(mesh.indices[i+j])]=root(mesh.indices[i]);
        std::vector<glm::vec3> result(parent.size());std::vector<unsigned> counts(parent.size());
        for(std::size_t i=0;i<parent.size();++i) { const auto r=root(i);result[r]+=sourceAxes(mesh.vertices[i].position);++counts[r]; }
        for(std::size_t i=0;i<parent.size();++i) if(counts[i]) result[i]/=static_cast<float>(counts[i]);
        Cards cards;std::vector<std::uint32_t> ids(parent.size());
        for(std::size_t i=0;i<parent.size();++i) if(counts[i]) {
            ids[i]=static_cast<std::uint32_t>(cards.anchors.size());cards.anchors.push_back(result[i]);
        }
        cards.frames.resize(cards.anchors.size());cards.vertices.reserve(parent.size());
        for(std::size_t i=0;i<parent.size();++i) {
            const auto card=ids[root(i)];const auto& v=mesh.vertices[i];const auto a=cards.anchors[card];
            float opacity=.6f;
            if(!nearRain) {
                const auto noise=wind(glm::vec2(cp2077::fract(std::abs(a.x/32)),cp2077::fract(std::abs(a.y/32)))+v.uv);
                const float n=cp2077::saturate((noise.r-.2f)*2.49999976f);
                const float edge=cp2077::saturate(std::min(.5f-std::abs(v.uv.x-.5f),.5f-std::abs(v.uv.y-.5f))*6.6666665f);
                opacity=cp2077::saturate(n*2.4f)*edge*edge*(3-2*edge);
            }
            cards.vertices.push_back({sourceAxes(v.position),card,opacity});
        }
        return cards;
    };
    if(retailBindings_) {
        const auto retail=nlohmann::json::parse(read(package/"v4.json"));
        if(retail.at("schema")!="cyberpunk.cp2077-rain/v4"||retail.at("layers").size()!=2) throw std::runtime_error("Invalid v4 manifest");
        maskLodBias_=retail.at("mask_sampler").at("reference_lod_bias").get<float>();
        if(retail.at("mask_sampler").at("filter")!="MIN_MAG_MIP_LINEAR"||!std::isfinite(maskLodBias_)||maskLodBias_<-16||maskLodBias_>16)
            throw std::runtime_error("Invalid v4 mask sampler");
        const auto load=[&](bool nearRain,Cp2077Rain::SourceMesh& mesh,Cards& cards) {
            const auto name=nearRain?"near":"far";const auto& entry=retail.at("layers").at(nearRain?0:1);
            const auto raw=read(package/(std::string(name)+"_mesh.bin"));
            const auto anchors=read(package/(std::string(name)+"_anchors.bin"));
            const std::size_t count=nearRain?65535:9900,indices=nearRain?65535:45000,groups=nearRain?21845:150;
            const std::size_t uvOffset=nearRain?524288:79200,groupOffset=nearRain?1835008:277200,indexOffset=nearRain?2097152:317440;
            const float scale=nearRain?20.f:8192.f;
            if(entry.at("layer")!=name||entry.at("vertices")!=count||entry.at("indices")!=indices||entry.at("groups")!=groups||
                entry.at("uv_offset")!=uvOffset||entry.at("group_offset")!=groupOffset||entry.at("index_offset")!=indexOffset||
                entry.at("scale")!=nlohmann::json::array({scale,scale,scale})||
                raw.size()!=(nearRain?2228222:407440)||anchors.size()!=(nearRain?786420:128592)||
                fingerprint(raw)!=entry.at("mesh_fnv64").get<std::string>()||fingerprint(anchors)!=entry.at("anchors_fnv64").get<std::string>())
                throw std::runtime_error("Invalid v4 raw mesh/anchor contract");
            const auto u16=[&](std::size_t offset) {std::uint16_t v;std::memcpy(&v,raw.data()+offset,2);return v;};
            const auto half=[](std::uint16_t v) {
                const int exponent=(v>>10)&31,mantissa=v&1023;
                if(exponent==31) throw std::runtime_error("Nonfinite v4 UV");
                return (v&32768?-1.f:1.f)*std::ldexp(static_cast<float>(exponent?mantissa+1024:mantissa),exponent?exponent-25:-24);
            };
            // The captured byte buffer has a larger unused tail; only these
            // DESTRGROUPS entries are float3 anchors consumed by this draw.
            cards.anchors.resize(groups);
            for(std::size_t i=0;i<cards.anchors.size();++i) {
                std::memcpy(&cards.anchors[i],anchors.data()+12*i,12);
                if(!finite(cards.anchors[i])) throw std::runtime_error("Nonfinite v4 anchor");
            }
            mesh.vertices.clear();mesh.indices.clear();cards.vertices.reserve(count);
            std::vector<unsigned> groupCounts(groups);
            for(std::size_t i=0;i<count;++i) {
                const auto group=u16(groupOffset+i*4+2);
                if(u16(groupOffset+i*4)!=0||group>=groups||group>=cards.anchors.size()) throw std::runtime_error("Invalid v4 DESTRGROUPS");
                ++groupCounts[group];glm::vec3 p;
                for(int axis=0;axis<3;++axis) {std::int16_t v;std::memcpy(&v,raw.data()+i*8+axis*2,2);p[axis]=std::max(-1.f,v/32767.f)*scale;}
                const glm::vec2 uv(half(u16(uvOffset+i*4)),half(u16(uvOffset+i*4+2)));
                const auto anchor=cards.anchors[group];float opacity=.6f;
                if(!nearRain) {
                    const auto noise=wind(glm::vec2(cp2077::fract(std::abs(anchor.x/32)),cp2077::fract(std::abs(anchor.y/32)))+uv);
                    const float n=cp2077::saturate((noise.r-.2f)*2.49999976f);
                    const float edge=cp2077::saturate(std::min(.5f-std::abs(uv.x-.5f),.5f-std::abs(uv.y-.5f))*6.6666665f);
                    opacity=cp2077::saturate(n*2.4f)*edge*edge*(3-2*edge);
                }
                mesh.vertices.push_back({worldAxes(p),uv});cards.vertices.push_back({p,group,opacity});
            }
            for(auto n:groupCounts) if(n!=(nearRain?3u:66u)) throw std::runtime_error("Invalid v4 group coverage");
            for(std::size_t i=0;i<indices;++i) {const auto index=u16(indexOffset+i*2);if(index>=count) throw std::runtime_error("Invalid v4 index");mesh.indices.push_back(index);}
            for(std::size_t i=0;i<indices;i+=3) for(int j=1;j<3;++j)
                if(cards.vertices[mesh.indices[i]].card!=cards.vertices[mesh.indices[i+j]].card) throw std::runtime_error("V4 triangle crosses groups");
        };
        load(true,source_.nearSource_,nearCards_);load(false,source_.farSource_,farCards_);
    } else {nearCards_=prepare(source_.nearSource_,true);farCards_=prepare(source_.farSource_,false);}
    near_.vertices.resize(source_.nearSource_.vertices.size());far_.vertices.resize(source_.farSource_.vertices.size());
    maps_[0].step=.5f;maps_[1].step=4;
    if(gpuMotion_) {
        const auto splashManifest=nlohmann::json::parse(read(package/"v3.json"));
        const auto splashData=read(package/"splash_mips.bin");
        if(splashManifest.at("schema")!="cyberpunk.cp2077-rain/v3"||splashManifest.at("splash_width")!=256||
            splashManifest.at("splash_height")!=256||splashManifest.at("splash_levels")!=9||splashData.size()!=349524||
            fingerprint(splashData)!=splashManifest.at("splash_fnv64").get<std::string>()) throw std::runtime_error("Invalid v3 splash mip chain");
        splashBytes_.assign(splashData.begin(),splashData.end());std::size_t offset=0;
        for(int i=0;i<9;++i) {const int size=std::max(1,256>>i);splashMips_.push_back({splashBytes_.data()+offset,size,size});offset+=size*size*4;}
        splash_.image=source_.splashNormal_;splash_.image.key="cp2077-rain/v3/splash/"+fingerprint(splashData);
        splashesEnabled_=!engine::env::flagEnabled("PHLOSION_CP2077_DISABLE_SPLASHES");
        for(std::size_t i=0;i<wind_.size();++i) std::memcpy(gpuWind_.data()+i*4,&wind_[i].b,4);
        gpuWindMip_={gpuWind_.data(),64,64};
        gpuWindKey_="cp2077-rain/v3/wind-blue-float-bits/"+fingerprint(data);
        const auto prepareGpu=[&](const Cp2077Rain::SourceMesh& mesh,const Cards& cards,Batch& batch) {
            for(std::size_t i=0;i<mesh.vertices.size();++i) {
                const auto& prepared=cards.vertices[i];const auto anchor=cards.anchors[prepared.card];
                Vertex v;v.x=prepared.position.x;v.y=prepared.position.y;v.z=prepared.position.z;
                v.nx=anchor.x;v.ny=anchor.y;v.nz=anchor.z;
                v.u=mesh.vertices[i].uv.x;v.v=mesh.vertices[i].uv.y;v.sourceUv1U=prepared.opacity;
                if(retailBindings_) v.sourceUv1V=static_cast<float>(prepared.card);
                batch.vertices[i]=v;
            }
        };
        prepareGpu(source_.nearSource_,nearCards_,near_);prepareGpu(source_.farSource_,farCards_,far_);
    }
}
glm::vec4 Cp2077RainV2::wind(glm::vec2 uv) const {
    const auto p=glm::vec2(cp2077::fract(uv.x),cp2077::fract(uv.y))*64.f-.5f;
    const int x=texelIndex(p.x),y=texelIndex(p.y);
    const auto at=[&](int a,int b) { return wind_[static_cast<std::size_t>((b&63)*64+(a&63))]; };
    return glm::mix(glm::mix(at(x,y),at(x+1,y),p.x-x),glm::mix(at(x,y+1),at(x+1,y+1),p.x-x),p.y-y);
}
void Cp2077RainV2::updateMap(HeightMap& map,glm::vec3 camera,const engine::render::RainCoverQuery& query) {
    const glm::vec2 center(camera.x,camera.z);
    if(map.valid&&std::abs(camera.y-map.referenceY)<32&&
        glm::all(glm::lessThan(glm::abs(center-(map.origin+16.f*map.step)),glm::vec2(map.step*4)))) return;
    map.origin=glm::floor(center/(map.step*4))*(map.step*4)-glm::vec2(map.step*16);
    map.referenceY=camera.y;map.valid=true;
    for(int z=0;z<32;++z) for(int x=0;x<32;++x) {
        const auto hit=query({map.origin.x+(x+.5f)*map.step,camera.y+256,map.origin.y+(z+.5f)*map.step},{0,-1024,0});++queries_;
        if(hit&&(!finite(hit->point)||!std::isfinite(hit->fraction)||hit->fraction<0||hit->fraction>1))
            throw std::runtime_error("Invalid v2 shelter query");
        map.encoded[static_cast<std::size_t>(z*32+x)]=1-(std::clamp(hit?hit->point.y:-8000.f,-8000.f,8000.f)+8000)/16000;
    }
}
float Cp2077RainV2::shelter(glm::vec3 world) const {
    for(const auto& map:maps_) {
        const glm::vec2 uv=(glm::vec2(world.x,world.z)-map.origin)/(32*map.step);
        if(uv.x<=0||uv.y<=0||uv.x>=1||uv.y>=1) continue;
        const glm::vec2 pixel=uv*32.f-.5f;
        const int x=texelIndex(pixel.x),y=texelIndex(pixel.y);
        const auto at=[&](int a,int b) { return map.encoded[static_cast<std::size_t>(std::clamp(b,0,31)*32+std::clamp(a,0,31))]; };
        const float h=glm::mix(glm::mix(at(x,y),at(x+1,y),pixel.x-x),
            glm::mix(at(x,y+1),at(x+1,y+1),pixel.x-x),pixel.y-y);
        return cp2077::shelter(world.y,h);
    }
    return cp2077::shelter(world.y,1-(1.f+8000)/16000);
}
void Cp2077RainV2::build(const engine::render::WorldEnvironmentLighting& environment,glm::vec3 camera,const float* vp,const engine::render::RainCoverQuery& query,
    const engine::render::RainCoverQuery& splashQuery,std::uint64_t generation) {
    near_.indices.clear();far_.indices.clear();splash_.indices.clear();splash_.vertices.clear();particleLighting_.clear();queries_=covered_=0;
    if(!vp||!query||!finite(camera)||!std::isfinite(environment.precipitationSeconds)||environment.precipitationSeconds<0||
        environment.precipitationSeconds>1000000000||!std::isfinite(environment.rainIntensity)) throw std::runtime_error("Invalid v2 rain inputs");
    for(int i=0;i<16;++i) if(!std::isfinite(vp[i])) throw std::runtime_error("Invalid v2 camera");
    seconds_=environment.precipitationSeconds;intensity_=environment.enabled?cp2077::saturate(environment.rainIntensity):0;
    const bool older=generation&&splashGeneration_&&generation<splashGeneration_;
    if(!older&&((!generation&&seconds_<splashEmission_.seconds())||generation!=splashGeneration_||
        splashSeed_!=environment.precipitationSeed)) {
        splashEmission_={};splashEvents_={};splashSeed_=environment.precipitationSeed;splashGeneration_=generation;
    }
    if(older)seconds_=splashEmission_.seconds();
    if(gpuMotion_&&splashesEnabled_)buildSplashes(camera,vp,splashQuery?splashQuery:query);
    if(!environment.enabled){splash_.indices.clear();splash_.vertices.clear();return;}
    if(intensity_<=.001f) return; // Selected VS moves geometry out of view below this global input threshold.
    if(rainMapKey_.empty())for(auto& map:maps_) updateMap(map,camera,query);
    const glm::mat4 matrix=glm::make_mat4(vp);
    const glm::vec3 w(vp[3],vp[7],vp[11]),z(vp[2],vp[6],vp[10]);
    if(glm::dot(w,w)<.0001f) throw std::runtime_error("V2 rain requires a perspective camera");
    const float a=glm::dot(z,w)/glm::dot(w,w);
    depthCoefficients_={(a+1)*.5f,(vp[14]-a*vp[15])*.5f};
    const glm::vec2 globalWind(environment.precipitationWind[0]*.01f,-environment.precipitationWind[1]*.01f);
    if(!std::isfinite(globalWind.x)||!std::isfinite(globalWind.y)||glm::length(globalWind)>1.5f) throw std::runtime_error("Invalid v2 wind");
    const float time=static_cast<float>(seconds_);
    const glm::vec2 integratedWind=environment.precipitationWindIntegrated
        ? glm::vec2(environment.precipitationWindOffset[0]*.01,-environment.precipitationWindOffset[1]*.01)
        : globalWind*time;
    if(!std::isfinite(integratedWind.x)||!std::isfinite(integratedWind.y))
        throw std::runtime_error("Invalid accumulated rain wind");
    // Legacy comparison draws and source splashes retain this irradiance input.
    // Ordinary v4/Hybrid falling rain samples the spatial volume in its pixel shader.
    glm::vec3 light{};
    for(int i=0;i<3;++i) light[i]=std::max(.0001f,environment.ambientRadiance[i]+.12f*(environment.sunRadiance[i]+environment.moonRadiance[i]));
    for(const auto& point:environment.pointLights) {
        if(!(point.participation&engine::render::WorldLightParticles)||!(point.channels&environment.lightChannels))continue;
        const float distance=glm::length(camera-glm::vec3(point.position[0],point.position[1],point.position[2]));
        if(point.radius<=distance) continue;
        const float attenuation=std::pow(1-distance/point.radius,2.f)/(1+distance*distance);
        for(int i=0;i<3;++i) light[i]+=point.intensity[i]*attenuation;
    }
    const glm::vec3 color=glm::normalize(light);
    if(gpuMotion_) {
        for(std::size_t i=0;i<2;++i) {
            std::copy(maps_[i].encoded.begin(),maps_[i].encoded.end(),gpuData_.begin()+i*1024);
            gpuData_[2048+i*4]=maps_[i].origin.x;gpuData_[2049+i*4]=maps_[i].origin.y;
            gpuData_[2050+i*4]=maps_[i].step;
        }
        const auto c=sourceAxes(camera);
        gpuData_[2056]=c.x;gpuData_[2057]=c.y;gpuData_[2058]=c.z;gpuData_[2059]=intensity_;
        gpuData_[2060]=globalWind.x;gpuData_[2061]=globalWind.y;gpuData_[2062]=time;
        gpuData_[2063]=retailBindings_?1.f:0.f;
        gpuData_[2068]=integratedWind.x;gpuData_[2069]=integratedWind.y;
        gpuData_[2070]=environment.precipitationWindIntegrated?1.f:0.f;
        gpuData_[2071]=rainMapKey_.empty()?0.f:1.f;gpuData_[2072]=engine::render::WorldRainMap::resolution;
        gpuData_[2064]=color.r;gpuData_[2065]=color.g;gpuData_[2066]=color.b;
        near_.indices=source_.nearSource_.indices;far_.indices=source_.farSource_.indices;

        return;
    }
    const auto build=[&](const Cp2077Rain::SourceMesh& source,Cards& cards,Batch& batch,const cp2077::Parameters& p) {
        for(std::size_t i=0;i<cards.anchors.size();++i) {
            const auto anchor=cards.anchors[i];
            const float noiseBlue=wind(glm::vec2(anchor)+time*.1f*globalWind).b;
            cards.frames[i]=cp2077::cardFrame(anchor,sourceAxes(camera),globalWind,integratedWind,noiseBlue,time,p);
        }
        for(std::size_t i=0;i<source.vertices.size();++i) {
            const auto& v=source.vertices[i];const auto& prepared=cards.vertices[i];
            const auto moved=cp2077::applyCard(prepared.position,cards.frames[prepared.card],p);
            const auto position=worldAxes(moved.position);const auto clip=matrix*glm::vec4(position,1);
            const float cover=shelter(position);if(cover==0) ++covered_;
            float scalar=cp2077::saturate((clip.w-(p.near?.01f:2.5f))*(p.near?.40160644f:.03076923f))*intensity_*
                prepared.opacity;
            if(!p.near) scalar*=cp2077::saturate((moved.center.z-(camera.y-3+p.height))/(3-p.height));
            scalar=cp2077::saturate(scalar);
            const auto rgb=color;
            Vertex out;out.x=position.x;out.y=position.y;out.z=position.z;out.u=v.uv.x;out.v=v.uv.y;
            out.r=rgb.r;out.g=rgb.g;out.b=rgb.b;out.a=1;
            out.sourceUv1U=scalar;out.sourceUv1V=cover;
            out.sourceUv2U=clip.w;out.sourceUv2V=0;
            batch.vertices[i]=out;
        }
        batch.indices=source.indices;
    };
    build(source_.nearSource_,nearCards_,near_,cp2077::near);
    build(source_.farSource_,farCards_,far_,cp2077::far);
}
void Cp2077RainV2::buildSplashes(glm::vec3 camera,const float* vp,const engine::render::RainCoverQuery& query) {
    for(auto birth:splashEmission_.advance(seconds_,600.0*intensity_,splashGeneration_,120)) {
        auto& cached=splashEvents_[birth.id%splashEvents_.size()];
        cached={};cached.event=birth.id;cached.born=birth.seconds;
        cached.lifetime=.100000001f+cp2077::splashRandom(birth.id,1)*(.150000006f-.100000001f);
        const auto origin=camera+glm::vec3((cp2077::splashRandom(birth.id,3)*2-1)*6,256,(cp2077::splashRandom(birth.id,4)*2-1)*8);
        const auto hit=query(origin,{0,-1024,0});++queries_;
        if(hit) {
            if(!finite(hit->point)||!finite(hit->normal)||!std::isfinite(hit->fraction)||hit->fraction<0||hit->fraction>1||glm::dot(hit->normal,hit->normal)<1e-6f)
                throw std::runtime_error("Invalid splash surface query");
            auto normal=glm::normalize(hit->normal);if(normal.y<0)normal=-normal;
            cached.position=hit->point+normal*.002f;cached.valid=normal.y>.5f;
        }
    }
    const glm::vec3 right=glm::normalize(glm::vec3(vp[0],vp[4],vp[8]));
    const glm::vec3 up=glm::normalize(glm::vec3(vp[1],vp[5],vp[9]));
    const glm::vec3 color(233.f/255);
    for(const auto& cached:splashEvents_) {
        const auto event=cached.event;const float age=float(splashEmission_.seconds()-cached.born),lifetime=cached.lifetime;
        if(!cached.valid||age<0||age>=lifetime)continue;
        const float life=age/lifetime;
        const float randomSize=cp2077::splashRandom(event,5);
        const glm::vec2 size=glm::vec2(.06f+.06f*randomSize)*cp2077::splashSize(life);
        const float alpha=cp2077::splashAlpha(life),frame=cp2077::splashRandom(event,6)*4;
        const auto first=static_cast<std::uint32_t>(splash_.vertices.size());
        for(const auto uv:{glm::vec2(0,0),glm::vec2(1,0),glm::vec2(1,1),glm::vec2(0,1)}) {
            // Billboard basis follows the recovered VS; CPU size/pivot packing is an explicit adapter.
            const auto position=cached.position+right*((uv.x-.5f)*size.x)+up*((uv.y-.5f+.736433983f)*size.y);
            Vertex v;v.x=position.x;v.y=position.y;v.z=position.z;v.u=uv.x;v.v=uv.y;
            v.r=color.r;v.g=color.g;v.b=color.b;v.a=alpha;v.sourceUv1U=frame;
            splash_.vertices.push_back(v);
        }
        splash_.indices.insert(splash_.indices.end(),{first,first+1,first+2,first,first+2,first+3});
    }
}
IRenderBackend::WorldTextureData Cp2077RainV2::texture(const Batch& batch,bool depth) const {
    IRenderBackend::WorldTextureData t;
    t.key=t.cacheKey=batch.image.key.c_str();t.rgba=batch.image.pixels.data();t.width=batch.image.width;t.height=batch.image.height;
    // Rain RGB already contains mask/depth coverage; retain alpha separately for history.
    t.materialMode=&batch==&near_?241:242;t.alphaMode=2;t.blendMode=3;t.textureSrgb=0;
    t.wrapS=t.wrapT=&batch==&near_?33071:10497;t.directionalShadowCaster=t.directionalShadowReceiver=0;
    const auto index=&batch==&near_?0u:1u;
    t.rgba=maskBytes_[index].data();t.mipLevels=maskMips_[index].data();t.mipLevelCount=static_cast<std::uint32_t>(maskMips_[index].size());
    t.materialTimeSec=static_cast<float>(seconds_);t.lightProjectionKey=depth?IWorldDepthControl::snapshotTextureKey:nullptr;
    t.materialRect0U=depthCoefficients_.x;t.materialRect0V=depthCoefficients_.y;
    if(retailBindings_) {
        t.linearMipSampling=&batch==&near_?1u:2u;
        t.materialRect1U=maskLodBias_;
        // D3D packs rect slots as PBR factors. Depth Load does not use this UV row.
        t.lightProjectionUvRowU={maskLodBias_,depthCoefficients_.x,depthCoefficients_.y,0};
    }
    if(&batch==&splash_) {
        t.linearMipSampling=2;
        t.materialMode=245;t.blendMode=3;t.wrapS=t.wrapT=10497;
        if(!particleLighting_.empty()){t.emissiveKey=particleLighting_.c_str();t.emissiveTextureSrgb=0;t.materialRect1V=1;}
        t.rgba=splashBytes_.data();t.mipLevels=splashMips_.data();t.mipLevelCount=9;
    } else if(gpuMotion_) {
        t.materialMode=&batch==&near_?243:244;
        t.normalKey=t.normalCacheKey=gpuWindKey_.c_str();t.normalRgba=gpuWind_.data();
        t.normalWidth=t.normalHeight=64;t.normalMipLevels=&gpuWindMip_;t.normalMipLevelCount=1;
        t.normalTextureSrgb=0;t.gpuSkinning=1;t.gpuSkinningMode=1;t.skinMatrixCount=65;t.skinMatrices=gpuData_.data();
    }
    return t;
}
void Cp2077RainV2::useRainMap(std::string key,const std::array<engine::render::WorldRainMap::Published,2>& maps) {
    if(!gpuMotion_||key.empty()||!maps[0].valid||!maps[1].valid)throw std::invalid_argument("Incomplete raster rain maps");
    rainMapKey_=std::move(key);
    for(unsigned i=0;i<2;++i) {maps_[i].origin={maps[i].origin[0],maps[i].origin[1]};maps_[i].step=maps[i].step;maps_[i].valid=true;}
}
void Cp2077RainV2::prewarm(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope) const {
    auto* scopes=dynamic_cast<IWorldResourceScope*>(&renderer);
    if(!scopes||!scopes->beginWorldResourceScope(scope)) throw std::runtime_error("V2 rain resource scope unavailable");
    try { for(const auto* batch:{&near_,&far_,&splash_}) {if(batch==&splash_&&!gpuMotion_) continue;const auto t=texture(*batch,false);renderer.prewarmWorldTextureData(&t);} }
    catch(...) { scopes->endWorldResourceScope();throw; }
    if(!scopes->endWorldResourceScope()) throw std::runtime_error("V2 rain prewarm failed");
}
void Cp2077RainV2::draw(IRenderBackend& renderer,engine::render::WorldResourceScopeId scope,const float* vp,int width,int height,unsigned mask) const {
    if(!(mask&3)||(near_.indices.empty()&&splash_.indices.empty())) return;
    { engine::render::RenderPhaseScope phase(renderer,"rain-depth");
      if(!engine::render::bindWorldOpaqueDepthSnapshot(renderer,vp,width,height)) throw std::runtime_error("V2 rain requires a scene-depth snapshot"); }
    auto* scopes=dynamic_cast<IWorldResourceScope*>(&renderer);
    if(!scopes||!scopes->beginWorldResourceScope(scope)) throw std::runtime_error("V2 rain resource scope unavailable");
    try { for(const auto* batch:{&far_,&near_,&splash_}) {
        if(batch->indices.empty()||!(mask&(batch==&splash_?2:1))) continue;
        engine::render::RenderPhaseScope phase(renderer,batch==&near_?"rain-near":batch==&far_?"rain-far":"rain-source-splash");
        auto t=texture(*batch,true);
        if(batch!=&splash_&&!rainMapKey_.empty())t.environmentKey=rainMapKey_.c_str();
        if(batch!=&splash_&&!lighting_.texture.empty()){
            t.emissiveKey=lighting_.texture.c_str();t.emissiveTextureSrgb=0;
            t.lightProjectionUvRowV=lighting_.depth;
            for(unsigned i=0;i<4;++i)t.projectedShadowMatrix[i*4]=lighting_.dimensions[i];
            t.projectedShadowMatrix[1]=float(width);t.projectedShadowMatrix[5]=float(height);
        }
        if(gpuMotion_&&batch!=&splash_) renderer.drawWorldIndexedMeshTexturedCached(retailBindings_?(batch==&near_?"cp2077-v4-near":"cp2077-v4-far"):(batch==&near_?"cp2077-v3-near":"cp2077-v3-far"),
            batch->vertices.data(),batch->vertices.size(),batch->indices.data(),batch->indices.size(),&t,vp,width,height);
        else renderer.drawWorldIndexedMeshTextured(batch->vertices.data(),batch->vertices.size(),batch->indices.data(),batch->indices.size(),&t,vp,width,height);
    } } catch(...) { scopes->endWorldResourceScope();throw; }
    if(!scopes->endWorldResourceScope()) throw std::runtime_error("V2 rain draw failed");
    engine::render::WorldResourceScopeStats resources;
    if(scopes->getWorldResourceScopeStats(scope,resources)&&resources.status!=engine::render::WorldResourceScopeStatus::Ready)
        throw std::runtime_error("Rain resources: "+resources.error+" ("+std::to_string(resources.retained.payloadBytes)+
            "/"+std::to_string(resources.payloadByteLimit)+" bytes)");

}
nlohmann::json Cp2077RainV2::state() const {
    auto result=nlohmann::json{{"style",gpuMotion_?"cp2077-v3":"cp2077-v2"},{"fidelity","recovered arithmetic with explicit input adapters; visual parity unmeasured"},
        {"vertex_shader","8167ca6015874cb3"},{"pixel_shader","eb6058c3833bee1f"},{"motion",gpuMotion_?"recovered-gpu-port":"recovered-cpu-port"},
        {"anchor_adapter","connected-source-card-centroids"},{"wind_adapter","Phlosion velocity/100; simulation-owned accumulated wind/100"},
        {"lighting_adapter",lighting_.texture.empty()?"diagnostic camera irradiance":"spatial scene-lit volume, depth clamp, per-view temporal history and integrated scattering"},
        {"shelter_adapter",rainMapKey_.empty()?"diagnostic collision height maps":"persistent raster depth, two 2048 cascades, 20m/200m, staged publication"},
        {"scene_depth","opaque-scene-gpu-snapshot"},{"wind_lod",3},{"near_channel","red"},{"far_scroll_rates",{1.5,2.1,2.7}},
        {"source_near_triangles",21845},{"source_far_triangles",15000},{"drops",near_.indices.size()/3},
        {"far_triangles",far_.indices.size()/3},{"clock",seconds_},{"intensity",intensity_},{"queries",queries_},{"covered_vertices",gpuMotion_?nlohmann::json(nullptr):nlohmann::json(covered_)},
        {"impacts",splash_.indices.size()/6},{"impact_quads",splash_.indices.size()/6},{"mist_quads",0},{"spray_quads",0},{"glow_quads",0},{"total_contact_quads",splash_.indices.size()/6},
        {"splashes",gpuMotion_?"compiled splash material and particle lighting; explicit placement/RNG adapters":"excluded pending source-material port"},{"surfaces","shared-phlosion-wetness"}};
    if(gpuMotion_) {
        result["splash_pixel_candidate"]="076d412e7f77cf9b";result["splash_lifetime_seconds"]={.100000001,.150000006};
        result["splash_birth_rate"]=600;result["splash_cap"]=120;result["splash_animation_speed"]=0;
        result["splash_adapter"]="deterministic RNG; camera box -> collision surface; compiled 16-sample curves; joined particle lighting; scene-linear exposure; particle-depth volumetric fog";
        result["splash_disabled"]=!splashesEnabled_;
    }
    if(retailBindings_) {
        result["style"]="cp2077-v4";result["vertex_shader"]="24280be8fba9521e";
        result["anchor_adapter"]="authored t77 float3 indexed by captured DESTRGROUPS.y";
        result["near_channel"]="group-hash RGB";
        result["group_variation"]="binary32 live MeshDestructible q; near opacity 0.6+0.4*q; far UV variation";
        result["pixel_shader_scope"]=lighting_.texture.empty()
            ?"diagnostic rain arithmetic; no connected spatial lighting volume"
            :"recovered rain arithmetic with spatial integrated scattering; captured inactive material dither omitted";
        result["q_interpolation_adapter"]="rounded integer halves of vertex q; per-primitive binary32 value in pixel shader";
        result["mask_sampler"]={{"filter","MIN_MAG_MIP_LINEAR"},{"anisotropy",1},{"lod_bias",maskLodBias_},
            {"adapter","explicit trilinear footprint; sequence bias snapshot, dynamic bias producer unknown"}};
        result["instance_adapter"]="one submission per layer; observed retail 18/19 multiplicity not generalized";
    }
    return result;
}
}
