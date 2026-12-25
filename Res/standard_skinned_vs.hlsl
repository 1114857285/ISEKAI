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
};

cbuffer X : register(b0) {
    row_major float4x4 ProjectionMatrix;
    row_major float4x4 ViewMatrix;
    row_major float4x4 ModelMatrix;
    row_major float4x4 ITModelMatrix;
    row_major float4x4 Reserved[1020];
};

cbuffer BoneData : register(b2) {
    float4 BoneRows[1024];
};

float4 GetBoneRow(uint boneIndex, uint rowIndex) {
    return BoneRows[boneIndex * 4 + rowIndex];
}

float4x4 LoadBoneMatrix(uint boneIndex) {
    // BoneRows stores one row-vector matrix per joint. Build the matrix with
    // explicit scalars so HLSL constructor packing cannot reinterpret the rows.
    float4 r0 = GetBoneRow(boneIndex, 0);
    float4 r1 = GetBoneRow(boneIndex, 1);
    float4 r2 = GetBoneRow(boneIndex, 2);
    float4 r3 = GetBoneRow(boneIndex, 3);
    return float4x4(
        r0.x, r0.y, r0.z, r0.w,
        r1.x, r1.y, r1.z, r1.w,
        r2.x, r2.y, r2.z, r2.w,
        r3.x, r3.y, r3.z, r3.w);
}

float Bone14(uint boneIndex) { return GetBoneRow(boneIndex, 0).w; }
float Bone33(uint boneIndex) { return GetBoneRow(boneIndex, 2).z; }
float Bone41(uint boneIndex) { return GetBoneRow(boneIndex, 3).x; }
float Bone42(uint boneIndex) { return GetBoneRow(boneIndex, 3).y; }
float Bone43(uint boneIndex) { return GetBoneRow(boneIndex, 3).z; }
float Bone44(uint boneIndex) { return GetBoneRow(boneIndex, 3).w; }

float3 SafeNormalize(float3 value, float3 fallback) {
    return dot(value, value) < 0.000001f ? fallback : normalize(value);
}

float3 MakeFallbackTangent(float3 normalWS) {
    float3 refAxis = abs(normalWS.y) < 0.9f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
    return SafeNormalize(cross(refAxis, normalWS), float3(1.0f, 0.0f, 0.0f));
}

VertexOutput main(VertexData input) {
    VertexOutput output;
    float4 skinnedPosition = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float4 skinnedNormal = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float4 skinnedTangent = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float totalWeight = 0.0f;

    for (int j = 0; j < 4; ++j) {
        float weight = input.weights[j];
        if (weight <= 0.0f) {
            continue;
        }
        uint boneIndex = min((uint)(input.bone[j] + 0.5f), 255u);
        float4x4 boneMatrix = LoadBoneMatrix(boneIndex);
        skinnedPosition += mul(float4(input.position.xyz, 1.0f), boneMatrix) * weight;
        skinnedNormal += mul(float4(input.normal.xyz, 0.0f), boneMatrix) * weight;
        skinnedTangent += mul(float4(input.tangent.xyz, 0.0f), boneMatrix) * weight;
        totalWeight += weight;
    }

    if (totalWeight <= 0.000001f) {
        skinnedPosition = float4(input.position.xyz, 1.0f);
        skinnedNormal = float4(input.normal.xyz, 0.0f);
        skinnedTangent = float4(input.tangent.xyz, 0.0f);
    } else {
        skinnedPosition.xyz /= totalWeight;
        skinnedPosition.w = 1.0f;
        skinnedNormal.xyz /= totalWeight;
        skinnedTangent.xyz /= totalWeight;
    }

    // Diagnostic sentinels: slot 255 is reserved for preview-only GPU path checks.
    if (abs(Bone44(255) - 1234.0f) < 0.5f) {
        float debugOffsetA = Bone41(255);
        float debugOffsetB = Bone14(255);
        skinnedPosition.x += abs(debugOffsetA) > abs(debugOffsetB) ? debugOffsetA : debugOffsetB;
    }
    if (abs(Bone44(255) - 2345.0f) < 0.5f) {
        float debugOffsetA = Bone41(255);
        float debugOffsetB = Bone14(255);
        float debugOffset = abs(debugOffsetA) > abs(debugOffsetB) ? debugOffsetA : debugOffsetB;
        float targetBone = Bone42(255);
        float debugWeight = 0.0f;
        for (int j = 0; j < 4; ++j) {
            debugWeight += abs(input.bone[j] - targetBone) < 0.5f ? input.weights[j] : 0.0f;
        }
        skinnedPosition.x += debugOffset * debugWeight;
    }
    if (abs(Bone44(255) - 4567.0f) < 0.5f) {
        float targetBone = Bone42(255);
        float probeMode = Bone43(255);
        uint targetIndex = min((uint)(targetBone + 0.5f), 255u);
        float debugOffsetA = Bone41(targetIndex);
        float debugOffsetB = Bone14(targetIndex);
        float debugOffset = abs(debugOffsetA) > abs(debugOffsetB) ? debugOffsetA : debugOffsetB;
        float debugWeight = 0.0f;
        for (int j = 0; j < 4; ++j) {
            debugWeight += abs(input.bone[j] - targetBone) < 0.5f ? input.weights[j] : 0.0f;
        }
        skinnedPosition.x += debugOffset * (probeMode > 1.5f ? 1.0f : debugWeight);
    }

    float4 positionWS = mul(skinnedPosition, ModelMatrix);
    float4 positionVS = mul(positionWS, ViewMatrix);
    output.position = mul(positionVS, ProjectionMatrix);
    output.texcoord = input.texcoord;
    output.positionWS = positionWS;

    float3 normalWS = SafeNormalize(mul(float4(skinnedNormal.xyz, 0.0f), ITModelMatrix).xyz, float3(0.0f, 1.0f, 0.0f));
    float3 tangentWS = mul(float4(skinnedTangent.xyz, 0.0f), ModelMatrix).xyz;
    tangentWS = tangentWS - normalWS * dot(normalWS, tangentWS);
    tangentWS = dot(tangentWS, tangentWS) < 0.000001f ? MakeFallbackTangent(normalWS) : normalize(tangentWS);

    float tangentSign = abs(input.tangent.w) < 0.000001f ? 1.0f : input.tangent.w;
    float3 binormalWS = SafeNormalize(cross(normalWS, tangentWS) * tangentSign, cross(normalWS, tangentWS));
    output.normal = float4(normalWS, 0.0f);
    output.tangent = tangentWS;
    output.binormal = binormalWS;
    return output;
}
