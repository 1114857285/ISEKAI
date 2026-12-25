#include "isekai_virtual_geometry_page.hlsli"
#include "gltf_surface_vertex.hlsli"

cbuffer Object : register(b0) {
    row_major float4x4 ProjectionMatrix;
    row_major float4x4 ViewMatrix;
    row_major float4x4 ModelMatrix;
    row_major float4x4 ITModelMatrix;
    float4 InstanceTintLinear;
};

ByteAddressBuffer PageMemory : register(t18);
cbuffer Block : register(b8) { uint BlockAddress, InstanceIndex; };

VertexOutput main(uint corner : SV_VertexID) {
    IvgPulledVertex v=IvgReadVertex(PageMemory,IvgVertexAddress(PageMemory,BlockAddress,corner));
    return MakeGltfSurfaceVertex(v.position,v.normal,v.tangent.xyz,v.tangent.w,v.uv,ModelMatrix,ITModelMatrix,
        ViewMatrix,ProjectionMatrix,InstanceTintLinear.rgb);
}
