#include "legion_resident_projectile_body_abi.hlsli"
#define LEGION_PROJECTILE_CELL_ORDER_CAPACITY 256
#define LEGION_PROJECTILE_CELL_ORDER_SOURCE_CAPACITY 4096
#include "legion_resident_projectile_cell_order.hlsli"
#define LEGION_PROJECTILE_GEOMETRY_BUILD
#include "legion_resident_projectile_geometry.hlsli"
#include "legion_resident_projectile_candidate_diagnostic_abi.hlsli"

static const uint CandidateScopeRequired = 1u, CandidateScopeAlwaysIneligible = 2u, CandidateScopeNativePlayer = 4u;
// The native marker is never accepted as a resident geometry shape.
static const uint CandidateSeedNativePlayer = 4u;
// Lower bits 1, 2, 4 are used unmodified by the cell-order collector.
static const uint CandidatesUnknownScope = 8u, CandidatesStaleGeometry = 16u, CandidatesGeometryUnavailable = 32u,
    CandidatesInvalidCapacity = 64u, CandidatesInvalidSegment = 128u, CandidatesCoverageMismatch = 256u,
    CandidatesNativePlayerOverlap = 512u,
    CandidatesComplete = 0x80000000u;
static const uint CandidateLaneCount = 64u;

struct ProjectileCandidateActorScope { // 48 B
    uint entity, generation, actorOrdinal, flags;
    uint2 step, visit;
    uint epoch, revision, phaseToken, reserved;
};

struct ProjectileCandidatesResult { // 80 B
    ProjectileSelectKey key;
    uint segmentOrdinal, segmentRevision, status, count;
    uint observedCount, entryBase, owner, actorCount;
    uint2 visit;
    uint epoch, reserved;
};

cbuffer ProjectileCandidatesDispatch : register(b0) {
    uint segmentBase, segmentCount, actorCount, reservedDispatch0;
    uint2 step, visit;
    uint epoch, revision, phaseToken, reservedDispatch1;
};

StructuredBuffer<ProjectileBodySegment> candidateSegments : register(t0);
StructuredBuffer<LegionProjectileGeometryRow> candidateGeometry : register(t1);
StructuredBuffer<ProjectileCandidateActorScope> candidateActorScope : register(t2);
StructuredBuffer<LegionProjectileGeometrySeed> candidateGeometryWitness : register(t3); // same immutable v40 seeds/96 B
RWStructuredBuffer<ProjectileCandidatesResult> candidateResults : register(u0);
RWStructuredBuffer<LegionProjectileCellEntry> candidateEntries : register(u1);
RWStructuredBuffer<ProjectileCandidateDiagnostic> candidateDiagnostics : register(u2);
groupshared uint candidateFirstGeometryFailure;
groupshared uint candidateFirstMissingGeometry, candidateFirstCrossing;

uint CandidateScopeAction(ProjectileCandidateActorScope scope, uint ordinal, uint sourceOwner, uint2 currentStep,
    uint2 currentVisit, uint currentEpoch, uint currentRevision, uint currentPhase) {
    const bool current = scope.entity && scope.generation && scope.actorOrdinal == ordinal && all(scope.step == currentStep) &&
        all(scope.visit == currentVisit) && scope.epoch == currentEpoch && scope.revision == currentRevision &&
        scope.phaseToken == currentPhase && scope.reserved == 0u;
    uint status = CandidatesUnknownScope;
    if (current && (scope.flags == 0u || scope.flags == CandidateScopeRequired ||
        scope.flags == CandidateScopeAlwaysIneligible || scope.flags == CandidateScopeNativePlayer)) {
        // The native self-exclusion requires only the actual source owner ID.
        // Still check a flagged player's independent witness identity.
        if (scope.flags == CandidateScopeNativePlayer) status = CandidateScopeNativePlayer;
        else if (scope.entity == sourceOwner || scope.flags == CandidateScopeAlwaysIneligible) status = 0u;
        else if (scope.flags == CandidateScopeRequired) status = CandidateScopeRequired;
    }
    return status;
}

uint CandidateGeometryStatus(LegionProjectileGeometryRow row, ProjectileCandidateActorScope scope) {
    const bool current = row.entity == scope.entity && row.generation == scope.generation && row.actorOrdinal == scope.actorOrdinal &&
        all(row.step == scope.step) && all(row.visit == scope.visit) && row.epoch == scope.epoch &&
        row.revision == scope.revision && row.phaseToken == scope.phaseToken && row.reserved == 0u;
    const bool ready = (row.flags & (LegionGeometryReady | LegionGeometryBoundPose)) == (LegionGeometryReady | LegionGeometryBoundPose) &&
        !(row.flags & ~(LegionGeometryReady | LegionGeometryExactRoot | LegionGeometryCellParity | LegionGeometryBoundPose)) &&
        row.residentIndex < LEGION_PROJECTILE_CELL_ORDER_SOURCE_CAPACITY && row.life != 0xffffffffu;
    return !current ? CandidatesStaleGeometry : ready ? 0u : CandidatesGeometryUnavailable;
}

uint CandidateChangedCoverage(LegionProjectileCellRect query, LegionProjectileGeometryRow geometry,
    LegionProjectileGeometrySeed witness) {
    const LegionProjectileCellRect device = {geometry.cells.x, geometry.cells.y, geometry.cells.z, geometry.cells.w};
    const LegionProjectileCellRect native = {witness.cells.x, witness.cells.y, witness.cells.z, witness.cells.w};
    const bool bound = witness.entity == geometry.entity && witness.generation == geometry.generation &&
        witness.residentIndex == geometry.residentIndex && witness.motionIndex != 0xffffffffu &&
        (witness.flags & LegionGeometrySeedShape) && !(witness.flags & ~(LegionGeometrySeedShape | LegionGeometrySeedShield));
    const bool valid = bound && LegionProjectileCellRectValid(query) && LegionProjectileCellRectValid(device) &&
        LegionProjectileCellRectValid(native);
    LegionProjectileCellEntry unused;
    const bool deviceOverlap = LegionProjectileCellFirstOverlap(query, device, geometry.actorOrdinal, 0u, unused);
    const bool nativeOverlap = LegionProjectileCellFirstOverlap(query, native, geometry.actorOrdinal, 0u, unused);
    // The frozen native bounds are a comparison witness, never an insertion
    // source. Proving disjointness in both domains admits this absence; either
    // overlap with unproved parity invalidates the whole candidate receipt.
    return valid && !deviceOverlap && !nativeOverlap ? 0u : CandidatesCoverageMismatch;
}

uint CandidateNativePlayerCoverage(LegionProjectileCellRect query, ProjectileCandidateActorScope scope,
    LegionProjectileGeometrySeed witness, uint sourceOwner) {
    const uint requiredFlags = LegionGeometrySeedShape | CandidateSeedNativePlayer;
    bool identity = scope.flags == CandidateScopeNativePlayer && witness.entity == scope.entity &&
        witness.generation == scope.generation && (witness.flags & requiredFlags) == requiredFlags &&
        !(witness.flags & ~(requiredFlags | LegionGeometrySeedShield)) &&
        witness.motionIndex == 0xffffffffu && witness.residentIndex == 0xffffffffu;
    uint status = CandidatesUnknownScope;
    if (identity) {
        // This explicitly CPU-owned player has no device motion result. Use
        // the same-phase native shape only to prove a safe exclusion, never
        // to synthesize a device hit row or to grant an unbound soldier a pass.
        LegionProjectileGeometrySeed shape = witness;
        shape.flags &= ~CandidateSeedNativePlayer;
        float3 center, half;
        int4 cells;
        const uint shapeStatus = LegionProjectileGeometryBounds(shape, shape.root, center, half, cells);
        const LegionProjectileCellRect native = {witness.cells.x, witness.cells.y, witness.cells.z, witness.cells.w};
        status = CandidatesGeometryUnavailable;
        if (shapeStatus == LegionGeometryPoseBound && LegionProjectileCellRectValid(query) && LegionProjectileCellRectValid(native)) {
            status = CandidatesCoverageMismatch;
            if (all(cells == witness.cells)) {
                LegionProjectileCellEntry unused;
                const bool overlap = LegionProjectileCellFirstOverlap(query, native, scope.actorOrdinal, 0u, unused);
                status = overlap && scope.entity != sourceOwner ? CandidatesNativePlayerOverlap : 0u;
            }
        }
    }
    return status;
}

void CandidateNoteGeometryFailure(uint ordinal, uint status, bool crossGrid, bool diagnostics) {
    InterlockedOr(legionProjectileCellStatus, status);
    InterlockedMin(candidateFirstGeometryFailure, ordinal);
    if (diagnostics) {
        if (status & (CandidatesStaleGeometry | CandidatesGeometryUnavailable)) InterlockedMin(candidateFirstMissingGeometry, ordinal);
        if (crossGrid) InterlockedMin(candidateFirstCrossing, ordinal);
    }
}

void CandidateOfferActor(LegionProjectileCellRect query, uint ordinal, uint sourceOwner, bool diagnostics) {
    const ProjectileCandidateActorScope scope = candidateActorScope[ordinal];
    const uint action = CandidateScopeAction(scope, ordinal, sourceOwner, step, visit, epoch, revision, phaseToken);
    if (action == CandidatesUnknownScope) InterlockedOr(legionProjectileCellStatus, action);
    else if (action == CandidateScopeNativePlayer) {
        const uint status = CandidateNativePlayerCoverage(query, scope, candidateGeometryWitness[ordinal], sourceOwner);
        if (status) CandidateNoteGeometryFailure(ordinal, status, false, diagnostics);
    }
    else if (action == CandidateScopeRequired) {
        // Every other non-excluded actor needs an actual body/guard envelope,
        // even if a CPU witness, stale transform or missing root looks far away.
        const LegionProjectileGeometryRow row = candidateGeometry[ordinal];
        const uint status = CandidateGeometryStatus(row, scope);
        if (status) CandidateNoteGeometryFailure(ordinal, status, false, diagnostics);
        else if (!(row.flags & LegionGeometryCellParity)) {
            const uint coverage = CandidateChangedCoverage(query, row, candidateGeometryWitness[ordinal]);
            if (coverage) CandidateNoteGeometryFailure(ordinal, coverage, true, diagnostics);
        }
        else {
            const LegionProjectileCellRect bounds = {row.cells.x, row.cells.y, row.cells.z, row.cells.w};
            LegionProjectileCellOffer(query, bounds, ordinal, row.residentIndex);
        }
    }
}

ProjectileCandidateActorWitness CandidateActorDiagnostic(ProjectileCandidateActorScope scope,
    LegionProjectileGeometryRow geometry, LegionProjectileGeometrySeed witness, uint rejectStatus) {
    ProjectileCandidateActorWitness result;
    result.ordinal = scope.actorOrdinal;
    result.entity = scope.entity;
    result.generation = scope.generation;
    result.geometryReason = geometry.reason;
    result.geometryFlags = geometry.flags;
    result.scopeFlags = scope.flags;
    result.seedFlags = witness.flags;
    result.rejectStatus = rejectStatus;
    return result;
}

void CandidateWriteDiagnostic(ProjectileCandidatesResult header, LegionProjectileCellRect query) {
    ProjectileCandidateDiagnostic diagnostic = (ProjectileCandidateDiagnostic)0;
    diagnostic.step = uint2(header.key.stepLo, header.key.stepHi);
    diagnostic.visit = header.visit;
    diagnostic.epoch = header.epoch;
    diagnostic.revision = header.key.worldRevision;
    diagnostic.phaseToken = header.key.phaseToken;
    diagnostic.flightOrdinal = header.segmentOrdinal;
    diagnostic.projectile = header.key.entity;
    diagnostic.projectileGeneration = header.key.generation;
    diagnostic.segmentRevision = header.segmentRevision;

    const uint missing = candidateFirstMissingGeometry;
    if (missing < header.actorCount) {
        const ProjectileCandidateActorScope scope = candidateActorScope[missing];
        const LegionProjectileGeometryRow geometry = candidateGeometry[missing];
        const LegionProjectileGeometrySeed witness = candidateGeometryWitness[missing];
        const uint reason = scope.flags == CandidateScopeNativePlayer ? CandidatesGeometryUnavailable : CandidateGeometryStatus(geometry, scope);
        diagnostic.witnessMask |= CandidateDiagnosticMissing;
        diagnostic.missing = CandidateActorDiagnostic(scope, geometry, witness, reason);
    }
    const uint crossing = candidateFirstCrossing;
    if (crossing < header.actorCount) {
        const ProjectileCandidateActorScope scope = candidateActorScope[crossing];
        const LegionProjectileGeometryRow geometry = candidateGeometry[crossing];
        const LegionProjectileGeometrySeed witness = candidateGeometryWitness[crossing];
        diagnostic.witnessMask |= CandidateDiagnosticCrossing;
        diagnostic.crossing = CandidateActorDiagnostic(scope, geometry, witness, CandidatesCoverageMismatch);
        diagnostic.nativeCells = witness.cells;
        diagnostic.deviceCells = geometry.cells;
        diagnostic.queryCells = int4(query.minX, query.minZ, query.maxX, query.maxZ);
        diagnostic.nativeRootBits = asuint(witness.root);
        diagnostic.nativeMotionIndex = witness.motionIndex;
        diagnostic.deviceRootBits = asuint(geometry.root);
        diagnostic.residentIndex = geometry.residentIndex;
    }
    candidateDiagnostics[header.segmentOrdinal] = diagnostic;
}

[numthreads(64, 1, 1)]
void ProjectileCandidatesMain(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    if (group.y || group.z || group.x >= segmentCount) return;
    const uint segmentOrdinal = segmentBase + group.x;
    uint resultsN, resultStride;
    candidateResults.GetDimensions(resultsN, resultStride);
    if (segmentOrdinal < segmentBase || segmentOrdinal >= resultsN || resultStride != 80u) return;
    uint diagnosticN, diagnosticStride;
    candidateDiagnostics.GetDimensions(diagnosticN, diagnosticStride);
    const bool diagnostics = segmentOrdinal < diagnosticN && diagnosticStride == 192u;

    uint segmentsN, segmentStride, scopeN, scopeStride, geometryN, geometryStride, witnessN, witnessStride, entriesN, entryStride;
    candidateSegments.GetDimensions(segmentsN, segmentStride);
    candidateActorScope.GetDimensions(scopeN, scopeStride);
    candidateGeometry.GetDimensions(geometryN, geometryStride);
    candidateGeometryWitness.GetDimensions(witnessN, witnessStride);
    candidateEntries.GetDimensions(entriesN, entryStride);
    const bool segmentPresent = segmentOrdinal < segmentsN && segmentStride == 80u;
    ProjectileBodySegment segment = (ProjectileBodySegment)0;
    if (segmentPresent) segment = candidateSegments[segmentOrdinal];
    const bool capacity = actorCount <= LEGION_PROJECTILE_CELL_ORDER_SOURCE_CAPACITY &&
        scopeN == actorCount && geometryN == actorCount && witnessN == actorCount &&
        scopeStride == 48u && geometryStride == 112u && witnessStride == 96u &&
        entryStride == 16u && segmentOrdinal < entriesN / LEGION_PROJECTILE_CELL_ORDER_CAPACITY;
    const bool segmentValid = segmentPresent && phaseToken && revision && epoch && any(visit != 0u) &&
        reservedDispatch0 == 0u && reservedDispatch1 == 0u && segment.key.entity && segment.key.generation &&
        (segment.key.creationLo || segment.key.creationHi) && segment.segmentRevision && segment.sourceOwner &&
        all(uint2(segment.key.stepLo, segment.key.stepHi) == step) && segment.key.phaseToken == phaseToken &&
        segment.key.worldRevision == revision && (segment.flags & ProjectileBodyOriginalMode) &&
        !(segment.flags & ~(ProjectileBodyOriginalMode | ProjectileBodyWorldComplete | ProjectileBodyFlightMayGuard)) &&
        isfinite(segment.start.y) && isfinite(segment.end.y);

    LegionProjectileCellRect query;
    const bool queryShape = LegionProjectileCellTryFlight(segment.start, segment.end, segment.radius, query);
    const bool queryReady = capacity && segmentValid && queryShape;
    if (lane == 0u) {
        candidateFirstGeometryFailure = 0xffffffffu;
        candidateFirstMissingGeometry = 0xffffffffu;
        candidateFirstCrossing = 0xffffffffu;
    }
    LegionProjectileCellBegin(lane, CandidateLaneCount, query, queryReady);
    if (queryReady) {
        for (uint actor = lane; actor < actorCount; actor += CandidateLaneCount)
            CandidateOfferActor(query, actor, segment.sourceOwner, diagnostics);
    }

    uint count, observedCount;
    uint status = LegionProjectileCellFinish(lane, CandidateLaneCount, count, observedCount);
    if (!capacity) status |= CandidatesInvalidCapacity;
    if (!segmentValid || !queryShape) status |= CandidatesInvalidSegment;
    // Slab arithmetic is proven by the quotient capacity check above. Do not
    // copy scratch on any failure (even a late scope gap or 257th candidate).
    const uint entryBase = capacity ? segmentOrdinal * LEGION_PROJECTILE_CELL_ORDER_CAPACITY : 0xffffffffu;
    if (status == 0u) {
        for (uint i = lane; i < count; i += CandidateLaneCount)
            candidateEntries[entryBase + i] = legionProjectileCellEntries[i];
    }
    // Header is the only publication record. Future consumers order the
    // resources with a UAV-to-SRV barrier between dispatches before reading.
    DeviceMemoryBarrierWithGroupSync();
    if (lane == 0u) {
        ProjectileCandidatesResult result = (ProjectileCandidatesResult)0;
        result.key = segment.key;
        result.segmentOrdinal = segmentOrdinal;
        result.segmentRevision = segment.segmentRevision;
        result.status = status == 0u ? CandidatesComplete : status;
        result.count = status == 0u ? count : 0u;
        result.observedCount = observedCount;
        result.entryBase = status == 0u ? entryBase : 0xffffffffu;
        result.owner = segment.sourceOwner;
        result.actorCount = actorCount;
        result.visit = visit;
        result.epoch = epoch;
        // On rejection only: the lowest failed actor ordinal, independent of
        // scheduling. Scope identity was already verified before noting it.
        if (status && candidateFirstGeometryFailure < actorCount)
            result.reserved = candidateActorScope[candidateFirstGeometryFailure].entity;
        if (status && diagnostics) CandidateWriteDiagnostic(result, query);
        candidateResults[segmentOrdinal] = result;
    }
}
