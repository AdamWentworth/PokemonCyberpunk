if (materialMode == 245.0) {
    vec4 splash=cp2077Splash(baseColorTextures[nonuniformEXT(materialIndex)],vertexUv,vertexSourceUv1.x,vertexColor.rgb,vertexColor.a);
    writeWorldColor(vec4(encodeWorldSurfaceColor(worldFogColor(splash.rgb,worldPosition)),splash.a));return;
}
if (materialMode >= 241.0 && materialMode <= 244.0) {
    vec4 rain=cp2077RainLit(baseColorTextures[nonuniformEXT(materialIndex)],
        lightProjectionTextures[nonuniformEXT(materialIndex)],vertexUv,gl_FragCoord.xy,
        vertexColor.rgb,vertexSourceUv1,vertexSourceUv2,drawState.specializedRect0.xy,
        drawState.specializedTimingFlagsAtlas.x,(materialMode==241.0||materialMode==243.0),drawState.specializedRect1.x,vertexGenerated.xy,emissiveTextures[nonuniformEXT(materialIndex)],transpose(drawState.specializedProjectedShadowMatrix)[0],drawState.specializedLightProjectionUvRowV,transpose(drawState.specializedProjectedShadowMatrix)[1].xy);
    writeWorldColor(vec4(encodeWorldSurfaceColor(rain.rgb),rain.a));
    return;
}
if (materialMode == 240.0) {
    if (!gl_FrontFacing) discard;
    vec4 surface = sampleWorldMaterialTexture(
        baseColorTextures[nonuniformEXT(materialIndex)],vertexUv,0.0) * vertexColor;
    writeWorldColor(vec4(encodeWorldSurfaceColor(worldFogColor(surface.rgb,worldPosition)),surface.a));
    return;
}
