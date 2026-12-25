/*
Interview Review Notes / 面接レビュー注釈
JP: GBuffer shader は後段の lighting と feature extraction の情報源です。
EN: GBuffer shader is a source for lighting and later feature extraction.
Focus: GBuffer / feature source shader.
*/
Texture2D GBufferTexture : register(t0);
SamplerState LinearClamp : register(s0);

cbuffer MaterialCB : register(b3) {
    float4 CameraPosition;
    float4 MaterialBaseColorFactor;
    float4 MaterialFactors; // x=target index
    float4 MaterialEmissiveFactor;
    float4 Reserved[1020];
};

struct PSInput {
    float4 position : SV_POSITION;
    float4 texcoord : TEXCOORD0;
};

float4 main(PSInput input) : SV_Target {
    float mode = MaterialFactors.x;
    float4 sampleValue = GBufferTexture.Sample(LinearClamp, input.texcoord.xy);
    if (mode < 0.5f) {
        return float4(sampleValue.rgb / max(max(max(sampleValue.r, sampleValue.g), sampleValue.b), 1.0f), 1.0f);
    }
    if (mode < 1.5f) {
        return float4(sampleValue.rgb, 1.0f);
    }
    return float4(sampleValue.rgb, 1.0f);
}
