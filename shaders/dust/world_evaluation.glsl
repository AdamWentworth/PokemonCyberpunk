vec4 dust=weatherParticleColor(vertexUv,vertexSourceUv1.x,vertexColor.a,vertexSourceUv1.y,
    gl_FragCoord.z,gl_FragCoord.xy,vertexSourceUv2,worldPosition,worldSpecializedMaterial.rect0,
    worldSpecializedMaterial.rect1,worldSpecializedMaterial.flipbook0,worldSpecializedMaterial.flipbook1,
    worldSpecializedMaterial.lightProjectionUvRowU,worldSpecializedMaterial.lightProjectionUvRowV,worldSpecializedMaterial.timingFlagsAtlas.x);
writeWorldColor(vec4(encodeWorldSurfaceColor(dust.rgb),dust.a));return;
