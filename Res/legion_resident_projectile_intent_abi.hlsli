#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_INTENT_ABI
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_INTENT_ABI

#include "legion_resident_projectile_world_abi.hlsli"

// Read-only publication guard. The producer supplies ALL unique native actor
// candidates in restored cell/source order (including genuine misses) and
// proves same-step noninterference/captured prefix. Neither zeros nor a flight
// with no actor rows alone attest an exhaustive native candidate set.
struct ProjectileIntentSlice { // t2, 80 B, indexed by flightOrdinal
    ProjectileSelectKey key;
    uint flightOrdinal, segmentRevision, jobOffset, candidateOffset;
    uint candidateCount, published, visitLo, visitHi;
    uint epoch, reserved0, reserved1, reserved2;
};

static const uint ProjectileIntentWorldUnavailable = 7u;
static const uint ProjectileIntentBodyUnavailable = 8u;
static const uint ProjectileIntentGuardUnavailable = 9u;
static const uint ProjectileIntentUnpublished = 10u;

struct ProjectileIntentResult { // u0, 144 B; diagnostic result, NOT gameplay authority
    ProjectileSelectResult selection;
    float3 position; uint positionValid;
    float3 worldNormal; uint worldRole;
    uint worldShape, shaftStatus, rejectedSourceOrdinal, rejectedFlags;
    uint guardTests, guardProbes, guardBlocked, reserved;
    // Miss/Body/IFrame/World positions follow the reference selection.
    // World-only metadata is valid iff selection.lane == World and status Ok.
    // For blocked/unavailable rows, rejected fields describe the failed input,
    // and every tentative prefix is discarded rather than exposed as a miss.
};

#endif
