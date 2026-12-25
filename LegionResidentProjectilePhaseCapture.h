#pragma once

#include "LegionResidentProjectileGuardAbi.h"
#include "LegionResidentProjectileLaunchAbi.h"
#include "LegionResidentProjectileWorldAbi.h"
#include "ProjectileHurtboxCellOrder.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace LegionResidentProjectilePhaseCapture {
inline constexpr std::uint32_t PhaseToken = 1;
inline constexpr std::size_t MaxActors = 4096, MaxFlights = 512, MaxPriorHitIds = 8192;
enum Unsupported : std::uint32_t {
	None = 0u, SnapshotUnavailable = 1u << 0, ActorCapacity = 1u << 1, FlightCapacity = 1u << 2,
	HitCapacity = 1u << 3, WrongChronology = 1u << 4, WorldChanged = 1u << 5, InvalidGeometry = 1u << 6,
	SpecialFlight = 1u << 7, WorldDurability = 1u << 8, CompanionLink = 1u << 9, LiveScreen = 1u << 10,
	DamageOverride = 1u << 11, InvalidShield = 1u << 12, InvalidNativePlayer = 1u << 13,
};
enum ActorFlags : std::uint32_t {
	StatsPresent = 1u, CombatAlive = 2u, HurtboxEnabled = 4u, DamageableWorld = 8u, Deployed = 16u,
	GuardRaised = 32u, PlateSampled = 64u, ActionPresent = 128u,
};
enum class FlightAction : std::uint32_t { Skip, Expire, Advance };
enum FlightFlags : std::uint32_t {
	HasTransform = 1u, OwnerExists = 2u, OwnerDeployed = 4u, BelongsToVisit = 8u, Active = 16u,
	FiniteAdvance = 32u, SimpleDirect = 64u, PhysicalArrow = 128u,
	GeometryCompatible = 256u, NativeCanHitPlate = 512u,
};
enum SplashSourceFlags : std::uint32_t {
	SplashAuthoredCaptured = 1u, SplashNpcSource = 2u, SplashSourceHasStats = 4u, SplashSourceHasTransform = 8u,
	SplashCharactersOnly = 16u, SplashTerrainBurst = 32u, SplashScopedFlight = 64u, SplashPlainNoLaunch = 128u,
};
enum LaunchWorldEvidence : std::uint32_t {
	LaunchWorldFactsCaptured = 1u, LaunchWorldResolverAbsent = 2u, LaunchWorldDurabilityPoolEmpty = 4u,
};

// One row from the physical mHurtboxes pool; 'sourceOrdinal' never depends on
// which arrows or actors eventually hit. A pre-phase plate is immutable; the
// mutable shield charge, i-frames and life are initialized exactly once here.
struct ShieldCellUnion {
	float centerXZ[2]{};
	float radius{};
	bool included{}; // set only where the native grid unions these exact bounds
};
struct Actor {
	std::uint32_t sourceOrdinal{}, entity{}, generation{}, faction{}, flags{};
	std::uint64_t deploymentRevision{};
	ProjectileHurtboxCellOrder::CellRect cells{};
	float root[3]{}, offset[3]{}, half[3]{}, scale[3]{}, facingXZ[2]{};
	float health{}, shield{}, maxShield{}, iframe{}, armor{}, hitStun{};
	float lastDamage{}, hitFlashRemaining{}, deathTimer{}, shieldContactPulse{};
	std::uint32_t plateSampleStamp{};
	LegionResidentProjectileGuardAbi::Plate plate{};
	ShieldCellUnion shieldCellUnion{};
	LegionResidentProjectileLaunchAbi::Actor launch{};
	bool launchCaptured{};
};
struct Flight {
	std::uint32_t denseOrdinal{}, entity{}, generation{}, owner{}, ownerGeneration{}, faction{}, kind{}, flags{};
	std::uint64_t creation{}, actionSerial{};
	std::uint32_t combatAction{}, hitOffset{}, hitCount{};
	FlightAction action{};
	float start[3]{}, velocity[3]{}, fallbackForward[3]{}, proposed[3]{}, incomingXZ[2]{};
	float remainingSeconds{}, gravity{}, radius{}, damage{}, targetIframe{}, hitStun{}, knockback{};
	float splashRadius{}, splashDamageScale{};
	std::uint32_t splashMaxTargets{}, splashSourceFlags{};
	ProjectileHurtboxCellOrder::CellRect cells{};
	std::uint32_t launchKind{}, launchActionSerial{};
	std::uint32_t launchWorldEvidence{};
	bool launchInputCaptured{};
};
// Scene-owned player (not an NPC resident). This identifies an existing
// pre-flight native hurtbox row only; it does not attest a device pose.
struct NativePlayerIdentity {
	std::uint32_t entity{}, generation{};
	constexpr bool IsValid() const { return entity != 0u && generation != 0u; }
	constexpr bool Matches(std::uint32_t actor, std::uint32_t lifeGeneration) const {
		return IsValid() && entity == actor && generation == lifeGeneration;
	}
};
struct Batch {
	std::uint64_t visit{}, step{};
	const void* world{};
	float dt{};
	std::uint32_t unsupported{};
	LegionResidentProjectileWorldAbi::Catalog catalog{};
	LegionResidentProjectileWorldAbi::Terrain terrain{};
	std::vector<LegionResidentProjectileWorldAbi::Body> bodies;
	std::vector<Actor> actors;
	std::vector<Flight> flights;
	std::vector<std::uint32_t> priorHitIds;
	NativePlayerIdentity nativePlayer{};
	bool Complete() const { return !unsupported && catalog.complete == 1u && !flights.empty(); }
};

class Capture {
public:
	template<class Export>
	bool Begin(const void* world, std::uint64_t visit, std::uint64_t step, float dt, Export&& exportWorld) {
		if (!world || !visit || !step || !(dt > 0.0f)) return false;
		if (batch_.visit == visit && batch_.step == step) {
			batch_.unsupported |= WrongChronology;
			return false;
		}
		state_ = Collecting;
		batch_.visit = visit; batch_.step = step; batch_.world = world; batch_.dt = dt;
		batch_.unsupported = None; batch_.catalog = {}; batch_.terrain = {};
		batch_.nativePlayer = {};
		batch_.bodies.clear(); batch_.actors.clear(); batch_.flights.clear(); batch_.priorHitIds.clear();
		if (!exportWorld(batch_.bodies, batch_.terrain, batch_.catalog) || !batch_.catalog.revision ||
			batch_.catalog.complete != 1u || batch_.bodies.size() != batch_.catalog.bodyCount) batch_.unsupported |= SnapshotUnavailable;
		return true;
	}
	void Reject(Unsupported reason) { if (state_ != Idle) batch_.unsupported |= reason; }
	void RejectDuplicate(std::uint64_t visit, std::uint64_t step) {
		if (Matches(visit, step)) Reject(WrongChronology);
	}
	const Batch& Draft() const { return batch_; }
	void AddActor(const Actor& actor, NativePlayerIdentity nativePlayer = {}) {
		if (state_ != Collecting) { Reject(WrongChronology); return; }
		if (batch_.actors.size() == MaxActors) { Reject(ActorCapacity); return; }
		if (!actor.entity || !actor.generation || (!batch_.actors.empty() && actor.sourceOrdinal <= batch_.actors.back().sourceOrdinal)) {
			Reject(WrongChronology); return;
		}
		batch_.actors.push_back(actor);
		if (nativePlayer.entity || nativePlayer.generation) {
			if (!nativePlayer.Matches(actor.entity, actor.generation) || batch_.nativePlayer.IsValid() ||
				!(actor.flags & HurtboxEnabled) || (actor.flags & DamageableWorld)) {
				Reject(InvalidNativePlayer);
				return;
			}
			batch_.nativePlayer = nativePlayer;
		}
	}
	void AddFlight(Flight flight, const std::vector<std::uint32_t>& priorHits) {
		if (state_ != Collecting) { Reject(WrongChronology); return; }
		if (batch_.flights.size() == MaxFlights) { Reject(FlightCapacity); return; }
		if (!flight.entity || !flight.generation || flight.denseOrdinal != batch_.flights.size()) { Reject(WrongChronology); return; }
		if (priorHits.size() > MaxPriorHitIds - batch_.priorHitIds.size()) Reject(HitCapacity);
		else {
			flight.hitOffset = static_cast<std::uint32_t>(batch_.priorHitIds.size());
			flight.hitCount = static_cast<std::uint32_t>(priorHits.size());
			batch_.priorHitIds.insert(batch_.priorHitIds.end(), priorHits.begin(), priorHits.end());
		}
		batch_.flights.push_back(flight);
	}
	void Freeze(std::size_t denseCount) {
		if (state_ != Collecting) { Reject(WrongChronology); return; }
		if (batch_.flights.size() != denseCount && !(batch_.unsupported & FlightCapacity)) Reject(WrongChronology);
		state_ = Frozen;
	}
	void Seal(std::uint32_t worldRevision) {
		if (state_ != Frozen) { Reject(WrongChronology); return; }
		if (batch_.catalog.revision && batch_.catalog.revision != worldRevision) Reject(WorldChanged);
		state_ = Sealed;
	}
	const Batch* ForStep(std::uint64_t visit, std::uint64_t step) const {
		return state_ == Sealed && Matches(visit, step) ? &batch_ : nullptr; // inspect unsupported bits/Complete()
	}
	const Batch* FrozenForStep(std::uint64_t visit, std::uint64_t step) const {
		return state_ == Frozen && Matches(visit, step) && batch_.Complete() ? &batch_ : nullptr;
	}
private:
	bool Matches(std::uint64_t visit, std::uint64_t step) const { return visit && step && batch_.visit == visit && batch_.step == step; }
	enum { Idle, Collecting, Frozen, Sealed } state_ = Idle;
	Batch batch_;
};
inline Capture& GetCapture() { static Capture capture; return capture; }
}
