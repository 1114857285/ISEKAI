#pragma once

#include "IsekaiCastleBattleRoster.h"
#include "IsekaiCastleLadderDock.h"
#include "IsekaiCastleSceneGeometry.h"
#include "IsekaiCastleTerrain.h"
#include "StaticWorldLayer.h"

#include <array>
#include <cstdio>
#include <optional>

namespace IsekaiCastleBattle {
enum class VisitPhase { Unmounted, Staged, Fighting, Settlement };

struct DeploymentObservation {
	IsekaiCastleMap::GeometryObservation geometry;
	DeploymentReceipt roster;
};

// Sole native owner of one staged castle visit. It does not know how the
// campaign entered, alter save records, pick targets, or approve SDK Actors.
// The parent scene owns travel, ordinary input/UI and physical clock.
class BattlefieldVisit {
public:
	BattlefieldVisit() = default;
	BattlefieldVisit(const BattlefieldVisit&) = delete;
	BattlefieldVisit& operator=(const BattlefieldVisit&) = delete;

	bool Stage(EcsWorld& world, std::uint64_t visitId, std::uint64_t roundId, Side side, EcsEntity player,
		RosterPreset preset=RosterPreset::Standard,std::vector<EcsEntity>* rejectedRoots=nullptr,
		IsekaiMistbankServiceArt::WardArtReadiness wardArtReady={},
		IsekaiCastleMap::MistbankFrontageArtReadiness frontageArtReady={}) {
		if (phase_ != VisitPhase::Unmounted || !visitId || !roundId || !IsekaiCastleTerrain::PhysicsSurface()) return false;
		if (!geometry_.Mount(world,rejectedRoots,wardArtReady,frontageArtReady)) return false;
		const auto trackGeometry=[&] {
			if (!rejectedRoots) return;
			const auto& roots=geometry_.OwnedCollisionRoots();
			rejectedRoots->insert(rejectedRoots->end(),roots.begin(),roots.end());
		};
		if (!roster_.Prepare(world,side,player,preset,rejectedRoots)) {
			trackGeometry();
			geometry_.Release(world);
			return false;
		}
		staticWorld_.BuildFromGameplayStaticVisuals(geometry_.StaticVisuals(), IsekaiCastleMap::kLayer);
		if (!staticWorld_.IsBuilt() || !staticWorld_.IsEnabled()) {
			if (rejectedRoots) for (auto actor:roster_.Actors())
				if (actor.IsValid() && (actor.id!=player.id || actor.generation!=player.generation))
					rejectedRoots->push_back(actor);
			trackGeometry();
			roster_.Close(world);
			geometry_.Release(world);
			staticWorld_.Clear();
			return false;
		}
		world_ = &world;
		epoch_ = world.GetWorldLifetimeEpoch();
		visitId_ = visitId;
		roundId_ = roundId;
		player_ = player;
		side_ = side;
		phase_ = VisitPhase::Staged;
		return true;
	}

	// Do this after the player travels to PlayerArrivalFeet() and the real
	// fortress layer has published its own native geometry. It is not a
	// substitute for the live gate/ladder/counterworks coverage.
	std::optional<DeploymentObservation> InspectDeployment(EcsWorld& world, PhysicsWorld& physics, std::uint64_t step,
		EcsEntity attackerWork,EcsEntity defenderWork,EcsEntity defenderArc={}) {
		if (phase_ != VisitPhase::Staged || !Owns(world) || !step) return std::nullopt;
		DeploymentObservation observation{};
		observation.geometry = geometry_.InspectPublishedGeometry(world,physics,attackerWork,defenderWork,defenderArc);
		if (observation.geometry.Ready()) observation.roster = roster_.MeasureDeployment(world, physics, step,
			[&](std::uint64_t owner) { return geometry_.OwnsGround(world,owner); });
		return observation;
	}

	// The two sites need a real preflight to start the round. This does not
	// publish a TraversalLink: the equipment has to be brought up and raised
	// under fire before anyone may actually take either route.
	AdmissionStage TryEngage(EcsWorld& world, PhysicsWorld& physics, std::uint64_t step,
		const IsekaiCastleMap::LadderDockReceipt& west, const IsekaiCastleMap::LadderDockReceipt& east,
		EcsEntity attackerWork, EcsEntity defenderWork, std::optional<DeploymentObservation>& measured,EcsEntity defenderArc={}) {
		measured.reset();
		if (phase_ != VisitPhase::Staged || !Owns(world) || !ValidClimbSite(world,west,step) || !ValidClimbSite(world,east,step) ||
			west.spec.key.device == east.spec.key.device || attackerWork.id == defenderWork.id ||
			!ValidWork(world,attackerWork,Side::Attackers) || !ValidWork(world,defenderWork,Side::Defenders) ||
			(IsekaiSiegeTestMaps::Selected()==IsekaiSiegeTestMaps::Map::Castle &&
				(defenderArc.id==defenderWork.id || !ValidWork(world,defenderArc,Side::Defenders))))
			return AdmissionStage::FixtureIdentity;
		measured = InspectDeployment(world,physics,step,attackerWork,defenderWork,defenderArc);
		if (!measured || !measured->geometry.Ready()) return AdmissionStage::Geometry;
		if (!measured->roster.passed) return AdmissionStage::Formation;
		Round candidate;
		if (!candidate.Start(roundId_,side_,roster_.Observe(world,step),roster_.Preset()) ||
			!roster_.Release(world,measured->roster,measured->geometry.Ready())) return AdmissionStage::Release;
		round_ = candidate;
		phase_ = VisitPhase::Fighting;
		return AdmissionStage::Ready;
	}

	void UpdateAfterCombat(EcsWorld& world, std::uint64_t step,bool recapTrial=false) {
		if (phase_ != VisitPhase::Fighting || !Owns(world)) return;
		auto frame=roster_.Observe(world,step);
		const bool injected=recapTrial && InjectDefenderRecapTrial(frame,roster_.Preset());
		const bool accepted=round_.Observe(roundId_,frame);
		syntheticRecap_=injected && accepted && round_.State()==Outcome::DefendersWin;
		if (syntheticRecap_)
			std::printf("[CloudbreakRecapTrial] synthetic_attacker_elimination visit=%llu step=%llu\n",
				static_cast<unsigned long long>(visitId_),static_cast<unsigned long long>(step));
		if (round_.Finished()) Freeze(world);
	}

	bool Withdraw(EcsWorld& world) {
		if (phase_ != VisitPhase::Fighting || !Owns(world) || !round_.Withdraw(roundId_,side_)) return false;
		Freeze(world);
		return true;
	}

	void Close(EcsWorld& world) {
		if (world_ != &world) return;
		if (Owns(world)) {
			if (phase_ == VisitPhase::Fighting) Freeze(world);
			geometry_.Release(world);
		} else {
			// Never retire handles from a previous lifetime in the new world.
			geometry_ = {};
		}
		roster_.Close(world);
		staticWorld_.Clear();
		world_ = nullptr;
		epoch_ = visitId_ = roundId_ = 0;
		player_ = {};
		round_ = {};
		syntheticRecap_=false;
		phase_ = VisitPhase::Unmounted;
	}

	VisitPhase Phase() const { return phase_; }
	const Round& CurrentRound() const { return round_; }
	bool HasSyntheticRecap() const { return syntheticRecap_; }
	const BattleRoster& Actors() const { return roster_; }
	const IsekaiCastleMap::Geometry& Structure() const { return geometry_; }
	void PublishWallFragments(const EcsWorld& world,const std::vector<EcsEntity>& fragments) {
		if (Owns(world) && geometry_.Mounted()) geometry_.PublishWallFragments(fragments);
	}
	DirectX::XMFLOAT3 PlayerArrivalFeet() const { return roster_.ExpectedPlayerFeet(); }
	float PlayerArrivalYaw() const { return roster_.ExpectedPlayerYaw(); }
	const PhysicsTerrainDesc* Terrain() const { return phase_ != VisitPhase::Unmounted ? IsekaiCastleTerrain::PhysicsSurface() : nullptr; }
	StaticWorldLayer* ActiveStaticLayer() { return phase_ != VisitPhase::Unmounted ? &staticWorld_ : nullptr; }
	void Submit(RenderScene& scene, const StaticWorldAabb* viewBounds, const ViewFrustumCullData* frustum = nullptr) {
		if (auto* layer = ActiveStaticLayer()) layer->Submit(scene, viewBounds, frustum);
	}

private:
	bool Owns(const EcsWorld& world) const { return world_ == &world && epoch_ == world.GetWorldLifetimeEpoch(); }
	bool ValidClimbSite(const EcsWorld& world, const IsekaiCastleMap::LadderDockReceipt& site, std::uint64_t step) const {
		const auto& key = site.spec.key;
		const EcsEntity device{key.device.id,key.device.generation};
		return site.Passed() && IsCurrentAdmissionProbe(step,site.observation.physicsStep) &&
			key.session == visitId_ && key.round == roundId_ && ValidWork(world,device,Side::Attackers);
	}
	bool ValidWork(const EcsWorld& world, EcsEntity work, Side side) const {
		const auto* base = world.GetCollider(work);
		const auto* hp = world.GetDamageableWorld(work);
		const auto expected = side == side_ ? EcsCombatFaction::Player : EcsCombatFaction::Enemy;
		return base && base->enabled && !base->isTrigger && hp && hp->siegeRound == roundId_ && hp->enabled &&
			hp->faction == expected && !hp->destroyed && std::isfinite(hp->durability) && hp->durability > 0.f;
	}
	void Freeze(EcsWorld& world) {
		roster_.Freeze(world);
		std::vector<EcsEntity> combatants(roster_.Actors().begin(),roster_.Actors().end());
		world.CancelCombatTransientsOwnedBy(combatants,roster_.TransientBaseline());
		phase_ = VisitPhase::Settlement;
	}
	EcsWorld* world_ = nullptr;
	std::uint64_t epoch_ = 0, visitId_ = 0, roundId_ = 0;
	EcsEntity player_{};
	Side side_ = Side::Attackers;
	VisitPhase phase_ = VisitPhase::Unmounted;
	IsekaiCastleMap::Geometry geometry_;
	StaticWorldLayer staticWorld_;
	BattleRoster roster_;
	Round round_;
	bool syntheticRecap_=false;
};
}
