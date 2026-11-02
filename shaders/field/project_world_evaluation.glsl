if (materialMode == 245.0) {
    vec3 splashLight=vertexColor.rgb;
    if(min(vertexSourceUv2.x,vertexSourceUv2.y)>0.0)splashLight*=mix(textureLod(emissiveTexture,vertexSourceUv2,0.0).rgb*64.0,vec3(1.0),.25);
    vec4 splash=cp2077Splash(baseColorTexture,vertexUv,vertexSourceUv1.x,splashLight,vertexColor.a);
    vec4 fog=worldFogAt(worldPosition);
    float opacity=clamp(1.0-fog.a,0.0,1.0);
    float fogBlend=mix(1.0,clamp(dot(splash.rgb,vec3(1.0/3.0))/max(fog.a,1e-8),0.0,1.0),opacity);
    vec3 premultiplied=mix(splash.rgb,fog.rgb+fog.a*splash.rgb,fogBlend)*splash.a;
    writeWorldColor(vec4(encodeWorldSurfaceColor(premultiplied),fogBlend*splash.a));return;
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
    if(min(vertexSourceUv2.x,vertexSourceUv2.y)>0.0)surface.rgb*=mix(textureLod(emissiveTexture,vertexSourceUv2,0.0).rgb*64.0,vec3(1.0),.25);
    writeWorldColor(vec4(encodeWorldSurfaceColor(worldFogColor(surface.rgb,worldPosition)),surface.a));
    return;
}
