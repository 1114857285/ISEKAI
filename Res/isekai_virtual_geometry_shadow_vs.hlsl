#include "isekai_virtual_geometry_page.hlsli"

cbuffer ShadowFrameConstants : register(b0) {
    row_major float4x4 LightViewProjection;
    float4 LightDirection;
    float4 ShadowParams;
};
cbuffer GltfShadowObjectConstants : register(b1) { row_major float4x4 ModelMatrix; };
ByteAddressBuffer PageMemory : register(t18);
cbuffer Block : register(b8) { uint BlockAddress, InstanceIndex; };

float4 main(uint corner : SV_VertexID) : SV_POSITION {
    const uint offset=IvgVertexAddress(PageMemory,BlockAddress,corner);
    const float4 local=float4(asfloat(PageMemory.Load3(offset)),1);
    return mul(mul(local,ModelMatrix),LightViewProjection);
}
