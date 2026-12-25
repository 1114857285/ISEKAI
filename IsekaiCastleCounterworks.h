#pragma once

#include "CombatWorldObstruction.h"
#include "EcsWorld.h"
#include "IsekaiCastleBattleRules.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

// Game-only counterworks binding. It owns the identity/release registry, not
// character health, device frames, collision publication or visual destruction.
namespace IsekaiCastleCounterworks {
using Side = IsekaiCastleBattle::Side;

struct RoundKey {
	std::uint64_t session = 0, round = 0;
	constexpr bool Valid() const { return session != 0 && round != 0; }
	constexpr bool operator==(const RoundKey& rhs) const { return session == rhs.session && round == rhs.round; }
};

enum class Kind : std::uint8_t { Ram, ArcEngine, BoltEngine, ClimbingGear };
inline constexpr bool CanRelease(Kind kind) { return kind == Kind::ArcEngine || kind == Kind::BoltEngine; }

// Not a Gate or Wall: the existing structural-impact rules deliberately
// reject this value, as do ordinary (round zero) melee, arrow and splash.
inline constexpr auto kNotStructuralBarrier = static_cast<IsekaiSiege::BarrierKind>(0xff);
inline constexpr std::size_t kMaxDevices = 32, kMaxLiveReleases = kMaxDevices * 2;

struct DeviceSpec {
	EcsEntity entity{}; // The authoritative native collision owner, not a render child.
	Side side = Side::Attackers;
	Kind kind = Kind::Ram;
	float durability = 0.f;
};

struct DeviceState {
	float durability = 0.f, maximum = 0.f;
	bool destroyed = false, targetable = false;
};

struct ReleaseKey {
	RoundKey round{};
	EcsEntity device{}, projectile{}, actor{};
	std::uint64_t creationSerial = 0;
};

enum class ContactStatus : std::uint8_t {
	Unavailable, BadRound, UnknownRelease, StaleRelease, InvalidSegment, DuplicateContact,
	Airborne, UnownedSolid, FriendlySolid, DeviceUnavailable, OccludedDevice, PendingNativeCommit
};

struct Contact {
	ContactStatus status = ContactStatus::Unavailable;
	ReleaseKey release{};
	EcsEntity target{};
	Side targetSide = Side::Attackers;
	Kind targetKind = Kind::Ram;
	EcsCombatFaction sourceFaction = EcsCombatFaction::Neutral;
	std::uint32_t actionSerial = 0;
	std::uint64_t firstOwner = 0, blockerOwner = 0;
	DirectX::XMFLOAT3 point{}, normal{};
	float payloadDamage = 0.f;

	// Only permission to attempt the *native* commit. This is never HP damage,
	// a valid route after destruction, or an SDK/runtime evidence receipt.
	bool NeedsNativeCommit() const { return status == ContactStatus::PendingNativeCommit; }
};

namespace Detail {
inline bool Same(EcsEntity a, EcsEntity b) { return a.id == b.id && a.generation == b.generation; }
inline bool Valid(EcsEntity index) { return index.IsValid() && index.generation != 0; }
inline bool Finite(DirectX::XMFLOAT3 p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
inline bool SolidRole(PhysicsColliderRole role) {
	return role == PhysicsColliderRole::Wall || role == PhysicsColliderRole::Kinematic ||
		role == PhysicsColliderRole::DynamicPlaceholder;
}
inline bool Known(Kind kind) {
	return kind == Kind::Ram || kind == Kind::ClimbingGear || CanRelease(kind);
}
inline bool Matches(const ReleaseKey& a, const ReleaseKey& b) {
	return a.round == b.round && Same(a.device,b.device) && Same(a.projectile,b.projectile) &&
		Same(a.actor,b.actor) && a.creationSerial == b.creationSerial;
}
} // namespace Detail

class Registry {
public:
	Registry() = default;
	Registry(const Registry&) = delete;
	Registry& operator=(const Registry&) = delete;

	// A newer key can only begin after the previous visit's actor/device roots
	// and their native physics ownership have been retired by the host.
	bool Open(const EcsWorld& world, RoundKey key, Side playerSide) {
		if (world_ || !key.Valid() || !IsekaiCastleBattle::IsSide(playerSide)) return false;
		if (lastWorldEpoch_ == world.GetWorldLifetimeEpoch() && lastWorld_ == &world &&
			(key.session < lastKey_.session || (key.session == lastKey_.session && key.round <= lastKey_.round))) return false;
		world_ = lastWorld_ = &world;
		worldEpoch_ = lastWorldEpoch_ = world.GetWorldLifetimeEpoch();
		key_ = lastKey_ = key;
		playerSide_ = playerSide;
		return true;
	}

	bool Close(RoundKey key) {
		if (!world_ || !(key == key_)) return false;
		devices_.clear();
		releases_.clear();
		world_ = nullptr;
		worldEpoch_ = 0;
		key_ = {};
		return true;
	}

	// Attach world durability to a fresh, scene-owned device collider. Targets
	// are not CombatStats-bearing units; equipment loss isn't a roster death.
	// Ladders keep their solid until the route+art owner withdraws the device.
	bool Register(EcsWorld& world, RoundKey key, DeviceSpec spec) {
		if (!Current(world, key) || devices_.size() >= kMaxDevices || !Detail::Valid(spec.entity) ||
			!IsekaiCastleBattle::IsSide(spec.side) || !Detail::Known(spec.kind) ||
			!std::isfinite(spec.durability) || spec.durability <= 0.f || FindOwner(spec.entity.id) ||
			!world.IsCharacterDeployed(spec.entity) || world.GetDamageableWorld(spec.entity) || world.GetHurtbox(spec.entity) ||
			world.GetCombatStats(spec.entity) || world.GetDoor(spec.entity)) return false;
		const auto* pose = world.GetTransform(spec.entity);
		const auto* body = world.GetCollider(spec.entity);
		if (!pose || !Detail::Finite(pose->position) || !ValidCollider(body)) return false;
		EcsHurtboxComponent hurt{};
		hurt.localCenter = body->center;
		hurt.halfExtents = body->halfExtents;
		// Own the registration before writes; failed capacity/identity checks do
		// not overwrite a live object's existing health or trigger components.
		devices_.push_back({spec,{ },0});
		EcsDamageableWorldComponent durability{};
		durability.faction = Faction(spec.side);
		durability.durability = durability.maxDurability = spec.durability;
		durability.siegeRound = key.round;
		durability.siegeBarrier = kNotStructuralBarrier;
		durability.openDoorOnDestroyed = false;
		world.AddDamageableWorld(spec.entity, durability);
		world.AddHurtbox(spec.entity, hurt);
		return true;
	}

	std::optional<DeviceState> Observe(const EcsWorld& world, RoundKey key, EcsEntity entity) const {
		if (!Current(world,key)) return std::nullopt;
		const auto* device = FindExact(entity);
		const auto* value = device ? Durability(world, *device) : nullptr;
		if (!value) return std::nullopt;
		return DeviceState{value->durability,value->maxDurability,value->destroyed,Available(world,*device)};
	}

	bool AssignCrew(const EcsWorld& world, RoundKey key, EcsEntity device, EcsEntity actor) {
		if (!Current(world,key)) return false;
		auto* entry = FindExact(device);
		if (!entry || !CanRelease(entry->spec.kind) || !Available(world,*entry)) return false;
		if (actor.id == 0 && actor.generation == 0) { entry->crew = {}; return true; }
		const auto* stats = world.GetCombatStats(actor);
		if (!Detail::Valid(actor) || !world.IsCharacterDeployed(actor) || !stats || !stats->alive ||
			!std::isfinite(stats->health) || stats->health <= 0.f ||
			stats->faction != Faction(entry->spec.side)) return false;
		entry->crew = actor;
		return true;
	}

	// Host calls this only at the actual native weapon release. The exact
	// projectile's ECS identity, serial, owner, faction and damage are read back;
	// eligibility cannot come from an aiming preview or an arbitrary endpoint.
	std::optional<ReleaseKey> BindReleasedProjectile(const EcsWorld& world, RoundKey key, EcsEntity device, EcsEntity projectile) {
		if (!Current(world,key)) return std::nullopt;
		auto* entry = FindExact(device);
		const auto* shot = world.GetProjectile(projectile);
		if (!entry || !CanRelease(entry->spec.kind) || !Available(world,*entry) || !Detail::Valid(entry->crew) ||
			!Detail::Valid(projectile) || !shot || !shot->active || !shot->creationSerial ||
			!std::isfinite(shot->remainingSeconds) || shot->remainingSeconds <= 0.f ||
			shot->creationSerial <= entry->lastBoundSerial || !Detail::Same(shot->owner,entry->crew) ||
			shot->faction != Faction(entry->spec.side) || !std::isfinite(shot->damage) || shot->damage <= 0.f ||
			!world.IsCharacterDeployed(shot->owner) || !world.GetTransform(projectile)) return std::nullopt;
		const auto* stats = world.GetCombatStats(shot->owner);
		if (!stats || stats->faction != shot->faction || !stats->alive ||
			!std::isfinite(stats->health) || stats->health <= 0.f) return std::nullopt;
		// Retain consumed identities while the native projectile still exists so
		// a second contact cannot settle twice even if the caller repeats it.
		releases_.erase(std::remove_if(releases_.begin(),releases_.end(),[&](const Release& r) {
			return !world.IsAlive(r.key.projectile);
		}),releases_.end());
		if (releases_.size() >= kMaxLiveReleases) return std::nullopt;
		for (const auto& known : releases_) if (Detail::Same(known.key.projectile,projectile)) return std::nullopt;
		const ReleaseKey result{key,device,projectile,shot->owner,shot->creationSerial};
		releases_.push_back({result,shot->faction,shot->kind,shot->actionSerial,shot->damage,false});
		entry->lastBoundSerial = shot->creationSerial;
		return result;
	}

	std::optional<ReleaseKey> ReleaseFor(const EcsWorld& world, RoundKey key, EcsEntity projectile) const {
		if (!Current(world,key) || !world.IsAlive(projectile)) return std::nullopt;
		for (const auto& known : releases_) if (Detail::Same(known.key.projectile,projectile)) return known.key;
		return std::nullopt;
	}

	// Called from the authoritative native flight-step path before expiry and
	// only once no earlier character contact was selected. Never call from the
	// HUD/AI aim ray. The host still has to join the first owner to the current
	// native collider generation and commit via EcsWorld, not edit durability.
	Contact VerifySegment(const EcsWorld& world, PhysicsWorld& physics, const ReleaseKey& key,
		DirectX::XMFLOAT3 previous, float segmentMeters, const PhysicsRaycastHit& hit) {
		Contact result{};
		result.release = key;
		const auto report = [&](ContactStatus status) { result.status = status; return result; };
		if (!Current(world,key.round)) return report(ContactStatus::BadRound);
		if (!physics.IsQueryAvailable()) return report(ContactStatus::Unavailable);
		const auto it = std::find_if(releases_.begin(),releases_.end(),[&](const Release& r){ return Detail::Matches(r.key,key); });
		if (it == releases_.end()) return report(ContactStatus::UnknownRelease);
		if (it->consumed) return report(ContactStatus::DuplicateContact);
		const auto* shot = world.GetProjectile(key.projectile);
		if (!shot || !shot->active || !std::isfinite(shot->remainingSeconds) || shot->remainingSeconds <= 0.f ||
			shot->creationSerial != key.creationSerial || shot->faction != it->faction || shot->kind != it->kind ||
			shot->actionSerial != it->actionSerial || !Detail::Same(shot->owner,key.actor) ||
			!world.IsCharacterDeployed(key.actor) || shot->damage != it->payloadDamage)
			return report(ContactStatus::StaleRelease);
		const auto* stats = world.GetCombatStats(key.actor);
		if (!stats || stats->faction != it->faction) return report(ContactStatus::StaleRelease);
		result.sourceFaction = it->faction;
		result.actionSerial = it->actionSerial;
		if (!Detail::Finite(previous) || !std::isfinite(segmentMeters) || segmentMeters<=1.e-5f)
			return report(ContactStatus::InvalidSegment);
		// Use the same selected first contact as combat presentation and rosters.
		// A different ray here would discard articulated, non-solid beam hits.
		if (!hit.hit) return report(ContactStatus::Airborne);
		it->consumed = true;
		result.firstOwner = hit.ownerKey;
		result.point = hit.position;
		result.normal = hit.normal;
		if (!Detail::Finite(hit.position) || !Detail::Finite(hit.normal) || !std::isfinite(hit.distance) ||
			hit.distance <= 1.e-5f || hit.distance > segmentMeters + .0001f)
			return report(ContactStatus::InvalidSegment);
		const auto* target = FindOwner(hit.ownerKey);
		if (!target) return report(ContactStatus::UnownedSolid);
		result.target = target->spec.entity;
		result.targetKind = target->spec.kind;
		result.targetSide = target->spec.side;
		if (Faction(target->spec.side) == it->faction) return report(ContactStatus::FriendlySolid);
		if (!Detail::SolidRole(hit.role) || !Available(world,*target)) return report(ContactStatus::DeviceUnavailable);
		const auto other = CombatWorldObstruction::Query(&physics,key.actor.id,result.target.id,previous,hit.position);
		if (!other.AllowsDamage()) {
			result.blockerOwner = other.blocker.ownerKey;
			return report(ContactStatus::OccludedDevice);
		}
		result.payloadDamage = it->payloadDamage;
		return report(ContactStatus::PendingNativeCommit);
	}

private:
	struct Device { DeviceSpec spec; EcsEntity crew; std::uint64_t lastBoundSerial; };
	struct Release {
		ReleaseKey key;
		EcsCombatFaction faction;
		EcsProjectileKind kind;
		std::uint32_t actionSerial;
		float payloadDamage;
		bool consumed;
	};

	bool Current(const EcsWorld& world, RoundKey key) const {
		return world_ == &world && worldEpoch_ == world.GetWorldLifetimeEpoch() && key == key_;
	}
	EcsCombatFaction Faction(Side side) const {
		return side == playerSide_ ? EcsCombatFaction::Player : EcsCombatFaction::Enemy;
	}
	const Device* FindOwner(std::uint64_t owner) const {
		for (const auto& entry : devices_) if (entry.spec.entity.id == owner) return &entry;
		return nullptr;
	}
	const Device* FindExact(EcsEntity entity) const {
		const auto* device = FindOwner(entity.id);
		return device && Detail::Same(device->spec.entity,entity) ? device : nullptr;
	}
	Device* FindExact(EcsEntity entity) {
		for (auto& entry : devices_) if (Detail::Same(entry.spec.entity,entity)) return &entry;
		return nullptr;
	}
	const EcsDamageableWorldComponent* Durability(const EcsWorld& world, const Device& entry) const {
		const auto* value = world.GetDamageableWorld(entry.spec.entity);
		return value && value->siegeRound == key_.round && value->siegeBarrier == kNotStructuralBarrier &&
			value->faction == Faction(entry.spec.side) && !value->openDoorOnDestroyed &&
			std::isfinite(value->maxDurability) && value->maxDurability == entry.spec.durability &&
			std::isfinite(value->durability) && value->durability >= 0.f && value->durability <= value->maxDurability
			? value : nullptr;
	}
	static bool ValidCollider(const EcsColliderComponent* body) {
		return body && body->enabled && !body->isTrigger && body->shape == EcsColliderShape::Box &&
			Detail::SolidRole(body->role) && Detail::Finite(body->center) && Detail::Finite(body->halfExtents) &&
			body->halfExtents.x > 0.f && body->halfExtents.y > 0.f && body->halfExtents.z > 0.f;
	}
	bool Available(const EcsWorld& world, const Device& entry) const {
		const auto* value = Durability(world,entry);
		const auto* hurt = world.GetHurtbox(entry.spec.entity);
		return value && value->enabled && !value->destroyed && value->durability > 0.f && hurt && hurt->enabled &&
			ValidCollider(world.GetCollider(entry.spec.entity)) && world.IsCharacterDeployed(entry.spec.entity);
	}

	RoundKey key_{}, lastKey_{};
	const EcsWorld* world_ = nullptr;
	const EcsWorld* lastWorld_ = nullptr;
	std::uint64_t worldEpoch_ = 0, lastWorldEpoch_ = 0;
	Side playerSide_ = Side::Attackers;
	std::vector<Device> devices_;
	std::vector<Release> releases_;
};
} // namespace IsekaiCastleCounterworks
