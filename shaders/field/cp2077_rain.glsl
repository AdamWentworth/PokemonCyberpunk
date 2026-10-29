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
vec4 cp2077Rain(sampler2D maskTexture,sampler2D sceneDepthTexture,vec2 uv,
               vec2 pixel,vec3 light,vec2 factors,vec2 depthAndQ,
               vec2 reconstruction,float time,bool nearRain,float maskLodBias,vec2 qBits) {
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
    float lightingScalar=max(0.005,clamp(factors.x*0.1,0.0,1.0));
    float alpha=coverage*lightingScalar*factors.y*fade;
    return vec4(max(light*(nearRain?9.5:1.64383602),vec3(0.01))*alpha,clamp(alpha,0.0,1.0));
}
