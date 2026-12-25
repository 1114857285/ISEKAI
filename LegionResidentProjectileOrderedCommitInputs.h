#pragma once
#include "LegionResidentProjectileOrderedCommitAbi.h"
#include "LegionResidentProjectileOrderedInputs.h"
#include <cstdio>
#include <cstring>

namespace LegionResidentProjectileOrderedCommitInputs {
namespace Abi = LegionResidentProjectileOrderedCommitAbi;
namespace Geometry = LegionResidentProjectileOrderedInputs;
namespace Phase = LegionResidentProjectilePhaseCapture;
namespace Guard = LegionResidentProjectileGuardAbi;
namespace Body = LegionResidentProjectileBodyAbi;
namespace Launch = LegionResidentProjectileLaunchAbi;

enum class Status { Ready, Empty, BadFrame, PhaseUnsupported, BadGeometry, BadActor, BadSlot, SplashUnsupported, Capacity };
enum SplashReject : std::uint32_t {
	NoSpecialScope = 1u, UnsupportedKind = 2u, NoCapturedNpcRecipe = 4u, NoSourceStats = 8u,
	NoSourceTransform = 16u, ScopedOrTerrain = 32u, NoPlainLaunchProof = 64u, BadRadius = 128u,
	BadScale = 256u, BadKnockback = 512u, ZeroCap = 1024u, DamageableWorldActor = 2048u,
	DeferredRawRecipeMismatch = 4096u, LaunchInputUnavailable = 8192u,
};
struct Rejection {
	std::uint32_t reasons{}, dense{Abi::NoRow}, actorOrdinal{Abi::NoRow}, entity{}, generation{}, owner{}, ownerGeneration{}, kind{}, rawScope{}, cap{};
	std::uint64_t creation{};
	float radius{}, damageScale{}, knockback{};
};
struct Options {
	std::uint32_t residentEpoch{};
	std::uint64_t transactionToken{};
	std::uint32_t splashScratchCapacity{}, splashEffectCapacity{};
	bool allowDeferredLaunchShadow{}; // opt-in observer only, never a capability of the ordinary path
	bool allowEliteLaunchScratch{}; // independent opt-in; for the disposable transaction only
};
// Only a same-phase raw authored-source witness qualifies. The impact center
// and cover origin belong to the GPU winner, not the native oracle.
struct PrephaseSplash {
	float radius{}, damageScale{};
	std::uint32_t maxTargets{};
	bool captured{}, charactersOnly{}, sourceHasStats{}, sourceHasTransform{}, nonScopedNoTerrainBurst{}, plainNoLaunch{};
};
struct NoSplashRecipe { constexpr PrephaseSplash operator()(const Phase::Flight&) const { return {}; } };
struct CapturedPlainNpcSplashRecipe {
	constexpr PrephaseSplash operator()(const Phase::Flight& f) const {
		const auto scope = f.splashSourceFlags;
		constexpr auto known = Phase::SplashAuthoredCaptured | Phase::SplashNpcSource | Phase::SplashSourceHasStats |
			Phase::SplashSourceHasTransform | Phase::SplashCharactersOnly | Phase::SplashTerrainBurst |
			Phase::SplashScopedFlight | Phase::SplashPlainNoLaunch;
		constexpr auto required = Phase::SplashAuthoredCaptured | Phase::SplashNpcSource;
		return {f.splashRadius, f.splashDamageScale, f.splashMaxTargets,
			!(scope & ~known) && (scope & required) == required, (scope & Phase::SplashCharactersOnly) != 0u,
			(scope & Phase::SplashSourceHasStats) != 0u, (scope & Phase::SplashSourceHasTransform) != 0u,
			!(scope & (Phase::SplashTerrainBurst | Phase::SplashScopedFlight)), (scope & Phase::SplashPlainNoLaunch) != 0u};
	}
};
struct Inputs {
	Abi::BatchPlan plan{};
	Abi::Dispatch dispatch{};
	Rejection rejection{};
	std::uint32_t deferredLaunchShadowFlights{};
	std::uint32_t eliteLaunchScratchFlights{};
	std::vector<Abi::Actor> actors;
	std::vector<Abi::RawSlot> slots; // full native dense sequence
	std::vector<Abi::Flight> flights; // compact advancing order, matches Shaft/OrderedSamples
	std::vector<Abi::SplashSpec> splashSpecs;
	std::vector<Abi::SplashActorSeed> splashActors;
	std::vector<Launch::Actor> launchActors; // t14, same unique actor ordinal as actors
	std::vector<Launch::FlightMetadata> launchFlights; // t15, same compact advancing ordinal as flights
	void Reset() {
		plan = {}; dispatch = {}; rejection = {}; deferredLaunchShadowFlights = eliteLaunchScratchFlights = 0u;
		actors.clear(); slots.clear(); flights.clear(); splashSpecs.clear(); splashActors.clear();
		launchActors.clear(); launchFlights.clear();
	}
};
inline constexpr std::uint32_t ActorKnown = 1u, ActorHurtbox = 2u, ActorGuardReady = 4u;
inline constexpr std::uint32_t SplashKnown = 1u, SplashIdentityAlive = 2u, SplashHurtbox = 4u, SplashTransform = 8u,
	SplashStats = 16u, SplashCombatAlive = 32u, SplashDeployed = 64u, SplashCharactersOnly = 1u;
// EcsProjectileKind in EcsWorld.h. Caller must also attest the plain raw recipe.
inline constexpr std::uint32_t MagicBolt = 1u, MagicAreaOrb = 2u, EliteMagicOrb = 3u,
	EliteMeteor = Launch::EliteMeteor, EliteBurstArrow = Launch::EliteBurstArrow;
inline constexpr bool KnownNoLaunchSplash(std::uint32_t kind) {
	return kind == MagicBolt || kind == MagicAreaOrb || kind == EliteMagicOrb;
}
inline constexpr bool KnownDeferredLaunchShadow(std::uint32_t kind) { return kind == EliteMeteor || kind == EliteBurstArrow; }

inline constexpr bool HasNativeLaunchWorldTerminalProof(const Phase::Flight& f) {
	constexpr auto required = Phase::LaunchWorldFactsCaptured | Phase::LaunchWorldResolverAbsent;
	const auto world = f.launchWorldEvidence;
	const auto scope = f.splashSourceFlags;
	// charactersOnly bypasses both generic WorldProjectileContact and world
	// durability from splash. An installed resolver still blocks this proof.
	return (world & required) == required && !(world & ~(required | Phase::LaunchWorldDurabilityPoolEmpty)) &&
		(scope & Phase::SplashAuthoredCaptured) && !(scope & (Phase::SplashScopedFlight | Phase::SplashTerrainBurst)) &&
		((world & Phase::LaunchWorldDurabilityPoolEmpty) || (scope & Phase::SplashCharactersOnly));
}

inline bool ValidDeferredRawRecipe(const Phase::Flight& f, const PrephaseSplash& r) {
	const auto scope = f.splashSourceFlags;
	constexpr auto required = Phase::SplashAuthoredCaptured | Phase::SplashNpcSource | Phase::SplashSourceHasStats |
		Phase::SplashSourceHasTransform;
	// These projectile types can trigger native launch. Do not accept a
	// contradictory plain-no-launch claim or synthesized recipe callback.
	return (scope & required) == required && !(scope & ~(required | Phase::SplashCharactersOnly)) &&
		!r.plainNoLaunch && r.charactersOnly == ((scope & Phase::SplashCharactersOnly) != 0u) &&
		r.maxTargets == f.splashMaxTargets && std::memcmp(&r.radius, &f.splashRadius, sizeof r.radius) == 0 &&
		std::memcmp(&r.damageScale, &f.splashDamageScale, sizeof r.damageScale) == 0;
}

// The first rejected raw row per phase is sufficient. The host chooses when
// to print this witness; the packer does not mutate any evidence sinks.
inline void PrintSplashRejection(std::uint64_t visit, std::uint64_t step, const Rejection& r) {
	if (!r.reasons) return;
	std::printf("[LegionProjectileOrderedSplashRejected] visit=%llu step=%llu reasons=%u dense=%u actorOrdinal=%u entity=%u generation=%u owner=%u ownerGeneration=%u creation=%llu kind=%u rawScope=%u radius=%.9g scale=%.9g knockback=%.9g cap=%u\n",
		static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step), r.reasons, r.dense, r.actorOrdinal,
		r.entity, r.generation, r.owner, r.ownerGeneration, static_cast<unsigned long long>(r.creation), r.kind, r.rawScope,
		r.radius, r.damageScale, r.knockback, r.cap);
}
inline constexpr std::uint32_t Lo(std::uint64_t v) { return static_cast<std::uint32_t>(v); }
inline constexpr std::uint32_t Hi(std::uint64_t v) { return static_cast<std::uint32_t>(v >> 32u); }
inline constexpr Abi::Key MakeKey(const Phase::Batch& src, const Phase::Flight& f) {
	return {f.entity, f.generation, Lo(f.creation), Hi(f.creation), Lo(src.step), Hi(src.step), Phase::PhaseToken, src.catalog.revision};
}
inline constexpr bool SameKey(const Abi::Key& a, const Abi::Key& b) {
	return a.entity == b.entity && a.generation == b.generation && a.creationLo == b.creationLo && a.creationHi == b.creationHi &&
		a.stepLo == b.stepLo && a.stepHi == b.stepHi && a.phaseToken == b.phaseToken && a.worldRevision == b.worldRevision;
}
inline constexpr std::uint32_t CoverOwner(const Phase::Flight& f) {
	return !(f.flags & Phase::OwnerExists) ? 0u : (f.flags & Phase::OwnerDeployed) ? f.owner : Guard::CoverDenied;
}
inline constexpr std::uint32_t LifetimeFlags(const Phase::Flight& f) {
	// Skip is precisely BeginFlight's original "simulation inactive" input.
	return ((f.flags & Phase::HasTransform) ? Abi::SlotHasTransform : 0u) |
		((f.flags & Phase::OwnerExists) ? Abi::SlotOwnerExists : 0u) |
		((f.flags & Phase::OwnerDeployed) ? Abi::SlotOwnerDeployed : 0u) |
		((f.flags & Phase::BelongsToVisit) ? Abi::SlotBelongsToVisit : 0u) |
		((f.flags & Phase::Active) ? Abi::SlotActive : 0u) |
		(f.action != Phase::FlightAction::Skip ? Abi::SlotSimulationActive : 0u);
}
inline Phase::FlightAction Classify(std::uint32_t flags, float remaining, float dt) {
	constexpr auto require = Abi::SlotHasTransform | Abi::SlotOwnerDeployed | Abi::SlotBelongsToVisit | Abi::SlotActive;
	if (!(flags & Abi::SlotSimulationActive)) return Phase::FlightAction::Skip;
	if ((flags & require) != require) return Phase::FlightAction::Expire;
	const float debited = remaining - dt;
	return debited <= 0.f ? Phase::FlightAction::Expire : Phase::FlightAction::Advance;
}

inline bool StatsFinite(const Phase::Actor& a) {
	return std::isfinite(a.health) && std::isfinite(a.lastDamage) && std::isfinite(a.hitStun) && std::isfinite(a.iframe) &&
		std::isfinite(a.hitFlashRemaining) && std::isfinite(a.deathTimer) && std::isfinite(a.maxShield) &&
		std::isfinite(a.shield) && std::isfinite(a.shieldContactPulse) && std::isfinite(a.armor);
}

inline bool ValidLaunchActorSeed(const Phase::Actor& a) {
	const auto& s = a.launch;
	const auto flags = s.actorFlags;
	if (!a.launchCaptured || a.entity != s.entity || a.generation != s.generation || s.reserved ||
		(flags & ~Launch::AllActorFlags) || !(flags & Launch::TransformPresent) ||
		((flags & Launch::TacticEnabled) && !(flags & Launch::TacticPresent)) ||
		((flags & (Launch::RagdollActive | Launch::RagdollRuntimeEnabled)) && !(flags & Launch::RagdollPresent)) ||
		((flags & Launch::StatsPresent) != 0u) != ((a.flags & Phase::StatsPresent) != 0u) ||
		((flags & Launch::ActionPresent) != 0u) != ((a.flags & Phase::ActionPresent) != 0u)) return false;
	if ((flags & Launch::StatsPresent) && std::memcmp(&s.hitStunRemaining, &a.hitStun, sizeof s.hitStunRemaining)) return false;
	if ((flags & Launch::TacticPresent) && (s.tacticRole > Launch::EliteSupportRole || s.mobilityState > Launch::MobilityLunge ||
		!Geometry::Finite3(s.launchVelocity) || !std::isfinite(s.launchGroundY) || !std::isfinite(s.launchAirTime) ||
		!std::isfinite(s.launchTimeRemaining) || !std::isfinite(s.launchLandingRecovery) || !std::isfinite(s.launchSpinSpeed) ||
		!std::isfinite(s.mobilityTimeRemaining))) return false;
	if ((flags & Launch::ActionPresent) && (!std::isfinite(s.committedMoveDistance) ||
		!std::isfinite(s.committedMoveRemaining) || !std::isfinite(s.moveLockRemaining))) return false;
	return !(flags & Launch::RagdollPresent) ||
		(s.ragdollPoseProfile <= Launch::RagdollCollapse && Geometry::Finite3(s.ragdollLinearVelocity) && std::isfinite(s.ragdollLastImpactStrength));
}

template<class ResolvePose, class ReadSplash>
Status Pack(const Phase::Batch& src, const Geometry::Inputs& geo, const Options& options,
	ResolvePose&& resolvePose, ReadSplash&& readSplash, Inputs& out) {
	out.Reset();
	const auto fail = [&](Status status) { out.Reset(); return status; };
	const auto& cat = src.catalog;
	if (!options.residentEpoch || !options.transactionToken || !src.visit || !src.step || !src.world ||
		!(src.dt > 0.f && src.dt <= .1f) || !cat.revision || cat.complete != 1u ||
		cat.backend != LegionResidentProjectileWorldAbi::KinematicFallback || cat.bodyCount != src.bodies.size() ||
		cat.bodyCount > LegionResidentProjectileWorldAbi::MaxDenseBodies) return Status::BadFrame;
	if (src.flights.empty()) return Status::Empty;
	if (src.unsupported & ~Phase::SpecialFlight) return Status::PhaseUnsupported;
	if (src.actors.size() > Phase::MaxActors || src.flights.size() > Phase::MaxFlights || geo.jobs.size() > Geometry::MaxJobs)
		return Status::Capacity;
	if (geo.visit != src.visit || geo.step != src.step || geo.worldRevision != cat.revision || geo.unsupported != src.unsupported ||
		geo.skippedAdvance || geo.denseActions.size() != src.flights.size() || geo.denseToGeometry.size() != src.flights.size() ||
		geo.shapes.size() != src.actors.size() || geo.flights.size() != geo.segments.size() ||
		geo.geometryToDense.size() != geo.segments.size()) return Status::BadGeometry;
	const auto actors = static_cast<std::uint32_t>(src.actors.size());
	const auto slots = static_cast<std::uint32_t>(src.flights.size());
	std::uint32_t nextAdvance = 0u, nextCandidate = 0u, hitEnd = 0u;
	std::uint64_t boundEffects = 0u;
	bool allowSplash = false;
	for (std::uint32_t dense = 0; dense < slots; ++dense) {
		const auto& f = src.flights[dense];
		const auto key = MakeKey(src, f);
		const auto advance = geo.denseToGeometry[dense];
		auto flags = LifetimeFlags(f);
		if (!f.entity || !f.generation || f.denseOrdinal != dense || geo.denseActions[dense] != f.action ||
			Classify(flags, f.remainingSeconds, src.dt) != f.action || (f.flags & ~1023u) ||
			f.hitOffset != hitEnd || f.hitCount > src.priorHitIds.size() - hitEnd) return fail(Status::BadSlot);
		hitEnd += f.hitCount;
		if (f.action == Phase::FlightAction::Advance) {
			constexpr auto required = Phase::FiniteAdvance | Phase::GeometryCompatible;
			if ((f.flags & required) != required || !(flags & Abi::SlotOwnerExists) || !f.owner || !f.ownerGeneration ||
				!f.creation || f.faction > 2u || !std::isfinite(f.damage) || !std::isfinite(f.targetIframe) ||
				!std::isfinite(f.hitStun) || !std::isfinite(f.remainingSeconds) || !std::isfinite(f.gravity) ||
				!Geometry::Finite3(f.start) || !Geometry::Finite3(f.velocity)) return fail(Status::BadSlot);
			if (advance != nextAdvance || advance >= geo.segments.size() || geo.geometryToDense[advance] != dense)
				return fail(Status::BadGeometry);
			const auto& segment = geo.segments[advance];
			const auto& old = geo.flights[advance];
			const bool guard = (f.flags & Phase::NativeCanHitPlate) != 0u;
			const auto segmentFlags = Body::OriginalMode | Body::WorldComplete | (guard ? Body::FlightMayGuard : 0u);
			if (!SameKey(key, segment.key) || !SameKey(key, old.key) || segment.sourceOwner != f.owner || old.sourceOwner != f.owner ||
				old.flightOrdinal != advance || segment.segmentRevision != 1u || old.segmentRevision != 1u || segment.flags != segmentFlags ||
				old.candidateOffset != nextCandidate || old.candidateOffset != segment.candidateBase || old.candidateCount != segment.candidateCount ||
				old.candidateCount > geo.jobs.size() - nextCandidate || guard != ((old.flags & Geometry::CanHitPlate) != 0u) ||
				std::memcmp(segment.start, f.start, sizeof segment.start) || std::memcmp(segment.end, f.proposed, sizeof segment.end) ||
				std::memcmp(&segment.radius, &f.radius, sizeof segment.radius)) return fail(Status::BadGeometry);
			if (guard && (!(f.flags & Phase::PhysicalArrow) || !(f.damage > 0.f))) return fail(Status::BadSlot);
			for (std::uint32_t i = 0; i < old.candidateCount; ++i) {
				const auto& job = geo.jobs[nextCandidate + i];
				if (!SameKey(key, job.body.key) || job.body.flightOrdinal != advance || job.body.segmentRevision != 1u ||
					job.body.sourceOrdinal != i || job.body.candidateRow != nextCandidate + i || job.body.actorOrdinal >= actors ||
					job.body.actorEntity != src.actors[job.body.actorOrdinal].entity ||
					job.body.actorGeneration != src.actors[job.body.actorOrdinal].generation || job.body.actorRevision != cat.revision ||
					job.coverSourceOwner != CoverOwner(f)) return fail(Status::BadGeometry);
			}
			nextCandidate += old.candidateCount;
			++nextAdvance;
			const bool direct = (f.flags & Phase::SimpleDirect) != 0u;
			if (direct && KnownDeferredLaunchShadow(f.kind)) {
				out.Reset();
				out.rejection = {DeferredRawRecipeMismatch, dense, Abi::NoRow, f.entity, f.generation, f.owner,
					f.ownerGeneration, f.kind, f.splashSourceFlags, f.splashMaxTargets, f.creation, f.splashRadius, f.splashDamageScale, f.knockback};
				return Status::SplashUnsupported;
			}
			Abi::SplashSpec spec{};
			Launch::FlightMetadata launch{};
			if (!direct) {
				const PrephaseSplash recipe = readSplash(f);
				const bool plain = KnownNoLaunchSplash(f.kind);
				const bool eliteScratch = options.allowEliteLaunchScratch && KnownDeferredLaunchShadow(f.kind);
				const bool deferred = (options.allowDeferredLaunchShadow || eliteScratch) && KnownDeferredLaunchShadow(f.kind);
				const std::uint32_t rejects = (!(src.unsupported & Phase::SpecialFlight) ? NoSpecialScope : 0u) |
					(!plain && !deferred ? UnsupportedKind : 0u) | (!recipe.captured ? NoCapturedNpcRecipe : 0u) |
					(!recipe.sourceHasStats ? NoSourceStats : 0u) | (!recipe.sourceHasTransform ? NoSourceTransform : 0u) |
					(!recipe.nonScopedNoTerrainBurst ? ScopedOrTerrain : 0u) | (!deferred && !recipe.plainNoLaunch ? NoPlainLaunchProof : 0u) |
					(!(recipe.radius > 0.f) || !std::isfinite(recipe.radius) ? BadRadius : 0u) |
					(!std::isfinite(recipe.damageScale) ? BadScale : 0u) | (!std::isfinite(f.knockback) ? BadKnockback : 0u) |
					(!recipe.maxTargets ? ZeroCap : 0u) | (deferred && !ValidDeferredRawRecipe(f, recipe) ? DeferredRawRecipeMismatch : 0u) |
					(eliteScratch && (!f.launchInputCaptured || f.launchKind != f.kind || f.launchActionSerial != Lo(f.actionSerial)) ? LaunchInputUnavailable : 0u);
				if (rejects) {
					out.Reset();
					out.rejection = {rejects, dense, Abi::NoRow, f.entity, f.generation, f.owner, f.ownerGeneration, f.kind,
						f.splashSourceFlags, recipe.maxTargets, f.creation, recipe.radius, recipe.damageScale, f.knockback};
					return Status::SplashUnsupported;
				}
				flags |= Abi::SlotHasSplash;
				spec = {key, recipe.radius, recipe.damageScale, f.knockback, recipe.maxTargets,
					recipe.charactersOnly ? SplashCharactersOnly : 0u, f.faction, CoverOwner(f),
					Abi::SplashSourceReady | (deferred ? Abi::SplashDeferredLaunch : Abi::SplashPlainNoLaunch)};
				allowSplash = true;
				if (eliteScratch) {
					++out.eliteLaunchScratchFlights;
					launch = {key, f.launchKind, f.launchActionSerial, Launch::LaunchSourceReady |
						(HasNativeLaunchWorldTerminalProof(f) ? Launch::LaunchWorldTerminalSafe : 0u), 0u};
				} else if (deferred) ++out.deferredLaunchShadowFlights;
				if (!deferred || eliteScratch) boundEffects += (std::min)(recipe.maxTargets, actors);
			}
			if (options.allowEliteLaunchScratch) out.launchFlights.push_back(launch);
			out.splashSpecs.push_back(spec);
			out.flights.push_back({key, advance, 1u, old.candidateOffset, old.candidateCount,
				Geometry::CompleteOrder | Geometry::PhaseKnown | Geometry::WorldTerminalSafe |
				(direct ? Geometry::DirectOnly : 0u) | (guard ? Geometry::CanHitPlate : 0u), f.owner, 0u, 0u,
				f.damage, f.hitStun, f.targetIframe, 0.f});
			flags |= Abi::SlotOrdinaryFlight;
		} else if (advance != Abi::NoRow) return fail(Status::BadGeometry);
		out.slots.push_back({key, dense, advance, flags, f.owner, f.remainingSeconds, f.gravity, f.ownerGeneration, 0u,
			{f.start[0], f.start[1], f.start[2]}, 0.f, {f.velocity[0], f.velocity[1], f.velocity[2]}, 0.f});
	}
	if (nextAdvance != geo.segments.size() || nextCandidate != geo.jobs.size() || hitEnd != src.priorHitIds.size())
		return fail(Status::BadGeometry);
	if (((src.unsupported & Phase::SpecialFlight) != 0u) != allowSplash) return fail(Status::PhaseUnsupported);
	if (allowSplash && (actors > options.splashScratchCapacity || boundEffects > options.splashEffectCapacity)) return fail(Status::Capacity);
	const bool allowLaunch = out.eliteLaunchScratchFlights != 0u;
	for (std::uint32_t i = 0; i < actors; ++i) {
		const auto& a = src.actors[i];
		const auto& shape = geo.shapes[i];
		if (!a.entity || !a.generation || shape.entity != a.entity || shape.generation != a.generation ||
			shape.revision != cat.revision || (a.flags & ~255u) ||
			((a.flags & Phase::StatsPresent) && (a.faction > 2u || !StatsFinite(a)))) return fail(Status::BadActor);
		if (allowSplash && (a.flags & Phase::DamageableWorld)) {
			out.Reset();
			out.rejection.reasons = DamageableWorldActor;
			out.rejection.actorOrdinal = i;
			out.rejection.entity = a.entity;
			out.rejection.generation = a.generation;
			return Status::SplashUnsupported;
		}
		if (allowLaunch) {
			if (!ValidLaunchActorSeed(a)) {
				out.Reset();
				out.rejection.reasons = LaunchInputUnavailable;
				out.rejection.actorOrdinal = i;
				out.rejection.entity = a.entity;
				out.rejection.generation = a.generation;
				return Status::SplashUnsupported;
			}
			out.launchActors.push_back(a.launch);
		}
		const bool alive = (a.flags & (Phase::StatsPresent | Phase::CombatAlive)) == (Phase::StatsPresent | Phase::CombatAlive);
		const bool guard = (a.flags & (Phase::GuardRaised | Phase::PlateSampled)) == (Phase::GuardRaised | Phase::PlateSampled);
		out.actors.push_back({{a.health, a.lastDamage, a.hitStun, a.iframe, a.hitFlashRemaining, a.deathTimer,
			a.maxShield, a.shield, a.shieldContactPulse, alive ? 1u : 0u}, a.entity, a.generation, cat.revision,
			ActorKnown | ((a.flags & Phase::HurtboxEnabled) ? ActorHurtbox : 0u) | (guard ? ActorGuardReady : 0u), a.armor, 0u});
		if (allowSplash) {
			Geometry::PoseBinding pose{};
			if (alive && (a.flags & Phase::HurtboxEnabled) && Geometry::HasShape(a)) pose = resolvePose(a.entity, a.generation, a.root);
			if (pose.motionIndex >= Geometry::MaxActors || pose.residentIndex >= Geometry::MaxActors) pose = {};
			const auto flags = SplashKnown | SplashIdentityAlive | SplashTransform |
				((a.flags & Phase::HurtboxEnabled) ? SplashHurtbox : 0u) | ((a.flags & Phase::StatsPresent) ? SplashStats : 0u) |
				(alive ? SplashCombatAlive : 0u) | ((a.flags & Phase::Deployed) ? SplashDeployed : 0u);
			out.splashActors.push_back({{a.root[0], a.root[1], a.root[2]}, a.entity, {a.offset[0], a.offset[1], a.offset[2]}, a.generation,
				{a.cells.minX, a.cells.minZ, a.cells.maxX, a.cells.maxZ}, a.faction, flags, i, a.iframe,
				pose.motionIndex, pose.residentIndex, cat.revision, 0u});
		}
	}
	if (!allowSplash) out.splashSpecs.clear();
	if (!allowLaunch) out.launchFlights.clear();
	out.plan = {Lo(src.step), Hi(src.step), Phase::PhaseToken, cat.revision, Lo(src.visit), Hi(src.visit), options.residentEpoch,
		Lo(options.transactionToken), Hi(options.transactionToken), slots, nextAdvance, actors,
		Abi::BatchInputsComplete | (allowSplash ? Abi::BatchAllowPlainSplash : 0u) |
		(allowLaunch ? Abi::BatchAllowEliteLaunch : 0u), allowSplash ? actors : 0u,
		static_cast<std::uint32_t>(boundEffects), src.dt};
	out.dispatch = {0u, slots, out.plan.stepLo, out.plan.stepHi, out.plan.phaseToken, cat.revision,
		out.plan.visitLo, out.plan.visitHi, options.residentEpoch, 0u, 0u, 0u};
	return Status::Ready;
}
}
