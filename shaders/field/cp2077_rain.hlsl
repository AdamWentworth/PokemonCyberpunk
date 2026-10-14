#ifndef PHLOSION_WORLD_SURFACE_ONLY
float3 cp2077Rain(PSIn i) {
    float q=i.sourceUv2.y;
    bool nearRain=(uMaterialMode==241.0f||uMaterialMode==243.0f);
    float coverage;
    if(nearRain) {
        float3 channels=gTex.Sample(gSampCC,saturate(i.uv*float2(1.3f,0.3f))).rgb;
        int channel=(int)clamp(floor(q*3.0f),0.0f,2.0f);
        coverage=channels[channel];
    } else {
        float a=uMaterialTimeSec*(0.5f+0.6f*q)*2.0f;
        float r=gTex.Sample(gSampRR,float2(i.uv.x+q,5.0f*i.uv.y+1.5f*a)).r;
        float g=gTex.Sample(gSampRR,float2(i.uv.x+1.2f*q,5.0f*i.uv.y+2.1f*a)).g;
        float b=gTex.Sample(gSampRR,float2(i.uv.x-1.4f*q,5.0f*i.uv.y+2.7f*a)).b;
        coverage=saturate(r+g+0.5f*b);
    }
    float raw=gLightProjectionTex.Load(int3((int2)i.pos.xy,0)).r;
    float sceneDepth=1.0f/max((raw-uMaterialRect0U)/uMaterialRect0V,1.e-7f);
    float fade=saturate((max(0.0f,sceneDepth-i.sourceUv2.x)-0.001f)*0.8333333134651184f);
    float lightingScalar=max(0.005f,saturate(i.sourceUv1.x*0.1f));
    float alpha=coverage*lightingScalar*i.sourceUv1.y*fade;
    return max(i.col.rgb*(nearRain?9.5f:1.64383602f),0.01f)*alpha;
}
#endif
