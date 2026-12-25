#include "legion_resident_projectile_ordered_commit.hlsli"
#include "legion_resident_projectile_body_math.hlsli"
#include "legion_resident_projectile_geometry.hlsli"
#define LEGION_PROJECTILE_INTENT_WORLD
#include "legion_resident_projectile_world_cs.hlsl"

// Geometry producer only. Stable GPU-input bindings, with the immutable world
// at t6–t8 from the shared cover tracer. Original chronology is the caller's
// complete, unique candidate stream; one writer per candidateRow. This pass
// does not read CPU hit times, current HP/shield charges or selected results.
// Both LOS values are independent of the winning contact and evaluated only
// after their own positive geometry sample. The later ordered fold applies
// current combat life, guard and iframe gates at the appropriate ordinal.

static const uint OrderedSampleTargetDeployed = 1u;
static const uint OrderedSampleNativePlateAbsent = 2u;
static const uint OrderedSampleNativePlateProvided = 4u;
static const uint OrderedSamplePhysicalArrow = 8u;
static const uint OrderedSampleMalformed = 0x80000000u; // not a valid Sample.flags bit

// Keep the Sample ABI stride intact: eligible Unknown-body rows carry a
// numeric diagnostic in bodyT, a field unused by the ordered chooser then.
static const uint SamplePoseBound = 0u, SampleNoHostBinding = 1u, SampleMotionIndexRange = 2u,
    SampleResidentIndexRange = 3u, SampleMotionIdentity = 4u, SampleResidentIdentity = 5u,
    SampleStepMismatch = 6u, SampleVisitMismatch = 7u, SampleEpochMismatch = 8u, SampleParityMissing = 9u,
    SampleNonFiniteRoot = 10u, SampleResidentRootBits = 11u, SampleNativeRootBits = 12u,
    SampleShapeUnavailable = 13u, SampleShapeNumeric = 14u, SampleInvalidFlight = 15u;

struct ProjectileOrderedSampleJob { // t2, 96 B
    ProjectileBodyJob body;
    uint coverSourceOwner, plateIndex, flags, reserved;
};

StructuredBuffer<ProjectileBodySegment> orderedSampleSegments : register(t0); // 80 B
StructuredBuffer<LegionProjectileOrderedFlight> orderedSampleFlights : register(t1); // 80 B
#ifndef LEGION_ORDERED_DEVICE_SAMPLES
StructuredBuffer<ProjectileOrderedSampleJob> orderedSampleJobs : register(t2);
#endif
StructuredBuffer<LegionProjectileGeometryRow> orderedSampleGeometry : register(t3); // 112 B, actorOrdinal
StructuredBuffer<ProjectileGuardPlate> orderedSamplePlates : register(t9); // 176 B, plateIndex
RWStructuredBuffer<LegionProjectileOrderedSample> orderedSamples : register(u0); // 80 B, candidateRow

uint OrderedSampleCover(bool catalogReady, ProjectileWorldCatalog catalog, ProjectileOrderedSampleJob request,
    float3 origin, float3 endpoint) {
    // HasCombatWorldAccess rejects non-deployed target or known denied source
    // before asking the world. An old/missing world must not become clear.
    if (!(request.flags & OrderedSampleTargetDeployed) || request.coverSourceOwner == ProjectileGuardCoverDenied)
        return LegionOrderedMissOrBlocked;
    if (!catalogReady) return LegionOrderedUnknown;
    const uint access = TraceProjectileWorldCover(catalog, origin, endpoint, request.coverSourceOwner, request.body.actorEntity);
    if (access == ProjectileBodyAccessClear) return LegionOrderedHitOrClear;
    if (access == ProjectileBodyAccessBlocked) return LegionOrderedMissOrBlocked;
    return LegionOrderedUnknown;
}

uint OrderedSampleCurrentPose(ProjectileBodyJob job, bool deviceSource, out LegionProjectileGeometryRow geometry) {
    geometry = (LegionProjectileGeometryRow)0;
    if ((!deviceSource && job.motionIndex == 0xffffffffu) || job.residentIndex == 0xffffffffu) return SampleNoHostBinding;
    uint rows, stride;
    orderedSampleGeometry.GetDimensions(rows, stride);
    if (stride != 112u || job.actorOrdinal >= rows) return SampleShapeUnavailable;
    geometry = orderedSampleGeometry[job.actorOrdinal];
    if (geometry.actorOrdinal != job.actorOrdinal || geometry.entity != job.actorEntity ||
        geometry.generation != job.actorGeneration) return SampleMotionIdentity;
    if (geometry.residentIndex != job.residentIndex) return SampleResidentIdentity;
    if (any(geometry.step != uint2(stepLo, stepHi))) return SampleStepMismatch;
    if (any(geometry.visit != uint2(visitLo, visitHi))) return SampleVisitMismatch;
    if (geometry.epoch != epoch || geometry.revision != worldRevision || geometry.phaseToken != phaseToken ||
        geometry.reserved || geometry.life == 0xffffffffu) return SampleEpochMismatch;
    // This comparison lane requires native-exact roots and cell envelopes,
    // even with device enumeration. Unknown here is not a clear flight.
    const uint requiredPose = LegionGeometryBoundPose | LegionGeometryExactRoot;
    if ((geometry.flags & requiredPose) != requiredPose)
        return geometry.reason >= SampleNoHostBinding && geometry.reason <= SampleInvalidFlight ?
            geometry.reason : SampleParityMissing;
    if (!all(isfinite(geometry.root))) return SampleNonFiniteRoot;
    if ((geometry.flags & LegionGeometryReady) && !(geometry.flags & LegionGeometryCellParity))
        return SampleShapeNumeric;
    return SamplePoseBound;
}

void EvaluateProjectileOrderedSample(ProjectileOrderedSampleJob request, ProjectileBodySegment segment,
    LegionProjectileOrderedFlight flight, bool deviceSource, float3 deviceIncoming, inout LegionProjectileOrderedSample result) {
    const ProjectileBodyJob job = request.body;
    result.flags = (job.flags & ProjectileBodyPairEligible) ? LegionOrderedPairEligible : 0u;
    if (result.flags == 0u) return; // exact immutable owner/faction/hit-history exclusion
    result.bodyT = float(SampleInvalidFlight);
    const bool mayGuard = (flight.flags & LegionOrderedCanHitPlate) != 0u;
    const bool physical = (request.flags & OrderedSamplePhysicalArrow) != 0u;
    if (!mayGuard) result.guardGeometry = LegionOrderedMissOrBlocked;
    // If a certified physical flag contradicts the flight context, don't
    // silently turn a potentially relevant guard into a miss.
    if (mayGuard && !physical) return;
    if (!all(isfinite(segment.start)) || !all(isfinite(segment.end)) || !isfinite(segment.radius)) return;
    const precise float3 delta = segment.end - segment.start;
    const precise float travelSquared = LegionWorldLengthSq(delta);
    if (!isfinite(travelSquared)) return;
    const precise float travelMeters = travelSquared > 0.f ? sqrt(travelSquared) : 0.f;
    const bool guardContext = mayGuard && (segment.flags & ProjectileBodyFlightMayGuard) != 0u;
    if (mayGuard && (!(travelMeters > 1.e-5f) ||
        (guardContext && (request.flags & OrderedSampleNativePlateAbsent)))) result.guardGeometry = LegionOrderedMissOrBlocked;

    LegionProjectileGeometryRow geometry;
    const uint pose = OrderedSampleCurrentPose(job, deviceSource, geometry);
    if (pose != SamplePoseBound) { result.bodyT = float(pose); return; }
    result.bodyT = float(geometry.reason == SampleShapeNumeric ? SampleShapeNumeric : SampleShapeUnavailable);

    ProjectileWorldCatalog catalog;
    const bool catalogReady = ProjectileWorldLoadCatalog(catalog);
    if (geometry.flags & LegionGeometryReady) {
        result.bodyT = float(SampleShapeNumeric);
        const precise float3 paddedHalf = geometry.half + max(0.01f, segment.radius);
        if (all(isfinite(paddedHalf)) && all(isfinite(geometry.center - paddedHalf)) &&
            all(isfinite(geometry.center + paddedHalf))) {
            float t;
            if (LegionProjectileBodySample(segment.start, segment.end, geometry.center, geometry.half, segment.radius, t)) {
                result.bodyGeometry = LegionOrderedHitOrClear;
                result.bodyT = t;
                result.bodyAccess = OrderedSampleCover(catalogReady, catalog, request, segment.start, geometry.center);
            } else {
                result.bodyGeometry = LegionOrderedMissOrBlocked;
                result.bodyT = 0.f;
            }
        }
    }

    // Guard geometry is independent of body/cover validity and will only be
    // consulted if the later mutable actor/flight state authorizes it.
    if (!guardContext || result.guardGeometry == LegionOrderedMissOrBlocked || !(request.flags & OrderedSampleNativePlateProvided)) return;
    uint platesN, stride;
    orderedSamplePlates.GetDimensions(platesN, stride);
    if (request.plateIndex >= platesN || (deviceSource && stride != 176u)) return;
    ProjectileGuardPlate plate = orderedSamplePlates[request.plateIndex];
    if (deviceSource) {
        // Validate the original actor/pose before stamping this actual pair.
        // Raw plate transform, facing, scale and shape are never replaced.
        if (plate.actorEntity != job.actorEntity || plate.actorGeneration != job.actorGeneration ||
            any(asuint(plate.capturedRoot) != asuint(geometry.root))) return;
        plate.key = job.key;
        plate.actorRevision = job.actorRevision;
        plate.actorOrdinal = job.actorOrdinal;
        plate.flightOrdinal = job.flightOrdinal;
        plate.segmentRevision = job.segmentRevision;
        plate.sourceOrdinal = job.sourceOrdinal;
        plate.coverSourceOwner = request.coverSourceOwner;
        plate.incomingXZ = deviceIncoming.xy;
        plate.incomingLength = deviceIncoming.z;
    }
    if (!ProjectileSelectSameKey(plate.key, job.key) || plate.flightOrdinal != job.flightOrdinal ||
        plate.segmentRevision != job.segmentRevision || plate.sourceOrdinal != job.sourceOrdinal || plate.actorOrdinal != job.actorOrdinal ||
        plate.actorEntity != job.actorEntity || plate.actorGeneration != job.actorGeneration || plate.actorRevision != job.actorRevision ||
        plate.coverSourceOwner != request.coverSourceOwner || any(asuint(plate.capturedRoot) != asuint(geometry.root))) return;
    // Require the captured pre-flight socket pose to belong to this native-
    // exact root. Authority at a translated/nonmatching pose is not yet proven.
    float t;
    float3 probe;
    const uint guard = LegionProjectileGuardSample(plate, geometry.root, segment.start, segment.end, segment.radius, travelMeters, t, probe);
    if (guard == ProjectileGuardHit) {
        result.guardGeometry = LegionOrderedHitOrClear;
        result.guardT = t;
        result.guardAccess = OrderedSampleCover(catalogReady, catalog, request, segment.start, probe);
    } else if (guard == ProjectileGuardMiss) result.guardGeometry = LegionOrderedMissOrBlocked;
}

#ifndef LEGION_ORDERED_DEVICE_SAMPLES
void BuildProjectileOrderedSample(ProjectileOrderedSampleJob request, inout LegionProjectileOrderedSample result) {
    const ProjectileBodyJob job = request.body;
    uint segmentsN, flightsN, stride;
    orderedSampleSegments.GetDimensions(segmentsN, stride);
    orderedSampleFlights.GetDimensions(flightsN, stride);
    if (!ProjectileWorldCurrent(job.key) || job.actorEntity == 0u || job.reserved != 0u || request.reserved != 0u ||
        (request.flags & ~(OrderedSampleTargetDeployed | OrderedSampleNativePlateAbsent | OrderedSampleNativePlateProvided |
            OrderedSamplePhysicalArrow)) != 0u ||
        (request.flags & (OrderedSampleNativePlateAbsent | OrderedSampleNativePlateProvided)) ==
            (OrderedSampleNativePlateAbsent | OrderedSampleNativePlateProvided) ||
        (job.flags & ~ProjectileBodyPairEligible) != 0u || job.flightOrdinal >= segmentsN || job.flightOrdinal >= flightsN) return;

    const ProjectileBodySegment segment = orderedSampleSegments[job.flightOrdinal];
    const LegionProjectileOrderedFlight flight = orderedSampleFlights[job.flightOrdinal];
    if (!ProjectileSelectSameKey(job.key, segment.key) || !ProjectileSelectSameKey(job.key, flight.key) ||
        job.flightOrdinal != flight.flightOrdinal || job.segmentRevision != segment.segmentRevision || job.segmentRevision != flight.segmentRevision ||
        segment.candidateBase != flight.candidateOffset || segment.candidateCount != flight.candidateCount ||
        job.sourceOrdinal >= flight.candidateCount || job.candidateRow < flight.candidateOffset ||
        job.candidateRow - flight.candidateOffset != job.sourceOrdinal || segment.sourceOwner == 0u || flight.sourceOwner != segment.sourceOwner ||
        !(segment.flags & ProjectileBodyOriginalMode) ||
        (segment.flags & ~(ProjectileBodyOriginalMode | ProjectileBodyWorldComplete | ProjectileBodyFlightMayGuard)) != 0u ||
        (request.coverSourceOwner != 0u && request.coverSourceOwner != ProjectileGuardCoverDenied && request.coverSourceOwner != segment.sourceOwner) ||
        (job.actorEntity == segment.sourceOwner && (job.flags & ProjectileBodyPairEligible))) return;
    EvaluateProjectileOrderedSample(request, segment, flight, false, 0.0f, result);
}

[numthreads(64, 1, 1)]
void OrderedSamplesMain(uint3 id : SV_DispatchThreadID) {
    uint jobsN, outN, stride;
    orderedSampleJobs.GetDimensions(jobsN, stride);
    orderedSamples.GetDimensions(outN, stride);
    if (id.x >= rowCount || rowBase >= jobsN || id.x >= jobsN - rowBase) return;
    const ProjectileOrderedSampleJob request = orderedSampleJobs[rowBase + id.x];
    const ProjectileBodyJob job = request.body;
    if (job.candidateRow >= outN) return; // caller must refuse incomplete publication
    LegionProjectileOrderedSample result = (LegionProjectileOrderedSample)0;
    result.key = job.key;
    result.actorOrdinal = job.actorOrdinal;
    result.actorEntity = job.actorEntity;
    result.actorGeneration = job.actorGeneration;
    result.geometryRevision = job.actorRevision;
    result.sourceOrdinal = job.sourceOrdinal;
    result.flags = OrderedSampleMalformed;
    BuildProjectileOrderedSample(request, result);
    orderedSamples[job.candidateRow] = result;
}
#endif
