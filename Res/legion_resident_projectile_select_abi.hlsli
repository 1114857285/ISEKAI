#ifndef ISEKAI_LEGION_RESIDENT_PROJECTILE_SELECT_ABI
#define ISEKAI_LEGION_RESIDENT_PROJECTILE_SELECT_ABI

// Internal cs_5_0 structured-buffer ABI (all fields 32-bit, byte strides below).
// One chronology-complete *device-produced* row per advancing flight, after
// native lifetime debit. No CPU candidate upload, world ray, or damage sink.
// See LegionResidentProjectileOrder.h for the independent CPU contract.
struct ProjectileSelectKey { // 32 B
    uint entity, generation, creationLo, creationHi;
    uint stepLo, stepHi, phaseToken, worldRevision;
};

struct ProjectileSelectQuery { // t0, 64 B
    ProjectileSelectKey key;
    uint flightOrdinal, segmentRevision, candidateOffset, candidateCount;
    float travelMeters;
    uint published, reserved0, reserved1;
};

struct ProjectileSelectFlight { // t1, 48 B (current resident flight identity)
    ProjectileSelectKey key;
    uint segmentRevision, knownAndTraceable, reserved0, reserved1;
};

static const uint ProjectileCandidateSolid = 1u;
static const uint ProjectileCandidateTerrain = 2u;
static const uint ProjectileCandidateActor = 3u;
static const uint ProjectileCandidateBodyWithAccess = 1u;
static const uint ProjectileCandidateGuardWithAccess = 2u;

struct ProjectileSelectCandidate { // t2, 80 B
    ProjectileSelectKey key;
    uint sourceOrdinal, flightOrdinal, segmentRevision, kind;
    uint actorOrdinal, subjectLo, subjectHi, actorRevision;
    float worldMeters, bodyT, guardT;
    uint flags;
    // Solid/Terrain: subjectLo/Hi = raw native 64-bit Physics owner key;
    // actorOrdinal/actorRevision/flags = 0. Preserve unnormalized meters.
    // Actor: subjectLo/Hi = actor entity/generation, actorOrdinal = resident
    // actor table index; use both hit fractions on THIS SAME actor row.
};

static const uint ProjectileActorKnown = 1u;
static const uint ProjectileActorEligible = 2u; // live hurtbox + combat alive
static const uint ProjectileActorGuardEligible = 4u; // live shield state, not geometry/access

struct ProjectileSelectActor { // t3, 32 B (current live metadata)
    uint entity, generation, revision, flags;
    float invulnerableRemaining;
    uint stepLo, stepHi, phaseToken;
};

static const uint ProjectileContactNone = 0u;
static const uint ProjectileContactSolid = 1u;
static const uint ProjectileContactTerrain = 2u;
static const uint ProjectileContactBody = 4u;
static const uint ProjectileContactGuard = 5u;
// Match the corresponding C++ CommitLane values. 3 is the optional native
// Screen lane and deliberately outside the original legion shader scope.
static const uint ProjectileLaneRequery = 0u;
static const uint ProjectileLaneContinue = 1u;
static const uint ProjectileLaneWorld = 2u;
static const uint ProjectileLaneIFrame = 4u;
static const uint ProjectileLaneGuard = 5u;
static const uint ProjectileLaneBody = 6u;
static const uint ProjectileRememberTargetId = 1u;
static const uint ProjectileExpireAfterCommit = 2u;

static const uint ProjectileSelectOk = 0u;
static const uint ProjectileSelectBadQuery = 1u;
static const uint ProjectileSelectStaleFlight = 2u;
static const uint ProjectileSelectBadRange = 3u;
static const uint ProjectileSelectBadSourceOrder = 4u;
static const uint ProjectileSelectBadSample = 5u;
static const uint ProjectileSelectStaleActor = 6u;

struct ProjectileSelectResult { // u0, 80 B
    ProjectileSelectKey key;
    uint status, kind, lane, flags;
    uint queryOrdinal, candidateRow, subjectLo, subjectHi;
    float hitT, worldMeters;
    uint actorOrdinal, segmentRevision;
    // Only status==Ok can flow to a sink. Absolute candidateRow points to the
    // original producer's contact/access/visual data. World owner is NOT an
    // entity generation key. Actor results keep both identity and ordinal.
};

bool ProjectileSelectSameKey(ProjectileSelectKey a, ProjectileSelectKey b) {
    return a.entity != 0u && a.entity == b.entity && a.generation == b.generation &&
        a.creationLo == b.creationLo && a.creationHi == b.creationHi &&
        a.stepLo == b.stepLo && a.stepHi == b.stepHi &&
        a.phaseToken == b.phaseToken && a.worldRevision == b.worldRevision;
}

#endif
