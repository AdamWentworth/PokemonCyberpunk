#ifndef PHLOSION_WORLD_SURFACE_ONLY
float4 cp2077Splash(PSIn i) {
    float first=2.0f+i.sourceUv1.x,second=3.0f+i.sourceUv1.x;
    float2 a=float2((floor(first)+i.uv.x)*0.5f,(i.uv.y-floor(first*0.5f))*0.5f);
    float2 b=float2((floor(second)+i.uv.x)*0.5f,(i.uv.y-floor(second*0.5f))*0.5f);
    float coverage=lerp(gTex.Sample(gLinearRR,a).a,gTex.Sample(gLinearRR,b).a,frac(second));
    float alpha=saturate(coverage*i.col.a*0.600000024f)-0.001f;
    clip(alpha);
    float3 light=i.col.rgb;
    if(min(i.sourceUv2.x,i.sourceUv2.y)>0)light*=lerp(gEmissiveTex.SampleLevel(gLinearCC,i.sourceUv2,0).rgb*64,1.0f.xxx,.25f);
    return float4(light,saturate(alpha));
}
#endif
