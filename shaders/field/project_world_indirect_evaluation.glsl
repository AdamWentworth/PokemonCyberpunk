if (materialMode == 245.0) {
    vec4 splash=cp2077Splash(baseColorTextures[nonuniformEXT(materialIndex)],vertexUv,vertexSourceUv1.x,vertexColor.rgb,vertexColor.a);
    writeWorldColor(vec4(encodeWorldSurfaceColor(worldFogColor(splash.rgb,worldPosition)),splash.a));return;
}
if (materialMode == 240.0) {
    if (!gl_FrontFacing) discard;
    vec4 surface = sampleWorldMaterialTexture(
        baseColorTextures[nonuniformEXT(materialIndex)],vertexUv,0.0) * vertexColor;
    writeWorldColor(vec4(encodeWorldSurfaceColor(worldFogColor(surface.rgb,worldPosition)),surface.a));
    return;
}
