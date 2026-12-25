// Compact Far rig samples come from Isekai's existing CPU part builder.
// The renderer's existing instanced vertex layout consumes the resulting rows.
struct Soldier {
    float4 rotation;
    float4 positionScale;
    float4 phaseWalkBob;
    float4 palette[11];
};

struct Part {
    float4 material;
    uint tint;
    float bobWeight;
    uint padding0;
    uint padding1;
};

struct Pose {
    float4 x, y, z, translation;
};

struct Job {
    uint firstOutput, outputCount, firstPart, partsPerSoldier;
    uint firstSoldier;
};

struct Instance {
    float4 x, y, z, translation;
    float4 normalX, normalY, normalZ, normalW;
    float4 color, material, textureTransform, textureClamp, stain;
};

// Matches LegionResidentMotion::MotionResult (32-byte structured stride).
struct ResidentMotionResult {
    float3 root;
    uint entity;
    uint generation, flags, ownerLo, ownerHi;
};

cbuffer Batch : register(b0) {
    uint jobCount, outputCount, baseMaterialFlags, samplesPerPart;
    uint residentMotionCount;
};
StructuredBuffer<Soldier> Soldiers : register(t0);
StructuredBuffer<Job> Jobs : register(t1);
StructuredBuffer<Part> Parts : register(t2);
StructuredBuffer<Pose> Poses : register(t3);
StructuredBuffer<ResidentMotionResult> ResidentMotion : register(t4);
RWStructuredBuffer<Instance> Instances : register(u0);

float3 rotateByQuaternion(float3 value, float4 rotation) {
    return value + 2.0 * cross(rotation.xyz, cross(rotation.xyz, value) + rotation.w * value);
}

[numthreads(64, 1, 1)]
void main(uint3 threadId : SV_DispatchThreadID) {
    const uint index = threadId.x;
    if (index >= outputCount) return;
    uint first = 0, last = jobCount;
    while (first + 1 < last) {
        const uint middle = (first + last) / 2;
        if (Jobs[middle].firstOutput <= index) first = middle;
        else last = middle;
    }
    const Job job = Jobs[first];
    const uint local = index - job.firstOutput;
    if (local >= job.outputCount) return;
    const Soldier soldier = Soldiers[job.firstSoldier + local / job.partsPerSoldier];
    const uint partIndex = job.firstPart + local % job.partsPerSoldier;
    const Part part = Parts[partIndex];
    const float gait = sin(soldier.phaseWalkBob.x) * soldier.phaseWalkBob.y;
    const float clipSample = saturate(gait * 0.5 + 0.5) * (samplesPerPart - 1);
    const uint left = min((uint)clipSample, samplesPerPart - 2);
    const float blend = clipSample - left;
    const uint poseIndex = partIndex * samplesPerPart + left;
    const Pose a = Poses[poseIndex], b = Poses[poseIndex + 1];
    const float scale = soldier.positionScale.w;
    const float4 rotation = soldier.rotation;
    const float3 x = rotateByQuaternion(lerp(a.x.xyz, b.x.xyz, blend) * scale, rotation);
    const float3 y = rotateByQuaternion(lerp(a.y.xyz, b.y.xyz, blend) * scale, rotation);
    const float3 z = rotateByQuaternion(lerp(a.z.xyz, b.z.xyz, blend) * scale, rotation);
    float3 position = lerp(a.translation.xyz, b.translation.xyz, blend);
    position.y += soldier.phaseWalkBob.z * part.bobWeight;
    float3 root = soldier.positionScale.xyz;
    const uint residentToken = asuint(soldier.phaseWalkBob.w);
    // Only same-step, parity-qualified rows may replace the supplied CPU root.
    // The producer's entity+generation mapping is attached before this dispatch.
    [branch]
    if (residentToken != 0 && residentToken <= residentMotionCount) {
        const ResidentMotionResult resident = ResidentMotion[residentToken - 1];
        if ((resident.flags & 0x80000000u) != 0 && all(isfinite(resident.root))) root = resident.root;
    }
    position = rotateByQuaternion(position * scale, rotation) + root;

    const float3 normalX = cross(y, z), normalY = cross(z, x), normalZ = cross(x, y);
    const float determinant = dot(x, normalX);
    const float inverseDeterminant = abs(determinant) > 1.0e-10 ? 1.0 / determinant : 0.0;
    Instance result;
    result.x = float4(x, 0);
    result.y = float4(y, 0);
    result.z = float4(z, 0);
    result.translation = float4(position, 1);
    result.normalX = float4(inverseDeterminant * normalX, 0);
    result.normalY = float4(inverseDeterminant * normalY, 0);
    result.normalZ = float4(inverseDeterminant * normalZ, 0);
    result.normalW = float4(0, 0, 0, 1);
    result.material = part.material;
    result.material.w = (uint)part.material.w | baseMaterialFlags;
    result.color = soldier.palette[part.tint];
    result.textureTransform = float4(1, 1, 0, 0);
    result.textureClamp = float4(0, 0, 1, 1);
    result.stain = 0;
    Instances[index] = result;
}
