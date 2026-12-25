// Analytic optical volume in view metres (+Z forward). Independent of
// projectile type, viewport resolution, ramp duration and scene colours.
cbuffer OpticalVolume : register(b0) {
    float3 centre; float radius;
    float3 axis; float axialRadius;
    float2 projection; float halfLength; float strength;
    float bandWidth;
};
struct Raster { float4 pos:SV_POSITION; float2 film:TEXCOORD0; };
Raster FieldVS(uint vertex:SV_VertexID){
    // Project a conservative bounding box, including off-centre fields
    // and the case where only the swept tail remains in the frustum.
    float3 bounds=sqrt(max(0,radius*radius+(axialRadius*axialRadius-radius*radius)*axis*axis))
                 +abs(axis)*halfLength;
    float z0=max(.01,centre.z-bounds.z),z1=max(.01,centre.z+bounds.z);
    float2 a=projection*(centre.xy-bounds.xy),b=projection*(centre.xy+bounds.xy);
    float2 lo=max(-1,min(a/z0,a/z1)),hi=min(1,max(b/z0,b/z1));
    float2 uv=float2(vertex==1||vertex==4||vertex==5,vertex==2||vertex==3||vertex==5);
    float2 ndc=lerp(lo,hi,uv);
    if(any(lo>=hi)||centre.z+bounds.z<=0)ndc=2;
    Raster o;
    o.pos=float4(ndc,0,1);
    o.film=ndc/projection;
    return o;
}
float3 metric(float3 p){
    return p+axis*(dot(p,axis)*(radius/axialRadius-1));
}
float4 FieldPS(Raster f):SV_Target {
    // Closest point on a finite segment to this view ray. With length
    // zero this also covers both a round orb and an oblique contact lens.
    float3 ray=float3(f.film,1);
    float rr=dot(ray,ray),ra=dot(ray,axis);
    float along=(dot(centre,ray)*ra-dot(centre,axis)*rr)/max(.00001,rr-ra*ra);
    float3 c=centre+axis*clamp(along,-halfLength,halfLength);
    float3 r=metric(ray);
    float inv=rcp(dot(r,r));
    float z=dot(r,metric(c))*inv;
    float3 delta=metric(ray*z-c);
    float d2=dot(delta,delta);
    if(d2>=radius*radius||z<=0)return 0;
    float entry=z-sqrt(max(0,(radius*radius-d2)*inv));
    // A compression band and its rarefaction have opposite optical power.
    // The centre, far exterior and a camera inside the pulse stay legible.
    float rho=sqrt(d2)/radius;
    float u=(1-rho)/bandWidth;
    float first=saturate(1-abs(u-.59)*1.72);
    float second=saturate(1-abs(u-1.60)*1.21);
    float profile=first*first*(3-2*first)-.61*second*second*(3-2*second);
    float3 normal=metric(delta);
    float2 dir=normal.xy*rsqrt(max(.00001,dot(normal.xy,normal.xy)));
    float gain=strength*profile*smoothstep(.11,.46,rho)*smoothstep(.1,max(.6,radius*.24),entry);
    float2 shift=dir*float2(1,-1)*projection*.5*min(.63,radius/max(z,.1))*gain;
    // Premultiplied entry depth for depth testing at full resolution.
    float weight=abs(gain);
    return float4(shift,max(0,entry)*weight,weight);
}
