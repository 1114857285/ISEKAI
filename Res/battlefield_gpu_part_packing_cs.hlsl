// PrimitiveDirectInstanceDesc and PrimitiveInstanceData have asserted byte layouts.
// World rows and all appearance inputs come from the existing CPU authoring path.
struct Instance {
    float4 x, y, z, translation;
    float4 normalX, normalY, normalZ, normalW;
    float4 color, material, textureTransform, textureClamp, stain;
};

struct ResidentRootBinding {
    float3 sourceRoot;
    uint token, entity, generation;
};

// Same 32-byte row as LegionResidentMotion::MotionResult and the far rig.
struct ResidentMotionResult {
    float3 root;
    uint entity;
    uint generation, flags, ownerLo, ownerHi;
};

cbuffer PartPacking : register(b0) {
    uint sourceCount, baseMaterialFlags, residentMotionCount, residentReceiptEnabled;
};
ByteAddressBuffer Sources : register(t0);
StructuredBuffer<uint2> Destinations : register(t1);
StructuredBuffer<ResidentRootBinding> ResidentBindings : register(t2);
StructuredBuffer<ResidentMotionResult> ResidentMotion : register(t4);
RWStructuredBuffer<Instance> Instances : register(u0);
RWStructuredBuffer<uint> ResidentReceipt : register(u1);

float4 CofactorRow(float4 a, float4 b, float4 c) {
    return float4(dot(a.yzw, cross(b.yzw, c.yzw)), -dot(a.xzw, cross(b.xzw, c.xzw)),
        dot(a.xyw, cross(b.xyw, c.xyw)), -dot(a.xyz, cross(b.xyz, c.xyz)));
}

[numthreads(64, 1, 1)]
void main(uint3 threadId : SV_DispatchThreadID) {
    const uint sourceIndex = threadId.x;
    if (sourceIndex >= sourceCount) return;
    const uint offset = sourceIndex * 128u;

    Instance result;
    result.x = asfloat(Sources.Load4(offset + 4u));
    result.y = asfloat(Sources.Load4(offset + 20u));
    result.z = asfloat(Sources.Load4(offset + 36u));
    result.translation = asfloat(Sources.Load4(offset + 52u));
    bool hasToken = false;
    bool usedResident = false;
    bool rootDeltaNonZero = false;
    [branch]
    if (residentMotionCount != 0) {
        const ResidentRootBinding from = ResidentBindings[sourceIndex];
        hasToken = from.token != 0;
        [branch]
        if (hasToken && from.token <= residentMotionCount && from.entity != 0 &&
            from.entity == Sources.Load(offset + 104u)) {
            const ResidentMotionResult resident = ResidentMotion[from.token - 1];
            const float3 delta = resident.root - from.sourceRoot;
            if ((resident.flags & 0x80000000u) != 0 && resident.entity == from.entity &&
                resident.generation == from.generation && all(isfinite(delta))) {
                // Right-multiply the complete authored world matrix by a
                // world-space translation; this also preserves blended rows
                // whose W is not affine. Main/shadow receive the same matrix.
                result.x.xyz += result.x.w * delta;
                result.y.xyz += result.y.w * delta;
                result.z.xyz += result.z.w * delta;
                result.translation.xyz += result.translation.w * delta;
                usedResident = true;
                rootDeltaNonZero = any(delta != 0.0f);
            }
        }
    }
    result.color = asfloat(Sources.Load4(offset + 68u));
    const float4 appearance = asfloat(Sources.Load4(offset + 84u));
    result.material = float4(appearance.y, appearance.x, appearance.z,
        (float)(Sources.Load(offset + 100u) | baseMaterialFlags));
    const float tiling = appearance.w > 0.01f ? appearance.w : 0.01f;
    result.textureTransform = float4(tiling, tiling, 0, 0);
    result.textureClamp = float4(0, 0, 1, 1);
    result.stain = asfloat(Sources.Load4(offset + 112u));

    result.normalX = float4(1, 0, 0, 0);
    result.normalY = float4(0, 1, 0, 0);
    result.normalZ = float4(0, 0, 1, 0);
    result.normalW = float4(0, 0, 0, 1);
    // Use the cheaper affine inverse for ordinary transforms and full
    // cofactors for authored matrices with a noncanonical homogeneous row.
    if (result.x.w == 0 && result.y.w == 0 && result.z.w == 0) {
        const float3 nx = cross(result.y.xyz, result.z.xyz);
        const float3 ny = cross(result.z.xyz, result.x.xyz);
        const float3 nz = cross(result.x.xyz, result.y.xyz);
        const float det = dot(result.x.xyz, nx);
        const float fullDet = det * result.translation.w;
        if (isfinite(fullDet) && abs(fullDet) > 1.0e-8f) {
            const float invDet = 1.0f / det;
            result.normalX.xyz = nx * invDet;
            result.normalY.xyz = ny * invDet;
            result.normalZ.xyz = nz * invDet;
        }
    } else {
        const float4 nx = CofactorRow(result.y, result.z, result.translation);
        const float det = dot(result.x, nx);
        if (isfinite(det) && abs(det) > 1.0e-8f) {
            const float invDet = 1.0f / det;
            result.normalX.xyz = nx.xyz * invDet;
            result.normalY.xyz = -CofactorRow(result.x, result.z, result.translation).xyz * invDet;
            result.normalZ.xyz = CofactorRow(result.x, result.y, result.translation).xyz * invDet;
        }
    }

    const uint2 destination = Destinations[sourceIndex];
    Instances[destination.x] = result;
    if (destination.y != 0xffffffffu) Instances[destination.y] = result;

    // Count source parts, never the duplicate shadow slot. Part ids vary
    // across legacy rigs and kits; word 19 counts a nonzero root delta.
    [branch]
    if (residentReceiptEnabled != 0 && hasToken) {
        if (usedResident) {
            InterlockedAdd(ResidentReceipt[16], 1);
            if (appearance.z >= 0.999f) InterlockedAdd(ResidentReceipt[18], 1);
            if (rootDeltaNonZero) InterlockedAdd(ResidentReceipt[19], 1);
        } else {
            InterlockedAdd(ResidentReceipt[17], 1);
        }
    }
}
