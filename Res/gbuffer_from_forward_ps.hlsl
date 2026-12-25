/*
Interview Review Notes / 面接レビュー注釈
JP: GBuffer shader は後段の lighting と feature extraction の情報源です。
EN: GBuffer shader is a source for lighting and later feature extraction.
Focus: GBuffer / feature source shader.
*/
#include "forward_indirect_output.hlsli"

Texture2D HdrColor : register(t0);
Texture2D SceneDepth : register(t1);
Texture2D<float4> SurfacePayload : register(t2);
SamplerState LinearClamp : register(s0);

cbuffer GBufferResolveConstants : register(b0) {
    float4x4 InvProjection;
    float4x4 InvView;
    float4 ScreenParams; // width, height, invWidth, invHeight
    float4 Options; // z=native opaque surface input bound
};

struct PSInput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

struct GBufferOutput {
    float4 albedo : SV_Target0;
    float4 normalRoughness : SV_Target1;
    float4 material : SV_Target2;
    uint objectId : SV_Target3;
    uint materialId : SV_Target4;
};

float3 ReconstructViewPosition(float2 uv, float depth) {
    float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    float4 clip = float4(ndc, depth, 1.0f);
    float4 view = mul(clip, InvProjection);
    return view.xyz / max(abs(view.w), 0.00001f);
}

float3 EstimateWorldNormal(float2 uv, float centerDepth) {
    if (centerDepth >= 0.99999f) {
        return float3(0.0f, 1.0f, 0.0f);
    }

    float2 texel = ScreenParams.zw;
    float depthR = SceneDepth.SampleLevel(LinearClamp, uv + float2(texel.x, 0.0f), 0).r;
    float depthU = SceneDepth.SampleLevel(LinearClamp, uv - float2(0.0f, texel.y), 0).r;
    float3 center = ReconstructViewPosition(uv, centerDepth);
    float3 right = ReconstructViewPosition(uv + float2(texel.x, 0.0f), depthR);
    float3 up = ReconstructViewPosition(uv - float2(0.0f, texel.y), depthU);
    float3 viewNormal = cross(up - center, right - center);
    float normalLenSq = dot(viewNormal, viewNormal);
    if (normalLenSq < 0.000001f) {
        viewNormal = float3(0.0f, 1.0f, 0.0f);
    }
    else {
        viewNormal *= rsqrt(normalLenSq);
    }
    float3 worldNormal = mul(float4(viewNormal, 0.0f), InvView).xyz;
    return normalize(worldNormal);
}

GBufferOutput main(PSInput input) {
    GBufferOutput output;
    float2 uv = input.uv;
    float depth = SceneDepth.SampleLevel(LinearClamp, uv, 0).r;
    float3 hdr = HdrColor.SampleLevel(LinearClamp, uv, 0).rgb;
    float valid = depth < 0.99999f ? 1.0f : 0.0f;
    float3 normal = 0.0f;
    float roughness = 0.68f;
    bool hasNativeSurface = false;
    if (Options.z > 0.5f && valid > 0.0f) {
        const float packed = SurfacePayload.Load(int3(int2(input.position.xy), 0)).a;
        hasNativeSurface = DecodeOpaqueSurface(packed, normal, roughness);
    }
    if (!hasNativeSurface) normal = EstimateWorldNormal(uv, depth);

    // Color remains forward-lit; native surfaces supply geometry and roughness.
    output.albedo = float4(hdr, valid);
    output.normalRoughness = float4(normal * 0.5f + 0.5f, roughness);
    output.material = float4(0.0f, roughness, 1.0f, valid);
    // P8R+ resource skeleton only: 0 means unknown until a gated opaque ID writer pass exists.
    output.objectId = 0u;
    output.materialId = 0u;
    return output;
}
