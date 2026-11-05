// Source-derived wind, included inside the vertex entry point.
#define FOL_SAMPLE(result,coord) { vec2 noisePoint=fract(coord)*512.0-0.5; ivec2 cell=ivec2(floor(noisePoint)); ivec2 a=(cell+ivec2(512,512))%ivec2(512,512); ivec2 b=(a+ivec2(1,1))%ivec2(512,512); vec2 f=fract(noisePoint); result=mix(mix(FOL_FETCH(a),FOL_FETCH(ivec2(b.x,a.y)),f.x),mix(FOL_FETCH(ivec2(a.x,b.y)),FOL_FETCH(b),f.x),f.y); }
    vec3 p=rest,direction=s[0].xyz;float inv=s[1].x;
    vec4 sharedNoise; FOL_SAMPLE(sharedNoise,s[4].xy+seed)
    if(s[12].w>0.0) {
        float h=max(inv*p.z,0.0);h=(h*h+h)*0.5;
        vec2 uv=s[6].xy+seed+s[6].w*extra2.xy;uv.x+=(1.0/inv)*s[7].z*h;
        vec4 branch; FOL_SAMPLE(branch,uv)
        float amount=h/inv*(s[7].x+s[5].x+(sharedNoise.x-0.5)*s[5].y+(branch.x-0.5)*s[7].y);
        p+=amount*direction;p.z-=amount*0.87;
 normal=normalize(normal-vec3(direction.xy*amount,0.0));
    } else {
    float h=max(p.z-(1.0/inv)*s[4].w,0.0)*inv;
    float angle=((s[5].z*2.0)*(sharedNoise.w-0.5)-s[5].z)*h;
    float bend=h*h*(0.5/inv)*((sharedNoise.x-0.5)*s[5].y+s[5].x);
    float phase=fract(float(int(seed.x*131072.0))*0.005915374960750341);
    float side=s[5].y*0.5*h*h*(0.5/inv)*sin((phase+s[5].w)*7.0);
    float x=p.x-side*direction.y+bend*direction.x,y=p.y+side*direction.x+bend*direction.y;
    p.x=x*cos(angle)+y*sin(angle);p.y=y*cos(angle)-x*sin(angle);p.z-=bend*0.25;
    if(!folBillboard) {
    float wave=sin(rest.z*6.28*inv);
    vec4 ripple; FOL_SAMPLE(ripple,s[8].xy+seed+p.xy*s[8].w)
    float rippleAmount=s[9].y*extra2.w*s[1].z*(ripple.y+0.5);
    p+=rippleAmount*(tangent+s[9].x*direction);
 // Captured shrubs shimmer the tangent; grass above bends the normal.
 tangent=normalize(tangent+vec3(direction.xy*(s[11].w*rippleAmount),0.0));
    vec3 branchDirection=normalize(extra2.xyz);
    float alignment=abs(dot(branchDirection,direction));
    float stiffness=1.0+(alignment*s[10].w-1.0)*(1.0-s[2].w);
    vec2 uv=s[6].xy+seed+s[6].w*extra1.xy;uv.x+=wave*s[7].z;
    vec4 branch; FOL_SAMPLE(branch,uv)
    vec3 adjusted=direction;float factor=alignment*s[2].w;
    adjusted.xy-=factor*direction.xy;adjusted.z+=factor*(s[3].w-direction.z);
    adjusted=normalize(adjusted);
    float amount=extra1.w*s[1].y*stiffness*(branch.y*s[7].y+s[7].x);
    p+=amount*adjusted;
    p+=cross(cross(branchDirection,adjusted),adjusted)*(amount*0.57);
    }
}
#undef FOL_SAMPLE
