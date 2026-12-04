#define SDL_MAIN_HANDLED
#include "engine/render/gltf/GltfSceneAsset.h"
#include "game/environment/OutdoorFoliage.h"
#include "game/environment/WorldEnvironment.h"
#include "game/environment/FoliageVisibility.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void check(bool v,const char* message){if(!v)throw std::runtime_error(message);}
class RecordingFoliage final : public IRenderBackend,public IWorldResourceScope {
public:
    std::size_t instances=0;std::vector<float> palette;std::vector<glm::vec3> positions;glm::vec3 camera{},forward{};
    const char* backendId() const override{return "recording";}
    void beginFrame(float,float,float,float) override{}
    void endFrame() override{}void onResize(int,int) override{}
    bool requiresOpenGLContext() const override{return false;}
    bool handlesPresentation() const override{return true;}void shutdown() override{}
    engine::render::WorldResourceScopeId createWorldResourceScope(std::uint64_t) override{return 1;}
    bool beginWorldResourceScope(engine::render::WorldResourceScopeId) override{return true;}
    bool endWorldResourceScope() override{return true;}
    bool requestWorldResourceScopeRelease(engine::render::WorldResourceScopeId) override{return true;}
    bool getWorldResourceScopeStats(engine::render::WorldResourceScopeId,engine::render::WorldResourceScopeStats&) const override{return true;}
    engine::render::WorldResourceStats getWorldResourceStats() const override{return {};}
    void drawWorldIndexedMeshTexturedCachedInstanced(const char*,const WorldMeshVertex*,std::size_t,
        const std::uint32_t*,std::size_t,const WorldTextureData* texture,
        const WorldMeshInstance* batch,std::size_t count,const float*,int,int) override {
        camera={texture->cameraPosX,texture->cameraPosY,texture->cameraPosZ};
        forward={texture->cameraForwardX,texture->cameraForwardY,texture->cameraForwardZ};
        instances+=count;palette.assign(texture->skinMatrices,texture->skinMatrices+64);
        for(std::size_t i=0;i<count;++i) {
            const auto& matrix=batch[i].modelMatrix;
            positions.emplace_back(matrix[12],matrix[13],matrix[14]);
        }
    }
};
template<class F> void rejected(F action){bool failed=false;try{action();}catch(const std::exception&){failed=true;}check(failed,"Invalid foliage input accepted");}
}
int main(int argc,char** argv) {
    try {
        using namespace cyberpunk::environment;
        const glm::mat4 identity(1);const FoliageViewBounds cube(glm::value_ptr(identity));
        check(cube.intersects({0,0,0},.1f)&&cube.intersects({1.05f,0,0},.1f),"Clipped an intersecting foliage bound");
        check(!cube.intersects({1.2f,0,0},.1f)&&!cube.intersects({0,0,-1.2f},.1f),"Foliage frustum plane sign");
        const auto projection=glm::perspective(glm::radians(60.f),16.f/9,.1f,160.f);
        const FoliageViewBounds perspective(glm::value_ptr(projection));
        check(perspective.intersects({0,0,-10},2)&&!perspective.intersects({0,0,10},2)&&!perspective.intersects({0,0,-170},2),"Perspective foliage bounds");
        std::array<float,20> c{};for(int i=0;i<20;++i)c[i]=i;
        check(foliageCurve(c,0)==0&&foliageCurve(c,1)==19&&foliageCurve(c,.5f)==9.5f,"Curve endpoints/interpolation");
        FoliageWindModel model;
        for(auto& curve:model.curves)for(unsigned i=0;i<20;++i)curve.speed[i]=float(i);
        engine::render::WorldWindController flow;flow.setVelocity({6,8});flow.advance(2);
        flow.setVelocity({-6,8});flow.advance(2);
        const auto integrated=model.state(flow.snapshot());
        check(std::abs(integrated[5].w+38)<1e-5f&&std::abs(integrated[4].x)<1e-5f&&
            std::abs(integrated[4].y-30.4f)<1e-5f,"Foliage phase did not integrate changing direction");
        const std::array<glm::vec4,4> noise{glm::vec4(0),glm::vec4(1),glm::vec4(2),glm::vec4(3)};
        check(foliageNoise(noise,2,2,{.25f,.25f}).x==0&&foliageNoise(noise,2,2,{.5f,.5f}).x==1.5f,"Noise texel centers/interpolation");
        check(foliageNoise(noise,2,2,{-.25f,1.75f})==foliageNoise(noise,2,2,{.75f,.75f}),"Wrapped negative noise coordinates");
        FoliageVertex leaf;leaf.position={0,0,.5f};leaf.normal={0,0,1};leaf.tangent={1,0,0};
        leaf.extra[2]={1,0,0,1};
        FoliageWindState wind{};wind[0]={0,1,0,0};wind[1]={1,0,1,0};wind[7].x=.2f;wind[12].w=1;
        const std::array<glm::vec4,1> uniformNoise{glm::vec4(.5f)};
        const auto grass=deformFoliageFrame(leaf,wind,{},uniformNoise,1,1);
        check(glm::length(grass.position-glm::vec3(0,.075f,.43475f))<1e-6f,"Grass bend changed");
        check(glm::length(grass.normal-glm::normalize(glm::vec3(0,-.075f,1)))<1e-6f&&grass.tangent==leaf.tangent,"Grass shading frame");
        wind[12].w=0;wind[7].x=0;wind[9].y=.2f;wind[11].w=2;
        const auto shrub=deformFoliageFrame(leaf,wind,{},uniformNoise,1,1);
        check(glm::length(shrub.position-glm::vec3(.2f,0,.5f))<1e-6f&&shrub.normal==leaf.normal,"Shrub ripple changed");
        check(glm::length(shrub.tangent-glm::normalize(glm::vec3(1,.4f,0)))<1e-6f,"Shrub tangent shimmer missing");
        wind[11].w=0;
        check(deformFoliageFrame(leaf,wind,{},uniformNoise,1,1).tangent==leaf.tangent,"Zero shimmer changed frame");
        for(int hz:{15,30,60,144}) {
            WorldEnvironment world;world.configure("noon");world.configureWeather("clear");
            for(int i=0;i<hz*10;++i)world.advance(1./hz,true);
            const auto s=world.snapshot();check(std::abs(s.animationSeconds-10)<1e-9,"Wind clock depends on frame rate");
            world.advance(3,false);check(world.snapshot().animationSeconds==s.animationSeconds,"Paused wind moved");
            check(std::abs(world.snapshot(.005,true).animationSeconds-10.005)<1e-9&&world.snapshot().animationSeconds==s.animationSeconds,"Interpolation mutated clock");
            world.advance(8200,true);check(std::abs(world.snapshot().animationSeconds-8210)<1e-8,"Wind clock wrapped with precipitation");
            world.reset();check(world.snapshot().animationSeconds==0,"Reset retained wind phase");
        }
        if(argc>1) {
            const std::filesystem::path root=argv[1];const auto asset=loadFoliageAsset(root);
            check(std::abs(asset.alphaCutoff-.3f)<1e-6f,"Source sagebrush cutoff lost");
            check(asset.color.size()+asset.colorMipData.size()<=6*1024*1024,"Foliage texture budget exceeded");
            const auto coverage=[&](const unsigned char* data,std::size_t pixels) {
                std::size_t visible=0;for(std::size_t i=0;i<pixels;++i)visible+=data[4*i+3]/255.f>=asset.alphaCutoff;
                return double(visible)/pixels;
            };
            const double nearCoverage=coverage(asset.color.data(),asset.color.size()/4);
            std::size_t offset=0;
            for(int w=asset.colorWidth/2,h=asset.colorHeight/2;w&&h;w/=2,h/=2) {
                const auto pixels=std::size_t(w)*h;
                check(offset+pixels*4<=asset.colorMipData.size(),"Incomplete foliage mip chain");
                if(w>=16&&h>=16)check(coverage(asset.colorMipData.data()+offset,pixels)>.9*nearCoverage,"Distant foliage alpha coverage collapsed");
                offset+=pixels*4;
            }
            check(offset==asset.colorMipData.size(),"Trailing foliage mip data");
            std::ifstream manifest(root/"manifest.json");const auto j=nlohmann::json::parse(manifest);
            std::ifstream reference(root/"reference.f32",std::ios::binary);check(bool(reference),"Missing independent shader reference");
            float worst=0;std::size_t comparisons=0;
            for(const auto& c:j.at("reference_cases")) {
                const auto s=asset.wind.state(c.at("strength"),c.at("seconds"),{.35f,.93675f,0});
                for(const auto& v:asset.vertices) {
                    std::array<float,3> expected{};check(bool(reference.read(reinterpret_cast<char*>(expected.data()),12)),"Short shader reference");
                    const auto p=deformFoliage(v,s,{213.217f,-176.321f},asset.noise,asset.noiseWidth,asset.noiseHeight);
                    for(int i=0;i<3;++i){check(std::isfinite(p[i]),"Nonfinite deformed vertex");worst=std::max(worst,std::abs(p[i]-expected[i]));}
                    ++comparisons;
                }
            }
            check(reference.peek()==std::char_traits<char>::eof(),"Trailing shader reference bytes");
            check(worst<3e-5f,"C++ deformation differs from retained DXIL instruction evaluator");
            rejected([&]{asset.wind.state(.5,std::numeric_limits<double>::quiet_NaN(),{0,1,0});});
            rejected([&]{asset.wind.state(2,0,{0,1,0});});rejected([&]{asset.wind.state(.5,0,{0,0,0});});
            std::cout<<"Source shader comparisons: "<<comparisons<<", max coordinate error: "<<worst<<" m\n";
        }
        if(argc>2) {
            DesertVegetation vegetation(argv[2]);const auto state=vegetation.state();
            check(state.at("plants").get<int>()>100&&state.at("plants").get<int>()<=2048,"Mixed vegetation instance budget");
            check(state.at("species").size()==4&&state.at("texture_payload_bytes").get<std::size_t>()<32*1024*1024,"Vegetation texture/species contract");
            check(!state.at("distance_cull").get<bool>(),"Unexpected short foliage cutoff");
            RecordingFoliage renderer;engine::render::WorldEnvironmentLighting env;
            env.enabled=true;env.animationSeconds=2;env.precipitationWind={1,0};
            auto broad=glm::scale(glm::mat4(1),glm::vec3(.001f));
            vegetation.collect(env);
            auto draw=[&](glm::vec3 camera,const glm::mat4& vp,bool shadow=false) {
                renderer.instances=0;renderer.positions.clear();
                vegetation.draw(renderer,1,env,camera,{0,0,-1},glm::value_ptr(vp),640,360,shadow);
                if(renderer.instances)check(renderer.camera==camera && renderer.forward==glm::vec3(0,0,-1),
                    "Foliage lost the exact primary-view camera required for shared composition");
            };
            vegetation.prepareView(env,{0,0,0},glm::value_ptr(broad));
            check(renderer.instances==0 && vegetation.state()["collection"]["view_builds"]==1,
                "CPU foliage planning submitted GPU geometry");
            draw({0,0,0},broad,true);const auto first=vegetation.state();const auto palette=renderer.palette;
            check(renderer.instances>100,"Broad view failed to collect plants");
            draw({0,0,0},broad);
            auto repeated=vegetation.state();
            check(repeated["collection"]["wind_evaluations"]==4 && repeated["collection"]["view_builds"]==1 &&
                repeated["collection"]["view_reuses"]==2 && repeated["lod_instances"]==first["lod_instances"] &&
                repeated["shadow_pose_checksum"]==repeated["visible_pose_checksum"],
                "Repeated view rebuilt selection or wind / changed shadow pose");
            draw({500,0,0},broad);
            check(vegetation.state()["collection"]["view_builds"]==2,"Camera distance reused stale LOD selection");
            const auto distant=vegetation.state();
            check(distant["lod_instances"].size()==4 && distant["lod_instances"][3].get<unsigned>()>0,
                "Distant view did not admit authored billboard LOD");
            check(distant["lod_instances"][0]==distant["species"]["grass"] && distant["lod_instances"][1]==0,
                "Distant view retained near mesh LODs");
            const glm::mat4 empty=glm::translate(glm::mat4(1),glm::vec3(10000));
            draw({500,0,0},empty);
            check(renderer.instances==0 && vegetation.state()["collection"]["view_builds"]==3,
                "Light-view matrix reused camera culling");
            env.animationSeconds=3;vegetation.collect(env);draw({0,0,0},broad);
            check(vegetation.state()["collection"]["view_builds"]==1 &&
                vegetation.state()["collection"]["view_reuses"]==0 && renderer.palette!=palette,
                "New family reused old selection or wind");
            for(int i=0;i<20;++i)draw({float(i),1,0},broad);
            draw({0,0,0},broad);
            check(renderer.instances>0,"Bounded view eviction lost foliage");
            const auto baseline=renderer.instances;
            auto preview=vegetation.scrubPreview();
            engine::render::gltf::scene::GltfScenePose pose;
            check(vegetation.scrubSource() && preview && !preview->materials.front().baseColor.empty()
                && engine::render::gltf::scene::sampleGltfScenePose(preview,0,-1,pose),
                "The prepared scrub mesh and atlas must open through the model preview");
            std::array<ScrubPlacement,2> scrub{{{1,{-3.25f,.02f,-18}},{2,{-6.25f,.02f,-18}}}};
            vegetation.setPlacedScrub(scrub);
            draw({0,0,0},broad);
            check(renderer.instances==baseline+2 && vegetation.state()["placed_scrub"]==2,
                "Two editable copies must enter the native foliage draw");
            const auto original=scrub[0].position;
            scrub[0].position.x+=1;
            vegetation.setPlacedScrub(scrub);
            draw({0,0,0},broad,true);
            const auto contains=[&](glm::vec3 point){return std::ranges::find(renderer.positions,point)!=renderer.positions.end();};
            check(!contains(original)&&contains(scrub[0].position)&&contains(scrub[1].position),
                "Moving one copy must update the cached shadow view without moving the other");
            vegetation.setPlacedScrub({});
            draw({0,0,0},broad);
            check(renderer.instances==baseline,"Removing scrub copies must preserve the baked vegetation");

        }
        if(argc>3) {
            const auto asset=loadFoliageAsset(argv[1]);
            std::ifstream file(argv[3],std::ios::binary);
            const auto read=[&](auto& value){check(bool(file.read(reinterpret_cast<char*>(&value),sizeof(value))),"Short foliage frame oracle");};
            std::array<char,8> magic{};read(magic);check(std::string(magic.data(),magic.size())=="FOLFRM01","Invalid foliage frame oracle");
            std::uint32_t cases=0;read(cases);check(cases>0&&cases<=1000,"Invalid foliage frame count");
            float worst=0;std::size_t count=0;
            for(std::uint32_t c=0;c<cases;++c) {
                FoliageWindState state{};glm::vec2 seed{};std::uint32_t vertices=0;
                read(state);read(seed);read(vertices);check(vertices>0&&vertices<=10000,"Invalid oracle vertex count");
                for(std::uint32_t i=0;i<vertices;++i) {
                    FoliageVertex vertex;read(vertex.position);read(vertex.normal);read(vertex.tangent);read(vertex.extra[1]);read(vertex.extra[2]);
                    FoliageDeformation expected;read(expected.position);read(expected.normal);read(expected.tangent);
                    const auto actual=deformFoliageFrame(vertex,state,seed,asset.noise,asset.noiseWidth,asset.noiseHeight);
                    for(auto pair:{std::pair{actual.position,expected.position},std::pair{actual.normal,expected.normal},std::pair{actual.tangent,expected.tangent}})
                        for(int k=0;k<3;++k){check(std::isfinite(pair.first[k]),"Nonfinite foliage frame");worst=std::max(worst,std::abs(pair.first[k]-pair.second[k]));}
                    ++count;
                }
            }
            check(file.peek()==std::char_traits<char>::eof(),"Trailing foliage frame oracle bytes");
            check(worst<3e-5f,"Foliage frame differs from retained DXIL instructions");
            std::cout<<"Source frame comparisons: "<<count<<", max component error: "<<worst<<'\n';
        }
        std::cout<<"Foliage CPU contracts passed\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
