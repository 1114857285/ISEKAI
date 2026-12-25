// Shared by the solid/fragment producer and the camera's surviving facades.
// Keep the input atlas and PrimitiveInstanceData layouts identical in both passes.
struct Finish { float3 color; float metal; float roughness,stone,polish,density; };
struct Facing {
    float3 x; uint cell; float3 y; float pad0; float3 z; float pad1;
    float3 centre; float pad2; Finish surface;
};
struct Instance {
    float4 x,y,z,origin,normalX,normalY,normalZ,normalW;
    float4 color,material,uv,uvClamp,stain;
};

void finishCube(inout Instance o,Finish f,uint stoneFlag,uint tag,bool chip,
                float3 translation,float4 binding) {
    float3 x=o.x.xyz,y=o.y.xyz,z=o.z.xyz;
    // The inverse transposed: the box may lean (the stones on top of a mountain).
    float3 yz=cross(y,z);
    float det=dot(x,yz);
    det=1.f/(det<0?min(det,-1.e-12f):max(det,1.e-12f));
    o.normalX=float4(yz*det,0);
    o.normalY=float4(cross(z,x)*det,0);
    o.normalZ=float4(cross(x,y)*det,0);
    o.normalW=float4(0,0,0,1);
    o.color=float4(f.color,1);
    o.material=float4(f.metal,f.roughness,1,f.stone>.5f?float(stoneFlag):0.f);
    o.uv=float4(.72,.72,0,0);
    // Zero tracks standing material. 65535 is untracked spall. The spare
    // second component is always cleared before the color/velocity draw.
    o.uvClamp=float4(float(min(tag,65535u))/65535.f,0,1,1);
    o.stain=0;
    if(chip&&f.stone>2.5f){
        // A clod of soil or snow (crown_finish.hlsli, kind 7).
        o.material.w=float(stoneFlag);
        o.uv=float4(0,0,0,-39.f);
        o.stain=float4(0,0,0,1);
    }
    if(!chip){
        uint kind=f.stone>1.5f?4u:f.stone>.5f?1u:f.density<.3f?3u:
            (f.metal>.25f&&f.metal<.4f&&f.color.z>f.color.x)?2u:
            f.metal>.46f?(f.density<1.3f?6u:5u):0u;
        if(kind){
            o.material.w=float(stoneFlag);
            uint polish=uint(clamp(f.polish,0,3));
            o.uv=float4(translation,-32.f-float(kind+8u*polish));
            o.stain=binding;
        }
    }
}
