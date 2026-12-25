/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
struct VSOutput {
    float4 position : SV_POSITION;
    float4 texcoord : TEXCOORD0;
    float4 normal : NORMAL;
    float4 worldPos : TEXCOORD1;
};

float4 main(VSOutput input) : SV_TARGET {
    float3 N = normalize(input.normal.xyz);
    float3 L = normalize(float3(1, 1, -1));
    float diff = max(0.0f, dot(N, L));
    float3 ambient = float3(0.15f, 0.15f, 0.25f);
    return float4(ambient + diff, 1.0f);
}
