#pragma once

#include "LegionResidentProjectileBodyAbi.h"
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace LegionResidentProjectileLaunchAbi {

struct FlightMetadata {
	LegionResidentProjectileBodyAbi::Key key;
	std::uint32_t projectileKind, actionSerial, flags, reserved;
};
inline constexpr std::uint32_t LaunchSourceReady = 1u;
inline constexpr std::uint32_t LaunchWorldTerminalSafe = 2u;

// Mirrors Res/legion_resident_projectile_launch_math.hlsli. These are internal
// scratch values, not an ECS component, readback protocol or new launch mode.
struct Event {
	float impactCenter[3]; std::uint32_t projectileKind;
	float projectileVelocity[3]; std::uint32_t actionSerial;
	float postDamageTargetRoot[3]; float damageGateValue;
	std::uint32_t entity, generation, reserved0, reserved1;
};

struct Actor {
	float launchVelocity[3]; std::uint32_t entity;
	float launchGroundY, launchAirTime, launchTimeRemaining, launchLandingRecovery;
	float launchSpinSpeed, mobilityTimeRemaining, hitStunRemaining; std::uint32_t mobilityState;
	float committedMoveDistance, committedMoveRemaining, moveLockRemaining; std::uint32_t generation;
	float ragdollLinearVelocity[3]; float ragdollLastImpactStrength;
	std::uint32_t ragdollPoseProfile, tacticRole, actorFlags, reserved;
};

struct Decision { std::uint32_t status, flags, launchHash, reserved; };

enum : std::uint32_t {
	EliteMeteor = 4u, EliteBurstArrow = 5u, LastKnownProjectileKind = 6u,
	EliteSwordRole = 7u, EliteSupportRole = 10u, MobilityNone = 0u, MobilityLunge = 2u,
	RagdollHeavyLaunch = 5u, RagdollCollapse = 6u,
	TacticPresent = 1u, TacticEnabled = 2u, TransformPresent = 4u, StatsPresent = 8u,
	ActionPresent = 16u, RagdollPresent = 32u, RagdollActive = 64u, RagdollRuntimeEnabled = 128u, AllActorFlags = 255u,
	NoOp = 0u, Applied = 1u, Rejected = 2u,
	StartingLaunch = 1u, ActionChanged = 2u, RagdollChanged = 4u, EliteResistance = 8u,
};

// The ordered damage operation supplies the post-damage actor state and root.
// Direct uses native post-armor appliedDamage; splash uses requested splashDamage
// only after native-equivalent ApplyCombatDamage succeeds. Do not substitute HP
// delta, insert a new death gate, invoke for shield/i-frame selections, or consume
// the launch in locomotion/ragdoll before the surrounding transaction publishes.
static_assert(sizeof(FlightMetadata) == 48u && offsetof(FlightMetadata, projectileKind) == 32u);
static_assert(sizeof(Event) == 64u && sizeof(Actor) == 96u && sizeof(Decision) == 16u);
static_assert(std::is_trivially_copyable_v<Event> && std::is_trivially_copyable_v<Actor> && std::is_trivially_copyable_v<Decision>);
static_assert(offsetof(Event, postDamageTargetRoot) == 32u && offsetof(Event, entity) == 48u &&
	offsetof(Actor, launchSpinSpeed) == 32u && offsetof(Actor, committedMoveDistance) == 48u &&
	offsetof(Actor, ragdollLinearVelocity) == 64u && offsetof(Actor, actorFlags) == 88u);
}
