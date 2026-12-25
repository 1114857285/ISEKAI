#define LEGION_ORDERED_DEVICE_SAMPLES
#include "legion_resident_projectile_ordered_samples_cs.hlsl"

static const uint DeviceSamplesEntriesPerFlight = 256u, DeviceSamplesMaxActors = 4096u;
static const uint DeviceSamplesCandidatesComplete = 0x80000000u;
static const uint DeviceSamplesActorStats = 1u, DeviceSamplesActorHurtbox = 4u, DeviceSamplesActorDamageableWorld = 8u,
    DeviceSamplesActorDeployed = 16u, DeviceSamplesActorPlateSampled = 64u;
static const uint DeviceSamplesPlateAbsent = 0u, DeviceSamplesPlateReady = 1u, DeviceSamplesPlateUnknown = 2u;
static const uint DeviceSamplesPhysicalArrow = 1u;

// Read-side mirror of the producer's public fixed-slab ABI. The candidate
// shader owns enumeration and stable order; no host-derived row list is bound.
struct DeviceSamplesCandidateResult { // t2, 80 B
    ProjectileSelectKey key;
    uint segmentOrdinal, segmentRevision, status, count;
    uint observedCount, entryBase, owner, actorCount;
    uint2 visit;
    uint epoch, reserved;
};

struct DeviceSamplesCandidateEntry { // t4, 16 B
    int firstZ, firstX;
    uint actorOrdinal, residentIndex;
};

struct DeviceSamplesActor { // t5, 32 B, by actor ordinal
    uint entity, generation, flags, faction;
    uint actorOrdinal, plateState, reserved0, reserved1;
};

struct DeviceSamplesFlight { // t10, 48 B, by compact segment ordinal
    uint owner, faction, coverOwner, flags;
    uint hitOffset, hitCount, flightOrdinal, reserved0;
    float2 incomingXZ; float incomingLength; uint reserved1;
};

StructuredBuffer<DeviceSamplesCandidateResult> deviceCandidateResults : register(t2);
StructuredBuffer<DeviceSamplesCandidateEntry> deviceCandidateEntries : register(t4);
StructuredBuffer<DeviceSamplesActor> deviceSampleActors : register(t5);
StructuredBuffer<DeviceSamplesFlight> deviceSampleFlights : register(t10);
StructuredBuffer<uint> deviceSamplePriorHits : register(t11);

bool DeviceSampleComplete(DeviceSamplesCandidateResult result, ProjectileBodySegment segment, uint ordinal,
    uint entryCapacity, uint sampleCapacity) {
    return result.status == DeviceSamplesCandidatesComplete && ProjectileWorldCurrent(segment.key) &&
        ProjectileSelectSameKey(result.key, segment.key) && result.segmentOrdinal == ordinal &&
        result.segmentRevision == segment.segmentRevision && result.segmentRevision && result.owner == segment.sourceOwner &&
        result.owner && result.actorCount <= DeviceSamplesMaxActors && result.count <= min(DeviceSamplesEntriesPerFlight, result.actorCount) &&
        result.observedCount == result.count && all(result.visit == uint2(visitLo, visitHi)) && (visitLo || visitHi) &&
        result.epoch == epoch && result.reserved == 0u && ordinal < entryCapacity / DeviceSamplesEntriesPerFlight &&
        ordinal < sampleCapacity / DeviceSamplesEntriesPerFlight && result.entryBase == ordinal * DeviceSamplesEntriesPerFlight;
}

bool DeviceSampleFlightValid(DeviceSamplesFlight meta, ProjectileBodySegment segment, LegionProjectileOrderedFlight flight,
    uint ordinal, uint priorHitCount) {
    const bool mayGuard = (flight.flags & LegionOrderedCanHitPlate) != 0u;
    return ProjectileSelectSameKey(flight.key, segment.key) && flight.flightOrdinal == ordinal &&
        flight.segmentRevision == segment.segmentRevision && flight.sourceOwner == segment.sourceOwner &&
        meta.owner == segment.sourceOwner && meta.faction <= 2u && meta.flightOrdinal == ordinal &&
        !meta.reserved0 && !meta.reserved1 && !(meta.flags & ~DeviceSamplesPhysicalArrow) &&
        (meta.coverOwner == 0u || meta.coverOwner == ProjectileGuardCoverDenied || meta.coverOwner == meta.owner) &&
        meta.hitOffset <= priorHitCount && meta.hitCount <= priorHitCount - meta.hitOffset &&
        (segment.flags & ProjectileBodyOriginalMode) &&
        !(segment.flags & ~(ProjectileBodyOriginalMode | ProjectileBodyWorldComplete | ProjectileBodyFlightMayGuard)) &&
        (mayGuard == ((segment.flags & ProjectileBodyFlightMayGuard) != 0u)) &&
        (!mayGuard || ((meta.flags & DeviceSamplesPhysicalArrow) && LegionProjectileVitalFinite(meta.incomingXZ.x) &&
            LegionProjectileVitalFinite(meta.incomingXZ.y) && LegionProjectileVitalFinite(meta.incomingLength) &&
            meta.incomingLength >= 0.0f));
}

bool DeviceSampleActorValid(DeviceSamplesActor actor, DeviceSamplesCandidateEntry entry, LegionProjectileGeometryRow geometry) {
    const bool sampled = (actor.flags & DeviceSamplesActorPlateSampled) != 0u;
    return actor.entity && actor.generation && actor.actorOrdinal == entry.actorOrdinal &&
        !actor.reserved0 && !actor.reserved1 && !(actor.flags & ~255u) &&
        (!(actor.flags & DeviceSamplesActorStats) || actor.faction <= 2u) &&
        actor.plateState <= DeviceSamplesPlateUnknown &&
        !(sampled && actor.plateState == DeviceSamplesPlateAbsent) && !(!sampled && actor.plateState == DeviceSamplesPlateReady) &&
        geometry.entity == actor.entity && geometry.generation == actor.generation && geometry.actorOrdinal == entry.actorOrdinal &&
        geometry.residentIndex == entry.residentIndex && geometry.life != 0xffffffffu && !geometry.reserved &&
        (geometry.flags & (LegionGeometryReady | LegionGeometryBoundPose)) == (LegionGeometryReady | LegionGeometryBoundPose) &&
        all(geometry.step == uint2(stepLo, stepHi)) && all(geometry.visit == uint2(visitLo, visitHi)) &&
        geometry.epoch == epoch && geometry.revision == worldRevision && geometry.phaseToken == phaseToken;
}

bool DeviceSamplePairEligible(DeviceSamplesActor actor, DeviceSamplesFlight flight) {
    bool pair = actor.entity != flight.owner && (actor.flags & DeviceSamplesActorStats) && (actor.flags & DeviceSamplesActorHurtbox) &&
        !(actor.flags & DeviceSamplesActorDamageableWorld) && actor.faction != flight.faction;
    if (pair) {
        // Same native hitEntities exclusion. Combat life/guard/iframes remain
        // mutable serial-transaction inputs, not pre-phase filters here.
        [loop]
        for (uint i = 0u; i < flight.hitCount && pair; ++i)
            pair = deviceSamplePriorHits[flight.hitOffset + i] != actor.entity;
    }
    return pair;
}

[numthreads(64, 1, 1)]
void DeviceSamplesMain(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    if (group.y || group.z || group.x >= rowCount) return;
    const uint ordinal = rowBase + group.x;
    uint segmentN, segmentStride, headersN, headersStride, entriesN, entryStride, outN, outStride;
    orderedSampleSegments.GetDimensions(segmentN, segmentStride);
    deviceCandidateResults.GetDimensions(headersN, headersStride);
    deviceCandidateEntries.GetDimensions(entriesN, entryStride);
    orderedSamples.GetDimensions(outN, outStride);
    if (ordinal < rowBase || ordinal >= segmentN || ordinal >= headersN || segmentStride != 80u ||
        headersStride != 80u || entryStride != 16u || outStride != 80u) return;
    const ProjectileBodySegment segment = orderedSampleSegments[ordinal];
    const DeviceSamplesCandidateResult header = deviceCandidateResults[ordinal];
    if (!DeviceSampleComplete(header, segment, ordinal, entriesN, outN)) return;

    uint orderedFlightN, orderedFlightStride, deviceFlightN, deviceFlightStride, priorN, priorStride;
    uint actorN, actorStride, geometryN, geometryStride;
    orderedSampleFlights.GetDimensions(orderedFlightN, orderedFlightStride);
    deviceSampleFlights.GetDimensions(deviceFlightN, deviceFlightStride);
    deviceSamplePriorHits.GetDimensions(priorN, priorStride);
    deviceSampleActors.GetDimensions(actorN, actorStride);
    orderedSampleGeometry.GetDimensions(geometryN, geometryStride);
    bool anyValid = orderedFlightStride == 80u && deviceFlightStride == 48u && priorStride == 4u &&
        actorStride == 32u && geometryStride == 112u && ordinal < orderedFlightN && ordinal < deviceFlightN &&
        header.actorCount <= actorN && header.actorCount == geometryN;
    LegionProjectileOrderedFlight flight = (LegionProjectileOrderedFlight)0;
    DeviceSamplesFlight meta = (DeviceSamplesFlight)0;
    if (anyValid) {
        flight = orderedSampleFlights[ordinal];
        meta = deviceSampleFlights[ordinal];
        anyValid = DeviceSampleFlightValid(meta, segment, flight, ordinal, priorN);
    }

    for (uint i = lane; i < header.count; i += 64u) {
        const uint row = header.entryBase + i;
        const DeviceSamplesCandidateEntry entry = deviceCandidateEntries[row];
        LegionProjectileOrderedSample sample = (LegionProjectileOrderedSample)0;
        sample.key = segment.key;
        sample.sourceOrdinal = i;
        sample.actorOrdinal = entry.actorOrdinal;
        sample.geometryRevision = worldRevision;
        sample.flags = OrderedSampleMalformed;
        if (anyValid && entry.actorOrdinal < header.actorCount && entry.residentIndex < DeviceSamplesMaxActors) {
            const DeviceSamplesActor actor = deviceSampleActors[entry.actorOrdinal];
            const LegionProjectileGeometryRow geometry = orderedSampleGeometry[entry.actorOrdinal];
            if (DeviceSampleActorValid(actor, entry, geometry)) {
                sample.actorEntity = actor.entity;
                sample.actorGeneration = actor.generation;
                ProjectileOrderedSampleJob request = (ProjectileOrderedSampleJob)0;
                request.body.key = segment.key;
                request.body.flightOrdinal = ordinal;
                request.body.segmentRevision = header.segmentRevision;
                request.body.sourceOrdinal = i;
                request.body.candidateRow = row;
                request.body.actorOrdinal = entry.actorOrdinal;
                request.body.motionIndex = 0xffffffffu; // not a host-bound candidate row
                request.body.residentIndex = entry.residentIndex;
                request.body.actorRevision = worldRevision;
                request.body.actorEntity = actor.entity;
                request.body.actorGeneration = actor.generation;
                request.body.flags = DeviceSamplePairEligible(actor, meta) ? ProjectileBodyPairEligible : 0u;
                request.coverSourceOwner = meta.coverOwner;
                request.plateIndex = entry.actorOrdinal;
                if (actor.flags & DeviceSamplesActorDeployed) request.flags |= OrderedSampleTargetDeployed;
                if (actor.plateState == DeviceSamplesPlateAbsent) request.flags |= OrderedSampleNativePlateAbsent;
                if (actor.plateState == DeviceSamplesPlateReady) request.flags |= OrderedSampleNativePlateProvided;
                if (meta.flags & DeviceSamplesPhysicalArrow) request.flags |= OrderedSamplePhysicalArrow;
                EvaluateProjectileOrderedSample(request, segment, flight, true, float3(meta.incomingXZ, meta.incomingLength), sample);
            }
        }
        orderedSamples[row] = sample;
    }
}
