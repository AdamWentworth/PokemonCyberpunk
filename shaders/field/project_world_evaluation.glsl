if (materialMode == 245.0) {
    vec4 splash=cp2077Splash(baseColorTexture,vertexUv,vertexSourceUv1.x,vertexColor.rgb,vertexColor.a);
    writeWorldColor(vec4(encodeWorldSurfaceColor(worldFogColor(splash.rgb,worldPosition)),splash.a));return;
}
if (materialMode >= 241.0 && materialMode <= 244.0) {
    vec4 rain=cp2077RainLit(baseColorTexture,lightProjectionTexture,vertexUv,
        gl_FragCoord.xy,vertexColor.rgb,vertexSourceUv1,vertexSourceUv2,
        worldSpecializedMaterial.rect0.xy,worldSpecializedMaterial.timingFlagsAtlas.x,(materialMode==241.0||materialMode==243.0),worldSpecializedMaterial.rect1.x,vertexGenerated.xy,emissiveTexture,transpose(worldSpecializedMaterial.projectedShadowMatrix)[0],worldSpecializedMaterial.lightProjectionUvRowV,transpose(worldSpecializedMaterial.projectedShadowMatrix)[1].xy);
    writeWorldColor(vec4(encodeWorldSurfaceColor(rain.rgb),rain.a));
    return;
}
if (materialMode == 240.0) {
    if (!gl_FrontFacing) discard;
    vec4 surface = sampleWorldMaterialTexture(baseColorTexture,vertexUv,0.0) * vertexColor;
    writeWorldColor(vec4(encodeWorldSurfaceColor(worldFogColor(surface.rgb,worldPosition)),surface.a));
    return;
}
