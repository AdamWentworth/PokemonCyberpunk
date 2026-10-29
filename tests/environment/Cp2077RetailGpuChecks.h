// Private-package reference checks used by the existing GPU test context.
std::string binary(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary);CHECK(f.good());return {std::istreambuf_iterator<char>(f),{}};
}
void retailVertices(const std::filesystem::path& package,const std::filesystem::path& shaderPath,GLuint program,const GLuint* buffers,GLuint texture) {
#ifdef _WIN32
    RainD3DArithmetic d3d(shaderPath);float maxD3DPosition=0,maxD3DScalar=0,maxD3DQ=0;
#endif
    const auto manifest=nlohmann::json::parse(read(package/"v4.json"));
    const auto windBytes=binary(package/"wind_lod3.bin");CHECK(windBytes.size()==64*64*16);
    std::array<glm::vec4,64*64> wind{};std::memcpy(wind.data(),windBytes.data(),windBytes.size());
    const auto sample=[&](glm::vec2 uv) {
        const auto p=glm::fract(uv)*64.f-.5f;const auto b=glm::ivec2(glm::floor(p));const auto f=p-glm::vec2(b);
        const auto at=[&](int x,int y){return wind[(y&63)*64+(x&63)];};
        return glm::mix(glm::mix(at(b.x,b.y),at(b.x+1,b.y),f.x),glm::mix(at(b.x,b.y+1),at(b.x+1,b.y+1),f.x),f.y);
    };
    float maxPosition=0,maxScalar=0,maxQ=0;std::size_t tested=0;
    std::array<int,3> channels{};
    for(const auto& fixture:manifest.at("fixtures")) {
        const auto c=fixture.at("camera").get<std::array<float,3>>();const glm::vec3 camera(c[0],c[2],-c[1]);
        const auto w=fixture.at("wind").get<std::array<float,4>>();const glm::vec2 velocity(w[0],w[1]),integral(w[2],w[3]);
        const float time=fixture.at("time");CHECK(glm::length(integral-velocity*time)>1);
        const auto vp=glm::perspective(glm::radians(60.f),16.f/9,.1f,200.f)*glm::lookAt(camera,camera+glm::vec3(.2f,-.08f,-1),{0,1,0});
        WorldEnvironmentLighting e;e.enabled=true;e.rainIntensity=1;e.precipitationSeconds=time;e.ambientRadiance={.2f,.3f,.4f};
        e.precipitationWind={w[0]*100,-w[1]*100};
        Cp2077RainV2 rain(package,true,true);
        rain.build(e,camera,glm::value_ptr(vp),[](glm::vec3 p,glm::vec3 d)->std::optional<RainHit>{const auto t=-p.y/d.y;return RainHit{p+t*d,{0,1,0},t};});
        Recorder recorder;rain.draw(recorder,1,glm::value_ptr(vp),64,64,1);
        CHECK(rain.state()["style"]=="cp2077-v4");
        for(int mode:{243,244}) {
            const bool near=mode==243;const auto& parameters=near?cp2077::near:cp2077::far;
            auto input=recorder.draws.at(mode);
            const auto oracle=binary(package/(near?"near_reference.bin":"far_reference.bin"));
            CHECK(oracle.size()==input.vertices.size()*40);
            std::vector<std::array<float,10>> reference(input.vertices.size());std::memcpy(reference.data(),oracle.data(),oracle.size());
            for(std::size_t i=0;i<reference.size();++i) {
                const auto& r=reference[i];const auto& v=input.vertices[i];
                CHECK(v.x==r[0]&&v.y==r[1]&&v.z==r[2]&&v.u==r[3]&&v.v==r[4]);
                CHECK(v.nx==r[5]&&v.ny==r[6]&&v.nz==r[7]&&v.sourceUv1V==r[8]);
            }
            // Binding fixture deliberately bypasses runtime wind integration and shelter adapters.
            input.data[2060]=w[0];input.data[2061]=w[1];input.data[2068]=w[2];input.data[2069]=w[3];input.data[2070]=1;
            std::fill(input.data.begin(),input.data.begin()+2048,1.f);
#ifdef _WIN32
            const auto direct3d=d3d.run(input,vp,float(mode));
#endif
            glUseProgram(program);
            glBindBuffer(GL_ARRAY_BUFFER,buffers[0]);glBufferData(GL_ARRAY_BUFFER,input.vertices.size()*sizeof(IRenderBackend::WorldMeshVertex),input.vertices.data(),GL_STATIC_DRAW);
            for(const auto [location,count,offset]:{std::array<int,3>{0,3,0},{3,3,9},{7,2,24}}) {
                glEnableVertexAttribArray(location);glVertexAttribPointer(location,count,GL_FLOAT,GL_FALSE,sizeof(IRenderBackend::WorldMeshVertex),reinterpret_cast<void*>(std::size_t(offset)*4));
            }
            glBindBuffer(GL_UNIFORM_BUFFER,buffers[1]);glBufferData(GL_UNIFORM_BUFFER,input.data.size()*4,input.data.data(),GL_DYNAMIC_DRAW);glBindBufferBase(GL_UNIFORM_BUFFER,0,buffers[1]);
            glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,64,64,0,GL_RGBA,GL_UNSIGNED_BYTE,input.wind.data());
            glUniform1i(glGetUniformLocation(program,"wind"),0);glUniform1f(glGetUniformLocation(program,"mode"),float(mode));
            glUniformMatrix4fv(glGetUniformLocation(program,"vp"),1,GL_FALSE,glm::value_ptr(vp));
            std::vector<std::array<float,7>> actual(reference.size());
            glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER,buffers[2]);glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER,actual.size()*sizeof(actual[0]),nullptr,GL_STREAM_READ);glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER,0,buffers[2]);
            glEnable(GL_RASTERIZER_DISCARD);glBeginTransformFeedback(GL_POINTS);glDrawArrays(GL_POINTS,0,GLsizei(actual.size()));glEndTransformFeedback();glDisable(GL_RASTERIZER_DISCARD);
            glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER,0,actual.size()*sizeof(actual[0]),actual.data());CHECK(glGetError()==GL_NO_ERROR);
            for(std::size_t i=0;i<actual.size();++i) {
                const auto& r=reference[i];const auto& a=actual[i];for(float value:a) CHECK(std::isfinite(value));
                const glm::vec3 anchor(r[5],r[6],r[7]);const glm::vec2 uv(r[3],r[4]);
                const auto noise=sample(glm::vec2(anchor)+time*.1f*velocity);
                const auto motion=cp2077::motion({r[0],r[1],r[2]},anchor,{c[0],c[1],c[2]},velocity,integral,noise.b,time,parameters);
                const glm::vec3 world(motion.position.x,motion.position.z,-motion.position.y);
                const auto clip=vp*glm::vec4(world,1);
                float opacity=.6f+.4f*r[9];
                if(!near) {
                    const float n=cp2077::saturate((sample(glm::fract(glm::abs(glm::vec2(anchor)/32.f))+uv).r-.2f)*2.49999976f);
                    const float edge=cp2077::saturate(std::min(.5f-std::abs(uv.x-.5f),.5f-std::abs(uv.y-.5f))*6.6666665f);
                    opacity=cp2077::saturate(n*2.4f)*edge*edge*(3-2*edge);
                    CHECK(std::abs(opacity-input.vertices[i].sourceUv1U)<1e-7f);
                }
                float scalar=cp2077::saturate((clip.w-(near?.01f:2.5f))*(near?.40160644f:.03076923f))*opacity;
                if(!near) scalar*=cp2077::saturate((motion.center.z-(c[2]-3+parameters.height))/(3-parameters.height));
                const auto positionError=glm::length(glm::vec3(a[0],a[1],a[2])-world);
                if(positionError>maxPosition&&positionError>.001f) std::cout<<"Mismatch event="<<fixture.at("event")<<" mode="<<mode<<" vertex="<<i<<" error="<<positionError<<" actual="<<a[0]<<','<<a[1]<<','<<a[2]<<" expected="<<world.x<<','<<world.y<<','<<world.z<<'\n';
                maxPosition=std::max(maxPosition,positionError);
                maxScalar=std::max(maxScalar,std::abs(a[3]-cp2077::saturate(scalar)));
                maxQ=std::max(maxQ,std::abs(a[6]-r[9]));
#ifdef _WIN32
                const auto& dx=direct3d[i];
                maxD3DPosition=std::max(maxD3DPosition,glm::length(glm::vec3(dx[0],dx[1],dx[2])-world));
                maxD3DScalar=std::max(maxD3DScalar,std::abs(dx[3]-cp2077::saturate(scalar)));
                maxD3DQ=std::max(maxD3DQ,std::abs(dx[6]-r[9]));
#endif
                if(near&&fixture.at("event")==7939&&i%3==0) ++channels[std::clamp(int(a[6]*3),0,2)];
                ++tested;
            }
        }
    }
    std::cout<<"Retail GPU vertices="<<tested<<" position="<<maxPosition<<" scalar="<<maxScalar<<" q="<<maxQ<<" channels="<<channels[0]<<','<<channels[1]<<','<<channels[2]<<'\n';
    CHECK(maxPosition<.001f&&maxScalar<.0001f&&maxQ==0);
#ifdef _WIN32
    std::cout<<"SM5 D3D arithmetic position="<<maxD3DPosition<<" scalar="<<maxD3DScalar<<" q="<<maxD3DQ<<'\n';
    CHECK(maxD3DPosition<.001f&&maxD3DScalar<.0001f&&maxD3DQ==0);
#endif
    CHECK((channels==std::array<int,3>{7414,7304,7127}));
}

void retailPixels(const std::filesystem::path& package,const std::filesystem::path& shaderPath) {
#ifdef _WIN32
    RainD3DPixels d3d(shaderPath.parent_path()/"cp2077_rain.hlsl");float maxD3DPixelError=0;
#endif
    const std::string vs="#version 330 core\nuniform float payload;out float q;out vec2 qBits;void main(){q=1.0;qBits=vec2(floatBitsToUint(payload)&65535u,floatBitsToUint(payload)>>16);vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2-1,0,1)*float(gl_VertexID+1);}";
    const std::string fs="#version 330 core\nin float q;in vec2 qBits;uniform sampler2D maskTexture,depthTexture;uniform vec2 uv;uniform float time,gradient,bias;uniform bool nearRain,mipProbe;out vec4 color;\n"+
        read(shaderPath)+"\nvoid main(){if(mipProbe) color=cp2077Mask(maskTexture,uv+(gl_FragCoord.xy-vec2(0.5))*gradient,true,nearRain,bias);else color=cp2077Rain(maskTexture,depthTexture,uv,vec2(0),vec3(1),vec2(0.6,0.9),vec2(5,q),vec2(1,-0.1),time,nearRain,-2.0625,qBits);}";
    GLuint program=glCreateProgram();
    for(const auto& [kind,source]:{std::pair<GLenum,std::string>{GL_VERTEX_SHADER,vs},{GL_FRAGMENT_SHADER,fs}}) {
        const auto shader=glCreateShader(kind);const char* p=source.c_str();glShaderSource(shader,1,&p,nullptr);glCompileShader(shader);
        GLint ok;glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);CHECK(ok);glAttachShader(program,shader);glDeleteShader(shader);
    }
    glLinkProgram(program);GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);CHECK(ok);glUseProgram(program);
    GLuint textures[3],fbo;glGenTextures(3,textures);glGenFramebuffers(1,&fbo);
    glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,textures[1]);const float depth=1;
    glTexImage2D(GL_TEXTURE_2D,0,GL_R32F,1,1,0,GL_RED,GL_FLOAT,&depth);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,textures[2]);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,1,1,0,GL_RGBA,GL_FLOAT,nullptr);
    glBindFramebuffer(GL_FRAMEBUFFER,fbo);glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,textures[2],0);CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glUniform1i(glGetUniformLocation(program,"maskTexture"),0);glUniform1i(glGetUniformLocation(program,"depthTexture"),1);
    glViewport(0,0,1,1);glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);glDisable(GL_FRAMEBUFFER_SRGB);
    float maxError=0;int tested=0,visible=0;
    const auto manifest=nlohmann::json::parse(read(package/"v4.json"));
    for(bool near:{true,false}) {
        const auto bytes=binary(package/(near?"rain_system_drop_mips.bin":"rain_system_cylinder_mips.bin"));
#ifdef _WIN32
        d3d.mask(bytes,near);
#endif
        const int width=near?128:1024,height=near?128:512;
        glBindTexture(GL_TEXTURE_2D,textures[0]);
        std::vector<std::size_t> offsets;std::size_t offset=0;const int levels=near?8:11;
        for(int level=0;level<levels;++level) {
            const int w=std::max(1,width>>level),h=std::max(1,height>>level);offsets.push_back(offset);
            glTexImage2D(GL_TEXTURE_2D,level,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,bytes.data()+offset);offset+=std::size_t(w*h*4);
        }
        CHECK(offset==bytes.size());glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,levels-1);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,near?GL_CLAMP_TO_EDGE:GL_REPEAT);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,near?GL_CLAMP_TO_EDGE:GL_REPEAT);
        glUniform1i(glGetUniformLocation(program,"nearRain"),near);
        glUniform1i(glGetUniformLocation(program,"mipProbe"),0);
        const auto sample=[&](glm::vec2 uv,int channel,int level=0) {
            const int w=std::max(1,width>>level),h=std::max(1,height>>level);
            uv=near?glm::clamp(uv,glm::vec2(0),glm::vec2(1)):glm::fract(uv);
            const auto p=uv*glm::vec2(w,h)-.5f;const auto b=glm::ivec2(glm::floor(p));const auto f=p-glm::vec2(b);
            const auto at=[&](int x,int y) {x=near?std::clamp(x,0,w-1):(x&(w-1));y=near?std::clamp(y,0,h-1):(y&(h-1));return static_cast<unsigned char>(bytes[offsets[level]+(y*w+x)*4+channel])/255.f;};
            return glm::mix(glm::mix(at(b.x,b.y),at(b.x+1,b.y),f.x),glm::mix(at(b.x,b.y+1),at(b.x+1,b.y+1),f.x),f.y);
        };
        const auto oracle=binary(package/(near?"near_reference.bin":"far_reference.bin"));
        for(const auto& fixture:manifest.at("fixtures")) for(int group:{0,1,2,5,37,149,21844}) for(int y=0;y<4;++y) for(int x=0;x<4;++x) {
            if(!near&&group>=150) continue;
            float q;std::memcpy(&q,oracle.data()+std::size_t(group)*(near?3:66)*40+36,4);
            const float time=fixture.at("time");const glm::vec2 uv((x+.5f)/4,(y+.5f)/4);
            float coverage;
            if(near) coverage=sample(uv*glm::vec2(1.3f,.3f),std::clamp(int(q*3),0,2));
            else {const float a=time*(.5f+.6f*q)*2;coverage=cp2077::saturate(sample({uv.x+q,5*uv.y+1.5f*a},0)+sample({uv.x+1.2f*q,5*uv.y+2.1f*a},1)+.5f*sample({uv.x-1.4f*q,5*uv.y+2.7f*a},2));}
            const float expected=(near?9.5f:1.64383602f)*coverage*.06f*.9f;
#ifdef _WIN32
            const auto direct3d=d3d.run(uv,q,time,near);
            maxD3DPixelError=std::max({maxD3DPixelError,std::abs(expected-direct3d[0]),std::abs(coverage*.06f*.9f-direct3d[3])});
#endif
            glUniform2fv(glGetUniformLocation(program,"uv"),1,glm::value_ptr(uv));glUniform1f(glGetUniformLocation(program,"payload"),q);glUniform1f(glGetUniformLocation(program,"time"),time);
            glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);glDrawArrays(GL_TRIANGLES,0,3);
            std::array<float,4> actual{};glReadPixels(0,0,1,1,GL_RGBA,GL_FLOAT,actual.data());
            maxError=std::max({maxError,std::abs(expected-actual[0]),std::abs(coverage*.06f*.9f-actual[3])});visible+=actual[0]>.001f;++tested;
        }
        glUniform1i(glGetUniformLocation(program,"mipProbe"),1);
        for(float bias:{-5.64386f,-2.0625f}) for(float gradient:{.001f,.01f,.25f,2.f,16.f}) for(int y=0;y<4;++y) for(int x=0;x<4;++x) {
            const glm::vec2 uv((x-.5f)/2,(y-.5f)/2);
            const float lod=std::clamp(std::log2(gradient*std::max(width,height))+bias,0.f,float(levels-1));
            const int level=int(std::floor(lod));const float f=lod-level;
            glUniform2fv(glGetUniformLocation(program,"uv"),1,glm::value_ptr(uv));glUniform1f(glGetUniformLocation(program,"gradient"),gradient);glUniform1f(glGetUniformLocation(program,"bias"),bias);
            glDrawArrays(GL_TRIANGLES,0,3);std::array<float,4> actual{};glReadPixels(0,0,1,1,GL_RGBA,GL_FLOAT,actual.data());
#ifdef _WIN32
            const auto direct3d=d3d.run(uv,1,0,near,gradient,bias,true);
#endif
            for(int channel=0;channel<4;++channel) {
                const float expected=glm::mix(sample(uv,channel,level),sample(uv,channel,std::min(level+1,levels-1)),f);
                maxError=std::max(maxError,std::abs(expected-actual[channel]));
#ifdef _WIN32
                maxD3DPixelError=std::max(maxD3DPixelError,std::abs(expected-direct3d[channel]));
#endif
            }
            ++tested;
        }
    }
    std::cout<<"Retail mask pixel samples="<<tested<<" max error="<<maxError<<" visible="<<visible<<'\n';CHECK(maxError<.002f&&visible>20);CHECK(glGetError()==GL_NO_ERROR);
#ifdef _WIN32
    std::cout<<"SM5 D3D pixel samples="<<tested<<" max error="<<maxD3DPixelError<<'\n';CHECK(maxD3DPixelError<.002f);
#endif
    glBindFramebuffer(GL_FRAMEBUFFER,0);glDeleteFramebuffers(1,&fbo);glDeleteTextures(3,textures);glDeleteProgram(program);
}
