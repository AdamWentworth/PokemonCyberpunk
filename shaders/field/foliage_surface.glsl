// Game bindings for the engine leaf response and prepared source material maps.
// LOD pairs use complementary masks, including the directional-shadow pass.
bool foliageDiscard(vec2 pixel,float coverage,float timing) {
    float frame=floor(timing*.5),incoming=fract(timing*.5)*2.0;
    float noise=worldFoliageNoise(floor(pixel),frame);
    return incoming>.5?noise<1.0-coverage:noise>=coverage;
}
bool foliageAlphaDiscard(float alpha,vec2 pixel,vec2 dx,vec2 dy,vec2 size,
        float timing,vec2 billboard,vec4 profile0,vec4 profile1) {
    if(billboard.x<0.0)return true;
    if(billboard.y>0.0)
        return worldFoliageBillboardAlpha(alpha,billboard.x,pixel)<profile1.x;
    return alpha<worldFoliageCutoff(dx*size,dy*size,1.0+log2(max(size.x,size.y)),
        profile0.x,profile0.y,pixel,floor(timing*.5));
}
vec3 foliageLight(vec3 albedo,vec3 normal,vec4 tangent,vec3 normalTexel,
                  vec2 surface,vec3 position,vec3 camera,bool frontFace,vec3 tint,vec3 ao,
                  vec4 profile0,vec4 profile1,vec2 terrain,float blendHeight,float maximumDistance,bool billboard) {
    // The main view already evaluated tint, normal, terrain blending and roughness.
    // Reject hidden fragments before those lookups; other views evaluate normally.
    WorldSurfaceMaterial visibleSurface;vec3 storedEmission;
    bool prepared=worldStoredSurface(position,visibleSurface,storedEmission);
    vec3 view=normalize(camera-position);
    vec3 n;float roughness;
    if(prepared) {
        albedo=visibleSurface.albedo;n=visibleSurface.normal;
        roughness=visibleSurface.roughness;
        if(blendHeight>0.0 && worldTerrainMaterialAvailable(position))
            surface.x=worldFoliageTerrainTransmission(surface.x,worldTerrainProperties(position).y,terrain.x,blendHeight);
    } else {
        n=worldFoliageNormal(normal,tangent,normalTexel,frontFace||profile1.w<.5||billboard);
        albedo=worldFoliageTint(albedo,tint,surface.x,profile0.zw);
        if(blendHeight>0.0) {
            vec4 normalHeight;vec4 ground=worldTerrainMaterial(position,normalHeight);
            if(ground.w>.5)worldFoliageTerrainBlend(albedo,n,surface.x,ground.rgb,normalHeight.xyz,
                worldTerrainProperties(position).y,terrain.x,blendHeight,terrain.y,maximumDistance);
        }
        albedo*=ao;
        if(billboard)surface.y+=profile1.y;
        roughness=environmentMaterialRoughness(surface.y);
    }
#ifdef PHLOSION_WORLD_SURFACE_CAPTURE
    WorldSurfaceMaterial record;
    record.albedo=clamp(albedo,0.0,1.0);record.normal=n;
    record.orm=vec4(1.0,roughness,0.0,1.0);
    record.metallic=0.0;record.roughness=roughness;
    record.occlusion=1.0;record.dielectricSpecular=0.04;
    storeWorldFoliageSurface(record,surface.x,ENV_REFLECTION_RESPONSE_PARAMS.x);
    return vec3(0.0,0.0,0.0);
#endif
    vec3 color=worldLightFoliageSurface(albedo,n,view,surface.x,roughness,position,camera,ENV_REFLECTION_RESPONSE_PARAMS.x);
    return CLUSTER_FORWARD_FALLBACK?environmentHaze(color,position,camera):
        environmentPreparedHaze(color,position,camera);
}
