#pragma once

#include "IsekaiCastleBattleRoster.h"
#include "CombatScopedProjectileOrder.h"
#include "CombatWeaponGeometry.h"
#include "IsekaiCastleAssaultFlow.h"
#include "IsekaiCastleBattleHud.h"
#include "IsekaiCastleCounterworks.h"
#include "IsekaiCastleCrewRelief.h"
#include "IsekaiCastleCrewPressure.h"
#include "IsekaiCastleDeckContact.h"
#include "IsekaiCastleGateApproach.h"
#include "IsekaiCastleFixedStation.h"
#include "IsekaiCastleCinderDeployment.h"
#include "IsekaiCastleGatePublication.h"
#include "IsekaiCastleLadderApproach.h"
#include "IsekaiCastleLadderDock.h"
#include "IsekaiCastleLadderArt.h"
#include "IsekaiCastleSiegeAim.h"
#include "IsekaiCastleStationHandoff.h"
#include "IsekaiCastleWorkApproach.h"
#include "IsekaiCastleWorkMarch.h"
#include "IsekaiCastleWorksFeedback.h"
#include "IsekaiCinderOperateCue.h"
#include "IsekaiCastleSiegeFlight.h"
#include "IsekaiHighridgeBatteryRelief.h"
#include "IsekaiMistbankDefenseBattery.h"
#include "IsekaiMistbankBoltRelief.h"
#include "IsekaiMistbankBoltPresentation.h"
#include "IsekaiMistbankBoltField.h"
#include "IsekaiMistbankLadderCarry.h"
#include "IsekaiCastleWorkAssets.h"
#include "IsekaiRamTransportHandle.h"
#include "IsekaiLadderTransportGrip.h"
#include "RenderScene.h"
#include "RuntimeEnvironment.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <optional>
#include <vector>

namespace IsekaiCastleBattle {

// Native, disposable battle state. Assets are the existing Isekai siege kit;
// durability and projectile motion are still owned by normal ECS combat.
class BattleWorks {
public:
	using Contact = IsekaiCastleCounterworks::Contact;
	using Kind = IsekaiCastleCounterworks::Kind;
	using Point = DirectX::XMFLOAT3;
	static constexpr std::size_t kStationCount=4;
	enum class StationPhase { Ready, NeedsCrew, Unavailable, Winding, Recovering, NoAmmo, InTransit, WrongFooting };
	enum class PlayerOperate { NotReady, WrongFooting, AimOutsideArc, Started };
	struct StationView {
		EcsEntity entity{}, crew{};
		Kind kind = Kind::Ram;
		StationPhase phase = StationPhase::Unavailable;
		Point feet{};
		float progress = 0.f;
		unsigned ammo = 0;
		bool windingByPlayer = false, interrupted = false;
		const char* holdReason=nullptr;
		bool defenseArc=false;
	};
	struct StationDutyView {
		EcsEntity device{}, crew{}, operatorEntity{};
		Kind kind = Kind::Ram;
		Side side = Side::Attackers;
		bool available = false, crewAlive = false, crewAtPost = false, crewDefending = false, winding = false;
		unsigned ammo = 0;
		EcsEntity nativeAimTarget{};
		std::optional<IsekaiCastleMap::SiegeAimSpot> aimSpot;
		Point origin{};
		float advance=0.f;
		const char* holdReason=nullptr;
		std::uint64_t blockerOwner=0;
	};
	enum class LadderPhase { Stowed, Advancing, Raising, Verifying, Open, Destroyed, CrewLost };
	struct LadderView {
		std::size_t lane = 0;
		EcsEntity device{};
		std::array<EcsEntity,2> crew{};
		LadderPhase phase = LadderPhase::Stowed;
		Point feet{};
		float advance = 0.f, raise = 0.f;
		unsigned crewAtPost = 0;
		bool ordered = false, canOrder = false;
		const char* holdReason = nullptr;
		std::uint64_t blockerOwner = 0;
	};
	static constexpr auto BaseAssetCount=IsekaiCastleWorkAssets::BaseCount;
	static constexpr const auto& Assets=IsekaiCastleWorkAssets::Paths;

	BattleWorks() = default;
	BattleWorks(const BattleWorks&) = delete;
	BattleWorks& operator=(const BattleWorks&) = delete;

	bool Stage(EcsWorld& world, std::uint64_t visit, std::uint64_t round, Side playerSide,
		const BattleRoster& roster, const std::array<RenderAssetHandle,Assets.size()>& assets,
		std::vector<EcsEntity>* rejectedRoots=nullptr) {
		if (world_ || !roster.IsPrepared() || roster.IsReleased() || !IsSide(playerSide)) return false;
		const auto map=IsekaiSiegeTestMaps::Selected();
		for (std::size_t i=0;i<IsekaiCastleWorkAssets::CountFor(map);++i)
			if (!assets[i].IsValid()) return false;
		if (!registry_.Open(world,{visit,round},playerSide)) return false;
		world_ = &world;
		roster_ = &roster;
		epoch_ = world.GetWorldLifetimeEpoch();
		key_ = {visit,round};
		stagedMap_ = map;
		playerSide_ = playerSide;
		rollingWorks_=IsekaiCastleWorkAssets::UsesSeparatedAxles(map);
		cityCarry_=map==IsekaiSiegeTestMaps::Map::City;
		assets_ = assets;
		for (auto& link : links_) link.emplace();
		for (std::size_t i=0; i<roster.Slots().size(); ++i)
			if (roster.Slots()[i].player) player_ = roster.Actors()[i];
		if (!world.GetPlayerTag(player_) || !CreateGate(world) || !CreateWorks(world,roster)) {
			if (rejectedRoots) rejectedRoots->insert(rejectedRoots->end(),roots_.begin(),roots_.end());
			Close(world);
			return false;
		}
		return true;
	}

	// Call after the current geometry/body publication. The links expose their
	// dock inspection results; no navigation link is fabricated from an asset.
	void ClearStagedWorksObservation() {
		if (fighting_) return;
		gateVerifiedClosed_=false;
		gateProbeFailure_=nullptr;
		gateProbeOwner_=0;
		plannedDocks_={};
	}

	AdmissionStage InspectStagedWorks(EcsWorld& world,PhysicsWorld& physics,
		const IsekaiCastleMap::Geometry& geometry,std::uint64_t step) {
		if (fighting_ || !Owns(world)) return AdmissionStage::FixtureIdentity;
		ClearStagedWorksObservation();
		const auto gate=[&] {
			if (!(gateProgress_<=0.f) || gateOpening_.Failed()) {
				gateProbeFailure_="closed_gate_state_invalid";
				gateProbeOwner_=gate_.id;
				return false;
			}
			const auto& ram=stations_[0];
			if (!RamRouteVerified() || !Available(world,ram.body)) {
				gateProbeFailure_="ram_authored_route_or_body_missing";
				gateProbeOwner_=ram.body.id;
				return false;
			}
			return gateVerifiedClosed_=GateCrossings(world,physics,false);
		};
		const auto ladder=[&](unsigned i) {
			const auto device=ladderDevices_[i];
			const auto value=registry_.Observe(world,key_,device);
			if (!value || !value->targetable) {
				plannedDocks_[i].firstFailure="ladder_staging_device_unavailable";
				plannedDocks_[i].blockerOwner=device.id;
				return false;
			}
			const IsekaiCastleLadder::RouteKey route{key_.session,key_.round,{device.id,device.generation},1};
			auto& dock=plannedDocks_[i];
			dock=IsekaiCastleMap::InspectLadderSite(world,physics,geometry,i,route,step);
			if (dock.Passed()) {
				if (!IsCurrentAdmissionProbe(step,dock.observation.physicsStep)) dock.firstFailure="ladder_staging_step_mismatch";
				else if (!OwnsLadderSurface(world,physics,i)) dock.firstFailure="ladder_staging_body_or_support";
			}
			// A failed transport route closes this wing, not the battle. The
			// original dock/geometry checks still independently gate admission.
			if (dock.Passed() && cityCarry_ &&
				ladderWorks_[i].carry.state==IsekaiMistbankLadderCarry::State::Unchecked)
				InspectCityLadderCarry(physics,i);
			return dock.Passed();
		};
		return ProbeAdmissionWorksInOrder(step && physics.IsQueryAvailable(),gate,[&] { return ladder(0); },[&] { return ladder(1); });
	}

	bool GateOpeningPending(const EcsWorld& world) const {
		if (!fighting_ || !Owns(world) || gateOpening_.Open() ||
			(gateOpening_.Failed() && !CanRecheckGateWork(world))) return false;
		const auto* hp=world.GetDamageableWorld(gate_);
		const auto* door=world.GetDoor(gate_);
		return hp && hp->siegeRound==key_.round && hp->faction==Faction(Side::Defenders) &&
			hp->siegeBarrier==IsekaiSiege::BarrierKind::Gate && hp->openDoorOnDestroyed && !hp->enabled &&
			hp->destroyed && hp->durability==0.f && door && door->open;
	}
	bool GateWaitingForWorkClearance() const { return gateOpening_.Failed() && gateBlockingWork_.IsValid(); }
	EcsEntity FindTrackedPassageObstruction(const EcsWorld& world,std::uint64_t owner) const {
		return fighting_ && Owns(world) && SupportsPassageWorkRecovery(stagedMap_)
			? FindWorkObstruction(world,owner) : EcsEntity{};
	}
	bool TrackedObstructionRetired(const EcsWorld& world,EcsEntity work) const {
		if (!fighting_ || !Owns(world) || !work.IsValid()) return false;
		const bool alive=world.IsAlive(work); // exact id AND generation
		const auto* c=alive ? world.GetCollider(work) : nullptr;
		const auto state=alive ? registry_.Observe(world,key_,work) : std::nullopt;
		return GateBlockerRetired(true,alive,c && c->enabled && !c->isTrigger,state && state->destroyed);
	}
	std::optional<IsekaiCastleMap::Bounds> TrackedObstructionHull(const EcsWorld& world,EcsEntity body) const {
		using namespace IsekaiCastleMap;
		if (!fighting_ || !Owns(world) || !body.IsValid() || !world.IsAlive(body)) return {};
		const auto state=registry_.Observe(world,key_,body);
		if (!state || state->destroyed) return {};
		const auto* t=world.GetTransform(body);
		const auto* c=world.GetCollider(body);
		// Only use the pitch-only box contract of the real work publisher.
		// Unsupported hulls keep the older explicit retirement route.
		if (!t || !c || !c->enabled || c->isTrigger || c->shape!=EcsColliderShape::Box ||
			t->rotationEulerRadians.y!=0.f || t->rotationEulerRadians.z!=0.f ||
			t->scale.x!=1.f || t->scale.y!=1.f || t->scale.z!=1.f ||
			!(c->halfExtents.x>0.f && c->halfExtents.y>0.f && c->halfExtents.z>0.f)) return {};
		const auto point=[](const DirectX::XMFLOAT3& p) { return IsekaiCastleMap::Point{p.x,p.y,p.z}; };
		return MarchHull(LocalWorkPoint(t->position),t->rotationEulerRadians.x,point(c->center),point(c->halfExtents));
	}

	template<class Publish>
	GateOpeningResult CommitGateOpening(EcsWorld& world,PhysicsWorld& physics,Publish publish) {
		if (!GateOpeningPending(world)) return GateOpeningResult::NoChange;
		const bool rechecking=gateOpening_.Failed(); // Pending verified the exact old blocker can be rechecked.
		return gateOpening_.TryOpen(world.GetDoor(gate_)->progress,true,physics.IsQueryAvailable(),publish,[&] {
			gateBlockingWork_={}; // consume a previous retry; record only this probe's first hit
			gateBlockingWorkWasInSweep_=false;
			// The candidate must be the published current gate, not an absent
			// collider that happened to leave the sample path empty.
			for (std::size_t i=0;i<leaves_.size();++i) {
				const auto leaf=leaves_[i];
				const auto* c=world.GetCollider(leaf);
				const auto* t=world.GetTransform(leaf);
				if (!c || !c->enabled || c->isTrigger || c->shape!=EcsColliderShape::Box || !t) {
					gateProbeFailure_="gate_leaf_unavailable";
					gateProbeOwner_=leaf.id;
					return false;
				}
				PhysicsRaycastRequest ray{};
				const float inward=i==0 ? 1.f : -1.f;
				ray.origin={t->position.x+inward*(kGateDepth+.12f),t->position.y+c->center.y,
					t->position.z+std::fabs(c->center.x)};
				ray.direction={-inward,0,0};
				ray.maxDistance=.22f; // first hit, before the adjacent wall at the hinge plane
				ray.filter.includeCharacters=ray.filter.includeTriggers=false;
				const auto hit=physics.Raycast(ray);
				if (!hit.hit || hit.ownerKey!=leaf.id || hit.role!=PhysicsColliderRole::Wall) {
					gateProbeFailure_="open_gate_leaf_first_hit";
					gateProbeOwner_=hit.ownerKey;
					return false;
				}
			}
			return GateCrossings(world,physics,true);
		},rechecking);
	}

	void InspectDocks(EcsWorld& world, PhysicsWorld& physics, const IsekaiCastleMap::Geometry& geometry,
		std::uint64_t step) {
		if (!fighting_ || !Owns(world) || !step || !physics.IsQueryAvailable()) return;
		for (std::size_t i=0; i<links_.size(); ++i) {
			auto& link = *links_[i];
			if (link.Key().Valid()) continue; // no redocking a destroyed route this visit
			const auto device = ladderDevices_[i];
			const auto value = registry_.Observe(world,key_,device);
			if (!value || !value->targetable) continue;
			const IsekaiCastleLadder::RouteKey route{key_.session,key_.round,{device.id,device.generation},1};
			auto& work = ladderWorks_[i];
			if (work.phase != LadderPhase::Verifying || work.raise < 1.f || !LivingCrew(world,work)) continue;
			const auto* pose=world.GetTransform(device);
			if (!pose || !CrewAtLadderPost(world,work,0,pose->position) ||
				!CrewAtLadderPost(world,work,1,pose->position)) {
				work.holdReason="ladder_waiting_for_crew";
				work.blockerOwner=0;
				continue;
			}
			if (!OwnsLadderSurface(world,physics,i)) {
				work.holdReason = "ladder_raised_body_or_support";
				continue;
			}
			docks_[i] = IsekaiCastleMap::InspectLadderDock(world,physics,geometry,static_cast<unsigned>(i),route,step);
			if (docks_[i].Passed() && link.Publish(docks_[i].spec,docks_[i].observation)) {
				work.phase = LadderPhase::Open;
				work.holdReason = nullptr;
				work.blockerOwner = 0;
				ReleaseLadderCrew(world,work);
			} else {
				work.holdReason = docks_[i].firstFailure ? docks_[i].firstFailure : "ladder_link_not_published";
				work.blockerOwner = docks_[i].blockerOwner;
			}
		}
	}

	// Also called at the end of the lethal step, before the visit may freeze.
	// Only actual destroyed state can retire collision; notices are not input.
	// Only used after committing a new collision revision. Static mounts
	// require their original surface, not a magic y-coordinate. Once detached
	// they release their crew, collision, targeting and any pending interaction.
	bool ReleaseUnsupportedAttachments(EcsWorld& world,const PhysicsWorld& physics) {
		if(!Owns(world)||!physics.IsQueryAvailable())return false;
		bool changed=false;
		for(auto& s:stations_) {
			if(!s.fixedSite||!s.fixedSite->deckName||!s.body.IsValid())continue;
			const auto state=registry_.Observe(world,key_,s.body);
			if(!state)continue;
			const auto support=[&](float dx,float dz,float depth) {
				PhysicsRaycastRequest ray{};
				ray.origin=Add(s.origin,{dx,.07f,dz});
				ray.direction={0.f,-1.f,0.f};ray.maxDistance=depth;
				ray.filter.includeCharacters=ray.filter.includeTriggers=false;
				ray.filter.ignoreOwnerKey=s.body.id;
				return physics.Raycast(ray);
			};
			if(!s.detached) {
				const auto footing=support(0.f,0.f,.19f);
				if(footing.hit && footing.role==PhysicsColliderRole::Ground && footing.normal.y>.7f)continue;
				const auto h=s.fixedSite->body.half;
				unsigned feet=0;
				for(float x:{-.64f,.64f}) for(float z:{-.64f,.64f}) {
					const auto under=support(x*h.x,z*h.z,.19f);
					feet+=under.hit&&under.role==PhysicsColliderRole::Ground&&under.normal.y>.7f;
				}
				if(feet>=3)continue;
				if(auto* d=world.GetDamageableWorld(s.body)) {
					d->enabled=false;d->durability=0.f;d->destroyed=true;
				}
				if(auto* hbox=world.GetHurtbox(s.body))hbox->enabled=false;
				s.detached=true;s.wreckY=s.origin.y;
				s.pressure={};s.releaseArtOperator={};
				changed=true;
			}
			const auto below=support(0.f,0.f,50.f);
			s.restY=below.hit?below.position.y:s.origin.y-50.f;
			std::printf("[CastleRift] lostMount=%u from=%.2f stop=%.2f\n",s.body.id,s.wreckY,s.restY);
		}
		return changed&&RetireDestroyedWorks(world);
	}

	bool RetireDestroyedWorks(EcsWorld& world) {
		if (!Owns(world)) return false;
		bool changedCollider=false;
		const auto retire=[&](EcsEntity body) {
			if (auto* c=world.GetCollider(body); c && c->enabled) {
				c->enabled=false;
				changedCollider=true;
			}
		};
		for (std::size_t i=0; i<links_.size(); ++i) {
			const auto device=ladderDevices_[i];
			const auto state=registry_.Observe(world,key_,device);
			if (state && !state->destroyed) continue;
			auto& work=ladderWorks_[i];
			if (work.phase != LadderPhase::Destroyed) {
				if (auto& link=links_[i]; link) link->Invalidate(link->Key());
				work.pending.reset();
				work.phase=LadderPhase::Destroyed;
				work.pressure={};
				work.atPost=0;
				work.holdReason=nullptr;
				work.blockerOwner=0;
				ReleaseLadderCrew(world,work);
			}
			retire(device);
		}
		for (auto& station : stations_) {
			const auto state=registry_.Observe(world,key_,station.body);
			if (state && state->destroyed) {
				retire(station.body);
				ReleaseStation(world,station);
			}
		}
		return changedCollider;
	}

	// Collision submission also runs for candidate/rollback and travel. It
	// must never spend a siege equipment transport step.
	void PrepareCollisionSubmission(EcsWorld& world) {
		if (!Owns(world)) return;
		const auto* door = world.GetDoor(gate_);
		const float progress=!gateOpening_.Failed() && door && std::isfinite(door->progress) ? door->progress : 0.f;
		if (gateProgress_!=progress) PoseLeaves(world,progress);
		if (auto* c=world.GetCollider(gate_)) c->enabled=gateOpening_.ClosedSlab();
		RetireDestroyedWorks(world);
	}

	// Only the fixed pass advances equipment. Gate/rubble candidate probes
	// and any rollback see the same equipment positions as each other.
	void PublishFixedWorkSteps(EcsWorld& world,PhysicsWorld& physics,const BattleRoster& roster,float fixedDt) {
		if (!fighting_ || !Owns(world)) return;
		AdvanceRamTransport(world,physics,roster,fixedDt);
		AdvanceCinderTransport(world,fixedDt);
		for (std::size_t i=0; i<links_.size(); ++i) {
			const auto device = ladderDevices_[i];
			auto& work = ladderWorks_[i];
			work.transportArt.BeginStep();
			if (!work.pending) continue;
			const auto pending=*work.pending;
			work.pending.reset();
			const auto* pose=world.GetTransform(device);
			const auto* body=world.GetCollider(device);
			const auto permit=IsekaiCastleMap::CheckWorkPublication({work.launch.Issued() && work.phase==pending.phase,
				Same(device,pending.body) && Available(world,device) && body && body->enabled && !body->isTrigger,
				Same(work.crew[0],pending.crew[0]) && Same(work.crew[1],pending.crew[1]),
				pose && LivingCrew(world,work) && CrewAtLadderPost(world,work,0,pose->position) &&
					CrewAtLadderPost(world,work,1,pose->position),
				pose && IsekaiCastleMap::SameWorkSourcePose(pose->position,pose->rotationEulerRadians.x,pending.source,pending.pitch) &&
					work.raise==pending.sourceRaise});
			using Gate=IsekaiCastleMap::WorkPublicationGate;
			if (permit!=Gate::Ready) {
				work.holdReason=permit==Gate::DriverNotReady || permit==Gate::DriverChanged ?
					"ladder_waiting_for_crew" : "ladder_device_not_published_or_supported";
				work.blockerOwner=0;
				continue;
			}
			if (pending.phase==LadderPhase::Advancing) {
				PublishWorkPose(world,device,pending.next);
				work.transportArt.Published(pending.source.z,pending.next.feet.z);
				work.transportCrew=pending.crew;
			}
			if (pending.phase==LadderPhase::Raising) {
				work.raise = pending.raise;
				if (work.raise >= 1.f) { SetRaisedLadderCollider(world,i); work.phase = LadderPhase::Verifying; }
			}
		}
	}

	bool GateVerifiedClosed() const { return gateVerifiedClosed_ && !gateOpening_.Failed(); }
	bool GateVerifiedOpen() const { return gateOpening_.Open(); }
	const char* GateProbeFailure() const { return gateProbeFailure_; }
	std::uint64_t GateProbeOwner() const { return gateProbeOwner_; }
	const IsekaiCastleMap::LadderDockReceipt& Dock(std::size_t index) const { return docks_.at(index); }
	const IsekaiCastleMap::LadderDockReceipt& DockPreflight(std::size_t index) const { return plannedDocks_.at(index); }
	IsekaiCastleLadder::TraversalLink& Ladder(std::size_t index) { return links_.at(index).value(); }
	const IsekaiCastleLadder::TraversalLink& Ladder(std::size_t index) const { return links_.at(index).value(); }
	EcsEntity Gate() const { return gate_; }
	bool CanKeepGateAssault(const EcsWorld& world) const {
		if (!Owns(world)) return false;
		const auto ram=world.ObserveSiegeEngine(stations_[0].body);
		return CanAwaitGateRam(GateLive(world),Available(world,stations_[0].body),
			ram && ram->tool==IsekaiSiege::SiegeTool::Ram && ram->targetLive,
			CrewAlive(world,stations_[0].crew,Side::Attackers));
	}
	EcsEntity AttackerWork() const { return stations_[1].body; }
	EcsEntity Ram() const { return stations_[0].body; }
	// This reports the signed level path, not wheel clearance from a runtime probe.
	bool RamRouteVerified() const {
		const auto* route=IsekaiCastleMap::RamRouteFor(stagedMap_);
		return world_ && route && IsekaiCastleMap::RamAtGate({route->x,route->dockY,route->dockZ});
	}
	bool RamInTransit(const EcsWorld& world) const {
		const auto& ram=stations_[0];
		return fighting_ && Owns(world) && RamRouteVerified() && !RamDocked() && GateLive(world) && Available(world,ram.body);
	}
	bool HadWorkPoseAtSettlement(const EcsWorld& world,EcsEntity actor) const {
		if (!fighting_ || !Owns(world) || !actor.IsValid()) return false;
		if (Same(actor,stations_[0].crew)) {
			if (RamInTransit(world)) return true;
			if (const auto ram=world.ObserveSiegeEngine(stations_[0].body);
				ram && ram->phase!=IsekaiSiege::EnginePhase::Ready) return true;
		}
		for (const auto& station:stations_)
			if ((station.winding && Same(actor,station.operatorEntity)) || Same(actor,station.releaseArtOperator))
				return true;
		return false;
	}
	std::optional<IsekaiRamTransportHandle::Frame> ObserveRamTransportGrip(
		const EcsWorld& world,EcsEntity actor,float actorYaw) const {
		const auto& ram=stations_[0];
		if (!rollingWorks_ || !actor.IsValid() || !Same(actor,ram.crew) || ramGripExtension_ < .98f ||
			ram.pressure.window.Active() || !RamInTransit(world) || !CrewReady(world,actor,ram,true)) return {};
		const auto* ai=world.GetSimpleEnemyAi(actor);
		const auto* body=world.GetTransform(ram.body);
		if (!ai || !ai->enabled || !ai->localStationActive || !body ||
			!IsekaiCastleMap::SameWorkSourcePose(body->position,body->rotationEulerRadians.x,ram.origin,ram.pitch)) return {};
		const auto offset=Difference(ram.origin,world.GetTransform(actor)->position);
		if (!IsekaiCinderOperateCue::FacesDevice(actorYaw,offset.x,offset.z)) return {};
		return IsekaiRamTransportHandle::At({ram.origin.x,ram.origin.y,ram.origin.z},ram.pitch,ram.yaw,ramGripExtension_);
	}
	std::optional<IsekaiLadderTransportGrip::Palms> ObserveLadderTransportGrip(
		const EcsWorld& world,EcsEntity actor,float actorYaw) const {
		if (!cityCarry_ || !fighting_ || !Owns(world) || !actor.IsValid()) return {};
		for (std::size_t lane=0;lane<ladderWorks_.size();++lane) {
			const auto& work=ladderWorks_[lane];
			const auto seat=Same(actor,work.crew[0]) ? 0u : Same(actor,work.crew[1]) ? 1u : 2u;
			if (seat>=work.crew.size() || !work.transportArt.active ||
				!Same(work.transportCrew[0],work.crew[0]) || !Same(work.transportCrew[1],work.crew[1])) continue;
			const auto device=ladderDevices_[lane];
			const auto* rack=world.GetTransform(device);
			const auto* body=world.GetCollider(device);
			const auto* ai=world.GetSimpleEnemyAi(actor);
			const bool intact=work.launch.Issued() && CarryRouteReady(lane) && !work.holdReason &&
				rack && Finite(rack->position) && std::isfinite(rack->rotationEulerRadians.x) &&
				Available(world,device) && body && body->enabled && !body->isTrigger;
			if (!intact || !ai || !ai->enabled || !ai->localStationActive || !work.holding[seat] ||
				!SameOrder(ai->localStation,work.seat[seat])) return {};
			const bool both=work.holding[0] && work.holding[1] && LivingCrew(world,work) &&
				CrewAtLadderPost(world,work,0,rack->position) && CrewAtLadderPost(world,work,1,rack->position);
			if (!work.transportArt.Allows(work.phase==LadderPhase::Advancing,intact,both,work.raise)) return {};
			const auto rackPos=rack->position;
			const auto grips=IsekaiLadderTransportGrip::At({rackPos.x,rackPos.y,rackPos.z},rack->rotationEulerRadians.x,seat);
			const auto offset=Difference(grips.stanchionTop,world.GetTransform(actor)->position);
			if (!IsekaiCinderOperateCue::FacesDevice(actorYaw,offset.x,offset.z)) return {};
			return grips.palms;
		}
		return {};
	}
	bool CinderInTransit(const EcsWorld& world) const {
		return Owns(world) && fighting_ && !IsekaiCastleMap::CinderCanFire(cinderDeployment_) && Available(world,stations_[1].body);
	}
	EcsEntity DefenderWork() const { return stations_[2].body; }
	EcsEntity DefenderArc() const { return stations_[3].body; }
	std::array<EcsEntity,kWorksAssets> RecapAssets() const {
		return {stations_[0].body, stations_[1].body, ladderDevices_[0], ladderDevices_[1], stations_[2].body, gate_, masonry_, DefenderArc()};
	}
	bool SetMasonryTarget(const EcsWorld& world, EcsEntity wall) {
		if (!Owns(world) || fighting_ || masonry_.IsValid() || !SignedMasonry(world,wall)) return false;
		masonry_ = wall;
		return true;
	}
	bool HasLadderGear(const EcsWorld& world, std::size_t lane) const {
		if (!Owns(world) || lane >= ladderWorks_.size() || !Available(world,ladderDevices_[lane])) return false;
		return ladderWorks_[lane].phase != LadderPhase::CrewLost && ladderWorks_[lane].phase != LadderPhase::Destroyed;
	}
	bool CanCommitLadderApproach(const EcsWorld& world, std::size_t lane) const {
		return HasLadderGear(world,lane) && CarryRouteReady(lane) && !ladderWorks_[lane].waitingForRelief;
	}
	bool HoldsUnopenedLadder(const EcsWorld& world,std::size_t lane) const {
		return CanCommitLadderApproach(world,lane) && ladderWorks_[lane].phase!=LadderPhase::Open &&
			ladderWorks_[lane].holdReason!=nullptr;
	}
	AttackEngineeringWork ReadAttackEngineeringWork(const EcsWorld& world,const BattleRoster& roster) const {
		if (!Owns(world) || !fighting_ || !roster.IsReleased()) return {};
		const auto capacity=ReadAttackCapacity(world,roster);
		return {capacity.ram,capacity.arcFire || capacity.arcDeploy,
			{LadderHasWork(world,0),LadderHasWork(world,1)}};
	}
	DefenseEngineeringWork ReadMistbankDefenseEngineeringWork(const EcsWorld& world,const BattleRoster& roster) const {
		if (!cityCarry_ || !Owns(world) || !fighting_ || !roster.IsReleased()) return {};
		DefenseEngineeringWork result{true,{}};
		for (std::size_t i=0;i<result.posts.size();++i) {
			const auto& post=stations_[2+i];
			if (post.side!=Side::Defenders || !post.fixedSite) return {};
			const auto live=registry_.Observe(world,key_,post.body);
			result.posts[i]={post.crewZone,ObserveDefenseWork(live.has_value(),live && live->destroyed,
				live && live->targetable,post.ammo,post.winding,post.releaseArtOperator.IsValid())};
		}
		return result;
	}
	bool OwnStationOrder(const EcsWorld& world, EcsEntity crew) const {
		if (!fighting_ || !Owns(world) || !crew.IsValid()) return false;
		const auto* ai = world.GetSimpleEnemyAi(crew);
		if (!ai) return false;
		// A worker in self-defence yields to normal combat, not to a second
		// competing scripted order from the frontline.
		for (const auto& s : stations_) if (Same(s.crew,crew) && StationHasWork(world,s) && (s.pressure.window.Active() ||
			(ai->localStationActive && s.crewGoal && SameOrder(ai->localStation,*s.crewGoal)))) return true;
		for (std::size_t lane=0; lane<ladderWorks_.size(); ++lane) {
			const auto& ladder=ladderWorks_[lane];
			for (std::size_t i=0; i<ladder.crew.size(); ++i)
				if (Same(ladder.crew[i],crew) && LadderHasWork(world,lane) && (ladder.pressure[i].window.Active() ||
					(ai->localStationActive && ladder.holding[i] && SameOrder(ai->localStation,ladder.seat[i])))) return true;
		}
		return false;
	}
	std::optional<LadderView> ObserveLadder(const EcsWorld& world, std::size_t lane) const {
		if (!Owns(world) || lane >= ladderWorks_.size()) return std::nullopt;
		const auto& work = ladderWorks_[lane];
		const auto device = ladderDevices_[lane];
		const auto* pose = world.GetTransform(device);
		if (!pose) return std::nullopt;
		const float finish = IsekaiCastleMap::kClimbingRoutes[lane].foot.z+IsekaiCastleMap::kWorldOriginZ;
		const float advanced = (std::clamp)((pose->position.z-work.start.z)/(finish-work.start.z),0.f,1.f);
		return LadderView{lane,device,work.crew,work.phase,pose->position,advanced,work.raise,work.atPost,
			work.launch.Issued(),false,work.holdReason,work.blockerOwner};
	}
	RouteStatus ObserveLadderRoute(const EcsWorld& world,std::size_t lane) const {
		if (!fighting_ || !Owns(world) || lane>=ladderWorks_.size() || !links_[lane]) return RouteStatus::Unknown;
		const auto device=ladderDevices_[lane];
		if (!device.IsValid()) return RouteStatus::Unknown;
		const auto& work=ladderWorks_[lane];
		const auto& link=*links_[lane];
		const auto& route=link.Key();
		const bool signedPublication=route.Valid() && route.session==key_.session && route.round==key_.round &&
			route.device==IsekaiCastleLadder::Actor{device.id,device.generation};
		const auto publication=!signedPublication ? LadderPublication::Unpublished :
			link.Open() ? LadderPublication::Open : LadderPublication::Retired;
		bool accepting=false;
		if (publication==LadderPublication::Open) {
			for (std::size_t ch=0; ch<IsekaiCastleLadder::MaxChannels && !accepting; ++ch)
				accepting=link.ChannelReadyForApproach(route,ch,IsekaiCastleLadder::Direction::Ascend);
		}
		const bool waitingCrew=CarryRouteReady(lane) && (work.waitingForRelief ||
			(work.holdReason && std::strcmp(work.holdReason,"ladder_waiting_for_crew")==0) ||
			(work.phase==LadderPhase::Stowed && work.atPost<work.crew.size()));
		const bool lostPublication=work.phase==LadderPhase::Open && publication==LadderPublication::Unpublished;
		return ReadLadderRouteStatus({true,HasLadderGear(world,lane),publication,accepting,
			work.phase!=LadderPhase::Stowed,waitingCrew,work.holdReason!=nullptr || lostPublication});
	}
	std::optional<StationDutyView> ObserveStationDuty(const EcsWorld& world, std::size_t station) const {
		if (!Owns(world) || station >= stations_.size()) return std::nullopt;
		const auto& s=stations_[station];
		if (!world.IsAlive(s.body)) return std::nullopt;
		const auto ram= s.kind == Kind::Ram ? world.ObserveSiegeEngine(s.body) : std::nullopt;
		const bool winding=ram ? ram->phase == IsekaiSiege::EnginePhase::Charging : s.winding;
		const auto aimTarget=ram ? (winding ? gate_ : EcsEntity{}) : (winding ? s.target : s.dutyTarget);
		const auto mode=winding ? s.aimMode : s.dutyMode;
		const auto aimSpot=!ram && aimTarget.IsValid() && mode==RangedAimMode::Device ?
			std::optional<IsekaiCastleMap::SiegeAimSpot>{winding ? s.aimSpot : s.dutySpot} : std::nullopt;
		const bool cinder=s.UsesCinderMarch() && cinderDeployment_!=IsekaiCastleMap::CinderDeployment::OriginalPost;
		return StationDutyView{s.body,s.crew,winding ? (ram ? s.crew : s.operatorEntity) : EcsEntity{},
			s.kind,s.side,Available(world,s.body),CrewAlive(world,s.crew,s.side),
			!s.pressure.window.Active() && CrewReady(world,s.crew,s,true),
			s.pressure.window.Active(),winding,s.ammo,aimTarget,aimSpot,s.origin,ram ? RamAdvance() :
				cinder ? CinderProgress() : 0.f, ram ? ramMarchHold_ : cinder ? cinderHold_ : nullptr,0};
	}
	std::optional<float> ObserveCinderGesture(const EcsWorld& world,EcsEntity actor,float actorYaw) const {
		if (!cityCarry_ || !fighting_ || !Owns(world) || !actor.IsValid()) return {};
		for (const auto& s:stations_) {
			if (s.kind!=Kind::ArcEngine) continue;
			const bool charging=s.winding && Same(s.operatorEntity,actor);
			const bool fired=!s.winding && Same(s.releaseArtOperator,actor);
			const auto progress=IsekaiCinderOperateCue::Progress(charging,fired,s.wait,kWindup,kRecovery);
			if (!progress || !Available(world,s.body) || !CrewReady(world,actor,s,!Same(actor,player_))) continue;
			const auto offset=Difference(s.origin,world.GetTransform(actor)->position);
			if (IsekaiCinderOperateCue::FacesDevice(actorYaw,offset.x,offset.z)) return progress;
		}
		return {};
	}
	EntryOpeningFacts ReadEntryOpeningFacts(const EcsWorld& world,const BattleRoster& roster) const {
		EntryOpeningFacts facts{};
		if (!Owns(world) || !fighting_ || !roster.IsReleased()) return facts;
		facts.liveGate=GateLive(world);
		facts.liveWestWall=SignedMasonry(world,masonry_);
		if (!facts.liveGate && !facts.liveWestWall) return facts;
		const auto capacity=ReadAttackCapacity(world,roster);
		facts.ramCanOpenGate=facts.liveGate && capacity.ram;
		const auto& arc=stations_[1];
		facts.arcCanFire=capacity.arcFire;
		facts.arcCanDeploy=capacity.arcDeploy;
		for (const auto shot : shots_) {
			const auto* data=world.GetProjectile(shot);
			if (!data || data->kind!=EcsProjectileKind::SiegeCinder || !data->active ||
				!std::isfinite(data->remainingSeconds) || data->remainingSeconds<=0.f) continue;
			const auto release=registry_.ReleaseFor(world,key_,shot);
			if (CountsAsOpeningFlight(true,release && Same(release->device,arc.body) && release->creationSerial==data->creationSerial,
				data->faction==Faction(Side::Attackers),true)) {
				facts.arcInFlight=true;
				break;
			}
		}
		return facts;
	}
	std::optional<LadderView> PlayerLadder(const EcsWorld& world, EcsEntity player) const {
		if (!fighting_ || playerSide_ != Side::Attackers || !Same(player,player_) || !ActorAtWork(world,player,Side::Attackers))
			return std::nullopt;
		const auto playerFeet = world.GetTransform(player)->position;
		std::optional<LadderView> closest;
		float best = 2.65f;
		for (std::size_t i=0; i<ladderWorks_.size(); ++i) {
			auto view = ObserveLadder(world,i);
			if (!view || !Available(world,view->device) || view->phase == LadderPhase::Open || view->phase == LadderPhase::CrewLost) continue;
			const auto pos = Add(view->feet,{0,0,-2.40f});
			const float distance = Length(Difference(pos,playerFeet));
			if (distance > best || std::fabs(pos.y-playerFeet.y) > .34f) continue;
			best = distance;
			view->canOrder = CarryRouteReady(i) && view->phase == LadderPhase::Stowed && !view->ordered &&
				LivingCrew(world,ladderWorks_[i]);
			closest = view;
		}
		return closest;
	}
	bool OrderPlayerLadder(EcsWorld& world,EcsEntity player,EcsEntity expected,std::size_t lane) {
		const auto view = PlayerLadder(world,player);
		if (!view || view->lane!=lane || !Same(view->device,expected)) return false;
		return ladderWorks_[lane].launch.RequestPlayer(view->canOrder);
	}

	// Scope activation follows the same measured roster and geometry edge.
	// The owner clears these orders at settlement, before actor retirement.
	void SetFighting(EcsWorld& world, bool active) {
		if (!Owns(world)) return;
		if (active) fighting_ = RamRouteVerified() &&
			FirstWorksGate(true,GateVerifiedClosed(),
			plannedDocks_[0].Passed(),plannedDocks_[1].Passed()) == AdmissionStage::Ready;
		else Stop(world);
	}

	std::optional<StationView> PlayerStation(const EcsWorld& world,PhysicsWorld& physics,const IsekaiCastleMap::Geometry& geometry,
		EcsEntity player) const {
		if (!fighting_ || !Owns(world) || !Same(player,player_)) return std::nullopt;
		const auto* pose = world.GetTransform(player);
		if (!pose || !Finite(pose->position)) return std::nullopt;
		const Station* nearest = nullptr;
		float best = 1.60f*1.60f;
		for (const auto& station : stations_) {
			if (station.side != playerSide_ || !world.IsAlive(station.body)) continue;
			const auto offset = Difference(pose->position,station.seat);
			const float distance = Dot(offset,offset);
			if (distance <= best) { best = distance; nearest = &station; }
		}
		if (!nearest) return std::nullopt;
		const auto& s = *nearest;
		StationView out{s.body,s.crew,s.kind,StationPhase::Unavailable,s.seat,0,s.ammo};
		out.defenseArc=s.IsDefenseArc();
		if (!Available(world,s.body) || (s.kind == Kind::Ram && !GateLive(world))) return out;
		if (s.kind==Kind::Ram) out.holdReason=ramMarchHold_;
		if (s.kind==Kind::Ram && !RamDocked()) {
			out.phase=StationPhase::InTransit;
			out.progress=RamAdvance();
			return out;
		}
		if (s.UsesCinderMarch() && !IsekaiCastleMap::CinderCanFire(cinderDeployment_)) {
			out.phase=StationPhase::InTransit;
			out.progress=CinderProgress();
			out.holdReason=cinderHold_;
			return out;
		}
		if (!CrewReady(world,player,s,false)) { out.phase = StationPhase::NeedsCrew; return out; }
		// This snapshot also drives the ordinary interaction prompt. Do not
		// advertise "Fire" or "Ram" on the wrong support under the player.
		const auto readyPhase=[&] {
			return ReadStationOperator(world,physics,geometry,player,s,true)==StationOperatorAccess::Ready
				? StationPhase::Ready : StationPhase::WrongFooting;
		};
		if (s.kind == Kind::Ram) {
			const auto native = world.ObserveSiegeEngine(s.body);
			if (native && native->phase == IsekaiSiege::EnginePhase::Charging) {
				out.phase = StationPhase::Winding; out.progress = native->charge;
			} else if (native && native->phase == IsekaiSiege::EnginePhase::Recovering) out.phase = StationPhase::Recovering;
			else if (!native || !native->targetLive || native->phase!=IsekaiSiege::EnginePhase::Ready) out.phase=StationPhase::Unavailable;
			else if (s.pressure.window.Active() || ReadStationOperator(world,physics,geometry,s.crew,s,
				native->operatorReady && CrewReady(world,s.crew,s,true))!=StationOperatorAccess::Ready)
				out.phase=StationPhase::NeedsCrew;
			else out.phase=readyPhase();
			return out;
		}
		if (s.winding) {
			out.phase = StationPhase::Winding; out.progress = 1.f-s.wait/kWindup;
			out.windingByPlayer = Same(s.operatorEntity,player);
		} else if (s.wait > 0.f) { out.phase = StationPhase::Recovering; out.interrupted = s.playerInterrupted; }
		else out.phase = s.ammo ? readyPhase() : StationPhase::NoAmmo;
		return out;
	}

	IsekaiCastleMap::ManualAimCue PreviewPlayerAim(const PhysicsWorld& physics,EcsEntity device,EcsEntity actor,
		Point cameraOrigin,Point viewDirection) const {
		using namespace IsekaiCastleMap;
		if (!fighting_ || !physics.IsQueryAvailable() || !device.IsValid() || !Same(actor,player_)) return ManualAimCue::Unavailable;
		for (const auto& s : stations_) if (Same(s.body,device) && s.kind!=Kind::Ram &&
			(!s.UsesCinderMarch() || CinderCanFire(cinderDeployment_))) {
			const auto source=ResolvePlayerAim(physics,s,cameraOrigin,viewDirection);
			if (!source) return ManualAimCue::OutsideArc;
			return ClassifyManualFlight(Flight(s,source->solved.aim),source->reticleOwner,
				[&](IsekaiCastleMap::Point a,IsekaiCastleMap::Point b) {
					const auto hit=ReadFlightSegment(physics,a,b,actor.id,PlayerBoltScreen(s));
					return AimSolid{hit.hit,hit.ownerKey};
				});
		}
		return ManualAimCue::Unavailable;
	}

	PlayerOperate OperatePlayer(EcsWorld& world, PhysicsWorld& physics,const IsekaiCastleMap::Geometry& geometry,
		EcsEntity device,EcsEntity player,Point cameraOrigin,Point viewDirection) {
		const auto view = PlayerStation(world,physics,geometry,player);
		if (!view || !Same(view->entity,device) || !physics.IsQueryAvailable())
			return PlayerOperate::NotReady;
		if (view->phase==StationPhase::WrongFooting) return PlayerOperate::WrongFooting;
		if (view->phase!=StationPhase::Ready)
			return PlayerOperate::NotReady;
		for (auto& s : stations_) if (Same(s.body,view->entity)) {
			if (s.kind == Kind::Ram) {
				if (!world.BeginSiegeEngineUse(s.body,s.crew)) return PlayerOperate::NotReady;
				s.manualOffer.OnAcceptedStart();
				return PlayerOperate::Started;
			}
			const auto source=ResolvePlayerAim(physics,s,cameraOrigin,viewDirection); // never commit cached preview
			if (!source) return PlayerOperate::AimOutsideArc;
			if (!BeginCharge(world,s,player,source->solved)) return PlayerOperate::NotReady;
			ReleaseCrewOrder(world,s); // accepted manual use owns the post immediately
			return PlayerOperate::Started;
		}
		return PlayerOperate::NotReady;
	}

	// Useful work owns the NPC post; readiness at the post gates firing, not
	// whether the job should exist at all. The normal NPC motor moves the crew.
	void ObserveRamBoundaryCases(const EcsWorld& world,PhysicsWorld& physics,std::uint64_t visit,std::uint64_t step) {
		using namespace IsekaiCastleMap;
		static const bool enabled=GetEnvironmentFlag(L"DX12_ISEKAI_CLOUDBREAK_RAM_BOUNDARY_WITNESS",false);
		if (!enabled || ramBoundaryWitnessed_ || !Owns(world) || !fighting_ || !physics.IsQueryAvailable()) return;
		const auto ram=stations_[0].body;
		const auto* t=world.GetTransform(ram);
		const auto* c=world.GetCollider(ram);
		if (!t || !c || c->shape!=EcsColliderShape::Box || !OwnsWorkBody(world,physics,ram)) return;
		ramBoundaryWitnessed_=true;
		const IsekaiCastleMap::Point center{c->center.x,c->center.y,c->center.z}, half{c->halfExtents.x,c->halfExtents.y,c->halfExtents.z};
		const auto dock=MarchHull(ToWorld(kGateRam.origin),0.f,center,half);
		const auto rejected=MarchHull(ToWorld({kGateRam.origin.x,kGateRam.origin.y,-4.10f}),0.f,center,half);
		const auto wall=ReadMovingWorkContact(physics,ram,dock,rejected,false);
		PhysicsRaycastRequest ray{};
		const auto face=ToWorld({kGateOpening.upper.x+.12f,kCourtY+.60f,kFrontOuterZ-.32f});
		ray.origin={face.x,face.y,face.z}; ray.direction={0.f,0.f,1.f}; ray.maxDistance=.62f;
		ray.filter=LadderSweepFilter(ram,false);
		const auto curtain=physics.Raycast(ray);
		// Compare owner identities; a query that hits merely some other
		// object cannot certify contact with the authored curtain face.
		const bool sameWall=curtain.hit && curtain.ownerKey && curtain.ownerKey==wall.ownerKey &&
			wall.role==PhysicsColliderRole::Wall && curtain.role==PhysicsColliderRole::Wall;
		std::printf("[CloudbreakRamBoundary] visit=%llu step=%llu ram=%u:%u parkedZ=%.5f mode=readonly campSupported=%u wallHit=%u wallOwner=%llu curtainOwner=%llu sameWall=%u fraction=%.5f\n",
			static_cast<unsigned long long>(visit),static_cast<unsigned long long>(step),ram.id,ram.generation,t->position.z,
			WorkTrackSupport(physics,ram,t->position,kRamTrack),wall.hit || wall.startPenetrating,
			static_cast<unsigned long long>(wall.ownerKey),static_cast<unsigned long long>(curtain.ownerKey),sameWall,wall.fraction);
		const IsekaiCastleMap::Point edge{kRamLaneX,0.f,-kFieldHalfSpan-kRamTrack.rearZ-.20f};
		const bool authorAllows=MarchPose(edge.x,edge.z,kRamTrack).has_value();
		const auto sites=WorkTrackGroundSites(edge,kRamTrack);
		for (std::size_t i=0;i<sites.size();++i) {
			const auto& sample=sites[i];
			const bool inside=InField(sample.x,sample.z);
			const float expectedY=SampleTerrainTriangle(sample.x,(std::max)(sample.z,-kFieldHalfSpan));
			const auto p=ToWorld({sample.x,expectedY,sample.z});
			const auto hit=ReadWorkTerrainContact(physics,ram,{p.x,p.y,p.z});
			const auto fault=CheckWorkGround(expectedY,hit);
			std::printf("[CloudbreakRamEdge] visit=%llu step=%llu sample=%zu inside=%u authorAllows=%u nativeSupported=%u hit=%u owner=%llu z=%.5f\n",
				static_cast<unsigned long long>(visit),static_cast<unsigned long long>(step),i,inside,authorAllows,
				fault==WorkGroundFault::Clear,hit.hit,static_cast<unsigned long long>(hit.owner),p.z);
		}
		std::fflush(stdout);
	}
	void Tick(EcsWorld& world, PhysicsWorld& physics, const BattleRoster& roster,const IsekaiCastleMap::Geometry& geometry,
		bool rubbleOpen,EcsEntity breachDeck,float dt) {
		if (!Owns(world) || !fighting_ || !roster.IsReleased() || !physics.IsQueryAvailable() ||
			!std::isfinite(dt) || dt <= 0.f) return;
		dt = (std::min)(.10f,dt);
		if (rollingWorks_) ramGripExtension_=IsekaiRamTransportHandle::AdvanceDeployment(
			ramGripExtension_,RamInTransit(world),dt);
		const float retract = 3.4f*dt;
		ramPlunger_ += (std::clamp)(-ramPlunger_,-retract,retract);
		RetireFinishedShots(world);
		if (UsesExpandedCrewApron()) RefreshCrewApron(world);
		TickLadders(world,physics,roster,dt);
		const auto* cap=world.GetCollider(breachDeck);
		const bool westWalkIntact=!rubbleOpen && cap && cap->enabled && !cap->isTrigger && cap->role==PhysicsColliderRole::Ground;
		const auto& westWalk=IsekaiHighridgePerimeter::For(!westWalkIntact);
		for (auto& s : stations_) {
			if(s.detached && s.wreckY>s.restY) {
				s.dropSpeed+=18.f*dt;
				s.wreckY=(std::max)(s.restY,s.wreckY-s.dropSpeed*dt);
			}
			if (s.releaseArtOperator.IsValid() && s.wait<=kRecovery-IsekaiCinderOperateCue::kFollowThroughSeconds)
				s.releaseArtOperator={};
			if (!StationHasWork(world,s)) {
				// A final successful shot still has a follow-through even
				// with no ammunition. This advances only its existing cooldown.
				if (s.releaseArtOperator.IsValid()) s.wait=(std::max)(0.f,s.wait-dt);
				ReleaseStation(world,s);
				s.pressure={};
				continue;
			}
			const bool humanAtPost=s.side==playerSide_ && CrewReady(world,player_,s,false);
			s.manualOffer.ObservePresence(humanAtPost);
			s.reliefDelay = (std::max)(0.f,s.reliefDelay-dt);
			IsekaiHighridgeBatteryRelief::Approach batteryApproach{};
			const bool routedPost=UsesRoutedDefensePost(s);
			if (routedPost && s.crew.IsValid()) {
				const auto* ai=world.GetSimpleEnemyAi(s.crew);
				const bool available=ai && ai->enabled && CrewAlive(world,s.crew,s.side);
				if (available) batteryApproach=ReadDefenseBatteryRoute(world,physics,geometry,s,s.crew,westWalk,westWalkIntact ? breachDeck : EcsEntity{});
				if (IsekaiHighridgeBatteryRelief::VacatesStation(batteryApproach,available,s.winding)) {
					ReleaseCrewOrder(world,s);
					s.crew={};
				}
			}
			const auto guideStation=[&] {
				if (routedPost) GuideDefenseBattery(world,s,batteryApproach);
				else HoldStation(world,s);
			};
			if (s.UsesCinderMarch() && !IsekaiCastleMap::CinderCanFire(cinderDeployment_)) {
				EnsureStationCrew(world,roster,s);
				HoldStation(world,s);
				continue;
			}
			if (s.kind==Kind::Ram && !RamDocked()) {
				EnsureStationCrew(world,roster,s);
				HoldStation(world,s);
				continue;
			}
			const bool underPressure=UpdateCrewPressure(s.pressure,world,physics,roster,s.crew,s.side,dt);
			if (s.kind == Kind::Ram) {
				if (underPressure) {
					ReleaseCrewOrder(world,s);
					YieldToCrewCombat(world,s.crew);
					const auto engine=world.ObserveSiegeEngine(s.body);
					switch (IsekaiCastleMap::ReadPressuredRamStrike(
						engine ? engine->phase : IsekaiSiege::EnginePhase::Ready)) {
					case IsekaiCastleMap::PressuredRamStep::InterruptCharge:
						world.CancelSiegeEngineUse(s.body);
						break;
					case IsekaiCastleMap::PressuredRamStep::AdvanceRecovery:
						// Only an already spent stroke is advanced here; no
						// attack or new windup can begin in this branch.
						world.AdvanceSiegeEngineUse(physics,s.body,dt);
						break;
					case IsekaiCastleMap::PressuredRamStep::NoAdvance:
						break;
					}
					ramMarchHold_="ram_crew_defending";
					continue;
				}
				EnsureStationCrew(world,roster,s);
				HoldStation(world,s);
				ramMarchHold_=nullptr;
				if (RequiresNativeStationFloor(IsekaiSiegeTestMaps::Selected())) {
					const auto before=world.ObserveSiegeEngine(s.body);
					if (before && before->phase==IsekaiSiege::EnginePhase::Charging &&
						ReadStationOperator(world,physics,geometry,s.crew,s,before->operatorReady)!=StationOperatorAccess::Ready)
						world.CancelSiegeEngineUse(s.body);
				}
				const auto contact = world.AdvanceSiegeEngineUse(physics,s.body,dt);
				const auto engine=world.ObserveSiegeEngine(s.body);
				if (contact && contact->hasContact) {
					ramPlunger_ = (std::clamp)(contact->contactPoint.z-(s.origin.z+kRamTip),-.28f,1.80f);
					if (Same(contact->target,gate_) && contact->damage>0.f)
						std::printf("[CloudbreakRamImpact] round=%llu ram=%u:%u crew=%u:%u gate=%u:%u stroke=%u damage=%.2f destroyed=%u z=%.3f\n",
							static_cast<unsigned long long>(contact->round),s.body.id,s.body.generation,s.crew.id,s.crew.generation,
								gate_.id,gate_.generation,contact->strokeSerial,contact->damage,
								contact->status==EcsSiegeImpactStatus::Destroyed ? 1u : 0u,s.origin.z);
				}
				else if (engine && engine->phase == IsekaiSiege::EnginePhase::Charging) ramPlunger_ = -.22f*engine->charge;
				if (engine && engine->phase==IsekaiSiege::EnginePhase::Ready && engine->targetLive &&
					ReadStationOperator(world,physics,geometry,s.crew,s,engine->operatorReady &&
						CrewReady(world,s.crew,s,true))==StationOperatorAccess::Ready) {
					const bool canTake=ReadStationOperator(world,physics,geometry,player_,s,humanAtPost)==StationOperatorAccess::Ready;
					if (!s.manualOffer.DeferReadyCrew(canTake,dt) && world.BeginSiegeEngineUse(s.body,s.crew))
						s.manualOffer.OnAcceptedStart();
				}
				continue;
			}
			s.wait = (std::max)(0.f,s.wait-dt);
			s.dutyScan = (std::max)(0.f,s.dutyScan-dt);
			if (underPressure) {
				ReleaseCrewOrder(world,s);
				YieldToCrewCombat(world,s.crew);
				if (!s.winding || !Same(s.operatorEntity,player_)) {
					if (s.winding) s.wait=kRecovery*.5f;
					ReleaseStation(world,s);
					s.dutyTarget={}; s.dutyScan=0.f;
					continue;
				}
			}
			if (s.winding) {
				const auto* vital = world.GetCombatStats(s.operatorEntity);
				const bool playerOperated = Same(s.operatorEntity,player_);
				const auto movingAim=playerOperated ? std::optional<AimCandidate>{} :
					ReadNpcAim(world,s,s.target,s.aimSpot,s.aimMode);
				const auto access=ReadStationOperator(world,physics,geometry,s.operatorEntity,s,
					vital && CrewReady(world,s.operatorEntity,s,!playerOperated));
				if (!CanContinueStationCharge(access,playerOperated,movingAim.has_value(),s.healthAtStart,
					vital ? vital->health : 0.f)) {
					FinishRangedCharge(s,ResolveShotCompletion(false,playerOperated));
					ReleaseCrewOrder(world,s);
					continue;
				} else {
					bool currentAimAligned=false;
					if (playerOperated) ReleaseCrewOrder(world,s);
					else {
						guideStation();
						// Follow precisely this asset/generation and original spot in
						// its published shape. Never transfer a wound shot or predict a hit.
						IsekaiCastleMap::SiegeHeading head{s.yaw,s.pitch};
						currentAimAligned=IsekaiCastleMap::TrackSiegeHeading(head,{movingAim->yaw,movingAim->pitch},dt);
						s.yaw=head.yaw; s.pitch=head.pitch;
						if (currentAimAligned) s.aim=movingAim->aim;
					}
					if (s.wait == 0.f) {
						const bool viable=playerOperated ||
							(currentAimAligned && movingAim && NpcAimViable(world,physics,s,*movingAim));
						FinishRangedCharge(s,ResolveShotCompletion(viable && Fire(world,s),playerOperated));
						if (!viable) { s.dutyTarget={}; s.dutyScan=0.f; ReleaseCrewOrder(world,s); }
						if (!s.ammo) ReleaseCrewOrder(world,s);
					}
					continue;
				}
			}
			// Do not reclaim a fighter from the frontline merely because they
			// were too far from the post to discover that it had no clear shot.
			// Refresh on a bounded cadence, not for every engine/target each tick.
			auto candidate=ReadNpcAim(world,s,s.dutyTarget,s.dutySpot,s.dutyMode);
			bool checkedFlightThisStep=false;
			if (s.dutyScan == 0.f || (s.dutyTarget.IsValid() && !candidate)) {
				candidate = SelectRangedTarget(world,physics,s,rubbleOpen);
				checkedFlightThisStep=candidate.has_value();
				s.dutyTarget = candidate ? candidate->target : EcsEntity{};
				if (candidate) { s.dutySpot=candidate->spot; s.dutyMode=candidate->mode; }
				s.dutyScan = .27f;
			}
			if (!candidate) { ReleaseStation(world,s); continue; }
			if (routedPost) {
				if (!s.crew.IsValid())
					batteryApproach=FindDefenseBatteryRelief(world,physics,roster,geometry,s,westWalk,westWalkIntact ? breachDeck : EcsEntity{});
			} else EnsureStationCrew(world,roster,s);
			guideStation();
			if (s.wait > 0.f || !s.ammo || !CrewReady(world,s.crew,s,true)) continue;
			if (ReadStationOperator(world,physics,geometry,s.crew,s,true)!=StationOperatorAccess::Ready) continue;
			// Proximity isn't a manual claim. Give the player a bounded choice
			// before the eligible crew goes through the usual first-solid check.
			const bool canTake=ReadStationOperator(world,physics,geometry,player_,s,humanAtPost)==StationOperatorAccess::Ready;
			if (s.manualOffer.DeferReadyCrew(canTake,dt)) continue;
			if (!checkedFlightThisStep && !NpcAimViable(world,physics,s,*candidate)) {
				s.dutyTarget={}; s.dutyScan=.27f;
				ReleaseCrewOrder(world,s);
				continue;
			}
			BeginCharge(world,s,s.crew,*candidate);
		}
	}

	// Call only inside the native combat flight path after its first-solid vs
	// character ordering chose a solid. A non-empty return owns this projectile
	// even when damage is refused: never retry it as ordinary round-zero damage.
	std::optional<Contact> ResolveFirstWorldContact(EcsWorld& world, PhysicsWorld& physics, EcsEntity projectile,
		Point previous, float segmentMeters, const PhysicsRaycastHit& firstHit) {
		if (!Owns(world)) return std::nullopt;
		const auto release = registry_.ReleaseFor(world,key_,projectile);
		if (!release) return std::nullopt;
		if (!fighting_) return Contact{};
		auto result = registry_.VerifySegment(world,physics,*release,previous,segmentMeters,firstHit);
		if (result.status != IsekaiCastleCounterworks::ContactStatus::UnownedSolid) return result;
		const bool gate = result.firstOwner == gate_.id && GateLive(world);
		const bool wall = !gate && result.firstOwner == masonry_.id && SignedMasonry(world,masonry_);
		if (!gate && !wall) return result;
		const auto body = gate ? gate_ : masonry_;
		const auto* source = world.GetProjectile(projectile);
		if (!source || source->kind != EcsProjectileKind::SiegeCinder || source->faction != Faction(Side::Attackers)) return result;
		const auto obstruction = CombatWorldObstruction::Query(&physics,source->owner.id,body.id,previous,result.point);
		if (!obstruction.AllowsDamage()) {
			result.status = IsekaiCastleCounterworks::ContactStatus::OccludedDevice;
			result.blockerOwner = obstruction.blocker.ownerKey;
			return result;
		}
		result.target = body;
		result.targetSide = Side::Defenders;
		result.targetKind = Kind::ArcEngine;
		// Keep the shipped scope split: forward magic stones can damage a
		// gate at range, but a ram is still the efficient gate tool.
		const auto decision = IsekaiSiege::ResolveStructuralContact(IsekaiSiege::SiegeTool::ArcCatapult,
			gate ? IsekaiSiege::BarrierKind::Gate : IsekaiSiege::BarrierKind::Wall,
			static_cast<std::uint32_t>((std::min)(source->damage,1000.f)), 0);
		if (!decision.damage) return result;
		result.payloadDamage = static_cast<float>(decision.damage);
		result.status = IsekaiCastleCounterworks::ContactStatus::PendingNativeCommit;
		return result;
	}
	static EcsScopedWorldProjectileContact RouteWorldProjectile(void* context, EcsWorld& world, PhysicsWorld& physics,
		EcsEntity projectile, const Point& previous, float segmentMeters, const PhysicsRaycastHit& firstHit) {
		auto* battle = static_cast<BattleWorks*>(context);
		if (!battle) return {};
		const auto result = battle->ResolveFirstWorldContact(world,physics,projectile,previous,segmentMeters,firstHit);
		if (!result) return {};
		EcsScopedWorldProjectileContact out{};
		out.claimed = true;
		if (result->NeedsNativeCommit()) {
			out.approvedTarget = result->target;
			out.round = result->release.round.round;
			out.approvedDamage = result->payloadDamage;
		}
		const auto permit = CombatScopedGroundBurst::DefenseBatteryLanding(
			IsekaiMistbankDefenseBattery::Site(IsekaiSiegeTestMaps::Selected()) && battle->DefenderArc().IsValid() &&
			Same(result->release.device,battle->DefenderArc()) && result->sourceFaction==battle->Faction(Side::Defenders),
			result->status==IsekaiCastleCounterworks::ContactStatus::UnownedSolid,
			firstHit.role==PhysicsColliderRole::Ground);
		if (permit && battle->roster_ && battle->roster_->IsReleased()) {
			out.round = result->release.round.round;
			out.troopBurst = permit;
			out.troopBurstRoster = battle->roster_->Actors().data();
			out.troopBurstRosterCount = battle->roster_->Actors().size();
		}
		return out;
	}
	static PhysicsRaycastHit SampleWorldProjectileGeometry(void* context,const EcsWorld& world,EcsEntity projectile,
		const PhysicsRaycastRequest& ray) {
		const auto* battle=static_cast<const BattleWorks*>(context);
		if (!battle || !battle->fighting_ || !battle->registry_.ReleaseFor(world,battle->key_,projectile)) return {};
		return battle->ReadRaisedLadderTimber(ray);
	}

	void Submit(const EcsWorld& world, RenderScene& render) const {
		if (!Owns(world)) return;
		const auto put = [&](unsigned asset, unsigned key, Point at, float yaw, Point scale, const char* label, float pitch = 0.f) {
			GltfRenderInstanceDesc desc{};
			desc.asset = assets_[asset];
			desc.instanceKey = 0x434c4442524b7700ull+key;
			desc.overrideAnimationTime = true;
			DirectX::XMStoreFloat4x4(&desc.worldTransform,DirectX::XMMatrixScaling(scale.x,scale.y,scale.z) *
				DirectX::XMMatrixRotationX(pitch) * DirectX::XMMatrixRotationY(yaw) * DirectX::XMMatrixTranslation(at.x,at.y,at.z));
			render.SubmitGltfPreview(desc,label);
		};
		const auto putAxles=[&](std::size_t asset,unsigned firstKey,const Station& s,float tilt,
			IsekaiHighridgeSiegeWheels::Axles layout,const char* label) {
			using namespace DirectX;
			const auto chassis=XMMatrixRotationX(tilt)*XMMatrixRotationY(s.yaw)*
				XMMatrixTranslation(s.origin.x,s.origin.y,s.origin.z);
			for (const double z:{layout.rearZ,layout.frontZ}) {
				GltfRenderInstanceDesc desc{};
				desc.asset=assets_[asset];
				desc.instanceKey=0x434c4442524b7700ull+firstKey++;
				desc.overrideAnimationTime=true;
				XMStoreFloat4x4(&desc.worldTransform,XMMatrixRotationX(s.wheelRoll)*
					XMMatrixTranslation(0.f,static_cast<float>(layout.y),static_cast<float>(z))*chassis);
				render.SubmitGltfPreview(desc,label);
			}
		};
		for (unsigned i=0; i<leaves_.size(); ++i)
			if (const auto* t = world.GetTransform(leaves_[i]))
				put(i,i,t->position,t->rotationEulerRadians.y,{GateScaleX(),GateScaleY(),1},"Cloudbreak.GateLeaf");
		for (unsigned i=0; i<stations_.size(); ++i) {
			const auto& s = stations_[i];
			if (!world.IsAlive(s.body)) continue;
			if (!Available(world,s.body)) {
				Point rest=s.origin;
				if(s.detached)rest.y=s.wreckY;
				SubmitSpent(render,rest,s.homeYaw,s.kind==Kind::Ram ? 0u : s.kind==Kind::ArcEngine ? 1u : 2u);
				continue;
			}
			float charge = s.winding ? (std::clamp)(1.f-s.wait/kWindup,0.f,1.f) : 0.f;
			if (s.kind == Kind::Ram) {
				put(2,2,s.origin,s.yaw,{1,1,1},"Cloudbreak.Ram.Carriage",s.pitch);
				if (rollingWorks_) {
					using namespace IsekaiRamTransportHandle;
					const auto hinge=IsekaiRamTransportHandle::At({s.origin.x,s.origin.y,s.origin.z},s.pitch,s.yaw,ramGripExtension_);
					const auto cast=[](const DirectX::XMFLOAT3& p) { return Point{p.x,p.y,p.z}; };
					for (std::size_t side=0;side<2;++side)
						Beam(render,cast(hinge.hinges[side]),cast(hinge.barEnds[side]),.06f,.055f,
							{.24f,.22f,.20f,1.f},"Siege.Ram.PushHandle.Brace");
					Beam(render,cast(hinge.barEnds[0]),cast(hinge.barEnds[1]),kOakDiameter,kOakDiameter,
						{.44f,.29f,.16f,1.f},"Siege.Ram.PushHandle.Oak",PrimitiveMeshKind::Cylinder);
				}
				if (rollingWorks_) putAxles(BaseAssetCount,40,s,s.pitch,IsekaiHighridgeSiegeWheels::kRam,
					cityCarry_ ? "Mistbank.Ram.Axle" : "Highridge.Ram.Axle");
				put(3,3,Add(s.origin,{0,0,ramPlunger_}),s.yaw,{1,1,1},"Cloudbreak.Ram.Plunger",s.pitch);
			} else if (s.kind == Kind::ArcEngine) {
				const float tilt=!s.UsesCinderMarch() || IsekaiCastleMap::CinderCanFire(cinderDeployment_) ? 0.f : s.pitch;
				const bool defense=s.IsDefenseArc();
				put(4,defense ? 30 : 4,s.origin,s.yaw,{1,1,1},s.IsMistbankBattery() ? "Mistbank.DefenseBattery.Frame" :
					defense ? "Highridge.DefenseArc.Frame" : "Cloudbreak.Arc.Frame",tilt);
				if (rollingWorks_) putAxles(BaseAssetCount+1,defense ? 44 : 42,s,tilt,IsekaiHighridgeSiegeWheels::kCinder,
					s.IsMistbankBattery() ? "Mistbank.DefenseBattery.Axle" :
					defense ? "Highridge.DefenseArc.Axle" : cityCarry_ ? "Mistbank.Arc.Axle" : "Highridge.Arc.Axle");
				put(5,defense ? 31 : 5,Add(s.origin,{0,1.17f*std::cos(tilt),1.17f*std::sin(tilt)}),s.yaw,
					{1,1,1},s.IsMistbankBattery() ? "Mistbank.DefenseBattery.Arm" :
					defense ? "Highridge.DefenseArc.Arm" : "Cloudbreak.Arc.Arm",tilt-.60f*charge);
			} else {
				using namespace IsekaiCastleMap;
				const auto stand=Add(s.origin,{0,kBoltStandLift,0});
				Beam(render,s.origin,stand,kBoltBatteryHalf.x*2.f,kBoltBatteryHalf.z*2.f,
					{.36f,.33f,.28f,1.f},"Cloudbreak.Bolt.ParapetPlinth");
				put(6,6,stand,s.homeYaw,{1,1,1},"Cloudbreak.Bolt.Base");
				if (stagedMap_==IsekaiSiegeTestMaps::Map::City) {
					const auto muzzle=Launch(s);
					const auto* vital=s.winding ? world.GetCombatStats(s.operatorEntity) : nullptr;
					const bool ready=vital && vital->health>=s.healthAtStart &&
						CrewReady(world,s.operatorEntity,s,!Same(s.operatorEntity,player_));
					const auto view=IsekaiMistbankBoltPresentation::Read({muzzle.x,muzzle.y,muzzle.z},{s.yaw,s.pitch},
						fighting_,s.winding,ready,s.ammo,s.wait,kWindup);
					if (view) {
						const Point head{view->head.x,view->head.y,view->head.z};
						Beam(render,Add(stand,{0,1.12f,0}),head,.22f,.22f,{.37f,.26f,.15f,1.f},
							"Mistbank.Bolt.LaunchCollar",PrimitiveMeshKind::Cylinder);
						put(7,7,head,s.yaw,{1,1,1},"Cloudbreak.Bolt.Head",s.pitch);
						if (view->loadedBolt) SubmitLoadedMistbankBolt(render,*view->loadedBolt,s.yaw,s.pitch,Faction(s.side));
						continue;
					}
				}
				put(7,7,Add(stand,{0,1.15f,0}),s.yaw,{1,1,1},"Cloudbreak.Bolt.Head",s.pitch);
			}
		}
		for (std::size_t i=0; i<ladderDevices_.size(); ++i) {
			if (const auto* pose = world.GetTransform(ladderDevices_[i])) {
				if (Available(world,ladderDevices_[i])) SubmitLadder(render,i,pose->position,ladderWorks_[i].raise,
					pose->rotationEulerRadians.x,cityCarry_);
				else SubmitSpent(render,pose->position,0,3);
			}
		}
	}

	// The caller must detach motor riders before releasing this round. No game
	// fixture entity, campaign entity, or save state belongs to this container.
	const std::vector<EcsEntity>& OwnedFixtureRoots() const { return roots_; }
	const std::vector<EcsEntity>& OwnedProjectileRoots() const { return shots_; }
	bool HasMount() const { return world_!=nullptr; }

	void Close(EcsWorld& world) {
		if (world_ != &world) return;
		if (Owns(world)) {
			Stop(world);
			for (auto entity : roots_) if (world.IsAlive(entity)) world.DestroyEntity(entity);
		}
		registry_.Close(key_);
		roots_.clear();
		shots_.clear();
		for (auto& link : links_) link.reset();
		docks_ = plannedDocks_ = {};
		stations_ = {};
		ladderWorks_ = {};
		leaves_ = ladderDevices_ = {};
		assets_ = {};
		rollingWorks_=cityCarry_=false;
		crewApron_={};
		gate_ = masonry_ = player_ = {};
		epoch_ = 0;
		key_ = {};
		stagedMap_ = IsekaiSiegeTestMaps::Map::Original;
		roster_ = nullptr;
		world_ = nullptr;
		gateProgress_ = ramPlunger_ = 0.f;
		ramGripExtension_=0.f;
		ramMeters_=0.f; ramTowCrew_={}; ramMarchHold_=nullptr; ramBoundaryWitnessed_=false;
		cinderDeployment_=IsekaiCastleMap::CinderDeployment::OriginalPost;
		cinderMeters_=0.f;
		cinderTowCrew_={};
		cinderHold_=nullptr;
		gateOpening_ = {};
		gateBlockingWork_ = {};
		gateBlockingWorkWasInSweep_=false;
		gateVerifiedClosed_ = fighting_ = false;
		gateProbeFailure_ = nullptr;
		gateProbeOwner_ = 0;
	}

private:
	struct CrewPressure { EcsEntity actor{}; CrewPressureWindow window{}; };
	struct PendingLadderStep {
		LadderPhase phase;
		EcsEntity body;
		std::array<EcsEntity,2> crew;
		Point source;
		float pitch,sourceRaise;
		IsekaiCastleMap::WorkTrackPose next{};
		float raise=0.f;
	};
	struct LadderWork {
		LadderPhase phase = LadderPhase::Stowed;
		std::array<EcsEntity,2> crew{};
		std::array<Point,2> seat{};
		std::array<bool,2> holding{};
		std::array<CrewPressure,2> pressure{};
		std::array<IsekaiCastleMap::LadderApronRoute::RoutePlan,2> crewPaths{};
		Point start{};
		std::optional<PendingLadderStep> pending;
		IsekaiMistbankLadderCarry::Receipt carry;
		IsekaiLadderTransportGrip::AdvanceWitness transportArt;
		std::array<EcsEntity,2> transportCrew{};
		float raise = 0.f, elapsed = 0.f, reliefDelay = 0.f;
		unsigned atPost = 0;
		std::uint64_t witnessedMarchBlocker = 0;
		unsigned marchBlockerWitnesses = 0;
		LadderLaunchOrder launch{};
		bool waitingForRelief = false;
		const char* holdReason = nullptr;
		std::uint64_t blockerOwner = 0;
	};
	enum class RangedAimMode { Device, FieldPressure, FieldBolt };
	struct Station {
		Kind kind = Kind::Ram;
		Side side = Side::Attackers;
		Zone crewZone = Zone::Gate;
		EcsEntity body{}, crew{}, operatorEntity{}, target{}, dutyTarget{}, releaseArtOperator{};
		Point origin{},seat{},aim{};
		const IsekaiCastleMap::FixedStationSite* fixedSite=nullptr;
		std::optional<Point> crewGoal;
		IsekaiCastleMap::LadderApronRoute::RoutePlan crewPath{};
		CrewPressure pressure{};
		ManualStationOffer manualOffer{};
		IsekaiCastleMap::SiegeAimSpot aimSpot{}, dutySpot{};
		RangedAimMode aimMode=RangedAimMode::Device,dutyMode=RangedAimMode::Device;
		float homeYaw = 0, yaw = 0, pitch = 0, reach = 0, wait = 0, healthAtStart = 0, wheelRoll = 0;
		float dutyScan = 0.f, reliefDelay = 0.f;
		unsigned ammo = 0;
		bool winding = false, playerInterrupted = false;
		bool detached=false;
		float wreckY=0,restY=0,dropSpeed=0;
		bool UsesCinderMarch() const { return IsekaiCastleMap::UsesMobileCinder(kind==Kind::ArcEngine,side==Side::Attackers); }
		bool IsDefenseArc() const { return kind==Kind::ArcEngine && side==Side::Defenders; }
		bool IsMistbankBattery() const { return fixedSite==&IsekaiMistbankDefenseBattery::kSite; }
	};
	static constexpr float kWindup = .94f, kRecovery = 3.0f, kRamTip = IsekaiCastleMap::kRamStrikeOriginZ;
	static constexpr float kReliefPoll = .32f;
	static constexpr float kGateDepth = .20f, kGateHP = 76.f;
	static constexpr auto kLadderStagingZ = IsekaiCastleMap::kLadderStagingZ;
	static constexpr auto kLadderCarryCenterZ = IsekaiCastleMap::kLadderCarryCenterZ;
	static constexpr auto kLadderCarryHalfZ = IsekaiCastleMap::kLadderCarryHalfZ;
	static constexpr auto kLadderCarryHalfX = IsekaiCastleMap::kLadderCarryHalfX;
	static constexpr auto kLadderCarryHalfY = IsekaiCastleMap::kLadderCarryHalfY;
	static constexpr float kLadderRaiseTime = 2.60f;
	static constexpr float GateScaleX() { return IsekaiCastleMap::kGateWidth/3.6f; }
	static constexpr float GateScaleY() { return IsekaiCastleMap::kGateHeight/2.94f; }
	static bool Same(EcsEntity a, EcsEntity b) { return IsekaiCastleCounterworks::Detail::Same(a,b); }
	static bool Finite(Point p) { return IsekaiCastleCounterworks::Detail::Finite(p); }
	static Point Add(Point a, Point b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
	static Point Difference(Point a, Point b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
	static Point Scale(Point a, float v) { return {a.x*v,a.y*v,a.z*v}; }
	static float Dot(Point a, Point b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
	static float Length(Point p) { return std::sqrt(Dot(p,p)); }
	static bool SameOrder(Point a, Point b) { const auto d = Difference(a,b); return Dot(d,d) <= .0001f; }
	static Point At(float x, float y, float z) { const auto p = IsekaiCastleMap::ToWorld({x,y,z}); return {p.x,p.y,p.z}; }
	static IsekaiCastleMap::Point LocalWorkPoint(Point p) {
		return {p.x-IsekaiCastleMap::kWorldOriginX,p.y,p.z-IsekaiCastleMap::kWorldOriginZ};
	}
	bool RamDocked() const {
		const auto* route=IsekaiCastleMap::RamRouteFor(stagedMap_);
		return route && ramMeters_==route->Length();
	}
	float RamAdvance() const {
		const auto* route=IsekaiCastleMap::RamRouteFor(stagedMap_);
		return route ? ramMeters_/route->Length() : 0.f;
	}
	float CinderProgress() const {
		const auto* route=IsekaiCastleMap::CinderRouteFor(stagedMap_);
		return route ? cinderMeters_/route->Length() : 0.f;
	}
	static void PublishWorkPose(EcsWorld& world,EcsEntity body,const IsekaiCastleMap::WorkTrackPose& next) {
		if (auto* pose=world.GetTransform(body)) {
			pose->position={next.feet.x,next.feet.y,next.feet.z};
			pose->rotationEulerRadians.x=next.pitch;
			world.MarkTransformDirty(body);
		}
	}
	bool Owns(const EcsWorld& world) const { return world_ == &world && epoch_ == world.GetWorldLifetimeEpoch(); }
	EcsCombatFaction Faction(Side side) const { return side == playerSide_ ? EcsCombatFaction::Player : EcsCombatFaction::Enemy; }
	bool Available(const EcsWorld& world, EcsEntity entity) const {
		const auto state = registry_.Observe(world,key_,entity);
		return state && state->targetable;
	}
	bool GateLive(const EcsWorld& world) const {
		const auto* hp = world.GetDamageableWorld(gate_);
		const auto* collider = world.GetCollider(gate_);
		const auto* hurt = world.GetHurtbox(gate_);
		return GateVerifiedClosed() && hp && hp->siegeRound == key_.round && hp->faction == Faction(Side::Defenders) &&
			hp->siegeBarrier == IsekaiSiege::BarrierKind::Gate && hp->enabled && !hp->destroyed && hp->durability > 0.f &&
			collider && collider->enabled && hurt && hurt->enabled;
	}
	bool SignedMasonry(const EcsWorld& world, EcsEntity entity) const {
		const auto* hp = world.GetDamageableWorld(entity);
		const auto* collider = world.GetCollider(entity);
		const auto* hurt = world.GetHurtbox(entity);
		return entity.IsValid() && world.IsAlive(entity) && !world.GetDoor(entity) && !world.GetCombatStats(entity) &&
			hp && hp->siegeRound == key_.round && hp->faction == Faction(Side::Defenders) &&
			hp->siegeBarrier == IsekaiSiege::BarrierKind::Wall && !hp->openDoorOnDestroyed && hp->enabled && !hp->destroyed &&
			hp->siegeWardCharge == 0u && std::isfinite(hp->durability) && hp->durability > 0.f &&
			collider && collider->enabled && !collider->isTrigger && collider->role == PhysicsColliderRole::Wall &&
			hurt && hurt->enabled;
	}
	bool LiveTarget(const EcsWorld& world, EcsEntity entity) const {
		if (!entity.IsValid()) return false;
		if (Same(entity,gate_)) return GateLive(world);
		if (Same(entity,masonry_)) return SignedMasonry(world,entity);
		return Available(world,entity);
	}
	EcsEntity Box(EcsWorld& world, const char* name, Point at, Point center, Point half, bool enabled = true) {
		const auto entity = world.CreateEntity(name);
		if (!world.IsAlive(entity)) return {};
		roots_.push_back(entity);
		EcsTransformComponent pose{}; pose.position = at;
		world.AddTransform(entity,pose);
		EcsColliderComponent body{}; body.shape = EcsColliderShape::Box; body.role = PhysicsColliderRole::Wall;
		body.center = center; body.halfExtents = half; body.enabled = enabled;
		world.AddCollider(entity,body);
		return entity;
	}
	bool CreateGate(EcsWorld& world) {
		using namespace IsekaiCastleMap;
		const Point origin = At(kGateX,kCourtY,kFrontZ);
		const Point center{0,kGateHeight*.5f,0}, half{kGateWidth*.5f,kGateHeight*.5f,kGateDepth};
		gate_ = Box(world,"Cloudbreak.Gate.Closed",origin,center,half);
		if (!gate_.IsValid()) return false;
		EcsHurtboxComponent hurt{}; hurt.localCenter = center; hurt.halfExtents = half;
		world.AddHurtbox(gate_,hurt);
		EcsDamageableWorldComponent hp{};
		hp.faction = Faction(Side::Defenders); hp.maxDurability = hp.durability = kGateHP;
		hp.siegeRound = key_.round; hp.siegeBarrier = IsekaiSiege::BarrierKind::Gate; hp.openDoorOnDestroyed = true;
		world.AddDamageableWorld(gate_,hp);
		EcsDoorComponent door{}; door.debugLabel = "Cloudbreak Gate"; door.closedPosition = origin;
		door.openOffset = {}; door.speed = 1.9f; door.initialized = true;
		world.AddDoor(gate_,door);
		for (unsigned i=0; i<leaves_.size(); ++i) {
			const float sign = i ? 1.f : -1.f;
			leaves_[i] = Box(world,i ? "Cloudbreak.Gate.RightHinge" : "Cloudbreak.Gate.LeftHinge",
				At(kGateX+sign*half.x,kCourtY,kFrontZ),{-sign*half.x*.5f,center.y,0},
				{half.x*.5f,half.y,half.z},false);
			if (!leaves_[i].IsValid()) return false;
		}
		return true;
	}
	bool CreateWorks(EcsWorld& world, const BattleRoster& roster) {
		using namespace IsekaiCastleMap;
		auto station = [&](unsigned i, Kind kind, Side side, const char* label, Point at, Point seat,
			Point center, Point half, float yaw, unsigned ammo, float reach, Zone from, unsigned slotIndex) {
			auto& s = stations_[i];
			s.kind = kind; s.side = side; s.crewZone=from; s.origin = at; s.seat = seat; s.yaw = s.homeYaw = yaw;
			s.ammo = ammo; s.reach = reach;
			for (std::size_t j=0; j<roster.Slots().size(); ++j) {
				const auto& slot = roster.Slots()[j];
				if (!slot.player && slot.role == Role::EngineCrew && slot.side == side && slot.zone == from &&
					slot.formationIndex == slotIndex) { s.crew = roster.Actors()[j]; break; }
			}
			if (!world.GetSimpleEnemyAi(s.crew)) return false;
			s.body = Box(world,label,at,center,half);
			return s.body.IsValid() && registry_.Register(world,key_,{s.body,side,kind,kind == Kind::Ram ? 58.f : 56.f});
		};
		const auto at = [](IsekaiCastleMap::Point p) { return At(p.x,p.y,p.z); };
		const auto local = [](IsekaiCastleMap::Point p) { return Point{p.x,p.y,p.z}; };
		const auto* ramRoute=RamRouteFor(stagedMap_);
		if (!ramRoute) return false;
		auto ramCamp=ramRoute->Pose(0.f);
		const auto ramAt=at(ramCamp.feet);
		const auto fixedStation=[&](unsigned i,Kind kind,Side side,const char* label,
			const FixedStationSite& site,float yaw,float reach,unsigned slot) {
			stations_[i].fixedSite=&site;
			return station(i,kind,side,label,at(site.body.origin),at(site.operatorFeet),
				local(site.body.offset),local(site.body.half),yaw,5,reach,Zone::Gate,slot);
		};
		ramCamp.feet={ramAt.x,ramAt.y,ramAt.z};
		if (!station(0,Kind::Ram,Side::Attackers,"Cloudbreak.Ram",ramAt,
			at(ramRoute->TowSeat(0.f,kRamMarchCrewOffsetZ)),local(kGateRam.offset),local(kGateRam.half),0,0,0,Zone::Gate,kRamCrewSlot)) return false;
		ramMarchHold_="ram_waiting_for_crew";
		if (const auto* route=CinderRouteFor(stagedMap_)) {
			auto camp=route->Pose(0.f);
			if (!station(1,Kind::ArcEngine,Side::Attackers,"Cloudbreak.Arc",at(camp.feet),at(route->TowSeat(0.f,kCinderTowOffsetZ)),
				local(kGateArc.offset),local(kGateArc.half),0,5,42,Zone::Gate,kArcCrewSlot)) return false;
			camp.feet=ToWorld(camp.feet);
			PublishWorkPose(world,stations_[1].body,camp);
			stations_[1].pitch=camp.pitch;
			cinderDeployment_=CinderDeployment::March;
			cinderHold_="cinder_waiting_for_crew";
		} else if (!fixedStation(1,Kind::ArcEngine,Side::Attackers,"Cloudbreak.Arc",kFixedCinderSite,0,42,kArcCrewSlot)) return false;
		if (!fixedStation(2,Kind::BoltEngine,Side::Defenders,"Cloudbreak.Bolt",kFixedBoltSite,DirectX::XM_PI,40,3)) return false;
		if (const auto* site=IsekaiMistbankDefenseBattery::Site(IsekaiSiegeTestMaps::Selected())) {
			stations_[3].fixedSite=site;
			const auto* label=stations_[3].IsMistbankBattery() ? "Mistbank.DefenseBattery.Arc" : "Highridge.DefenseArc";
			if (!station(3,Kind::ArcEngine,Side::Defenders,label,at(site->body.origin),at(site->operatorFeet),
				local(site->body.offset),local(site->body.half),DirectX::XM_PI,5,kDefenseArcReach,Zone::West,0)) return false;
		}
		// Keep the ram's authored release just outside its own body's forward
		// edge. Native structural damage still owns all impact, guard and door rules.
		const auto& ram = stations_[0];
		PublishWorkPose(world,ram.body,ramCamp);
		stations_[0].pitch=ramCamp.pitch;
		EcsSiegeEngineComponent operation{};
		operation.round = key_.round; operation.tool = IsekaiSiege::SiegeTool::Ram;
		operation.operatorEntity = ram.crew; operation.impactPower = 19;
		operation.localContactOrigin = {0,1.05f,kRamTip};
		operation.target = gate_; operation.targetLocalContact = {2.10f,1.05f,kRamStrikeGatePointZ};
		operation.maxContactDistanceMeters = kRamStrikeReach; operation.operatorReachMeters = 2.70f;
		operation.operatorStationOffset = {0,0,kRamCrewOffsetZ}; operation.operatorStationRadius = .70f;
		operation.windupSeconds = .82f; operation.recoverySeconds = 1.07f;
		if (!world.RegisterSiegeEngine(ram.body,operation)) return false;
		for (unsigned i=0; i<ladderDevices_.size(); ++i) {
			const float x = kClimbingRoutes[i].foot.x;
			auto& work = ladderWorks_[i];
			auto camp=MarchPose(x,kLadderStagingZ,kLadderTrack);
			if (!camp) return false;
			work.start = at(camp->feet);
			camp->feet={work.start.x,work.start.y,work.start.z};
			const Zone zone = i ? Zone::East : Zone::West;
			// Soldier lanes are centered 1 m farther outward than their
			// respective ladder. Select by actual left/right approach: the
			// old inner pair forced one operator across an occupied spawn row.
			const auto& postSlots=kLadderCrewSlots[i];
			for (std::size_t j=0; j<roster.Slots().size(); ++j) {
				const auto& slot = roster.Slots()[j];
				if (slot.player || slot.side != Side::Attackers || slot.role != Role::EngineCrew || slot.zone != zone) continue;
				for (std::size_t side=0; side<postSlots.size(); ++side)
					if (slot.formationIndex == postSlots[side]) work.crew[side] = roster.Actors()[j];
			}
			// Prepare intentionally parks these brains. The live crew query
			// requires enabled AI only after the roster's physics admission.
			if (Same(work.crew[0],work.crew[1]) ||
				!AssignedLadderCrew(world,work.crew[0],LadderCrewPhase::Staging) ||
				!AssignedLadderCrew(world,work.crew[1],LadderCrewPhase::Staging)) {
				std::fprintf(stderr,"[CloudbreakWorks] stage_failed=ladder_crew_binding lane=%u visit=%llu\n",i,
					static_cast<unsigned long long>(key_.session));
				return false;
			}
			auto& body = ladderDevices_[i];
			body = Box(world,i ? "Cloudbreak.Ladder.East" : "Cloudbreak.Ladder.West",work.start,
				{0,kLadderCarryHalfY,kLadderCarryCenterZ},{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ});
			if (!body.IsValid() || !registry_.Register(world,key_,{body,Side::Attackers,Kind::ClimbingGear,46.f})) return false;
			PublishWorkPose(world,body,*camp);
		}
		return true;
	}

	bool CrewAlive(const EcsWorld& world, EcsEntity actor, Side side) const {
		const auto* stats = world.GetCombatStats(actor);
		return IsSide(side) && world.IsCharacterDeployed(actor) && stats && stats->alive &&
			std::isfinite(stats->health) && stats->health > 0.f && stats->faction == Faction(side);
	}
	static void YieldToCrewCombat(EcsWorld& world,EcsEntity actor) {
		if (auto* ai=world.GetSimpleEnemyAi(actor)) ai->localStationActive=false;
	}
	bool UpdateCrewPressure(CrewPressure& pressure,EcsWorld& world,const PhysicsWorld& physics,
		const BattleRoster& roster,EcsEntity actor,Side side,float dt) const {
		if (!Same(pressure.actor,actor)) pressure={actor,{}};
		const auto* ai=world.GetSimpleEnemyAi(actor);
		if (!ai || !ai->enabled || !CrewAlive(world,actor,side)) { pressure={}; return false; }
		const Side hostile=side==Side::Attackers ? Side::Defenders : Side::Attackers;
		const bool wasActive=pressure.window.Active();
		const auto active=pressure.window.Tick(dt,[&] {
			const auto* support=world.GetGrounding(actor);
			const auto* pose=world.GetTransform(actor);
			if (!support || !support->grounded || !pose) return false;
			const std::size_t first=hostile==Side::Attackers ? 0 : kAttackerCount;
			const std::size_t last=hostile==Side::Attackers ? kAttackerCount : kRosterSize;
			for (std::size_t i=first;i<last;++i) {
				const auto target=roster.Actors()[i];
				const auto* enemyPose=world.GetTransform(target);
				if (!enemyPose) continue;
				const auto d=Difference(enemyPose->position,pose->position);
				if (!InCrewThreatRange(d.x,d.y,d.z) || !CrewAlive(world,target,hostile)) continue;
				const auto* enemySupport=world.GetGrounding(target);
				if (!enemySupport || !enemySupport->grounded || !ai->meleeDefenseTargetLimit.AllowsFrom(pose->position.x,
					pose->position.y,pose->position.z,enemyPose->position.x,enemyPose->position.y,enemyPose->position.z)) continue;
				if (CombatWorldObstruction::Query(&physics,actor.id,target.id,Add(pose->position,{0,1.05f,0}),
					Add(enemyPose->position,{0,1.05f,0})).AllowsDamage()) return true;
			}
			return false;
		});
		if (active && !wasActive)
			if (auto* refresh=world.GetSimpleEnemyAi(actor)) refresh->targetRefreshTimer=0.f;
		return active;
	}
	// Waiting for relief or a target is not a permanent end to engineering work.
	bool StationHasWork(const EcsWorld& world,const Station& s) const {
		return Available(world,s.body) && (s.kind==Kind::Ram ? GateLive(world) : s.ammo!=0 || s.winding);
	}
	bool LadderHasWork(const EcsWorld& world,std::size_t lane) const {
		return HasLadderGear(world,lane) && CarryRouteReady(lane) && ladderWorks_[lane].phase!=LadderPhase::Open;
	}
	bool CarryRouteReady(std::size_t lane) const {
		return !cityCarry_ || ladderWorks_[lane].carry.state==IsekaiMistbankLadderCarry::State::Ready;
	}
	bool ReservedByWorks(const EcsWorld& world, EcsEntity actor) const {
		for (const auto& s:stations_)
			if (Same(s.crew,actor) && StationHasWork(world,s)) return true;
		for (std::size_t lane=0; lane<ladderWorks_.size(); ++lane) {
			const auto& work=ladderWorks_[lane];
			if (!LadderHasWork(world,lane)) continue;
			for (const auto crew:work.crew) if (Same(crew,actor)) return true;
		}
		return false;
	}
	bool IsLivingStationRelief(const EcsWorld& world,EcsEntity actor,const Slot& slot,Side side,Zone zone) const {
		if (!IsLocalRelief(slot,side,zone) || !CrewAlive(world,actor,side)) return false;
		const auto* pose=world.GetTransform(actor);
		const auto* ai=world.GetSimpleEnemyAi(actor);
		return pose && Finite(pose->position) && ai && ai->enabled;
	}
	AttackWorkCapacity ReadAttackCapacity(const EcsWorld& world,const BattleRoster& roster) const {
		const auto& ram=stations_[0];
		const auto& arc=stations_[1];
		const auto nativeRam=world.ObserveSiegeEngine(ram.body);
		const bool signedLiveRam=StationHasWork(world,ram) && nativeRam &&
			nativeRam->tool==IsekaiSiege::SiegeTool::Ram && nativeRam->targetLive;
		const bool arcHasWork=StationHasWork(world,arc);
		const bool ramAssigned=signedLiveRam && CrewAlive(world,ram.crew,Side::Attackers);
		const bool arcAssigned=arcHasWork && CrewAlive(world,arc.crew,Side::Attackers);
		bool hasRelief=false;
		if ((signedLiveRam && !ramAssigned) || (arcHasWork && !arcAssigned)) {
			for (std::size_t i=0;i<kAttackerCount;++i) {
				// Fighting, being airborne, or working at another machine can
				// delay relief. They are not proof this roster is exhausted.
				if (IsLivingStationRelief(world,roster.Actors()[i],roster.Slots()[i],Side::Attackers,Zone::Gate)) {
					hasRelief=true;
					break;
				}
			}
		}
		return ReadAttackWorkCapacity({signedLiveRam,ramAssigned || hasRelief,arcHasWork,arcAssigned || hasRelief,
			playerSide_==Side::Attackers && CrewAlive(world,player_,Side::Attackers),
			IsekaiCastleMap::CinderCanFire(cinderDeployment_),
			IsekaiCastleMap::CinderRouteFor(stagedMap_)!=nullptr});
	}
	bool UsesExpandedCrewApron() const { return rollingWorks_ || cityCarry_; }
	bool UsesMistbankBoltRoute(const Station& station) const {
		return IsekaiMistbankBoltRelief::UsesRoute(cityCarry_ ? IsekaiSiegeTestMaps::Map::City :
			IsekaiSiegeTestMaps::Map::Original,station.kind==Kind::BoltEngine);
	}
	bool UsesRoutedDefensePost(const Station& station) const {
		return station.IsDefenseArc() || UsesMistbankBoltRoute(station);
	}
	bool UsesCrewApron(const Station& station) const {
		return station.side==Side::Attackers && UsesExpandedCrewApron();
	}
	void RefreshCrewApron(const EcsWorld& world) {
		IsekaiCastleMap::LadderApronRoute::Obstacles solids{};
		for (std::size_t lane=0;lane<ladderDevices_.size();++lane) solids[lane]=TrackedObstructionHull(world,ladderDevices_[lane]);
		solids[2]=TrackedObstructionHull(world,AttackerWork());
		solids[3]=TrackedObstructionHull(world,Ram());
		IsekaiCastleMap::AppendFieldScreens(solids,cityCarry_ ? IsekaiSiegeTestMaps::Map::City : IsekaiSiegeTestMaps::Map::Castle);
		crewApron_.UpdateObstacles(solids);
	}
	EcsEntity FindRelief(const EcsWorld& world, const BattleRoster& roster,const Station& station) {
		const auto available=[&](std::size_t i) -> const EcsTransformComponent* {
			const auto actor=roster.Actors()[i];
			if (!IsLivingStationRelief(world,actor,roster.Slots()[i],station.side,station.crewZone) ||
				!ActorAtWork(world,actor,station.side) || ReservedByWorks(world,actor)) return nullptr;
			return world.GetTransform(actor);
		};
		if (UsesCrewApron(station)) {
			const auto index=PickApronRelief(crewApron_,LocalWorkPoint(station.seat),kAttackerCount,[&](std::size_t i)
				-> std::optional<IsekaiCastleMap::Point> {
				if (const auto* pose=available(i)) return LocalWorkPoint(pose->position);
				return std::nullopt;
			});
			return index<kAttackerCount ? roster.Actors()[index] : EcsEntity{};
		}
		EcsEntity best{};
		float distance = (std::numeric_limits<float>::infinity)();
		for (std::size_t i=0; i<roster.Slots().size(); ++i) {
			const auto* pose=available(i);
			if (!pose) continue;
			const auto offset=Difference(pose->position,station.seat);
			const auto score=ReliefDistanceSq(offset.x,offset.y,offset.z);
			if (score < distance) { best=roster.Actors()[i]; distance=score; }
		}
		return best;
	}
	void EnsureStationCrew(EcsWorld& world, const BattleRoster& roster, Station& s) {
		if (CrewAlive(world,s.crew,s.side) || s.reliefDelay > 0.f) return;
		s.reliefDelay=kReliefPoll;
		ReleaseCrewOrder(world,s);
		const auto next=FindRelief(world,roster,s);
		if (!next.IsValid() || (s.kind == Kind::Ram &&
			!world.ReassignDeployedRamOperator(s.body,key_.round,s.crew,next))) return;
		s.crew=next;
	}
	IsekaiHighridgeBatteryRelief::Approach ReadDefenseBatteryRoute(const EcsWorld& world,const PhysicsWorld& physics,
		const IsekaiCastleMap::Geometry& geometry,const Station& station,EcsEntity actor,
		const IsekaiHighridgePerimeter::Course& course,EcsEntity intactCap) const {
		const auto* pose=world.GetTransform(actor);
		const auto* ground=world.GetGrounding(actor);
		if (!pose || !Finite(pose->position) || !ground || !ground->grounded || world.TraversalLandingPending(actor)) return {};
		PhysicsRaycastRequest ray{};
		ray.origin=Add(pose->position,{0,.16f,0});
		ray.direction={0.f,-1.f,0.f}; ray.maxDistance=.30f;
		ray.filter.includeTriggers=ray.filter.includeCharacters=false;
		const auto hit=physics.Raycast(ray);
		if (!hit.hit || hit.role!=PhysicsColliderRole::Ground) return {};
		const bool isCap=intactCap.IsValid() && hit.ownerKey==intactCap.id;
		const bool sceneGround=geometry.OwnsGround(world,hit.ownerKey);
		if (sceneGround && !hit.debugName && !isCap) return {};
		const bool ownedGround=isCap || sceneGround || hit.ownerKey==IsekaiCastleMap::kTerrainOwner;
		if (UsesMistbankBoltRoute(station)) {
			const bool onWall=isCap || (sceneGround && hit.debugName && IsekaiMistbankDefenseBattery::NamedDeck(hit.debugName));
			const bool operatingDeck=sceneGround && hit.debugName && station.fixedSite && station.fixedSite->deckName &&
				std::strcmp(hit.debugName,station.fixedSite->deckName)==0;
			return IsekaiMistbankBoltRelief::Plan(IsekaiMistbankRampart::Course(!intactCap.IsValid()),
				LocalWorkPoint(pose->position),{true,true,ownedGround,pose->position.y,hit.position.y,hit.normal.y},
				onWall,operatingDeck);
		}
		const bool onWall=isCap || (sceneGround && hit.debugName && (station.IsMistbankBattery() ?
			IsekaiMistbankDefenseBattery::NamedDeck(hit.debugName) : IsekaiHighridgeBatteryRelief::NamedWallWalk(hit.debugName)));
		if (station.IsMistbankBattery())
			return IsekaiMistbankDefenseBattery::Plan(IsekaiMistbankRampart::Course(!intactCap.IsValid()),
				LocalWorkPoint(pose->position),{hit.hit,true,ownedGround,pose->position.y,hit.position.y,hit.normal.y},onWall);
		return IsekaiHighridgeBatteryRelief::Plan(course,LocalWorkPoint(pose->position),
			{hit.hit,true,ownedGround,pose->position.y,hit.position.y,hit.normal.y},onWall);
	}
	IsekaiHighridgeBatteryRelief::Approach FindDefenseBatteryRelief(const EcsWorld& world,const PhysicsWorld& physics,
		const BattleRoster& roster,const IsekaiCastleMap::Geometry& geometry,Station& station,
		const IsekaiHighridgePerimeter::Course& course,EcsEntity intactCap) const {
		if (station.reliefDelay>0.f) return {};
		station.reliefDelay=kReliefPoll;
		IsekaiHighridgeBatteryRelief::Approach best{};
		EcsEntity chosen{};
		for (std::size_t i=kAttackerCount;i<roster.Slots().size();++i) {
			const auto actor=roster.Actors()[i];
			if (!IsLivingStationRelief(world,actor,roster.Slots()[i],station.side,station.crewZone) ||
				!ActorAtWork(world,actor,station.side) || ReservedByWorks(world,actor)) continue;
			const auto path=ReadDefenseBatteryRoute(world,physics,geometry,station,actor,course,intactCap);
			if (path.connection==IsekaiHighridgeBatteryRelief::Connection::Connected && (!chosen.IsValid() || path.meters<best.meters)) {
				chosen=actor;
				best=path;
			}
		}
		station.crew=chosen;
		return best;
	}
	LadderReliefState RelieveLadderCrew(EcsWorld& world, const BattleRoster& roster, std::size_t lane, Point feet) {
		auto& work=ladderWorks_[lane];
		const auto zone=lane ? Zone::East : Zone::West;
		const std::array seats{LadderCrewSeat(feet,0),LadderCrewSeat(feet,1)};
		const std::array keep{LadderCrewAvailable(world,work.crew[0]),LadderCrewAvailable(world,work.crew[1])};
		std::array<LadderReliefCandidate,kAttackerCount> candidates{};
		std::array<std::optional<IsekaiCastleMap::Point>,kAttackerCount> starts{};
		std::array<EcsEntity,kAttackerCount> owners{};
		std::size_t count=0;
		for (std::size_t i=0; i<kAttackerCount; ++i) {
			if (!IsLocalRelief(roster.Slots()[i],Side::Attackers,zone)) continue;
			const auto actor=roster.Actors()[i];
			const auto* ai=world.GetSimpleEnemyAi(actor);
			if (!ai || !ai->enabled || !CrewAlive(world,actor,Side::Attackers)) continue;
			const auto index=count++;
			owners[index]=actor;
			auto& candidate=candidates[index];
			candidate.eligible=true;
			if (keep[0] && Same(work.crew[0],actor)) { candidate.seatCost[0]=0.f; continue; }
			if (keep[1] && Same(work.crew[1],actor)) { candidate.seatCost[1]=0.f; continue; }
			if (ReservedByWorks(world,actor) || !ActorAtWork(world,actor,Side::Attackers)) continue;
			const auto* pose=world.GetTransform(actor);
			if (UsesExpandedCrewApron()) starts[index]=LocalWorkPoint(pose->position);
			for (std::size_t seat=0; seat<seats.size(); ++seat) {
				if (keep[seat]) continue;
				const auto d=Difference(pose->position,seats[seat]);
				candidate.seatCost[seat]=ReliefDistanceSq(d.x,d.y,d.z);
			}
		}
		const auto plan=UsesExpandedCrewApron() ?
			PlanApronLadderRelief(crewApron_,{LocalWorkPoint(seats[0]),LocalWorkPoint(seats[1])},candidates,starts,count) :
			PlanLadderRelief(candidates,count);
		if (plan.state==LadderReliefState::Assigned) {
			work.crew={owners[plan.seats[0]],owners[plan.seats[1]]};
			work.crewPaths={};
		}
		return plan.state;
	}
	bool ActorAtWork(const EcsWorld& world, EcsEntity actor, Side side) const {
		if (!CrewAlive(world,actor,side)) return false;
		const auto* stats = world.GetCombatStats(actor);
		const auto* pose = world.GetTransform(actor);
		const auto* support = world.GetGrounding(actor);
		const auto* action = world.GetCombatActionState(actor);
		return std::isfinite(stats->hitStunRemaining) && stats->hitStunRemaining <= 0.f && pose && Finite(pose->position) &&
			support && support->grounded && !world.TraversalLandingPending(actor) &&
			(!action || (action->current == EcsCombatActionId::None &&
				action->queued == EcsCombatActionId::None && action->moveLockRemaining <= 0.f));
	}
	bool AssignedLadderCrew(const EcsWorld& world,EcsEntity actor,LadderCrewPhase phase) const {
		const auto* ai=world.GetSimpleEnemyAi(actor);
		return AssignedLadderCarrier(phase,CrewAlive(world,actor,Side::Attackers),ai!=nullptr,ai && ai->enabled);
	}
	bool LadderCrewAvailable(const EcsWorld& world,EcsEntity actor) const {
		return UsesExpandedCrewApron() ? AssignedLadderCrew(world,actor,LadderCrewPhase::Fighting) :
			CrewAlive(world,actor,Side::Attackers);
	}
	bool LivingCrew(const EcsWorld& world, const LadderWork& work) const {
		return !Same(work.crew[0],work.crew[1]) && LadderCrewAvailable(world,work.crew[0]) &&
			LadderCrewAvailable(world,work.crew[1]);
	}
	static void ReleaseLadderCrew(EcsWorld& world, LadderWork& work) {
		work.crewPaths={};
		for (std::size_t i=0; i<work.crew.size(); ++i) {
			if (!work.holding[i]) continue;
			if (auto* ai = world.GetSimpleEnemyAi(work.crew[i]); ai && SameOrder(ai->localStation,work.seat[i]))
				ai->localStationActive = false;
			work.holding[i] = false;
		}
	}
	static Point LadderCrewSeat(Point feet, std::size_t i) {
		using namespace IsekaiCastleMap;
		const float x=feet.x+(i ? kLadderCrewX : -kLadderCrewX), z=feet.z+kLadderCrewZ;
		return {x,SampleTerrainTriangle(x-kWorldOriginX,z-kWorldOriginZ),z};
	}
	bool CrewAtLadderPost(const EcsWorld& world, const LadderWork& work, std::size_t i, Point feet) const {
		const auto actor=work.crew[i];
		if (work.pressure[i].window.Active() || !ActorAtWork(world,actor,Side::Attackers)) return false;
		const auto d=Difference(world.GetTransform(actor)->position,LadderCrewSeat(feet,i));
		return std::fabs(d.y) <= .32f && Dot(d,d) <= .55f*.55f;
	}
	unsigned PlaceLadderCrew(EcsWorld& world, LadderWork& work, Point feet) {
		using namespace IsekaiCastleMap;
		constexpr float pad=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kGateApproachSkin;
		const auto footprint=WorkFootprint({feet.x,feet.y,feet.z},{0,kLadderCarryHalfY,kLadderCarryCenterZ},
			{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ});
		unsigned present = 0;
		for (std::size_t i=0; i<work.crew.size(); ++i) {
			const auto actor = work.crew[i];
			auto* ai = world.GetSimpleEnemyAi(actor);
			const auto* pose = world.GetTransform(actor);
			if (!ai || !pose || !Finite(pose->position)) continue;
			if (work.pressure[i].window.Active()) {
				work.holding[i]=false;
				YieldToCrewCombat(world,actor);
				continue;
			}
			const Point p = LadderCrewSeat(feet,i);
			const auto& v=pose->position;
			std::optional<IsekaiCastleMap::Point> step;
			if (UsesExpandedCrewApron()) {
				// This is a walking order only. Keep the exact native ground/
				// pose test before counting either carrier for a ladder step.
				if (ActorAtWork(world,actor,Side::Attackers)) {
					auto next=crewApron_.Next(LocalWorkPoint(v),LocalWorkPoint(p),&work.crewPaths[i]);
					if (next) {
						next->y=SampleTerrainTriangle(next->x,next->z);
						step=ToWorld(*next);
					}
				}
			} else step=ApproachWorkSeat({v.x,v.y,v.z},{p.x,p.y,p.z},footprint,pad);
			if (!step) {
				if (work.holding[i] && SameOrder(ai->localStation,work.seat[i])) ai->localStationActive=false;
				work.holding[i]=false;
				continue;
			}
			work.seat[i] = {step->x,step->y,step->z};
			work.holding[i] = true;
			ai->SetLocalStationTarget(work.seat[i],UsesExpandedCrewApron() ? IsekaiLocalStationArrival::Mode::FinalAlignment :
				IsekaiLocalStationArrival::Mode::Standard);
			ai->localStationActive = true;
			if (CrewAtLadderPost(world,work,i,feet)) ++present;
		}
		return present;
	}
	static PhysicsQueryFilter LadderSweepFilter(EcsEntity device, bool characters = true) {
		PhysicsQueryFilter filter{};
		filter.ignoreOwnerKey = device.id;
		filter.includeTriggers = false;
		filter.includeCharacters = characters;
		return filter;
	}
	static bool LadderTerrainSupport(PhysicsWorld& physics, EcsEntity device, Point feet) {
		const auto hit=ReadWorkTerrainContact(physics,device,feet);
		return IsekaiCastleMap::CheckWorkGround(feet.y,hit)==IsekaiCastleMap::WorkGroundFault::Clear;
	}
	static IsekaiCastleMap::WorkGroundObservation ReadWorkTerrainContact(PhysicsWorld& physics,EcsEntity device,Point feet) {
		PhysicsRaycastRequest request{};
		request.origin = Add(feet,{0,.24f,0});
		request.direction = {0,-1,0}; request.maxDistance = .56f;
		request.filter = LadderSweepFilter(device,false);
		const auto hit = physics.Raycast(request);
		return {hit.hit,hit.role==PhysicsColliderRole::Ground,hit.ownerKey,hit.position.y,hit.normal.y};
	}
	static bool LadderDeckSupport(PhysicsWorld& physics, EcsEntity device, Point feet, bool raised) {
		if (raised) return LadderTerrainSupport(physics,device,feet);
		return WorkTrackSupport(physics,device,feet,IsekaiCastleMap::kLadderTrack);
	}
	struct WorkSupportMiss {
		IsekaiCastleMap::WorkGroundFault fault=IsekaiCastleMap::WorkGroundFault::Clear;
		Point at{};
		std::uint64_t owner=0;
		float y=0.f,normalY=0.f;
	};
	static bool WorkTrackSupport(PhysicsWorld& physics,EcsEntity device,Point feet,IsekaiCastleMap::WorkTrack track,
		WorkSupportMiss* miss=nullptr) {
		using namespace IsekaiCastleMap;
		const IsekaiCastleMap::Point at{feet.x-kWorldOriginX,feet.y,feet.z-kWorldOriginZ};
		const auto expected=MarchPose(at.x,at.z,track);
		if (!expected || !std::isfinite(feet.y) || std::fabs(expected->feet.y-feet.y)>.022f) {
			if (miss) *miss={WorkGroundFault::Invalid,feet};
			return false;
		}
		for (auto site:WorkTrackGroundSites(at,track)) {
			// Keep the local height sample on the same grid as its published ray.
			site=ToWorld(site);
			site.y=SampleTerrainTriangle(site.x-kWorldOriginX,site.z-kWorldOriginZ);
			const auto ground=ReadWorkTerrainContact(physics,device,{site.x,site.y,site.z});
			const auto fault=CheckWorkGround(site.y,ground);
			if (fault==WorkGroundFault::Clear) continue;
			if (miss) *miss={fault,{site.x,site.y,site.z},ground.owner,ground.y,ground.normalY};
			return false;
		}
		return true;
	}
	static bool OwnsWorkBody(const EcsWorld& world,PhysicsWorld& physics,EcsEntity device) {
		const auto* pose = world.GetTransform(device);
		const auto* solid = world.GetCollider(device);
		if (!pose || !solid || !solid->enabled || solid->isTrigger || !Finite(pose->position)) return false;
		PhysicsRaycastRequest request{};
		const auto map=[](Point p) { return IsekaiCastleMap::Point{p.x,p.y,p.z}; };
		const auto b=IsekaiCastleMap::MarchHull(map(pose->position),pose->rotationEulerRadians.x,map(solid->center),map(solid->halfExtents));
		request.origin = {(b.lower.x+b.upper.x)*.5f,b.upper.y+.17f,(b.lower.z+b.upper.z)*.5f};
		request.direction = {0,-1,0}; request.maxDistance = b.upper.y-b.lower.y+.22f;
		request.filter.includeTriggers = request.filter.includeCharacters = false;
		const auto native = physics.Raycast(request);
		return native.hit && native.ownerKey == device.id && native.role == solid->role && native.normal.y >= .82f;
	}
	static bool OwnsMarchSurface(const EcsWorld& world,PhysicsWorld& physics,EcsEntity device,IsekaiCastleMap::WorkTrack track) {
		const auto* pose=world.GetTransform(device);
		return pose && WorkTrackSupport(physics,device,pose->position,track) && OwnsWorkBody(world,physics,device);
	}
	bool OwnsLadderSurface(const EcsWorld& world, PhysicsWorld& physics, std::size_t lane) const {
		const auto device=ladderDevices_[lane];
		const auto* pose=world.GetTransform(device);
		return pose && LadderDeckSupport(physics,device,pose->position,ladderWorks_[lane].raise>=1.f) && OwnsWorkBody(world,physics,device);
	}
	static Point LadderTipDelta(std::size_t lane, float raised) {
		const auto d=IsekaiCastleMap::LadderArtTipDelta(static_cast<unsigned>(lane),raised);
		return {d.x,d.y,d.z};
	}
	static std::uint64_t SweepLadder(PhysicsWorld& physics, EcsEntity device, Point start, Point delta, float radius, float height) {
		const auto result = physics.SweepCapsule(start,radius,height,delta,LadderSweepFilter(device),.031f);
		if (!result.hit && !result.startPenetrating) return 0;
		return result.ownerKey ? result.ownerKey : (std::numeric_limits<std::uint64_t>::max)();
	}
	static PhysicsSweepHit ReadMovingWorkContact(PhysicsWorld& physics,EcsEntity device,
		const IsekaiCastleMap::Bounds& a,const IsekaiCastleMap::Bounds& b,bool includeCharacters=true,
		bool staticRoute=false) {
		const auto center=[](const IsekaiCastleMap::Bounds& box) {
			return Point{(box.lower.x+box.upper.x)*.5f,(box.lower.y+box.upper.y)*.5f,(box.lower.z+box.upper.z)*.5f};
		};
		PhysicsSweepRequest request{};
		request.shape = PhysicsShapeType::Box;
		request.origin=center(a); request.target=center(b);
		request.direction = Difference(request.target,request.origin);
		request.maxDistance = Length(request.direction);
		request.halfExtents = {(std::max)(a.upper.x-a.lower.x,b.upper.x-b.lower.x)*.5f,
			(std::max)(a.upper.y-a.lower.y,b.upper.y-b.lower.y)*.5f,(std::max)(a.upper.z-a.lower.z,b.upper.z-b.lower.z)*.5f};
		request.skinWidth = .031f;
		request.filter = LadderSweepFilter(device,includeCharacters);
		if (staticRoute) request.filter.roleMask=(1u<<static_cast<unsigned>(PhysicsColliderRole::Wall)) |
			(1u<<static_cast<unsigned>(PhysicsColliderRole::Ground));
		// The candidate independently proves axle and center support. Do not
		// count the supporting terrain again as an obstruction; keep every
		// other solid eligible for the chassis and the actor contact pass.
		request.filter.secondaryIgnoreOwnerKey=IsekaiCastleMap::kTerrainOwner;
		return physics.Sweep(request);
	}
	void InspectCityLadderCarry(PhysicsWorld& physics,std::size_t lane) {
		using namespace IsekaiCastleMap;
		const auto device=ladderDevices_[lane];
		const auto worldHull=[](const WorkTrackPose& pose) {
			const auto b=IsekaiMistbankLadderCarry::Hull(pose);
			return Bounds{ToWorld(b.lower),ToWorld(b.upper)};
		};
		auto& work=ladderWorks_[lane];
		const auto receipt=IsekaiMistbankLadderCarry::Inspect(lane,[&](const WorkTrackPose& pose) {
			const auto p=ToWorld(pose.feet);
			return WorkTrackSupport(physics,device,{p.x,p.y,p.z},kLadderTrack);
		},[&](const WorkTrackPose& a,const WorkTrackPose& b) -> std::uint64_t {
			const auto hit=ReadMovingWorkContact(physics,device,worldHull(a),worldHull(b),false,true);
			return hit.hit || hit.startPenetrating ?
				(hit.ownerKey ? hit.ownerKey : (std::numeric_limits<std::uint64_t>::max)()) : 0;
		});
		work.carry=receipt;
		work.holdReason=CarryRouteReady(lane) ? nullptr :
			receipt.fault==RamRouteFault::Ground ? "ladder_city_carry_support" :
			receipt.fault==RamRouteFault::Solid ? "ladder_city_carry_solid" : "ladder_city_carry_pose";
		work.blockerOwner=receipt.owner;
		std::printf("[MistbankLadderCarry] round=%llu wing=%zu canMarch=%u fault=%u z=%.4f owner=%llu supported=%u\n",
			static_cast<unsigned long long>(key_.round),lane,CarryRouteReady(lane) ? 1u : 0u,
			static_cast<unsigned>(receipt.fault),receipt.firstZ,static_cast<unsigned long long>(receipt.owner),receipt.supported);
	}
	static std::uint64_t MovingWorkBlocker(PhysicsWorld& physics,EcsEntity device,
		const IsekaiCastleMap::Bounds& a,const IsekaiCastleMap::Bounds& b) {
		const auto result=ReadMovingWorkContact(physics,device,a,b);
		if (!result.hit && !result.startPenetrating) return 0;
		return result.ownerKey ? result.ownerKey : (std::numeric_limits<std::uint64_t>::max)();
	}
	static std::uint64_t CarriageActorBlocker(const EcsWorld& world, const BattleRoster& roster,
		const IsekaiCastleMap::Bounds& a,const IsekaiCastleMap::Bounds& b) {
		// Some backends keep characters in a controller registry rather than
		// publishing them as query bodies. Check the visit's real ECS capsules
		// as well; this only vetoes equipment movement, never pushes a person.
		const float xLo=(std::min)(a.lower.x,b.lower.x), xHi=(std::max)(a.upper.x,b.upper.x);
		const float zLo=(std::min)(a.lower.z,b.lower.z), zHi=(std::max)(a.upper.z,b.upper.z);
		const float yLo=(std::min)(a.lower.y,b.lower.y), yHi=(std::max)(a.upper.y,b.upper.y);
		for (const auto actor : roster.Actors()) {
			const auto* pose = world.GetTransform(actor);
			if (!pose || !Finite(pose->position) || pose->position.x<xLo-1.5f || pose->position.x>xHi+1.5f ||
				pose->position.z<zLo-1.5f || pose->position.z>zHi+1.5f || !world.IsCharacterDeployed(actor)) continue;
			const auto* vital = world.GetCombatStats(actor);
			float radius = 0.f, height = 0.f;
			if (!vital || !vital->alive || !world.TryGetCharacterBodyCapsule(actor,radius,height)) continue;
			const auto p = pose->position;
			if (p.y >= yHi || p.y+height <= yLo) continue;
			const float dx = (std::max)({0.f,xLo-p.x,p.x-xHi});
			const float dz = (std::max)({0.f,zLo-p.z,p.z-zHi});
			if (dx*dx+dz*dz <= (radius+.025f)*(radius+.025f)) return actor.id;
		}
		return 0;
	}
	static std::uint64_t CheckMarchBlockers(const EcsWorld& world,PhysicsWorld& physics,const BattleRoster& roster,EcsEntity device,
		const IsekaiCastleMap::WorkTrackPose& next) {
		using namespace IsekaiCastleMap;
		const auto* pose=world.GetTransform(device);
		const auto* solid=world.GetCollider(device);
		if (!pose || !solid || !solid->enabled || solid->shape!=EcsColliderShape::Box) return device.id;
		const auto pt=[](Point p) { return IsekaiCastleMap::Point{p.x,p.y,p.z}; };
		const auto a=MarchHull(pt(pose->position),pose->rotationEulerRadians.x,pt(solid->center),pt(solid->halfExtents));
		const auto b=MarchHull(next.feet,next.pitch,pt(solid->center),pt(solid->halfExtents));
		const auto living=CarriageActorBlocker(world,roster,a,b);
		return living ? living : MovingWorkBlocker(physics,device,a,b);
	}
	// A solving failure is not a brake: the route is authoritative for
	// the ram, and each actor correction must still pass its normal motor.
	static void ClearRamPathContacts(EcsWorld& world,PhysicsWorld& physics,const BattleRoster& roster,
		EcsEntity device,const IsekaiCastleMap::WorkTrackPose& next) {
		using namespace IsekaiCastleMap;
		using Body=CharacterBodyContact::Body;
		using ContactPoint=CharacterBodyContact::Point;
		const auto* pose=world.GetTransform(device);
		const auto* solid=world.GetCollider(device);
		if (!physics.IsQueryAvailable() || !pose || !solid || solid->shape!=EcsColliderShape::Box ||
			!solid->enabled || solid->isTrigger) return;
		const auto point=[](Point v) { return IsekaiCastleMap::Point{v.x,v.y,v.z}; };
		const auto a=MarchHull(point(pose->position),pose->rotationEulerRadians.x,point(solid->center),point(solid->halfExtents));
		const auto b=MarchHull(next.feet,next.pitch,point(solid->center),point(solid->halfExtents));
		struct Candidate { EcsEntity actor; Body body; };
		std::array<Candidate,kRosterSize> bodies{};
		std::size_t count=0;
		bool touching=false;
		for (const auto actor:roster.Actors()) {
			const auto* t=world.GetTransform(actor);
			float radius=0.f,height=0.f;
			if (!t || !Finite(t->position) || !world.IsCharacterDeployed(actor) ||
				!world.TryGetCharacterBodyCapsule(actor,radius,height)) continue;
			const auto p=point(t->position);
			const ContactPoint feet{p.x,p.y,p.z};
			bodies[count++]={actor,{feet,feet,radius,height,actor.id}};
			touching |= RamTouchesCapsule(b,p,radius,height);
		}
		if (!touching) return;
		constexpr std::size_t kMaxDisplacements=24;
		constexpr unsigned kContactQueryBudget=96;
		const auto endpoint=[&](std::size_t i,ContactPoint d)->std::optional<ContactPoint> {
			const auto result=world.PlanGroundContactDisplacement(physics,bodies[i].actor,{d.x,d.y,d.z},device.id);
			if (!result) return {};
			return ContactPoint{result->to.x,result->to.y,result->to.z};
		};
		const auto plan=PlanDrivenWorkContacts<kRosterSize,kMaxDisplacements>(a,b,count,kContactQueryBudget,
			[&](std::size_t i) { return bodies[i].body; },endpoint);
		if (plan.state!=CharacterDrivenContact::BatchState::Ready || !plan.count) return;
		std::array<EcsWorld::GroundContactDisplacement,kMaxDisplacements> moves{};
		for (std::size_t i=0;i<plan.count;++i) {
			const auto& entry=plan.moves[i];
			const auto& p=bodies[entry.bodyIndex];
			moves[i]={p.actor,{p.body.start.x,p.body.start.y,p.body.start.z},{entry.end.x,entry.end.y,entry.end.z},p.body.radius,p.body.height};
		}
		world.CommitGroundContactDisplacements(moves.data(),plan.count);
	}
	void ObserveLadderMarchBlocker(const EcsWorld& world,const BattleRoster& roster,std::size_t lane,
		LadderWork& work,Point from,Point next) const {
		static const bool enabled=GetEnvironmentFlag(L"DX12_ISEKAI_CLOUDBREAK_LADDER_BLOCKERS",false);
		if (!enabled || work.marchBlockerWitnesses>=12u || work.witnessedMarchBlocker==work.blockerOwner) return;
		work.witnessedMarchBlocker=work.blockerOwner;
		for (std::size_t i=0;i<roster.Actors().size();++i) {
			const auto actor=roster.Actors()[i];
			if (actor.id!=work.blockerOwner || !world.IsAlive(actor)) continue;
			const auto* pose=world.GetTransform(actor);
			if (!pose) break;
			const auto* ai=world.GetSimpleEnemyAi(actor);
			const auto goal=ai && ai->localStationActive ? ai->localStation : pose->position;
			const auto& slot=roster.Slots()[i];
			++work.marchBlockerWitnesses;
			std::printf("[CloudbreakCarriageWalkBlock] round=%llu lane=%zu owner=%u:%u slot=%zu zone=%u role=%u station=%u "
				"cart=(%.4f,%.4f,%.4f) nextZ=%.4f feet=(%.4f,%.4f,%.4f) walkGoal=(%.4f,%.4f,%.4f)\n",
				static_cast<unsigned long long>(key_.round),lane,actor.id,actor.generation,i,static_cast<unsigned>(slot.zone),
				static_cast<unsigned>(slot.role),ai && ai->localStationActive ? 1u : 0u,from.x,from.y,from.z,next.z,
				pose->position.x,pose->position.y,pose->position.z,goal.x,goal.y,goal.z);
			break;
		}
	}
	bool TowCrewTaken(const EcsWorld& world,const Station& s,EcsEntity& owner) const {
		const auto* driver=world.GetSimpleEnemyAi(s.crew);
		const bool crewLive=driver && driver->enabled && CrewAlive(world,s.crew,s.side);
		if (crewLive && Same(owner,s.crew)) return true;
		owner={};
		if (const auto* pose=crewLive ? world.GetTransform(s.crew) : nullptr; pose && Finite(pose->position)) {
			const auto delta=Difference(pose->position,s.seat);
			// First arrival takes duty until reassignment/loss. Feet, hit
			// reactions, and local crowd corrections do not drive the carriage.
			if (delta.x*delta.x+delta.z*delta.z <= .69f*.69f && std::fabs(delta.y)<=.32f) owner=s.crew;
		}
		return owner.IsValid();
	}
	void AdvanceRamTransport(EcsWorld& world,PhysicsWorld& physics,const BattleRoster& roster,float fixedDt) {
		using namespace IsekaiCastleMap;
		const auto* route=RamRouteFor(stagedMap_);
		auto& s=stations_[0];
		if (!route || ramMeters_>=route->Length() || !StationHasWork(world,s) || !world.GetTransform(s.body)) return;
		const bool hasTowCrew=TowCrewTaken(world,s,ramTowCrew_);
		ramMarchHold_=hasTowCrew ? nullptr : "ram_waiting_for_crew";
		auto next=AdvanceRam(*route,ramMeters_,true,hasTowCrew,fixedDt);
		if (!next) return;
		next->pose.feet=ToWorld(next->pose.feet);
		ClearRamPathContacts(world,physics,roster,s.body,next->pose); // contact result never stops authored transport
		PublishTowStep(world,s,next->pose,IsekaiHighridgeSiegeWheels::kRam);
		ramMeters_=next->meters;
		const auto seat=next->arrived ? kGateRamSeat : route->TowSeat(ramMeters_,kRamMarchCrewOffsetZ);
		s.seat=At(seat.x,seat.y,seat.z);
	}
	void AdvanceCinderTransport(EcsWorld& world,float fixedDt) {
		using namespace IsekaiCastleMap;
		if (cinderDeployment_!=CinderDeployment::March) return;
		const auto* route=CinderRouteFor(stagedMap_);
		auto& s=stations_[1];
		if (!route || !StationHasWork(world,s) || !world.GetTransform(s.body)) return;
		const bool hasTowCrew=TowCrewTaken(world,s,cinderTowCrew_);
		cinderHold_=hasTowCrew ? nullptr : "cinder_waiting_for_crew";
		auto next=AdvanceCinder(*route,cinderDeployment_,cinderMeters_,true,hasTowCrew,fixedDt);
		if (!next) return;
		next->pose.feet=ToWorld(next->pose.feet);
		PublishTowStep(world,s,next->pose,IsekaiHighridgeSiegeWheels::kCinder);
		cinderMeters_=next->meters;
		cinderDeployment_=next->state;
		const auto seat=cinderDeployment_==CinderDeployment::Ready ? kFixedCinderSite.operatorFeet : route->TowSeat(cinderMeters_,kCinderTowOffsetZ);
		s.seat=At(seat.x,seat.y,seat.z);
	}
	void PublishTowStep(EcsWorld& world,Station& s,const IsekaiCastleMap::WorkTrackPose& pose,IsekaiHighridgeSiegeWheels::Axles axles) const {
		PublishWorkPose(world,s.body,pose);
		if (rollingWorks_) s.wheelRoll=IsekaiHighridgeSiegeWheels::Advance(s.wheelRoll,
			{s.origin.x,s.origin.y,s.origin.z},pose.feet,axles);
		s.origin={pose.feet.x,pose.feet.y,pose.feet.z};
		s.pitch=pose.pitch;
	}
	static std::uint64_t RaisingLadderBlocker(PhysicsWorld& physics, EcsEntity device, std::size_t lane, Point feet, float a, float b) {
		const auto before = LadderTipDelta(lane,a), after = LadderTipDelta(lane,b);
		for (const float x : {-1.11f,0.f,1.11f}) for (const float onRail : {.15f,.30f,.45f,.60f,.75f,.90f,1.f}) {
			const auto segment = Add(feet,{x,.17f,.15f});
			const auto start = Add(segment,Scale(before,onRail));
			const auto delta = Scale(Difference(after,before),onRail);
			const auto block = SweepLadder(physics,device,start,delta,.10f,.20f);
			if (block) return block;
		}
		return 0;
	}
	void SetRaisedLadderCollider(EcsWorld& world, std::size_t lane) {
		const auto device = ladderDevices_[lane];
		auto* solid = world.GetCollider(device);
		auto* hurt = world.GetHurtbox(device);
		if (!solid || !hurt) return;
		// Only the brace is solid at the dock; actual rider support and both
		// climb corridors are published separately from the traced feet path.
		solid->center = {lane ? 1.42f : -1.42f,.58f,-.12f};
		solid->halfExtents = {.17f,.58f,.51f};
		hurt->localCenter = solid->center;
		hurt->halfExtents = solid->halfExtents;
	}
	void TickLadders(EcsWorld& world, PhysicsWorld& physics, const BattleRoster& roster, float dt) {
		using namespace IsekaiCastleMap;
		for (std::size_t i=0; i<ladderWorks_.size(); ++i) {
			auto& work = ladderWorks_[i];
			const auto device = ladderDevices_[i];
			const auto* pose = world.GetTransform(device);
			if (work.phase == LadderPhase::Open || work.phase == LadderPhase::CrewLost || !pose || !Available(world,device)) {
				work.pressure={};
				continue;
			}
			if (!CarryRouteReady(i)) {
				work.pressure={};
				work.atPost=0;
				ReleaseLadderCrew(world,work);
				continue;
			}
			work.reliefDelay=(std::max)(0.f,work.reliefDelay-dt);
			if (!LivingCrew(world,work)) {
				work.waitingForRelief=true;
				ReleaseLadderCrew(world,work);
				work.pending.reset();
				work.atPost = 0;
				work.holdReason="ladder_waiting_for_crew"; work.blockerOwner=0;
				if (work.reliefDelay > 0.f) continue;
				work.reliefDelay=kReliefPoll;
				const auto relief=RelieveLadderCrew(world,roster,i,pose->position);
				if (relief==LadderReliefState::Exhausted) {
					work.phase = LadderPhase::CrewLost; work.holdReason = "ladder_crew_lost";
					continue;
				}
				if (relief==LadderReliefState::Waiting) continue;
			}
			if (work.waitingForRelief) {
				work.waitingForRelief=false;
				work.holdReason=nullptr;
			}
			const Point feet = pose->position;
			work.elapsed += dt;
			bool underPressure=false;
			for (std::size_t seat=0;seat<work.pressure.size();++seat) {
				const bool seatThreat=UpdateCrewPressure(work.pressure[seat],world,physics,roster,work.crew[seat],Side::Attackers,dt);
				underPressure=underPressure || seatThreat;
			}
			work.atPost = PlaceLadderCrew(world,work,feet);
			if (underPressure) {
				work.holdReason="ladder_crew_defending"; work.blockerOwner=0;
				continue;
			}
			if (work.holdReason && std::strcmp(work.holdReason,"ladder_crew_defending")==0) work.holdReason=nullptr;
			if (work.phase == LadderPhase::Verifying) continue;
			if (work.phase == LadderPhase::Stowed && !work.launch.Issued()) {
				const auto playerFocus = PlayerLadder(world,player_);
				const bool playerCanOrder = playerFocus && playerFocus->lane == i && playerFocus->canOrder;
				const float orderDelay = playerSide_ == Side::Attackers ? 11.0f : 2.8f;
				work.launch.TryCrew(work.elapsed>=orderDelay && work.atPost==work.crew.size(),playerCanOrder,dt);
			}
			if (!work.launch.Issued() || work.atPost != work.crew.size()) {
				work.holdReason = work.launch.Issued() ? "ladder_waiting_for_crew" : nullptr;
				work.blockerOwner = 0;
				continue;
			}
			if (!OwnsLadderSurface(world,physics,i)) {
				work.holdReason = "ladder_device_not_published_or_supported";
				work.blockerOwner = 0;
				continue;
			}
			const auto authored = kClimbingRoutes[i].foot;
			const auto dockPoint = At(authored.x,authored.y,authored.z);
			work.holdReason = nullptr;
			work.blockerOwner = 0;
			if (work.phase == LadderPhase::Stowed) work.phase = LadderPhase::Advancing;
			if (work.phase == LadderPhase::Advancing) {
				if (feet.z >= dockPoint.z-.001f) { work.phase = LadderPhase::Raising; continue; }
				if (work.pending) continue;
				const auto current=LocalWorkPoint(feet);
				auto next=cityCarry_ ? IsekaiMistbankLadderCarry::NextCarryPose(i,current,dt) :
					NextMarchPose(current,authored.z,kLadderMarchMetersPerSecond,dt,kLadderTrack);
				if (!next) { work.holdReason="ladder_unsupported_track"; continue; }
				next->feet=ToWorld(next->feet);
				if (!LadderDeckSupport(physics,device,{next->feet.x,next->feet.y,next->feet.z},false)) {
					work.holdReason="ladder_unsupported_track"; continue;
				}
				work.blockerOwner=CheckMarchBlockers(world,physics,roster,device,*next);
				if (work.blockerOwner) {
					work.holdReason = "ladder_advance_blocked";
					ObserveLadderMarchBlocker(world,roster,i,work,feet,{next->feet.x,next->feet.y,next->feet.z});
					continue;
				}
				work.witnessedMarchBlocker=0;
				work.pending = PendingLadderStep{work.phase,device,work.crew,feet,pose->rotationEulerRadians.x,work.raise,*next,0.f};
			} else if (work.phase == LadderPhase::Raising && !work.pending) {
				const float next = (std::min)(1.f,work.raise+dt/kLadderRaiseTime);
				work.blockerOwner = RaisingLadderBlocker(physics,device,i,feet,work.raise,next);
				if (work.blockerOwner) { work.holdReason = "ladder_raise_blocked"; continue; }
				work.pending = PendingLadderStep{work.phase,device,work.crew,feet,pose->rotationEulerRadians.x,work.raise,{},next};
			}
		}
	}
	void PoseLeaves(EcsWorld& world, float progress) {
		gateProgress_ = progress;
		const float swing = progress*progress*(3.f-2.f*progress);
		for (unsigned i=0; i<leaves_.size(); ++i) {
			if (auto* t = world.GetTransform(leaves_[i])) {
				t->rotationEulerRadians.y = (i ? 1.f : -1.f)*DirectX::XM_PIDIV2*swing;
				world.MarkTransformDirty(leaves_[i]);
			}
			if (auto* c = world.GetCollider(leaves_[i])) c->enabled = progress > 0.f;
		}
	}
	EcsEntity FindWorkObstruction(const EcsWorld& world,std::uint64_t owner) const {
		if (!owner) return {};
		const auto ownsSolid=[&](EcsEntity body) {
			if (!body.IsValid() || body.id!=owner || !world.IsAlive(body)) return false;
			const auto* c=world.GetCollider(body);
			const auto state=registry_.Observe(world,key_,body);
			return c && c->enabled && !c->isTrigger && state && !state->destroyed;
		};
		for (const auto& station:stations_) if (ownsSolid(station.body)) return station.body;
		for (const auto body:ladderDevices_) if (ownsSolid(body)) return body;
		return {};
	}
	IsekaiCastleMap::WorkSweepOccupancy GateWorkPassageAt(const EcsWorld& world,EcsEntity body) const {
		using namespace IsekaiCastleMap;
		const auto hull=TrackedObstructionHull(world,body);
		return hull ? ClassifyGateWorkPassage(*hull) : WorkSweepOccupancy::Unknown;
	}
	bool CanRecheckGateWork(const EcsWorld& world) const {
		if (TrackedObstructionRetired(world,gateBlockingWork_)) return true;
		return IsekaiCastleMap::WorkLeftPassageSweeps(gateBlockingWorkWasInSweep_,GateWorkPassageAt(world,gateBlockingWork_));
	}
	bool GateCrossings(const EcsWorld& world, PhysicsWorld& physics, bool open) {
		using namespace IsekaiCastleMap;
		gateProbeFailure_=nullptr;
		gateProbeOwner_=0;
		const auto fail = [&](const char* reason,std::uint64_t owner,bool mayBeWork=false) {
			gateProbeFailure_=reason; gateProbeOwner_=owner;
			if (mayBeWork) {
				gateBlockingWork_=FindTrackedPassageObstruction(world,owner);
				gateBlockingWorkWasInSweep_=GateWorkPassageAt(world,gateBlockingWork_)==WorkSweepOccupancy::InSweep;
			}
			return false;
		};
		constexpr float radius = IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
		constexpr float height = IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
		PhysicsQueryFilter filter{}; filter.includeCharacters = filter.includeTriggers = false;
		for (float x : kGateMouthProbeOffsets) for (bool forward : {false,true}) {
			// The ram sits outside this opening. Starting on its solid body
			// would mistake a work vehicle for a blocked gateway lane.
			constexpr float outside = kGateClearMouthZ, inside = kGateCourtExitZ;
			const auto start = At(kGateX+x,kCourtY+height*.5f+.048f,forward ? outside : inside);
			const auto move = physics.SweepCapsule(start,radius,height,{0,0,forward ? inside-outside : outside-inside},filter,kGateApproachSkin);
			if (open ? (move.hit || move.startPenetrating) : (!move.hit || move.startPenetrating || move.ownerKey != gate_.id))
				return fail(open ? "open_mouth_clearance" : "closed_mouth_barrier",move.ownerKey,open);
		}
		// The full approach starts south of the actual ram. Keep the existing
		// near-door check as well: the near-door aperture is wider here.
		for (float x : kGateApproachLanes) for (bool forward : {false,true}) {
			constexpr float span = kGateCourtExitZ-kGateMergeZ;
			const auto start = At(x,kCourtY+height*.5f+.048f,forward ? kGateMergeZ : kGateCourtExitZ);
			const auto move = physics.SweepCapsule(start,radius,height,{0,0,forward ? span : -span},filter,kGateApproachSkin);
			if (open ? (move.hit || move.startPenetrating) : (!move.hit || move.startPenetrating || move.ownerKey != gate_.id))
				return fail(open ? "open_approach_clearance" : "closed_approach_barrier",move.ownerKey,open);
		}
		const auto hasGround = [&](float x,float z) {
			PhysicsRaycastRequest ray{};
			ray.origin = At(x,kCourtY+.25f,z);
			ray.direction = {0,-1,0}; ray.maxDistance = .50f; ray.filter = filter;
			// Inspect terrain beneath the signed closed leaf, not through arbitrary
			// world blockers. The capsule sweeps above still include that leaf.
			if (!open) ray.filter.ignoreOwnerKey=gate_.id;
			const auto support = physics.Raycast(ray);
			if (!support.hit || support.ownerKey != kTerrainOwner || support.role != PhysicsColliderRole::Ground ||
				support.normal.y < .80f || std::fabs(support.position.y-kCourtY) > .025f)
				return fail("gate_ground_support",support.ownerKey);
			return true;
		};
		for (float z : {kGateClearMouthZ,kGateCourtExitZ}) if (!hasGround(kGateX,z)) return false;
		for (float x : kGateApproachLanes) for (unsigned i=0;i<=16;++i) {
			const float z = Blend(kGateMergeZ,kGateCourtExitZ,static_cast<float>(i)/16.f);
			if (!hasGround(x,z)) return false;
		}
		return world.IsAlive(gate_) || fail("gate_owner_not_alive",gate_.id);
	}
	static StationOperatorAccess ReadStationOperator(const EcsWorld& world,PhysicsWorld& physics,
		const IsekaiCastleMap::Geometry& geometry,EcsEntity actor,const Station& s,bool bodyReady) {
		return CheckStationOperatorAccess(IsekaiSiegeTestMaps::Selected(),bodyReady,[&] {
			return OnStationFloor(world,physics,geometry,actor,s);
		});
	}
	static bool OnStationFloor(const EcsWorld& world,PhysicsWorld& physics,const IsekaiCastleMap::Geometry& geometry,
		EcsEntity actor,const Station& s) {
		using namespace IsekaiCastleMap;
		const auto* pose=world.GetTransform(actor);
		if (!pose || !physics.IsQueryAvailable() || !Finite(pose->position)) return false;
		PhysicsRaycastRequest ray{};
		ray.origin=Add(pose->position,{0,.16f,0});
		ray.direction={0.f,-1.f,0.f}; ray.maxDistance=.30f;
		ray.filter.includeTriggers=ray.filter.includeCharacters=false;
		const auto hit=physics.Raycast(ray); // do not skip other solids beneath the operator
		const auto* expectedDeck=s.fixedSite ? s.fixedSite->deckName : nullptr;
		const bool stationFloor=expectedDeck ? hit.debugName &&
			std::strcmp(hit.debugName,expectedDeck)==0 && geometry.OwnsGround(world,hit.ownerKey) :
			hit.ownerKey==kTerrainOwner;
		return CanUseStationFooting({hit.hit,hit.role==PhysicsColliderRole::Ground,stationFloor,
			pose->position.y,hit.position.y,hit.normal.y});
	}
	bool CrewReady(const EcsWorld& world, EcsEntity actor, const Station& s, bool precise) const {
		const auto* stats = world.GetCombatStats(actor);
		const auto* pose = world.GetTransform(actor);
		const auto* support = world.GetGrounding(actor);
		const auto* action = world.GetCombatActionState(actor);
		if (!world.IsCharacterDeployed(actor) || !stats || !stats->alive || !std::isfinite(stats->health) || stats->health <= 0.f ||
			stats->faction != Faction(s.side) || !std::isfinite(stats->hitStunRemaining) || stats->hitStunRemaining > 0.f || !pose || !Finite(pose->position) ||
			!support || !support->grounded || world.TraversalLandingPending(actor) ||
			(action && (action->current != EcsCombatActionId::None || action->queued != EcsCombatActionId::None ||
			action->moveLockRemaining > 0.f || action->hitStopRemaining>0.f))) return false;
		const auto delta = Difference(pose->position,s.seat);
		const float reach = precise ? .69f : 1.60f;
		return std::fabs(delta.y) <= .32f && Dot(delta,delta) <= reach*reach;
	}
	void HoldStation(EcsWorld& world, Station& s) {
		using namespace IsekaiCastleMap;
		const auto* stats = world.GetCombatStats(s.crew);
		auto* ai=world.GetSimpleEnemyAi(s.crew);
		const auto* pose=world.GetTransform(s.crew);
		const auto* origin=world.GetTransform(s.body);
		const auto* collider=world.GetCollider(s.body);
		if (!ai || !stats || !stats->alive || !world.IsCharacterDeployed(s.crew) || !pose || !origin || !collider ||
			!collider->enabled || collider->shape!=EcsColliderShape::Box ||
			(s.kind==Kind::BoltEngine && std::fabs(pose->position.y-s.seat.y)>.45f)) {
			ReleaseCrewOrder(world,s);
			return;
		}
		if (UsesCrewApron(s)) {
			if (!ActorAtWork(world,s.crew,s.side)) { ReleaseCrewOrder(world,s); return; }
			const auto next=crewApron_.Next(LocalWorkPoint(pose->position),LocalWorkPoint(s.seat),&s.crewPath);
			if (!next) { ReleaseCrewOrder(world,s); return; }
			const auto feet=ToWorld(*next);
			s.crewGoal=Point{feet.x,feet.y,feet.z};
			ai->SetLocalStationTarget(*s.crewGoal,IsekaiLocalStationArrival::Mode::FinalAlignment);
			ai->localStationActive=true;
			return;
		}
		const auto cast=[](Point p) { return IsekaiCastleMap::Point{p.x,p.y,p.z}; };
		const auto footprint=WorkFootprint(cast(origin->position),cast(collider->center),cast(collider->halfExtents));
		constexpr float pad=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kGateApproachSkin;
		const auto strip=s.kind==Kind::BoltEngine ? std::optional<WorkApproachStrip>{
			{ kWorldOriginZ+kFrontOuterZ+kFrontParapetDepth+pad,kWorldOriginZ+kFrontInnerZ-pad }} : std::nullopt;
		const auto next=ApproachWorkSeat(cast(pose->position),cast(s.seat),footprint,pad,strip);
		if (!next) { ReleaseCrewOrder(world,s); return; }
		s.crewGoal=Point{next->x,next->y,next->z};
		ai->SetLocalStationTarget(*s.crewGoal);
		ai->localStationActive=true;
	}
	void GuideDefenseBattery(EcsWorld& world,Station& s,const IsekaiHighridgeBatteryRelief::Approach& path) const {
		auto* ai=world.GetSimpleEnemyAi(s.crew);
		if (!ai || path.connection!=IsekaiHighridgeBatteryRelief::Connection::Connected) { ReleaseCrewOrder(world,s); return; }
		const auto lead=IsekaiCastleMap::ToWorld(path.next);
		s.crewGoal=Point{lead.x,lead.y,lead.z};
		ai->SetLocalStationTarget(*s.crewGoal,(s.IsMistbankBattery() || UsesMistbankBoltRoute(s)) ? IsekaiLocalStationArrival::Mode::FinalAlignment :
			IsekaiLocalStationArrival::Mode::Standard);
		ai->localStationActive=true;
	}
	static void ReleaseCrewOrder(EcsWorld& world, Station& s) {
		if (s.crewGoal)
			if (auto* ai = world.GetSimpleEnemyAi(s.crew); ai && SameOrder(ai->localStation,*s.crewGoal)) ai->localStationActive = false;
		s.crewGoal.reset();
		s.crewPath={};
	}
	static void ReleaseStation(EcsWorld& world, Station& s) {
		ReleaseCrewOrder(world,s);
		if (s.kind == Kind::Ram) world.CancelSiegeEngineUse(s.body);
		ClearCharge(s);
	}
	static void ClearCharge(Station& s) {
		s.winding=false; s.operatorEntity={}; s.target={}; s.aimSpot={}; s.aim={}; s.healthAtStart=0.f;
		s.aimMode=RangedAimMode::Device;
	}
	void FinishRangedCharge(Station& s,ShotCompletion completion) const {
		if (completion.spendRound && s.ammo) --s.ammo;
		s.releaseArtOperator=cityCarry_ && completion.spendRound && s.kind==Kind::ArcEngine ? s.operatorEntity : EcsEntity{};
		s.playerInterrupted=completion.playerInterrupted;
		s.wait=completion.fullRecovery ? kRecovery : kRecovery*.5f;
		ClearCharge(s);
	}
	struct AimBox { IsekaiCastleMap::Point center, half; };
	std::optional<AimBox> TargetAimBox(const EcsWorld& world, EcsEntity target) const {
		if (!LiveTarget(world,target)) return {};
		const auto* pose = world.GetTransform(target);
		const auto* collider = world.GetCollider(target);
		if (!pose || !collider || !collider->enabled || collider->shape!=EcsColliderShape::Box) return {};
		const auto c=Add(pose->position,collider->center), h=collider->halfExtents;
		return AimBox{{c.x,c.y,c.z},{h.x,h.y,h.z}};
	}
	static IsekaiCastleMap::SiegeFlightKind FlightKind(const Station& s) {
		return s.kind == Kind::ArcEngine ? IsekaiCastleMap::SiegeFlightKind::Cinder : IsekaiCastleMap::SiegeFlightKind::Bolt;
	}
	static Point Launch(const Station& s) { return Add(s.origin,{0,IsekaiCastleMap::SiegeMuzzleHeight(FlightKind(s)),0}); }
	static IsekaiCastleMap::SiegeFlight Flight(const Station& s, Point aim) {
		const auto p=Launch(s);
		return IsekaiCastleMap::BuildSiegeFlight(FlightKind(s),{p.x,p.y,p.z},{aim.x,aim.y,aim.z});
	}
	PhysicsRaycastHit ReadRaisedLadderTimber(const PhysicsRaycastRequest& ray) const {
		PhysicsRaycastHit hit{};
		if (!world_ || !Owns(*world_) || !fighting_) return hit;
		for (unsigned i=0;i<ladderDevices_.size();++i) {
			const auto device=ladderDevices_[i];
			const float raised=ladderWorks_[i].raise;
			const auto* pose=raised>0.f && Available(*world_,device) ? world_->GetTransform(device) : nullptr;
			if (!pose) continue;
			const auto at=pose->position;
			const auto beam=IsekaiCastleMap::TraceRaisedLadderTimber(i,{at.x,at.y,at.z},raised,
				{ray.origin.x,ray.origin.y,ray.origin.z},{ray.direction.x,ray.direction.y,ray.direction.z},
				hit.hit ? hit.distance : ray.maxDistance);
			if (!beam || (hit.hit && beam->distance>=hit.distance)) continue;
			hit.hit=true; hit.ownerKey=device.id; hit.distance=beam->distance;
			hit.role=PhysicsColliderRole::Kinematic;
			hit.position={beam->point.x,beam->point.y,beam->point.z};
			hit.normal={beam->normal.x,beam->normal.y,beam->normal.z};
			hit.debugName="Cloudbreak.LadderTimberContact";
		}
		return hit;
	}
	PhysicsRaycastHit ReadBattleSiegeRay(const PhysicsWorld& physics,const PhysicsRaycastRequest& ray) const {
		const auto native=physics.Raycast(ray);
		const auto timber=ReadRaisedLadderTimber(ray);
		return timber.hit && CombatScopedProjectileOrder::ExtraIsFirst(timber.distance,ray.maxDistance,native.hit,native.distance)
			? timber : native;
	}
	enum class BoltScreen { World, Enemies, BothSides };
	bool IsMistbankDefenseBolt(const Station& s) const {
		return s.side==Side::Defenders && IsekaiMistbankBoltRelief::UsesRoute(stagedMap_,s.kind==Kind::BoltEngine);
	}
	BoltScreen PlayerBoltScreen(const Station& s) const {
		return IsMistbankDefenseBolt(s) ? BoltScreen::Enemies : BoltScreen::World;
	}
	PhysicsRaycastHit ReadSiegeRay(const PhysicsWorld& physics,const PhysicsRaycastRequest& ray,
		BoltScreen screen) const {
		const auto solid=ReadBattleSiegeRay(physics,ray);
		if (screen==BoltScreen::World || !world_ || !Owns(*world_) || !roster_ || !roster_->IsReleased()) return solid;
		using namespace IsekaiCastleMap;
		const auto first=FirstSiegeBoltContact({ray.origin.x,ray.origin.y,ray.origin.z},
			{ray.direction.x,ray.direction.y,ray.direction.z},ray.maxDistance,
			solid.hit ? std::optional<SiegeAimContact>{{{solid.position.x,solid.position.y,solid.position.z},
				solid.distance,solid.ownerKey}} : std::nullopt,[&](auto visit) {
				const auto& actors=roster_->Actors();
				const auto count=screen==BoltScreen::BothSides ? actors.size() : kAttackerCount;
				for (std::size_t i=0;i<count;++i) {
					const auto actor=actors[i];
					if (actor.id==ray.filter.ignoreOwnerKey) continue;
					const auto side=i<kAttackerCount ? Side::Attackers : Side::Defenders;
					Point center{},half{};
					if (!CrewAlive(*world_,actor,side) ||
						!world_->ReadProjectileBodyBounds(actor,center,half)) continue;
					visit(actor.id,{center.x,center.y,center.z},{half.x,half.y,half.z});
				}
			});
		if (!first || (solid.hit && first->distance>=solid.distance)) return solid;
		PhysicsRaycastHit picked{};
		picked.hit=true;
		picked.ownerKey=first->owner;
		picked.distance=first->distance;
		picked.position={first->point.x,first->point.y,first->point.z};
		return picked;
	}
	PhysicsRaycastHit ReadFlightSegment(const PhysicsWorld& physics,IsekaiCastleMap::Point a,
		IsekaiCastleMap::Point b,std::uint64_t actorKey,BoltScreen screen=BoltScreen::World) const {
		const Point from{a.x,a.y,a.z},delta{b.x-a.x,b.y-a.y,b.z-a.z};
		const auto distance=Length(delta);
		if (!std::isfinite(distance) || distance <= 1.e-5f) return {};
		PhysicsRaycastRequest ray{};
		ray.origin=from;
		ray.direction=Scale(delta,1.f/distance);
		ray.maxDistance=distance;
		ray.filter.ignoreOwnerKey=actorKey;
		ray.filter.includeTriggers=ray.filter.includeCharacters=false;
		ray.filter.roleMask=(1u << static_cast<unsigned>(PhysicsColliderRole::Ground)) |
			(1u << static_cast<unsigned>(PhysicsColliderRole::Wall)) |
			(1u << static_cast<unsigned>(PhysicsColliderRole::Kinematic)) |
			(1u << static_cast<unsigned>(PhysicsColliderRole::DynamicPlaceholder));
		return ReadSiegeRay(physics,ray,screen);
	}
	bool FlightSeesTarget(const PhysicsWorld& physics, const Station& s, Point aim, EcsEntity target,
		BoltScreen screen=BoltScreen::World) const {
		return IsekaiCastleMap::SiegeFlightSeesTarget(Flight(s,aim),target.id,
			[&](IsekaiCastleMap::Point a,IsekaiCastleMap::Point b) -> std::uint64_t {
				const auto hit=ReadFlightSegment(physics,a,b,s.crew.id,screen);
				// A hit without an owner still blocks, never let a later
				// target turn that segment into a viable aiming decision.
				return hit.hit ? (hit.ownerKey ? hit.ownerKey : (std::numeric_limits<std::uint64_t>::max)()) : 0;
			});
	}
	struct AimCandidate {
		EcsEntity target{};
		Point aim{};
		float yaw = 0.f, pitch = 0.f;
		IsekaiCastleMap::SiegeAimSpot spot{};
		RangedAimMode mode=RangedAimMode::Device;
	};
	// Firing envelope only. Actual flight owns line of sight/occlusion and
	// may hit a closer object or miss a target that moves after charge starts.
	static std::optional<AimCandidate> SolveAim(const Station& s, Point aim, EcsEntity target) {
		const auto launch=Launch(s);
		IsekaiCastleMap::SiegeHeading heading{};
		const auto arc=s.kind==Kind::BoltEngine ? IsekaiCastleMap::SiegeTraverse::WallBattery : IsekaiCastleMap::SiegeTraverse::Forward;
		if (!IsekaiCastleMap::SolveSiegeHeading({launch.x,launch.y,launch.z},{aim.x,aim.y,aim.z},s.reach,s.homeYaw,heading,arc))
			return std::nullopt;
		return AimCandidate{target,aim,heading.yaw,heading.pitch};
	}
	struct PlayerAimSolution { AimCandidate solved; std::uint64_t reticleOwner; };
	std::optional<PlayerAimSolution> ResolvePlayerAim(const PhysicsWorld& physics,const Station& s,
		Point cameraOrigin,Point viewDirection) const {
		if (!Finite(cameraOrigin) || Length(Difference(cameraOrigin,s.seat))>12.f) return {};
		const auto launch=Launch(s);
		const auto probe=IsekaiCastleMap::BuildSiegeReticleRay({cameraOrigin.x,cameraOrigin.y,cameraOrigin.z},
			{viewDirection.x,viewDirection.y,viewDirection.z},{launch.x,launch.y,launch.z},s.reach);
		if (!probe) return {};
		PhysicsRaycastRequest ray{};
		ray.origin=cameraOrigin;
		ray.direction={probe->direction.x,probe->direction.y,probe->direction.z};
		ray.maxDistance=probe->distance;
		ray.filter.ignoreOwnerKey=s.body.id;
		ray.filter.includeTriggers=ray.filter.includeCharacters=false;
		const auto hit=ReadSiegeRay(physics,ray,PlayerBoltScreen(s));
		if (!hit.hit && !probe->emptyAim) return {};
		const Point target=hit.hit ? hit.position : Point{probe->emptyAim->x,probe->emptyAim->y,probe->emptyAim->z};
		if (auto solved=SolveAim(s,target,{})) return PlayerAimSolution{*solved,hit.hit ? hit.ownerKey : 0};
		return {};
	}
	std::optional<AimCandidate> AimAtTarget(const EcsWorld& world, const Station& s, EcsEntity target,
		IsekaiCastleMap::SiegeAimSpot spot) const {
		const auto box=TargetAimBox(world,target);
		if (!box) return {};
		auto aim=IsekaiCastleMap::SiegeAimSpotInBox(box->center,box->half,spot);
		if (spot!=IsekaiCastleMap::SiegeAimSpot::Center) for (unsigned i=0;i<ladderDevices_.size();++i) {
			if (!Same(target,ladderDevices_[i]) || ladderWorks_[i].raise<=0.f) continue;
			const auto* pose=world.GetTransform(target);
			if (!pose) return {};
			using Spot=IsekaiCastleMap::SiegeAimSpot;
			const int rail=spot==Spot::UpperWest || spot==Spot::West ? -1 : spot==Spot::UpperEast || spot==Spot::East ? 1 : 0;
			const auto p=pose->position;
			aim=IsekaiCastleMap::RaisedLadderRailAim(i,{p.x,p.y,p.z},ladderWorks_[i].raise,rail,spot!=Spot::West && spot!=Spot::East);
			break;
		}
		if (!aim) return {};
		auto solved=SolveAim(s,{aim->x,aim->y,aim->z},target);
		if (solved) solved->spot=spot;
		return solved;
	}
	struct PressureRoster {
		std::array<std::optional<IsekaiCastleMap::Point>,kAttackerCount> enemies{};
		std::array<std::optional<IsekaiCastleMap::Point>,kRosterSize-kAttackerCount> friends{};
	};
	std::optional<IsekaiCastleMap::Point> PressureEnemyFeet(const EcsWorld& world,EcsEntity actor) const {
		namespace Pressure=IsekaiMistbankDefenseBattery;
		if (!CrewAlive(world,actor,Side::Attackers)) return {};
		const auto* at=world.GetTransform(actor);
		const auto* support=world.GetGrounding(actor);
		if (!at || !support || !Finite(at->position)) return {};
		const auto local=LocalWorkPoint(at->position);
		if (!Pressure::PressureGroundCandidate(local,support->grounded,world.TraversalLandingPending(actor))) return {};
		using IsekaiSiegeTestMaps::Map;
		if (!IsekaiSiegeTestMaps::InPlayArea(Map::City,local.x,local.z,Pressure::kPressureRadius)) return {};
		// This cheap authored check prunes bridges, bodies or other heights;
		// the selected footprint still needs a real signed support query.
		const auto floor=IsekaiSiegeTestMaps::TriangleHeight(Map::City,local.x,local.z);
		if (std::fabs(local.y-floor)>.075f) return {};
		return IsekaiCastleMap::Point{local.x,floor,local.z};
	}
	PressureRoster ReadPressureRoster(const EcsWorld& world) const {
		PressureRoster pressure{};
		if (!roster_ || !roster_->IsReleased()) return pressure;
		const auto& actors=roster_->Actors();
		for (std::size_t i=0;i<kAttackerCount;++i) pressure.enemies[i]=PressureEnemyFeet(world,actors[i]);
		for (std::size_t i=kAttackerCount;i<actors.size();++i) if (CrewAlive(world,actors[i],Side::Defenders)) {
			const auto* at=world.GetTransform(actors[i]);
			if (at && Finite(at->position)) pressure.friends[i-kAttackerCount]=LocalWorkPoint(at->position);
		}
		return pressure;
	}
	static std::optional<AimCandidate> PressureAim(const Station& s,EcsEntity target,IsekaiCastleMap::Point feet) {
		const auto world=IsekaiCastleMap::ToWorld(feet);
		auto aim=SolveAim(s,{world.x,world.y-IsekaiMistbankDefenseBattery::kPressureAimSink,world.z},target);
		if (aim) aim->mode=RangedAimMode::FieldPressure;
		return aim;
	}
	std::optional<AimCandidate> FieldBoltAim(const EcsWorld& world,const Station& s,EcsEntity target) const {
		if (!CrewAlive(world,target,Side::Attackers)) return {};
		const auto* at=world.GetTransform(target);
		const auto* support=world.GetGrounding(target);
		if (!at || !support) return {};
		const auto feet=LocalWorkPoint(at->position);
		if (!IsekaiMistbankBoltField::OutsideApproach(feet,support->grounded,world.TraversalLandingPending(target)) ||
			!IsekaiSiegeTestMaps::InPlayArea(stagedMap_,feet.x,feet.z)) return {};
		Point center{},half{};
		if (!world.ReadProjectileBodyBounds(target,center,half) ||
			!IsekaiCastleMap::SiegeAimSpotInBox({center.x,center.y,center.z},{half.x,half.y,half.z},
				IsekaiCastleMap::SiegeAimSpot::Center)) return {};
		auto aim=SolveAim(s,center,target);
		if (aim) aim->mode=RangedAimMode::FieldBolt;
		return aim;
	}
	std::optional<AimCandidate> ReadNpcAim(const EcsWorld& world,const Station& s,EcsEntity target,
		IsekaiCastleMap::SiegeAimSpot spot,RangedAimMode mode) const {
		if (mode==RangedAimMode::Device) return AimAtTarget(world,s,target,spot);
		if (!target.IsValid() || !roster_ || !roster_->IsReleased() ||
			(mode==RangedAimMode::FieldBolt ? !IsMistbankDefenseBolt(s) : !s.IsMistbankBattery())) return {};
		const auto& actors=roster_->Actors();
		if (std::none_of(actors.begin(),actors.begin()+kAttackerCount,
			[target](EcsEntity member) { return Same(member,target); })) return {};
		if (mode==RangedAimMode::FieldBolt) return FieldBoltAim(world,s,target);
		const auto feet=PressureEnemyFeet(world,target);
		return feet ? PressureAim(s,target,*feet) : std::nullopt;
	}
	bool PressureFlightViable(const PhysicsWorld& physics,const Station& s,const AimCandidate& aim) const {
		namespace Pressure=IsekaiMistbankDefenseBattery;
		const Point intended=Add(aim.aim,{0.f,Pressure::kPressureAimSink,0.f});
		PhysicsRaycastRequest probe{};
		probe.origin=Add(intended,{0.f,.16f,0.f});
		probe.direction={0.f,-1.f,0.f};
		probe.maxDistance=.30f;
		probe.filter.includeTriggers=probe.filter.includeCharacters=false;
		const auto floor=physics.Raycast(probe);
		if (!CanUseStationFooting({floor.hit,floor.role==PhysicsColliderRole::Ground,
			floor.ownerKey==IsekaiCastleMap::kTerrainOwner,intended.y,floor.position.y,floor.normal.y})) return false;
		return IsekaiCastleMap::SiegeFlightMatchesFirstSolid(Flight(s,aim.aim),
			[&](IsekaiCastleMap::Point a,IsekaiCastleMap::Point b)->std::optional<PhysicsRaycastHit> {
				const auto hit=ReadFlightSegment(physics,a,b,s.crew.id);
				return hit.hit ? std::optional<PhysicsRaycastHit>{hit} : std::nullopt;
			},[&](const std::optional<PhysicsRaycastHit>& first) {
				return Pressure::PressureLandingMatches({intended.x,floor.position.y,intended.z},
					{first->position.x,first->position.y,first->position.z},first->role==PhysicsColliderRole::Ground &&
						first->ownerKey==IsekaiCastleMap::kTerrainOwner);
			});
	}
	bool NpcAimViable(const EcsWorld& world,const PhysicsWorld& physics,const Station& s,
		const AimCandidate& aim) const {
		if (aim.mode==RangedAimMode::Device) return FlightSeesTarget(physics,s,aim.aim,aim.target);
		if (aim.mode==RangedAimMode::FieldBolt)
			return IsMistbankDefenseBolt(s) && FlightSeesTarget(physics,s,aim.aim,aim.target,BoltScreen::BothSides);
		if (!s.IsMistbankBattery()) return false;
		const auto pressure=ReadPressureRoster(world);
		auto feet=LocalWorkPoint(aim.aim);
		feet.y+=IsekaiMistbankDefenseBattery::kPressureAimSink;
		return IsekaiMistbankDefenseBattery::ReadPressureCount(feet,pressure.friends,pressure.enemies)>0 &&
			PressureFlightViable(physics,s,aim);
	}
	std::optional<AimCandidate> SelectFieldPressure(const EcsWorld& world,const PhysicsWorld& physics,const Station& s) const {
		namespace Pressure=IsekaiMistbankDefenseBattery;
		if (!s.IsMistbankBattery() || !roster_ || !roster_->IsReleased()) return {};
		const auto pressure=ReadPressureRoster(world);
		struct RankedAim { AimCandidate aim{}; unsigned count=0; };
		std::array<RankedAim,Pressure::kPressureProbeBudget> shortlist{};
		for (std::size_t i=0;i<pressure.enemies.size();++i) {
			if (!pressure.enemies[i]) continue;
			const auto feet=*pressure.enemies[i];
			const auto count=Pressure::ReadPressureCount(feet,pressure.friends,pressure.enemies);
			if (count<=shortlist.back().count) continue;
			const auto candidate=PressureAim(s,roster_->Actors()[i],feet);
			if (!candidate) continue;
			for (std::size_t k=0;k<shortlist.size();++k) if (count>shortlist[k].count) {
				for (std::size_t m=shortlist.size()-1;m>k;--m) shortlist[m]=shortlist[m-1];
				shortlist[k]={*candidate,count};
				break;
			}
		}
		for (const auto& item:shortlist) if (item.count && PressureFlightViable(physics,s,item.aim)) return item.aim;
		return {};
	}
	std::optional<AimCandidate> SelectFieldBolt(const EcsWorld& world,const PhysicsWorld& physics,const Station& s) const {
		if (!IsMistbankDefenseBolt(s) || !roster_ || !roster_->IsReleased()) return {};
		const auto& actors=roster_->Actors();
		const auto muzzle=Launch(s);
		return IsekaiMistbankBoltField::Select<AimCandidate>(kAttackerCount,{muzzle.x,muzzle.y,muzzle.z},
			[&](std::size_t i) { return FieldBoltAim(world,s,actors[i]); },
			[&](const auto& aim) { return NpcAimViable(world,physics,s,aim); });
	}
	std::optional<AimCandidate> SelectRangedTarget(const EcsWorld& world, const PhysicsWorld& physics,const Station& s,bool rubbleOpen) const {
		CounterThreats facts{};
		facts.attackersHaveGateOrBreach=GateVerifiedOpen() || rubbleOpen;
		facts.ramCanAdvance=CanKeepGateAssault(world);
		for (std::size_t lane=0;lane<facts.ladders.size();++lane) {
			if (!HasLadderGear(world,lane)) continue;
			const auto phase=ladderWorks_[lane].phase;
			facts.ladders[lane]=Ladder(lane).Open() && phase==LadderPhase::Open ? LadderThreat::Ready
				: phase==LadderPhase::Advancing || phase==LadderPhase::Raising || phase==LadderPhase::Verifying
					? LadderThreat::Moving : LadderThreat::Staged;
		}
		const auto bodies=RecapAssets();
		const auto order=s.IsMistbankBattery() ? IsekaiMistbankDefenseBattery::TargetOrder(facts) : CounterTargetOrder(s.side,facts);
		for (const auto type:order) {
			if (type==CounterTarget::None) continue;
			if ((type==CounterTarget::WestLadder && facts.ladders[0]==LadderThreat::Unavailable) ||
				(type==CounterTarget::EastLadder && facts.ladders[1]==LadderThreat::Unavailable)) continue;
			const auto target=bodies[static_cast<std::size_t>(type)];
			for (const auto spot:IsekaiCastleMap::kSiegeAimSpots) {
				const auto candidate=AimAtTarget(world,s,target,spot);
				if (candidate && FlightSeesTarget(physics,s,candidate->aim,target)) return candidate;
			}
		}
		return IsMistbankDefenseBolt(s) ? SelectFieldBolt(world,physics,s) : SelectFieldPressure(world,physics,s);
	}
	bool BeginCharge(const EcsWorld& world, Station& s, EcsEntity actor, const AimCandidate& candidate) {
		if (s.UsesCinderMarch() && !IsekaiCastleMap::CinderCanFire(cinderDeployment_)) return false;
		if (!s.ammo || s.wait > 0.f || s.winding || !CrewReady(world,actor,s,!Same(actor,player_))) return false;
		s.aim = candidate.aim; s.target = candidate.target; s.aimSpot=candidate.spot; s.aimMode=candidate.mode;
		s.operatorEntity = actor; s.wait = kWindup; s.winding = true;
		s.releaseArtOperator={};
		s.manualOffer.OnAcceptedStart();
		s.playerInterrupted=false;
		s.healthAtStart = world.GetCombatStats(actor)->health;
		s.yaw = candidate.yaw; s.pitch = candidate.pitch;
		return true;
	}
	bool Fire(EcsWorld& world, const Station& s) {
		if (!s.ammo || (s.UsesCinderMarch() && !IsekaiCastleMap::CinderCanFire(cinderDeployment_))) return false;
		if (shotSerial_ == (std::numeric_limits<std::uint32_t>::max)() ||
			!registry_.AssignCrew(world,key_,s.body,s.operatorEntity)) return false;
		const Point origin = Launch(s);
		const bool arc = s.kind == Kind::ArcEngine;
		// An authored magic arc / direct fantasy bolt. These timings are combat
		// readability knobs, not physical or historical weapon specifications.
		const auto flight = Flight(s,s.aim);
		EcsProjectileComponent data{};
		data.owner = s.operatorEntity; data.faction = Faction(s.side); data.actionSerial = ++shotSerial_;
		data.siegeRelease = {{world.GetWorldLifetimeEpoch(),key_.session},key_.round};
		data.kind = arc ? EcsProjectileKind::SiegeCinder : EcsProjectileKind::Arrow;
		data.visualScale = arc ? .78f : IsekaiMistbankBoltPresentation::kBoltVisualScale; data.damage = arc ? 29.f : 20.f;
		data.radius = arc ? .20f : .10f; data.remainingSeconds = flight.seconds+.60f;
		data.velocity = {flight.velocity.x,flight.velocity.y,flight.velocity.z};
		data.gravity = flight.gravity;
		data.terrainBurst = arc; data.splashRadius = 0.f; data.splashMaxTargets = 0;
		const auto projectile = world.CreateEntity(arc ? "Cloudbreak.Flight.Cinder" : "Cloudbreak.Flight.Bolt");
		if (!world.IsAlive(projectile)) { registry_.AssignCrew(world,key_,s.body,{}); return false; }
		EcsTransformComponent transform{}; transform.position = origin;
		transform.rotationEulerRadians.y = s.yaw;
		world.AddTransform(projectile,transform);
		world.AddProjectile(projectile,data);
		const auto bound=registry_.BindReleasedProjectile(world,key_,s.body,projectile);
		// The recorded release owns its original actor. The next action no
		// longer inherits that actor's temporary authorisation.
		registry_.AssignCrew(world,key_,s.body,{});
		if (!bound) { world.DestroyEntity(projectile); return false; }
		shots_.push_back(projectile);
		return true;
	}
	void RetireFinishedShots(const EcsWorld& world) {
		shots_.erase(std::remove_if(shots_.begin(),shots_.end(),[&](EcsEntity e){ return !world.IsAlive(e); }),shots_.end());
	}
	void Stop(EcsWorld& world) {
		fighting_ = false;
		ramGripExtension_=0.f;
		ramTowCrew_={}; ramMarchHold_=nullptr;
		cinderTowCrew_={}; cinderHold_=nullptr;
		for (auto& link : links_) if (link && link->Open()) link->Invalidate(link->Key());
		for (auto& work : ladderWorks_) {
			work.pending.reset();
			work.pressure={};
			if (work.holdReason && std::strcmp(work.holdReason,"ladder_crew_defending")==0) work.holdReason=nullptr;
			ReleaseLadderCrew(world,work);
		}
		for (auto& s : stations_) { ReleaseStation(world,s); s.pressure={}; s.releaseArtOperator={}; }
		for (const auto e : shots_) if (world.IsAlive(e)) world.DestroyEntity(e);
		shots_.clear();
	}
	static void SubmitLoadedMistbankBolt(RenderScene& render,IsekaiCastleMap::Point anchor,float yaw,float pitch,
		EcsCombatFaction faction) {
		using namespace DirectX;
		const float scale=IsekaiMistbankBoltPresentation::kBoltVisualScale;
		const auto root=XMMatrixScaling(scale,scale,scale)*XMMatrixRotationX(pitch)*XMMatrixRotationY(yaw)*
			XMMatrixTranslation(anchor.x,anchor.y,anchor.z);
		const auto submit=[&](Point center,Point size,XMFLOAT4 color,const char* label) {
			XMFLOAT4X4 matrix{};
			XMStoreFloat4x4(&matrix,XMMatrixScaling(size.x,size.y,size.z)*
				XMMatrixTranslation(center.x,center.y,center.z)*root);
			PrimitiveRenderDesc spec{};
			spec.kind=PrimitiveMeshKind::Cube; spec.baseColor=color;
			spec.size={size.x*scale,size.y*scale,size.z*scale};
			render.SubmitPrimitiveMesh(matrix,spec,label);
		};
		const auto& arrow=CombatArrowModelGeometry();
		submit(arrow.shaftCenter,arrow.shaftSize,{.46f,.27f,.12f,1.f},"Mistbank.Bolt.LoadedShaft");
		submit(arrow.tipCenter,arrow.tipSize,{.88f,.91f,.86f,1.f},"Mistbank.Bolt.LoadedTip");
		const XMFLOAT4 tint=faction==EcsCombatFaction::Player ? XMFLOAT4{.62f,.78f,.92f,1.f} :
			faction==EcsCombatFaction::Enemy ? XMFLOAT4{.90f,.56f,.48f,1.f} : XMFLOAT4{.86f,.82f,.68f,1.f};
		submit(arrow.featherCenter,arrow.featherSize,tint,"Mistbank.Bolt.LoadedFletching");
		submit({-arrow.featherCenter.x,arrow.featherCenter.y,arrow.featherCenter.z},arrow.featherSize,tint,
			"Mistbank.Bolt.LoadedFletching");
		submit({0.f,arrow.featherCenter.x,arrow.featherCenter.z},{arrow.featherSize.y,arrow.featherSize.x,arrow.featherSize.z},tint,
			"Mistbank.Bolt.LoadedFletching");
	}
	static void Beam(RenderScene& render, Point a, Point b, float width, float depth, DirectX::XMFLOAT4 color,
		const char* label,PrimitiveMeshKind kind=PrimitiveMeshKind::Cube) {
		const auto delta = Difference(b,a), at = Scale(Add(a,b),.5f);
		const float len = Length(delta);
		if (len <= .001f) return;
		const auto dir = Scale(delta,1.f/len);
		const auto rotation = DirectX::XMMatrixRotationRollPitchYaw(std::atan2(dir.z,dir.y),0,-std::atan2(dir.x,dir.y));
		DirectX::XMFLOAT4X4 t{};
		DirectX::XMStoreFloat4x4(&t,DirectX::XMMatrixScaling(width,len,depth)*rotation*DirectX::XMMatrixTranslation(at.x,at.y,at.z));
		PrimitiveRenderDesc spec{}; spec.kind = kind; spec.baseColor = color;
		spec.size = {width,len,depth};
		render.SubmitPrimitiveMesh(t,spec,label);
	}
	static void SubmitLadder(RenderScene& render, std::size_t i, Point feet, float raised,float pitch,bool cityRack) {
		constexpr DirectX::XMFLOAT4 cedar{.43f,.25f,.14f,1}, iron{.27f,.29f,.32f,1};
		const float s=std::sin(pitch), c=std::cos(pitch);
		const auto onSlope=[&](Point p) {
			const float y=p.y-feet.y,z=p.z-feet.z;
			return Point{p.x,feet.y+y*c-z*s,feet.z+y*s+z*c};
		};
		IsekaiCastleMap::VisitLadderTimber(static_cast<unsigned>(i),{feet.x,feet.y,feet.z},raised,
			[&](const IsekaiCastleMap::LadderBeam& b) {
				Beam(render,onSlope({b.a.x,b.a.y,b.a.z}),onSlope({b.b.x,b.b.y,b.b.z}),b.width,b.depth,cedar,
					b.rail ? "Cloudbreak.Ladder.Stringer" : "Cloudbreak.Ladder.Rung");
			});
		if (raised < 1.f) {
			for (float z : {-5.96f,-.34f})
				Beam(render,onSlope(Add(feet,{-1.14f,.17f,z})),onSlope(Add(feet,{1.14f,.17f,z})),.21f,.26f,iron,"Cloudbreak.Ladder.Carrier");
			if (cityRack) for (std::size_t seat=0;seat<2u;++seat) {
				const auto frame=IsekaiLadderTransportGrip::At({feet.x,feet.y,feet.z},pitch,seat);
				Beam(render,frame.anchor,frame.stanchionTop,.065f,.071f,iron,"Mistbank.Ladder.Rack.GripBrace");
				Beam(render,frame.ends[0],frame.ends[1],IsekaiLadderTransportGrip::kBarDiameter,
					IsekaiLadderTransportGrip::kBarDiameter,cedar,"Mistbank.Ladder.Rack.Grip",PrimitiveMeshKind::Cylinder);
			}
		} else {
			const float x = i ? 1.42f : -1.42f;
			Beam(render,Add(feet,{x,0,-.49f}),Add(feet,{x,.98f,.22f}),.20f,.20f,iron,"Cloudbreak.Ladder.Anchor");
		}
	}
	static void SubmitSpent(RenderScene& render, Point p, float yaw, unsigned kind) {
		// Stay in the low central footprint. No fragment can replace an
		// intact hull, bridge the gap or become a collision/navigation proxy.
		constexpr DirectX::XMFLOAT4 timber{.25f,.15f,.095f,1}, iron{.26f,.27f,.28f,1}, ceramic{.36f,.31f,.25f,1};
		const float c=std::cos(yaw),s=std::sin(yaw);
		const auto at=[&](Point q) { return Add(p,{q.x*c+q.z*s,q.y,q.z*c-q.x*s}); };
		const auto piece=[&](Point a,Point b,float w,float d,DirectX::XMFLOAT4 color,const char* label) {
			Beam(render,at(a),at(b),w,d,color,label);
		};
		if (kind==3) {
			piece({-.38f,.09f,-.71f},{-.47f,.11f,.71f},.10f,.10f,timber,"Cloudbreak.Wreck.Ladder.Stringer");
			piece({.39f,.09f,-.74f},{.50f,.16f,.29f},.10f,.10f,timber,"Cloudbreak.Wreck.Ladder.Stringer");
			piece({-.46f,.13f,-.39f},{.43f,.12f,-.49f},.08f,.09f,timber,"Cloudbreak.Wreck.Ladder.Rung");
			piece({-.45f,.13f,.18f},{.34f,.12f,.26f},.08f,.09f,timber,"Cloudbreak.Wreck.Ladder.Rung");
			return;
		}
		piece({-.52f,.14f,-.61f},{-.28f,.18f,.49f},.21f,.17f,timber,"Cloudbreak.Wreck.Frame");
		piece({.48f,.13f,-.27f},{.39f,.14f,.69f},.20f,.16f,timber,"Cloudbreak.Wreck.Frame");
		if (kind==0) {
			piece({-.21f,.23f,-.76f},{.23f,.29f,.54f},.24f,.24f,timber,"Cloudbreak.Wreck.Ram.Beam");
			piece({.23f,.29f,.54f},{.27f,.30f,.69f},.26f,.26f,iron,"Cloudbreak.Wreck.Ram.Head");
		} else if (kind==1) {
			piece({.40f,.16f,-.62f},{-.35f,.37f,.48f},.16f,.18f,timber,"Cloudbreak.Wreck.Arc.Arm");
			piece({.03f,.16f,-.06f},{.14f,.34f,.07f},.23f,.19f,ceramic,"Cloudbreak.Wreck.Arc.CrackedCore");
		} else {
			piece({-.65f,.13f,.30f},{-.13f,.20f,.07f},.09f,.11f,iron,"Cloudbreak.Wreck.Bolt.Bow");
			piece({.20f,.16f,.06f},{.68f,.18f,.42f},.09f,.11f,iron,"Cloudbreak.Wreck.Bolt.Bow");
		}
	}

	EcsWorld* world_ = nullptr;
	const BattleRoster* roster_ = nullptr;
	std::uint64_t epoch_ = 0;
	std::uint32_t shotSerial_ = 0;
	IsekaiCastleCounterworks::RoundKey key_{};
	IsekaiCastleCounterworks::Registry registry_;
	Side playerSide_ = Side::Attackers;
	EcsEntity player_{}, gate_{}, masonry_{};
	std::array<EcsEntity,2> leaves_{}, ladderDevices_{};
	std::array<LadderWork,2> ladderWorks_{};
	std::array<Station,kStationCount> stations_{};
	IsekaiCastleMap::LadderApronRoute crewApron_{};
	std::array<std::optional<IsekaiCastleLadder::TraversalLink>,2> links_{};
	std::array<IsekaiCastleMap::LadderDockReceipt,2> docks_{}, plannedDocks_{};
	std::array<RenderAssetHandle,Assets.size()> assets_{};
	bool rollingWorks_=false, cityCarry_=false;
	std::vector<EcsEntity> roots_, shots_;
	float gateProgress_ = 0.f, ramPlunger_ = 0.f;
	float ramGripExtension_=0.f;
	float ramMeters_=0.f;
	EcsEntity ramTowCrew_{};
	IsekaiCastleMap::CinderDeployment cinderDeployment_=IsekaiCastleMap::CinderDeployment::OriginalPost;
	float cinderMeters_=0.f;
	EcsEntity cinderTowCrew_{};
	const char* cinderHold_=nullptr;
	bool ramBoundaryWitnessed_=false;
	const char* ramMarchHold_=nullptr;
	const char* gateProbeFailure_ = nullptr;
	std::uint64_t gateProbeOwner_ = 0;
	GatePublication gateOpening_{};
	IsekaiSiegeTestMaps::Map stagedMap_=IsekaiSiegeTestMaps::Map::Original;
	EcsEntity gateBlockingWork_{};
	bool gateBlockingWorkWasInSweep_=false;
	bool gateVerifiedClosed_ = false, fighting_ = false;
};
} // namespace IsekaiCastleBattle
