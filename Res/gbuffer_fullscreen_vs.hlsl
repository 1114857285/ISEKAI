/*
Interview Review Notes / 面接レビュー注釈
JP: GBuffer shader は後段の lighting と feature extraction の情報源です。
EN: GBuffer shader is a source for lighting and later feature extraction.
Focus: GBuffer / feature source shader.
*/
struct VertexData {
    float4 position : POSITION;
    float4 texcoord : TEXCOORD0;
    float4 normal : NORMAL;
};

struct VertexOutput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

VertexOutput main(VertexData input) {
    VertexOutput output;
    output.position = float4(input.position.xyz, 1.0f);
    output.uv = input.texcoord.xy;
    return output;
}
