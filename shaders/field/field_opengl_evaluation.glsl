// The recovered room uses backface culling for its cutaway walls. Keep this
// source diffuse carrier local to the game; other world materials retain theirs.
if (uMaterialMode == 245.0) {
    vec4 splash=cp2077Splash(uTexture,vUv,vSourceUv1.x,vColor.rgb,vColor.a);
    FragColor=vec4(resolveWorldSceneColor(splash.rgb),splash.a);FragBlendAlpha=vec4(0.0);return;
}
if (uMaterialMode >= 241.0 && uMaterialMode <= 244.0) {
    vec4 rain=cp2077Rain(uTexture,uLightProjectionTexture,vUv,
        gl_FragCoord.xy,vColor.rgb,vSourceUv1,vSourceUv2,uMaterialRect0.xy,uMaterialTimeSec,(uMaterialMode==241.0||uMaterialMode==243.0),uMaterialRect1.x,vGenerated.xy);
    FragColor=vec4(resolveWorldSceneColor(rain.rgb),rain.a);
    FragBlendAlpha=vec4(0.0);
    return;
}
if (uMaterialMode == 240.0) {
    if (!gl_FrontFacing) discard;
    vec2 uv = vec2(applyWrap(vUv.x,uWrapS),applyWrap(vUv.y,uWrapT));
    vec4 surface = sampleTextureWithWrap(uTexture,uv,dFdx(uv),dFdy(uv)) * vColor * uVertexColorMul;
    FragColor = vec4(resolveWorldSceneColor(surface.rgb),surface.a);
    FragBlendAlpha = vec4(0.0);
    return;
}
