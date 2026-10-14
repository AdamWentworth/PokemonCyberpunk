#ifndef PHLOSION_WORLD_SURFACE_ONLY
float4 cp2077Splash(PSIn i) {
    float first=2.0f+i.sourceUv1.x,second=3.0f+i.sourceUv1.x;
    float2 a=float2((floor(first)+i.uv.x)*0.5f,(i.uv.y-floor(first*0.5f))*0.5f);
    float2 b=float2((floor(second)+i.uv.x)*0.5f,(i.uv.y-floor(second*0.5f))*0.5f);
    float coverage=lerp(gTex.Sample(gSampRR,a).a,gTex.Sample(gSampRR,b).a,frac(second));
    float alpha=saturate(coverage*i.col.a*0.600000024f)-0.001f;
    clip(alpha);
    return float4(i.col.rgb,saturate(alpha));
}
#endif
