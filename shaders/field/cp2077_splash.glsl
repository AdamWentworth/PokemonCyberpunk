// blackbodyradiation PS 076d412e7f77cf9b, specialized to the splash instance.
// Temperature/ScatterAmount/SoftAlpha/NoAlphaOnTexture/EnableRowAnimation=0;
// both smoke colors are equal, mask is white, exponents and AdditiveAlphaBlend=1.
vec4 cp2077Splash(sampler2D atlas,vec2 uv,float frame,vec3 lighting,float particleAlpha) {
    float first=2.0+frame,second=3.0+frame;
    vec2 a=vec2((floor(first)+uv.x)*0.5,(uv.y-floor(first*0.5))*0.5);
    vec2 b=vec2((floor(second)+uv.x)*0.5,(uv.y-floor(second*0.5))*0.5);
    float coverage=mix(texture(atlas,a).a,texture(atlas,b).a,fract(second));
    float alpha=clamp(coverage*particleAlpha*0.600000024,0.0,1.0)-0.001;
    if(alpha<0.0) discard;
    return vec4(lighting,clamp(alpha,0.0,1.0));
}
