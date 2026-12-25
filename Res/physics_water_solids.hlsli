// AI_NAV_WATER_BODY. Solids that move in the water (GpuFlip::Body): a count,
// then 80 bytes each. Shared by the particles and the waves on the surface.
struct Solid {float3 c;uint kind;float3 half;float edge;float4 turn;float3 v;float grip;float3 spin;float swell;};
uint solidCount(){return min(8u,solids.Load(0));}
Solid solidAt(uint k){
    uint a=16u+80u*k;
    uint4 r0=solids.Load4(a),r1=solids.Load4(a+16u),r2=solids.Load4(a+32u),r3=solids.Load4(a+48u),r4=solids.Load4(a+64u);
    Solid b;
    b.c=asfloat(r0.xyz);b.kind=r0.w;b.half=asfloat(r1.xyz);b.edge=asfloat(r1.w);b.turn=asfloat(r2);
    b.v=asfloat(r3.xyz);b.grip=asfloat(r3.w);b.spin=asfloat(r4.xyz);b.swell=asfloat(r4.w);
    return b;
}
float3 turned(float4 q,float3 v){float3 t=2*cross(q.xyz,v);return v+q.w*t+cross(q.xyz,t);}
// AI_NAV_CROWN_FIELDS. Behind the solids of the same slice: the force fields
// (PhysicsForceField.h, at most four), 64 bytes each as the rigid solver has them.
struct Push {float3 c;float radius;float3 way;float strength;float3 drift;float most;uint kind;};
uint fieldCount(){return min(4u,solids.Load(4));}
Push fieldAt(uint k){
    uint a=704u+64u*k;
    float4 f0=asfloat(solids.Load4(a)),f1=asfloat(solids.Load4(a+16u)),f2=asfloat(solids.Load4(a+32u));
    Push f;f.c=f0.xyz;f.radius=f0.w;f.way=f1.xyz;f.strength=f1.w;f.drift=f2.xyz;f.most=f2.w;f.kind=solids.Load(a+48u);
    return f;
}
