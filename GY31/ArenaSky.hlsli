// Sample our opening's SkyPS once into the scene's cubemap. The sky and
// environment reflections then reference the same capture for the whole round.
#include "../Res/gy31_valley.hlsli"
struct PSInput { float4 position:SV_POSITION; float4 texcoord:TEXCOORD0; float4 normal:NORMAL; };
float cloudLayers(float2 p) {
    float v=0, s=.53;
    [unroll] for(int k=0;k<5;k++) {
        v+=s*Gy31Noise(p);
        p=float2(1.7*p.x+1.24*p.y,1.7*p.y-1.24*p.x)+5.6; s*=.5;
    }
    return v;
}
float4 main(PSInput input):SV_Target {
    float3 d=normalize(input.texcoord.xyz),sun=normalize(SUN_DIRECTION);
    float towards=saturate(dot(d,sun)),rad=length(d-sun);
    float h=saturate(d.y*.96);
    float3 farColor=lerp(float3(.98,.45,.33),float3(2.05,1.01,.47),pow(towards,5));
    float3 c=lerp(farColor,float3(.30,.225,.42),smoothstep(-.08,.37,h));
    c=lerp(c,float3(.025,.069,.177),smoothstep(.19,.67,h));
    c+=float3(1.4,.55,.11)*pow(towards,67);
    float2 p=d.xz/(.17+abs(d.y))*float2(1.8,3.1);
    float n=cloudLayers(p+.35*cloudLayers(p*1.6));
    float clouds=smoothstep(.422,.65,n)*smoothstep(.035,.23,d.y);
    float3 lining=lerp(float3(1.3,.61,.363),float3(.30,.19,.32),smoothstep(.48,.7,n));
    c=lerp(c,lining*(.56+pow(towards,12)),clouds*.78);
    c+=(1-.74*clouds)*float3(1,.64,.245)*(3.7*exp(-rad*15)+8*(1-smoothstep(.033,.0345,rad)));
#ifdef BLUE_HOUR
    float2 cell=d.xz*122/(abs(d.y)+.2);
    float stars=(1-smoothstep(.02,.18,length(frac(cell)-.5)))*step(.935,Gy31Hash(floor(cell)));
    c=c*float3(.096,.164,.32)+float3(.004,.008,.047)+stars*.73*smoothstep(.04,.35,d.y);
#endif
    // Ground-side bounce, not a second solar image beneath the horizon.
    return float4(lerp(float3(.087,.064,.057),c,smoothstep(-.18,.0,d.y)),1);
}
