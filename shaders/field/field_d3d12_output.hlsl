#ifndef PHLOSION_WORLD_SURFACE_ONLY
  if (uMaterialMode == 245.0f) {
    float4 splash=cp2077Splash(i);
    outSrgb=resolveWorldSceneColor(worldFogColor(splash.rgb,i.worldPos));outA=splash.a;
  }
  if (uMaterialMode >= 241.0f && uMaterialMode <= 244.0f) {
    float4 rain=cp2077Rain(i);
    outSrgb = resolveWorldSceneColor(rain.rgb);
    outA = rain.a;
  }
#endif
  if (uMaterialMode == 240.0f) {
    outSrgb = resolveWorldSceneColor(worldFogColor(saturate(tex.rgb) *
        saturate(i.col.rgb * float3(uVertexColorMulR,uVertexColorMulG,uVertexColorMulB)),i.worldPos));
  }
