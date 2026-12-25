#ifndef ISEKAI_GLTF_SURFACE_VERTEX_HLSLI
#define ISEKAI_GLTF_SURFACE_VERTEX_HLSLI

struct VertexOutput {
    float4 position:SV_POSITION;
    float4 texcoord:TEXCOORD0;
    float4 normal:NORMAL;
    float4 positionWS:TEXCOORD1;
    float3 tangent:TEXCOORD2;
    float3 binormal:TEXCOORD3;
    nointerpolation float3 instanceTint:TEXCOORD4;
};

VertexOutput MakeGltfSurfaceVertex(float4 position,float3 normal,float3 tangent,float handedness,float4 uv,
    float4x4 model,float4x4 inverseTranspose,float4x4 view,float4x4 projection,float3 tint) {
    VertexOutput o;
    float4 pws=mul(position,model);
    o.position=mul(mul(pws,view),projection);
    o.texcoord=uv;
    float3 rawN=mul(float4(normal,0),inverseTranspose).xyz;
    if(dot(rawN,rawN)<0.000001f)rawN=float3(0,1,0);
    float3 n=normalize(rawN);
    float3 t=mul(float4(tangent,0),model).xyz;
    t=t-n*dot(n,t);
    if(dot(t,t)<0.000001f){
        float3 ref=abs(n.y)<0.9f ? float3(0,1,0) : float3(1,0,0);
        t=cross(ref,n);
    }
    t=normalize(t);
    float tangentSign=abs(handedness)<0.000001f ? 1.0f : handedness;
    o.normal=float4(n,0);
    o.positionWS=pws;
    o.tangent=t;
    o.binormal=normalize(cross(n,t)*tangentSign);
    o.instanceTint=tint;
    return o;
}
#endif
