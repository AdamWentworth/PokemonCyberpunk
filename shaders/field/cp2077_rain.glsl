// Preserve vertex q as two integer halves through ordinary interpolation.
float cp2077PixelQ(float payload,vec2 bits) {
    if(payload<0.5) return 0.0;
    uvec2 rounded=uvec2(round(bits));
    return uintBitsToFloat(rounded.x|(rounded.y<<16));
}
// Captured trilinear filtering, with explicit LOD to retain the recovered bias.
float cp2077MaskChannel(sampler2D maskTexture,vec2 uv,bool retail,bool nearRain,float bias,int channel) {
    if(!retail) return texture(maskTexture,uv)[channel];
    vec2 size=nearRain?vec2(128):vec2(1024,512);vec2 dx=dFdx(uv)*size,dy=dFdy(uv)*size;
    float lod=clamp(0.5*log2(max(max(dot(dx,dx),dot(dy,dy)),1.e-12))+bias,0.0,nearRain?7.0:10.0);
    return textureLod(maskTexture,uv,lod)[channel];
}
vec4 cp2077Mask(sampler2D maskTexture,vec2 uv,bool retail,bool nearRain,float bias) {
    return vec4(cp2077MaskChannel(maskTexture,uv,retail,nearRain,bias,0),
                cp2077MaskChannel(maskTexture,uv,retail,nearRain,bias,1),
                cp2077MaskChannel(maskTexture,uv,retail,nearRain,bias,2),
                cp2077MaskChannel(maskTexture,uv,retail,nearRain,bias,3));
}
vec4 cp2077RainCore(sampler2D maskTexture,sampler2D sceneDepthTexture,vec2 uv,
               vec2 pixel,vec3 light,vec2 factors,vec2 depthAndQ,
               vec2 reconstruction,float time,bool nearRain,float maskLodBias,vec2 qBits,float lightGain) {
    float q=cp2077PixelQ(depthAndQ.y,qBits);
    bool retail=depthAndQ.y>=0.5;
    float coverage;
    if(nearRain) {
        int channel=int(clamp(floor(q*3.0),0.0,2.0));
        coverage=cp2077MaskChannel(maskTexture,clamp(uv*vec2(1.3,0.3),0.0,1.0),retail,nearRain,maskLodBias,channel);
    } else {
        float a=time*(0.5+0.6*q)*2.0;
        float r=cp2077MaskChannel(maskTexture,vec2(uv.x+q,5.0*uv.y+1.5*a),retail,nearRain,maskLodBias,0);
        float g=cp2077MaskChannel(maskTexture,vec2(uv.x+1.2*q,5.0*uv.y+2.1*a),retail,nearRain,maskLodBias,1);
        float b=cp2077MaskChannel(maskTexture,vec2(uv.x-1.4*q,5.0*uv.y+2.7*a),retail,nearRain,maskLodBias,2);
        coverage=clamp(r+g+0.5*b,0.0,1.0);
    }
    float raw=texelFetch(sceneDepthTexture,ivec2(pixel),0).r;
    float sceneDepth=1.0/max((raw-reconstruction.x)/reconstruction.y,1.e-7);
    float fade=clamp((max(0.0,sceneDepth-depthAndQ.x)-0.001)*0.8333333134651184,0.0,1.0);
    float lightingScalar=max(0.005,clamp(factors.x*lightGain,0.0,1.0));
    float alpha=coverage*lightingScalar*factors.y*fade;
    return vec4(max(light*(nearRain?9.5:1.64383602),vec3(0.01))*alpha,clamp(alpha,0.0,1.0));
}

vec4 cp2077Rain(sampler2D maskTexture,sampler2D sceneDepthTexture,vec2 uv,
               vec2 pixel,vec3 light,vec2 factors,vec2 depthAndQ,
               vec2 reconstruction,float time,bool nearRain,float maskLodBias,vec2 qBits) {
    return cp2077RainCore(maskTexture,sceneDepthTexture,uv,pixel,light,factors,depthAndQ,reconstruction,time,nearRain,maskLodBias,qBits,.1);
}
vec4 cp2077RainLit(sampler2D maskTexture,sampler2D sceneDepthTexture,vec2 uv,
    vec2 pixel,vec3 light,vec2 factors,vec2 depthAndQ,vec2 reconstruction,float time,bool nearRain,
    float maskLodBias,vec2 qBits,sampler2D volume,vec4 dims,vec4 controls,vec2 viewport){
    float gain=.1;
    if(controls.w>.5){
        vec2 screen=clamp(pixel/viewport,0.0,1.0);
        float z=clamp(pow(abs(depthAndQ.x/controls.x),controls.y)*dims.z-.5,0.0,dims.z-1.0);
        float lo=floor(z),hi=min(lo+1.0,dims.z-1.0);
        vec2 xy=clamp(screen*dims.xy,vec2(.5),dims.xy-.5),extent=dims.xy*vec2(8,ceil(dims.z/8.0));
        vec2 a=(xy+vec2(mod(lo,8.0)*dims.x,floor(lo/8.0)*dims.y))/extent;
        vec2 b=(xy+vec2(mod(hi,8.0)*dims.x,floor(hi/8.0)*dims.y))/extent;
        vec4 sampleValue=mix(textureLod(volume,a,0.0),textureLod(volume,b,0.0),fract(z));
        vec3 energy=sampleValue.rgb*sampleValue.a;
        light=energy/max(length(energy),1e-20);
        float night=pow(abs(2.0*(controls.z-.5)),5.0);
        gain=min(dot(energy,vec3(1.0))*(3.0+147.0*night),.1);
    }
    return cp2077RainCore(maskTexture,sceneDepthTexture,uv,pixel,light,factors,depthAndQ,reconstruction,time,nearRain,maskLodBias,qBits,gain);
}
