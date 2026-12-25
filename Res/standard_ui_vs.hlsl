/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
struct VertexData {
    float4 position : POSITION;
    float4 texcoord : TEXCOORD0;
    float4 color : COLOR0;
};

struct VertexOutput {
    float4 position : SV_POSITION;
    float4 texcoord : TEXCOORD0;
    float4 color : COLOR0;
};

cbuffer X : register(b0) {
    float4x4 ProjectionMatrix;
    float4x4 ViewMatrix;
    float4x4 ModelMatrix;
    float4x4 ITModelMatrix;
    float4x4 Reserved[1020];
};

VertexOutput main(VertexData input) {
    VertexOutput output;
    float4 positionWS = mul(ModelMatrix, float4(input.position.xyz, 1.0f));
    output.position = mul(ProjectionMatrix, mul(ViewMatrix, positionWS));
    output.texcoord = input.texcoord;
    output.color = input.color;
    return output;
}
