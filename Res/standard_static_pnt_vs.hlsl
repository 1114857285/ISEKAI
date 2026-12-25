/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
struct VertexData {
    float4 position : POSITION;
    float4 texcoord : TEXCOORD0;
    float4 normal : NORMAL;
};

struct VertexOutput {
    float4 position : SV_POSITION;
    float4 texcoord : TEXCOORD0;
    float4 normal : NORMAL;
    float4 positionWS : TEXCOORD1;
    float3 tangent : TEXCOORD2;
    float3 binormal : TEXCOORD3;
};

cbuffer X : register(b0) {
    float4x4 ProjectionMatrix;
    float4x4 ViewMatrix;
    float4x4 ModelMatrix;
    float4x4 ITModelMatrix;
    float4x4 Reserved[1020];
};

float3 SafeNormalize(float3 value, float3 fallback) {
    return dot(value, value) < 0.000001f ? fallback : normalize(value);
}

float3 MakeFallbackTangent(float3 normalWS) {
    float3 refAxis = abs(normalWS.y) < 0.9f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
    return SafeNormalize(cross(refAxis, normalWS), float3(1.0f, 0.0f, 0.0f));
}

VertexOutput main(VertexData input) {
    VertexOutput output;
    float4 positionWS = mul(ModelMatrix, float4(input.position.xyz, 1.0f));
    output.position = mul(ProjectionMatrix, mul(ViewMatrix, positionWS));
    output.texcoord = input.texcoord;
    output.positionWS = positionWS;

    float3 normalWS = SafeNormalize(mul(ITModelMatrix, float4(input.normal.xyz, 0.0f)).xyz, float3(0.0f, 1.0f, 0.0f));
    float3 tangentWS = MakeFallbackTangent(normalWS);
    output.normal = float4(normalWS, 0.0f);
    output.tangent = tangentWS;
    output.binormal = SafeNormalize(cross(normalWS, tangentWS), float3(0.0f, 0.0f, 1.0f));
    return output;
}
