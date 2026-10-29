#ifndef PHLOSION_WORLD_SURFACE_ONLY
// Two small integer halves preserve vertex q through interpolation without
// PS precise annotations, which affect FXC's unrelated sky arithmetic.
float cp2077PixelQ(float payload,float2 bits) {
    if(payload<0.5f) return 0.0f;
    return asfloat((uint)round(bits.x)|((uint)round(bits.y)<<16));
}
float4 cp2077Mask(float2 uv,bool retail,bool nearRain) {
    if(!retail) {if(nearRain) return gTex.Sample(gSampCC,uv);return gTex.Sample(gSampRR,uv);}
    float2 size=nearRain?float2(128,128):float2(1024,512);float2 dx=ddx(uv)*size,dy=ddy(uv)*size;
    float lod=clamp(0.5f*log2(max(max(dot(dx,dx),dot(dy,dy)),1.e-12f))+uLightProjectionUvRowU.x,0.0f,nearRain?7.0f:10.0f);
    if(nearRain) return gTex.SampleLevel(gLinearCC,uv,lod);
    return gTex.SampleLevel(gLinearRR,uv,lod);
}
float4 cp2077Rain(PSIn i) {
    float q=cp2077PixelQ(i.sourceUv2.y,i.generated.xy);
    bool retail=i.sourceUv2.y>=0.5f;
    bool nearRain=(uMaterialMode==241.0f||uMaterialMode==243.0f);
    float coverage;
    if(nearRain) {
        float3 channels=cp2077Mask(saturate(i.uv*float2(1.3f,0.3f)),retail,true).rgb;
        int channel=(int)clamp(floor(q*3.0f),0.0f,2.0f);
        coverage=channels[channel];
    } else {
        float a=uMaterialTimeSec*(0.5f+0.6f*q)*2.0f;
        float r=cp2077Mask(float2(i.uv.x+q,5.0f*i.uv.y+1.5f*a),retail,false).r;
        float g=cp2077Mask(float2(i.uv.x+1.2f*q,5.0f*i.uv.y+2.1f*a),retail,false).g;
        float b=cp2077Mask(float2(i.uv.x-1.4f*q,5.0f*i.uv.y+2.7f*a),retail,false).b;
        coverage=saturate(r+g+0.5f*b);
    }
    float raw=gLightProjectionTex.Load(int3((int2)i.pos.xy,0)).r;
    float2 reconstruction=retail?uLightProjectionUvRowU.yz:float2(uMaterialRect0U,uMaterialRect0V);
    float sceneDepth=1.0f/max((raw-reconstruction.x)/reconstruction.y,1.e-7f);
    float fade=saturate((max(0.0f,sceneDepth-i.sourceUv2.x)-0.001f)*0.8333333134651184f);
    float lightingScalar=max(0.005f,saturate(i.sourceUv1.x*0.1f));
    float alpha=coverage*lightingScalar*i.sourceUv1.y*fade;
    return float4(max(i.col.rgb*(nearRain?9.5f:1.64383602f),0.01f)*alpha,saturate(alpha));
}
#endif
