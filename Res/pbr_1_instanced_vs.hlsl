/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
#define STATIC_PBR_MAX_INSTANCES 511

struct VertexData {
    float4 position : POSITION;
    float4 texcoord : TEXCOORD0;
    float4 normal : NORMAL;
    float4 tangent : TANGENT;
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
    float4x4 ModelMatrices[STATIC_PBR_MAX_INSTANCES];
    float4x4 ITModelMatrices[STATIC_PBR_MAX_INSTANCES];
};

VertexOutput main(VertexData inVertexData, uint instanceId : SV_InstanceID) {
    const uint instanceIndex = min(instanceId, STATIC_PBR_MAX_INSTANCES - 1);
    const float4x4 modelMatrix = ModelMatrices[instanceIndex];
    const float4x4 itModelMatrix = ITModelMatrices[instanceIndex];

    VertexOutput o;
    float4 positionWS = mul(modelMatrix, float4(inVertexData.position.xyz, 1.0f));
    float4 positionVS = mul(ViewMatrix, positionWS);
    float4 positionCS = mul(ProjectionMatrix, positionVS);
    float3 normalWS = mul(itModelMatrix, float4(inVertexData.normal.xyz, 0.0f)).xyz;
    float3 t = normalize((mul(float4(inVertexData.tangent.xyz, 0.0f), modelMatrix)).xyz);
    o.position = positionCS;
    o.texcoord = inVertexData.texcoord;
    o.normal = float4(normalWS, 0.0f);
    o.tangent = t;
    o.binormal = normalize(cross(normalWS, t));
    o.positionWS = positionWS;
    return o;
}
