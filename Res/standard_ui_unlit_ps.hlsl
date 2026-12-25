/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
struct PSInput {
    float4 position : SV_POSITION;
    float4 texcoord : TEXCOORD0;
    float4 color : COLOR0;
};

cbuffer MaterialCB : register(b3) {
    float4 CameraPosition;
    float4 MaterialBaseColorFactor;
    float4 MaterialFactors;
    float4 MaterialEmissiveFactor;
    float4 Reserved[1020];
};

Texture2D MainTexture : register(t3);
SamplerState samplerStateLC : register(s0);

float4 main(PSInput input) : SV_TARGET {
    float4 textureColor = MainTexture.Sample(samplerStateLC, input.texcoord.xy);
    return textureColor * input.color * MaterialBaseColorFactor;
}
