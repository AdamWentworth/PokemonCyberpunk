// The recovered room uses backface culling for its cutaway walls. Keep this
// source diffuse carrier local to the game; other world materials retain theirs.
if (uMaterialMode == 240.0) {
    if (!gl_FrontFacing) discard;
    vec2 uv = vec2(applyWrap(vUv.x,uWrapS),applyWrap(vUv.y,uWrapT));
    vec4 surface = sampleTextureWithWrap(uTexture,uv,dFdx(uv),dFdy(uv)) * vColor * uVertexColorMul;
    FragColor = vec4(resolveWorldSceneColor(surface.rgb),surface.a);
    FragBlendAlpha = vec4(0.0);
    return;
}
