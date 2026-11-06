float4 dust=weatherParticleColor(i.uv,i.sourceUv1.x,i.col.a,i.sourceUv1.y,
    i.pos.z,i.pos.xy,i.sourceUv2,i.worldPos,float4(uMaterialRect0U,uMaterialRect0V,uMaterialRect0W,uMaterialRect0H),
    float4(uMaterialRect1U,uMaterialRect1V,uMaterialRect1W,uMaterialRect1H),
    float4(uMaterialFlipbook0Cols,uMaterialFlipbook0Rows,uMaterialFlipbook0Frames,uMaterialFlipbook0Fps),
    float4(uMaterialFlipbook1Cols,uMaterialFlipbook1Rows,uMaterialFlipbook1Frames,uMaterialFlipbook1Fps),
    uLightProjectionUvRowU,uLightProjectionUvRowV,uMaterialTimeSec);
return float4(resolveWorldSceneColor(dust.rgb),dust.a);
