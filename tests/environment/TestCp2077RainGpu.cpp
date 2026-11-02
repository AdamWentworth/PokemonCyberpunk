#define SDL_MAIN_HANDLED
#include "game/environment/Cp2077RainV2.h"
#include "game/environment/Cp2077SplashMath.h"
#include "engine/render/IWorldDepthControl.h"
#include <glad/glad.h>
#include <SDL.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <fstream>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>

using namespace cyberpunk::environment;
using namespace engine::render;
#define CHECK(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+": " #x);} while(false)
struct Recorder final:IRenderBackend,IWorldDepthControl,IWorldResourceScope {
    struct Draw { std::vector<WorldMeshVertex> vertices;std::vector<float> data;std::vector<unsigned char> wind,atlas; };
    std::map<int,Draw> draws;
    const char* backendId() const override{return "rain-recorder";}
    void beginFrame(float,float,float,float) override{} void endFrame() override{}
    void onResize(int,int) override{} void shutdown() override{}
    bool requiresOpenGLContext() const override{return false;} bool handlesPresentation() const override{return false;}
    bool clearWorldDepth() override{return true;} bool captureWorldDepthSnapshot() override{return true;}
    WorldResourceScopeId createWorldResourceScope(std::uint64_t) override{return 1;}
    bool beginWorldResourceScope(WorldResourceScopeId) override{return true;}
    bool endWorldResourceScope() override{return true;}
    bool requestWorldResourceScopeRelease(WorldResourceScopeId) override{return true;}
    bool getWorldResourceScopeStats(WorldResourceScopeId,WorldResourceScopeStats&) const override{return false;}
    WorldResourceStats getWorldResourceStats() const override{return {};}
    void drawWorldIndexedMeshTextured(const WorldMeshVertex* v,std::size_t n,const std::uint32_t*,std::size_t,
        const WorldTextureData* t,const float*,int,int) override {
        auto& d=draws[t->materialMode];d.vertices.assign(v,v+n);
        if(t->skinMatrices) {CHECK(t->skinMatrixCount==65&&t->gpuSkinningMode==1);d.data.assign(t->skinMatrices,t->skinMatrices+2080);}
        if(t->normalRgba) d.wind.assign(t->normalRgba,t->normalRgba+64*64*4);
        if(t->materialMode==245) d.atlas.assign(t->rgba,t->rgba+256*256*4);
    }
};
std::string read(const std::filesystem::path& path) {std::ifstream f(path);CHECK(f.good());return {std::istreambuf_iterator<char>(f),{}};}
void splashPixels(const std::filesystem::path& shaderPath,const std::vector<unsigned char>& atlas) {
    const std::string vs="#version 330 core\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2-1,0,1);}";
    const std::string fs="#version 330 core\nuniform sampler2D atlas;uniform vec2 uv;uniform float frame;uniform float alpha;out vec4 color;\n"+
        read(shaderPath)+"\nvoid main(){color=cp2077Splash(atlas,uv,frame,vec3(1),alpha);}";
    GLuint program=glCreateProgram();
    for(const auto& [kind,source]:{std::pair<GLenum,std::string>{GL_VERTEX_SHADER,vs},{GL_FRAGMENT_SHADER,fs}}) {
        const auto shader=glCreateShader(kind);const char* p=source.c_str();glShaderSource(shader,1,&p,nullptr);glCompileShader(shader);
        GLint ok;glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);CHECK(ok);glAttachShader(program,shader);glDeleteShader(shader);
    }
    glLinkProgram(program);GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);CHECK(ok);glUseProgram(program);
    GLuint textures[2],fbo;glGenTextures(2,textures);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,textures[0]);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,256,256,0,GL_RGBA,GL_UNSIGNED_BYTE,atlas.data());
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D,textures[1]);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,1,1,0,GL_RGBA,GL_FLOAT,nullptr);
    glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_FRAMEBUFFER,fbo);glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,textures[1],0);
    CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);glBindTexture(GL_TEXTURE_2D,textures[0]);
    glViewport(0,0,1,1);glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);glDisable(GL_FRAMEBUFFER_SRGB);
    glUniform1i(glGetUniformLocation(program,"atlas"),0);
    const auto sample=[&](glm::vec2 uv) {
        uv=glm::fract(uv)*256.f-.5f;const auto base=glm::ivec2(glm::floor(uv));const auto f=uv-glm::vec2(base);
        const auto at=[&](int x,int y){return atlas[((y&255)*256+(x&255))*4+3]/255.f;};
        return glm::mix(glm::mix(at(base.x,base.y),at(base.x+1,base.y),f.x),glm::mix(at(base.x,base.y+1),at(base.x+1,base.y+1),f.x),f.y);
    };
    float maximum=0;int visible=0;
    for(float frame:{0.f,.375f,2.75f}) for(float alpha:{0.f,.8f,1.f}) for(int y=0;y<8;++y) for(int x=0;x<8;++x) {
        const glm::vec2 uv((x+.5f)/8,(y+.5f)/8);
        const auto uvAt=[&](float f){return glm::vec2((std::floor(f)+uv.x)*.5f,(uv.y-std::floor(f*.5f))*.5f);};
        const float coverage=glm::mix(sample(uvAt(2+frame)),sample(uvAt(3+frame)),cp2077::fract(3+frame));
        const float expected=cp2077::splashCoverage(coverage,alpha);
        glUniform2fv(glGetUniformLocation(program,"uv"),1,glm::value_ptr(uv));glUniform1f(glGetUniformLocation(program,"frame"),frame);glUniform1f(glGetUniformLocation(program,"alpha"),alpha);
        glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);glDrawArrays(GL_TRIANGLES,0,3);
        std::array<float,4> actual{};glReadPixels(0,0,1,1,GL_RGBA,GL_FLOAT,actual.data());
        maximum=std::max(maximum,std::abs(expected-actual[3]));if(actual[3]>.01f) ++visible;
    }
    CHECK(glGetError()==GL_NO_ERROR);std::cout<<"Splash pixel alpha max error="<<maximum<<" visible samples="<<visible<<'\n';CHECK(maximum<.002f&&visible>20);
    glBindFramebuffer(GL_FRAMEBUFFER,0);glDeleteFramebuffers(1,&fbo);glDeleteTextures(2,textures);glDeleteProgram(program);
}
#ifdef _WIN32
#include "Cp2077D3DArithmetic.h"
#include "Cp2077D3DPixels.h"
#endif
#include "Cp2077RetailGpuChecks.h"
int main(int argc,char** argv) try {
    if(argc==2) {Cp2077RainV2 validate(argv[1],true,true);return 0;}
    CHECK(argc==4||argc==5);SDL_SetMainReady();
    struct Lifetime {~Lifetime(){SDL_Quit();}} lifetime;
    // This shader oracle uses its own context, even when the game's OpenGL
    // renderer is disabled. It does not enroll the game in that backend.
    CHECK(SDL_Init(SDL_INIT_VIDEO)==0);
    CHECK(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3)==0);
    CHECK(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,3)==0);
    CHECK(SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_CORE)==0);
    std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Rain GPU contracts",SDL_WINDOWPOS_UNDEFINED,SDL_WINDOWPOS_UNDEFINED,
            64,64,SDL_WINDOW_OPENGL|SDL_WINDOW_HIDDEN),SDL_DestroyWindow);
    CHECK(window);
    struct Context {
        SDL_GLContext value;
        ~Context(){if(value)SDL_GL_DeleteContext(value);}
    } context{SDL_GL_CreateContext(window.get())};
    CHECK(context.value);
    CHECK(gladLoadGLLoader(reinterpret_cast<GLADloadproc>(SDL_GL_GetProcAddress)));
    std::string body=read(argv[3]);const auto token=body.find("CP_OUTPUT");CHECK(token!=std::string::npos);
    body.replace(token,9,"tfPosition=rainWorld;tfFactors=vec3(rainScalar,rainCover,rainClip.w);tfQ=rainQ;");
    const std::string source=R"GLSL(#version 330 core
#extension GL_ARB_gpu_shader5 : require
layout(location=0) in vec3 p;layout(location=3) in vec3 a;layout(location=7) in vec2 opacity;
uniform mat4 vp;uniform float mode;uniform sampler2D wind;
layout(std140) uniform Data {mat4 palette[130];};
out vec3 tfPosition;out vec3 tfFactors;out float tfQ;
#define CP_MODE mode
#define CP_ANCHOR a
#define CP_POSITION p
#define CP_OPACITY opacity.x
#define CP_GROUP opacity.y
#define CP_DATA(i) palette[(i)/16][((i)%16)/4][(i)%4]
#define CP_TEXEL(p) texelFetch(wind,p,0)
// These fixtures exercise the CPU-packed legacy map, not the native raster producer.
#define CP_RAINMAP(p) 1.0
#define CP_PROJECT(p) (vp*vec4(p,1))
void main() {
)GLSL"+body+"\n}";
    GLuint shader=glCreateShader(GL_VERTEX_SHADER);const char* text=source.c_str();glShaderSource(shader,1,&text,nullptr);glCompileShader(shader);
    GLint ok=0;glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(!ok) {char log[8192]{};glGetShaderInfoLog(shader,sizeof(log),nullptr,log);throw std::runtime_error(log);}
    GLuint program=glCreateProgram();glAttachShader(program,shader);
    const char* varyings[]{"tfPosition","tfFactors","tfQ"};glTransformFeedbackVaryings(program,3,varyings,GL_INTERLEAVED_ATTRIBS);
    glLinkProgram(program);glGetProgramiv(program,GL_LINK_STATUS,&ok);CHECK(ok);glUseProgram(program);
    glUniformBlockBinding(program,glGetUniformBlockIndex(program,"Data"),0);
    GLuint vao,buffers[3],texture;glGenVertexArrays(1,&vao);glBindVertexArray(vao);glGenBuffers(3,buffers);glGenTextures(1,&texture);
    float maxPosition=0,maxScalar=0,maxCover=0,maxDepth=0;
    std::vector<unsigned char> splashAtlas;
    for(int scenario=0;scenario<3;++scenario) {
        Cp2077RainV2 cpu(argv[1]),gpu(argv[2],true);
        const glm::vec3 camera=scenario==0?glm::vec3(0,1.6f,0):glm::vec3(-6,3.1f,7);
        const auto vp=glm::perspective(glm::radians(60.f),16.f/9,.1f,200.f)*glm::lookAt(camera,camera+glm::vec3(.2f,-.08f,-1),{0,1,0});
        WorldEnvironmentLighting e;e.enabled=true;e.rainIntensity=1;e.precipitationSeconds=scenario==0?3:47.125;e.ambientRadiance={.2f,.3f,.4f};
        e.precipitationWind={18,5};
        const auto plane=[scenario](glm::vec3 p,glm::vec3 d)->std::optional<RainHit> {
            const float y=scenario==2?20.f:0.f;const float t=(y-p.y)/d.y;
            return RainHit{p+t*d,{0,1,0},t};
        };
        auto warm=e;warm.precipitationSeconds-=.1;gpu.build(warm,camera,glm::value_ptr(vp),plane);
        cpu.build(e,camera,glm::value_ptr(vp),plane);gpu.build(e,camera,glm::value_ptr(vp),plane);
        Recorder c,g;cpu.draw(c,1,glm::value_ptr(vp),64,64,1);gpu.draw(g,1,glm::value_ptr(vp),64,64,3);
        CHECK(g.draws.contains(245));CHECK(gpu.state()["impacts"]>0&&gpu.state()["impacts"]<=120);
        if(scenario==0) splashAtlas=g.draws.at(245).atlas;
        const auto frozen=g.draws.at(245).vertices;
        gpu.build(e,camera,glm::value_ptr(vp),plane);Recorder paused;gpu.draw(paused,1,glm::value_ptr(vp),64,64,3);
        CHECK(frozen.size()==paused.draws.at(245).vertices.size());
        CHECK(std::memcmp(frozen.data(),paused.draws.at(245).vertices.data(),frozen.size()*sizeof(frozen[0]))==0);
        for(int mode:{243,244}) {
            const auto& input=g.draws.at(mode);const auto& expected=c.draws.at(mode-2).vertices;
            CHECK(input.vertices.size()==expected.size());
            glBindBuffer(GL_ARRAY_BUFFER,buffers[0]);glBufferData(GL_ARRAY_BUFFER,input.vertices.size()*sizeof(IRenderBackend::WorldMeshVertex),input.vertices.data(),GL_STATIC_DRAW);
            for(const auto [location,count,offset]:{std::array<int,3>{0,3,0},{3,3,9},{7,2,24}}) {
                glEnableVertexAttribArray(location);glVertexAttribPointer(location,count,GL_FLOAT,GL_FALSE,sizeof(IRenderBackend::WorldMeshVertex),reinterpret_cast<void*>(std::size_t(offset)*sizeof(float)));
            }
            glBindBuffer(GL_UNIFORM_BUFFER,buffers[1]);glBufferData(GL_UNIFORM_BUFFER,input.data.size()*sizeof(float),input.data.data(),GL_DYNAMIC_DRAW);glBindBufferBase(GL_UNIFORM_BUFFER,0,buffers[1]);
            glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,64,64,0,GL_RGBA,GL_UNSIGNED_BYTE,input.wind.data());
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glUniform1i(glGetUniformLocation(program,"wind"),0);glUniform1f(glGetUniformLocation(program,"mode"),static_cast<float>(mode));
            glUniformMatrix4fv(glGetUniformLocation(program,"vp"),1,GL_FALSE,glm::value_ptr(vp));
            std::vector<std::array<float,7>> actual(expected.size());
            glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER,buffers[2]);glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER,actual.size()*sizeof(actual[0]),nullptr,GL_STREAM_READ);glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER,0,buffers[2]);
            glEnable(GL_RASTERIZER_DISCARD);glBeginTransformFeedback(GL_POINTS);glDrawArrays(GL_POINTS,0,static_cast<GLsizei>(actual.size()));glEndTransformFeedback();glDisable(GL_RASTERIZER_DISCARD);
            glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER,0,actual.size()*sizeof(actual[0]),actual.data());CHECK(glGetError()==GL_NO_ERROR);
            for(std::size_t i=0;i<actual.size();++i) {
                const auto& a=actual[i];const auto& b=expected[i];
                CHECK(a[6]==0);
                for(float value:a) CHECK(std::isfinite(value));
                maxPosition=std::max(maxPosition,glm::length(glm::vec3(a[0]-b.x,a[1]-b.y,a[2]-b.z)));
                maxScalar=std::max(maxScalar,std::abs(a[3]-b.sourceUv1U));maxCover=std::max(maxCover,std::abs(a[4]-b.sourceUv1V));maxDepth=std::max(maxDepth,std::abs(a[5]-b.sourceUv2U));
            }
        }
        e.rainIntensity=0;gpu.build(e,camera,glm::value_ptr(vp),plane);CHECK(gpu.state()["drops"]==0&&gpu.state()["impacts"]>0);
        e.precipitationSeconds+=.2;gpu.build(e,camera,glm::value_ptr(vp),plane);CHECK(gpu.state()["impacts"]==0);
    }
    std::cout<<"GPU reference max errors: position="<<maxPosition<<" scalar="<<maxScalar<<" shelter="<<maxCover<<" depth="<<maxDepth<<'\n';
    CHECK(maxPosition<.001f&&maxScalar<.0001f&&maxCover<.001f&&maxDepth<.001f);
    if(argc==5) retailVertices(argv[4],argv[3],program,buffers,texture);
    CHECK(cp2077::splashCoverage(0,1)==0&&std::abs(cp2077::splashCoverage(1,1)-.599f)<1e-6);
    CHECK(cp2077::splashAlpha(1)==0&&cp2077::splashAlpha(.5f)==1);
    splashPixels(std::filesystem::path(argv[3]).parent_path()/"cp2077_splash.glsl",splashAtlas);
    if(argc==5) retailPixels(argv[4],std::filesystem::path(argv[3]).parent_path()/"cp2077_rain.glsl");
    glDeleteTextures(1,&texture);glDeleteBuffers(3,buffers);glDeleteVertexArrays(1,&vao);glDeleteProgram(program);glDeleteShader(shader);
    std::cout<<"PASS all source vertices x three scenarios; shelter, authored wind, pause/dry and splash lifetime contracts\n";return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
