if (materialMode == 240.0) {
    if (!gl_FrontFacing) discard;
    vec4 surface = sampleWorldMaterialTexture(
        baseColorTextures[nonuniformEXT(materialIndex)],vertexUv,0.0) * vertexColor;
    writeWorldColor(vec4(encodeWorldSurfaceColor(surface.rgb),surface.a));
    return;
}
