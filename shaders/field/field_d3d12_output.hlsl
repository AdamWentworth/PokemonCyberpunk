  if (uMaterialMode == 240.0f) {
    outSrgb = resolveWorldSceneColor(saturate(tex.rgb) *
        saturate(i.col.rgb * float3(uVertexColorMulR,uVertexColorMulG,uVertexColorMulB)));
  }
