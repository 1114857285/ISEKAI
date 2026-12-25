#include "legion_resident_body_math.hlsli"

// The host must dispatch exactly one group for a complete cohort. A body
// excluded by the native Begin/Resolve admission rules is not an input row;
// unsupported deck-local support instead rejects the entire cohort at source.
struct BodySolveRow {
    float3 start; uint entity;
    float3 end; uint generation;
    float radius; float height; uint motionIndex; uint flags;
    float3 reference; uint reserved;
};

cbuffer HardBodyBatch : register(b0) {
    uint rowCount;
    uint worldCount;
    uint motionCount;
    uint options;
};

StructuredBuffer<BodySolveRow> hardBodyRows : register(t0);
// t1: same-step blocker snapshot declared by the motion math include.
StructuredBuffer<MotionResult> motorResults : register(t2);
RWStructuredBuffer<MotionResult> hardBodyResults : register(u0);
RWStructuredBuffer<uint> hardBodyTrace : register(u1);

static const uint HardBodyCapacity = 1024u;
static const uint HardBodyLaneCount = 128u;
static const uint HardBodyCpuSeed = 0xffffffffu;
static const uint HardBodyRequireMotorAudit = 1u;
static const uint HardBodyForceCpuSeed = 2u;
static const uint HardBodyWriteTrace = 4u;
static const uint HardBodyValid = 1u;
static const uint HardBodyMoved = 2u;
static const uint HardBodyAuditMatch = 1u << 31;
static const float HardBodyAuditPositionMetres = 0.00025f;
// Runtime compilation uses the capacity of the host's trace buffer. Older
// executables do not define this macro and still allocate only 128 records.
#ifndef LEGION_HARD_TRACE_ROWS
#define LEGION_HARD_TRACE_ROWS 128
#endif
static const uint HardBodyTraceMaxRecords = LEGION_HARD_TRACE_ROWS;
static const uint HardBodyTraceHeaderWords = 4u;
static const uint HardBodyTraceRecordWords = 20u;

// This is a separately compiled parity/performance arm, not a new default.
#ifndef LEGION_HARD_X_COMPONENTS
#define LEGION_HARD_X_COMPONENTS 0
#endif

// X spans are snapshots at the beginning of each pass. The writes below
// must not move an actor into or out of this pass's candidate list.
groupshared float hardBodyMinX[HardBodyCapacity];
groupshared float hardBodyMaxX[HardBodyCapacity];
groupshared uint hardBodyEntity[HardBodyCapacity];
groupshared uint hardBodyOrder[HardBodyCapacity];
groupshared float hardBodyX[HardBodyCapacity];
groupshared float hardBodyY[HardBodyCapacity];
groupshared float hardBodyZ[HardBodyCapacity];
groupshared uint hardBodyRejected;
groupshared uint hardBodyChanged;
groupshared uint hardBodyAcceptedCorrections;
#if LEGION_HARD_X_COMPONENTS
// Singletons have no pairs. At most floor(rowCount/2) ranges remain.
// 11 bits each also fits the exclusive end (which may equal 1024).
static const uint HardBodyComponentRankBits = 11u;
static const uint HardBodyComponentRankMask = (1u << HardBodyComponentRankBits) - 1u;
groupshared uint hardBodyComponentRanges[HardBodyCapacity / 2u];
groupshared uint hardBodyComponentCount;
#endif

LegionHardBody HardBodyMakeBody(BodySolveRow row, float3 endpoint) {
    LegionHardBody body;
    body.start = row.start;
    body.radius = row.radius;
    body.end = endpoint;
    body.height = row.height;
    body.id = row.entity;
    return body;
}

LegionHardBody HardBodyLoad(uint index) {
    return HardBodyMakeBody(hardBodyRows[index], float3(hardBodyX[index], hardBodyY[index], hardBodyZ[index]));
}

bool HardBodyReadSeed(BodySolveRow row, out float3 root) {
    root = row.end;
    if ((options & HardBodyForceCpuSeed) != 0u || row.motionIndex == HardBodyCpuSeed) return true;
    if (row.motionIndex >= motionCount) return false;
    const MotionResult motor = motorResults[row.motionIndex];
    if (motor.entity != row.entity || motor.generation != row.generation || !all(isfinite(motor.root))) return false;
    if ((motor.flags & ResidentBodyPassiveUnavailable) != 0u) return true; // native-only diagnostic seed; no publication
    if ((options & HardBodyRequireMotorAudit) != 0u && (motor.flags & HardBodyAuditMatch) == 0u) return false;
    root = motor.root;
    return true;
}

bool HardBodyBefore(uint a, uint b) {
    // Sort the padding last regardless of its key. Real entity IDs are
    // unique in the CPU snapshot. Index only orders equal padding keys.
    if (a >= rowCount || b >= rowCount) return a < b;
    const float ax = hardBodyMinX[a], bx = hardBodyMinX[b];
    if (ax != bx) return ax < bx;
    return hardBodyEntity[a] < hardBodyEntity[b];
}

uint HardBodyFirstOrderHash(uint passRowCount) {
    uint hash = 2166136261u;
    for (uint orderIndex = 0u; orderIndex < passRowCount; ++orderIndex) {
        const uint i = hardBodyOrder[orderIndex];
        hash = (hash ^ hardBodyEntity[i]) * 16777619u;
        hash = (hash ^ asuint(hardBodyMinX[i])) * 16777619u;
        hash = (hash ^ asuint(hardBodyMaxX[i])) * 16777619u;
    }
    return hash;
}

// Only the resolver lane writes the optional trace. The total continues
// counting after the retained prefix fills the record buffer.
void HardBodyTracePair(uint ordinal, uint passIndex, LegionHardBody a, LegionHardBody b, LegionHardPair pair) {
    if (ordinal >= HardBodyTraceMaxRecords) return;
    const uint index = HardBodyTraceHeaderWords + ordinal * HardBodyTraceRecordWords;
    hardBodyTrace[index + 0u] = passIndex;
    hardBodyTrace[index + 1u] = a.id;
    hardBodyTrace[index + 2u] = b.id;
    hardBodyTrace[index + 3u] = asuint(a.end.x);
    hardBodyTrace[index + 4u] = asuint(a.end.y);
    hardBodyTrace[index + 5u] = asuint(a.end.z);
    hardBodyTrace[index + 6u] = asuint(b.end.x);
    hardBodyTrace[index + 7u] = asuint(b.end.y);
    hardBodyTrace[index + 8u] = asuint(b.end.z);
    hardBodyTrace[index + 9u] = asuint(pair.contact.nx);
    hardBodyTrace[index + 10u] = asuint(pair.contact.nz);
    hardBodyTrace[index + 11u] = asuint(pair.contact.correction);
    hardBodyTrace[index + 12u] = asuint(pair.spentAFirst);
    hardBodyTrace[index + 13u] = asuint(pair.spentB);
    hardBodyTrace[index + 14u] = asuint(pair.spentAThird);
    hardBodyTrace[index + 15u] = asuint(pair.aEnd.x);
    hardBodyTrace[index + 16u] = asuint(pair.aEnd.z);
    hardBodyTrace[index + 17u] = asuint(pair.bEnd.x);
    hardBodyTrace[index + 18u] = asuint(pair.bEnd.z);
    // New full-size captures use the formerly reserved word for sqrt(disc)
    // from the accepted swept branch (-1 for an ordinary overlap).
#if LEGION_HARD_TRACE_ROWS >= 2048
    hardBodyTrace[index + 19u] = asuint(pair.contact.diagnosticSweptRoot);
#else
    hardBodyTrace[index + 19u] = 0u;
#endif
}

void HardBodyResolvePass(uint passRowCount, uint passIndex, bool traceEnabled) {
    hardBodyChanged = 0u;
    uint acceptedCorrections = 0u;
    [branch]
    if (traceEnabled) {
        acceptedCorrections = hardBodyAcceptedCorrections;
        if (passIndex == 0u) hardBodyTrace[2] = HardBodyFirstOrderHash(passRowCount);
    }
    for (uint i = 0u; i < passRowCount; ++i) {
        const uint ai = hardBodyOrder[i];
        LegionHardBody a = HardBodyLoad(ai);
        for (uint j = i + 1u; j < passRowCount; ++j) {
            const uint bi = hardBodyOrder[j];
            if (hardBodyMinX[bi] > hardBodyMaxX[ai]) break;
            const LegionHardBody b = HardBodyLoad(bi);
            // Detect with live Z and endpoints, spend shares in A/B/A
            // order, and publish the pair before touching the next one.
            const LegionHardPair pair = LegionBodyResolveOrdinaryPair(a, b, worldCount, true, false);
            if (pair.supported == 0u) {
                if (traceEnabled) hardBodyAcceptedCorrections = acceptedCorrections;
                hardBodyRejected = 1u;
                return;
            }
            [branch]
            if (traceEnabled && pair.contact.correction > 0.0001f) {
                HardBodyTracePair(acceptedCorrections, passIndex, a, b, pair);
                ++acceptedCorrections;
            }
            const bool movedA = any(pair.aEnd.xz != a.end.xz);
            const bool movedB = any(pair.bEnd.xz != b.end.xz);
            if (!movedA && !movedB) continue;
            if (hardBodyChanged == 0u) {
                precise float2 deltaA = pair.aEnd.xz - a.end.xz;
                precise float2 deltaB = pair.bEnd.xz - b.end.xz;
                precise float moved = LegionBodyHypot(deltaA.x, deltaA.y) + LegionBodyHypot(deltaB.x, deltaB.y);
                if (moved > 0.00001f) hardBodyChanged = 1u;
            }
            if (movedA) {
                a.end = pair.aEnd;
                hardBodyX[ai] = pair.aEnd.x;
                hardBodyZ[ai] = pair.aEnd.z;
            }
            if (movedB) {
                hardBodyX[bi] = pair.bEnd.x;
                hardBodyZ[bi] = pair.bEnd.z;
            }
        }
    }
    if (traceEnabled) hardBodyAcceptedCorrections = acceptedCorrections;
}

#if LEGION_HARD_X_COMPONENTS
void HardBodyBuildComponents(uint passRowCount) {
    uint count = 0u;
    uint first = 0u;
    float prefixMax = hardBodyMaxX[hardBodyOrder[0]];
    for (uint i = 1u; i < passRowCount; ++i) {
        const uint next = hardBodyOrder[i];
        // A new range must be disjoint from ALL earlier frozen X spans,
        // not just its predecessor. The native solver includes equality.
        if (hardBodyMinX[next] > prefixMax) {
            if (i - first > 1u) hardBodyComponentRanges[count++] = first | (i << HardBodyComponentRankBits);
            first = i;
            prefixMax = hardBodyMaxX[next];
        } else {
            prefixMax = max(prefixMax, hardBodyMaxX[next]);
        }
    }
    if (passRowCount - first > 1u) {
        hardBodyComponentRanges[count++] = first | (passRowCount << HardBodyComponentRankBits);
    }
    hardBodyComponentCount = count;
    hardBodyChanged = 0u;
}

// The interval graph cannot have a native candidate joining two ranges
// during this pass. Each range owns its endpoints; walls are read-only and
// character shapes are not blockers for ordinary pair correction.
bool HardBodyResolveComponent(uint first, uint last, out bool changed) {
    changed = false;
    for (uint i = first; i < last; ++i) {
        const uint ai = hardBodyOrder[i];
        LegionHardBody a = HardBodyLoad(ai);
        for (uint j = i + 1u; j < last; ++j) {
            const uint bi = hardBodyOrder[j];
            if (hardBodyMinX[bi] > hardBodyMaxX[ai]) break;
            const LegionHardBody b = HardBodyLoad(bi);
            const LegionHardPair pair = LegionBodyResolveOrdinaryPair(a, b, worldCount, true, false);
            if (pair.supported == 0u) return false;
            const bool movedA = any(pair.aEnd.xz != a.end.xz);
            const bool movedB = any(pair.bEnd.xz != b.end.xz);
            if (!movedA && !movedB) continue;
            if (!changed) {
                precise float2 deltaA = pair.aEnd.xz - a.end.xz;
                precise float2 deltaB = pair.bEnd.xz - b.end.xz;
                precise float moved = LegionBodyHypot(deltaA.x, deltaA.y) + LegionBodyHypot(deltaB.x, deltaB.y);
                if (moved > 0.00001f) changed = true;
            }
            if (movedA) {
                a.end = pair.aEnd;
                hardBodyX[ai] = pair.aEnd.x;
                hardBodyZ[ai] = pair.aEnd.z;
            }
            if (movedB) {
                hardBodyX[bi] = pair.bEnd.x;
                hardBodyZ[bi] = pair.bEnd.z;
            }
        }
    }
    return true;
}
#endif

[numthreads(HardBodyLaneCount, 1, 1)]
void main(uint lane : SV_GroupIndex) {
    if (rowCount == 0u || rowCount > HardBodyCapacity) return;
    const bool traceEnabled = (options & HardBodyWriteTrace) != 0u;
#if LEGION_HARD_X_COMPONENTS
    // Keep a single CPU-ordered event stream for all exact/trace modes.
    const bool componentsEnabled = (options & (HardBodyForceCpuSeed | HardBodyWriteTrace)) == 0u;
#endif
    if (lane == 0u) {
        const uint supported = HardBodyRequireMotorAudit | HardBodyForceCpuSeed | HardBodyWriteTrace;
        hardBodyRejected = (options & ~supported) != 0u ? 1u : 0u;
        hardBodyChanged = 1u;
#if LEGION_HARD_X_COMPONENTS && defined(LEGION_HARD_COMPONENT_WITNESS)
        if (componentsEnabled) {
            hardBodyTrace[0] = 0u; // passes that entered the partitioned solve
            hardBodyTrace[1] = 0u; // passes with at least two disjoint live ranges
            hardBodyTrace[2] = 0u; // maximum disjoint range count
            hardBodyTrace[3] = 0u; // sum of those counts across active passes
        }
#endif
        [branch]
        if (traceEnabled) {
            hardBodyAcceptedCorrections = 0u;
            hardBodyTrace[2] = 0u;
            hardBodyTrace[3] = 0u;
        }
    }
    GroupMemoryBarrierWithGroupSync();

    for (uint seedIndex = lane; seedIndex < rowCount; seedIndex += HardBodyLaneCount) {
        const BodySolveRow row = hardBodyRows[seedIndex];
        float3 root;
        const bool seedValid = HardBodyReadSeed(row, root);
        const LegionHardBody body = HardBodyMakeBody(row, root);
        if (!seedValid || row.flags != 0u || !LegionBodyValid(body)) {
            InterlockedOr(hardBodyRejected, 1u);
        }
        hardBodyX[seedIndex] = root.x;
        hardBodyY[seedIndex] = root.y;
        hardBodyZ[seedIndex] = root.z;
        hardBodyEntity[seedIndex] = row.entity;
    }
    GroupMemoryBarrierWithGroupSync();

    uint sortCount = 1u;
    while (sortCount < rowCount) sortCount <<= 1u;

    [loop]
    for (uint passIndex = 0u; passIndex < 8u; ++passIndex) {
        // SM 5.1 conservatively treats groupshared loads as varying. Keep
        // synchronization outside the work predicates even though every
        // lane sees the same state after the previous pass barrier.
        const bool active = hardBodyRejected == 0u && hardBodyChanged != 0u && rowCount >= 2u;

        if (active) {
            for (uint boundIndex = lane; boundIndex < sortCount; boundIndex += HardBodyLaneCount) {
                hardBodyOrder[boundIndex] = boundIndex;
                if (boundIndex < rowCount) {
                    const BodySolveRow row = hardBodyRows[boundIndex];
                    const float endX = hardBodyX[boundIndex];
                    precise float lower = min(row.start.x, endX) - row.radius;
                    precise float upper = max(row.start.x, endX) + row.radius;
                    hardBodyMinX[boundIndex] = lower;
                    hardBodyMaxX[boundIndex] = upper;
                }
            }
        }
        GroupMemoryBarrierWithGroupSync();

        // Each lane owns one complete compare/exchange pair per stage.
        // No two lanes touch the same slots until the next group barrier.
        [loop]
        for (uint width = 2u; width <= sortCount; width <<= 1u) {
            [loop]
            for (uint stride = width >> 1u; stride > 0u; stride >>= 1u) {
                if (active) {
                    for (uint pair = lane; pair < sortCount / 2u; pair += HardBodyLaneCount) {
                        const uint first = (pair & (stride - 1u)) | ((pair & ~(stride - 1u)) << 1u);
                        const uint second = first | stride;
                        const uint a = hardBodyOrder[first], b = hardBodyOrder[second];
                        const bool ascending = (first & width) == 0u;
                        if (ascending ? HardBodyBefore(b, a) : HardBodyBefore(a, b)) {
                            hardBodyOrder[first] = b;
                            hardBodyOrder[second] = a;
                        }
                    }
                }
                GroupMemoryBarrierWithGroupSync();
            }
        }

#if LEGION_HARD_X_COMPONENTS
        if (componentsEnabled) {
            if (active && lane == 0u) {
                HardBodyBuildComponents(rowCount);
#if defined(LEGION_HARD_COMPONENT_WITNESS)
                hardBodyTrace[0] += 1u;
                hardBodyTrace[1] += hardBodyComponentCount >= 2u ? 1u : 0u;
                hardBodyTrace[2] = max(hardBodyTrace[2], hardBodyComponentCount);
                hardBodyTrace[3] += hardBodyComponentCount;
#endif
            }
            // Every lane reaches this barrier, including inactive and idle
            // lanes. The only enclosing condition is a batch constant.
            GroupMemoryBarrierWithGroupSync();
            if (active) {
                for (uint slot = lane; slot < hardBodyComponentCount; slot += HardBodyLaneCount) {
                    const uint range = hardBodyComponentRanges[slot];
                    bool changed;
                    const bool valid = HardBodyResolveComponent(range & HardBodyComponentRankMask,
                        range >> HardBodyComponentRankBits, changed);
                    if (!valid) InterlockedOr(hardBodyRejected, 1u);
                    if (changed) InterlockedOr(hardBodyChanged, 1u);
                }
            }
        } else
#endif
        if (active && lane == 0u) HardBodyResolvePass(rowCount, passIndex, traceEnabled);
        GroupMemoryBarrierWithGroupSync();
    }

    [branch]
    if (traceEnabled && lane == 0u) {
        const uint total = hardBodyAcceptedCorrections;
        hardBodyTrace[0] = min(total, HardBodyTraceMaxRecords);
        hardBodyTrace[1] = total;
    }

    for (uint resultIndex = lane; resultIndex < rowCount; resultIndex += HardBodyLaneCount) {
        const BodySolveRow row = hardBodyRows[resultIndex];
        MotionResult result = (MotionResult)0;
        result.root = float3(hardBodyX[resultIndex], hardBodyY[resultIndex], hardBodyZ[resultIndex]);
        result.entity = row.entity;
        result.generation = row.generation;
        if (hardBodyRejected == 0u) {
            result.flags |= HardBodyValid;
            float3 seed;
            HardBodyReadSeed(row, seed);
            if (any(seed.xz != result.root.xz)) result.flags |= HardBodyMoved;
            if (all(isfinite(row.reference)) && all(abs(result.root - row.reference) <= HardBodyAuditPositionMetres)) {
                result.flags |= HardBodyAuditMatch;
            }
        } else {
            // No usable result when any member is unsupported. The CPU
            // anchor is for receipt inspection only, not a partial solve.
            result.root = row.end;
        }
        hardBodyResults[resultIndex] = result;
    }
}
