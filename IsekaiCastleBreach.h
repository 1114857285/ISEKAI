#pragma once

#include "EcsWorld.h"
#include "IsekaiCastleCurtainArt.h"
#include "IsekaiCastleGateApproach.h"
#include "IsekaiCastleMapLayout.h"
#include "IsekaiCastleMasonryPublication.h"
#include "IsekaiWorldUnits.h"
#include "RenderScene.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

// Cloudbreak's authored, game-owned masonry bay. This is not a map-editor
// primitive, a general-purpose demolition API, or a second damage authority.
namespace IsekaiCastleBreach {
using IsekaiCastleMap::Point;
inline constexpr float kRubbleRise = .045f;
inline constexpr float kRubbleSurfaceY = IsekaiCastleMap::kCourtY + kRubbleRise;
inline constexpr float kOutsideZ = IsekaiCastleMap::kBreachProbeOutsideZ;
inline constexpr float kCourtyardZ = IsekaiCastleMap::kBreachProbeCourtZ;

enum class Phase { Empty, Intact, AwaitingPublication, Open, SealedAfterFailure };

struct Receipt {
	std::uint64_t nativeStep = 0;
	EcsEntity wall;
	unsigned probes = 0, passed = 0;
	const char* firstFailure = nullptr;
	std::uint64_t firstOwner = 0;
	float firstSurfaceY = 0.f;
	std::uint64_t retryBody = 0;
	bool Ready() const { return nativeStep && wall.IsValid() && probes && probes == passed && !firstFailure; }
};

class Panel {
public:
	Panel() = default;
	Panel(const Panel&) = delete;
	Panel& operator=(const Panel&) = delete;

	bool Mount(EcsWorld& world, std::uint64_t round, IsekaiCastleBattle::Side playerSide,
		std::vector<EcsEntity>* rejectedRoots=nullptr) {
		if (phase_ != Phase::Empty || !round || !IsekaiCastleBattle::IsSide(playerSide) || !AuthoredArrivalClear(playerSide)) return false;
		wall_ = world.CreateEntity("Cloudbreak.WestCurtainBreach");
		if (!wall_.IsValid()) return false;
		deck_ = world.CreateEntity("Cloudbreak.WestCurtainBreach.Deck");
		if (!deck_.IsValid()) {
			if (rejectedRoots) rejectedRoots->push_back(wall_);
			world.DestroyEntity(wall_);
			wall_ = {};
			return false;
		}
		world_ = &world;
		epoch_ = world.GetWorldLifetimeEpoch();
		round_ = round;
		phase_ = Phase::Intact;
		EcsTransformComponent pose{};
		pose.position = At(IsekaiCastleMap::kBreachX, MidY(), MidZ());
		world.AddTransform(wall_, pose);
		world.AddCollider(wall_, Shape(false));
		EcsTransformComponent deckPose{};
		deckPose.position = At(IsekaiCastleMap::kBreachX, DeckMidY(), MidZ());
		world.AddTransform(deck_, deckPose);
		world.AddCollider(deck_, DeckShape());
		EcsHurtboxComponent hurtbox{};
		hurtbox.halfExtents = Shape(false).halfExtents;
		world.AddHurtbox(wall_, hurtbox);
		EcsDamageableWorldComponent hp{};
		hp.faction = playerSide == IsekaiCastleBattle::Side::Defenders ? EcsCombatFaction::Player : EcsCombatFaction::Enemy;
		hp.maxDurability = hp.durability = 84.f;
		hp.siegeRound = round;
		hp.siegeBarrier = IsekaiSiege::BarrierKind::Wall;
		// The formal Arc scope signs zero ward; do not reuse the practice ward.
		hp.siegeWardCharge = 0;
		hp.openDoorOnDestroyed = false;
		world.AddDamageableWorld(wall_, hp);
		return true;
	}

	Receipt InspectIntact(const EcsWorld& world, const PhysicsWorld& physics, EcsEntity player, std::uint64_t nativeStep) {
		Receipt out{};
		out.wall = wall_;
		out.nativeStep = nativeStep;
		const auto* support = world.GetGrounding(player);
		float radius = 0.f, height = 0.f;
		if (phase_ != Phase::Intact || !Owns(world) || !nativeStep || !physics.IsQueryAvailable() ||
			!support || !world.TryGetCharacterBodyCapsule(player, radius, height) ||
			!std::isfinite(support->skinWidth) || support->skinWidth <= 0.f ||
			!std::isfinite(support->stepHeight) || support->stepHeight < kRubbleRise + .02f ||
			!std::isfinite(support->groundSnapDistance) || support->groundSnapDistance < kRubbleRise + .02f ||
			radius + support->skinWidth + LaneOffset() >= IsekaiCastleMap::kBreachWidth * .5f) {
			out.firstFailure = "breach_intact_prerequisites";
			intactStep_ = 0;
			last_ = out;
			return out;
		}
		const auto* hp = world.GetDamageableWorld(wall_);
		const auto* collider = world.GetCollider(wall_);
		const auto* cap = world.GetCollider(deck_);
		if (!LiveDamageToken(hp) || !hp->enabled || hp->destroyed || hp->durability <= 0.f ||
			!collider || !collider->enabled || collider->isTrigger || collider->role != PhysicsColliderRole::Wall ||
			!cap || !cap->enabled || cap->isTrigger || cap->role != PhysicsColliderRole::Ground ||
			world.GetDamageableWorld(deck_) || world.GetHurtbox(deck_)) {
			out.firstFailure = "breach_intact_component_state";
			intactStep_ = 0;
			last_ = out;
			return out;
		}
		out = Inspect(physics, nativeStep, radius, height, support->skinWidth, false);
		if (out.Ready()) {
			calibration_ = {radius, height, support->skinWidth};
			player_ = player;
			intactStep_ = nativeStep;
		} else {
			intactStep_ = 0;
		}
		last_ = out;
		return out;
	}

	// Consume the lethal damage event carrying the native scoped-contact label.
	// EcsWorld emits a second WorldTargetDestroyed event with a generic label;
	// that event alone cannot establish who or what actually opened the wall.
	bool CommitDestroyed(EcsWorld& world, const EcsGameplayEvent& hit, std::uint64_t nativeStep,std::uint64_t consumedSequence) {
		if (!UnpublishedDestruction(world,nativeStep) || !world.IsAlive(hit.actor) || Same(hit.actor, wall_) ||
			!IsCurrentMasonryLethalHit({hit.sequence,hit.domainVisit,hit.creationSerial,hit.domain,
				{hit.target.id,hit.target.generation},hit.type==EcsGameplayEvent::Type::WorldTargetDamaged &&
					hit.label=="ScopedSiegeProjectileContact",hit.hasContact,hit.hasHealthDelta,
				hit.healthBefore,hit.healthAfter,hit.value},round_,consumedSequence,{wall_.id,wall_.generation}) ||
			!ContactInsideBay(hit.contactPoint)) return false;
		const auto* hp = world.GetDamageableWorld(wall_);
		const auto* attacker = world.GetCombatStats(hit.actor);
		auto* solid = world.GetCollider(wall_);
		auto* cap = world.GetCollider(deck_);
		if (!LiveDamageToken(hp) || !hp->destroyed || hp->enabled || hp->durability != 0.f ||
			!attacker || attacker->faction == EcsCombatFaction::Neutral || attacker->faction == hp->faction ||
			!solid || !solid->enabled || solid->isTrigger || solid->role != PhysicsColliderRole::Wall ||
			!cap || !cap->enabled || cap->isTrigger || cap->role != PhysicsColliderRole::Ground) return false;
		BeginCandidate(*solid,*cap,nativeStep);
		return true;
	}

	bool RecheckAfterWorkCleared(EcsWorld& world,EcsEntity player,std::uint64_t nativeStep,bool retired,bool queriesAvailable,
		IsekaiCastleMap::WorkSweepOccupancy current) {
		if (phase_!=Phase::SealedAfterFailure || !Owns(world) || !Same(player_,player) ||
			!retryWork_.Ready(nativeStep,retired,queriesAvailable,current)) return false;
		const auto* hp=world.GetDamageableWorld(wall_);
		auto* solid=world.GetCollider(wall_);
		auto* cap=world.GetCollider(deck_);
		if (!LiveDamageToken(hp) || hp->enabled || !hp->destroyed || hp->durability!=0.f ||
			!solid || !solid->enabled || solid->isTrigger || solid->role!=PhysicsColliderRole::Wall ||
			!cap || !cap->enabled || cap->isTrigger || cap->role!=PhysicsColliderRole::Ground) {
			retryWork_={};
			last_={nativeStep,wall_,0,0,"breach_retry_identity_or_shape",wall_.id,0.f};
			return false;
		}
		// Keep the original signed lethal contact, not a synthesized second hit.
		BeginCandidate(*solid,*cap,nativeStep);
		return true;
	}

	bool UnpublishedDestruction(const EcsWorld& world,std::uint64_t nativeStep) const {
		if (phase_!=Phase::Intact || !Owns(world) || !intactStep_ || nativeStep<intactStep_) return false;
		const auto* hp=world.GetDamageableWorld(wall_);
		return LiveDamageToken(hp) && hp->destroyed && !hp->enabled && hp->durability==0.f;
	}
	void SealWithoutVerifiedHit(const EcsWorld& world,std::uint64_t nativeStep) {
		if (!UnpublishedDestruction(world,nativeStep)) return;
		// No candidate was committed, so the original native wall stays in place.
		phase_=Phase::SealedAfterFailure;
		last_={nativeStep,wall_,0,0,"breach_damage_receipt_not_verified",wall_.id,0.f};
	}

	// The caller republishes colliders before this probe and does not move any
	// actor between commit and inspection. If it fails, republish once again to
	// flush the restored solid before resuming simulation.
	template<class ResolveBlocker,class ReadHull>
	Receipt InspectPublished(EcsWorld& world, const PhysicsWorld& physics, EcsEntity player, std::uint64_t nativeStep,
		ResolveBlocker resolveBlocker,ReadHull readHull) {
		Receipt out{};
		out.wall = wall_;
		out.nativeStep = nativeStep;
		if (phase_ != Phase::AwaitingPublication || !Owns(world)) {
			out.firstFailure = "breach_no_pending_publication";
			return out;
		}
		const auto* body = world.GetCollider(wall_);
		const auto* cap = world.GetCollider(deck_);
		if (!Same(player_, player) || nativeStep < pendingStep_ || !physics.IsQueryAvailable() ||
			!body || !body->enabled || body->role != PhysicsColliderRole::Ground || !cap || cap->enabled) {
			out.firstFailure = "breach_publication_identity_or_step";
		} else {
			out = Inspect(physics, nativeStep, calibration_[0], calibration_[1], calibration_[2], true);
		}
		if (out.Ready()) phase_ = Phase::Open;
		else {
			if (auto* collider = world.GetCollider(wall_)) *collider = Shape(false);
			if (auto* deck = world.GetCollider(deck_)) *deck = DeckShape();
			phase_ = Phase::SealedAfterFailure;
			if (out.retryBody) {
				const auto work=resolveBlocker(out.retryBody);
				if (work.IsValid() && work.id==out.retryBody) {
					const auto relation=ReadWorkPassage(readHull(work));
					retryWork_=ObserveMasonryWorkFailure(out.retryBody,{work.id,work.generation},nativeStep,relation);
				}
			}
		}
		last_ = out;
		return out;
	}

	template<class Works,class Publish>
	MasonryOpening AdvanceOpening(EcsWorld& world,const PhysicsWorld& physics,const Works& works,EcsEntity player,
		std::uint64_t nativeStep,std::uint64_t previousEvents,Publish publish) {
		const auto readHull=[&](EcsEntity work) { return works.TrackedObstructionHull(world,work); };
		const auto previous=retryWork_; // the attempt consumes this receipt; a fresh failure may replace it
		const EcsEntity work{previous.work.id,previous.work.generation};
		const bool retired=previous.Pending() && works.TrackedObstructionRetired(world,work);
		const auto relation=previous.Pending() && previous.wasInSweep && !retired
			? ReadWorkPassage(readHull(work)) : IsekaiCastleMap::WorkSweepOccupancy::Unknown;
		const bool queries=physics.IsQueryAvailable();
		const bool retry=previous.Ready(nativeStep,retired,queries,relation);
		return ResolveMasonryOpening(retry || UnpublishedDestruction(world,nativeStep),[&] {
			if (retry) return RecheckAfterWorkCleared(world,player,nativeStep,retired,queries,relation);
			for (const auto& event:world.GetGameplayEventsAfter(previousEvents,4096)) {
				if (event.target.id==wall_.id && event.target.generation==wall_.generation &&
					CommitDestroyed(world,event,nativeStep,previousEvents)) return true;
			}
			return false;
		},publish,[&] {
			return InspectPublished(world,physics,player,nativeStep,[&](std::uint64_t owner) {
				return works.FindTrackedPassageObstruction(world,owner);
			},readHull).Ready();
		},[&] { SealWithoutVerifiedHit(world,nativeStep); });
	}

	void Release(EcsWorld& world) {
		if (world_ != &world) return;
		if (epoch_ == world.GetWorldLifetimeEpoch()) {
			if (world.IsAlive(deck_)) world.DestroyEntity(deck_);
			if (world.IsAlive(wall_)) world.DestroyEntity(wall_);
		}
		world_ = nullptr;
		epoch_ = round_ = intactStep_ = pendingStep_ = 0;
		wall_ = deck_ = player_ = {};
		phase_ = Phase::Empty;
		calibration_ = {};
		last_ = {};
		retryWork_ = {};
	}

	EcsEntity Wall() const { return wall_; }
	EcsEntity DeckCap() const { return deck_; }
	Phase CurrentPhase() const { return phase_; }
	bool RouteOpen() const { return phase_ == Phase::Open; }
	const Receipt& LastReceipt() const { return last_; }
	const MasonryRetryWork& RetryWork() const { return retryWork_; }

	void Submit(RenderScene& render) const {
		using namespace IsekaiCastleMap;
		if (phase_ == Phase::Empty) return;
		if (RouteOpen()) {
			// Rubble is deliberately shallow in the playable lane. Every chip sits
			// inside the published pad height; its visual never floats over support.
			Piece(render, PrimitiveMeshKind::Cube, {kBreachX,kCourtY+.016f,MidZ()},
				{kBreachWidth,.028f,kFrontInnerZ-kFrontOuterZ}, {.34f,.30f,.27f,1.f}, 0.f, 29.f, "Cloudbreak.BreachRubbleBed");
			static constexpr std::array<std::array<float,4>, 11> chips{{
				{{-1.52f,-1.53f,.62f,.45f}}, {{-1.40f,-.71f,.55f,.68f}}, {{-1.54f,.11f,.60f,.47f}},
				{{-1.34f,.91f,.68f,.56f}}, {{-1.45f,1.50f,.62f,.52f}}, {{1.45f,-1.49f,.55f,.50f}},
				{{1.43f,-.68f,.60f,.65f}}, {{1.50f,.12f,.59f,.41f}}, {{1.31f,.83f,.68f,.47f}},
				{{1.50f,1.42f,.60f,.55f}}, {{.36f,.33f,.43f,.37f}}
			}};
			for (std::size_t i = 0; i < chips.size(); ++i) {
				const auto& p = chips[i];
				const float tint = (i % 3)*.033f;
				Piece(render, PrimitiveMeshKind::Octahedron, {kBreachX+p[0],kCourtY+.035f,MidZ()+p[1]},
					{p[2],.014f,p[3]}, {.42f+tint,.36f+tint,.30f+tint,1.f},
					(i % 2 ? -.18f : .22f), 29.f, "Cloudbreak.BreachStoneChip");
			}
			return;
		}
		// The intact wall uses the same metre-authored stone as its fixed neighbors.
		// Scene selects that asset until the existing native opening is published.
	}

private:
	IsekaiCastleMap::WorkSweepOccupancy ReadWorkPassage(const std::optional<IsekaiCastleMap::Bounds>& hull) const {
		return hull ? IsekaiCastleMap::ClassifyBreachWorkPassage(*hull,calibration_[0],calibration_[2]) :
			IsekaiCastleMap::WorkSweepOccupancy::Unknown;
	}
	static constexpr float MasonryTop() { return IsekaiCastleMap::kIntactBreachSection.masonry.upper.y; }
	static constexpr float MidY() { return (MasonryTop() + IsekaiCastleMap::kCourtY)*.5f; }
	static constexpr float DeckMidY() { return (IsekaiCastleMap::kWallWalkY + MasonryTop())*.5f; }
	static constexpr float MidZ() { return (IsekaiCastleMap::kFrontOuterZ + IsekaiCastleMap::kFrontInnerZ)*.5f; }
	static constexpr float LaneOffset() { return IsekaiCastleMap::kVerifiedBreachLaneOffset; }
	static constexpr bool Same(EcsEntity a, EcsEntity b) { return a.id == b.id && a.generation == b.generation; }
	static bool AuthoredArrivalClear(IsekaiCastleBattle::Side playerSide) {
		using namespace IsekaiCastleMap;
		// Nominal guard against placing a starting soldier over the removable
		// cap. The battlefield separately measures the 240 actual capsules.
		constexpr float clearance = IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters + .04f;
		for (const auto& slot : IsekaiCastleBattle::BuildRoster(playerSide)) {
			const auto p = SpawnFeet(slot);
			if (p.x > kBreachBay.lower.x-clearance && p.x < kBreachBay.upper.x+clearance &&
				p.z > kBreachBay.lower.z-clearance && p.z < kBreachBay.upper.z+clearance) return false;
		}
		return true;
	}
	static DirectX::XMFLOAT3 At(float x, float y, float z) {
		const auto p = IsekaiCastleMap::ToWorld({x,y,z});
		return {p.x,p.y,p.z};
	}
	bool Owns(const EcsWorld& world) const {
		return world_ == &world && epoch_ == world.GetWorldLifetimeEpoch() && world.IsAlive(wall_) && world.IsAlive(deck_);
	}
	bool LiveDamageToken(const EcsDamageableWorldComponent* hp) const {
		return hp && hp->siegeRound == round_ && hp->siegeBarrier == IsekaiSiege::BarrierKind::Wall;
	}
	static EcsColliderComponent Shape(bool rubble) {
		using namespace IsekaiCastleMap;
		EcsColliderComponent box{};
		box.shape = EcsColliderShape::Box;
		box.role = rubble ? PhysicsColliderRole::Ground : PhysicsColliderRole::Wall;
		constexpr float rubbleBottom = kCourtY - .12f;
		box.center = {0.f, rubble ? (rubbleBottom+kRubbleSurfaceY)*.5f - MidY() : 0.f, 0.f};
		box.halfExtents = {kBreachWidth*.5f, rubble ? (kRubbleSurfaceY-rubbleBottom)*.5f : (MasonryTop()-kCourtY)*.5f,
			(kFrontInnerZ-kFrontOuterZ)*.5f};
		return box;
	}
	void BeginCandidate(EcsColliderComponent& solid,EcsColliderComponent& cap,std::uint64_t nativeStep) {
		// The same generation owns both the old wall and the candidate rubble.
		solid=Shape(true);
		cap.enabled=false;
		pendingStep_=nativeStep;
		phase_=Phase::AwaitingPublication;
		retryWork_={};
	}
	static EcsColliderComponent DeckShape() {
		using namespace IsekaiCastleMap;
		EcsColliderComponent box{};
		box.shape = EcsColliderShape::Box;
		box.role = PhysicsColliderRole::Ground;
		box.halfExtents = {kBreachWidth*.5f,(kWallWalkY-MasonryTop())*.5f,(kFrontInnerZ-kFrontOuterZ)*.5f};
		return box;
	}
	static bool ContactInsideBay(const DirectX::XMFLOAT3& hit) {
		using namespace IsekaiCastleMap;
		constexpr float margin = .085f;
		return std::fabs(hit.x-kWorldOriginX-kBreachX) <= kBreachWidth*.5f+margin &&
			hit.y >= kCourtY-margin && hit.y <= MasonryTop()+margin &&
			hit.z-kWorldOriginZ >= kFrontOuterZ-margin && hit.z-kWorldOriginZ <= kFrontInnerZ+margin;
	}
	Receipt Inspect(const PhysicsWorld& physics, std::uint64_t nativeStep, float radius, float height, float skin, bool rubble) const {
		using namespace IsekaiCastleMap;
		Receipt out{};
		out.wall = wall_;
		out.nativeStep = nativeStep;
		PhysicsQueryFilter filter{};
		filter.includeTriggers = false;
		filter.includeCharacters = false;
		MasonryProbeBlocker obstruction;
		const auto check = [&](bool pass, const char* label, std::uint64_t owner, float y,bool potentialWork=false) {
			++out.probes;
			if (pass) ++out.passed;
			else if (!out.firstFailure) { out.firstFailure = label; out.firstOwner = owner; out.firstSurfaceY = y; }
			if (rubble) obstruction.Observe(pass,potentialWork,owner);
		};
		const auto ray = [&](float x, float y, float z, float dy, float dz, float distance) {
			PhysicsRaycastRequest request{};
			request.origin = At(x,y,z);
			request.direction = {0.f,dy,dz};
			request.maxDistance = distance;
			request.filter = filter;
			return physics.Raycast(request);
		};
		const auto floor = [&](float x, float z, std::uint64_t expectedOwner, float expectedY) {
			const auto hit = ray(x, expectedY+.48f,z,-1.f,0.f,.82f);
			check(hit.hit && hit.ownerKey == expectedOwner && hit.role == PhysicsColliderRole::Ground &&
				hit.normal.y >= .80f && std::fabs(hit.position.y-expectedY) < .017f,
				expectedOwner == wall_.id ? "breach_rubble_support" : expectedOwner == deck_.id
					? "breach_deck_support" : "breach_approach_support", hit.ownerKey, hit.position.y,
				hit.hit && hit.ownerKey!=expectedOwner);
		};
		for (float offset : kVerifiedBreachLanes) {
			const float x = kBreachX + offset;
			floor(x,kOutsideZ,kTerrainOwner,SampleTerrainTriangle(x,kOutsideZ));
			floor(x,kCourtyardZ,kTerrainOwner,SampleTerrainTriangle(x,kCourtyardZ));
			if (rubble) for (float z : {kFrontOuterZ+.09f, MidZ(), kFrontInnerZ-.09f}) floor(x,z,wall_.id,kRubbleSurfaceY);
			else floor(x, MidZ(), deck_.id, kWallWalkY);
			for (float direction : {-1.f,1.f}) {
				const float start = direction > 0.f ? kOutsideZ : kCourtyardZ;
				const float span = kCourtyardZ-kOutsideZ;
				const float front = direction > 0.f ? kFrontOuterZ : kFrontInnerZ;
				for (float y : {kCourtY+.95f,MasonryTop()-.065f,kWallWalkY-.085f}) {
					const auto h = ray(x,y,start,0.f,direction,span);
					const bool cap = y > MasonryTop();
					check(rubble ? !h.hit : h.hit && h.ownerKey == (cap ? deck_.id : wall_.id) &&
						h.role == (cap ? PhysicsColliderRole::Ground : PhysicsColliderRole::Wall) &&
						std::fabs(h.position.z-(front+kWorldOriginZ)) < .045f,
						rubble ? "breach_solid_still_blocks" : cap ? "breach_first_contact_not_deck" : "breach_first_contact_not_wall",h.ownerKey,h.position.y,h.hit);
				}
				const float y = kRubbleSurfaceY + height*.5f + skin*2.f;
				const auto h = physics.SweepCapsule(At(x,y,start),radius,height,{0.f,0.f,direction*span},filter,skin);
				check(!h.startPenetrating && (rubble ? !h.hit : h.hit && h.ownerKey == wall_.id && h.role == PhysicsColliderRole::Wall),
					rubble ? "breach_capsule_blocked" : "breach_capsule_crossed_intact",h.ownerKey,h.position.y,h.hit || h.startPenetrating);
			}
		}
		for (float x : {kBreachBay.lower.x-.62f, kBreachBay.upper.x+.62f}) {
			const auto hit = ray(x,kCourtY+.95f,kOutsideZ,0.f,1.f,kCourtyardZ-kOutsideZ);
			check(hit.hit && hit.role == PhysicsColliderRole::Wall && hit.ownerKey && hit.ownerKey != wall_.id &&
				std::fabs(hit.position.z-(kFrontOuterZ+kWorldOriginZ)) < .045f,
				"breach_adjacent_wall_missing",hit.ownerKey,hit.position.y);
		}
		if (!rubble) {
			// Verify both physical joins, not just the cap's own center. The
			// adjacent courses must be distinct real owners and level with it.
			for (float x : {kBreachBay.lower.x-.08f, kBreachBay.upper.x+.08f}) {
				const auto h = ray(x,kWallWalkY+.35f,MidZ(),-1.f,0.f,.56f);
				check(h.hit && h.role == PhysicsColliderRole::Ground && h.ownerKey && h.ownerKey != deck_.id &&
					h.ownerKey != wall_.id && h.normal.y >= .8f && std::fabs(h.position.y-kWallWalkY) < .017f,
					"breach_adjacent_deck_join",h.ownerKey,h.position.y);
			}
			constexpr float margin = .62f;
			for (float direction : {-1.f,1.f}) {
				const float start = direction > 0.f ? kBreachBay.lower.x-margin : kBreachBay.upper.x+margin;
				const auto h = physics.SweepCapsule(At(start,kWallWalkY+height*.5f+skin*2.f,MidZ()),
					radius,height,{direction*(kBreachWidth+margin*2.f),0.f,0.f},filter,skin);
				check(!h.hit && !h.startPenetrating,"breach_intact_deck_capsule",h.ownerKey,h.position.y);
			}
		}
		out.retryBody=obstruction.SingleOwner();
		return out;
	}
	void Piece(RenderScene& render, PrimitiveMeshKind kind, Point p, const DirectX::XMFLOAT3& size,
		const DirectX::XMFLOAT4& color, float yaw, float surface, const char* id) const {
		using namespace DirectX;
		const auto at = At(p.x,p.y,p.z);
		XMFLOAT4X4 matrix{};
		XMStoreFloat4x4(&matrix, XMMatrixScaling(size.x,size.y,size.z)*XMMatrixRotationY(yaw)*XMMatrixTranslation(at.x,at.y,at.z));
		PrimitiveRenderDesc desc{};
		desc.kind = kind;
		desc.size = size;
		desc.baseColor = color;
		desc.roughness = .89f;
		desc.materialFlags |= PrimitiveMaterialFlag_BlockSurface;
		desc.textureTiling = surface;
		render.SubmitPrimitiveMesh(matrix,desc,id,wall_.id);
	}

	EcsWorld* world_ = nullptr;
	std::uint64_t epoch_ = 0, round_ = 0, intactStep_ = 0, pendingStep_ = 0;
	EcsEntity wall_{}, deck_{}, player_{};
	Phase phase_ = Phase::Empty;
	std::array<float,3> calibration_{};
	Receipt last_{};
	MasonryRetryWork retryWork_{};
};

} // namespace IsekaiCastleBreach
