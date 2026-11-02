#ifndef FIXTURE_GLOBAL
#define FIXTURE_GLOBAL
#endif
FIXTURE_GLOBAL uint fixtureIndex;
float fixtureData(int i){
    if(i<2048)return .5;
    if(i==2048||i==2049)return -10.0;
    if(i==2050)return 20.0/32.0;
    if(i==2052||i==2053)return -100.0;
    if(i==2054)return 200.0/32.0;
    if(i==2058)return 2.0;
    if(i==2059)return .8;
    if(i==2060)return .18;
    if(i==2061)return .05;
    if(i==2062)return 7.125;
    if(i==2063||i==2070||i==2071)return 1.0;
    if(i==2068)return -.7+.01*float(fixtureIndex);
    if(i==2069)return .55;
    if(i==2072)return 32.0;
    return 0.0;
}
#define CP_MODE ((fixtureIndex&1u)==0u?243.0:244.0)
#define CP_ANCHOR vec3(.2*float(fixtureIndex)+1.0,.13*float(fixtureIndex)-2.0,.4)
#define CP_POSITION (CP_ANCHOR+vec3(.12,.07,-.04))
#define CP_OPACITY .75
#define CP_GROUP float(fixtureIndex*17u+3u)
#define CP_DATA(i) fixtureData(i)
#define CP_TEXEL(p) (vec4(0,0,0,62)/255.0)
#define CP_RAINMAP(p) .5
#define CP_PROJECT(p) vec4(p,abs(p.z)+3.0)
#define CP_OUTPUT a=vec4(rainWorld,rainScalar);b=vec4(rainCover,rainClip.w,rainQ,rainPhase);
void computeFixture(uint i,out vec4 a,out vec4 b){
    fixtureIndex=i;a=vec4(0,0,0,0);b=a;
    // PRODUCTION_MOTION
}
