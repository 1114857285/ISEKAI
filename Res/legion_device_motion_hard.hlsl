#include "legion_device_motion_common.hlsli"
groupshared uint devicePlayerId;
#define LEGION_BODY_PINNED_ACTOR_ID devicePlayerId
#define LEGION_BODY_OPEN_REGION
#include "legion_resident_body_math.hlsli"

// Immutable, unique resident indices, including stationary units and player.
// Death/flight never change the mapping; the GPU admits live rows each step.
StructuredBuffer<uint> deviceHardRows : register(t2);

// As in legion_resident_hard_body_cs, each connected component of the frozen
// X spans has a unique owner. No two active lanes can update the same root.
// Keep the live Z filter in shared memory, avoiding random 576-byte actor rows
// for candidates that cannot touch. 7*1024 + 2*128 + 2 DWORDs < 32 KiB.
static const uint DeviceHardCapacity = 1024u;
static const uint DeviceHardWidth = 128u;
static const uint RowsPerLane = DeviceHardCapacity / DeviceHardWidth;
// Reuse both X arrays after partitioning. Each phase is separated by a group
// barrier; masks need no extra global buffer or additional 8 KiB of TGSM.
groupshared float minXOrPassZ[DeviceHardCapacity];
groupshared uint maxXOrNeighbors[DeviceHardCapacity];
groupshared float liveX[DeviceHardCapacity], liveZ[DeviceHardCapacity];
groupshared float initialZ[DeviceHardCapacity], bodyRadius[DeviceHardCapacity];
groupshared uint ranks[DeviceHardCapacity];
groupshared uint clearBits[DeviceHardWidth], rankPrefix[DeviceHardWidth];
groupshared uint changed;

float DeviceOpenReach(float radius) { return 4.0f * radius; }

// Same world and same expanded XZ slabs as MotionSweep. Ignoring height
// makes this conservative even if the actor snapped to different ground.
// Only certify local space: blockers outside it still affect longer pushes.
bool DeviceOpenRegion(LegionUnit actor) {
    if (SiegeWorld(worldCount)) return false;
    const float reach = DeviceOpenReach(actor.radius);
    [loop] for (uint k = 0u; k < worldCount; ++k) {
        const MotionBody obstacle = motionBodies[k];
        if (obstacle.role != 1u) continue;
        const float2 extent = obstacle.half.xz + actor.radius;
        const float2 delta = abs(actor.startRoot.xz - obstacle.center.xz);
        const float2 guard = 32.0f * 1.1920928955078125e-7f *
            (abs(actor.startRoot.xz) + abs(obstacle.center.xz) + extent + reach + 1.0f);
        if (all(delta <= extent + reach + guard)) return false;
    }
    return true;
}

bool DeviceHardBefore(uint left, uint right) {
    const float x = minXOrPassZ[left], y = minXOrPassZ[right];
    bool before = x < y;
    if (x == y) {
        before = left < right;
        [branch] if (x != MotionFloatMax)
            before = units[deviceHardRows[left]].id < units[deviceHardRows[right]].id;
    }
    return before;
}

// Most frozen X neighbours are on another rank of the army. Test short runs
// in parallel before entering each serial dependency chain. Low 10 bits hold
// the EXACT X span (up to 1023); 22 speculative bits accelerate its prefix.
// Beyond the prefix nothing is dropped, even when all actors share one X.
static const uint SpanMask = 1023u, PrefixSize = 22u;
static const float ZMargin = 0.25f; // proof slack in radii, not a collision radius
uint DeviceBuildNeighbors(uint rank, uint ai) {
    const float right = asfloat(maxXOrNeighbors[ai]);
    const uint stop = min(hardCount, rank + 1u + PrefixSize);
    uint bits = 0u, j = rank + 1u;
    [loop] for (; j < stop; ++j) {
        const uint bi = ranks[j];
        if (minXOrPassZ[bi] > right) break;
        const float start = initialZ[ai] - initialZ[bi];
        const float finish = liveZ[ai] - liveZ[bi];
        const float radius = bodyRadius[ai] + bodyRadius[bi];
        const float guard = (abs(start) + abs(finish) + radius + 1.0f) * 16.0f * 1.1920928955078125e-7f;
        const float limit = radius * (1.0f + ZMargin) + guard;
        // Both ends of the sweep must be separated on the SAME side.
        if (!((start > limit && finish > limit) || (start < -limit && finish < -limit)))
            bits |= 1u << (j - rank - 1u);
    }
    if (j == stop) {
        uint last = hardCount;
        [loop] while (j < last) {
            const uint middle = (j + last) >> 1u;
            if (minXOrPassZ[ranks[middle]] <= right) j = middle + 1u;
            else last = middle;
        }
    }
    return (j - rank - 1u) | (bits << 10u);
}

// The full narrow phase reads the immutable parts of the row only on a Z
// candidate. No UAV writes occur until every component has retired.
LegionHardBody DeviceLoadBody(uint i) {
    const uint row = deviceHardRows[i];
    LegionHardBody body;
    body.id = units[row].id;
    body.actorRow=row;
    body.start = units[row].startRoot;
    body.end = float3(liveX[i], units[row].root.y, liveZ[i]);
    body.radius = bodyRadius[i];
    body.height = units[row].height;
    const uint clear = clearBits[i % DeviceHardWidth] >> (i / DeviceHardWidth);
    body.openReach = (clear & 1u) != 0u ? DeviceOpenReach(body.radius) : 0.0f;
    return body;
}

void DeviceSolveComponent(uint first) {
    bool moved = false;
    uint resumeMasksAt = first;
    uint through = first;
    [loop] for (uint i = first; i <= through; ++i) {
        const uint ai = ranks[i];
        const uint neighbors = maxXOrNeighbors[ai];
        const uint span = neighbors & SpanMask;
        through = max(through, i + span);
        uint bits = neighbors >> 10u;
        bool useMask = i >= resumeMasksAt;
        if (span == 0u || (useMask && bits == 0u && span <= PrefixSize)) continue;
        LegionHardBody a = DeviceLoadBody(ai);
        uint offset = 1u;
        [loop] while (offset <= span) {
            if (useMask && offset <= PrefixSize) {
                if (!bits) {
                    offset = PrefixSize + 1u;
                    continue;
                }
                offset = 1u + firstbitlow(bits);
                bits &= bits - 1u;
            }
            const uint j = i + offset;
            ++offset;
            const uint bi = ranks[j];
            LegionHardBody zTest = (LegionHardBody)0;
            zTest.start.z = initialZ[bi];
            zTest.end.z = liveZ[bi];
            zTest.radius = bodyRadius[bi];
            [branch] if (!LegionBodySweptZMayTouch(a, zTest)) continue;
            const LegionHardBody b = DeviceLoadBody(bi);
            const LegionHardPair pair = LegionBodyResolveOrdinaryPair(a, b, worldCount, true, false);
            if (pair.supported == 0u || !(pair.contact.correction > 0.0001f)) continue;
            const float2 da = pair.aEnd.xz - a.end.xz, db = pair.bEnd.xz - b.end.xz;
            if (!moved) moved = LegionBodyHypot(da.x, da.y) + LegionBodyHypot(db.x, db.y) > 0.00001f;
            // If A escapes its certified Z range, scan the rest of A's row.
            // If B escapes, scan every subsequent row through B inclusive:
            // after that, no remaining pair in this pass can reference B.
            // Only the owning lane changes endpoints, so no cross-lane retry.
            if (abs(pair.aEnd.z - minXOrPassZ[ai]) > ZMargin * a.radius) useMask = false;
            if (abs(pair.bEnd.z - minXOrPassZ[bi]) > ZMargin * b.radius)
                resumeMasksAt = max(resumeMasksAt, j + 1u);
            // The next pair must see both corrected endpoints immediately.
            a.end = pair.aEnd;
            liveX[bi] = pair.bEnd.x;
            liveZ[bi] = pair.bEnd.z;
        }
        liveX[ai] = a.end.x;
        liveZ[ai] = a.end.z;
    }
    if (moved) InterlockedOr(changed, 1u);
}

[numthreads(DeviceHardWidth,1,1)]
void main(uint lane : SV_GroupIndex) {
    if (hardCount < 2u || hardCount > DeviceHardCapacity || actorCount != unitCount + 1u || !(dt > 0.0f)) return;
    uint sortCount = 1u;
    while (sortCount < hardCount) sortCount <<= 1u;
    const uint firstRank = lane * RowsPerLane;
    const uint rankEnd = min(firstRank + RowsPerLane, hardCount);
    if (lane == 0u) {
        devicePlayerId = units[unitCount].id;
        changed = 1u;
    }
    uint mask = 0u;
    [loop] for (uint i = lane; i < sortCount; i += DeviceHardWidth) {
        bodyRadius[i] = 0.0f;
        minXOrPassZ[i] = MotionFloatMax;
        if (i >= hardCount) continue;
        const uint row = deviceHardRows[i];
        if (row >= actorCount) continue;
        const LegionUnit actor = units[row];
        if (!(actor.hp > 0.0f) || actor.airRemaining > 0.0f ||
            (actor.stateFlags & (DeviceMotionFormationCrowd | DeviceMotionStartedAirborne | 0x10000u)) != 0u) continue;
        liveX[i] = actor.root.x;
        liveZ[i] = actor.root.z;
        initialZ[i] = actor.startRoot.z;
        bodyRadius[i] = actor.radius;
        if (DeviceOpenRegion(actor)) mask |= 1u << (i / DeviceHardWidth);
    }
    clearBits[lane] = mask;
    GroupMemoryBarrierWithGroupSync();

    // Bitonic stages and barriers are uniform across the single cohort group.
    // On SM5 groupshared predicates cannot enclose a synchronization point.
    [loop] for (uint passIndex = 0u; passIndex < 8u; ++passIndex) {
        const bool active = changed != 0u;
        if (active) {
            [loop] for (uint i = lane; i < sortCount; i += DeviceHardWidth) {
                ranks[i] = i;
                if (!(bodyRadius[i] > 0.0f)) continue;
                const float start = units[deviceHardRows[i]].startRoot.x;
                minXOrPassZ[i] = min(start, liveX[i]) - bodyRadius[i];
                maxXOrNeighbors[i] = asuint(max(start, liveX[i]) + bodyRadius[i]);
            }
        }
        GroupMemoryBarrierWithGroupSync();
        [loop] for (uint width = 2u; width <= sortCount; width <<= 1u) {
            [loop] for (uint stride = width >> 1u; stride != 0u; stride >>= 1u) {
                if (active) {
                    [loop] for (uint p = lane; p < sortCount / 2u; p += DeviceHardWidth) {
                        const uint lo = (p & (stride - 1u)) | ((p & ~(stride - 1u)) << 1u);
                        const uint hi = lo | stride;
                        const uint a = ranks[lo], b = ranks[hi];
                        const bool ascending = (lo & width) == 0u;
                        if (DeviceHardBefore(ascending ? b : a, ascending ? a : b)) {
                            ranks[lo] = b;
                            ranks[hi] = a;
                        }
                    }
                }
                GroupMemoryBarrierWithGroupSync();
            }
        }
        // Row i reaches every following rank up to i + span inclusive.
        // First collapse each lane's contiguous ranks, then scan at most
        // 128 block maxima instead of walking the whole roster on lane zero.
        if (active) {
            uint reach = 0u;
            [loop] for (uint rank = firstRank; rank < rankEnd; ++rank) {
                const uint index = ranks[rank];
                uint neighbors = 0u;
                if (minXOrPassZ[index] != MotionFloatMax)
                    neighbors = DeviceBuildNeighbors(rank, index);
                maxXOrNeighbors[index] = neighbors;
                reach = max(reach, rank + 1u + (neighbors & SpanMask));
            }
            rankPrefix[lane] = reach;
        }
        GroupMemoryBarrierWithGroupSync();
        if (active && lane == 0u) {
            uint exclusive = 0u;
            const uint blocks = (hardCount + RowsPerLane - 1u) / RowsPerLane;
            [loop] for (uint b = 0u; b < blocks; ++b) {
                const uint reach = rankPrefix[b];
                rankPrefix[b] = exclusive;
                exclusive = max(exclusive, reach);
            }
            changed = 0u;
        }
        GroupMemoryBarrierWithGroupSync();
        uint starts = 0u;
        if (active) {
            uint covered = rankPrefix[lane];
            [loop] for (uint k = firstRank; k < rankEnd; ++k) {
                const uint span = maxXOrNeighbors[ranks[k]] & SpanMask;
                if (k >= covered && span > 0u) starts |= 1u << (k - firstRank);
                covered = max(covered, k + 1u + span);
            }
            [loop] for (uint body = lane; body < hardCount; body += DeviceHardWidth) {
                if (bodyRadius[body] > 0.0f) minXOrPassZ[body] = liveZ[body];
            }
        }
        GroupMemoryBarrierWithGroupSync();
        [loop] while (starts) {
            DeviceSolveComponent(firstRank + firstbitlow(starts));
            starts &= starts - 1u;
        }
        GroupMemoryBarrierWithGroupSync();
    }
    [loop] for (uint outIndex = lane; outIndex < hardCount; outIndex += DeviceHardWidth) {
        if (bodyRadius[outIndex] <= 0.0f) continue;
        const uint row = deviceHardRows[outIndex];
        if (row < unitCount) units[row].root.xz = float2(liveX[outIndex], liveZ[outIndex]);
    }
}
