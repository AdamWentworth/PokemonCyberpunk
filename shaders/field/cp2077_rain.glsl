// Pixel shader eb6058c3833bee1f. q is flat zero in the selected MeshStatic VS.
vec3 cp2077Rain(sampler2D maskTexture,sampler2D sceneDepthTexture,vec2 uv,
               vec2 pixel,vec3 light,vec2 factors,vec2 depthAndQ,
               vec2 reconstruction,float time,bool nearRain) {
    float q=depthAndQ.y;
    float coverage;
    if(nearRain) {
        vec3 channels=texture(maskTexture,clamp(uv*vec2(1.3,0.3),0.0,1.0)).rgb;
        int channel=int(clamp(floor(q*3.0),0.0,2.0));
        coverage=channels[channel];
    } else {
        float a=time*(0.5+0.6*q)*2.0;
        float r=texture(maskTexture,vec2(uv.x+q,5.0*uv.y+1.5*a)).r;
        float g=texture(maskTexture,vec2(uv.x+1.2*q,5.0*uv.y+2.1*a)).g;
        float b=texture(maskTexture,vec2(uv.x-1.4*q,5.0*uv.y+2.7*a)).b;
        coverage=clamp(r+g+0.5*b,0.0,1.0);
    }
    float raw=texelFetch(sceneDepthTexture,ivec2(pixel),0).r;
    float sceneDepth=1.0/max((raw-reconstruction.x)/reconstruction.y,1.e-7);
    float fade=clamp((max(0.0,sceneDepth-depthAndQ.x)-0.001)*0.8333333134651184,0.0,1.0);
    float lightingScalar=max(0.005,clamp(factors.x*0.1,0.0,1.0));
    float alpha=coverage*lightingScalar*factors.y*fade;
    return max(light*(nearRain?9.5:1.64383602),vec3(0.01))*alpha;
}
