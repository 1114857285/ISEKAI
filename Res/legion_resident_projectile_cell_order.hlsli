#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_CELL_ORDER_HLSLI
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_CELL_ORDER_HLSLI

// EcsWorld::UpdateCombatProjectiles walks Z, then X, then the native hurtbox
// insertion ordinal at the first shared cell. Geometry/contact time, entity ID
// and nondeterministic GPU append order must not be used as tie-breaks.
struct LegionProjectileCellRect {
    int minX, minZ, maxX, maxZ;
};

struct LegionProjectileCellEntry {
    int firstZ, firstX;
    uint nativeOrdinal;
    uint payload; // independently indexed contact data; never a key component
};

static const uint LegionProjectileCellInvalidOrdinal = 0xffffffffu;

bool LegionProjectileCellRectValid(LegionProjectileCellRect rect) {
    return rect.minX <= rect.maxX && rect.minZ <= rect.maxZ;
}

LegionProjectileCellEntry LegionProjectileCellPadding() {
    const LegionProjectileCellEntry result = {0, 0, LegionProjectileCellInvalidOrdinal, 0};
    return result;
}

bool LegionProjectileCellTryCoordinate(float meters, out int cell) {
    cell = 0;
    const uint magnitude = asuint(meters) & 0x7fffffffu;
    // Native casts floor(meters / 4.0f). Do not cast nonfinite/out-of-range
    // values or resolve an ambiguous CPU/GPU denormal rounding at zero.
    bool valid = magnitude < 0x7f800000u && (magnitude == 0u || magnitude >= 0x01800000u);
    if (valid) {
        const precise float divided = meters * 0.25f;
        valid = divided >= -2147483648.0f && divided < 2147483648.0f;
        if (valid) cell = (int)floor(divided);
    }
    return valid;
}

// Input is the final native X/Z envelope, including any authored guard reach.
bool LegionProjectileCellTryEnvelope(float2 lower, float2 upper, out LegionProjectileCellRect rect) {
    rect = (LegionProjectileCellRect)0;
    bool valid = all(lower <= upper);
    if (valid) {
        const bool x0 = LegionProjectileCellTryCoordinate(lower.x, rect.minX);
        const bool z0 = LegionProjectileCellTryCoordinate(lower.y, rect.minZ);
        const bool x1 = LegionProjectileCellTryCoordinate(upper.x, rect.maxX);
        const bool z1 = LegionProjectileCellTryCoordinate(upper.y, rect.maxZ);
        valid = x0 && z0 && x1 && z1 && LegionProjectileCellRectValid(rect);
    }
    return valid;
}

// a/b are this simulation step's actual endpoints, not a previous visual or
// producer frame. radius is the native effective max(.01f, projectile.radius).
bool LegionProjectileCellTryFlight(float3 a, float3 b, float radius, out LegionProjectileCellRect rect) {
    rect = (LegionProjectileCellRect)0;
    // Match the old predictive transport's bounded admission on raw X/Z
    // endpoints and effective radius; the *expanded* envelope may exceed 1e8.
    bool valid = all(isfinite(a.xz)) && all(isfinite(b.xz)) && isfinite(radius) &&
        all(abs(a.xz) < 1.0e8f) && all(abs(b.xz) < 1.0e8f) && radius >= 0.01f && radius < 1.0e8f;
    if (valid) {
        const precise float2 lower = min(a.xz, b.xz) - radius;
        const precise float2 upper = max(a.xz, b.xz) + radius;
        valid = LegionProjectileCellTryEnvelope(lower, upper, rect);
    }
    return valid;
}

bool LegionProjectileCellFirstOverlap(LegionProjectileCellRect query, LegionProjectileCellRect target,
    uint nativeOrdinal, uint payload, out LegionProjectileCellEntry entry) {
    entry = LegionProjectileCellPadding();
    const int x = max(query.minX, target.minX);
    const int z = max(query.minZ, target.minZ);
    // max(lower) <= min(upper) also rejects an inverted range on either side.
    const bool valid = nativeOrdinal != LegionProjectileCellInvalidOrdinal &&
        x <= min(query.maxX, target.maxX) && z <= min(query.maxZ, target.maxZ);
    if (valid) {
        entry.firstZ = z;
        entry.firstX = x;
        entry.nativeOrdinal = nativeOrdinal;
        entry.payload = payload;
    }
    return valid;
}

bool LegionProjectileCellBefore(LegionProjectileCellEntry a, LegionProjectileCellEntry b) {
    return a.nativeOrdinal != LegionProjectileCellInvalidOrdinal &&
        (b.nativeOrdinal == LegionProjectileCellInvalidOrdinal || (a.firstZ != b.firstZ ? a.firstZ < b.firstZ :
            a.firstX != b.firstX ? a.firstX < b.firstX : a.nativeOrdinal < b.nativeOrdinal));
}

// Optional Shader Model 5 workgroup collector (wave size does not matter).
// Define a power-of-two entry capacity only in callers needing the collector.
// Each group owns one query and must offer ALL source rows for that query;
// a missing/unsupported/stale snapshot requires an unavailable result upstream.
// This helper does not assert actor eligibility, snapshot freshness or a hit.
#ifdef LEGION_PROJECTILE_CELL_ORDER_CAPACITY
#if LEGION_PROJECTILE_CELL_ORDER_CAPACITY < 1 || LEGION_PROJECTILE_CELL_ORDER_CAPACITY > 1024 || (LEGION_PROJECTILE_CELL_ORDER_CAPACITY & (LEGION_PROJECTILE_CELL_ORDER_CAPACITY - 1)) != 0
#error LEGION_PROJECTILE_CELL_ORDER_CAPACITY must be a power of two in [1,1024]
#endif
#ifndef LEGION_PROJECTILE_CELL_ORDER_SOURCE_CAPACITY
#define LEGION_PROJECTILE_CELL_ORDER_SOURCE_CAPACITY 4096
#endif
#if LEGION_PROJECTILE_CELL_ORDER_SOURCE_CAPACITY < 1 || LEGION_PROJECTILE_CELL_ORDER_SOURCE_CAPACITY > 32768
#error LEGION_PROJECTILE_CELL_ORDER_SOURCE_CAPACITY must be in [1,32768]
#endif
#define LEGION_PROJECTILE_CELL_ORDER_SEEN_WORDS ((LEGION_PROJECTILE_CELL_ORDER_SOURCE_CAPACITY + 31) / 32)

static const uint LegionProjectileCellStatusInvalidInput = 1u;
static const uint LegionProjectileCellStatusDuplicate = 2u;
static const uint LegionProjectileCellStatusOverflow = 4u;

groupshared uint legionProjectileCellCount;
groupshared uint legionProjectileCellStatus;
groupshared uint legionProjectileCellSeen[LEGION_PROJECTILE_CELL_ORDER_SEEN_WORDS];
groupshared LegionProjectileCellEntry legionProjectileCellEntries[LEGION_PROJECTILE_CELL_ORDER_CAPACITY];

// queryReady=false on failed conversion, unavailable producer or excess source
// count. Begin/Finish are uniform full-group calls. Only Offer is per-row.
void LegionProjectileCellBegin(uint lane, uint laneCount, LegionProjectileCellRect query, bool queryReady) {
    if (lane == 0) {
        legionProjectileCellCount = 0;
        legionProjectileCellStatus = queryReady && LegionProjectileCellRectValid(query) ? 0u : LegionProjectileCellStatusInvalidInput;
    }
    for (uint i = lane; i < LEGION_PROJECTILE_CELL_ORDER_SEEN_WORDS; i += laneCount) legionProjectileCellSeen[i] = 0;
    GroupMemoryBarrierWithGroupSync();
}

void LegionProjectileCellOffer(LegionProjectileCellRect query, LegionProjectileCellRect target,
    uint nativeOrdinal, uint payload) {
    if (!LegionProjectileCellRectValid(target) || nativeOrdinal >= LEGION_PROJECTILE_CELL_ORDER_SOURCE_CAPACITY) {
        InterlockedOr(legionProjectileCellStatus, LegionProjectileCellStatusInvalidInput);
        return;
    }
    LegionProjectileCellEntry entry;
    if (!LegionProjectileCellFirstOverlap(query, target, nativeOrdinal, payload, entry)) return;
    const uint word = nativeOrdinal >> 5u;
    const uint mask = 1u << (nativeOrdinal & 31u);
    uint prior;
    InterlockedOr(legionProjectileCellSeen[word], mask, prior);
    if ((prior & mask) != 0u) {
        InterlockedOr(legionProjectileCellStatus, LegionProjectileCellStatusDuplicate);
        return;
    }
    uint position;
    InterlockedAdd(legionProjectileCellCount, 1u, position);
    if (position < LEGION_PROJECTILE_CELL_ORDER_CAPACITY) legionProjectileCellEntries[position] = entry;
    else InterlockedOr(legionProjectileCellStatus, LegionProjectileCellStatusOverflow);
}

// Return nonzero for a failed whole query. observedCount is diagnostic only;
// count=0 on failure cannot be reinterpreted as a valid no-contact result.
// A succeeding consumer may read entries[0,count) before reusing group storage.
uint LegionProjectileCellFinish(uint lane, uint laneCount, out uint count, out uint observedCount) {
    GroupMemoryBarrierWithGroupSync();
    const uint status = legionProjectileCellStatus;
    observedCount = legionProjectileCellCount;
    count = status == 0u ? observedCount : 0u;
    // Round *actual* candidate count to next power of two. Sort independent
    // disjoint compare/exchange pairs at each pitch, with one full-group barrier.
    if (count > 1u) {
        const uint padded = 2u << (uint)firstbithigh(count - 1u);
        for (uint i = count + lane; i < padded; i += laneCount) legionProjectileCellEntries[i] = LegionProjectileCellPadding();
        GroupMemoryBarrierWithGroupSync();
        for (uint width = 2u; width <= padded; width <<= 1u) {
            for (uint pitch = width >> 1u; pitch != 0u; pitch >>= 1u) {
                for (uint pairIndex = lane; pairIndex < padded / 2u; pairIndex += laneCount) {
                    const uint low = ((pairIndex & ~(pitch - 1u)) << 1u) | (pairIndex & (pitch - 1u));
                    const uint high = low | pitch;
                    const LegionProjectileCellEntry a = legionProjectileCellEntries[low];
                    const LegionProjectileCellEntry b = legionProjectileCellEntries[high];
                    if ((low & width) == 0u ? LegionProjectileCellBefore(b, a) : LegionProjectileCellBefore(a, b)) {
                        legionProjectileCellEntries[low] = b;
                        legionProjectileCellEntries[high] = a;
                    }
                }
                GroupMemoryBarrierWithGroupSync();
            }
        }
    }
    return status;
}

#undef LEGION_PROJECTILE_CELL_ORDER_SEEN_WORDS
#endif // LEGION_PROJECTILE_CELL_ORDER_CAPACITY
#endif // ISEKAI_LEGION_RESIDENT_PROJECTILE_CELL_ORDER_HLSLI
