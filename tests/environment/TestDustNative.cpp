#define SDL_MAIN_HANDLED
#include "engine/platform/Window.h"
#include "engine/render/D3D12RenderBackend.h"
#include "engine/render/VulkanRenderBackend.h"
#include "engine/render/IWorldDepthControl.h"
#include "engine/render/IWorldSurfaceBuffer.h"
#include "engine/render/IWorldSceneRadiance.h"
#include <SDL.h>
#include <glm/gtc/type_ptr.hpp>
#include <iostream>
#include <memory>
using namespace engine::render;
void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main(int argc,char** argv)try{
    std::cout<<std::unitbuf;check(argc==3,"API and game root required");const std::string api=argv[1];
    check(api=="d3d12"||api=="vulkan","API");SDL_SetMainReady();struct Quit{~Quit(){SDL_Quit();}}quit;
    constexpr int width=128,height=128;
    Window window("Dust material qualification",width,height,api=="vulkan"?Window::GraphicsApi::Vulkan:Window::GraphicsApi::Native,false,false);
    std::unique_ptr<IRenderBackend> r;
    if(api=="vulkan")r=std::make_unique<VulkanRenderBackend>(window.getSDLWindow(),width,height,false);
    else r=std::make_unique<D3D12RenderBackend>(window.getSDLWindow(),width,height,false);
    auto profile=loadWorldMaterialProfile(argv[2],"config/render/world_materials.json");
    profile.d3d12PipelineWarmup.clear();profile.vulkanPipelineWarmup.clear();r->setWorldMaterialProfile(profile);
    auto& radiance=dynamic_cast<IWorldSceneRadiance&>(*r);
    auto& surface=dynamic_cast<IWorldSurfaceBuffer&>(*r);auto& depth=dynamic_cast<IWorldDepthControl&>(*r);
    auto& scopes=dynamic_cast<IWorldResourceScope&>(*r);const auto scope=scopes.createWorldResourceScope(64ull*1024*1024);
    auto projection=glm::perspective(glm::radians(60.f),1.f,.1f,100.f);
    const float depthA=(1-projection[2][2])*.5f,depthB=projection[3][2]*.5f;
    const std::uint32_t indices[]={0,1,2,0,2,3};
    std::array<IRenderBackend::WorldMeshVertex,4> quad{};
    for(unsigned i=0;i<4;++i){
        auto& v=quad[i];v.x=i==0||i==3?-4.f:4.f;v.y=i<2?-4.f:4.f;v.z=-4;v.u=v.v=.25f;
        v.r=v.g=v.b=v.a=v.nz=v.tx=v.tw=1;v.sourceUv1U=.375f;v.sourceUv2U=v.sourceUv2V=.5f;
    }
    const unsigned char technical[]{128,64,128,192},grain[]{128,128,128,255},lighting[]{4,8,12,255},white[]{255,255,255,255};
    IRenderBackend::WorldTextureData mat;
    mat.key=mat.cacheKey="dust-test-technical";mat.rgba=technical;mat.width=mat.height=1;mat.textureSrgb=0;
    mat.normalKey=mat.normalCacheKey="dust-test-mask";mat.normalRgba=grain;mat.normalWidth=mat.normalHeight=1;mat.normalTextureSrgb=0;
    mat.emissiveKey=mat.emissiveCacheKey="dust-test-light";mat.emissiveRgba=lighting;mat.emissiveWidth=mat.emissiveHeight=1;mat.emissiveTextureSrgb=0;
    mat.lightProjectionKey=IWorldDepthControl::snapshotTextureKey;mat.materialMode=237;mat.alphaMode=2;mat.blendMode=3;
    mat.materialRect0U=5;mat.materialRect0V=5;mat.materialRect0W=2;mat.materialRect0H=1;
    mat.materialRect1U=.1f;mat.materialRect1V=.2f;mat.materialRect1W=.3f;mat.materialRect1H=.5f;
    mat.materialFlipbook0Cols=.4f;mat.materialFlipbook0Rows=.5f;mat.materialFlipbook0Frames=.6f;mat.materialFlipbook0Fps=.56f;
    mat.materialFlipbook1Cols=mat.materialFlipbook1Rows=2;
    mat.materialFlipbook1Frames=mat.materialFlipbook1Fps=0;
    mat.lightProjectionUvRowU={0,0,0,1};mat.lightProjectionUvRowV={depthA,depthB,0,0};
    mat.directionalShadowCaster=mat.directionalShadowReceiver=0;
    double maximum=0;
    for(unsigned scenario=0;scenario<6;++scenario){
        if(scenario==5){
            projection=glm::ortho(-4.f,4.f,-4.f,4.f,.1f,100.f);
            mat.lightProjectionUvRowV={0,0,1,99.9f};
        }
        const float alpha=scenario==4?0.f:.7f,soft=scenario==1?.1f:.5f,unlit=scenario==2?.25f:0.f;
        mat.materialRect1H=soft;mat.lightProjectionUvRowU[2]=unlit;mat.lightProjectionUvRowU[0]=scenario==3?1.f:0.f;
        for(auto& v:quad)v.a=alpha;
        WorldTemporalView view;view.identity=1;view.generation=scenario+1;view.frame=scenario+1;view.width=width;view.height=height;
        view.cameraValid=true;view.reset=true;view.deltaSeconds=1.f/60;std::copy_n(glm::value_ptr(projection),16,view.viewProjection.begin());
        r->beginFrame(0,0,0,0);r->beginWorldSceneColorPass(width,height);radiance.setWorldSceneRadianceExposure(.6f);
        check(surface.beginWorldSurfaceBuffer(glm::value_ptr(projection),width,height),"surface begin");
        check(surface.endWorldSurfaceBuffer(),"surface end");check(surface.beginWorldTemporalScene(view),"temporal begin");
        check(scopes.beginWorldResourceScope(scope),"scope");
        // Opaque depth at six metres, black colour, then dust at four metres.
        auto back=quad;for(auto& v:back){v.z=-6;v.r=v.g=v.b=0;v.a=1;}
        IRenderBackend::WorldTextureData opaque;opaque.key=opaque.cacheKey="dust-test-black";opaque.rgba=white;opaque.width=opaque.height=1;opaque.materialMode=255;
        r->drawWorldIndexedMeshTextured(back.data(),4,indices,6,&opaque,glm::value_ptr(projection),width,height);
        check(depth.captureWorldDepthSnapshot(),"depth snapshot");
        r->drawWorldIndexedMeshTextured(quad.data(),4,indices,6,&mat,glm::value_ptr(projection),width,height);
        check(scopes.endWorldResourceScope(),"scope end");
        check(surface.resolveWorldTemporalScene(),"resolve");check(surface.captureWorldTemporalScene(),"capture");
        r->endWorldSceneColorPass();r->endFrame();if(!r->handlesPresentation())window.swapBuffers();
        const auto result=surface.readWorldTemporalScene();check(result.color.size()==width*height,"colour capture");
        const auto actual=result.color[(height/2)*width+width/2];
        const double mask=(scenario==3?127.:128.)/255*.56;
        const double coverage=alpha==0?0:std::clamp(192./255*alpha*2,0.,1.)*mask*std::clamp(2.*soft,0.,1.)-.001;
        for(unsigned c=0;c<3;++c){
            const double smoke=.1+.1*c+.3*128./255;
            const double light=(4.+4*c)/255*64*(1-unlit)+unlit;
            const double expected=smoke*light*coverage,error=std::abs(actual[c]-expected);
            maximum=std::max(maximum,error);
            if(error>.008){std::cerr<<scenario<<" channel "<<c<<" actual "<<actual[c]<<" expected "<<expected<<"\n";throw std::runtime_error("Dust independent material oracle");}
        }
    }
    check(scopes.requestWorldResourceScopeRelease(scope),"release");r->shutdown();
    std::cout<<"PASS "<<api<<" dust: colour, atlas HDR, alpha/grain, perspective/orthographic soft depth, unlit mixing, zero alpha; max error "<<maximum<<"\n";return 0;
}catch(const std::exception& ex){std::cerr<<ex.what()<<'\n';return 1;}
