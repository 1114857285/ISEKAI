#pragma once

#include "LegionResidentProjectileCandidatesAbi.h"
#include "LegionResidentProjectileGeometryAbi.h"
#include "LegionResidentProjectileOrderedSampleAbi.h"
#include "LegionResidentProjectilePhaseCapture.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace LegionResidentProjectileOrderedInputs {
namespace Phase = LegionResidentProjectilePhaseCapture;
namespace Body = LegionResidentProjectileBodyAbi;
namespace Sample = LegionResidentProjectileOrderedSampleAbi;
namespace Guard = LegionResidentProjectileGuardAbi;
namespace World = LegionResidentProjectileWorldAbi;
namespace Geometry = LegionResidentProjectileGeometryAbi;
namespace Candidate = LegionResidentProjectileCandidatesAbi;
inline constexpr std::uint32_t MaxJobs = 65536, Missing = UINT32_MAX;
inline constexpr std::uint32_t MaxActors = static_cast<std::uint32_t>(Phase::MaxActors);
inline constexpr std::uint32_t MaxFlights = static_cast<std::uint32_t>(Phase::MaxFlights);

enum FlightFlags : std::uint32_t { CompleteOrder = 1u, DirectOnly = 2u, PhaseKnown = 4u, CanHitPlate = 8u, WorldTerminalSafe = 16u };
struct Flight {
	Body::Key key;
	std::uint32_t flightOrdinal, segmentRevision, candidateOffset, candidateCount;
	std::uint32_t flags, sourceOwner, reserved0, reserved1;
	float unshieldedDamage, appliedHitStun, targetInvulnerableSeconds, reservedAmount;
};
static_assert(sizeof(Flight) == 80 && offsetof(Flight, candidateOffset) == 40 && offsetof(Flight, unshieldedDamage) == 64);

struct PoseBinding { std::uint32_t motionIndex{Missing}, residentIndex{Missing}; };
enum class Status { Ready, NoGeometry, BadSnapshot, BadActor, BadFlight, Capacity };
enum class CandidateSource { NativeCompact, Device };

struct Inputs {
	std::uint64_t visit{}, step{};
	std::uint32_t worldRevision{}, unsupported{}, skippedAdvance{}, missingPoseRows{};
	bool orderedEligible{};
	std::vector<Body::Segment> segments;
	std::vector<Flight> flights;
	std::vector<Sample::Job> jobs;
	std::vector<Body::Shape> shapes; // index is one unique actor ordinal in Phase::Batch::actors
	std::vector<Geometry::Seed> geometrySeeds; // same dense ordinal, including unknown rows
	std::vector<Guard::Plate> guards; // compact actual plate snapshots only
	std::vector<Candidate::ActorScope> deviceScopes;
	std::vector<Candidate::SampleActor> deviceActors;
	std::vector<Guard::Plate> devicePlates; // one actor ordinal, read only on PlateReady
	std::vector<Candidate::SampleFlight> deviceFlights; // compact geometry-flight ordinal
	std::vector<std::uint32_t> devicePriorHits; // unmodified native dense hit spans
	std::vector<std::uint32_t> denseToGeometry, geometryToDense;
	std::vector<Phase::FlightAction> denseActions;
	void Reset() {
		visit = step = worldRevision = unsupported = skippedAdvance = missingPoseRows = 0u;
		orderedEligible = false;
		segments.clear(); flights.clear(); jobs.clear(); shapes.clear(); geometrySeeds.clear(); guards.clear();
		deviceScopes.clear(); deviceActors.clear(); devicePlates.clear(); deviceFlights.clear(); devicePriorHits.clear();
		denseToGeometry.clear(); geometryToDense.clear(); denseActions.clear();
	}
};

inline bool Finite3(const float (&v)[3]) {
	return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}
inline bool HasShape(const Phase::Actor& actor) {
	return Finite3(actor.root) && Finite3(actor.offset) && Finite3(actor.half) && Finite3(actor.scale) &&
		actor.half[0] >= 0.f && actor.half[1] >= 0.f && actor.half[2] >= 0.f;
}
inline bool IsCombatShape(const Phase::Actor& actor) {
	constexpr auto required = Phase::StatsPresent | Phase::HurtboxEnabled;
	return (actor.flags & required) == required && !(actor.flags & Phase::DamageableWorld);
}
inline bool HasFiniteCellUnion(const Phase::Actor& actor) {
	// Values used to form the native XZ AABB must still be finite after the
	// same additions and products; finite coefficients alone aren't proof.
	for (const std::uint32_t axis : {0u, 2u}) {
		const float center = actor.root[axis] + actor.offset[axis];
		const float half = std::fabs(actor.half[axis] * actor.scale[axis]);
		if (!std::isfinite(center - half) || !std::isfinite(center + half)) return false;
	}
	const auto& shield = actor.shieldCellUnion;
	if (!shield.included) return (actor.flags & Phase::PlateSampled) == 0u;
	if (!(actor.flags & Phase::PlateSampled) || !(shield.radius > 0.f) || !std::isfinite(shield.radius)) return false;
	for (const float center : shield.centerXZ)
		if (!std::isfinite(center - shield.radius) || !std::isfinite(center + shield.radius)) return false;
	return true;
}
inline bool HasGuard(const Phase::Actor& actor) {
	const auto& plate = actor.plate;
	if (!(actor.flags & Phase::PlateSampled) || !actor.plateSampleStamp || plate.flags != Guard::PlateReady ||
		plate.actorEntity != actor.entity || plate.actorGeneration != actor.generation || plate.shape > Guard::Timber ||
		!Finite3(plate.capturedRoot) || !std::isfinite(plate.scale) || !(plate.scale > 0.f) ||
		!std::isfinite(plate.facingLength) || !std::isfinite(plate.facingXZ[0]) || !std::isfinite(plate.facingXZ[1])) return false;
	for (const auto& row : plate.worldToSocket) for (const float x : row) if (!std::isfinite(x)) return false;
	return true;
}
inline std::uint32_t DevicePlateState(const Phase::Actor& actor, bool validPlate) {
	const auto& plate = actor.plate;
	if (validPlate && plate.facingLength >= 0.f &&
		std::memcmp(plate.capturedRoot, actor.root, sizeof(actor.root)) == 0) return Candidate::PlateReady;
	// A declared but unusable plate is not positive evidence of absence.
	return (actor.flags & Phase::PlateSampled) || plate.flags || actor.plateSampleStamp || actor.shieldCellUnion.included
		? Candidate::PlateUnknown : Candidate::PlateAbsent;
}

// Immutable geometry packer: no body/shaft Expected inputs, damage results or
// fake resident slots. ResolvePose must return a real same-step device binding
// or Missing; the shader itself checks final post-body native parity freshness.
template<class ResolvePose>
Status Pack(const Phase::Batch& source, ResolvePose&& resolvePose, Inputs& out,
	CandidateSource candidateSource = CandidateSource::NativeCompact) {
	out.Reset();
	const auto fail = [&](Status status) { out.Reset(); return status; };
	if (candidateSource != CandidateSource::NativeCompact && candidateSource != CandidateSource::Device) return Status::BadSnapshot;
	const bool device = candidateSource == CandidateSource::Device;
	constexpr std::uint32_t topologyFailures = Phase::SnapshotUnavailable | Phase::ActorCapacity | Phase::FlightCapacity |
		Phase::HitCapacity | Phase::WrongChronology | Phase::WorldChanged | Phase::InvalidNativePlayer;
	if (!source.visit || !source.step || !source.world || !std::isfinite(source.dt) || !(source.dt > 0.f) ||
		(source.unsupported & topologyFailures) || !source.catalog.revision || source.catalog.complete != 1u ||
		source.catalog.backend != World::KinematicFallback || source.catalog.bodyCount != source.bodies.size() ||
		source.bodies.size() > World::MaxDenseBodies) return Status::BadSnapshot;
	if (source.actors.size() > MaxActors || source.flights.size() > MaxFlights || source.priorHitIds.size() > Phase::MaxPriorHitIds)
		return Status::Capacity;
	out.visit = source.visit; out.step = source.step; out.worldRevision = source.catalog.revision; out.unsupported = source.unsupported;
	out.denseToGeometry.assign(source.flights.size(), Missing);
	out.orderedEligible = source.Complete();

	std::vector<std::uint32_t> identities;
	identities.reserve((std::max)(source.actors.size(), source.flights.size()));
	std::vector<PoseBinding> poses(source.actors.size());
	std::vector<bool> validPlate(source.actors.size());
	out.shapes.reserve(source.actors.size());
	for (std::uint32_t i = 0; i < source.actors.size(); ++i) {
		const auto& actor = source.actors[i];
		if (!actor.entity || !actor.generation || !ProjectileHurtboxCellOrder::Valid(actor.cells) ||
			(actor.flags & ~255u) || ((actor.flags & Phase::StatsPresent) && actor.faction > 2u) ||
			(i && actor.sourceOrdinal <= source.actors[i - 1u].sourceOrdinal)) return fail(Status::BadActor);
		identities.push_back(actor.entity);
		// One unique phase-local geometry revision per immutable world/actor key.
		// Never truncate the independent 64-bit native deployment stamp into it.
		out.shapes.push_back({{actor.offset[0], actor.offset[1], actor.offset[2]}, actor.entity,
			{actor.half[0], actor.half[1], actor.half[2]}, actor.generation,
			{actor.scale[0], actor.scale[1], actor.scale[2]}, out.worldRevision,
			HasShape(actor) ? Body::NativeSoldierBounds : 0u, 0u, 0u, 0u});
		validPlate[i] = HasGuard(actor);
	}
	std::sort(identities.begin(), identities.end());
	if (std::adjacent_find(identities.begin(), identities.end()) != identities.end()) return fail(Status::BadActor);
	identities.clear();

	std::uint32_t hitCursor = 0u;
	for (std::uint32_t dense = 0; dense < source.flights.size(); ++dense) {
		const auto& flight = source.flights[dense];
		if (!flight.entity || !flight.generation || flight.denseOrdinal != dense || flight.hitOffset != hitCursor ||
			flight.hitCount > source.priorHitIds.size() - hitCursor || (flight.flags & ~1023u) ||
			(flight.action != Phase::FlightAction::Skip && flight.action != Phase::FlightAction::Expire &&
			 flight.action != Phase::FlightAction::Advance)) return fail(Status::BadFlight);
		hitCursor += flight.hitCount;
		identities.push_back(flight.entity);
		out.denseActions.push_back(flight.action);
		if (flight.action != Phase::FlightAction::Advance) continue;
		constexpr std::uint32_t required = Phase::HasTransform | Phase::OwnerDeployed | Phase::BelongsToVisit | Phase::Active;
		if ((flight.flags & required) != required || !flight.owner || !flight.ownerGeneration || flight.faction > 2u ||
			((flight.flags & Phase::NativeCanHitPlate) && (!(flight.flags & Phase::PhysicalArrow) || !(flight.damage > 0.f))))
			return fail(Status::BadFlight);
		if ((flight.flags & (Phase::FiniteAdvance | Phase::GeometryCompatible)) != (Phase::FiniteAdvance | Phase::GeometryCompatible)) {
			++out.skippedAdvance;
			out.orderedEligible = false;
			continue;
		}
		if (!(flight.flags & Phase::SimpleDirect)) out.orderedEligible = false;
		if (!flight.creation || !Finite3(flight.start) || !Finite3(flight.proposed) || !std::isfinite(flight.radius) ||
			flight.radius < 0.01f || !std::isfinite(flight.damage) || !std::isfinite(flight.hitStun) ||
			!std::isfinite(flight.targetIframe) || !std::isfinite(flight.remainingSeconds) || flight.remainingSeconds <= source.dt ||
			!ProjectileHurtboxCellOrder::Valid(flight.cells)) return fail(Status::BadFlight);
		out.denseToGeometry[dense] = static_cast<std::uint32_t>(out.geometryToDense.size());
		out.geometryToDense.push_back(dense);
	}
	std::sort(identities.begin(), identities.end());
	if (hitCursor != source.priorHitIds.size() || std::adjacent_find(identities.begin(), identities.end()) != identities.end())
		return fail(Status::BadFlight);
	const bool hasGeometry = !out.geometryToDense.empty();
	if (!hasGeometry && (source.flights.empty() || out.skippedAdvance)) {
		out.orderedEligible = false;
		return Status::NoGeometry;
	}
	// A real expiry/skip-only batch still binds current actor geometry for
	// the frame owner and transaction; no candidate or sample buffers needed.
	const bool deviceInputs = device && hasGeometry;
	if (deviceInputs) out.devicePriorHits = source.priorHitIds;

	// Bind each real shaped combat actor once at the immutable phase boundary,
	// even if none of this step's old CPU flight rectangles include it. Jobs
	// reuse these bindings without changing native candidate order or eligibility.
	out.geometrySeeds.reserve(source.actors.size());
	if (deviceInputs) {
		out.deviceScopes.reserve(source.actors.size()); out.deviceActors.reserve(source.actors.size());
		out.devicePlates.reserve(source.actors.size()); out.deviceFlights.reserve(out.geometryToDense.size());
	}
	for (std::uint32_t i = 0; i < source.actors.size(); ++i) {
		const auto& actor = source.actors[i];
		const bool possibleCharacter = IsCombatShape(actor);
		const bool combatShape = possibleCharacter && out.shapes[i].flags != 0u;
		// The ordinary player still has CPU movement authority. Keep its real
		// pre-phase bounds separate from resident pose parity. Do not grant
		// this lane to any soldier missing a current GPU binding.
		const bool nativePlayer = deviceInputs && possibleCharacter && source.nativePlayer.Matches(actor.entity, actor.generation);
		if (deviceInputs) {
			// Death/revival can change combat life; faction and hit history are
			// per-flight checks. Only static role/no-hurtbox exclusions can skip
			// the device-bound envelope for all flights.
			out.deviceScopes.push_back({actor.entity, actor.generation, i,
				nativePlayer ? Candidate::ScopeNativePlayer : (possibleCharacter ? Candidate::ScopeRequired : Candidate::ScopeAlwaysIneligible),
				{static_cast<std::uint32_t>(source.step), static_cast<std::uint32_t>(source.step >> 32u)},
				{static_cast<std::uint32_t>(source.visit), static_cast<std::uint32_t>(source.visit >> 32u)},
				0u, out.worldRevision, Phase::PhaseToken, 0u}); // same actual epoch is applied by Frame
			const auto plateState = DevicePlateState(actor, validPlate[i]);
			out.deviceActors.push_back({actor.entity, actor.generation, actor.flags, actor.faction, i, plateState, 0u, 0u});
			out.devicePlates.push_back(plateState == Candidate::PlateReady ? actor.plate : Guard::Plate{});
		}
		if (combatShape && !nativePlayer) {
			poses[i] = resolvePose(actor.entity, actor.generation, actor.root);
			if (poses[i].motionIndex >= MaxActors || poses[i].residentIndex >= MaxActors) poses[i] = {};
		}
		Geometry::Seed seed{};
		seed.entity = actor.entity; seed.generation = actor.generation;
		seed.motionIndex = poses[i].motionIndex; seed.residentIndex = poses[i].residentIndex;
		seed.cells[0] = actor.cells.minX; seed.cells[1] = actor.cells.minZ;
		seed.cells[2] = actor.cells.maxX; seed.cells[3] = actor.cells.maxZ;
		if (combatShape) {
			for (std::uint32_t axis = 0; axis < 3u; ++axis) {
				seed.root[axis] = actor.root[axis]; seed.offset[axis] = actor.offset[axis];
				seed.half[axis] = actor.half[axis]; seed.scale[axis] = actor.scale[axis];
			}
		}
		if (combatShape && HasFiniteCellUnion(actor) && (!actor.shieldCellUnion.included || validPlate[i])) {
			seed.flags = Geometry::SeedShape;
			if (actor.shieldCellUnion.included) {
				seed.flags |= Geometry::SeedShield;
				seed.shieldCenterXZ[0] = actor.shieldCellUnion.centerXZ[0];
				seed.shieldCenterXZ[1] = actor.shieldCellUnion.centerXZ[1];
				seed.shieldRadius = actor.shieldCellUnion.radius;
			}
		}
		if (nativePlayer) seed.flags |= Geometry::SeedNativePlayer;
		out.geometrySeeds.push_back(seed);
	}
	if (!hasGeometry) { out.orderedEligible = false; return Status::NoGeometry; }

	struct Pick { std::int32_t z, x; std::uint32_t index; };
	std::vector<Pick> picks;
	if (!device) picks.reserve(source.actors.size());
	for (std::uint32_t ordinal = 0; ordinal < out.geometryToDense.size(); ++ordinal) {
		const auto& flight = source.flights[out.geometryToDense[ordinal]];
		const bool guardFlight = (flight.flags & Phase::NativeCanHitPlate) != 0u;
		const Body::Key key{flight.entity, flight.generation, static_cast<std::uint32_t>(flight.creation),
			static_cast<std::uint32_t>(flight.creation >> 32u), static_cast<std::uint32_t>(source.step),
			static_cast<std::uint32_t>(source.step >> 32u), Phase::PhaseToken, out.worldRevision};
		std::uint32_t base = 0u, count = 0u;
		if (!device) {
			picks.clear();
			for (std::uint32_t i = 0; i < source.actors.size(); ++i) {
				const auto& actor = source.actors[i];
				const auto x = (std::max)(flight.cells.minX, actor.cells.minX), z = (std::max)(flight.cells.minZ, actor.cells.minZ);
				if (x > (std::min)(flight.cells.maxX, actor.cells.maxX) || z > (std::min)(flight.cells.maxZ, actor.cells.maxZ)) continue;
				picks.push_back({z, x, i});
			}
			if (picks.size() > MaxJobs - out.jobs.size()) return fail(Status::Capacity);
			// Identical first common cell Z/X and native dense hurtbox order as Restore;
			// actor indices preserve sourceOrdinal, and each appears exactly once.
			std::sort(picks.begin(), picks.end(), [](const Pick& a, const Pick& b) {
				return a.z != b.z ? a.z < b.z : a.x != b.x ? a.x < b.x : a.index < b.index;
			});
			base = static_cast<std::uint32_t>(out.jobs.size());
			count = static_cast<std::uint32_t>(picks.size());
		}
		out.segments.push_back({key, {flight.start[0], flight.start[1], flight.start[2]}, 1u,
			{flight.proposed[0], flight.proposed[1], flight.proposed[2]},
			Body::OriginalMode | Body::WorldComplete | (guardFlight ? Body::FlightMayGuard : 0u),
			flight.radius, base, count, flight.owner});
		out.flights.push_back({key, ordinal, 1u, base, count, CompleteOrder |
			((flight.flags & Phase::SimpleDirect) ? DirectOnly : 0u) | (guardFlight ? CanHitPlate : 0u) |
			(out.orderedEligible ? PhaseKnown | WorldTerminalSafe : 0u), flight.owner, 0u, 0u,
			flight.damage, flight.hitStun, flight.targetIframe, 0.f});
		const auto coverOwner = (flight.flags & Phase::OwnerExists) == 0u ? 0u :
			(flight.flags & Phase::OwnerDeployed) ? flight.owner : Guard::CoverDenied;
		const float incomingLength = device || guardFlight ? std::hypot(flight.incomingXZ[0], flight.incomingXZ[1]) : 0.f;
		if (device) {
			// The shader owns actual candidate ranges, including rejection. Do
			// not construct or silently fall back to a CPU list in device mode.
			out.deviceFlights.push_back({flight.owner, flight.faction, coverOwner,
				(flight.flags & Phase::PhysicalArrow) ? Candidate::SamplePhysicalArrow : 0u,
				flight.hitOffset, flight.hitCount, ordinal, 0u, {flight.incomingXZ[0], flight.incomingXZ[1]}, incomingLength, 0u});
			continue;
		}
		const auto firstHit = source.priorHitIds.begin() + flight.hitOffset, endHit = firstHit + flight.hitCount;
		for (std::uint32_t i = 0; i < picks.size(); ++i) {
			const auto idx = picks[i].index;
			const auto& actor = source.actors[idx];
			const bool pair = actor.entity != flight.owner && IsCombatShape(actor) &&
				actor.faction != flight.faction && std::find(firstHit, endHit, actor.entity) == endHit;
			const auto pose = pair ? poses[idx] : PoseBinding{};
			if (pair && pose.motionIndex == Missing) ++out.missingPoseRows;
			std::uint32_t flags = (actor.flags & Phase::Deployed) ? Sample::TargetDeployed : 0u;
			if (flight.flags & Phase::PhysicalArrow) flags |= Sample::PhysicalArrow;
			std::uint32_t plateIndex = Missing;
			if (pair && guardFlight) {
				if (!(actor.flags & Phase::PlateSampled)) flags |= Sample::NativePlateAbsent;
				else if (validPlate[idx] && std::isfinite(flight.incomingXZ[0]) && std::isfinite(flight.incomingXZ[1])) {
					auto plate = actor.plate;
					plate.key = key; plate.actorRevision = out.worldRevision; plate.actorOrdinal = idx;
					plate.flightOrdinal = ordinal; plate.segmentRevision = 1u; plate.sourceOrdinal = i;
					plate.coverSourceOwner = coverOwner;
					plate.incomingXZ[0] = flight.incomingXZ[0]; plate.incomingXZ[1] = flight.incomingXZ[1];
					plate.incomingLength = incomingLength;
					if (std::isfinite(plate.incomingLength)) {
						plateIndex = static_cast<std::uint32_t>(out.guards.size());
						out.guards.push_back(plate);
						flags |= Sample::NativePlateProvided;
					}
				} // A present but invalid plate stays Unknown, never manufactured absence.
			}
			out.jobs.push_back({{key, ordinal, 1u, i, base + i, idx, pose.motionIndex, pose.residentIndex,
				out.worldRevision, actor.entity, actor.generation, pair ? Body::PairEligible : 0u, 0u},
				coverOwner, plateIndex, flags, 0u});
		}
	}
	return Status::Ready;
}
}
