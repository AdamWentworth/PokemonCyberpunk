  float4 rain=cp2077Rain(i);
  return float4(resolveWorldSceneColor(rain.rgb),rain.a);
