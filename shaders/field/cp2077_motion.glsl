// Shared motion from VS 8167ca6015874cb3; v4 adds live 24280be8fba9521e group variation.
// Included inside main; CP_* bindings are supplied by game composition.
if (CP_MODE == 243.0 || CP_MODE == 244.0) {
    bool rainNear = CP_MODE == 243.0;
    bool rainRetail = CP_DATA(2063)>0.5;
    precise float rainQ = 0.0;
    // Nonzero group payload marks v4. Output bindings carry q as two small
    // integer halves so pixel shaders recover its exact binary32 value.
    float rainQPayload = rainRetail ? CP_GROUP+1.0 : 0.0;
    if(rainRetail) {
        precise float rainA = fract(CP_GROUP*0.1031);
        precise float rainB = rainA*(rainA+33.33);
        precise float rainSquared = rainB*rainB;
        rainQ = fract(2.0*rainSquared);
    }
    precise vec3 rainAnchor = CP_ANCHOR;
    precise vec3 rainCamera = vec3(CP_DATA(2056),CP_DATA(2057),CP_DATA(2058));
    precise vec2 rainWind = vec2(CP_DATA(2060),CP_DATA(2061));
    precise float rainTime = CP_DATA(2062);
    // Current velocity and simulation-owned integrated wind are independent.
    // Standalone historical fixtures may omit the integrated producer.
    precise vec2 rainIntegratedWind = rainWind*rainTime;
    if(rainRetail && CP_DATA(2070)>0.5) rainIntegratedWind=vec2(CP_DATA(2068),CP_DATA(2069));
    float rainIntensity = CP_DATA(2059);
    float rainSpeed = rainNear ? 1.0 : 0.100000001;
    float rainScale = rainNear ? 0.209999993 : 6.64383602;
    float rainWindStrength = rainNear ? 0.00100000005 : 0.0;
    float rainWindSkew = rainNear ? 0.200000003 : 0.119999997;
    float rainWindMovement = rainNear ? 0.75 : 0.100000001;
    float rainHeight = rainNear ? 2.0 : 15.0;
    float rainDistance = rainNear ? 5.0 : 30.0;
    float rainRadius = rainNear ? 3.0 : 35.0;

    // Original LOD3 blue floats, stored losslessly as four linear bytes.
    precise vec2 rainPixel = fract(rainAnchor.xy + rainTime*0.1*rainWind)*64.0-0.5;
    ivec2 rainBase = ivec2(floor(rainPixel));
    precise vec2 rainFraction = rainPixel-vec2(rainBase);
    float rainNoise[4];
    for(int k=0;k<4;++k) {
        ivec2 at = (rainBase+ivec2(k&1,k>>1))&ivec2(63);
        uvec4 b = uvec4(round(CP_TEXEL(at)*255.0));
        rainNoise[k] = uintBitsToFloat(b.x|(b.y<<8)|(b.z<<16)|(b.w<<24));
    }
    precise float rainNoise0 = rainNoise[0]*(1.0-rainFraction.x)+rainNoise[1]*rainFraction.x;
    precise float rainNoise1 = rainNoise[2]*(1.0-rainFraction.x)+rainNoise[3]*rainFraction.x;
    precise float rainBlue = rainNoise0*(1.0-rainFraction.y)+rainNoise1*rainFraction.y;
    rainAnchor.xy += rainWind*100.0*rainBlue*rainWindStrength;
    precise vec2 rainHashXY = fract(rainAnchor.xy*0.1031);
    precise float rainD = rainHashXY.x*(rainHashXY.y+33.33)+rainHashXY.y*(rainHashXY.x+33.33)+rainHashXY.x*(rainHashXY.x+33.33);
    precise float rainHash = fract((rainHashXY.x+rainHashXY.y+2.0*rainD)*(rainHashXY.x+rainD));
    precise float rainPhase = fract(rainTime*2.0*(0.3+0.7*rainHash)*rainSpeed-rainHash);
    precise float rainZ = rainAnchor.z+(rainHeight-rainPhase)*rainDistance;
    precise float rainWrapZ = (rainCamera.z-rainZ-0.5*rainDistance+rainHeight)/rainDistance;
    float rainFloorZ = floor(rainWrapZ),rainPartZ = rainWrapZ-rainFloorZ;
    // DXIL Round_ne, including negative ties.
    rainWrapZ = rainFloorZ+((rainPartZ>0.5 || (rainPartZ==0.5 && fract(rainFloorZ*0.5)!=0.0))?1.0:0.0);
    rainZ += rainDistance*rainWrapZ;
    precise float rainUpper = 1.0-(clamp(rainZ,rainCamera.z,rainCamera.z+rainHeight)-rainCamera.z)/rainHeight;
    precise float rainLower = 1.0-(clamp(rainZ,rainCamera.z-rainDistance+rainHeight,rainCamera.z)-rainCamera.z)/(rainDistance-rainHeight);
    precise vec2 rainSkew = rainWind*(-10.0*rainWindSkew);
    precise vec2 rainShift = rainSkew*(rainHeight*rainUpper+(rainDistance-rainHeight)*rainLower)-100.0*rainIntegratedWind*rainWindMovement;
    precise vec2 rainXY = rainAnchor.xy-rainShift;
    for(int axis=0;axis<2;++axis) {
        precise float r = (rainCamera[axis]-rainXY[axis])/(2.0*rainRadius);
        float lo=floor(r),part=r-lo;
        r=lo+((part>0.5 || (part==0.5 && fract(lo*0.5)!=0.0))?1.0:0.0);
        rainXY[axis] += 2.0*rainRadius*r;
    }
    precise float rainHorizontal = length(rainXY-rainCamera.xy);
    precise float rainSize = 1.0+(clamp(rainHorizontal,1.0,rainRadius)-1.0)*2.5/(rainRadius-1.0);
    precise vec3 rainUp = normalize(vec3(rainSkew*rainHeight,rainHeight));
    precise vec3 rainDelta = vec3(rainXY,rainZ)-rainCamera;
    precise vec3 rainView = dot(rainDelta,rainDelta)>1.e-12?normalize(rainDelta):vec3(0,1,0);
    precise vec3 rainSide = cross(rainView,rainUp);
    rainSide = dot(rainSide,rainSide)>1.e-12?normalize(rainSide):vec3(1,0,0);
    precise vec3 rainFront = normalize(cross(rainSide,rainUp));
    precise vec3 rainShape = CP_POSITION-rainAnchor;
    if(rainNear) rainShape *= vec3(0.3,0.3,2.4)*rainSize;
    rainShape = (rainFront*rainShape.x+rainSide*rainShape.y+rainUp*rainShape.z)*(rainNear?0.007:0.015)*rainScale;
    precise vec3 rainSourcePosition = vec3(rainXY,rainZ)+rainShape;
    precise vec3 rainWorld = vec3(rainSourcePosition.x,rainSourcePosition.z,-rainSourcePosition.y);
    vec4 rainClip = CP_PROJECT(rainWorld);
    float rainCover = clamp((max(0.0,rainWorld.y-1.0)-0.5)*0.5,0.0,1.0);
    bool rainGpuMap=CP_DATA(2071)>0.5;
    float rainMapSize=rainGpuMap?CP_DATA(2072):32.0;
    for(int layer=0;layer<2;++layer) {
        vec2 origin=vec2(CP_DATA(2048+layer*4),CP_DATA(2049+layer*4));
        float stepSize=CP_DATA(2050+layer*4);
        precise vec2 uv=(rainWorld.xz-origin)/(rainMapSize*stepSize);
        if(uv.x<=0.0 || uv.y<=0.0 || uv.x>=1.0 || uv.y>=1.0) continue;
        precise vec2 pixel=uv*rainMapSize-0.5;
        ivec2 base=ivec2(floor(pixel));
        precise vec2 f=pixel-vec2(base);
        float h[4];
        for(int k=0;k<4;++k) {
            ivec2 at=clamp(base+ivec2(k&1,k>>1),ivec2(0),ivec2(int(rainMapSize)-1,int(rainMapSize)-1));
            if(rainGpuMap) {
                float depth=CP_RAINMAP(ivec2(at.x,at.y+layer*int(rainMapSize)));
                h[k]=floor(depth*65535.0+0.5)/65535.0;
            } else h[k]=CP_DATA(layer*1024+at.y*32+at.x);
        }
        precise float h0=h[0]*(1.0-f.x)+h[1]*f.x;
        precise float h1=h[2]*(1.0-f.x)+h[3]*f.x;
        precise float encoded=h0*(1.0-f.y)+h1*f.y;
        precise float roof=(1.0-encoded)*16000.0-8000.0;
        rainCover=clamp((max(0.0,rainWorld.y-roof)-0.5)*0.5,0.0,1.0);
        break;
    }
    precise float rainOpacity=CP_OPACITY;
    if(rainRetail && rainNear) rainOpacity=0.6+0.4*rainQ;
    float rainScalar=clamp((rainClip.w-(rainNear?0.01:2.5))*(rainNear?0.40160644:0.03076923),0.0,1.0)*rainIntensity*rainOpacity;
    if(!rainNear) rainScalar*=clamp((rainZ-(rainCamera.z-3.0+rainHeight))/(3.0-rainHeight),0.0,1.0);
    rainScalar=clamp(rainScalar,0.0,1.0);
    vec3 rainLight=vec3(CP_DATA(2064),CP_DATA(2065),CP_DATA(2066));
    CP_OUTPUT
    return;
}
