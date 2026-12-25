#include "legion_resident_projectile_ordered_commit.hlsli"

// This diagnostic reduction doesn't write sample rows, vitals or combat state.
// The same DIRECT recording may feed the untouched rows to the ordered fold.
cbuffer OrderedSampleReceiptDispatch : register(b0) {
    uint rowBase, rowCount, stepLo, stepHi;
    uint phaseToken, worldRevision, visitLo, visitHi;
    uint epoch, catalogIndex, reserved0, reserved1;
};

struct OrderedSampleReceipt {
    uint4 publication, body, guard, step;
    uint4 unknown0, unknown1, unknown2, unknown3;
};
StructuredBuffer<LegionProjectileOrderedSample> receiptSamples : register(t0);
RWStructuredBuffer<OrderedSampleReceipt> orderedSampleReceipt : register(u0);
groupshared uint4 Publication[64], BodyStats[64], GuardStats[64];
groupshared uint4 Unknown0[64], Unknown1[64], Unknown2[64], Unknown3[64];

[numthreads(64, 1, 1)]
void OrderedReceiptMain(uint3 local : SV_GroupThreadID) {
    uint samplesN, stride;
    receiptSamples.GetDimensions(samplesN, stride);
    uint4 publication = 0u, body = 0u, guard = 0u;
    uint4 unknown0 = 0u, unknown1 = 0u, unknown2 = 0u, unknown3 = 0u;
    const uint n = rowBase < samplesN ? min(rowCount, samplesN - rowBase) : 0u;
    for (uint i = local.x; i < n; i += 64u) {
        const LegionProjectileOrderedSample s = receiptSamples[rowBase + i];
        ++publication.x;
        if (s.key.entity == 0u || s.key.generation == 0u ||
            s.key.stepLo != stepLo || s.key.stepHi != stepHi ||
            s.key.phaseToken != phaseToken || s.key.worldRevision != worldRevision ||
            (s.flags & ~LegionOrderedPairEligible) != 0u) {
            ++publication.y;
            continue;
        }
        if (!(s.flags & LegionOrderedPairEligible)) {
            ++publication.w;
            continue;
        }
        ++publication.z;
        body.x += s.bodyGeometry == LegionOrderedHitOrClear;
        body.y += s.bodyGeometry == LegionOrderedMissOrBlocked;
        body.z += s.bodyGeometry == LegionOrderedUnknown;
        body.w += s.bodyGeometry == LegionOrderedHitOrClear && s.bodyAccess == LegionOrderedHitOrClear;
        if (s.bodyGeometry == LegionOrderedUnknown) {
            // Unknown only; Hit bodyT must never be interpreted as diagnostic.
            // Invalid encodings accumulate in bucket zero and fail retirement.
            uint cause = 0u;
            if (s.bodyT >= 1.f && s.bodyT <= 15.f) {
                const uint exact = uint(s.bodyT);
                if (float(exact) == s.bodyT) cause = exact;
            }
            unknown0 += uint4(cause == uint4(0u, 1u, 2u, 3u));
            unknown1 += uint4(cause == uint4(4u, 5u, 6u, 7u));
            unknown2 += uint4(cause == uint4(8u, 9u, 10u, 11u));
            unknown3 += uint4(cause == uint4(12u, 13u, 14u, 15u));
        }
        guard.x += s.guardGeometry == LegionOrderedHitOrClear;
        guard.y += s.guardGeometry == LegionOrderedMissOrBlocked;
        guard.z += s.guardGeometry == LegionOrderedUnknown;
        guard.w += s.guardGeometry == LegionOrderedHitOrClear && s.guardAccess == LegionOrderedHitOrClear;
    }
    Publication[local.x] = publication;
    BodyStats[local.x] = body;
    GuardStats[local.x] = guard;
    Unknown0[local.x] = unknown0;
    Unknown1[local.x] = unknown1;
    Unknown2[local.x] = unknown2;
    Unknown3[local.x] = unknown3;
    GroupMemoryBarrierWithGroupSync();
    [unroll] for (uint distance = 32u; distance != 0u; distance >>= 1u) {
        if (local.x < distance) {
            Publication[local.x] += Publication[local.x + distance];
            BodyStats[local.x] += BodyStats[local.x + distance];
            GuardStats[local.x] += GuardStats[local.x + distance];
            Unknown0[local.x] += Unknown0[local.x + distance];
            Unknown1[local.x] += Unknown1[local.x + distance];
            Unknown2[local.x] += Unknown2[local.x + distance];
            Unknown3[local.x] += Unknown3[local.x + distance];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (local.x == 0u) {
        OrderedSampleReceipt r;
        r.publication = Publication[0];
        r.body = BodyStats[0];
        r.guard = GuardStats[0];
        r.step = uint4(stepLo, stepHi, worldRevision, epoch);
        r.unknown0 = Unknown0[0];
        r.unknown1 = Unknown1[0];
        r.unknown2 = Unknown2[0];
        r.unknown3 = Unknown3[0];
        orderedSampleReceipt[0] = r;
    }
}
