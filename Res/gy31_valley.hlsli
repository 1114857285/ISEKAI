// The same tyre ruts, earth and trampled grass as GY31/Dawn.hlsl. Coordinates
// are local to the original field so a moving camera never drags the markings.
float Gy31Hash(float2 p) {
    float3 s=frac(p.xyx*float3(.1031,.103,.0973));
    s+=dot(s,s.yzx+33.33);
    return frac((s.x+s.y)*s.z);
}
float Gy31Noise(float2 p) {
    float2 b=floor(p), a=frac(p);
    a=a*a*(3-2*a);
    return lerp(lerp(Gy31Hash(b),Gy31Hash(b+float2(1,0)),a.x),
        lerp(Gy31Hash(b+float2(0,1)),Gy31Hash(b+1),a.x),a.y);
}
float3 Gy31Soil(float2 p, float march) {
    // Wind-worn ochre turf interrupted by strips of churned mud.
    float2 q=p+float2(1,2)*Gy31Noise(p*.22);
    float grain=Gy31Noise(q*7.14)*.19+Gy31Noise(q*2.62)*.31+.5*Gy31Noise(q*.48);
    float r=abs(q.x+5.7*sin(q.y*.025));
    float turnpike=1-smoothstep(2,6,r+grain);
    float crossroad=1-smoothstep(4,19,abs(p.y+.7*p.x*.18)+Gy31Noise(q*.17)*4);
    float rut=1-smoothstep(.09,.32,abs(r-1.03));
    float turf=Gy31Noise(p*.065)*.68+Gy31Noise(p*.17)*.32;
    float3 grass=lerp(float3(.058,.077,.067),float3(.282,.177,.067),turf);
    float3 earth=lerp(float3(.064,.039,.041),float3(.273,.155,.094),grain);
    float3 c=lerp(grass,earth,saturate(turnpike+crossroad*.65+grain-.64));
    float tracks=smoothstep(.34,.96,Gy31Noise(float2(p.x*1.43,p.y*.072)))*.3;
    c*=.77+grain*.36+.24*Gy31Noise(q*19)*(1-smoothstep(13,65,march));
    return c*(1-.34*rut-tracks);
}
float3 Gy31Banner(float2 uv, float3 fabric) {
    float2 q=abs(uv-float2(.5,.44));
    float gold=step(abs(q.x+.63*q.y-.31),.033)+step(abs(q.x+.93*q.y-.16),.017);
    float star=1-smoothstep(.062,.072,min(q.x,q.y)*4.9+max(q.x,q.y)*.47);
    float trim=1-smoothstep(.012,.022,min(abs(q.x-.395),abs(uv.y-.91)));
    return lerp(fabric,float3(.96,.59,.21),saturate(gold+star+trim));
}
