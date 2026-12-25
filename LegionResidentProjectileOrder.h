#pragma once

#include "CharacterShieldDefense.h"

#include <algorithm>
#include <cstdint>
#include <limits>

// Arithmetic/order contract for the original fixed-step legion projectile lane.
// Geometry, actor eligibility, wall access, shield wear, damage and event sinks
// remain with the native producers. Not a scheduler or a new runtime path.
namespace LegionResidentProjectileOrder {
struct EntityKey {
	std::uint32_t id = 0;
	std::uint32_t generation = 0;
};

inline constexpr bool SameEntity(EntityKey a, EntityKey b) {
	return a.id != 0 && a.id == b.id && a.generation == b.generation;
}

struct FlightKey {
	EntityKey projectile{};
	std::uint64_t creation = 0;
	std::uint64_t fixedStep = 0; // transport token; not the creation serial or pool ordinal
};

inline constexpr bool SameFlight(FlightKey a, FlightKey b) {
	return SameEntity(a.projectile, b.projectile) && a.creation == b.creation && a.fixedStep == b.fixedStep;
}

enum class FlightAdvance { Skip, Expire, Trace };

// A disabled simulation slot is skipped, not expired. ownerDeployed means the
// current ECS handle/deployment; do not use the owner's combat-health alive bit.
inline constexpr FlightAdvance BeginFlight(bool simulationActive, bool activeWithTransform,
	bool ownerDeployed, bool belongsToVisit, float dt, float& remainingSeconds) {
	if (!simulationActive) return FlightAdvance::Skip;
	if (!activeWithTransform || !ownerDeployed || !belongsToVisit) return FlightAdvance::Expire;
	remainingSeconds -= dt;
	return remainingSeconds <= 0.f ? FlightAdvance::Expire : FlightAdvance::Trace;
}

enum class WorldKind { None, Solid, Terrain };
struct WorldHit {
	WorldKind kind = WorldKind::None;
	float meters = (std::numeric_limits<float>::max)();
	std::uint64_t ownerKey = 0;
};

// KinematicFallback's native order: filter and visit solids in source order,
// then sample the heightfield. A later equal solid or terrain cannot replace.
// Feed real finite, in-segment backend samples; this does not query the map.
inline constexpr bool TakeWorldSample(WorldHit& current, WorldHit sample) {
	if (sample.kind == WorldKind::None || !(sample.meters < current.meters)) return false;
	current = sample;
	return true;
}

inline constexpr float kNoContact = 1.0001f;
enum class ContactKind { None, Solid, Terrain, Screen, Body, Guard };
struct Contact {
	ContactKind kind = ContactKind::None;
	float t = kNoContact;
	EntityKey actor{}; // only for Body/Guard; world contact payload stays with its producer
};

inline constexpr Contact StartContact(WorldHit world, float travelMeters) {
	if (world.kind == WorldKind::None || !(travelMeters > 1.e-5f)) return {};
	return { world.kind == WorldKind::Terrain ? ContactKind::Terrain : ContactKind::Solid,
		(std::max)(0.f, (std::min)(1.f, world.meters / travelMeters)), {} };
}

// A live, authorized screen may replace the initial world winner strictly before it.
// Call before actors, if the original attack has this optional feature.
inline constexpr bool TakeScreenSample(Contact& current, float t) {
	if (!(t < current.t)) return false;
	current = {ContactKind::Screen, t, {}};
	return true;
}

struct ActorSample {
	EntityKey actor{};
	bool bodyHitWithAccess = false;
	float bodyT = 0.f;
	CharacterShieldDefense::PlateContact guard{}; // after physical-arrow, equipment and frontal checks
	bool guardHasAccess = false;
};

// Feed only unique, live eligible identities in restored native cell/source order.
// Body access is its own center ray; plate access uses the shield probe instead.
// A guarded candidate is NOT a min-sort key: later bodies use strict <, but a
// later guard needs the native epsilon against the earlier winner or its own body.
inline bool TakeActorSample(Contact& current, const ActorSample& sample) {
	const bool body = sample.bodyHitWithAccess && sample.bodyT < current.t;
	if (sample.guardHasAccess && CharacterShieldDefense::PlateFirst(sample.guard, body ? sample.bodyT : current.t)) {
		current = {ContactKind::Guard, sample.guard.t, sample.actor};
		return true;
	}
	if (!body) return false;
	current = {ContactKind::Body, sample.bodyT, sample.actor};
	return true;
}

enum class CommitLane { Requery, ContinueFlight, World, Screen, IFrame, Guard, Body };

struct ActorCommitView {
	EntityKey actor{};
	bool stillEligible = false; // recomputed live, including enabled hurtbox + stats.alive + faction
	float invulnerableRemaining = 0.f;
	bool guardStillEligible = false; // includes stats + shield state, current contact and access provenance
};

struct CommitDecision {
	CommitLane lane = CommitLane::Requery;
	bool rememberTargetId = false;
	bool expireAfterCommit = false;
};

// The caller must still prove that resident world/access and candidates reflect
// the native same-step state after earlier projectile commits. If a recorded
// actor went stale or dead, requery instead of silently expiring or missing:
// the next candidate/world contact may now be the native winner.
inline constexpr CommitDecision DecideCommit(FlightKey producedFor, FlightKey liveFlight,
	Contact contact, ActorCommitView actor = {}) {
	if (!SameFlight(producedFor, liveFlight)) return {};
	switch (contact.kind) {
	case ContactKind::None: return {CommitLane::ContinueFlight, false, false};
	case ContactKind::Solid:
	case ContactKind::Terrain: return {CommitLane::World, false, true};
	case ContactKind::Screen: return {CommitLane::Screen, false, true};
	case ContactKind::Body:
	case ContactKind::Guard:
		if (!SameEntity(contact.actor, actor.actor) || !actor.stillEligible) return {};
		// A native open iframe never contributed a guard sample. A stale guard
		// can conceal a later body/world hit, so do not promote it to IFrame.
		if (contact.kind == ContactKind::Guard && (!actor.guardStillEligible || actor.invulnerableRemaining > 0.f)) return {};
		// Native still moves to the contact before publishing the ignored event;
		// it neither adds hitEntities nor expires the arrow on an iframe impact.
		if (actor.invulnerableRemaining > 0.f) return {CommitLane::IFrame, false, false};
		return { contact.kind == ContactKind::Guard ? CommitLane::Guard : CommitLane::Body, true, true };
	}
	return {};
}

// Invoke for an admitted direct body contact, after native CommitCharacterImpact.
// CombatHit is unconditional on damage; CombatDamage is NOT based on health delta.
inline constexpr bool EmitsDirectDamageEvent(float appliedDamage) {
	return appliedDamage > 0.01f;
}

// Evaluate with live values AFTER the native splash call. CommitCharacterImpact
// only updates health/action; neither the ECS lifetime nor combat alive flag is
// inferred from it before that call. Death side effects remain with ECS.
inline constexpr bool OwesDirectDeath(float healthAfterSplash, bool combatAliveAfterSplash) {
	return healthAfterSplash <= 0.f && combatAliveAfterSplash;
}
}
