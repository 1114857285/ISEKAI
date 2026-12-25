// AI_NAV_FRACTURE_POSE_GATHER (P0-2c of the 2026-12-19 architecture review).
// With the rubble on the GPU solver, the draw palette is built here from the
// solver's bodies instead of being written on the CPU and uploaded each
// frame. The result must equal Fracture::Assembly::DisplayPose (FractureAssembly.cpp)
// slot for slot; Check measures the difference (DX12_FRACTURE_POSE_CHECK=1).
struct Body {   // Phys::GpuBody, physics_rigid.hlsl (224 bytes)
    float4 x, q, v, w, x0, q0, y, qy, halfExtent, inertia, rest, restQ;
    uint4 shape;
    float4 inertiaOff;
};
struct Source {   // Fracture::Assembly::PoseSource (80 bytes)
    uint slot, id, serial, flags;   // flags: 1 moving, 2 active as added
    float4 local, q, com, offset;
};
struct Patch { uint index; uint3 unused; Source s; };
struct Pose { float4 q; float3 offset; uint id; };   // Fracture::RigidTransform

cbuffer Gather : register(b0) {
    uint count, latestSerial, previousSerial, latestCount;
    uint previousCount, grains, hasPrevious, patches;
    float blend, sleepTime, unused0, unused1;
};
StructuredBuffer<Source> sources : register(t0);
StructuredBuffer<Body> latest : register(t1);
StructuredBuffer<Body> previous : register(t2);
StructuredBuffer<Pose> grainPoses : register(t3);   // the sediment records after the palette
StructuredBuffer<Patch> changes : register(t4);
StructuredBuffer<Pose> cpu : register(t5);           // Check: the CPU DisplayPose
RWStructuredBuffer<Pose> display : register(u0);
RWStructuredBuffer<Source> table : register(u1);
RWByteAddressBuffer check : register(u2);

float3 rotate(float4 q, float3 v) {   // Fracture::Turn
    const float3 t = 2.0 * cross(q.xyz, v);
    return v + q.w * t + cross(q.xyz, t);
}

[numthreads(64, 1, 1)]
void Scatter(uint i : SV_DispatchThreadID) {
    if (i < patches) table[changes[i].index] = changes[i].s;
}

[numthreads(64, 1, 1)]
void Gather(uint i : SV_DispatchThreadID) {
    if (i >= count) {
        if (i < count + grains) display[i] = grainPoses[i - count];
        return;
    }
    const Source s = sources[i];
    Pose o = (Pose)0;
    if (s.id) {
        o.id = s.id;
        // As GpuDynamics::PoseOf: a body is in a step's results once the first
        // Record that includes it has been resolved; before, its added pose.
        const bool now = s.serial <= latestSerial && s.slot < latestCount;
        if (!now) {
            o.q = s.q;
            o.offset = s.offset.xyz;
        } else {
            const Body b = latest[s.slot];
            const bool active = (s.flags & 1) != 0 && b.w.w < sleepTime;
            if (blend >= 1.0 || !active) {
                o.q = b.q;
                o.offset = b.x.xyz + rotate(b.q, s.local.xyz);
            } else {
                // DisplayPose: from the pose before the last step (the previous
                // step's result, or the added pose) to the last one.
                float4 q0 = s.q;
                float3 c0 = s.com.xyz;
                if (hasPrevious && s.serial <= previousSerial && s.slot < previousCount) {
                    const Body a = previous[s.slot];
                    q0 = a.q;
                    c0 = a.x.xyz;
                }
                const float x = 1.0 - blend, y = dot(q0, b.q) < 0 ? -blend : blend;
                float4 q = q0 * x + b.q * y;
                q *= rsqrt(dot(q, q));
                o.q = q;
                o.offset = c0 * x + b.x.xyz * blend + rotate(q, s.local.xyz);
            }
        }
    }
    display[i] = o;
}

// check: [0] largest offset difference (m, float bits), [1] largest
// quaternion difference |q - q'| (about half the angle in radians), [2] slots
// whose id differs, [3] slots off by more than 0.01 degree or 1 mm plus float
// rounding of the offset (2e-6 of its length: about 3 mm at 1.5 km).
[numthreads(1, 1, 1)]
void CheckClear(uint i : SV_DispatchThreadID) {
    check.Store4(0, uint4(0, 0, 0, 0));
    check.Store(16, 0);
}

[numthreads(64, 1, 1)]
void Check(uint i : SV_DispatchThreadID) {
    if (i >= count) return;
    const Pose g = display[i], c = cpu[i];
    const float dp = length(g.offset - c.offset);
    const float dq = (g.id || c.id) ? length(g.q - (dot(g.q, c.q) < 0 ? -c.q : c.q)) : 0.0;
    uint unusedOut;
    check.InterlockedMax(0, asuint(dp), unusedOut);
    check.InterlockedMax(4, asuint(dq), unusedOut);
    if (g.id != c.id) check.InterlockedAdd(8, 1, unusedOut);
    if (dp > 0.001 + 2e-6 * length(c.offset) || dq > 8.7e-5) {
        check.InterlockedAdd(12, 1, unusedOut);
        check.InterlockedMax(16, i, unusedOut);   // [4] the last such slot
    }
}
