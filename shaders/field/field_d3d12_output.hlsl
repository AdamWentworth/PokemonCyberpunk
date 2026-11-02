#ifndef PHLOSION_WORLD_SURFACE_ONLY
  if (uMaterialMode == 245.0f) {
    float4 splash=cp2077Splash(i);
    float4 fog=worldFogAt(i.worldPos);
    float opacity=saturate(1-fog.a);
    float fogBlend=lerp(1.0f,saturate(dot(splash.rgb,1.0f.xxx/3)/max(fog.a,1e-8f)),opacity);
    outSrgb=resolveWorldSceneColor(lerp(splash.rgb,fog.rgb+fog.a*splash.rgb,fogBlend)*splash.a);
    outA=fogBlend*splash.a;
  }
  if (uMaterialMode >= 241.0f && uMaterialMode <= 244.0f) {
    float4 rain=cp2077Rain(i);
    outSrgb = resolveWorldSceneColor(rain.rgb);
    outA = rain.a;
  }
#endif
  if (uMaterialMode == 240.0f) {
    float3 impact=tex.rgb*i.col.rgb*float3(uVertexColorMulR,uVertexColorMulG,uVertexColorMulB);
    if(min(i.sourceUv2.x,i.sourceUv2.y)>0)impact*=lerp(gEmissiveTex.SampleLevel(gLinearCC,i.sourceUv2,0).rgb*64,1.0f.xxx,.25f);
    outSrgb = resolveWorldSceneColor(worldFogColor(impact,i.worldPos));
  }
