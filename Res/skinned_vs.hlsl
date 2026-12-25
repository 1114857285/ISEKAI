/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
struct VSInput {
    float4 position : POSITION;
    float4 texcoord : TEXCOORD0;
    float4 normal   : NORMAL;
};

cbuffer BaseCB : register(b0) {
    float4x4 ProjectionMatrix;
    float4x4 ViewMatrix;
    float4x4 TranslateMatrix;
    float4x4 RotateMatrix;
    float4x4 ScaleMatrix;
};

struct VSOutput {
    float4 position : SV_POSITION;
    float4 texcoord : TEXCOORD0;
    float4 normal   : NORMAL;
};

VSOutput main(VSInput input) {
    VSOutput output;
    float4x4 modelMatrix = mul(mul(ScaleMatrix, RotateMatrix), TranslateMatrix);
    float4 worldPos = mul(modelMatrix, input.position);
    output.position = mul(ProjectionMatrix, mul(ViewMatrix, worldPos));
    output.texcoord = input.texcoord;
    output.normal = normalize(mul(modelMatrix, input.normal));
    return output;
}
