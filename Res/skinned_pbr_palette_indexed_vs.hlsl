/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
#ifndef DX12_GLTF_SHADER_SKIN_PROBE
#define DX12_GLTF_SHADER_SKIN_PROBE 0
#endif

struct VertexData {
    float4 position : POSITION;
    float4 texcoord : TEXCOORD0;
    float4 normal : NORMAL;
    float4 tangent : TANGENT;
    float4 bone : BONE;
    float4 weights : WEIGHTS;
};

struct VertexOutput {
    float4 position : SV_POSITION;
    float4 texcoord : TEXCOORD0;
    float4 normal : NORMAL;
    float4 positionWS : TEXCOORD1;
    float3 tangent : TEXCOORD2;
    float3 binormal : TEXCOORD3;
    nointerpolation float3 instanceTint : TEXCOORD4;
};

struct GltfSkinnedInstanceData {
    row_major float4x4 ModelMatrix;
    row_major float4x4 ITModelMatrix;
    uint PaletteBaseRow;
    uint Flags;
    uint Padding0;
    uint Padding1;
};

cbuffer X : register(b0) {
    row_major float4x4 ProjectionMatrix;
    row_major float4x4 ViewMatrix;
};

StructuredBuffer<GltfSkinnedInstanceData> InstanceData : register(t16);
StructuredBuffer<float4> SkinPaletteRows : register(t17);

float4 GetBoneRow(uint paletteBaseRow, uint boneIndex, uint rowIndex) {
    return SkinPaletteRows[paletteBaseRow + boneIndex * 4 + rowIndex];
}

float4x4 LoadBoneMatrix(uint paletteBaseRow, uint boneIndex) {
    float4 r0 = GetBoneRow(paletteBaseRow, boneIndex, 0);
    float4 r1 = GetBoneRow(paletteBaseRow, boneIndex, 1);
    float4 r2 = GetBoneRow(paletteBaseRow, boneIndex, 2);
    float4 r3 = GetBoneRow(paletteBaseRow, boneIndex, 3);
    return float4x4(
        r0.x, r0.y, r0.z, r0.w,
        r1.x, r1.y, r1.z, r1.w,
        r2.x, r2.y, r2.z, r2.w,
        r3.x, r3.y, r3.z, r3.w);
}

VertexOutput main(VertexData v, uint instanceId : SV_InstanceID) {
    const GltfSkinnedInstanceData inst = InstanceData[instanceId];
    const float4x4 modelMatrix = inst.ModelMatrix;
    const float4x4 itModelMatrix = inst.ITModelMatrix;
    const uint paletteBaseRow = inst.PaletteBaseRow;

    VertexOutput o;
    float4 sp = float4(0, 0, 0, 0);
    float4 sn = float4(0, 0, 0, 0);
    float4 st = float4(0, 0, 0, 0);
    float totalWeight = 0.0f;
    for (int j = 0; j < 4; ++j) {
        float w = v.weights[j];
        if (w <= 0) {
            continue;
        }
        uint boneIndex = min((uint)(v.bone[j] + 0.5f), 255u);
        float4x4 boneMatrix = LoadBoneMatrix(paletteBaseRow, boneIndex);
        sp += mul(float4(v.position.xyz, 1), boneMatrix) * w;
        sn += mul(float4(v.normal.xyz, 0), boneMatrix) * w;
        st += mul(float4(v.tangent.xyz, 0), boneMatrix) * w;
        totalWeight += w;
    }
    if (totalWeight <= 0.000001f) {
        sp = float4(v.position.xyz, 1);
        sn = v.normal;
        st = float4(v.tangent.xyz, 0);
    }
    else {
        sp.xyz /= totalWeight;
        sp.w = 1.0f;
        sn.xyz /= totalWeight;
        st.xyz /= totalWeight;
    }

#if DX12_GLTF_SHADER_SKIN_PROBE
    sp.x += sin(sp.y * 1.7f + sp.z * 0.3f) * 5.0f;
#endif

    float4 pws = mul(sp, modelMatrix);
    float4 pvs = mul(pws, ViewMatrix);
    o.position = mul(pvs, ProjectionMatrix);
    o.texcoord = v.texcoord;

    float3 rawN = mul(float4(sn.xyz, 0), itModelMatrix).xyz;
    if (dot(rawN, rawN) < 0.000001f) {
        rawN = float3(0, 1, 0);
    }
    float3 n = normalize(rawN);
    float3 t = mul(float4(st.xyz, 0), modelMatrix).xyz;
    t = t - n * dot(n, t);
    if (dot(t, t) < 0.000001f) {
        float3 ref = abs(n.y) < 0.9f ? float3(0, 1, 0) : float3(1, 0, 0);
        t = cross(ref, n);
    }
    t = normalize(t);
    float tangentSign = abs(v.tangent.w) < 0.000001f ? 1.0f : v.tangent.w;
    float3 b = normalize(cross(n, t) * tangentSign);
    o.normal = float4(n, 0);
    o.positionWS = pws;
    o.tangent = t;
    o.binormal = b;
    // Nonidentity/invalid tint is excluded before this batch is assembled.
    o.instanceTint = float3(1, 1, 1);
    return o;
}
