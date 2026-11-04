// Game bindings for the engine leaf response and prepared source material maps.
// LOD pairs use complementary masks, including the directional-shadow pass.
bool foliageDiscard(vec2 pixel,float coverage,float incoming) {
    float noise=fract(52.9829189*fract(dot(floor(pixel),vec2(0.06711056,0.00583715))));
    return incoming>0.5 ? noise<1.0-coverage : noise>=coverage;
}
vec3 foliageLight(vec3 albedo,vec3 normal,vec4 tangent,vec3 normalTexel,
                  vec2 surface,vec3 position,vec3 camera,bool frontFace) {
    vec3 view=normalize(camera-position);
    vec3 n=worldFoliageNormal(normal,tangent,normalTexel,frontFace);
    float roughness=environmentMaterialRoughness(surface.y);
#ifdef PHLOSION_WORLD_SURFACE_CAPTURE
    WorldSurfaceMaterial record;
    record.albedo=clamp(albedo,0.0,1.0);record.normal=n;
    record.orm=vec4(1.0,roughness,0.0,1.0);
    record.metallic=0.0;record.roughness=roughness;
    record.occlusion=1.0;record.dielectricSpecular=0.04;
    storeWorldForwardSurface(record,vec3(0.0,0.0,0.0));
    return vec3(0.0,0.0,0.0);
#endif
    FiniteLightResponse direct=worldFoliageDirectional(n,view,environmentLightDirection(),
        environmentMoonIsPrimary()?ENV_CELESTIAL.y:ENV_CELESTIAL.x,albedo,roughness,clamp(surface.x,0.0,1.0));
    vec4 contact=worldContactVisibility(position,n,camera);
    float visibility=worldContactDiffuseVisibility(contact,n,view);
    vec4 contactResponse=worldContactResponse(visibility,worldContactSpecularVisibility(contact,n,view,roughness),surface.x);
    // Legacy diagnostic views retain their old ambient treatment.
    float diffuseVisibility=worldContactPrepared()?contactResponse.x:1.0;
    vec3 directContact=environmentDiffuseOcclusion(contactResponse.z,albedo);
    vec3 ambient=worldIndirectEnabled()?worldIndirectAmbient(position,n):ENV_AMBIENT.rgb*(0.65+0.35*max(n.y,0.0));
    vec3 color=albedo*ambient*environmentDiffuseOcclusion(diffuseVisibility,albedo);
    color+=(direct.diffuse*directContact+direct.specular*contactResponse.w)*environmentLightRadiance();
    color+=environmentLocalPbr(position,n,view,albedo,vec3(0.04,0.04,0.04),roughness,0.0,diffuseVisibility,directContact,contactResponse.w);
    if(ENV_SUN.w>0.5) {
        // Reflect the prepared screen/probe radiance with the evaluated leaf
        // normal and roughness. Keep leaf transmission out of the grazing lobe.
        vec4 coefficients=mix(vec4(1.0,1.0,0.0,0.0),ENV_REFLECTION_RESPONSE,
            clamp(ENV_REFLECTION_RESPONSE_PARAMS.x*visibility,0.0,1.0));
        vec2 dfg=environmentReflectionDfg(abs(dot(n,view)),roughness);
        float grazing=clamp(50.0*(albedo.r+albedo.g+albedo.b),0.0,1.0);
        grazing*=clamp(1.0-clamp(surface.x,0.0,1.0)*(10.0-coefficients.y),0.0,1.0);
        float responseScale=clamp(0.04*dfg.x*coefficients.x+
            grazing*dfg.y*(coefficients.y+coefficients.w)+coefficients.z,0.0,1.0);
        vec3 response=vec3(responseScale,responseScale,responseScale);
        vec3 reflected=worldPreparedReflectionRadiance(ENV_AMBIENT.rgb*0.5,position,n,view,roughness);
        color+=reflected*response*contactResponse.y;
    }
    return environmentHaze(color,position,camera);
}
