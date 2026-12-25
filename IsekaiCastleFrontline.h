#pragma once

#include "IsekaiCastleCourtDefense.h"
#include "IsekaiCastleWingDefense.h"
#include "CombatWorldObstruction.h"

#include "IsekaiCastleBattleRoster.h"
#include "IsekaiCastleBattleWorks.h"
#include "IsekaiCastleBattleHud.h"
#include "IsekaiCastleBattleDirector.h"
#include "IsekaiCastleBowCover.h"
#include "IsekaiCastleWallArcherSidearm.h"
#include "IsekaiCastleWallSupply.h"
#include "IsekaiCastleWallSupplyArt.h"
#include "IsekaiCastleRiftWalls.h"
#include "CubeRigBowDraw.h"
#include "IsekaiCastleClosingOrders.h"
#include "IsekaiCastleDeckContact.h"
#include "IsekaiCastleFrontContact.h"
#include "IsekaiCastleFrontPresence.h"
#include "IsekaiCastleGroundAssaultApproach.h"
#include "IsekaiCastleGroundEntryContact.h"
#include "IsekaiHighridgeGateDispersal.h"
#include "IsekaiHighridgeSideStairs.h"
#include "IsekaiHighridgeArmourySupply.h"
#include "IsekaiHighridgeWallSupplyRoute.h"
#include "IsekaiHighridgeWatchPosts.h"
#include "IsekaiMistbankStairTransit.h"
#include "IsekaiHighridgeLadderShelter.h"
#include "IsekaiCastleGuardReentry.h"
#include "IsekaiMistbankExteriorRecovery.h"
#include "IsekaiCastleRiftOrders.h"
#include "IsekaiCastleCounterpush.h"
#include "IsekaiCastleLadderApproachTurns.h"
#include "IsekaiCastleLadderApronRoute.h"
#include "IsekaiCastleLadderCue.h"
#include "IsekaiCastleLadderDeckExit.h"
#include "IsekaiCastleLadderMotor.h"
#include "IsekaiCastleAssaultFlow.h"
#include "IsekaiCastlePerimeterChase.h"
#include "IsekaiCastleRoomClosing.h"
#include "IsekaiCastleStairs.h"
#include "IsekaiSiegeHighridgeWardRoute.h"
#include "IsekaiMistbankBattleDirector.h"
#include "IsekaiMistbankRearSupply.h"
#include "IsekaiHighridgeSideAssault.h"
#include "IsekaiSiegeTestSelection.h"
#include "RuntimeEnvironment.h"

#include <cstdio>
#include <limits>
#include <memory>
#include <type_traits>
#include <unordered_map>
#include <utility>

// Castle orders pick where to fight; the shared Character motor, combat
// actions, projectiles and damage remain authoritative. Nothing here moves a
// transform, inserts a combat hit, creates reinforcements or changes faction.
namespace IsekaiCastleBattle {
// Mirror VisibleWallSupplySlots: only the last occupied row can be
// partial. A hit on an empty row cannot remove arrows from another row.
constexpr unsigned RetainedWallStock(unsigned stock,unsigned capacity,std::uint8_t prior,std::uint8_t surviving) {
	unsigned kept=0;
	for (unsigned row=0;row<IsekaiCastleMap::kSupplyArtSlots && stock;++row) {
		if (!(prior&(1u<<row))) continue;
		const auto amount=(std::min)(stock,capacity/IsekaiCastleMap::kSupplyArtSlots);
		stock-=amount;
		if (surviving&(1u<<row)) kept+=amount;
	}
	return kept;
}
static_assert(RetainedWallStock(35,96,0xf,0xd)==24 && RetainedWallStock(35,96,0xf,0xe)==11);
static_assert(RetainedWallStock(11,96,0xe,0xe)==11 && RetainedWallStock(11,96,0xe,0xc)==0);
static_assert(RetainedWallStock(72,72,0xf,0x5)==36 && RetainedWallStock(72,96,0xf,0x7)==72);
class Frontline {
	using Link = IsekaiCastleLadder::TraversalLink;
	using Ticket = IsekaiCastleLadder::Ticket;
	using Direction = IsekaiCastleLadder::Direction;
	using Access = IsekaiCastleLadder::ApproachAccess;
	using Frame = IsekaiCastleLadder::NativeFrame;
	using MotorMode = IsekaiCastleLadder::NativeMode;
	using Point = IsekaiCastleLadder::Point;
	struct PlayerClimbSample {
		std::optional<LadderMouth> mouth;
		LadderMouthFacts facts;
		Frame actor{};
		PhysicsCharacterDesc capsule{};
	};
public:
	// Isolated native drill only. It changes the observer's selected pair,
	// never the copied combat inputs, damage, round population or result.
	void ArmHighridgeWardTrial(EcsEntity attacker,EcsEntity defender) {
		if (IsekaiArenaAutomationInputOnly() &&
			IsekaiSiegeTestMaps::Selected()==IsekaiSiegeTestMaps::Map::Castle &&
			attacker.IsValid() && defender.IsValid()) {
			wardTrialAttacker_=attacker;
			wardTrialDefender_=defender;
		}
	}
	struct CourtApproachSample {
		EcsEntity actor{}, peer{};
		IsekaiCastleMap::Point feet{}, wanted{}, candidate{};
		std::uint64_t step=0, owner=0;
		const char* outcome="no_attempt";
		IsekaiCastleMap::Point desiredVelocity{}, actualVelocity{};
	};
	void Attach(EcsWorld& world, const BattleRoster& roster, Link& west, Link& east) {
		riftOrders_.reset();
		deckDrops_={};
		roster_=&roster;
		attachedWorld_=&world;
		attachedEpoch_=world.GetWorldLifetimeEpoch();
		links_ = {&west, &east};
		specs_ = {};
		head_ = {};
		ladderBlockTrace_ = {};
		ladderLandingPressure_ = {};
		ladderLandingThreats_ = {};
		crestCover_ = {};
		if (TraceLadderBlockers()) std::printf("[CloudbreakLadderBlockProfile] bounded=1 period_steps=45 max_per_ticket=8\n");
		queueAccess_ = {};
		blockedUpperLadderExit_ = {};
		wingPressure_ = {};
		frontContacts_ = {};
		coverBowContacts_ = {};
		wallSidearms_ = {};
		sidearmReady_.clear();
		arrowResupply_.clear();
		artSeconds_=0.;
		wallSidearmTraceCount_=0;
		wallSupply_={};
		mistbankWallSupply_={};
		supplySlots_.fill(kAllSupplySlots);
		supplyChecked_=false;
		curtainChanged_=false;
		mistbankBowTrips_={};
		mistbankBowApproaches_={};
		const auto map=IsekaiSiegeTestMaps::Selected();
		cityArmoury_=map==IsekaiSiegeTestMaps::Map::City;
		armouryEnabled_=map==IsekaiSiegeTestMaps::Map::Castle || cityArmoury_;
		if (armouryEnabled_ && !cityArmoury_)
			for (auto& rack:wallSupply_) rack.stock=IsekaiCastleMap::WallArrowSupply(IsekaiHighridgeArmourySupply::kForwardShare);
		if (cityArmoury_)
			for (auto& rack:mistbankWallSupply_) rack=IsekaiCastleMap::WallArrowSupply(IsekaiMistbankRearSupply::kLongWallShare);
		armoury_={};
		if (armouryEnabled_) armoury_.stock=IsekaiCastleMap::WallArrowSupply(cityArmoury_ ?
			IsekaiMistbankRearSupply::kRearShare : IsekaiHighridgeArmourySupply::kRearShare);
		armouryTrip_={};
		wallSupplyTrips_={};
		outerSupplyTrips_={};
		wallSupplyRetry_={};
		wallSupplyShotWitness_={};
		wingGuardsAtPost_ = {};
		courtPressure_ = {};
		counterpush_={};
		counterpushFile_={};
		counterpushPressure_={};
		counterpushClock_=0.f;
		counterpushTraceSerial_=0;
		counterpushRecallTraced_=false;
		entryContacts_ = {};
		entryContactStep_=0;
		entryMelee_ = {};
		courtGuardsAtPost_ = {};
		wallResponse_ = {};
		entryOrders_ = {};
		gateMouthStraightOrders_=0;
		marchingGround_ = {};
		ladderSplit_ = {};
		lastSplitStates_ = {};
		ascentPressure_ = {};
		reinforcementLimited_ = {};
		splitRefresh_ = 0.f;
		closingWall_ = {};
		groundApronIntents_ = {};
		apronRoute_ = {};
		ladderWorkStalls_ = {};
		divertedLadders_ = {};
		ladderApronIntents_ = {};
		ladderPeerYields_ = {};
		ladderCrossingYields_ = {};
		ladderCrossingWalks_ = {};
		ladderSiblingYields_=ladderSiblingHolds_=0;
		ladderSiblingWalks_={};
		ladderSiblingWalkReports_=0;
		bowApronIntents_ = {};
		ladderApronOrderCounts_ = {};
		deckExits_ = {};
		lipWalks_ = {};
		deckExitCounts_ = {};
		clearedDeckExits_ = {};
		stairFlowCounts_ = {};
		stairRecoveries_ = {};
		stairApproachProgress_ = {};
		stairApproachRecovery_ = {};
		stairApproachSample_ = {};
		stairOriginalApproachSample_ = {};
		roomSearchActor_=kRosterSize;
		wardSearch_={};
		wardRejected_={};
		wardNavigation_.reset();
		wardRefreshCursor_=0;
		mistbank_={};
		mistbankExterior_.reset();
		mistbankFlights_={};
		mistbankWallRelief_={};
		sideStairTasks_={};
		sideEgressTasks_={};
		sideStairWallGoals_={};
		sideStairWithdrawalRejected_={};
		sideStairRestaffRejected_={};
		sideStairReview_=0.f;
		wardTrialAttacker_=wardTrialDefender_={};
		assaultBowAtPost_ = {};
		assaultBowFocused_ = {};
		assaultCentreFocused_ = {};
		ladderBowThreats_ = {};
		ladderGroundShelterThreats_ = {};
		playerShelterShots_ = {};
		ladderShelters_ = {};
		ladderBowThreatReports_ = {};
		lastEntryFacts_ = 0u;
		bothGroundApproachesLive_=false;
		stairs_ = {};
		bowPaces_ = {};
		population_ = {};
		director_ = {};
		supportDispatched_ = false;
		attackSupportRelay_ = {};
		quietSeconds_ = 0.f;
		tacticTime_ = 0.f;
		contactTime_ = 0.f;
		world.SetTraversalMotorCallbacks({this, Active, Prepare, Complete});
	}

	void Detach(EcsWorld& world) {
		if (roster_ && attachedWorld_==&world && attachedEpoch_==world.GetWorldLifetimeEpoch()) {
			ReleaseDropOrders(world);
			ClearRiftTargets(world);
			world.SetTraversalMotorCallbacks({});
			RestoreCounterpushLimits(world);
			for (auto& flight:mistbankFlights_) ClearMistbankFlight(flight,world.GetSimpleEnemyAi(flight.owner));
			ClearMistbankWallRelief(world.GetSimpleEnemyAi(mistbankWallRelief_.owner));
			if (armouryTrip_.actor<kRosterSize)
				EndArmourySupply(armouryTrip_.actor,world.GetSimpleEnemyAi(roster_->Actors()[armouryTrip_.actor]),false);
			for (std::size_t i=0;i<kRosterSize;++i)
				if (wallSidearms_[i].decision.sword) RestoreWallArcher(world,roster_->Actors()[i],wallSidearms_[i],false,0.f);
		}
		riftOrders_.reset();
		deckDrops_={};
		attachedWorld_=nullptr;
		attachedEpoch_=0;
		wallSidearms_={};
		sidearmReady_.clear();
		arrowResupply_.clear();
		artSeconds_=0.;
		wallSupply_={};
		mistbankWallSupply_={};
		supplySlots_={};
		supplyChecked_=false;
		mistbankBowTrips_={};
		mistbankBowApproaches_={};
		armouryEnabled_=false;
		cityArmoury_=false;
		armoury_={};
		armouryTrip_={};
		wallSupplyTrips_={};
		outerSupplyTrips_={};
		counterpush_={};
		counterpushFile_={};
		counterpushPressure_={};
		counterpushClock_=0.f;
		roster_=nullptr;
		links_ = {};
		specs_ = {};
		motors_ = {};
		head_ = {};
		ladderBlockTrace_ = {};
		ladderLandingPressure_ = {};
		ladderLandingThreats_ = {};
		crestCover_ = {};
		blockedUpperLadderExit_ = {};
		director_ = {};
		ladderSplit_ = {};
		closingWall_ = {};
		deckExits_ = {};
		lipWalks_ = {};
		deckExitCounts_ = {};
		clearedDeckExits_ = {};
		stairFlowCounts_ = {};
		stairRecoveries_ = {};
		roomSearchActor_=kRosterSize;
		wardSearch_={};
		wardRejected_={};
		wardNavigation_.reset();
		wardRefreshCursor_=0;
		mistbank_={};
		mistbankExterior_.reset();
		mistbankFlights_={};
		mistbankWallRelief_={};
		sideStairTasks_={};
		sideEgressTasks_={};
		sideStairWallGoals_={};
		sideStairWithdrawalRejected_={};
		sideStairRestaffRejected_={};
		sideStairReview_=0.f;
		wardTrialAttacker_=wardTrialDefender_={};
		wallResponse_ = {};
		ladderWorkStalls_ = {};
		divertedLadders_ = {};
		groundApronIntents_ = {};
		apronRoute_ = {};
		ladderApronIntents_ = {};
		ladderPeerYields_ = {};
		ladderCrossingYields_ = {};
		ladderCrossingWalks_ = {};
		ladderSiblingYields_=ladderSiblingHolds_=0;
		ladderSiblingWalks_={};
		ladderSiblingWalkReports_=0;
		bowApronIntents_ = {};
		ladderBowThreats_ = {};
		ladderGroundShelterThreats_ = {};
		playerShelterShots_ = {};
		ladderShelters_ = {};
		ladderBowThreatReports_ = {};
		entryContacts_ = {};
		entryContactStep_=0;
		bothGroundApproachesLive_=false;
	}

	bool TryPlayerClimb(EcsWorld& world, PhysicsWorld& physics, EcsEntity player) {
		const auto* pose=world.GetTransform(player);
		if (!pose || !physics.IsQueryAvailable()) return false;
		const auto sample=SamplePlayerClimb(world,player,pose->position);
		if (!sample.facts.canApproach || !sample.mouth) return false;
		const auto lane=sample.mouth->lane;
		// The pressed input rechecks support, capsule and channel. The HUD
		// observation never books a place or supplies a ticket to this path.
		return ClearBattleActors(world,player,sample.capsule,IsekaiCastleLadder::native_detail::FromNative(sample.capsule.position),{}) &&
			motors_[lane].Reserve(physics,*links_[lane],specs_[lane],sample.actor,sample.capsule,true,sample.mouth->direction).has_value();
	}

	struct PlayerClimbCue { LadderMouthCue state=LadderMouthCue::Hidden; LadderMouth mouth{}; };
	PlayerClimbCue ReadPlayerClimb(const EcsWorld& world,PhysicsWorld& physics,EcsEntity player,const DirectX::XMFLOAT3& feet) const {
		auto sample=SamplePlayerClimb(world,player,feet);
		if (!sample.mouth) return {};
		auto& facts=sample.facts;
		const auto mouth=*sample.mouth;
		facts.valid=facts.valid && physics.IsQueryAvailable();
		if (facts.valid && facts.canApproach) {
			const auto& spec=specs_[mouth.lane];
			const auto entry=IsekaiCastleLadder::ObserveStanding(physics,sample.actor,spec.key,sample.capsule,true);
			facts.correctSupport=entry.supportOwner && entry.supportOwner==LadderMouthSupport(spec,mouth.direction);
			facts.clear=entry.sweepClear && facts.correctSupport && ClearBattleActors(world,player,sample.capsule,entry.feet,{});
			facts.reservable=facts.clear && links_[mouth.lane]->CanReserve(spec.key,sample.actor.actor,mouth.direction,entry);
		}
		return {ClassifyLadderMouth(facts),mouth};
	}
	UseFocus ReadTraversalUse(const EcsWorld& world,EcsEntity player) const {
		if (const auto mount=Find(player))
			return links_[mount->lane]->Order(mount->ticket) ? UseFocus::Climbing : UseFocus::AwaitLanding;
		return world.TraversalLandingPending(player) ? UseFocus::AwaitLanding : UseFocus::Clear;
	}
	// Render-only binding. No invitation, ticket reissue, or movement command.
	struct LadderArtBinding { unsigned lane = 0; EcsEntity device{}; float footY = 0.f, crestY = 0.f; };
	std::optional<LadderArtBinding> ReadClimbArt(const EcsWorld& world, EcsEntity actor) const {
		if (attachedWorld_ != &world || attachedEpoch_ != world.GetWorldLifetimeEpoch()) return {};
		const auto mount = Find(actor);
		if (!mount || !Ready(mount->lane)) return {};
		const auto order = links_[mount->lane]->Order(mount->ticket);
		if (!order || order->phase != IsekaiCastleLadder::Phase::Climb) return {};
		const auto device = mount->ticket.key.device;
		const auto& spec = specs_[mount->lane];
		if (mount->ticket.channel >= spec.channelCount) return {};
		const auto& route = spec.channels[mount->ticket.channel];
		return LadderArtBinding{mount->lane, {device.id,device.generation},route.foot.y,route.crest.y};
	}
	struct SidearmArtBinding { IsekaiCastleMap::WallArcherSwap kind; float progress; };
	std::optional<SidearmArtBinding> ReadSidearmArt(const EcsWorld& world,EcsEntity actor) const {
		if (attachedWorld_!=&world || attachedEpoch_!=world.GetWorldLifetimeEpoch() || sidearmReady_.empty()) return {};
		const auto it=sidearmReady_.find(ActorArtKey(actor));
		if (it==sidearmReady_.end()) return {};
		const auto progress=it->second.Progress(artSeconds_);
		const auto* ground=world.GetGrounding(actor);
		if (!progress || !ground || !ground->grounded || !world.IsCharacterDeployed(actor)) return {};
		return SidearmArtBinding{it->second.kind,*progress};
	}
	std::optional<float> ReadArrowResupplyArt(const EcsWorld& world,EcsEntity actor) const {
		if (attachedWorld_!=&world || attachedEpoch_!=world.GetWorldLifetimeEpoch() || arrowResupply_.empty()) return {};
		const auto it=arrowResupply_.find(ActorArtKey(actor));
		if (it==arrowResupply_.end()) return {};
		const auto* stats=world.GetCombatStats(actor);
		const auto* action=world.GetCombatActionState(actor);
		const auto* ground=world.GetGrounding(actor);
		if (!stats || !action || !ground || !ground->grounded || !world.IsCharacterDeployed(actor) ||
			world.TraversalLandingPending(actor) || action->current!=EcsCombatActionId::None ||
			action->queued!=EcsCombatActionId::None || stats->hitStunRemaining>0.f) return {};
		return it->second.ProgressFor(artSeconds_,action->actionSerial,stats->deploymentRevision);
	}
	const FrontPopulation& Population() const { return population_; }
	const BattleDirectorFrame& Director() const { return director_; }
	const auto& DirectorOrders() const { return directorOrders_; }
	const auto& LadderAssaultTeams() const { return ladderSplit_.Counts(); }
	const auto& ClosingWallAssignmentNow() const { return closingWall_; }
	const auto& WingPressure() const { return wingPressure_; }
	const auto& WingGuardsAtPost() const { return wingGuardsAtPost_; }
	const auto& CourtPressure() const { return courtPressure_; }
	const auto& CourtGuardsAtPost() const { return courtGuardsAtPost_; }
	unsigned WallResponseCommitted() const { return wallResponse_.Count(); }
	const auto& EntryOrders() const { return entryOrders_; }
	unsigned GateMouthStraightOrders() const { return gateMouthStraightOrders_; }
	const auto& LadderApronOrderCounts() const { return ladderApronOrderCounts_; }
	const auto& DeckExitCounts() const { return deckExitCounts_; }
	const auto& ClearedDeckExits() const { return clearedDeckExits_; }
	const auto& StairFlowCounts() const { return stairFlowCounts_; }
	const auto& StairRecoveries() const { return stairRecoveries_; }
	const auto& StairApproachRecovery() const { return stairApproachRecovery_; }
	const auto& StairApproachSample() const { return stairApproachSample_; }
	const auto& StairOriginalApproachSample() const { return stairOriginalApproachSample_; }
	const auto& EntryMeleeHandoffs() const { return entryMelee_; }
	const auto& AssaultBowAtPost() const { return assaultBowAtPost_; }
	const auto& AssaultBowFocused() const { return assaultBowFocused_; }
	const auto& AssaultCentreFocused() const { return assaultCentreFocused_; }
	const auto& LadderBowThreatReports() const { return ladderBowThreatReports_; }
	const auto& CourtAscentQueueNow() const { return courtAscentQueue_; }
	const auto& StairFrontDefenders() const { return stairFrontDefenders_; }
	const auto& SupportRelayNow() const { return attackSupportRelay_; }
	bool SupportDispatched() const { return supportDispatched_; }
	const auto& BowForwardPresence() const { return bowForwardPresence_; }
	const auto& LadderReinforcementLimited() const { return reinforcementLimited_; }
	__declspec(noinline) void ReportLadderArrowHit(const EcsWorld& world,const EcsGameplayEvent& event) {
		using namespace IsekaiCastleLadder;
		if (!roster_ || attachedWorld_!=&world || attachedEpoch_!=world.GetWorldLifetimeEpoch() ||
			!event.hasContact || !event.actor.IsValid() || !event.target.IsValid()) return;
		const auto map=IsekaiSiegeTestMaps::Selected();
		const bool playerArrow=event.combatAction==EcsCombatActionId::PlayerShoot;
		if (playerArrow ? (map!=IsekaiSiegeTestMaps::Map::City || !roster_->IsReleased() || !event.playerArrowRelease) :
			event.combatAction!=EcsCombatActionId::EnemyShoot) return;
		const auto at=LocalPoint(event.contactPoint);
		std::optional<std::size_t> wing;
		if (const auto mounted=Find(event.target); mounted && mounted->ticket.direction==Direction::Ascend &&
			IsekaiCastleMap::LadderCoveredImpact(mounted->lane,at)) wing=mounted->lane;
		if (!wing && world.TraversalLandingPending(event.target)) {
			for (std::size_t lane=0;lane<links_.size();++lane) {
				if (!Ready(lane) || !IsekaiCastleMap::LadderCoveredImpact(lane,at)) continue;
				const auto& drop=links_[lane]->Evidence();
				if (drop.lastStop==StopReason::CombatHitReaction && drop.last.direction==Direction::Ascend &&
					drop.last.actor==Actor{event.target.id,event.target.generation}) wing=lane;
			}
		}
		const auto& actors=roster_->Actors();
		const auto& slots=roster_->Slots();
		const auto victim=std::find_if(actors.begin(),actors.begin()+kAttackerCount,[&](EcsEntity a){return Same(a,event.target);});
		if (victim==actors.begin()+kAttackerCount) return;
		bool groundReport=false;
		if (!wing && map==IsekaiSiegeTestMaps::Map::City && world.IsCharacterDeployed(*victim)) {
			const auto& slot=slots[static_cast<std::size_t>(victim-actors.begin())];
			const auto* pose=world.GetTransform(*victim);
			const auto* ground=world.GetGrounding(*victim);
			if (pose && ground && !Find(*victim) && !world.TraversalLandingPending(*victim)) {
				const auto feet=LocalPoint(pose->position);
				if (slot.role==Role::Assault)
					wing=IsekaiHighridgeLadderShelter::CityGroundThreatWing(map,feet,ground->grounded,{Ready(0),Ready(1)});
				else if (const auto* ai=world.GetSimpleEnemyAi(*victim))
					wing=IsekaiHighridgeLadderShelter::CityAssaultBowShelterWing(map,slot,feet,ground->grounded,
						ai->enabled && ai->ranged && ai->projectileKind==EcsProjectileKind::Arrow);
			}
			groundReport=wing.has_value();
		}
		if (!wing) return;
		for (std::size_t i=kAttackerCount;i<actors.size();++i) {
			if (!Same(actors[i],event.actor)) continue;
			if (playerArrow) {
				const auto* sourceStats=world.GetCombatStats(event.actor);
				const auto* targetStats=world.GetCombatStats(event.target);
				const bool defender=slots[i].player && world.GetPlayerTag(event.actor) && world.IsCharacterDeployed(event.actor) &&
					sourceStats && sourceStats->alive && sourceStats->health>0.f && sourceStats->faction==EcsCombatFaction::Player &&
					targetStats && targetStats->faction==EcsCombatFaction::Enemy;
				auto& shot=playerShelterShots_[*wing];
				if (IsekaiHighridgeLadderShelter::CanRecordCityPlayerArrow(map,groundReport,defender,
					event.playerArrowRelease.has_value(),event.creationSerial,roster_->TransientBaseline(),shot.serial)) {
					shot={event.playerArrowRelease,event.creationSerial};
					ladderGroundShelterThreats_[*wing].Observe({event.actor.id,event.actor.generation});
				}
			} else if (slots[i].role==Role::Archer && slots[i].formation==Formation::WallWalk) {
				if (groundReport) ladderGroundShelterThreats_[*wing].Observe({event.actor.id,event.actor.generation});
				else {
					ladderBowThreats_[*wing].Observe({event.actor.id,event.actor.generation});
					++ladderBowThreatReports_[*wing];
				}
			}
			return;
		}
	}
	EcsEntity LadderApproachHead(std::size_t lane,std::size_t channel) const {
		if (!roster_ || lane>=head_.size() || channel>=2) return {};
		const auto slot=head_[lane].Head(channel);
		return slot<kAttackerCount ? roster_->Actors()[slot] : EcsEntity{};
	}
	bool UpperLadderExitBlockedByPrevious(std::size_t lane,std::size_t ch) const {
		return lane<blockedUpperLadderExit_.size() && ch<blockedUpperLadderExit_[lane].size() && blockedUpperLadderExit_[lane][ch];
	}
	unsigned LadderApproachStalls(std::size_t lane) const { return head_[lane].StalledHandoffs(); }
	std::size_t ApronGoalFieldBuilds() const { return apronRoute_.GoalFieldBuildCount(); }
	std::size_t ApronGoalFieldReuses() const { return apronRoute_.GoalFieldReuseCount(); }
	unsigned LadderSiblingYieldOrders() const { return ladderSiblingYields_; }
	unsigned LadderSiblingYieldHolds() const { return ladderSiblingHolds_; }
	unsigned LadderUnreachableApproachTurns(std::size_t lane) const { return head_[lane].UnreachableHandoffs(); }
	unsigned WallArrowStock(std::size_t wing,bool cityBay=false) const {
		return ReadArrowReserveStock(wing,cityBay,
			[&](std::size_t rack) {
				if (rack<wallSupply_.size()) return wallSupply_[rack].stock.Stock();
				return armouryEnabled_ && rack==IsekaiHighridgeArmourySupply::kRack ? armoury_.stock.Stock() : 0u;
			},
			[&](std::size_t rack) {
				return rack<mistbankWallSupply_.size() ? mistbankWallSupply_[rack].Stock() : 0u;
			});
	}
	std::uint8_t VisibleWallSupplySlots(std::size_t wing,bool cityBay=false) const {
		if (wing>=wallSupply_.size()) return 0;
		const auto intact=supplySlots_[wing+(cityBay ? wallSupply_.size() : 0)];
		auto count=IsekaiCastleMap::VisibleSupplyBundles(WallArrowStock(wing,cityBay),
			cityBay ? IsekaiMistbankRearSupply::kLongWallShare : IsekaiCastleMap::kWallArrowStock);
		std::uint8_t visible=0;
		for (unsigned row=0;row<IsekaiCastleMap::kSupplyArtSlots && count;++row)
			if (intact&(1u<<row)) { visible|=static_cast<std::uint8_t>(1u<<row); --count; }
		return visible;
	}
	unsigned ArmouryArrowTransfers() const { return armouryEnabled_ ? armoury_.transfers : 0u; }
	unsigned WallArrowTransfers(std::size_t wing) const { return wallSupply_[wing].transfers; }
	struct PlayerWallSupplyView {
		std::size_t wing=0;
		IsekaiCastleMap::ManualWallSupplyCue cue{};
		bool cityBay=false; // same west/east UI, a separate round-owned rack
	};
	std::optional<PlayerWallSupplyView> ReadPlayerWallSupply(const EcsWorld& world,PhysicsWorld& physics,
		const IsekaiCastleMap::Geometry& structure,EcsEntity actor,
		bool defending,bool breached) const {
		using namespace IsekaiCastleMap;
		if (!roster_ || !roster_->IsReleased() || !defending || !world.GetPlayerTag(actor) || !world.IsCharacterDeployed(actor)) return std::nullopt;
		const auto* stats=world.GetCombatStats(actor);
		const auto* ground=world.GetGrounding(actor);
		const auto* pose=world.GetTransform(actor);
		const auto* action=world.GetCombatActionState(actor);
		if (!stats || !stats->alive || !stats->arrows.Limited() || !ground || !ground->grounded || !pose ||
			!action || action->equippedWeaponSlot!=2) return std::nullopt;
		const auto feet=LocalPoint(pose->position);
		const bool ready=stats->hitStunRemaining<=0.f && action->current==EcsCombatActionId::None &&
			action->queued==EcsCombatActionId::None && action->moveLockRemaining<=0.f && action->hitStopRemaining<=0.f;
		if (IsekaiSiegeTestMaps::Selected()==IsekaiSiegeTestMaps::Map::City) {
			if (const auto bay=IsekaiMistbankRampart::InspectSupply(feet)) {
				if (!supplyChecked_ || !supplySlots_[wallSupply_.size()+*bay]) return std::nullopt;
				// Reject a player above a different collider, never show an
				// available use prompt from the street underneath this bay.
				if (!OnNativeMistbankSupplyFloor(world,physics,structure,*bay,pose->position)) return std::nullopt;
				const auto at=WallSupplyAt(feet,IsekaiMistbankRampart::Pickup(IsekaiMistbankRampart::kAccess[*bay]));
				return PlayerWallSupplyView{*bay,at ? mistbankWallSupply_[*bay].ManualCue(true,ready,stats->arrows) :
					ManualWallSupplyCue::Approach,true};
			}
		}
		const bool rear=armouryEnabled_ && (cityArmoury_ ? IsekaiMistbankRearSupply::Inspect(feet) :
			IsekaiHighridgeArmourySupply::Inspect(feet));
		const auto wing=rear ? IsekaiHighridgeArmourySupply::kRack : WallSupplyInspectionSite(feet,breached);
		if (!rear && (wing>=wallSupply_.size() || !supplyChecked_ || !supplySlots_[wing])) return std::nullopt;
		const bool validFooting=rear ? OnNativeArmouryFloor(world,physics,structure,pose->position) :
			OnNativeWallSupplyFloor(world,physics,structure,pose->position);
		if (!rear && !validFooting) return std::nullopt;
		if (rear && cityArmoury_ && !validFooting) return std::nullopt;
		const bool atRack=rear ? AtArmouryPickup(feet) : WallSupplyAt(feet,kWallSupplySites[wing].take);
		if (!atRack) return PlayerWallSupplyView{wing,ManualWallSupplyCue::Approach};
		return PlayerWallSupplyView{wing,(rear ? armoury_ : wallSupply_[wing]).stock.ManualCue(true,ready,stats->arrows,validFooting)};
	}
	unsigned TakePlayerWallArrows(EcsWorld& world,PhysicsWorld& physics,const IsekaiCastleMap::Geometry& structure,
		EcsEntity actor,bool defending,bool breached) {
		// Refresh site, action, and footing when the key is handled; the HUD's
		// observation never authorizes a transfer itself.
		const auto view=ReadPlayerWallSupply(world,physics,structure,actor,defending,breached);
		if (!view || view->cue!=IsekaiCastleMap::ManualWallSupplyCue::Ready) return 0;
		auto* stats=world.GetCombatStats(actor);
		if (!stats) return 0;
		unsigned taken=0;
		if (view->cityBay) taken=mistbankWallSupply_[view->wing].TakeManually(true,true,stats->arrows);
		else if (view->wing==IsekaiHighridgeArmourySupply::kRack) {
			taken=armoury_.stock.TakeManually(true,true,stats->arrows);
			if (taken) ++armoury_.transfers;
		}
		else taken=wallSupply_[view->wing].stock.TakeManually(true,true,stats->arrows);
		RecordArrowResupply(world,actor,*stats,taken);
		return taken;
	}
	IsekaiCastleBattle::CounterpushNotice ReadCounterpushNotice(const EcsWorld& world) const {
		// No order from a detached or replaced physics/actor world can be shown.
		if (!roster_ || attachedWorld_!=&world || attachedEpoch_!=world.GetWorldLifetimeEpoch())
			return IsekaiCastleBattle::CounterpushNotice::None;
		return counterpush_.Notice();
	}
	void ObserveCounterpushAfterMotor(const EcsWorld& world,std::uint64_t visit,std::uint64_t step) {
		if (!TraceCounterpush() || !counterpushTraceSerial_ || !counterpush_.Front()) return;
		if (counterpush_.Recalling() && !counterpushRecallTraced_) {
			TraceCounterpushMember("recall",visit,step,{},*counterpush_.Front());
			counterpushRecallTraced_=true;
		}
		for (auto& order:counterpushFile_) {
			if (!order.actor.IsValid()) continue;
			if (!order.assignmentTraced) {
				TraceCounterpushMember("assigned",visit,step,order.actor,order.lane.front);
				order.assignmentTraced=true;
			}
			const auto* feet=world.GetTransform(order.actor);
			const auto* ground=world.GetGrounding(order.actor);
			const auto* stats=world.GetCombatStats(order.actor);
			if (!world.IsAlive(order.actor) || !world.IsCharacterDeployed(order.actor) || !feet || !ground ||
				!ground->grounded || !stats || !stats->alive || stats->health<=0.f) { order.lastGroundedStep=0; continue; }
			const auto p=LocalPoint(feet->position);
			if (!order.exitTraced && !counterpush_.Recalling() && order.lastGroundedStep &&
				step==order.lastGroundedStep+1 && IsekaiCastleMap::ObservedCounterpushExit(order.lastFeet,p,order.lane.front)) {
				TraceCounterpushMember("outside",visit,step,order.actor,order.lane.front);
				order.exitTraced=true;
			}
			if (order.exitTraced && !order.reentryTraced && counterpush_.Recalling() && order.lastGroundedStep &&
				step==order.lastGroundedStep+1) {
				if (const auto entry=IsekaiCastleMap::ObservedCounterpushReentry(order.lastFeet,p)) {
					TraceCounterpushMember("return_entry",visit,step,order.actor,*entry);
					order.reentryTraced=true;
				}
			}
			if (order.exitTraced && !order.returnTraced && counterpush_.Recalling() &&
				IsekaiCastleMap::CounterpushReturnedToCourt(p,true,order.inbound)) {
				TraceCounterpushMember("court",visit,step,order.actor,order.inbound.value_or(order.lane.front));
				order.returnTraced=true;
			}
			order.lastFeet=p;
			order.lastGroundedStep=step;
		}
	}
	void WitnessCounterpushMeleeDamage(const EcsWorld& world,const EcsGameplayEvent& event,std::uint64_t step) {
		if (!roster_ || !TraceCounterpush() || !counterpush_.Front() || counterpush_.Recalling() ||
			event.combatAction!=EcsCombatActionId::EnemyAttack || event.impactDelivery!=EcsImpactDelivery::Melee) return;
		const auto& actors=roster_->Actors();
		const auto defender=std::find_if(counterpushFile_.begin(),counterpushFile_.end(),[&](const CounterpushOrder& o) {
			return o.exitTraced && !o.hitTraced && Same(o.actor,event.actor);
		});
		if (defender==counterpushFile_.end() || defender->lastGroundedStep!=step ||
			!IsekaiCastleMap::CounterpushThreat(defender->lastFeet,defender->lane.front)) return;
		if (std::none_of(actors.begin(),actors.begin()+kAttackerCount,[&](EcsEntity a) { return Same(a,event.target); })) return;
		const auto* target=world.GetTransform(event.target);
		if (!target || !IsekaiCastleMap::CounterpushThreat(LocalPoint(target->position),defender->lane.front)) return;
		std::printf("[CloudbreakCounterpushDamage] visit=%llu sortie=%u step=%llu actor=%u:%u target=%u:%u event=%llu hp=%.3f->%.3f\n",
			static_cast<unsigned long long>(event.domainVisit),counterpushTraceSerial_,static_cast<unsigned long long>(step),
			event.actor.id,event.actor.generation,event.target.id,event.target.generation,
			static_cast<unsigned long long>(event.sequence),event.healthBefore,event.healthAfter);
		defender->hitTraced=true;
	}
	void WitnessWallSupplyArrowDamage(const EcsGameplayEvent& event,std::uint64_t nativeStep) {
		if (!roster_ || !TraceLadderBlockers() || event.combatAction!=EcsCombatActionId::EnemyShoot) return;
		for (std::size_t i=kAttackerCount;i<wallSupplyShotWitness_.size();++i) {
			auto& proof=wallSupplyShotWitness_[i];
			if (!proof || event.creationSerial<=proof || !Same(roster_->Actors()[i],event.actor)) continue;
			std::printf("[CloudbreakWallSupplyShot] step=%llu actor=%u:%u target=%u:%u event=%llu release=%llu returnBaseline=%llu hp=%.3f->%.3f\n",
				static_cast<unsigned long long>(nativeStep),event.actor.id,event.actor.generation,event.target.id,event.target.generation,
				static_cast<unsigned long long>(event.sequence),static_cast<unsigned long long>(event.creationSerial),
				static_cast<unsigned long long>(proof),event.healthBefore,event.healthAfter);
			proof=0;
			break;
		}
	}
	void WitnessWallArcherSwordDamage(const EcsGameplayEvent& event,std::uint64_t nativeStep) {
		if (!roster_ || !TraceLadderBlockers() || wallSidearmTraceCount_>=96u ||
			event.impactDelivery!=EcsImpactDelivery::Melee || event.combatAction!=EcsCombatActionId::EnemyAttack) return;
		const auto& actors=roster_->Actors();
		for (std::size_t i=kAttackerCount;i<actors.size();++i) {
			if (!wallSidearms_[i].decision.sword || !Same(actors[i],event.actor)) continue;
			++wallSidearmTraceCount_;
			std::printf("[CloudbreakArcherSidearmHit] step=%llu actor=%u:%u target=%u:%u event=%llu hp=%.3f->%.3f\n",
				static_cast<unsigned long long>(nativeStep),event.actor.id,event.actor.generation,
				event.target.id,event.target.generation,static_cast<unsigned long long>(event.sequence),
				event.healthBefore,event.healthAfter);
			break;
		}
	}
	void WitnessCrestCoverDamage(const EcsWorld& world,const Slot& slot,const EcsGameplayEvent& event,
		std::uint64_t nativeStep) {
		using namespace IsekaiCastleMap;
		if (!TraceLadderBlockers() || event.combatAction!=EcsCombatActionId::EnemyShoot) return;
		const auto lane=AssaultBowWing(slot);
		if (!lane || !IsCrestCoverPost(slot.formationIndex,true) || !Ready(*lane)) return;
		const auto ch=SelectCrestCover(*lane,slot.formationIndex);
		if (ch>=crestCover_[*lane].size()) return;
		auto& plan=crestCover_[*lane][ch];
		if (!plan.announced || plan.hitReported || !Same(plan.target,event.target)) return;
		const auto current=links_[*lane]->Occupant(ch);
		if (!current || !SameCrestCoverTicket(*current,plan.rider)) return;
		const auto order=links_[*lane]->Order(*current);
		const auto* rider=world.GetTransform({current->actor.id,current->actor.generation});
		if (!order || !rider) return;
		plan.hitReported=true;
		std::printf("[CloudbreakCrestCoverHit] lane=%zu channel=%zu round=%llu ticket=%llu step=%llu frontlineStep=%llu phase=%u rider=%u:%u riderY=%.4f shooter=%u:%u defender=%u:%u projectile=%llu damage=%.3f\n",
			*lane,ch,static_cast<unsigned long long>(current->key.round),static_cast<unsigned long long>(current->serial),
			static_cast<unsigned long long>(nativeStep),static_cast<unsigned long long>(entryContactStep_),
			static_cast<unsigned>(order->phase),current->actor.id,current->actor.generation,rider->position.y,
			event.actor.id,event.actor.generation,event.target.id,event.target.generation,
			static_cast<unsigned long long>(event.creationSerial),event.healthBefore-event.healthAfter);
	}

	void Tick(EcsWorld& world, PhysicsWorld& physics, const BattleRoster& roster, const BattleWorks& works,
		const IsekaiCastleMap::Geometry& structure,bool rubbleOpen, float dt,
		const std::vector<IsekaiCastleRift::Passage>& passages={},bool wallRevisionChanged=false) {
		if (!roster.IsReleased() || !std::isfinite(dt) || dt <= 0.f) return;
		ReleaseDropOrders(world);
		curtainChanged_|=wallRevisionChanged;
		if (!supplyChecked_ || wallRevisionChanged) RefreshWallSupply(world,structure,roster);
		artSeconds_+=dt;
		for (auto it=sidearmReady_.begin();it!=sidearmReady_.end();) {
			if (!it->second.Progress(artSeconds_)) it=sidearmReady_.erase(it);
			else ++it;
		}
		for (auto it=arrowResupply_.begin();it!=arrowResupply_.end();) {
			if (!it->second.Progress(artSeconds_)) it=arrowResupply_.erase(it);
			else ++it;
		}
		for (auto& threats:ladderBowThreats_) threats.Advance(dt);
		for (auto& threats:ladderGroundShelterThreats_) threats.Advance(dt);
		for (auto& threats:ladderLandingThreats_) threats.Advance(dt);
		const auto groundContactStep=++entryContactStep_;
		const auto& actors = roster.Actors();
		const auto& slots = roster.Slots();
		const Approaches approaches{{works.CanCommitLadderApproach(world,0),works.CanCommitLadderApproach(world,1)},
			works.GateVerifiedOpen(),rubbleOpen};
		for (std::size_t i=0;i<links_.size();++i) {
			if (links_[i] && links_[i]->Open() && links_[i]->Key() == works.Dock(i).spec.key &&
				!(specs_[i].key == links_[i]->Key())) {
				specs_[i] = works.Dock(i).spec;
				tacticTime_=0.f;
			}
			if (!links_[i]) continue;
			for (std::size_t channel=0;channel<IsekaiCastleLadder::MaxChannels;++channel) {
				const auto ticket=links_[i]->Occupant(channel);
				if (!ticket) continue;
				const EcsEntity actor{ticket->actor.id,ticket->actor.generation};
				const auto* stats=world.GetCombatStats(actor);
				if (world.IsAlive(actor) && world.IsCharacterDeployed(actor) && (!stats || stats->alive)) continue;
				// A culled or redeployed rider may never reach the motor
				// detach callback. Release only on authoritative absence/death.
				links_[i]->Cancel(*ticket,IsekaiCastleLadder::StopReason::LostActor);
				links_[i]->ConsumeDrop(*ticket);
			}
		}
		const auto squared = [](float a) { return a*a; };
		std::array<Member,kRosterSize> members{};
		FrontPopulation current{};
		bowForwardPresence_={};
		std::array<unsigned,2> settledFrontDefenders{};
		std::array<bool,2> attackersOnFront{};
		std::array<unsigned,2> wallPressure{};
		std::array<IsekaiHighridgeSideStairs::TreadSpan,IsekaiHighridgeSideStairs::kCount> sideTreadOccupants{};
		std::array<std::optional<std::size_t>,kRosterSize> sideTreadLane{};
		std::optional<IsekaiCastleMap::Point> settledWallDefender;
		std::optional<IsekaiCastleMap::Point> perimeterDefender;
		std::optional<std::pair<std::size_t,std::size_t>> roomDefender; // current roster index, authored room
		const auto map=IsekaiSiegeTestMaps::Selected();
		const bool highridge=map==IsekaiSiegeTestMaps::Map::Castle;
		const bool mistbank=map==IsekaiSiegeTestMaps::Map::City;
		const bool keepGroundCrossing=IsekaiCastleMap::UsesCertifiedGroundCrossing(map);
		static const IsekaiMistbankRampart::WalkCourse intactCityWall{false},breachedCityWall{true};
		const auto& cityWallCourse=rubbleOpen ? breachedCityWall : intactCityWall;
		std::array<unsigned,IsekaiMistbankRampart::kAccess.size()> citySupplyOccupants{};
		const auto* perimeter=highridge ? &IsekaiHighridgePerimeter::For(rubbleOpen) : nullptr;
		bool settledCourtThreat=false, settledCourtDefender=false;
		std::optional<std::size_t> cityCourtBowTarget;
		std::array<bool,kDefenderCount> cityCourtBowTargets{};
		std::array<bool,kAttackerCount> cityCourtBowReady{};
		bool attackerInArmoury=false;
		for (std::size_t i=0; i<actors.size(); ++i) {
			const auto* hp = world.GetCombatStats(actors[i]);
			const auto* pose = world.GetTransform(actors[i]);
			if (!hp || !hp->alive || !(hp->health > 0.f) || !pose || !world.IsCharacterDeployed(actors[i])) {
				if (i<kAttackerCount) { deckExits_[i].reset(); lipWalks_[i]={}; sideStairWallGoals_[i]=0; }
				continue;
			}
			auto* ai = world.GetSimpleEnemyAi(actors[i]);
			if (ai && !ai->ranged && ai->meleeDefenseTargetLimit.upperGap.enabled!=rubbleOpen) {
				using namespace IsekaiCastleMap;
				ai->meleeDefenseTargetLimit.upperGap={rubbleOpen,kWorldOriginX+kBreachBay.lower.x,
				kWorldOriginX+kBreachBay.upper.x,kWallWalkY-.18f,kWorldOriginZ+kFrontOuterZ,kWorldOriginZ+kCourtStairFront};
				ai->targetRefreshTimer=0.f;
			}
			const auto* support=world.GetGrounding(actors[i]);
			const bool grounded=support && support->grounded;
			const bool traversing=Find(actors[i]).has_value() || (!grounded && world.TraversalLandingPending(actors[i]));
			const auto local=LocalPoint(pose->position);
			const auto standing=ReadFrontPresence(local,grounded,traversing,rubbleOpen,perimeter,mistbank);
			if (perimeter && grounded && !traversing && standing.place==FrontPlace::Transit && !standing.stair)
				if (const auto lane=IsekaiHighridgePerimeter::GroundedSideTreadLane(local)) {
					sideTreadLane[i]=lane;
					sideTreadOccupants[*lane].Observe(IsekaiSiegeCastleDetail::kStairs[*lane].side*local.x,i);
				}
			if (i<kAttackerCount && grounded && standing.place!=FrontPlace::Wall) sideStairWallGoals_[i]=0;
			members[i] = {pose->position,ai,true,grounded && !traversing,traversing,standing};
			AccumulateFrontPresence(current,slots[i].side,standing,
				slots[i].role==Role::Assault && !slots[i].player && ai && ai->enabled);
			using namespace IsekaiCastleMap;
			if (slots[i].side == Side::Attackers) {
				if (armouryEnabled_ && standing.place==FrontPlace::Court && grounded && !attackerInArmoury &&
					(cityArmoury_ ? IsekaiMistbankRearSupply::InRoom(local) :
						IsekaiHighridgeArmourySupply::InRoom(local))) attackerInArmoury=true;
				if ((standing.place==FrontPlace::Court || standing.place==FrontPlace::Wall) && HasAssaultBowPost(slots[i]))
					++bowForwardPresence_[standing.place==FrontPlace::Court ? 0u : 1u];
				if (standing.place==FrontPlace::Wall) ++wallPressure[StairForDeckX(local.x,rubbleOpen)-1];
				if (const auto wing=FrontWallThreatWing(local,standing,rubbleOpen)) attackersOnFront[wing-1]=true;
				if (standing.place==FrontPlace::Court && (highridge || mistbank || OnCourtyardResponseFloor(local,grounded)))
					settledCourtThreat=true;
			}
			else {
				if (standing.place==FrontPlace::Wall) {
					if (current.defenders==1 && grounded && (perimeter ? perimeter->OnExtendedDeck(local) :
						mistbank ? IsekaiMistbankRampart::OnDeck(local) : OnSideOrRearCurtain(local))) perimeterDefender=local;
					if (!settledWallDefender) settledWallDefender=local;
					if (const unsigned lane=SplitFrontStair(local)) ++settledFrontDefenders[lane-1];
					if (mistbank && members[i].grounded)
						if (const auto bay=IsekaiMistbankRampart::InspectSupply(local)) ++citySupplyOccupants[*bay];
				}
				else if (standing.place==FrontPlace::Court && (highridge || mistbank || OnCourtyardResponseFloor(local,grounded))) {
					settledCourtDefender=true;
					if (mistbank && members[i].grounded && IsekaiMistbankDistrict::OnFloor(local)) {
						const auto* hurtbox=world.GetHurtbox(actors[i]);
						if (hurtbox && hurtbox->enabled) {
							cityCourtBowTarget=i;
							cityCourtBowTargets[i-kAttackerCount]=true;
						}
					}
					if (const auto room=highridge || mistbank ? std::nullopt : GroundedClosingRoom(local,true)) {
						const auto* hurtbox=world.GetHurtbox(actors[i]);
						if (hurtbox && hurtbox->enabled) roomDefender=std::pair{i,*room};
					}
				}
			}
		}
		if (population_.attackers != current.attackers || population_.defenders != current.defenders) quietSeconds_=0.f;
		else quietSeconds_ = (std::min)(60.f,quietSeconds_+dt);
		population_ = current;
		const auto closing = SelectClosingOrders(current, quietSeconds_);
		attackSupportRelay_.Observe(current,approaches.gateOpen || approaches.rubbleOpen,dt);
		// An order once committed survives a subsequent casualty; otherwise a
		// mid-route counter reset could leave a group stuck at the alignment marker.
		supportDispatched_ = supportDispatched_ || closing.marchSupport || attackSupportRelay_.Commit();
		ReadCourtAscentQueue(members,settledFrontDefenders);
		const Approaches verified{{approaches.ladderGear[0] && Ready(0),approaches.ladderGear[1] && Ready(1)},
			approaches.gateOpen,approaches.rubbleOpen};
		const bool bothGroundApproaches=verified.gateOpen && verified.rubbleOpen;
		const bool secondGroundApproachOpened=bothGroundApproaches && !bothGroundApproachesLive_;
		bothGroundApproachesLive_=bothGroundApproaches;
		RefreshCrestCover(world,actors,members,verified,dt);
		std::array<bool,2> stalled{};
		for (std::size_t lane=0;lane<stalled.size();++lane)
			stalled[lane]=ladderWorkStalls_[lane].Observe(dt,works.HoldsUnopenedLadder(world,lane),verified.ladderGear[lane]);
		const AssaultRoutes entryRoutes{approaches,verified,works.CanKeepGateAssault(world),supportDispatched_,
			works.ReadAttackEngineeringWork(world,roster),works.GateOpeningPending(world),stalled,attackSupportRelay_.Probe()};
		director_=ReadBattleDirector(current,entryRoutes,closing);
		for (std::size_t i=0;i<divertedLadders_.size();++i) if (const auto prior=divertedLadders_[i]) {
			const auto& member=members[i];
			if (!member.alive || verified.gateOpen || verified.rubbleOpen || !IsOpenLadderEntry(*prior,entryRoutes) ||
				(member.grounded && (member.standing.place==FrontPlace::Court || member.standing.place==FrontPlace::Wall)))
				divertedLadders_[i].reset();
		}
		std::array<std::optional<IsekaiCastleMap::Point>,kAttackerCount> courtExitGoals{};
		std::array<bool,kAttackerCount> groundDispersal{};
		for (std::size_t i=0;i<marchingGround_.size();++i) if (const auto path=marchingGround_[i]) {
			const auto& member=members[i];
			if (!member.alive || !IsOpenGroundEntry(*path,verified) ||
				(member.grounded && member.standing.place==FrontPlace::Wall)) {
				marchingGround_[i].reset();
			} else if (IsekaiCastleMap::MayRefreshGroundAssaultOrder(*path,secondGroundApproachOpened,
				member.grounded && member.standing.place==FrontPlace::Outside,LocalPoint(member.feet),keepGroundCrossing)) {
				marchingGround_[i].reset();
				groundApronIntents_[i]={};
			} else if (member.grounded && member.standing.place==FrontPlace::Court) {
				using namespace IsekaiCastleMap;
				const auto front=*path==Approach::Gate ? CourtFront::Gate : CourtFront::WestBreach;
				courtExitGoals[i]=GroundEntryCourtExit(LocalPoint(member.feet),front,true,true);
				if (!courtExitGoals[i] && keepGroundCrossing && !slots[i].player) {
					const auto feet=LocalPoint(member.feet);
					const bool open=IsOpenGroundEntry(*path,verified);
					courtExitGoals[i]=mistbank ? IsekaiCastleGroundDispersal::ContinueOnVerifiedFloor(
						feet,true,open,member.grounded,slots[i].sideIndex,front,
						IsekaiMistbankDistrict::OnFloor,IsekaiMistbankDistrict::FloorY) :
						IsekaiHighridgeGateDispersal::ContinueInside(feet,true,open,member.grounded,slots[i].sideIndex,front);
					groundDispersal[i]=courtExitGoals[i].has_value();
				}
				if (!courtExitGoals[i]) marchingGround_[i].reset();
			}
		}
		if (verified.gateOpen) for (std::size_t i=0;i<courtExitGoals.size();++i) {
			const auto& member=members[i];
			if (courtExitGoals[i] || marchingGround_[i] || slots[i].player ||
				!member.ai || !member.ai->enabled || !member.grounded ||
				member.standing.place!=FrontPlace::Court) continue;
			using namespace IsekaiCastleMap;
			// Contact can displace a real soldier out of the assigned gate
			// lane. On the leaf shoulder, complete the local exit even if
			// the previous entry token was retired. Never apply to doorways
			// elsewhere, air, defenders, a closed gate, or an occupied stair.
			const auto local=LocalPoint(member.feet);
			if (!InGateShoulder(local)) continue;
			courtExitGoals[i]=GroundEntryCourtExit(local,CourtFront::Gate,true,true);
			if (courtExitGoals[i]) marchingGround_[i]=Approach::Gate;
		}
		std::array<std::optional<Approach>,kAttackerCount> groundCrossings{};
		if (keepGroundCrossing) for (std::size_t i=0;i<groundCrossings.size();++i) {
			const auto& member=members[i];
			if (marchingGround_[i] && !slots[i].player)
				groundCrossings[i]=IsekaiCastleMap::CommittedGroundAssaultOrder(marchingGround_[i],verified,
					LocalPoint(member.feet),member.grounded,courtExitGoals[i].has_value());
		}
		const std::array carriage{works.ObserveLadder(world,0),works.ObserveLadder(world,1)};
		LadderAssaultSplit::States splitStates{};
		for (std::size_t lane=0;lane<splitStates.size();++lane) if (const auto& read=carriage[lane]) {
			using Phase=BattleWorks::LadderPhase;
			const bool working=read->phase==Phase::Raising || read->phase==Phase::Verifying ||
				(read->phase==Phase::Advancing && (read->advance>0.f || read->crewAtPost>=2));
			splitStates[lane]=ReadLadderAssaultState(entryRoutes,lane,working);
		}
		const auto oldLimits=reinforcementLimited_;
		for (std::size_t lane=0;lane<links_.size();++lane) {
			const auto& seen=links_[lane]->Evidence();
			const bool rangedPressure=ascentPressure_[lane].Observe(verified.ladderGear[lane],
				seen.ascended,seen.ascentCombatDrops,dt);
			reinforcementLimited_[lane]=splitStates[lane]==LadderAssaultState::Open && rangedPressure;
		}
		const auto reachesGroundEntry=[&](IsekaiCastleMap::Point feet) {
			using namespace IsekaiCastleMap;
			return OnGroundEntryThroat(feet,CourtFront::Gate,verified.gateOpen) ||
				OnGroundEntryThroat(feet,CourtFront::WestBreach,verified.rubbleOpen);
		};
		IsekaiCastleMap::LadderApronRoute::Obstacles apronSolids{};
		const auto apronBox=[&](EcsEntity body) -> std::optional<IsekaiCastleMap::Bounds> {
			const auto* pose=world.GetTransform(body);
			const auto* solid=world.GetCollider(body);
			if (!pose || !solid || !solid->enabled || solid->isTrigger || solid->shape!=EcsColliderShape::Box) return {};
			const auto root=LocalPoint(pose->position);
			const auto& c=solid->center;
			const auto& h=solid->halfExtents;
			return IsekaiCastleMap::MarchHull(root,pose->rotationEulerRadians.x,{c.x,c.y,c.z},{h.x,h.y,h.z});
		};
		apronSolids[2]=apronBox(works.AttackerWork());
		if (apronSolids[2] && works.CinderInTransit(world)) {
			// Preserve an open path for the nose, but let infantry cross
			// behind the actual moving hull. This does not replace physics.
			apronSolids[2]->upper.z=(std::max)(apronSolids[2]->upper.z,IsekaiCastleMap::kGateArc.Footprint().upper.z);
		}
		apronSolids[3]=apronBox(works.Ram());
		const auto ramTransit=works.RamInTransit(world);
		IsekaiCastleMap::AppendFieldScreens(apronSolids,map);
		for (std::size_t lane=0;lane<carriage.size();++lane) if (carriage[lane]) {
			using Phase=BattleWorks::LadderPhase;
			const auto phase=carriage[lane]->phase;
			const auto* body=world.GetCollider(carriage[lane]->device);
			const bool movingHull=body && body->enabled && phase!=Phase::Destroyed && carriage[lane]->raise<1.f;
			if (phase!=Phase::Destroyed) apronSolids[lane]=apronBox(carriage[lane]->device);
			if (apronSolids[lane] && movingHull) {
				const auto feet=LocalPoint(carriage[lane]->feet);
				const bool approachingDock=phase==Phase::Stowed || phase==Phase::Advancing ||
					phase==Phase::Raising || phase==Phase::Verifying;
				apronSolids[lane]=approachingDock ?
					IsekaiCastleMap::ReserveLadderMarchLane(*apronSolids[lane],feet,IsekaiCastleMap::kClimbingRoutes[lane].foot) :
					IsekaiCastleMap::KeepLadderCrewLanes(*apronSolids[lane],feet);
			}
		}
		// Publish the live cart rear with a walking reservation to its dock.
		// Walking traffic yields to the reserved route; it cannot veto the cart.
		// Only the identical, immutable corner visibility graph survives a step.
		auto& apronRoute=apronRoute_;
		apronRoute.UpdateObstacles(apronSolids);
		const bool keepRamCrossing=ramTransit && apronSolids[3];
		if (ramTransit) ramMusterRoute_.Update(apronSolids);
		if (keepRamCrossing) ramCrossRoute_.Update(apronSolids,apronSolids[3]->lower.z);
		if (riftOrders_ || !passages.empty())
			PrepareRiftOrders(world,roster,works,structure,members,apronSolids,groundCrossings,courtExitGoals,passages,dt,wallRevisionChanged);
		splitRefresh_-=dt;
		const bool refreshSplit=splitRefresh_<=0.f || splitStates!=lastSplitStates_ || reinforcementLimited_!=oldLimits;
		if (refreshSplit) {
			const auto old=lastSplitStates_;
			lastSplitStates_=splitStates;
			splitRefresh_=.40f;
			const bool any=splitStates[0]!=LadderAssaultState::Unavailable || splitStates[1]!=LadderAssaultState::Unavailable;
			if (any) {
				LadderAssaultSplit::Candidates candidates{};
				for (std::size_t i=0;i<candidates.size();++i) {
					const auto& m=members[i];
					if (!m.alive || !m.grounded || m.standing.place!=FrontPlace::Outside || !m.ai || !m.ai->enabled) continue;
					const auto feet=LocalPoint(m.feet);
					candidates[i]={feet,!HasRiftOrder(i) && !groundCrossings[i] && !reachesGroundEntry(feet)};
				}
				ladderSplit_.Plan(splitStates,slots,candidates,reinforcementLimited_);
			} else ladderSplit_={};
			if (splitStates!=old) tacticTime_=0.f;
		}
		const auto assaultArcher=[&](std::size_t i) { return highridge && IsekaiCastleMap::HasAssaultBowPost(slots[i]); };
		// Mistbank shares only the close-defense policy, not Highridge's fixed
		// firing positions, spacing or bow pace.
		const auto assaultBowSelfDefense=[&](std::size_t i) {
			return (highridge || mistbank) && IsekaiCastleMap::HasAssaultBowPost(slots[i]);
		};
		const auto availableToClose=[&](std::size_t i) {
			const auto& slot=slots[i];
			const auto& m=members[i];
			return !HasRiftOrder(i) && !slot.player && !assaultArcher(i) && m.alive && m.grounded && m.ai && m.ai->enabled && !m.ai->ranged &&
				(slot.role==Role::Assault || CanFollowSupportOrders(slot,entryRoutes)) &&
				m.standing.place==FrontPlace::Outside && !groundCrossings[i] && !reachesGroundEntry(LocalPoint(m.feet)) &&
				!works.OwnStationOrder(world,actors[i]) &&
				!(mistbank && assaultBowSelfDefense(i) && wallSidearms_[i].decision.sword);
		};
		const auto priorClosing=closingWall_;
		if (closingWall_ && (!HasClosingWallFront(current) || !verified.ladderGear[closingWall_->lane] ||
			!availableToClose(closingWall_->actor))) closingWall_.reset();
		const bool needsDetachment=NeedsClosingWallAssault(current,quietSeconds_) &&
			ladderSplit_.Counts()[0]==0 && ladderSplit_.Counts()[1]==0;
		if (refreshSplit && (verified.gateOpen || verified.rubbleOpen) &&
			(closingWall_ || needsDetachment)) {
			std::array<bool,2> open{};
			std::array<std::optional<IsekaiCastleMap::Point>,2> mouths{};
			for (std::size_t lane=0;lane<mouths.size();++lane) {
				if (!verified.ladderGear[lane]) continue;
				for (std::size_t ch=0;ch<2;++ch) {
					if (links_[lane]->ReadApproachAccess(specs_[lane].key,ch,Direction::Ascend)==Access::Unavailable) continue;
					const auto& feet=specs_[lane].channels[ch].lowerLanding;
					mouths[lane]=LocalPoint({feet.x,feet.y,feet.z});
					open[lane]=true;
					break;
				}
			}
			apronRoute.WithApproachCosts(mouths,[&](auto costAt) {
				if (closingWall_) {
					const auto cost=costAt(LocalPoint(members[closingWall_->actor].feet));
					if (!open[closingWall_->lane] || !std::isfinite(cost[closingWall_->lane])) closingWall_.reset();
				}
				if (!closingWall_ && needsDetachment)
					closingWall_=SelectClosingWallAssault(open,[&](std::size_t i) -> std::optional<std::array<float,2>> {
						if (!availableToClose(i)) return {};
						return costAt(LocalPoint(members[i].feet));
					});
			});
		}
		if (priorClosing!=closingWall_) tacticTime_=0.f;
		const auto entryFor = [&](std::size_t i) -> std::optional<Approach> {
			if (HasRiftOrder(i)) return {};
			if (i<groundCrossings.size() && groundCrossings[i]) return groundCrossings[i];
			const auto marching=i<marchingGround_.size() ? marchingGround_[i] : std::nullopt;
			if (closingWall_ && i==closingWall_->actor) return static_cast<Approach>(closingWall_->lane);
			const auto flank=ladderSplit_.Order(i,splitStates);
			const auto eligible=flank && members[i].standing.place==FrontPlace::Outside &&
				!reachesGroundEntry(LocalPoint(members[i].feet)) ? flank : std::nullopt;
			return director_.EntryFor(slots[i],marching,
				i<divertedLadders_.size() ? divertedLadders_[i] : std::nullopt,eligible);
		};
		const auto readSupportAt=[&](const DirectX::XMFLOAT3& feet) -> PhysicsRaycastHit {
			PhysicsRaycastRequest ray{};
			ray.origin={feet.x,feet.y+.12f,feet.z};
			ray.direction={0,-1,0}; ray.maxDistance=.27f;
			ray.filter.includeTriggers=ray.filter.includeCharacters=false;
			const auto hit=physics.Raycast(ray);
			if (!hit.hit || hit.role!=PhysicsColliderRole::Ground || !(hit.normal.y>=.8f) ||
				!(std::fabs(hit.position.y-feet.y)<=.12f) ||
				(hit.ownerKey!=IsekaiCastleMap::kTerrainOwner && !structure.OwnsGround(world,hit.ownerKey))) return {};
			return hit;
		};
		const auto readStairGround=[&](const Member& m) -> PhysicsRaycastHit {
			return m.grounded ? readSupportAt(m.feet) : PhysicsRaycastHit{};
		};
		ObserveDeckDrops(world,roster,works,members,passages,readStairGround);
		bool exteriorUpdated=false;
		const auto readCityExteriorLeg=[&](std::size_t index) -> std::optional<IsekaiCastleMap::Point> {
			using namespace IsekaiMistbankExteriorRecovery;
			const auto& m=members[index];
			const auto footing=readStairGround(m);
			float radius=0.f,height=0.f;
			if (!footing.hit || footing.ownerKey!=IsekaiCastleMap::kTerrainOwner ||
				!world.TryGetCharacterBodyCapsule(actors[index],radius,height)) return {};
			if (!mistbankExterior_) mistbankExterior_=std::make_unique<Guide>(Guide::Obstacles{});
			if (!exteriorUpdated) {
				mistbankExterior_->UpdateObstacles(Obstacles(apronSolids));
				exteriorUpdated=true;
			}
			return Next(*mistbankExterior_,LocalPoint(m.feet),true,true,radius);
		};
		ladderApronOrderCounts_={};
		std::array<std::optional<bool>,2> ladderShelterProof{};
		enum class ApronOrder { Unreachable, Detour, Direct, SiblingYield, SiblingHold };
		using Arrival = IsekaiLocalStationArrival::Mode;
		const auto orderLadderApron=[&](std::size_t actor,EcsSimpleEnemyAiComponent& ai,DirectX::XMFLOAT3 feet,
			IsekaiCastleMap::Point goal,Arrival arrival=Arrival::Standard,
			const IsekaiCastleMap::LadderSiblingCorridor* sibling=nullptr,
			const IsekaiCastleMap::LadderApronWalkLeg* nativeYield=nullptr) {
			const auto from=LocalPoint(feet);
			auto& intent=ladderApronIntents_[actor];
			if (!IsekaiCastleMap::LadderApronRoute::OnApron(from)) {
				intent={};
				// This also serves early reserve-crew posts that run before the
				// generic assault dispatch. A remote detour never grants a ticket.
				if (IsekaiMistbankExteriorRecovery::NeedsAttackHandoff(map,from)) {
					if (const auto next=readCityExteriorLeg(actor)) {
						const auto p=IsekaiCastleMap::ToWorld(*next);
						Order(ai,{p.x,p.y,p.z},Arrival::FinalAlignment);
						return ApronOrder::Detour;
					}
					ai.localStationActive=false;
					return ApronOrder::Unreachable;
				}
				// Near-wall/inside walking outside the apron keeps its old rule.
				const auto target=IsekaiCastleMap::ToWorld(goal);
				Order(ai,{target.x,feet.y,target.z});
				return ApronOrder::Direct;
			}
			const auto applyYield=[&](IsekaiCastleMap::LadderApronWalkLeg leg) -> std::optional<ApronOrder> {
				using IsekaiCastleMap::LadderApronWalk;
				if (leg.kind==LadderApronWalk::Hold) {
					Order(ai,feet);
					++ladderSiblingHolds_;
					return ApronOrder::SiblingHold;
				}
				if (leg.kind==LadderApronWalk::Yield) {
					const auto target=IsekaiCastleMap::ToWorld(leg.target);
					Order(ai,{target.x,feet.y,target.z});
					++ladderSiblingYields_;
					return ApronOrder::SiblingYield;
				}
				return {};
			};
			if (nativeYield) if (const auto applied=applyYield(*nativeYield)) return *applied;
			const auto next=keepRamCrossing ? ramCrossRoute_.TrafficLeg(from,goal,static_cast<unsigned>(actor)) :
				intent.Step(apronRoute,from,goal);
			if (!next) { ++ladderApronOrderCounts_[1]; Order(ai,feet); return ApronOrder::Unreachable; }
			if (sibling) if (const auto applied=applyYield(
				IsekaiCastleMap::ProtectLadderWalkingLeg(apronRoute,from,*next,sibling))) return *applied;
			const auto target=IsekaiCastleMap::ToWorld(*next);
			const bool direct=next->x==goal.x && next->z==goal.z;
			Order(ai,{target.x,feet.y,target.z},direct ? arrival : Arrival::Standard);
			if (!direct) ++ladderApronOrderCounts_[0];
			return direct ? ApronOrder::Direct : ApronOrder::Detour;
		};
		const auto tryScreenSeat=[&](std::size_t i,std::size_t lane,EcsSimpleEnemyAiComponent& ai) {
			using namespace IsekaiHighridgeLadderShelter;
			const auto* screen=QueueScreen(map,lane);
			if (!screen) return false;
			const Actor actor{actors[i].id,actors[i].generation};
			auto& seat=ladderShelters_[lane];
			if (!seat.Allows(actor)) return false;
			const auto shelter=FieldScreenShelter(*screen);
			auto& proof=ladderShelterProof[lane];
			const auto read=[&](Actor source) { return ReadLadderShelter(world,physics,structure,*screen,shelter,source,mistbank,
				playerShelterShots_[lane].release); };
			if (!proof.has_value()) {
				const auto& ground=ladderGroundShelterThreats_[lane];
				const auto& climbing=ladderBowThreats_[lane];
				proof=mistbank ? FirstUsableShelterEvidence(
					{ground.ForPost(0),ground.ForPost(1),climbing.ForPost(0),climbing.ForPost(1)},read) :
					read(climbing.ForPost(0)).value_or(false);
			}
			if (!*proof || orderLadderApron(i,ai,members[i].feet,shelter,Arrival::FinalAlignment)==ApronOrder::Unreachable)
				return false;
			seat.Refresh(actor);
			return true;
		};
		// Rank approach lanes at a slower decision cadence, then keep using
		// native consecutive movement observations each fixed step.
		tacticTime_ -= dt;
		if (const auto signature=EntryFactsKey(entryRoutes); signature!=lastEntryFacts_) {
			lastEntryFacts_=signature;
			tacticTime_=0.f;
		}
		// Finishing the traversal frees the native ticket, not necessarily the
		// landing. Track only live, grounded predecessors still clearing their
		// own exit. Hostile blockers still use ordinary combat/native contact.
		blockedUpperLadderExit_={};
		for (std::size_t i=0;i<deckExits_.size();++i) if (const auto& exit=deckExits_[i]) {
			const auto& member=members[i];
			const auto lane=exit->wing, ch=exit->channel;
			if (lane>=links_.size() || ch>=2 || !verified.ladderGear[lane] || blockedUpperLadderExit_[lane][ch] ||
				!member.grounded || member.standing.place!=FrontPlace::Wall) continue;
			const auto& spec=specs_[lane];
			if (ch>=spec.channelCount) continue;
			auto localChannel=spec.channels[ch];
			const auto localize=[](Point p) -> Point {
				const auto local=LocalPoint({p.x,p.y,p.z});
				return {local.x,local.y,local.z};
			};
			localChannel.crest=localize(localChannel.crest);
			localChannel.upperLanding=localize(localChannel.upperLanding);
			IsekaiCastleMap::DeckExitCapsule body;
			if (world.TryGetCharacterBodyCapsule(actors[i],body.radius,body.height))
				blockedUpperLadderExit_[lane][ch]=IsekaiCastleMap::LandedTeammateBlocksLadderExit(
					*exit,LocalPoint(member.feet),true,body,localChannel,{spec.capsuleRadius,spec.capsuleHeight},spec.skin);
		}
		const auto readNpcAscentAccess=[&](std::size_t lane,std::size_t ch) {
			return IsekaiCastleMap::LadderFollowerAccess(
				links_[lane]->ReadApproachAccess(specs_[lane].key,ch,Direction::Ascend),blockedUpperLadderExit_[lane][ch]);
		};
		std::array<std::array<bool,2>,2> queueReady{};
		decltype(queueAccess_) queueAccess{};
		for (unsigned lane=0;lane<links_.size();++lane) if (verified.ladderGear[lane]) {
			for (std::size_t ch=0;ch<queueReady[lane].size();++ch) {
				queueAccess[lane][ch]=readNpcAscentAccess(lane,ch);
				queueReady[lane][ch]=queueAccess[lane][ch]!=Access::Unavailable;
			}
		}
		if (queueAccess != queueAccess_) {
			queueAccess_=queueAccess;
			tacticTime_=0.f;
		}
		const auto approachGoal=[&](std::size_t lane,std::size_t ch,Access use) {
			const auto& mouth=specs_[lane].channels[ch].lowerLanding;
			const auto lower=LocalPoint({mouth.x,mouth.y,mouth.z});
			return use==Access::Standby ? IsekaiCastleMap::LadderStandbyPoint(lower) : lower;
		};
		const auto headFeet=[&](std::size_t i,std::size_t lane) -> std::optional<IsekaiCastleMap::Point> {
			const auto& m=members[i];
			const auto& mouth=specs_[lane].channels[0].lowerLanding;
			if (!m.alive || !m.grounded || m.traversing || !m.ai || !m.ai->enabled || slots[i].player ||
				m.feet.y>mouth.y+.80f || m.feet.z>mouth.z+.40f) return {};
			const auto laneOrder=entryFor(i);
			if (!laneOrder || static_cast<std::size_t>(*laneOrder)!=lane || works.OwnStationOrder(world,actors[i])) return {};
			const auto* action=world.GetCombatActionState(actors[i]);
			EcsTraversalMotorFrame frame{};
			PhysicsCharacterDesc capsule{};
			if (!action || action->queued!=EcsCombatActionId::None ||
				!world.TryDescribeTraversalActor(actors[i],frame,capsule) || !frame.alive || !frame.grounded || !frame.controlAllowed)
				return {};
			return LocalPoint(m.feet);
		};
		for (std::size_t lane=0;lane<head_.size();++lane)
			if (head_[lane].Advance(dt,queueReady[lane],[&](std::size_t i){ return headFeet(i,lane); })) tacticTime_=0.f;
		const bool refresh = tacticTime_ <= 0.f;
		const std::array courtOpen{approaches.gateOpen,approaches.rubbleOpen};
		for (std::size_t i=0;i<courtOpen.size();++i)
			courtPressure_[i]=courtOpen[i] ? (std::max)(0.f,courtPressure_[i]-dt) : 0.f;
		const auto assaultArcherScore=[&](std::size_t self,std::size_t other) {
			using namespace IsekaiCastleMap;
			const float rejected=(std::numeric_limits<float>::infinity)();
			const auto& member=members[self];
			const auto& enemy=members[other];
			if (!enemy.alive || !member.grounded || !enemy.grounded || slots[self].side==slots[other].side)
				return rejected;
			const auto at=member.standing.place,to=enemy.standing.place;
			const auto a=LocalPoint(member.feet),b=LocalPoint(enemy.feet);
			const float score=AssaultBowThreatScore(wallSidearms_[self].decision.sword,true,a.y-b.y,
				squared(a.x-b.x)+squared(a.z-b.z));
			if (!std::isfinite(score) || at!=to) return rejected;
			bool sameDeck=false;
			if (at==FrontPlace::Wall) {
				sameDeck=mistbank ? cityWallCourse.LocalContact(a,b,kWallArcherKeepDistance) :
					(perimeter && perimeter->DirectContact(a,b)) || WallReliefContact(a,b,rubbleOpen);
			}
			if (!AssaultBowSharesDefenseSurface(at,to,sameDeck)) return rejected;
			if (mistbank && (!member.ai || !member.ai->meleeDefenseTargetLimit.AllowsFrom(
				member.feet.x,member.feet.y,member.feet.z,enemy.feet.x,enemy.feet.y,enemy.feet.z))) return rejected;
			const auto* hurt=world.GetHurtbox(actors[other]);
			return hurt && hurt->enabled ? score : rejected;
		};
		const auto contactScore=[&](std::size_t self,std::size_t other) {
			const float rejected=(std::numeric_limits<float>::infinity)();
			const auto& member=members[self];
			const auto& enemy=members[other];
			const auto& slot=slots[self];
			if (slot.player || !member.ai || !member.ai->enabled || !member.grounded || !enemy.grounded ||
				slot.side==slots[other].side) return rejected;
			using namespace IsekaiCastleMap;
			const auto a=LocalPoint(member.feet), b=LocalPoint(enemy.feet);
			const float sq=squared(a.x-b.x)+squared(a.z-b.z);
			const bool extendedContact=perimeter && member.standing.place==FrontPlace::Wall &&
				enemy.standing.place==FrontPlace::Wall && perimeter->DirectContact(a,b);
			if (IsDefenderWallArcher(slot)) {
				// A centerline route is for travel. Local sword defense can
				// see across a supported span or its open bay mouth, even for
				// an archer who does not own a supply post.
				const bool cityContact=mistbank && cityWallCourse.LocalContact(a,b,kWallArcherKeepDistance);
				const bool sameWall=member.standing.place==FrontPlace::Wall && enemy.standing.place==FrontPlace::Wall &&
					(mistbank ? cityContact : extendedContact || WallReliefContact(a,b,rubbleOpen));
				const bool sameWard=(highridge || mistbank) && member.standing.place==FrontPlace::Court &&
					enemy.standing.place==FrontPlace::Court;
				const float score=WallArcherThreatScore(sameWall || sameWard,a.y-b.y,sq);
				if (!std::isfinite(score)) return rejected;
				const auto* hurt=world.GetHurtbox(actors[other]);
				return hurt && hurt->enabled ? score : rejected;
			}
			if (const auto duty=CourtReserveDuty(slot); duty && std::fabs(a.y-kCourtY)<.40f) {
				// Keep the previous wider awareness when holding the home line,
				// but do not leave a pressured post for a more distant opponent.
				const auto front=static_cast<std::size_t>(duty->front);
				if (!CourtGuardContact(a,b) && !(courtPressure_[front]<=0.f &&
					enemy.standing.place==FrontPlace::Court && std::fabs(a.y-b.y)<.90f && sq<12.f*12.f)) return rejected;
			} else if (director_.AssignWallContact(slot,member.standing) && !extendedContact) {
				if (enemy.standing.place!=FrontPlace::Wall || !WallReliefContact(a,b,rubbleOpen)) return rejected;
			} else if (!extendedContact && (!SameWingCombatContact(a,b) ||
				(slot.side==Side::Defenders && !WingSentryAssignment(slot)))) return rejected;
			if (!member.ai->ranged && !member.ai->meleeDefenseTargetLimit.AllowsFrom(
				member.feet.x,member.feet.y,member.feet.z,enemy.feet.x,enemy.feet.y,enemy.feet.z)) return rejected;
			const auto* hurt=world.GetHurtbox(actors[other]);
			return hurt && hurt->enabled ? sq : rejected;
		};
		const auto currentContact=[&](std::size_t i) {
			const auto peer=frontContacts_[i].Current([&](std::size_t j) { return contactScore(i,j); });
			return peer<actors.size() ? actors[peer] : EcsEntity{};
		};
		if (refresh) {
			tacticTime_ = .18f;
			using namespace IsekaiCastleMap;
			RefreshDefensePressure(members,courtOpen);
			for (unsigned lane=0; lane<2; ++lane) {
				std::array<std::optional<IsekaiCastleMap::Point>,2> goals{};
				for (std::size_t ch=0; ch<goals.size(); ++ch) {
					if (!queueReady[lane][ch] || head_[lane].Head(ch)!=LadderHeadPlanner::None) continue;
					goals[ch]=approachGoal(lane,ch,queueAccess[lane][ch]);
				}
				if (!goals[0] && !goals[1]) continue;
				apronRoute.WithApproachCosts(goals,[&](auto costAt) {
					head_[lane].Fill(queueReady[lane],[&](std::size_t i) -> std::optional<std::array<float,2>> {
						const auto feet=headFeet(i,lane);
						return feet ? std::optional<std::array<float,2>>{costAt(*feet)} : std::nullopt;
					});
				});
			}
		}
		contactTime_-=dt;
		const bool refreshLocalContacts=contactTime_<=0.f;
		if (refreshLocalContacts) {
			// Queue-head changes can force a tactics refresh, but may not
			// multiply the native cover checks in a crowded landing.
			contactTime_=.18f;
			using namespace IsekaiCastleMap;
			for (std::size_t i=0;i<actors.size();++i) {
				const auto& self=members[i];
				const auto& slot=slots[i];
				const auto local=LocalPoint(self.feet);
				const auto wing=local.x<0.f ? 0u : 1u;
				const bool attack=slot.side==Side::Attackers;
				const bool wingDuty=(attack || WingSentryAssignment(slot)) && InWingBattleStrip(local,wing);
				const bool courtDuty=CourtReserveDuty(slot) && std::fabs(local.y-kCourtY)<.40f;
				const bool wallDuty=director_.AssignWallContact(slot,self.standing);
				const bool perimeterDuty=perimeter && self.standing.place==FrontPlace::Wall &&
					perimeter->OnExtendedDeck(local);
				const bool wardBow=(highridge || mistbank) && self.standing.place==FrontPlace::Court && IsDefenderWallArcher(slot);
				const bool cityWallBow=mistbank && self.standing.place==FrontPlace::Wall && IsDefenderWallArcher(slot);
				const bool canObserve=self.grounded && self.ai && self.ai->enabled && !slot.player;
				const auto clear=[&](std::size_t peer) {
					const auto p=self.feet,q=members[peer].feet;
					return CombatWorldObstruction::Query(&physics,actors[i].id,actors[peer].id,
						{p.x,p.y+1.05f,p.z},{q.x,q.y+1.05f,q.z}).AllowsDamage();
				};
				if (assaultBowSelfDefense(i)) {
					// A still valid ranged/wing contact must not hide a new close flank threat.
					auto& contact=coverBowContacts_[i];
					if (canObserve && self.standing.place!=FrontPlace::Transit)
						contact.Refresh(kAttackerCount,actors.size(),[&](std::size_t peer) { return assaultArcherScore(i,peer); },clear);
					else contact={};
				}
				if (!canObserve || (!wingDuty && !courtDuty && !wallDuty && !perimeterDuty && !wardBow && !cityWallBow)) {
					frontContacts_[i]={};
					continue;
				}
				const bool guardWithBow=IsDefenderWallArcher(slot) && self.ai->ranged && !wallSidearms_[i].decision.sword;
				frontContacts_[i].Refresh(attack ? kAttackerCount : 0,attack ? actors.size() : kAttackerCount,
					[&](std::size_t peer) { return contactScore(i,peer); },clear,
					DefenderBowContactPreference(map,self.standing.place,guardWithBow));
			}
		}
		wingGuardsAtPost_={};
		courtGuardsAtPost_={};
		entryOrders_={};
		gateMouthStraightOrders_=0;
		entryMelee_={};
		assaultBowAtPost_={};
		assaultBowFocused_={};
		assaultCentreFocused_={};
		deckExitCounts_={};
		directorOrders_={};
	stairFlowCounts_={};
	const auto closeOpponent=[&](std::size_t index,auto score) {
		EcsEntity target{};
		float best=(std::numeric_limits<float>::infinity)();
		const auto& self=members[index].feet;
		const auto attacker=slots[index].side==Side::Attackers;
		const std::size_t end=attacker ? members.size() : kAttackerCount;
		for (std::size_t peer=attacker ? kAttackerCount : 0;peer<end;++peer) {
			const auto& enemy=members[peer];
			if (!enemy.grounded) continue;
			const float sq=score(LocalPoint(enemy.feet),peer);
			if (!(sq<best)) continue;
			const auto& at=enemy.feet;
			const auto& limit=members[index].ai->meleeDefenseTargetLimit;
			if (!limit.AllowsFrom(self.x,self.y,self.z,at.x,at.y,at.z)) continue;
			const auto* hurtbox=world.GetHurtbox(actors[peer]);
			if (!hurtbox || !hurtbox->enabled || !CombatWorldObstruction::Query(&physics,actors[index].id,actors[peer].id,
				{self.x,self.y+1.05f,self.z},{at.x,at.y+1.05f,at.z}).AllowsDamage()) continue;
			best=sq;
			target=actors[peer];
		}
		return target;
	};
	UpdateCounterpush(world,works,dt,verified,current,members,apronSolids,apronRoute,mistbank,keepGroundCrossing);
	const auto counterpushGuardFront=counterpush_.GuardFront();
	namespace CityFlight=IsekaiMistbankStairTransit;
	const auto cityDefenseWork=mistbank ? works.ReadMistbankDefenseEngineeringWork(world,roster) : DefenseEngineeringWork{};
	std::array<std::optional<std::size_t>,kRosterSize> cityTreads{};
	std::array<CityFlight::Demand,CityFlight::kCount> cityFlightDemand{};
	const auto ownsCityFlight=[&](std::size_t i) {
		return std::any_of(mistbankFlights_.begin(),mistbankFlights_.end(),[&](const auto& f){return f.actor==i;});
	};
	const auto readCityFooting=[&](std::size_t lane,const Member& m) {
		const auto hit=readStairGround(m);
		return CityFlight::Identify(lane,LocalPoint(m.feet),hit.ownerKey,hit.debugName ? hit.debugName : "",hit.position.y);
	};
	const auto cityArcherSlot=[&](std::size_t i) {
		return IsDefenderWallArcher(slots[i]) || assaultBowSelfDefense(i);
	};
	const auto cityFlightFree=[&](std::size_t i,CityFlight::Admission admission=CityFlight::Admission::FreshOrder) {
		const auto& m=members[i];
		return !HasRiftOrder(i) && !RecoveringGuard(i) && m.alive && m.ai && m.ai->enabled && !slots[i].player && !m.traversing &&
			CityFlight::AllowsLoadout(admission,cityArcherSlot(i),m.ai->ranged) &&
			!stairs_[i].lane && !m.standing.stair && !works.OwnStationOrder(world,actors[i]) &&
			(i<kAttackerCount ? (!courtExitGoals[i] && !groundCrossings[i] && !deckExits_[i] &&
				!lipWalks_[i].ticket.Valid() && !IsLadderQueueHead(i)) :
				!IsekaiCastleMap::CourtReserveDuty(slots[i]) && !IsekaiMistbankDistrict::ReservePost(slots[i]) &&
					std::none_of(counterpushFile_.begin(),counterpushFile_.end(),
						[&](const auto& order){return Same(order.actor,actors[i]);}));
	};
	const auto cityWallPursuer=[&](std::size_t i) {
		return i<kAttackerCount && members[i].grounded && members[i].standing.place==FrontPlace::Wall &&
			CityFlight::CityAttackInfantry(slots[i],entryRoutes.engineering) &&
			cityFlightFree(i) && !ownsCityFlight(i);
	};
	const auto cityWallTarget=[&](std::size_t i) {
		if (i<kAttackerCount || i>=actors.size() || !members[i].alive || !members[i].grounded ||
			members[i].standing.place!=FrontPlace::Wall) return false;
		const auto* hurt=world.GetHurtbox(actors[i]);
		return hurt && hurt->enabled;
	};
	const auto cityReliefTarget=[&](std::size_t i) {
		if (i>=kAttackerCount || !members[i].alive || !members[i].grounded ||
			members[i].standing.place!=FrontPlace::Wall) return false;
		const auto* hurt=world.GetHurtbox(actors[i]);
		return hurt && hurt->enabled;
	};
	if (mistbank) {
		if (!mistbank_) mistbank_=std::make_unique<MistbankOrders>();
		const auto& relief=mistbankWallRelief_;
		if (relief.actor<actors.size() &&
			(!Same(actors[relief.actor],relief.owner) || !cityFlightFree(relief.actor) ||
				!members[relief.actor].grounded || members[relief.actor].standing.place!=FrontPlace::Wall ||
				closing.sendDeckToCourt || !cityReliefTarget(relief.peer) || !Same(actors[relief.peer],relief.target)))
			ClearMistbankWallRelief(world.GetSimpleEnemyAi(relief.owner));
		const auto assignFlight=[&](std::size_t lane,std::size_t i,CityFlight::Crossing order) {
			auto& f=mistbankFlights_[lane];
			f.actor=i;
			f.owner=actors[i];
			f.crossing=order;
			auto& limit=members[i].ai->meleeDefenseTargetLimit;
			if (limit.floorTarget==IsekaiMistbankDistrict::ContainsDefenseTarget)
				limit.floorTarget=CityFlight::DefensiveTarget;
		};
		for (auto& d:cityFlightDemand) {
			d.courtDefenders=settledCourtDefender;
			d.retreat=closing.sendDeckToCourt;
		}
		for (std::size_t i=0;i<members.size();++i) {
			const auto& m=members[i];
			if (!m.grounded) continue;
			const auto p=LocalPoint(m.feet);
			const auto lane=CityFlight::Wing(p);
			auto& d=cityFlightDemand[lane];
			const bool attacking=i<kAttackerCount;
			if (m.standing.place==FrontPlace::Wall) {
				(attacking ? d.wallAttackers : d.wallDefenders)=true;
			} else if (m.standing.place==FrontPlace::Transit && CityFlight::InLane(lane,p) &&
				readCityFooting(lane,m)==CityFlight::Surface::Tread) {
				cityTreads[i]=lane;
				(attacking ? d.treadAttackers : d.treadDefenders)=true;
			}
		}
		std::array<std::optional<float>,CityFlight::kCount> closingLinks{};
		if (current.defenders==1 && !settledCourtDefender) for (std::size_t lane=0;lane<closingLinks.size();++lane) {
			auto& d=cityFlightDemand[lane];
			if (perimeterDefender) {
				closingLinks[lane]=CityFlight::ClosingDeckCost(cityWallCourse,lane,*perimeterDefender);
				if (!closingLinks[lane]) d.wallDefenders=false;
			} else if (d.treadDefenders) closingLinks[lane]=0.f; // native footing already bound the target to this flight
		}
		const auto flightDemandFor=[&](std::size_t i,std::size_t lane) {
			const auto standing=members[i].standing.place;
			const auto side=slots[i].side;
			const auto& flight=mistbankFlights_[lane];
			if (flight.reliefPeer<kAttackerCount)
				return !cityFlightDemand[lane].retreat && cityReliefTarget(flight.reliefPeer) &&
					Same(actors[flight.reliefPeer],flight.reliefTarget) &&
					CityFlight::ClosingDeckCost(cityWallCourse,lane,LocalPoint(members[flight.reliefPeer].feet))
					? CityFlight::Duty::ReliefUp : CityFlight::Duty::None;
			if (flight.crossing.duty==CityFlight::Duty::AssaultUp &&
				side==Side::Attackers && standing==FrontPlace::Court && closingLinks[lane])
				return CityFlight::Duty::AssaultUp;
			return CityFlight::Request(side,standing,cityFlightDemand[lane]);
		};
		for (std::size_t lane=0;lane<mistbankFlights_.size();++lane) {
			auto& f=mistbankFlights_[lane];
			const auto& d=cityFlightDemand[lane];
			if (f.actor<actors.size() && (!Same(actors[f.actor],f.owner) ||
				!cityFlightFree(f.actor,CityFlight::Admission::RetainOrder) ||
				(!f.crossing.committed && members[f.actor].grounded &&
					!CityFlight::RetainApproach(f.crossing,
						flightDemandFor(f.actor,lane),
						f.actor<kAttackerCount ? d.treadAttackers : d.treadDefenders))))
				ClearMistbankFlight(f,world.GetSimpleEnemyAi(f.owner));
			if (f.actor<actors.size() || !refresh) continue;
			// A knocked or interrupted soldier only rejoins through a real
			// tread. Drain the one closest to a free end before fresh traffic.
			std::size_t best=actors.size();
			CityFlight::Crossing choice{};
			float cost=(std::numeric_limits<float>::infinity)();
			for (std::size_t i=0;i<actors.size();++i) if (cityTreads[i]==lane &&
				cityFlightFree(i,CityFlight::Admission::RecoverOnTread) && !ownsCityFlight(i)) {
				const auto p=LocalPoint(members[i].feet);
				const auto order=CityFlight::Recover(lane,p);
				const float distance=std::fabs(p.z-CityFlight::End(lane,CityFlight::Ascending(order.duty)).z);
				if (distance<cost) { cost=distance; best=i; choice=order; }
			}
			if (best<actors.size()) { assignFlight(lane,best,choice); continue; }
			if (!(d.courtDefenders || d.wallAttackers || d.wallDefenders || d.treadDefenders || d.treadAttackers || d.retreat)) continue;
			const auto scan=[&](auto floorCost) {
				cost=(std::numeric_limits<float>::infinity)();
				for (std::size_t i=0;i<actors.size();++i) {
					const auto& m=members[i];
					if (!m.grounded || !cityFlightFree(i) || ownsCityFlight(i)) continue;
					const auto p=LocalPoint(m.feet);
					if (CityFlight::Wing(p)!=lane) continue;
					const bool attack=i<kAttackerCount;
					if (attack ? !CityFlight::CityAttackInfantry(slots[i],entryRoutes.engineering) :
						!CityFlight::CityDefenseInfantry(slots[i],cityDefenseWork)) continue;
					if (attack ? d.treadAttackers : d.treadDefenders) continue;
					const auto order=CityFlight::Request(slots[i].side,m.standing.place,d);
					if (!CityFlight::AssignedDuty(order)) continue;
					// Do not pull a melee fighter out of a live wall contact
					// merely because the opposite floor also has opponents.
					if (currentContact(i).IsValid()) continue;
					float score=(std::numeric_limits<float>::infinity)();
					if (CityFlight::Ascending(order)) score=floorCost(p);
					else if (const auto distance=cityWallCourse.Distance(p,CityFlight::End(lane,true))) score=squared(*distance);
					if (score<cost) { cost=score; best=i; choice={order,false}; }
				}
			};
			if (mistbank_->router && (d.wallAttackers || d.wallDefenders || d.treadAttackers || d.treadDefenders)) {
				mistbank_->router->WithApproachOptions(std::array{std::optional{CityFlight::Foot(lane)}},
					[&](auto readCost){scan([&](auto p){return readCost(p).costSq;});});
			} else scan([](auto){return (std::numeric_limits<float>::infinity)();});
			if (best<actors.size()) assignFlight(lane,best,choice);
		}
		// Start local duties first. With no relief already in progress, an
		// otherwise empty flight may borrow a defender from across the city.
		if (refresh && mistbank_->router && mistbankWallRelief_.actor>=actors.size() &&
			std::none_of(mistbankFlights_.begin(),mistbankFlights_.end(),[](const auto& f) {
				return f.crossing.duty==CityFlight::Duty::ReliefUp;
			})) {
			std::array<std::optional<CityFlight::Point>,CityFlight::kCount> goals{};
			std::array<std::optional<float>,CityFlight::kCount> wallCost{};
			std::array<std::size_t,CityFlight::kCount> threats{};
			for (std::size_t lane=0;lane<goals.size();++lane) {
				if (!CityFlight::CanBorrowWallRelief(cityFlightDemand[lane],mistbankFlights_[lane].actor>=actors.size(),false))
					continue;
				for (std::size_t i=0;i<kAttackerCount;++i) if (cityReliefTarget(i)) {
					const auto at=LocalPoint(members[i].feet);
					if (CityFlight::Wing(at)!=lane) continue;
					const auto distance=CityFlight::ClosingDeckCost(cityWallCourse,lane,at);
					if (distance && (!wallCost[lane] || *distance<*wallCost[lane])) {
						wallCost[lane]=distance;
						threats[lane]=i;
					}
				}
				if (wallCost[lane]) goals[lane]=CityFlight::Foot(lane);
			}
			const auto canBorrow=[&](std::size_t i) {
				return members[i].grounded && members[i].standing.place==FrontPlace::Court &&
					CityFlight::CityDefenseInfantry(slots[i],cityDefenseWork) && cityFlightFree(i) && !ownsCityFlight(i) &&
					!currentContact(i).IsValid() && !mistbank_->contact.AssignedElsewhere(i,MistbankOrders::Contacts::Size);
			};
			std::size_t first=kAttackerCount;
			if (goals[0] || goals[1]) while (first<actors.size() && !canBorrow(first)) ++first;
			if ((goals[0] || goals[1]) && first<actors.size()) {
				CityFlight::CrossWingReliefChoice best{};
				mistbank_->router->WithApproachCosts(goals,[&](const auto& costs) {
					for (std::size_t i=first;i<actors.size();++i) if (canBorrow(i)) {
						const auto feet=LocalPoint(members[i].feet);
						const auto floorCost=costs(feet);
						for (std::size_t lane=0;lane<goals.size();++lane)
							best.Consider(i,feet,lane,floorCost[lane],wallCost[lane]);
					}
				});
				if (best.actor<actors.size()) {
					assignFlight(best.lane,best.actor,{CityFlight::Duty::ReliefUp,false});
					mistbankFlights_[best.lane].reliefPeer=threats[best.lane];
					mistbankFlights_[best.lane].reliefTarget=actors[threats[best.lane]];
				}
			}
		}
		// The normal two-wing assignments have first claim. When only one
		// wall defender remains and they found no ascent, borrow one free
		// infantryman from a connected street instead of stalling by zone.
		if (refresh && mistbank_->router &&
			std::none_of(mistbankFlights_.begin(),mistbankFlights_.end(),[](const auto& f) {
				return f.crossing.duty==CityFlight::Duty::AssaultUp;
			})) {
			std::array<std::optional<CityFlight::Point>,CityFlight::kCount> feetGoals{};
			for (std::size_t lane=0;lane<feetGoals.size();++lane)
				if (closingLinks[lane] && !cityFlightDemand[lane].treadAttackers && mistbankFlights_[lane].actor>=actors.size())
					feetGoals[lane]=CityFlight::Foot(lane);
			if (std::any_of(feetGoals.begin(),feetGoals.end(),[](const auto& end){ return end.has_value(); })) {
				std::size_t bestActor=actors.size(),bestLane=feetGoals.size();
				float best=(std::numeric_limits<float>::infinity)();
				mistbank_->router->WithApproachCosts(feetGoals,[&](const auto& costs) {
					for (std::size_t i=0;i<kAttackerCount;++i) {
						const auto& m=members[i];
						if (!m.grounded || m.standing.place!=FrontPlace::Court ||
							!CityFlight::CityAttackInfantry(slots[i],entryRoutes.engineering) ||
							!cityFlightFree(i) || ownsCityFlight(i) || currentContact(i).IsValid()) continue;
						const auto courtCosts=costs(LocalPoint(m.feet));
						for (std::size_t lane=0;lane<feetGoals.size();++lane) {
							const auto length=CityFlight::ClosingAscentCost(courtCosts[lane],closingLinks[lane]);
							if (length<best) { best=length; bestActor=i; bestLane=lane; }
						}
					}
				});
				if (bestActor<actors.size()) assignFlight(bestLane,bestActor,{CityFlight::Duty::AssaultUp,false});
			}
		}
		if (!IsekaiMistbankWallPursuit::Active(current.defenders,current.wallAttackers,current.wallDefenders))
			mistbank_->wallPursuits={};
		else if (refresh) {
			std::array<std::optional<IsekaiCastleMap::Point>,kRosterSize> chaseFeet{};
			for (std::size_t i=0;i<actors.size();++i)
				if (cityWallPursuer(i) || cityWallTarget(i)) chaseFeet[i]=LocalPoint(members[i].feet);
			mistbank_->wallPursuits=IsekaiMistbankWallPursuit::Assign(cityWallCourse,chaseFeet,kAttackerCount,
				mistbank_->wallPursuits);
		}
		const auto available=[&](std::size_t i) {
			using Duty=IsekaiMistbankDistrict::ContactDuty;
			if (i>=actors.size() || HasRiftOrder(i) || RecoveringGuard(i)) return Duty::Unavailable;
			const auto& m=members[i];
			const auto& slot=slots[i];
			if (!m.grounded || m.standing.place!=FrontPlace::Court || m.standing.stair ||
				slot.player || !m.ai || !m.ai->enabled ||
				stairs_[i].lane || ownsCityFlight(i) || works.OwnStationOrder(world,actors[i])) return Duty::Unavailable;
			if (i<kAttackerCount) {
				if (courtExitGoals[i] || groundCrossings[i] || deckExits_[i] ||
					lipWalks_[i].ticket.Valid() || IsLadderQueueHead(i)) return Duty::Unavailable;
				if (slot.role==Role::Archer) {
					const auto* skin=world.GetBattlefieldVoxelVisual(actors[i]);
					const bool freeBow=!marchingGround_[i] && skin && skin->enabled;
					const bool carriedBow=freeBow && m.ai->ranged && (skin->equipmentMask&0x4u)!=0u;
					cityCourtBowReady[i]=carriedBow && IsekaiMistbankDistrict::OnFloor(LocalPoint(m.feet));
					if (current.defenders==1 && freeBow && (carriedBow || wallSidearms_[i].decision.sword))
						return Duty::BowReserve;
					return Duty::Unavailable; // drawing a sidearm does not make the cover file infantry
				}
				return !m.ai->ranged && CityFlight::CityAttackInfantry(slot,entryRoutes.engineering) ?
					Duty::Infantry : Duty::Unavailable;
			}
			return !m.ai->ranged && (slot.role!=Role::EngineCrew || ReleasedDefenseEngineer(slot,cityDefenseWork)) &&
				!IsekaiCastleMap::CourtReserveDuty(slot) &&
				std::none_of(counterpushFile_.begin(),counterpushFile_.end(),
					[&](const auto& order) { return Same(order.actor,actors[i]); }) ? Duty::Infantry : Duty::Unavailable;
		};
		mistbank_->Prepare(members,slots,available,[&](std::size_t i) {
			const auto* hurt=world.GetHurtbox(actors[i]);
			return hurt && hurt->enabled;
		},dt,[&](std::size_t i,bool assignedActor) {
			const auto& m=members[i];
			if (!m.alive || m.grounded || m.traversing) return false;
			if (assignedActor && (!m.ai || !m.ai->enabled || ownsCityFlight(i) ||
				stairs_[i].lane || works.OwnStationOrder(world,actors[i]))) return false;
			const auto* stats=world.GetCombatStats(actors[i]);
			return stats && IsekaiMistbankDistrict::HoldContactDuringHit(LocalPoint(m.feet),m.alive,
				m.grounded,m.traversing,stats->hitStunRemaining);
		});
	}
	if (highridge) {
		using namespace IsekaiSiegeHighridgeWard;
		const auto observedTrial=wardTrialDefender_.IsValid() || wardTrialAttacker_.IsValid();
		std::array<bool,kRosterSize> wardHeld{};
		const auto holdIfHit=[&](std::size_t index) {
			if (index>=actors.size()) return;
			const auto& member=members[index];
			if (!member.alive || member.grounded || member.traversing) return;
			const auto* stats=world.GetCombatStats(actors[index]);
			wardHeld[index]=stats && HoldPursuitDuringHit(LocalPoint(member.feet),member.alive,
				member.grounded,member.traversing,stats->hitStunRemaining);
		};
		for (const auto& search:wardSearch_) if (search.actor<actors.size() && search.venue) {
			holdIfHit(search.actor);
			holdIfHit(search.target);
		}
		const bool continuingWardFight=current.courtAttackers ||
			std::any_of(wardHeld.begin(),wardHeld.begin()+kAttackerCount,[](bool held) { return held; });
		const auto troopTargets=[&](auto sideTag,std::size_t offset) {
			constexpr auto TargetSide=decltype(sideTag)::value;
			PursuitTargets previous{};
			for (std::size_t j=0;j<kMaxPursuits;++j) previous[j]=wardSearch_[offset+j].target;
			Venues<TargetSide> venues{};
			constexpr bool attacker=TargetSide==Side::Attackers;
			if (!continuingWardFight || (attacker && observedTrial)) return venues;
			constexpr auto first=kSideBegin<TargetSide>;
			for (std::size_t local=0;local<venues.size();++local) {
				const auto i=first+local;
				const auto& m=members[i];
				if ((!wardHeld[i] && (!m.grounded || m.standing.place!=FrontPlace::Court)) ||
					(!attacker && wardTrialDefender_.IsValid() && !Same(actors[i],wardTrialDefender_))) continue;
				const auto* hurt=world.GetHurtbox(actors[i]);
				if (!hurt || !hurt->enabled) continue;
				const auto assigned=std::find(previous.begin(),previous.end(),i);
				const auto prior=assigned==previous.end() ? std::nullopt : wardSearch_[offset+(assigned-previous.begin())].venue;
				venues[local]=ReadPursuitTargetVenue(LocalPoint(m.feet),m.grounded && m.standing.place==FrontPlace::Court,
					current.courtAttackers!=0,prior,wardHeld[i]);
			}
			return venues;
		};
		const auto defendVenues=troopTargets(std::integral_constant<Side,Side::Defenders>{},0);
		const auto attackVenues=troopTargets(std::integral_constant<Side,Side::Attackers>{},kMaxPursuits);
		const auto eligible=[&](std::size_t i) {
			if (i>=actors.size() || HasRiftOrder(i) || RecoveringGuard(i)) return false;
			const auto& m=members[i];
			const auto& slot=slots[i];
			if (!m.alive || !m.grounded || m.standing.place!=FrontPlace::Court || !m.ai || !m.ai->enabled ||
				slot.player || stairs_[i].lane || works.OwnStationOrder(world,actors[i]) || !OnFloor(LocalPoint(m.feet))) return false;
			if (std::any_of(sideStairTasks_.begin(),sideStairTasks_.end(),[&](const auto& task) { return task.actor==i; }))
				return false;
			if (i<kAttackerCount) {
				const bool exiting=courtExitGoals[i] || deckExits_[i] || lipWalks_[i].ticket.Valid();
				if (assaultArcher(i)) {
					const auto* stats=world.GetCombatStats(actors[i]);
					return CanUseWardBowReserve(!observedTrial,true,exiting || groundCrossings[i] || marchingGround_[i] ||
						IsLadderQueueHead(i),m.ai->ranged,stats && stats->arrows.HasArrow(),wallSidearms_[i].decision.sword);
				}
				return !m.ai->ranged && !exiting && (!wardTrialAttacker_.IsValid() || Same(actors[i],wardTrialAttacker_));
			}
			if (observedTrial || IsekaiCastleMap::CourtReserveDuty(slot) || slot.role==Role::EngineCrew ||
				(m.ai->ranged && !IsDefenderWallArcher(slot))) return false;
			if (m.ai->ranged) {
				const auto* stats=world.GetCombatStats(actors[i]);
				if (!stats || !IsekaiHighridgeArmourySupply::CanHoldRangedContact(stats->arrows,armouryTrip_.actor==i))
					return false;
			}
			return !counterpush_.Front() || std::none_of(counterpushFile_.begin(),counterpushFile_.end(),
				[&](const CounterpushOrder& order) { return Same(order.actor,actors[i]); });
		};
		const auto releaseMovement=[&](const WardSearch& search) {
			if (search.actor>=actors.size() || !search.next) return;
			auto* ai=members[search.actor].ai;
			const auto owned=IsekaiCastleMap::ToWorld(*search.next);
			if (ai && ai->localStationActive && ai->localStation.x==owned.x && ai->localStation.y==owned.y &&
				ai->localStation.z==owned.z) ai->localStationActive=false;
		};
		std::array<bool,kRosterSize> taken{};
		const auto bind=[&](auto sideTag,const auto& venues,std::size_t offset) {
			constexpr auto TargetSide=decltype(sideTag)::value;
			PursuitTargets previous{};
			PursuitVenues previousVenues{};
			for (std::size_t j=0;j<kMaxPursuits;++j) {
				previous[j]=wardSearch_[offset+j].target;
				previousVenues[j]=wardSearch_[offset+j].venue;
			}
			const auto targets=SelectPursuitTargets<TargetSide>(previous,venues,wardRejected_[offset/kMaxPursuits],previousVenues);
			for (std::size_t j=0;j<kMaxPursuits;++j) {
				auto& search=wardSearch_[offset+j];
				const auto target=targets[j];
				if (target==kNoPursuit) {
					if (search.target!=kNoPursuit) { releaseMovement(search); search.Clear(); }
					continue;
				}
				const auto venue=venues[target-kSideBegin<TargetSide>];
				if (!wardNavigation_) wardNavigation_=std::make_unique<Navigation>();
				if (!search.guide) search.guide=std::make_unique<Guide>(*wardNavigation_);
				if (search.target!=target || PursuitRoom(search.venue.value_or(kOpenCourtVenue))!=PursuitRoom(*venue)) {
					const bool sameVenue=search.target!=kNoPursuit && search.venue==venue;
					releaseMovement(search);
					if (search.target!=target) search.actor=kNoPursuit;
					search.next={};
					search.guide->Reset();
					search.target=target;
					if (!sameVenue) search.retry=0.f;
				}
				search.venue=venue;
				if (search.actor<actors.size() && ((!eligible(search.actor) && !wardHeld[search.actor]) || taken[search.actor])) {
					releaseMovement(search);
					search.actor=kNoPursuit;
					search.next={};
					search.retry=0.f;
					search.guide->ResetActorPath();
				}
				if (search.actor<actors.size()) taken[search.actor]=true;
				if (wardHeld[target] || (search.actor<actors.size() && wardHeld[search.actor])) {
					releaseMovement(search);
					search.next.reset();
					search.retry=0.f;
					continue;
				}
				search.retry-=dt;
			}
		};
		bind(std::integral_constant<Side,Side::Defenders>{},defendVenues,0);
		bind(std::integral_constant<Side,Side::Attackers>{},attackVenues,kMaxPursuits);
		// Stagger graph work: at most one refresh in a fixed step, even
		// when all room contacts open or become stale together.
		for (std::size_t offset=0;offset<wardSearch_.size();++offset) {
			const auto j=(wardRefreshCursor_+offset)%wardSearch_.size();
			auto& search=wardSearch_[j];
			if (search.target==kNoPursuit || !search.venue || search.retry>0.f || wardHeld[search.target] ||
				(search.actor<actors.size() && wardHeld[search.actor])) continue;
			wardRefreshCursor_=(j+1)%wardSearch_.size();
			search.retry=.20f;
			auto& guide=*search.guide;
			releaseMovement(search);
			search.next={};
			const auto former=search.actor;
			if (former<actors.size()) taken[former]=false;
			search.actor=kNoPursuit;
			const bool stand=guide.SetTarget(LocalPoint(members[search.target].feet),PursuitRoom(*search.venue));
			bool hadAvailableSeeker=false;
			if (stand) {
				if (eligible(former)) {
					const auto feet=LocalPoint(members[former].feet);
					search.next=guide.Next(feet);
					if (!search.next) {
						float radius=0.f,height=0.f;
						if (world.TryGetCharacterBodyCapsule(actors[former],radius,height))
							search.next=guide.ResumeFromMargin(feet,radius);
					}
					if (search.next) search.actor=former;
				}
				if (!search.next) {
					guide.ResetActorPath();
					WardSeekerChoice pick;
					const bool defend=j>=kMaxPursuits;
					guide.WithCosts([&](auto cost) {
						for (std::size_t i=defend ? kAttackerCount : 0;i<(defend ? actors.size() : kAttackerCount);++i) if (!taken[i] && eligible(i)) {
							hadAvailableSeeker=true;
							pick.Consider(i,cost(LocalPoint(members[i].feet)),!defend && assaultArcher(i));
						}
					});
					if (pick.actor<actors.size()) {
						search.next=guide.Next(LocalPoint(members[pick.actor].feet));
						if (search.next) search.actor=pick.actor;
					}
				}
			}
			auto& failed=wardRejected_[j/kMaxPursuits][*search.venue];
			if (search.next) failed.reset();
			else if (!stand || hadAvailableSeeker) failed=search.target;
			// Without a free seeker there was no negative route result: keep
			// the target and give the existing war orders time to release one.
			break;
		}
	}
	std::optional<IsekaiCastleMap::Point> roomSearchGoal;
	const auto previousRoomSearch=roomSearchActor_;
	roomSearchActor_=kRosterSize;
	// Both real-scale maps cover these rooms in their ordinary two-sided
	// orders. The compact closing-only path belongs to the original map.
	if (!highridge && !mistbank && current.defenders==1 && roomDefender) {
		using namespace IsekaiCastleMap;
		const auto [target,room]=*roomDefender;
		const auto goal=LocalPoint(members[target].feet);
		CourtExteriorRoute outside(CourtExteriorSolids());
		CourtRoomRoute indoors(CourtRoomSolids(room),{kRooms[room].inside});
		const auto guide=[&](std::size_t i) -> std::optional<IsekaiCastleMap::Point> {
			const auto& member=members[i];
			if (!member.grounded || member.standing.place!=FrontPlace::Court || !member.ai || !member.ai->enabled ||
				member.ai->ranged || slots[i].player || courtExitGoals[i] || stairs_[i].lane ||
				deckExits_[i] || works.OwnStationOrder(world,actors[i])) return {};
			return PlanClosingRoomStep(LocalPoint(member.feet),goal,true,room,outside,indoors);
		};
		if (previousRoomSearch<kAttackerCount) {
			roomSearchGoal=guide(previousRoomSearch);
			if (roomSearchGoal) roomSearchActor_=previousRoomSearch;
		}
		if (!roomSearchGoal) {
			const auto door=kRooms[room].door;
			float best=(std::numeric_limits<float>::infinity)();
			for (std::size_t i=0;i<kAttackerCount;++i) {
				const auto local=LocalPoint(members[i].feet);
				// If someone is already inside, don't queue another body at the door.
				const float cost=GroundedClosingRoom(local,members[i].grounded)==room ? -1.f :
					squared(local.x-door.x)+squared(local.z-door.z);
				if (!(cost<best)) continue;
				if (const auto next=guide(i)) { best=cost; roomSearchActor_=i; roomSearchGoal=next; }
			}
		}
	}
	std::optional<std::size_t> armouryApproacher;
	if (armouryEnabled_ && !attackerInArmoury && !armouryTrip_.user.Valid() && armoury_.stock.Stock()) {
		std::array<bool,kDefenderCount> eligible{};
		for (std::size_t i=kAttackerCount;i<actors.size();++i) {
			const auto& m=members[i];
			if (RecoveringGuard(i) || !IsDefenderWallArcher(slots[i]) || !m.grounded || !m.ai || m.standing.place!=FrontPlace::Court ||
				stairs_[i].lane || ownsCityFlight(i) || entryContactStep_<wallSupplyRetry_[i] ||
				works.OwnStationOrder(world,actors[i]) || !CanApproachArmoury(LocalPoint(m.feet)) ||
				!ReadyForRearSupply(world,actors[i],*m.ai) ||
				std::any_of(sideStairTasks_.begin(),sideStairTasks_.end(),[&](const auto& task){ return task.actor==i; }) ||
				std::any_of(wardSearch_.begin(),wardSearch_.end(),[&](const auto& search){ return search.actor==i && search.next; }) ||
				frontContacts_[i].Current([&](std::size_t peer){ return contactScore(i,peer); })<actors.size()) continue;
			eligible[i-kAttackerCount]=true;
		}
		if (std::any_of(eligible.begin(),eligible.end(),[](bool value){ return value; })) {
			const auto choose=[&](auto costs) {
				const auto chosen=IsekaiHighridgeArmourySupply::NearestSupplyRequest(eligible.size(),[&](std::size_t local) -> std::optional<float> {
					if (!eligible[local]) return {};
					return costs(LocalPoint(members[kAttackerCount+local].feet))[0];
				});
				if (chosen) armouryApproacher=kAttackerCount+*chosen;
			};
			if (cityArmoury_) {
				if (mistbank_ && mistbank_->router) mistbank_->router->WithApproachCosts(
					{IsekaiMistbankRearSupply::kPickup,std::nullopt},choose);
			} else {
				if (!wardNavigation_) wardNavigation_=std::make_unique<IsekaiSiegeHighridgeWard::Navigation>();
				wardNavigation_->WithFloorCosts({IsekaiHighridgeArmourySupply::kPickup,std::nullopt},choose);
			}
		}
	}
	std::array<std::optional<IsekaiCastleMap::Point>,IsekaiHighridgeSideStairs::kCount> sideWallTargets{};
	std::array<std::optional<std::size_t>,kDefenderCount> sideRestaffLanes{};
	std::array<std::optional<IsekaiHighridgeSideStairs::Result>,IsekaiHighridgeSideStairs::kCount> sideEgressSteps{};
	std::array<bool,IsekaiHighridgeSideStairs::kCount> sideTreadChallenge{};
	if (!closing.sendDeckToCourt) sideStairWithdrawalRejected_={};
	const bool restaffSideWatch=perimeter && IsekaiHighridgeSideStairs::CanRestaffWatch(closing.sendDeckToCourt,
		current.courtAttackers!=0,current.transitingAttackers!=0,current.outsideAttackers!=0);
	if (!restaffSideWatch) sideStairRestaffRejected_={};
	const auto defenderSideRoute=[&](std::size_t i,IsekaiCastleMap::Point feet) -> std::optional<IsekaiHighridgeSideStairs::DeckAccess> {
		if (!perimeter || i<kAttackerCount ||
			!members[i].ai || !members[i].ai->enabled || (members[i].ai->ranged && !IsDefenderWallArcher(slots[i]))) return {};
		return IsekaiHighridgeSideStairs::PlanDeckAccess(*perimeter,feet,sideStairWithdrawalRejected_[i-kAttackerCount]);
	};
	const auto frontDeckStair=[&](IsekaiCastleMap::Point feet) -> unsigned {
		return perimeter ? IsekaiHighridgeSideStairs::FrontStairForWithdrawal(*perimeter,feet,rubbleOpen) :
			IsekaiCastleMap::StairForDeckX(feet.x,rubbleOpen);
	};
	const auto readSideSupport=[&](const Member& m,std::size_t lane) {
		const auto hit=readStairGround(m);
		return IsekaiHighridgeSideStairs::IdentifySupport(lane,hit.ownerKey,hit.debugName ? hit.debugName : "");
	};
	const auto readCourtTread=[&](const Member& m,unsigned lane) {
		if (!m.grounded || m.standing.stair!=lane) return false;
		const auto hit=readStairGround(m);
		return hit.hit && hit.ownerKey!=IsekaiCastleMap::kTerrainOwner && hit.debugName &&
			IsekaiCastleMap::IsCourtTreadSupport(lane,hit.debugName);
	};
	const auto defendStair=[&](std::size_t i,bool onTread,auto peerOnFlight,auto verifyPeerSupport) {
		if (!onTread) return false;
		const auto& m=members[i];
		const auto feet=LocalPoint(m.feet);
		const auto enemy=closeOpponent(i,[&](IsekaiCastleMap::Point p,std::size_t peer) {
			const float sq=IsekaiCastleMap::WallArcherThreatScore(peerOnFlight(peer),feet.y-p.y,
				squared(feet.x-p.x)+squared(feet.z-p.z));
			return std::isfinite(sq) && verifyPeerSupport(peer) ? sq : (std::numeric_limits<float>::infinity)();
		});
		const auto* opponent=enemy.IsValid() ? world.GetTransform(enemy) : nullptr;
		const float sq=opponent ? squared(m.feet.x-opponent->position.x)+squared(m.feet.z-opponent->position.z) :
			(std::numeric_limits<float>::infinity)();
		return TickWallArcherSidearm(world,physics,actors[i],*m.ai,i,m,false,true,enemy,sq,dt);
	};
	if (perimeter) {
		using namespace IsekaiHighridgeSideStairs;
		const auto eligible=[&](std::size_t i,Traffic purpose) {
			const auto& m=members[i];
			if (!m.alive || !m.ai || !m.ai->enabled || slots[i].player || m.traversing || stairs_[i].lane ||
				HasRiftOrder(i) || RecoveringGuard(i) || works.OwnStationOrder(world,actors[i])) return false;
			if (purpose==Traffic::Recover) return i>=kAttackerCount ||
				(!courtExitGoals[i] && !deckExits_[i] && !lipWalks_[i].ticket.Valid());
			if (purpose==Traffic::DefendDown)
				return i>=kAttackerCount && (!m.ai->ranged || IsDefenderWallArcher(slots[i]));
			if (purpose==Traffic::DefendUp)
				return i>=kAttackerCount && !deckDrops_[i-kAttackerCount].displaced &&
					IsDefenderWallArcher(slots[i]) && armouryApproacher!=i;
			return i<kAttackerCount && !assaultArcher(i) && !m.ai->ranged && !courtExitGoals[i] && !deckExits_[i] && !lipWalks_[i].ticket.Valid();
		};
		const bool ascent=current.wallDefenders!=0;
		const bool descent=current.courtDefenders && !current.wallDefenders;
		std::array<TreadSpan,kCount> hostileTreads{};
		std::array<bool,kCount> friendlyTreads{};
		unsigned confirmedTreadDefenders=0;
		if (current.defenders && current.transitingDefenders==current.defenders) {
			for (std::size_t i=0;i<actors.size();++i) if (const auto lane=sideTreadLane[i]) {
				const auto& member=members[i];
				if (i<kAttackerCount) friendlyTreads[*lane]=true;
				else if (const auto* hurt=world.GetHurtbox(actors[i]); hurt && hurt->enabled &&
					readSideSupport(member,*lane)==Surface::Tread) {
					hostileTreads[*lane].Observe(kStairs[*lane].side*LocalPoint(member.feet).x,i);
					++confirmedTreadDefenders;
				}
			}
			for (std::size_t lane=0;lane<kCount;++lane)
				sideTreadChallenge[lane]=IsekaiHighridgeSideAssault::CloseHeldSideTread(current.defenders,
					current.transitingDefenders,confirmedTreadDefenders,hostileTreads[lane].Occupied(),friendlyTreads[lane]);
		}
		IsekaiHighridgeSideAssault::CourtCoverage floorCoverage{ascent && current.courtDefenders!=0};
		std::array<bool,kAttackerCount> onOrdinaryCourt{},wardPursuing{};
		if (floorCoverage.contested) {
			for (const auto& search:wardSearch_)
				if (search.actor<kAttackerCount && search.next) wardPursuing[search.actor]=true;
			for (std::size_t i=0;i<kAttackerCount;++i) {
				const auto& m=members[i];
				onOrdinaryCourt[i]=m.grounded && m.standing.place==FrontPlace::Court &&
					slots[i].role!=Role::EngineCrew && eligible(i,Traffic::AttackUp) &&
					IsekaiSiegeHighridgeWard::OnFloor(LocalPoint(m.feet));
				floorCoverage.ground+=onOrdinaryCourt[i] ? 1u : 0u;
			}
			for (const auto& task:sideStairTasks_)
				if (task.purpose==Traffic::AttackUp && task.actor<kAttackerCount && onOrdinaryCourt[task.actor])
					++floorCoverage.assignedToAscent;
		}
		std::array<float,kCount> targetCosts{};
		std::array<bool,kCount> restaff{};
		targetCosts.fill((std::numeric_limits<float>::infinity)());
		for (std::size_t i=kAttackerCount;i<actors.size();++i) {
			const auto& m=members[i];
			if (restaffSideWatch && m.grounded && m.standing.place==FrontPlace::Court &&
				!sideStairRestaffRejected_[i-kAttackerCount] && eligible(i,Traffic::DefendUp)) {
				if (const auto post=IsekaiHighridgeWatchPosts::Assigned(map,slots[i]))
					if (const auto route=PlanDeckAccess(*perimeter,post->feet)) {
						sideRestaffLanes[i-kAttackerCount]=route->lane;
						if (armouryTrip_.actor!=i) restaff[route->lane]=true;
					}
			}
			if (m.standing.place!=FrontPlace::Wall || !m.grounded) continue;
			const auto feet=LocalPoint(m.feet);
			if (!perimeter->OnExtendedDeck(feet)) continue;
			const auto lane=IsekaiHighridgeSideAssault::TargetMouth(*perimeter,feet,floorCoverage.contested);
			if (lane)
				if (const auto distance=perimeter->Distance(feet,Deck(*lane)); distance && *distance<targetCosts[*lane]) {
					targetCosts[*lane]=*distance;
					sideWallTargets[*lane]=feet;
				}
		}
		for (std::size_t lane=0;lane<kCount;++lane) {
			auto& task=sideStairTasks_[lane];
			if (task.actor>=actors.size()) continue;
			const auto requested=task.treadContact ? (sideTreadChallenge[lane] ? task.purpose : Traffic::None) :
				RequestTraffic(closing.sendDeckToCourt,
				ascent && sideWallTargets[lane].has_value(),descent,restaff[lane]);
			// Only an unstarted approach can be redirected mid-fight.
			const bool available=eligible(task.actor,task.purpose);
			const bool stillRequested=task.purpose!=Traffic::DefendUp || task.order.committed ||
				(task.actor>=kAttackerCount && sideRestaffLanes[task.actor-kAttackerCount]==lane && armouryTrip_.actor!=task.actor);
			const bool approachCanStay=task.purpose!=Traffic::AttackUp || task.order.committed || floorCoverage.KeepApproach();
			// A knock onto the real tread may have already started traversal;
			// preserve the approach direction until the recovery probe below.
			if (available && sideTreadLane[task.actor]==lane) continue;
			if (!KeepTraffic(task.purpose,requested,task.order.committed,available && stillRequested && approachCanStay)) {
				if (task.purpose==Traffic::AttackUp && task.actor<kAttackerCount && onOrdinaryCourt[task.actor])
				floorCoverage.Release();
				if (available) members[task.actor].ai->localStationActive=false;
				task={};
			}
		}
		sideStairReview_-=dt;
		const bool occupied=std::any_of(sideTreadOccupants.begin(),sideTreadOccupants.end(),[](const auto& span){ return span.Occupied(); });
		if (sideStairReview_<=0.f && (ascent || descent || closing.sendDeckToCourt || restaffSideWatch || occupied)) {
			sideStairReview_=.25f;
			for (std::size_t lane=0;lane<kCount;++lane) {
				auto& task=sideStairTasks_[lane];
				const auto requested=RequestTraffic(closing.sendDeckToCourt,
					ascent && sideWallTargets[lane].has_value(),descent,restaff[lane]);
				if (sideTreadOccupants[lane].Occupied()) {
					if (task.order.committed) continue;
					if (task.treadContact && sideTreadChallenge[lane]) continue;
					std::optional<Recovery> best;
					auto actor=kRosterSize;
					for (std::size_t i=0;i<actors.size();++i) {
						if (sideTreadLane[i]!=lane || !eligible(i,Traffic::Recover) ||
							std::any_of(sideStairTasks_.begin(),sideStairTasks_.end(),[&](const auto& t){ return &t!=&task && t.actor==i; })) continue;
						const auto& m=members[i];
						const auto recovery=RecoverTread(lane,LocalPoint(m.feet),m.grounded,readSideSupport(m,lane),
							sideTreadOccupants[lane],task.order.committed,task.actor==i ? std::optional<bool>{task.order.ascend} : std::nullopt);
						if (recovery && (task.actor==i || !best || recovery->distance<best->distance)) {
							best=recovery;
							actor=i;
							if (task.actor==i) break;
						}
					}
					if (best) {
						const auto purpose=task.actor==actor && task.order.ascend==best->order.ascend ? task.purpose : Traffic::Recover;
						if (task.actor<actors.size() && task.actor!=actor)
							if (auto* ai=members[task.actor].ai) ai->localStationActive=false;
						task={};
						task.actor=actor;
						task.purpose=purpose;
						task.order=best->order;
					} else if (sideTreadChallenge[lane] && task.actor>=actors.size()) {
						// One closing fighter per flight, using the shorter real
						// floor/wall approach plus the remaining stair distance.
						if (!wardNavigation_) wardNavigation_=std::make_unique<IsekaiSiegeHighridgeWard::Navigation>();
						float bestMeters=(std::numeric_limits<float>::infinity)();
						wardNavigation_->WithFloorCosts({Foot(lane),std::nullopt},[&](auto costs) {
							for (std::size_t i=0;i<kAttackerCount;++i) {
								const auto& m=members[i];
								const bool up=m.standing.place==FrontPlace::Court;
								const auto purpose=up ? Traffic::AttackUp : Traffic::AttackDown;
								if (!m.grounded || (!up && m.standing.place!=FrontPlace::Wall) || !eligible(i,purpose) ||
									std::any_of(sideStairTasks_.begin(),sideStairTasks_.end(),[&](const auto& other) { return &other!=&task && other.actor==i; })) continue;
								const auto feet=LocalPoint(m.feet);
								const auto approach=up ? std::optional{std::sqrt(costs(feet)[0])} : perimeter->Distance(feet,Deck(lane));
								if (!approach) continue;
								const auto meters=IsekaiHighridgeSideAssault::SideTreadContactCost(lane,up,*approach,hostileTreads[lane]);
								if (!(meters<bestMeters)) continue;
								bestMeters=meters;
								task.actor=i;
								task.purpose=purpose;
								task.order={up,false};
								task.treadContact=true;
							}
						});
					}
					continue; // ordinary crossings still wait outside an occupied stair
				}
				if (task.actor<actors.size() || requested==Traffic::None ||
					(requested==Traffic::AttackUp && !floorCoverage.ClaimApproach())) continue;
				const auto choose=[&](auto cost) {
					float best=(std::numeric_limits<float>::infinity)();
					const bool defender=IsDefender(requested);
					for (std::size_t i=defender ? kAttackerCount : 0;i<(defender ? actors.size() : kAttackerCount);++i) {
						const auto& m=members[i];
						if (!m.grounded || !eligible(i,requested) ||
							std::any_of(sideStairTasks_.begin(),sideStairTasks_.end(),[&](const auto& t) { return t.actor==i; })) continue;
						const auto rank=cost(i,m.standing.place,LocalPoint(m.feet));
						if (rank<best) { best=rank; task.actor=i; }
					}
				};
				if (requested==Traffic::DefendDown) {
					choose([&](std::size_t i,FrontPlace place,IsekaiCastleMap::Point feet) {
						if (place==FrontPlace::Wall)
							if (const auto route=defenderSideRoute(i,feet); route && route->lane==lane) return route->deckMeters;
						return (std::numeric_limits<float>::infinity)();
					});
				} else if (requested==Traffic::AttackDown) {
					choose([&](std::size_t,FrontPlace place,IsekaiCastleMap::Point feet) {
						if (place==FrontPlace::Wall && perimeter->OnExtendedDeck(feet) && NearestDeckMouth(*perimeter,feet)==lane)
							if (const auto cost=perimeter->Distance(feet,Deck(lane))) return *cost;
						return (std::numeric_limits<float>::infinity)();
					});
				} else {
					if (!wardNavigation_) wardNavigation_=std::make_unique<IsekaiSiegeHighridgeWard::Navigation>();
					const auto alternate=1u-lane;
					const bool compare=requested==Traffic::AttackUp && floorCoverage.LastSpare() && sideWallTargets[alternate] &&
						sideStairTasks_[alternate].actor>=actors.size() && !sideTreadOccupants[alternate].Occupied() && !restaff[alternate];
					wardNavigation_->WithFloorCosts({Foot(lane),compare ? std::optional{Foot(alternate)} : std::nullopt},[&](auto costs) {
						choose([&](std::size_t actor,FrontPlace place,IsekaiCastleMap::Point feet) {
							if (place!=FrontPlace::Court) return (std::numeric_limits<float>::infinity)();
							if (requested==Traffic::AttackUp && floorCoverage.contested) {
								const auto* action=world.GetCombatActionState(actors[actor]);
								const bool free=action && action->current==EcsCombatActionId::None && action->queued==EcsCombatActionId::None &&
									action->moveLockRemaining<=0.f;
								if (!IsekaiHighridgeSideAssault::CanBorrowCourtAttacker(onOrdinaryCourt[actor],wardPursuing[actor],free))
									return (std::numeric_limits<float>::infinity)();
							}
							const bool canApproach=requested==Traffic::DefendUp ?
								sideRestaffLanes[actor-kAttackerCount]==lane && armouryTrip_.actor!=actor :
								!IsekaiCastleMap::InsideCourtGuardLine(feet);
							const auto distance=canApproach ? costs(feet) : std::array<float,2>{
								(std::numeric_limits<float>::infinity)(),(std::numeric_limits<float>::infinity)()};
							const float cost=compare ? IsekaiHighridgeSideAssault::RankLastSpare(distance[0],distance[1]) : distance[0];
							if (canApproach && !std::isfinite(cost) && requested==Traffic::DefendUp) {
								sideStairRestaffRejected_[actor-kAttackerCount]=true;
								sideRestaffLanes[actor-kAttackerCount].reset();
							}
							return cost;
						});
					});
				}
				if (task.actor<actors.size()) {
					task.purpose=requested;
					task.order={Ascends(requested),false};
					if (requested==Traffic::AttackUp && floorCoverage.contested) ++floorCoverage.assignedToAscent;
				}
			}
		}
		for (std::size_t lane=0;lane<kCount;++lane) {
			const auto& crossing=sideStairTasks_[lane];
			auto& relief=sideEgressTasks_[lane];
			const auto& span=sideTreadOccupants[lane];
			const auto canRecover=[&](std::size_t actor) {
				return actor<actors.size() && eligible(actor,Traffic::Recover) &&
					std::none_of(sideStairTasks_.begin(),sideStairTasks_.end(),[&](const auto& t){return t.actor==actor;});
			};
			const auto mayEscort=[&](std::size_t actor) {
				return canRecover(actor) && (!crossing.treadContact || actor<kAttackerCount);
			};
			const auto release=[&] {
				if (canRecover(relief.actor)) members[relief.actor].ai->localStationActive=false;
				relief={};
			};
			const auto leader=span.LeadingActor(crossing.order.ascend);
			if (relief.actor<actors.size() && (relief.owner!=crossing.actor || !crossing.order.committed ||
				!mayEscort(relief.actor) || (sideTreadLane[relief.actor]==lane && leader!=relief.actor))) release();
			if (relief.actor>=actors.size() && crossing.order.committed && crossing.actor<actors.size() &&
				sideTreadLane[crossing.actor]==lane && leader && mayEscort(*leader)) {
				const auto& holder=members[crossing.actor];
				const auto& ahead=members[*leader];
				if (readSideSupport(holder,lane)==Surface::Tread) {
					if (const auto order=LeadingTreadEgress(lane,crossing.order,LocalPoint(holder.feet),
						LocalPoint(ahead.feet),ahead.grounded,readSideSupport(ahead,lane),span))
						relief={crossing.actor,*leader,*order};
				}
			}
			if (relief.actor>=actors.size()) continue;
			const auto& m=members[relief.actor];
			const auto next=Advance(lane,relief.order,LocalPoint(m.feet),m.grounded,readSideSupport(m,lane));
			if (next.state==State::Clear || next.state==State::Lost) release();
			else sideEgressSteps[lane]=next;
		}
	}
	const auto advanceSideStair=[&](std::size_t index,std::size_t lane) {
		using namespace IsekaiHighridgeSideStairs;
		auto& task=sideStairTasks_[lane];
		const auto& m=members[index];
		auto& ai=*m.ai;
		const auto feet=LocalPoint(m.feet);
		const auto mouth=task.order.ascend ? Foot(lane) : Deck(lane);
		if (!CanEnterLane(task.order.committed,sideTreadOccupants[lane].Occupied(),
			task.treadContact && sideTreadChallenge[lane])) {
			Order(ai,m.feet);
			return true;
		}
		const auto rejectSideRoute=[&] {
			if (task.purpose==Traffic::DefendDown && closing.sendDeckToCourt && m.standing.place==FrontPlace::Wall)
				sideStairWithdrawalRejected_[index-kAttackerCount][lane]=true;
			if (task.purpose==Traffic::DefendUp && restaffSideWatch) {
				sideStairRestaffRejected_[index-kAttackerCount]=true;
				sideRestaffLanes[index-kAttackerCount].reset();
			}
		};
		const auto support=task.order.committed || std::hypot(feet.x-mouth.x,feet.z-mouth.z)<=kApproachTolerance ?
			readSideSupport(m,lane) : Surface::None;
		const auto leg=Advance(lane,task.order,feet,m.grounded,support);
		if (leg.state==State::Clear || leg.state==State::Lost) {
			if (leg.state==State::Lost) rejectSideRoute();
			if (index<sideStairWallGoals_.size())
				sideStairWallGoals_[index]=leg.state==State::Clear && task.purpose==Traffic::AttackUp ? lane+1 : 0;
			task={};
			ai.localStationActive=false;
			return false;
		}
		if (leg.state==State::AwaitSupport) { ai.localStationActive=false; return true; }
		const auto enemy=ai.ranged || (IsDefenderWallArcher(slots[index]) && task.order.committed) ? EcsEntity{} :
			closeOpponent(index,[&](IsekaiCastleMap::Point p,std::size_t) {
			const float radius=(std::min)(ai.attackRange,1.85f);
			const float sq=squared(p.x-feet.x)+squared(p.z-feet.z);
			return radius>0.f && sq<=radius*radius && std::fabs(p.y-feet.y)<=.55f ? sq :
				(std::numeric_limits<float>::infinity)();
		});
		if (enemy.IsValid()) { OfferLocalCombat(ai,world.GetCombatActionState(actors[index]),enemy,dt); return true; }
		auto next=std::optional<IsekaiCastleMap::Point>{leg.next};
		if (leg.state==State::Approach)
			next=task.order.ascend ? wardNavigation_->NextFloor(feet,mouth,task.floorPath) : perimeter->Next(feet,mouth);
		if (!next) {
			rejectSideRoute();
			task={};
			ai.localStationActive=false;
			return false;
		}
		RestoreBow(ai,bowPaces_[index]);
		const auto target=IsekaiCastleMap::ToWorld(*next);
		Order(ai,{target.x,m.feet.y,target.z});
		return true;
	};
	const auto advanceStair=[&](std::size_t index) {
		using namespace IsekaiCastleMap;
		const auto& member=members[index];
		auto& ai=*member.ai;
		auto& order=stairs_[index];
		auto* progress=index<stairApproachProgress_.size() ? &stairApproachProgress_[index] : nullptr;
		if (!member.grounded) {
			if (progress) progress->Interrupt();
			ai.localStationActive=false;
			return true;
		}
		const auto feet=LocalPoint(member.feet);
		CourtStairRecovery recovery{};
		const auto priorBypass=order.approachBypass;
		const bool needsRing=perimeter && !order.ascend && order.phase==CourtStairPhase::Approach &&
			perimeter->OnExtendedDeck(feet);
		auto next=needsRing ? perimeter->ToFrontStair(feet,order.lane) : StepCourtStair(order,feet,rubbleOpen,&recovery);
		if (priorBypass && !order.approachBypass && OnCourtyardResponseFloor(feet,true) &&
			std::hypot(feet.x-priorBypass->x,feet.z-priorBypass->z)<=.30f)
			++stairApproachRecovery_[3];
		if (progress && order.phase!=CourtStairPhase::Approach) *progress={};
		switch (recovery) {
		case CourtStairRecovery::ReenterFromCourt: case CourtStairRecovery::ReenterFromDeck:
		case CourtStairRecovery::ResumeTreads: ++stairRecoveries_[0]; break;
		case CourtStairRecovery::ReachedFloor: ++stairRecoveries_[1]; break;
		case CourtStairRecovery::LostRoute: ++stairRecoveries_[2]; break;
		default: break;
		}
		if (!next) {
			if (progress) progress->Interrupt();
			ai.localStationActive=false;
			return false;
		}
		const bool wallArcherOnFlight=highridge && IsDefenderWallArcher(slots[index]) &&
			order.lane && member.standing.stair==order.lane;
		if (!wallArcherOnFlight && OnCourtStairContactSurface(feet,order.lane)) {
			const auto enemy=closeOpponent(index,[&](IsekaiCastleMap::Point point,std::size_t) {
				return CourtStairContactSq(feet,point,order.lane,ai.attackRange);
			});
			if (enemy.IsValid()) {
				if (progress) progress->Interrupt();
				OfferLocalCombat(ai,world.GetCombatActionState(actors[index]),enemy,dt);
				++stairFlowCounts_[2];
				return true; // Keep the route and its direction through the action.
			}
		}
		if (progress && order.phase==CourtStairPhase::Approach) {
			const auto lane=order.lane-1, line=order.line==0 ? 0u : 1u;
			const bool queueAhead=std::fabs(feet.z-kStairCourtMouthZ)<4.f &&
				courtAscentQueue_.load[lane][line]>1;
			const bool eligible=!queueAhead && current.attackers<=48 && current.wallDefenders &&
				!current.courtDefenders && OnCourtyardResponseFloor(feet,true);
			const auto* action=eligible ? world.GetCombatActionState(actors[index]) : nullptr;
			const auto* hp=eligible ? world.GetCombatStats(actors[index]) : nullptr;
			const bool controlsFree=action && hp && action->current==EcsCombatActionId::None &&
				action->queued==EcsCombatActionId::None && action->moveLockRemaining<=0.f && hp->hitStunRemaining<=0.f;
			if (progress->Observe(order,feet,*next,controlsFree,groundContactStep,dt)) {
				++stairApproachRecovery_[0];
				stairApproachSample_={actors[index],{},feet,*next,{},groundContactStep,0,"no_distinct_approach"};
				stairOriginalApproachSample_=stairApproachSample_;
				stairOriginalApproachSample_.desiredVelocity={ai.desiredLocomotionVelocity.x,
					ai.desiredLocomotionVelocity.y,ai.desiredLocomotionVelocity.z};
				stairOriginalApproachSample_.actualVelocity={ai.locomotionVelocity.x,
					ai.locomotionVelocity.y,ai.locomotionVelocity.z};
				ClearCourtApproachStart(world,physics,actors[index],IsekaiCastleMap::ToWorld(*next),
					stairOriginalApproachSample_,false);
				const bool otherStairServesTarget=!rubbleOpen || settledFrontDefenders[1-lane]>0;
				bool testedAlternate=false;
				const auto alternate=RedirectCourtApproach(order,feet,*next,rubbleOpen,otherStairServesTarget,
					courtAscentQueue_.descending[lane]==0,[&](IsekaiCastleMap::Point waypoint) {
						testedAlternate=true;
						return ClearCourtApproachStart(world,physics,actors[index],IsekaiCastleMap::ToWorld(waypoint),stairApproachSample_,false);
					});
				if (!alternate) ++stairApproachRecovery_[testedAlternate ? 4u : 5u];
				if (alternate) {
					auto& old=courtAscentQueue_.load[lane][line];
					if (old) --old;
					order=alternate->first;
					next=alternate->second;
					courtAscentQueue_.Observe(order);
					progress->Redirected();
					++stairApproachRecovery_[1];
				} else if (const auto bypass=FindCourtStairSideStep(feet,*next,index%2u==0u,[&](IsekaiCastleMap::Point waypoint) {
					return ClearCourtApproachStart(world,physics,actors[index],IsekaiCastleMap::ToWorld(waypoint),stairApproachSample_,true);
				})) {
					order.approachBypass=bypass;
					next=bypass;
					progress->Redirected();
					++stairApproachRecovery_[2];
				}
			}
		}
		const auto p=ToWorld(*next);
		Order(ai,{p.x,p.y,p.z});
		++stairFlowCounts_[order.ascend ? 0u : 1u];
		return true;
	};
		// Release finished/aborted assignments before considering replacements.
		// A living reserve already on the stair or deck still takes a slot.
		const auto canBeginWallRelief=[rubbleOpen](IsekaiCastleMap::Point feet,unsigned lane) {
			if (!lane) return false;
			auto draft=IsekaiCastleMap::DirectedCourtStair(lane,true);
			return IsekaiCastleMap::StepCourtStair(draft,feet,rubbleOpen).has_value();
		};
		for (std::size_t i=kAttackerCount;i<members.size();++i) {
			if (!wallResponse_.Contains(i)) continue;
			const auto& member=members[i];
			auto& stair=stairs_[i];
			if (!member.alive || !member.ai || !member.ai->enabled) {
				wallResponse_.Release(i);
				continue;
			}
			const bool beforeFirstRiser=stair.lane && stair.ascend && stair.phase==IsekaiCastleMap::CourtStairPhase::Approach;
			const auto local=LocalPoint(member.feet);
			const bool onUncommittedCourtyard=beforeFirstRiser && IsekaiCastleMap::OnCourtyardResponseFloor(local,member.grounded);
			if (onUncommittedCourtyard && settledCourtThreat) {
				// Still on open ground: yield to enemies already in the court.
				// Never reverse an occupied stair under the next rank.
				stair={};
				member.ai->localStationActive=false;
				wallResponse_.Release(i);
				continue;
			}
			const auto standing=member.standing.place;
			if (member.grounded && !stair.lane && (standing==FrontPlace::Court || standing==FrontPlace::Outside)) {
				wallResponse_.Release(i);
				continue;
			}
			if (const auto review=wallResponse_.InspectApproach(i,stair.lane,onUncommittedCourtyard,
				current.transitingAttackers!=0,wallPressure,dt)) {
				if (canBeginWallRelief(local,review->alternative) && wallResponse_.RedirectApproach(i,*review)) {
					stair=IsekaiCastleMap::DirectedCourtStair(review->alternative,true);
				} else {
					stair={};
					member.ai->localStationActive=false;
					wallResponse_.Release(i);
				}
			}
		}
		// At most one request per occupied channel. Do not ask all grounded
		// soldiers to steer around the ladder; only the actual blocking peer.
		struct CrossingRequest {
			std::size_t lane;
			Ticket ticket;
			IsekaiCastleLadder::Actor peer;
			IsekaiCastleMap::Point riderFeet;
		};
		std::array<CrossingRequest,4> crossingRequests{};
		std::size_t crossingCount=0;
		for (std::size_t lane=0;lane<links_.size();++lane) if (Ready(lane)) {
			for (std::size_t ch=0;ch<specs_[lane].channelCount && ch<2;++ch) {
				const auto rider=links_[lane]->Occupant(ch);
				if (!rider || rider->direction!=Direction::Ascend) continue;
				const auto peer=ladderCrossingYields_[lane][ch].ActiveCrossingPeer(*rider,groundContactStep);
				if (!peer.Valid()) continue;
				const auto* pose=world.GetTransform({rider->actor.id,rider->actor.generation});
				if (!pose || pose->position.y>specs_[lane].channels[ch].lowerLanding.y+.80f) continue;
				crossingRequests[crossingCount++]={lane,*rider,peer,LocalPoint(pose->position)};
			}
		}
		const auto cityBowShotScoreFrom=[&](std::size_t actor,std::size_t target,const DirectX::XMFLOAT3& from) {
			if (target<kAttackerCount || target>=members.size() || !cityCourtBowTargets[target-kAttackerCount])
				return (std::numeric_limits<float>::infinity)();
			const auto& at=members[target].feet;
			const auto* ai=members[actor].ai;
			const auto* stats=world.GetCombatStats(actors[actor]);
			const float xz=squared(from.x-at.x)+squared(from.z-at.z);
			const float height=from.y-at.y;
			const float distance=xz+squared(height);
			if (ai && ai->ranged && stats && stats->arrows.HasArrow() && ai->attackRange>0.f &&
				distance<=squared(ai->attackRange) && ai->meleeDefenseTargetLimit.AllowsFrom(
					from.x,from.y,from.z,at.x,at.y,at.z) &&
				!(assaultBowSelfDefense(actor) &&
					std::isfinite(IsekaiCastleMap::AssaultBowThreatScore(false,true,height,xz))))
				return distance;
			return (std::numeric_limits<float>::infinity)();
		};
		const auto cityBowShotScore=[&](std::size_t actor,std::size_t target) {
			return cityBowShotScoreFrom(actor,target,members[actor].feet);
		};
		const auto cityBowShotClearFrom=[&](std::size_t actor,std::size_t target,const DirectX::XMFLOAT3& from) {
			const auto& at=members[target].feet;
			return CombatWorldObstruction::Query(&physics,actors[actor].id,actors[target].id,
				{from.x,from.y+members[actor].ai->projectileLaunchHeight,from.z},{at.x,at.y+1.05f,at.z}).AllowsDamage();
		};
		const auto cityBowShotClear=[&](std::size_t actor,std::size_t target) {
			return cityBowShotClearFrom(actor,target,members[actor].feet);
		};
		const auto cityDirectBow=mistbank && mistbank_ ? mistbank_->SelectDirectBow(current.defenders,cityCourtBowTarget,
			cityBowShotScore,cityBowShotClear) : std::nullopt;
		for (std::size_t i=0; i<actors.size(); ++i) {
			const auto& member = members[i];
			const auto& slot = slots[i];
			const bool unavailable=!member.alive || !member.ai || slot.player || member.traversing || works.OwnStationOrder(world,actors[i]);
			const auto cityBow=mistbank ? IsekaiMistbankBowSupply::Assigned(slot) : std::nullopt;
			if (cityBow && (unavailable || !member.ai->enabled))
				ClearMistbankBowOrder(*cityBow,member.ai);
			auto& supplyTrip=wallSupplyTrips_[i];
			if (supplyTrip.user.Valid() && (unavailable || !member.ai->enabled ||
				!(supplyTrip.user==IsekaiCastleMap::WallSupplyUser{actors[i].id,actors[i].generation})))
				CancelWallSupply(i,"carrier_unavailable");
			if (unavailable || (member.ai && !member.ai->enabled)) EndOuterSupplyApproach(i);
			if (armouryTrip_.actor==i && (unavailable || (member.ai && !member.ai->enabled)))
				EndArmourySupply(i,member.ai,false);
			if (unavailable) {
				continue;
			}
			auto& ai = *member.ai;
			const auto feet = member.feet;
			const bool wallHeight = member.standing.place==FrontPlace::Wall;
			const bool inCourt=highridge || mistbank ? member.standing.place==FrontPlace::Court : InCourt(feet);
			auto& stair=stairs_[i];
			const auto finishingEntry=i<courtExitGoals.size() ? courtExitGoals[i] : std::nullopt;
			const bool groundCrossing=i<groundCrossings.size() && groundCrossings[i].has_value();
			const auto sideTask=std::find_if(sideStairTasks_.begin(),sideStairTasks_.end(),[&](const auto& t) { return t.actor==i; });
			const bool hasSideTask=perimeter && !finishingEntry && sideTask!=sideStairTasks_.end();
			const bool committedSideTask=hasSideTask && sideTask->order.committed;
			const auto sideLane=static_cast<std::size_t>(sideTask-sideStairTasks_.begin());
			const auto sideFlight=sideTreadLane[i];
			const auto courtFlight=member.standing.stair;
			const bool cityArcher=mistbank && cityArcherSlot(i);
			const bool archerOnCityTread=cityArcher && cityTreads[i] &&
				cityFlightFree(i,CityFlight::Admission::RecoverOnTread);
			if (cityArcher) {
				auto& floorTarget=ai.meleeDefenseTargetLimit.floorTarget;
				if (archerOnCityTread && floorTarget==IsekaiMistbankDistrict::ContainsDefenseTarget)
					floorTarget=CityFlight::DefensiveTarget;
				else if (!archerOnCityTread && floorTarget==CityFlight::DefensiveTarget && !ownsCityFlight(i))
					floorTarget=IsekaiMistbankDistrict::ContainsDefenseTarget;
			}
			// Local defence belongs to an archer standing on a real flight,
			// even while an ally holds its movement order. Leave the route
			// direction, height and exclusive owner untouched during defence.
			const bool defendingCityTread=archerOnCityTread && defendStair(i,true,
				[&](std::size_t peer){return members[peer].alive && CityFlight::ShareTread(cityTreads[i],cityTreads[peer]);},
				[](std::size_t){return true;}); // cityTreads already comes from this tick's native support
			const bool recoveringCitySidearm=archerOnCityTread && wallSidearms_[i].decision.sword;
			if (armouryTrip_.actor==i && (archerOnCityTread || (mistbank && ownsCityFlight(i))))
				EndArmourySupply(i,&ai,false);
			if (archerOnCityTread) {
				if (cityBow) ClearMistbankBowOrder(*cityBow,&ai);
				if (supplyTrip.user.Valid()) CancelWallSupply(i,"city_tread");
				EndOuterSupplyApproach(i);
			}
			if (mistbank) for (std::size_t lane=0;lane<mistbankFlights_.size();++lane) {
				auto& f=mistbankFlights_[lane];
				if (f.actor!=i) continue;
				const auto local=LocalPoint(feet);
				const bool attacking=i<kAttackerCount;
				const bool alliedTread=std::any_of(cityTreads.begin()+(attacking ? 0 : kAttackerCount),
					cityTreads.begin()+(attacking ? kAttackerCount : kRosterSize),
					[&](auto at){return at==lane;});
				const auto support=cityTreads[i]==lane ? CityFlight::Surface::Tread :
					CityFlight::InLane(lane,local) ? readCityFooting(lane,member) : CityFlight::Surface::None;
				const auto action=CityFlight::Advance(lane,f.crossing,local,member.grounded,support,
					alliedTread && cityTreads[i]!=lane);
				if (action.state==CityFlight::State::Lost || action.state==CityFlight::State::Clear) {
					if (action.state==CityFlight::State::Clear && !closing.sendDeckToCourt &&
						cityReliefTarget(f.reliefPeer) && Same(actors[f.reliefPeer],f.reliefTarget))
						mistbankWallRelief_={i,f.reliefPeer,f.owner,f.reliefTarget,{}};
					ClearMistbankFlight(f,&ai);
					break;
				}
				RestoreBow(ai,bowPaces_[i]);
				if (defendingCityTread) { f.goal.reset(); break; } // original combat AI now owns movement
				if (recoveringCitySidearm) {
					f.goal=feet;
					Order(ai,*f.goal,IsekaiLocalStationArrival::Mode::FinalAlignment);
					break;
				}
				const auto enemy=!cityArcher && support!=CityFlight::Surface::None ? closeOpponent(i,[&](CityFlight::Point p,std::size_t peer) {
					const float range=(std::min)(ai.attackRange,1.85f);
					const float sq=squared(p.x-local.x)+squared(p.z-local.z);
					const bool connected=cityTreads[peer]==lane ||
						(members[peer].standing.place!=FrontPlace::Transit && CityFlight::InLane(lane,p));
					return connected && range>0.f && sq<=range*range && std::fabs(p.y-local.y)<=.50f ?
						sq : (std::numeric_limits<float>::infinity)();
				}) : EcsEntity{};
				if (enemy.IsValid()) {
					OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
					f.goal.reset();
					break;
				}
				if (action.state==CityFlight::State::Pause) {
					if (f.goal && ai.localStationActive && SameStation(ai.localStation,*f.goal)) ai.localStationActive=false;
					f.goal.reset();
					break;
				}
				std::optional<CityFlight::Point> next=action.goal;
				const bool floorApproach=action.state==CityFlight::State::Approach && CityFlight::Ascending(f.crossing.duty);
				if (action.state==CityFlight::State::Approach) {
					if (!CityFlight::Ascending(f.crossing.duty)) next=cityWallCourse.Next(local,action.goal);
					else if (mistbank_->router) {
						next=mistbank_->router->Next(local,action.goal,&f.floorPath);
						if (next) next=IsekaiMistbankDistrict::FloorWaypoint(local,*next);
					}
					else next.reset();
				}
				if (!next) { ClearMistbankFlight(f,&ai); break; }
				const auto p=IsekaiCastleMap::ToWorld(*next);
				f.goal=DirectX::XMFLOAT3{p.x,floorApproach ? p.y : feet.y,p.z};
				Order(ai,*f.goal,IsekaiLocalStationArrival::Mode::FinalAlignment);
				break;
			}
			if (mistbank && ownsCityFlight(i)) continue;
			if (archerOnCityTread) continue; // support is real, but no route yet: no second weapon or station decision
			if (cityBow && (!wallHeight || !member.grounded || finishingEntry || stair.lane || courtFlight ||
				hasSideTask || closing.sendDeckToCourt)) ClearMistbankBowOrder(*cityBow,&ai);
			if (assaultBowSelfDefense(i)) {
				// Defensive equipment is an interrupt of bow duty only, never a
				// claim on an already-owned crossing or a new infantry assignment.
				const bool movingThrough=finishingEntry || (mistbank && groundCrossing) || marchingGround_[i] || hasSideTask || stair.lane ||
					sideFlight || courtFlight || deckExits_[i] || lipWalks_[i].ticket.Valid() || IsLadderQueueHead(i);
				const bool canDefend=IsekaiCastleMap::AssaultBowCanDefend(member.standing.place,member.grounded,movingThrough);
				auto& contact=coverBowContacts_[i];
				float score=(std::numeric_limits<float>::infinity)();
				const auto peer=canDefend ? contact.Current([&](std::size_t j) { return score=assaultArcherScore(i,j); }) : actors.size();
				auto enemy=peer<actors.size() ? actors[peer] : EcsEntity{};
				// A fighter can cut behind an interior wall after the shared
				// shortlist was refreshed. Do not seed a sword pursuit into it.
				if (mistbank && enemy.IsValid() && wallSidearms_[i].decision.sword) {
					const auto at=members[peer].feet;
					if (!CombatWorldObstruction::Query(&physics,actors[i].id,enemy.id,
						{feet.x,feet.y+1.05f,feet.z},{at.x,at.y+1.05f,at.z}).AllowsDamage()) enemy={};
				}
				if (!enemy.IsValid()) score=(std::numeric_limits<float>::infinity)();
				if (TickWallArcherSidearm(world,physics,actors[i],ai,i,member,false,canDefend,enemy,score,dt,&contact)) continue;
				if (canDefend && wallSidearms_[i].decision.sword) {
					Order(ai,feet); // Stay local while losing contact or recovering from the last swing.
					continue;
				}
			}
			const bool archerOnFlight=(highridge || mistbank) && IsDefenderWallArcher(slot) && (sideFlight || courtFlight);
			if (archerOnFlight) {
				using IsekaiHighridgeSideStairs::Surface;
				const bool defending=sideFlight ? defendStair(i,readSideSupport(member,*sideFlight)==Surface::Tread,
					[&](std::size_t peer){ return sideTreadLane[peer]==sideFlight; },
					[&](std::size_t peer){ return readSideSupport(members[peer],*sideFlight)==Surface::Tread; }) :
					defendStair(i,readCourtTread(member,courtFlight),
						[&](std::size_t peer){ return members[peer].standing.stair==courtFlight; },
						[&](std::size_t peer){ return readCourtTread(members[peer],courtFlight); });
				if (defending) {
					if (supplyTrip.user.Valid()) CancelWallSupply(i,"same_stair_enemy");
					EndOuterSupplyApproach(i);
					if (armouryTrip_.actor==i) EndArmourySupply(i,&ai,false);
					stairApproachProgress_[i].Interrupt();
					if (courtFlight) ++stairFlowCounts_[2];
					continue; // Keep both the owner and direction of the committed route.
				}
			}
			if (committedSideTask) {
				// Only the authenticated endpoint can release a committed crossing.
				// Supply and sidearm logic can choose a new order after that handoff.
				if (supplyTrip.user.Valid()) CancelWallSupply(i,"side_stair_committed");
				EndOuterSupplyApproach(i);
				if (armouryTrip_.actor==i) EndArmourySupply(i,&ai,false);
				if (advanceSideStair(i,sideLane)) continue;
			}
			const auto relief=std::find_if(sideEgressTasks_.begin(),sideEgressTasks_.end(),[&](const auto& task){return task.actor==i;});
			if (relief!=sideEgressTasks_.end()) {
				const auto lane=static_cast<std::size_t>(relief-sideEgressTasks_.begin());
				const auto& next=sideEgressSteps[lane];
				const auto& crossing=sideStairTasks_[lane];
				if (next && crossing.actor==relief->owner && crossing.order.committed) {
					if (next->state==IsekaiHighridgeSideStairs::State::AwaitSupport) { ai.localStationActive=false; continue; }
					// Retain only the exit leg until Advance sees the native
					// landing. Ordinary near combat still takes priority.
					const auto local=LocalPoint(feet);
					const auto enemy=ai.ranged || !sideFlight ? EcsEntity{} : closeOpponent(i,[&](IsekaiCastleMap::Point p,std::size_t peer) {
						const float reach=(std::min)(ai.attackRange,1.85f);
						const float sq=squared(p.x-local.x)+squared(p.z-local.z);
						return reach>0.f && sq<=reach*reach && std::fabs(p.y-local.y)<=.55f &&
							sideTreadLane[peer]==sideFlight && readSideSupport(members[peer],*sideFlight)==
								IsekaiHighridgeSideStairs::Surface::Tread ? sq : (std::numeric_limits<float>::infinity)();
					});
					if (enemy.IsValid()) OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
					else {
						const auto p=IsekaiCastleMap::ToWorld(next->next);
						Order(ai,{p.x,p.y,p.z});
					}
					continue;
				}
			}
			if (RecoveringGuard(i)) {
				auto& d=deckDrops_[i-kAttackerCount];
				if (supplyTrip.user.Valid()) CancelWallSupply(i,"deck_support_lost");
				EndOuterSupplyApproach(i);
				if (armouryTrip_.actor==i) EndArmourySupply(i,&ai,false);
				RestoreBow(ai,bowPaces_[i]);
				// The court limit excludes both the throat and exterior. Lend
				// only a local contact envelope until the next native tick.
				constexpr float reach=1.85f;
				d.prior=ai.meleeDefenseTargetLimit;
				d.overrideLimit=true;
				ai.meleeDefenseTargetLimit={true,feet.x-reach,feet.x+reach,feet.z-reach,feet.z+reach,
					feet.y+IsekaiCastleMap::kPlayerMeters,d.prior.upperGap};
				const auto here=LocalPoint(feet);
				const auto enemy=closeOpponent(i,[&](IsekaiCastleMap::Point other,std::size_t) {
					const float sq=squared(other.x-here.x)+squared(other.z-here.z);
					return sq<=reach*reach && std::fabs(other.y-here.y)<=.40f ? sq :
						(std::numeric_limits<float>::infinity)();
				});
				const auto* target=enemy.IsValid() ? world.GetTransform(enemy) : nullptr;
				if (IsDefenderWallArcher(slot)) {
					const float sq=target ? squared(feet.x-target->position.x)+squared(feet.z-target->position.z) :
						(std::numeric_limits<float>::infinity)();
					if (TickWallArcherSidearm(world,physics,actors[i],ai,i,member,false,true,enemy,sq,dt)) continue;
				}
				if (target) { OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt); continue; }
				if (d.join && JoinDropLane(world,physics,actors[i],member,*d.join,d.station)) continue;
				if (d.join || (!verified.gateOpen && !verified.rubbleOpen)) {
					if (ai.ranged) { ai.localStationActive=false; HoldBow(ai,bowPaces_[i],i*kSentryCursorStride); }
					else { Order(ai,feet); d.station=feet; }
					continue;
				}
				// No local opening: the existing signed gate/reentry planner
				// can still bring an outside guard home.
				ai.meleeDefenseTargetLimit=d.prior;
				d.overrideLimit=false;
			}
			if (IsDefenderWallArcher(slot) && !archerOnFlight) {
				const auto peer=frontContacts_[i].Current([&](std::size_t j){ return contactScore(i,j); });
				const bool availableOnWall=wallHeight && !stair.lane;
				const bool availableInWard=(highridge || mistbank) && inCourt && member.grounded && !stair.lane;
				const bool assignedDeck=availableOnWall && !closing.sendDeckToCourt;
				const auto enemy=(availableOnWall || availableInWard) && peer<actors.size() ? actors[peer] : EcsEntity{};
				const float score=enemy.IsValid() ? contactScore(i,peer) : (std::numeric_limits<float>::infinity)();
				if (TickWallArcherSidearm(world,physics,actors[i],ai,i,member,availableOnWall,availableInWard,enemy,score,dt)) {
					if (cityBow) ClearMistbankBowOrder(*cityBow,&ai);
					if (armouryTrip_.actor==i) EndArmourySupply(i,&ai,true);
					EndOuterSupplyApproach(i);
					if (supplyTrip.user.Valid()) InterruptWallSupply(i,member,assignedDeck,rubbleOpen,perimeter,dt,"near_enemy");
					continue;
				}
				if (cityBow && assignedDeck && !courtFlight && !hasSideTask && !finishingEntry && ai.enabled) {
					const auto hit=readStairGround(member);
					const auto footing=IsekaiMistbankBowSupply::Support(cityBow->wing,
						hit.hit && structure.OwnsGround(world,hit.ownerKey),hit.role==PhysicsColliderRole::Ground,
						hit.debugName ? hit.debugName : "",hit.position.y,hit.normal.y);
					if (TickMistbankBowSupply(world,physics,actors[i],i,*cityBow,member,footing,enemy.IsValid(),dt,
						citySupplyOccupants[cityBow->wing]>0 && footing!=IsekaiMistbankBowSupply::Footing::Alcove))
						continue;
				}
				if (armouryEnabled_ && TickArmourySupply(world,physics,structure,actors[i],i,member,
					availableInWard && !attackerInArmoury && !enemy.IsValid(),armouryApproacher==i,dt)) continue;
				if (perimeter && !supplyTrip.user.Valid() &&
					TickOuterSupplyApproach(world,physics,actors[i],i,member,assignedDeck && !enemy.IsValid(),*perimeter,dt))
					continue;
				const auto& approach=outerSupplyTrips_[i];
				const auto wing=supplyTrip.user.Valid() ? supplyTrip.wing : approach.user.Valid() ? approach.wing :
					IsekaiCastleMap::WallSupplyPreferredWing(LocalPoint(feet),rubbleOpen);
				const auto departure=approach.user.Valid() ? std::optional<IsekaiCastleMap::Point>{approach.post} : std::nullopt;
				std::optional<IsekaiCastleMap::Point> outerPost;
				if (perimeter) {
					const auto watch=IsekaiHighridgeWatchPosts::Assigned(map,slot);
					outerPost=IsekaiHighridgeWallSupplyRoute::ReturnPost(*perimeter,departure,
						watch ? std::optional<IsekaiCastleMap::Point>{watch->feet} : std::nullopt);
				}
				const bool supplied=TickWallSupply(world,physics,structure,actors[i],i,wing,member,assignedDeck,
					!enemy.IsValid(),rubbleOpen,perimeter,outerPost,dt);
				if (supplyTrip.user.Valid()) EndOuterSupplyApproach(i);
				if (supplied) continue;
			}
			const bool dispersingGround=i<groundDispersal.size() && groundDispersal[i];
			if (finishingEntry && stair.lane && stair.ascend &&
				stair.phase==IsekaiCastleMap::CourtStairPhase::Approach) {
				stair={}; // door handoff must precede an unstarted stair
				stairApproachProgress_[i]={};
			}
			if (hasSideTask && !committedSideTask && advanceSideStair(i,sideLane)) continue;
			if (i<kAttackerCount && lipWalks_[i].ticket.Valid() &&
				AdvanceLadderLipWalk(world,physics,actors[i],ai,feet,member.grounded,groundContactStep,i)) continue;
			const auto nextMistbankOrder=[&](IsekaiCastleMap::Point here) {
				float radius=0.f,height=0.f;
				const bool hasCapsule=world.TryGetCharacterBodyCapsule(actors[i],radius,height);
				return mistbank_->Issued(i,here,slot,hasCapsule ? radius : 0.f);
			};
			bool waitForWardSight=false;
			if (mistbank && mistbank_ && i<kAttackerCount && current.defenders>1u &&
				cityCourtBowReady[i] && ai.ranged && !finishingEntry && !groundCrossing) {
				const auto* vital=world.GetCombatStats(actors[i]);
				auto released=FrontContact::None;
				const auto target=mistbank_->WardBowTarget(i,vital && vital->arrows.HasArrow(),
					current.defenders,groundContactStep,refreshLocalContacts,
					[&](std::size_t peer){ return cityBowShotScore(i,peer); },
					[&](std::size_t peer){ return cityBowShotClear(i,peer); },&released);
				if (target<actors.size()) {
					RestoreBow(ai,bowPaces_[i]);
					OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),actors[target],dt);
					continue;
				}
				if (released<actors.size())
					MistbankOrders::ReleaseWardBowFocus(ai,world.GetCombatActionState(actors[i]),actors[released]);
				waitForWardSight=mistbank_->WardBowWaitingForSight(i,groundContactStep) && !ai.explicitWorldTarget.IsValid();
			}
			if (mistbank_ && mistbank && mistbank_->eligible[i] && !finishingEntry && !groundCrossing) {
				using namespace IsekaiMistbankDistrict;
				const auto here=LocalPoint(feet);
				if (mistbank_->duty[i]==ContactDuty::BowReserve) {
					if (cityDirectBow && cityDirectBow->actor==i && ai.ranged) {
						RestoreBow(ai,bowPaces_[i]);
						OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),actors[cityDirectBow->target],dt);
						continue;
					}
					if (!cityDirectBow && mistbank_->BowContact(i)) {
						RestoreBow(ai,bowPaces_[i]);
						if (const auto next=nextMistbankOrder(here)) {
							const auto p=ToWorld(*next);
							Order(ai,{p.x,p.y,p.z},IsekaiLocalStationArrival::Mode::FinalAlignment);
							mistbank_->last[i]=p;
							continue;
						}
					}
				}
			}
			if (mistbank_ && mistbank && mistbank_->duty[i]==IsekaiMistbankDistrict::ContactDuty::Infantry &&
				!finishingEntry && !groundCrossing) {
				using namespace IsekaiMistbankDistrict;
				const auto here=LocalPoint(feet);
				const auto issued=nextMistbankOrder(here);
				const auto engaged=issued || Venue(here).has_value();
				const auto enemy=engaged ? closeOpponent(i,[&](IsekaiCastleMap::Point at,std::size_t peer) {
					const float range=(std::min)(ai.attackRange,1.85f);
					const float sq=squared(here.x-at.x)+squared(here.z-at.z);
					return members[peer].standing.place==FrontPlace::Court && range>0.f &&
						std::fabs(here.y-at.y)<.40f && sq<=range*range ? sq : (std::numeric_limits<float>::infinity)();
				}) : EcsEntity{};
				if (enemy.IsValid()) {
					OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
					continue;
				}
				if (issued) {
					const auto p=IsekaiCastleMap::ToWorld(*issued);
					Order(ai,{p.x,p.y,p.z},IsekaiLocalStationArrival::Mode::FinalAlignment);
					mistbank_->last[i]=p;
					continue;
				}
			}
			const auto wardOrder=std::find_if(wardSearch_.begin(),wardSearch_.end(),[&](const auto& search) {
				return search.actor==i && search.next.has_value();
			});
			if (wardOrder!=wardSearch_.end() && member.grounded && !finishingEntry && !stair.lane) {
				if (assaultArcher(i)) RestoreBow(ai,bowPaces_[i]); // release stationary outdoor pace before following the room route
				const auto local=LocalPoint(feet);
				// A nearby reachable opponent may intercept a room detail;
				// don't walk through the opponent to reach the assigned target.
				EcsEntity enemy{};
				if (ai.ranged) {
					// Don't make a bowman run into the enemy with a clear shot.
					// The standard ranged controller still owns aiming and fire.
					const auto k=wardOrder->target;
					const auto& at=members[k].feet;
					const float range=ai.attackRange;
					if (range>0.f && squared(feet.x-at.x)+squared(feet.y-at.y)+squared(feet.z-at.z)<=range*range &&
						ai.meleeDefenseTargetLimit.AllowsFrom(feet.x,feet.y,feet.z,at.x,at.y,at.z) &&
						CombatWorldObstruction::Query(&physics,actors[i].id,actors[k].id,
							{feet.x,feet.y+ai.projectileLaunchHeight,feet.z},{at.x,at.y+1.05f,at.z}).AllowsDamage())
						enemy=actors[k];
				} else enemy=closeOpponent(i,[&](IsekaiCastleMap::Point at,std::size_t) {
					const float reach=(std::min)(ai.attackRange,1.85f);
					const float sq=squared(local.x-at.x)+squared(local.z-at.z);
					return reach>0.f && std::fabs(local.y-at.y)<.40f && sq<=reach*reach ?
						sq : (std::numeric_limits<float>::infinity)();
				});
				if (enemy.IsValid()) OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
				else {
					const auto p=IsekaiCastleMap::ToWorld(*wardOrder->next);
					Order(ai,{p.x,p.y,p.z});
				}
				continue;
			}
			if (!groundCrossing && slot.side==Side::Attackers && member.grounded && member.standing.place==FrontPlace::Outside) {
				using namespace IsekaiCastleMap;
				const auto foot=LocalPoint(feet);
				if (ramTransit && !finishingEntry && !stair.lane && ai.enabled) {
					if (const auto post=GateRamReserveCrewPost(slot)) {
						if (const auto enemy=currentContact(i); enemy.IsValid())
							OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
						else if (orderLadderApron(i,ai,feet,*post)!=ApronOrder::Unreachable) ++directorOrders_[0];
						continue;
					}
				}
				bool handlingLadderTraffic=false;
				if (crossingCount && ai.enabled && !assaultArcher(i) && !ai.ranged && !finishingEntry && !stair.lane) {
					const IsekaiCastleLadder::Actor peer{actors[i].id,actors[i].generation};
					for (std::size_t k=0;k<crossingCount;++k) {
						const auto& request=crossingRequests[k];
						if (request.peer!=peer || IsLadderQueueHead(i)) continue;
						const auto* action=world.GetCombatActionState(actors[i]);
						const auto* hp=world.GetCombatStats(actors[i]);
						if (!action || !hp || hp->hitStunRemaining>0.f || action->moveLockRemaining>0.f ||
							action->current!=EcsCombatActionId::None || action->queued!=EcsCombatActionId::None) break;
						const auto& ticket=request.ticket;
						const auto step=ladderCrossingYields_[request.lane][ticket.channel].WalkCrossing(
							apronRoute,ticket,peer,groundContactStep,foot,request.riderFeet);
						if (!step) continue; // normal orders retain authority if no safe lateral leg
						if (TraceLadderBlockers() && ladderSiblingWalkReports_<8u) {
							auto& sample=ladderCrossingWalks_[request.lane][ticket.channel];
							if (sample.peer!=peer || sample.serial!=ticket.serial || sample.step+1u!=groundContactStep)
								sample={peer,ticket.serial,groundContactStep,foot,step->target,false};
							else {
								sample.step=groundContactStep;
								const float dx=sample.goal.x-sample.start.x;
								if (!sample.reported && std::fabs(dx)>.18f &&
									std::copysign(1.f,dx)*(foot.x-sample.start.x)>=.18f) {
									sample.reported=true;
									++ladderSiblingWalkReports_;
									std::printf("[CloudbreakCrossingYieldWalk] lane=%zu channel=%zu ticket=%llu tick=%llu "
										"rider=%u:%u peer=%u:%u startX=%.5f feetX=%.5f goalX=%.5f\n",
										request.lane,ticket.channel,static_cast<unsigned long long>(ticket.serial),
										static_cast<unsigned long long>(groundContactStep),ticket.actor.id,ticket.actor.generation,
										peer.id,peer.generation,sample.start.x,foot.x,sample.goal.x);
								}
							}
						}
						const auto target=ToWorld(step->target);
						Order(ai,{target.x,feet.y,target.z});
						handlingLadderTraffic=true;
						break;
					}
				}
				if (handlingLadderTraffic) continue;
				if (slot.role==Role::EngineCrew && !CanFollowSupportOrders(slot,entryRoutes))
					for (std::size_t lane=0;lane<carriage.size();++lane) if (const auto& cart=carriage[lane]) {
						if (!entryRoutes.planned.ladderGear[lane] || slot.zone!=LadderCompany(lane) ||
							cart->phase>=BattleWorks::LadderPhase::Open || Same(cart->crew[0],actors[i]) || Same(cart->crew[1],actors[i])) continue;
						const auto local=LocalPoint({cart->feet.x,cart->feet.y,cart->feet.z});
						if (orderLadderApron(i,ai,feet,LadderSpareCrewPost(slot,lane,local))!=ApronOrder::Unreachable) ++directorOrders_[1];
						handlingLadderTraffic=true;
						break;
					}
				if (handlingLadderTraffic) continue;
			}
			if (i<kAttackerCount && deckExits_[i]) {
				using namespace IsekaiCastleMap;
				auto& arrival=deckExits_[i];
				const auto local=LocalPoint(feet);
				const auto step=PlanLadderDeckExit(*arrival,local,member.grounded);
				if (step.phase==DeckExitPhase::Clear || step.phase==DeckExitPhase::Invalid) {
					if (step.phase==DeckExitPhase::Clear) ++clearedDeckExits_[arrival->wing];
					arrival.reset(); // Ordinary combat and stairs take over below.
				} else {
					RestoreBow(ai,bowPaces_[i]);
					if (step.phase==DeckExitPhase::AwaitSupport) { ai.localStationActive=false; continue; }
					DeckExitCapsule mover;
					const bool spread=step.phase==DeckExitPhase::SpreadSideways;
					const bool bodyMeasured=!spread || world.TryGetCharacterBodyCapsule(actors[i],mover.radius,mover.height);
					const auto closeEnemy=closeOpponent(i,[&](IsekaiCastleMap::Point point,std::size_t peer) {
						const float score=LadderDeckExitThreatSq(local,point,ai.attackRange);
						if (!spread || !std::isfinite(score)) return score;
						DeckExitCapsule other;
						return bodyMeasured && world.TryGetCharacterBodyCapsule(actors[peer],other.radius,other.height) &&
							BlocksLadderSideExit(step,local,mover,point,other) ? score : (std::numeric_limits<float>::infinity)();
					});
					if (closeEnemy.IsValid()) {
						OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),closeEnemy,dt);
						++deckExitCounts_[1];
					} else {
						const auto p=ToWorld(step.goal);
						Order(ai,{p.x,p.y,p.z});
						++deckExitCounts_[0];
					}
					continue;
				}
			}
			if (slot.side==Side::Attackers && RecallCourtAttackAscent(stair,LocalPoint(feet),member.grounded,settledCourtDefender)) {
				// The courtyard has a real opponent again; only walking to a
				// stair is interruptible. Treads and both exits still own travel.
				stair={};
				ai.localStationActive=false;
			}
			const bool recalledToWall=slot.side==Side::Defenders &&
				RecallWallDefenseDescent(stair,LocalPoint(feet),member.standing,rubbleOpen,attackersOnFront);
			if (recalledToWall) {
				stair={};
				ai.localStationActive=false;
			}
			if (stair.lane) {
				RestoreBow(ai,bowPaces_[i]);
				if (advanceStair(i)) continue;
				stair={};
			}
			if (member.standing.place==FrontPlace::Transit) {
				// An uncommitted actor on a tread can fight ordinarily but
				// does not inherit either floor's NPC orders by height alone.
				ai.localStationActive=false;
				continue;
			}
			if (HasRiftOrder(i)) {
				const auto here=LocalPoint(feet);
				const auto enemy=closeOpponent(i,[&](IsekaiCastleMap::Point at,std::size_t) {
					const float reach=(std::min)(ai.attackRange,1.85f);
					const float sq=squared(here.x-at.x)+squared(here.z-at.z);
					return reach>0.f && std::fabs(at.y-here.y)<.40f && sq<=reach*reach ?
						sq : (std::numeric_limits<float>::infinity)();
				});
				if (enemy.IsValid()) OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
				else if (const auto goal=riftOrders_->Goal(i)) {
					const auto target=IsekaiCastleMap::ToWorld(*goal);
					Order(ai,{target.x,target.y,target.z},Arrival::FinalAlignment);
				}
				continue;
			}
			if (slot.side == Side::Defenders) {
				const bool deckBow = IsDefenderWallArcher(slot);
				if (!wallHeight) RestoreBow(ai,bowPaces_[i]);
				const auto local=LocalPoint(feet);
				if (mistbank && mistbankWallRelief_.actor==i && wallHeight && member.grounded) {
					auto& relief=mistbankWallRelief_;
					const auto opponent=closeOpponent(i,[&](CityFlight::Point at,std::size_t peer) {
						const float reach=(std::min)(ai.attackRange,1.85f);
						return cityReliefTarget(peer) && cityWallCourse.LocalContact(local,at,reach) ?
							squared(local.x-at.x)+squared(local.z-at.z) : (std::numeric_limits<float>::infinity)();
					});
					if (opponent.IsValid()) {
						relief.goal.reset();
						OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),opponent,dt);
						continue;
					}
					const auto at=LocalPoint(members[relief.peer].feet);
					if (const auto next=cityWallCourse.Next(local,at)) {
						const auto p=ToWorld(*next);
						relief.goal=DirectX::XMFLOAT3{p.x,p.y,p.z};
						Order(ai,*relief.goal,IsekaiLocalStationArrival::Mode::FinalAlignment);
						continue;
					}
					ClearMistbankWallRelief(&ai);
				}
				const auto counterFront=counterpush_.Front();
				const auto own=counterFront ?
					std::find_if(counterpushFile_.begin(),counterpushFile_.end(),[&](const CounterpushOrder& x) {
						return x.actor.IsValid() && Same(x.actor,actors[i]);
					}) : counterpushFile_.end();
				if (counterFront && !counterpush_.Recalling()) {
					if (own!=counterpushFile_.end() && member.grounded) {
						using namespace IsekaiCastleMap;
						const bool open=*counterFront==CourtFront::Gate ? verified.gateOpen : verified.rubbleOpen;
						if (const auto step=PlanCounterpushStep(local,own->lane,open,apronSolids,apronRoute,
							counterpushPressure_[static_cast<unsigned>(*counterFront)])) {
							if (local.z<kFrontOuterZ) {
								const auto target=closeOpponent(i,[&](IsekaiCastleMap::Point enemy,std::size_t) {
									const float reach=(std::min)(ai.attackRange,1.85f);
									const float d=squared(enemy.x-local.x)+squared(enemy.z-local.z);
									return CounterpushThreat(enemy,*counterFront) && reach>0.f && d<=reach*reach ? d :
										(std::numeric_limits<float>::infinity)();
								});
								if (target.IsValid()) {
									OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),target,dt);
									continue;
								}
							}
							const auto p=ToWorld(*step);
							own->outboundStation=p;
							Order(ai,{p.x,p.y,p.z});
							continue;
						}
						counterpush_.Recall();
						RestoreCounterpushLimits(world);
					}
				}
				const bool recallPending=counterpush_.Recalling() && own!=counterpushFile_.end() &&
					!IsekaiCastleMap::CounterpushReturnedToCourt(local,member.grounded,own->inbound);
				if (mistbank && member.standing.place==FrontPlace::Outside &&
					IsekaiMistbankExteriorRecovery::OutsideApproach(local)) {
					if (!member.grounded) { ai.localStationActive=false; continue; }
					if (verified.gateOpen || verified.rubbleOpen) if (const auto next=readCityExteriorLeg(i)) {
						const auto target=IsekaiCastleMap::ToWorld(*next);
						Order(ai,{target.x,target.y,target.z},IsekaiLocalStationArrival::Mode::FinalAlignment);
						continue;
					}
					Order(ai,feet);
					continue;
				}
				if (recallPending || (member.standing.place==FrontPlace::Outside && IsekaiCastleMap::OnGuardRecoveryFrontage(local))) {
					using namespace IsekaiCastleMap;
					if (!member.grounded) { ai.localStationActive=false; continue; }
					const auto next=recallPending ? PlanCounterpushRecall(local,true,verified.gateOpen,verified.rubbleOpen,
						apronSolids,apronRoute,own->lane,own->inbound) :
						PlanGuardReentry(local,true,verified.gateOpen,verified.rubbleOpen,apronSolids,apronRoute);
					if (!next) { Order(ai,feet); continue; }
					if (recallPending) own->inbound=next->front;
					if (!ai.ranged && OnGroundEntryThroat(local,next->front,true)) {
						const auto enemy=closeOpponent(i,[&](IsekaiCastleMap::Point point,std::size_t) {
							return GroundEntryMeleeContactSq(local,point,next->front,true,ai.attackRange);
						});
						if (enemy.IsValid()) { OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt); continue; }
					}
					const auto target=ToWorld(next->goal);
					Order(ai,{target.x,target.y,target.z});
					continue;
				}
				const auto homeLocal=IsekaiHighridgeWatchPosts::DeploymentFeet(map,slot);
				const auto home=IsekaiCastleMap::ToWorld(homeLocal);
				if (wallHeight && closing.sendDeckToCourt) {
					RestoreBow(ai,bowPaces_[i]);
					if (defenderSideRoute(i,local)) {
						// This unit has no side-stair order yet. Do not crowd the
						// mouth or preempt the current rider by entering another queue.
						Order(ai,feet);
						continue;
					}
					if (const auto lane=frontDeckStair(local)) {
						stair=IsekaiCastleMap::DirectedCourtStair(lane,false);
						advanceStair(i);
						continue;
					}
				}
				if (closing.sendReserveOntoWall && IsekaiCastleMap::CourtWallResponseEligible(slot) &&
					IsekaiCastleMap::OnCourtyardResponseFloor(local,member.grounded) && !wallResponse_.Contains(i) &&
					wallResponse_.Count()<IsekaiCastleMap::CourtWallResponseBudget::Limit) {
					using namespace IsekaiCastleMap;
					std::array<bool,2> reachable{};
					for (unsigned candidate:{1u,2u}) if (wallPressure[candidate-1])
						reachable[candidate-1]=canBeginWallRelief(local,candidate);
					const auto lane=wallResponse_.ChooseStair(wallPressure,reachable,StairForDeckX(local.x,false));
					if (wallResponse_.Dispatch(i,slot,true,lane)) {
						RestoreBow(ai,bowPaces_[i]);
						stair=DirectedCourtStair(lane,true);
						if (advanceStair(i)) continue;
						stair={};
						wallResponse_.Release(i);
					}
				}
				if (deckBow && wallHeight) {
					const auto enemy=currentContact(i);
					if (const auto post=IsekaiHighridgeWatchPosts::Assigned(map,slot);
						perimeter && post && member.grounded && !enemy.IsValid() && !IsekaiHighridgeWatchPosts::AtPost(local,*post)) {
						if (const auto next=perimeter->Next(local,post->feet)) {
							RestoreBow(ai,bowPaces_[i]);
							const auto lead=IsekaiCastleMap::ToWorld(*next);
							Order(ai,{lead.x,lead.y,lead.z});
							continue;
						}
					}
					// Use ordinary aimed shots and damage, but search for a clear
					// firing lane without leaving the deck or chasing downhill.
					ai.localStationActive = false;
					HoldBow(ai,bowPaces_[i],i*kSentryCursorStride);
					if (enemy.IsValid()) {
						OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
						++directorOrders_[3];
					}
					continue;
				}
				if (director_.AssignWallContact(slot,member.standing)) {
					if (const auto enemy=currentContact(i); enemy.IsValid()) {
						OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
						++directorOrders_[2];
						continue;
					}
				}
				if (const auto sentry=IsekaiCastleMap::WingSentryAssignment(slot);
					sentry && wallHeight && IsekaiCastleMap::InWingBattleStrip(LocalPoint(feet),*sentry)) {
					const auto post=IsekaiCastleMap::ToWorld(IsekaiCastleMap::WingSentryPost(slot));
					if (member.grounded && squared(feet.x-post.x)+squared(feet.z-post.z)<.45f*.45f)
						++wingGuardsAtPost_[*sentry];
					if (const auto enemy=currentContact(i); enemy.IsValid())
						OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
					else if (wingPressure_[*sentry]) Order(ai,{post.x,post.y,post.z});
					else Order(ai,{home.x,home.y,home.z});
					continue;
				}
				if (const auto duty=IsekaiCastleMap::CourtReserveDuty(slot);
					duty && !wallHeight && std::fabs(feet.y-IsekaiCastleMap::kCourtY)<.40f) {
					const auto key=static_cast<std::size_t>(duty->front);
					const auto post=IsekaiCastleMap::ToWorld(IsekaiCastleMap::CourtGuardPost(*duty));
					if (member.grounded && squared(feet.x-post.x)+squared(feet.z-post.z)<.45f*.45f)
						++courtGuardsAtPost_[key];
					if (const auto enemy=currentContact(i); enemy.IsValid()) {
						OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
						continue;
					}
					if (courtPressure_[key]>0.f || (courtOpen[key] && counterpushGuardFront==duty->front))
						Order(ai,{post.x,post.y,post.z});
					else if (std::fabs(feet.y-home.y)<=.35f) Order(ai,{home.x,home.y,home.z});
					else Order(ai,feet);
					continue;
				}
				if (!refresh && !recalledToWall) continue;
				bool threatened = false;
				for (std::size_t t=0; t<kAttackerCount; ++t)
					if (members[t].alive && !members[t].traversing && std::fabs(feet.y-members[t].feet.y) < .9f &&
						squared(feet.x-members[t].feet.x)+squared(feet.z-members[t].feet.z) < (wallHeight ? 6.f*6.f : 12.f*12.f) &&
						members[t].standing.place==(wallHeight ? FrontPlace::Wall : FrontPlace::Court)) { threatened = true; break; }
				if (threatened) ai.localStationActive = false;
				else if (std::fabs(feet.y-home.y) <= .35f) {
					const bool canReturn=!wallHeight || CanReturnToFrontWallPost(local,homeLocal,rubbleOpen);
					Order(ai,canReturn ? DirectX::XMFLOAT3{home.x,home.y,home.z} : feet);
				}
				else if (!wallHeight && inCourt && !deckDrops_[i-kAttackerCount].displaced &&
					home.y > IsekaiCastleMap::kWallWalkY-.45f &&
					IsekaiHighridgeSideStairs::CanRestaffWatch(closing.sendDeckToCourt,current.courtAttackers!=0,
						current.transitingAttackers!=0,current.outsideAttackers!=0)) {
					if (sideRestaffLanes[i-kAttackerCount]) {
						// Wait clear of the lane, not in a second queue at the front stair.
						Order(ai,feet);
					} else {
						stair=IsekaiCastleMap::DirectedCourtStair(NearestStair(home.x,rubbleOpen),true);
						advanceStair(i);
					}
				}
				else {
					// A redeployed defender has no reachable home on this floor.
					// Keep the current interior position rather than creating a sortie.
					if (!wallHeight && !current.courtAttackers && current.outsideAttackers)
						Order(ai,feet);
					else ai.localStationActive = false;
				}
				continue;
			}
			const bool keepsBowCover=!groundCrossing && IsekaiCastleMap::KeepAssaultBowCover(slot,wallHeight,inCourt,entryRoutes);
			if (mistbank && !groundCrossing && !finishingEntry && member.standing.place==FrontPlace::Outside &&
				IsekaiMistbankExteriorRecovery::NeedsAttackHandoff(map,LocalPoint(feet))) {
				// Never fall through to a direct ladder walk or an old-map gate
				// order from the far side of the city. Rejoin the local planner
				// before it grants a lane; no ticket or crossing is created here.
				groundApronIntents_[i]={};
				ladderApronIntents_[i]={};
				bowApronIntents_[i]={};
				RestoreBow(ai,bowPaces_[i]);
				ai.localStationActive=false;
				if (member.grounded && ai.enabled &&
					IsekaiMistbankExteriorRecovery::HasAttackHandoffDuty(entryFor(i),keepsBowCover))
					if (const auto next=readCityExteriorLeg(i)) {
						const auto target=IsekaiCastleMap::ToWorld(*next);
						Order(ai,{target.x,target.y,target.z},Arrival::FinalAlignment);
					}
				continue;
			}
			if (keepsBowCover) {
				using namespace IsekaiCastleMap;
				const auto point=AssaultBowPost(slot);
				const auto here=LocalPoint(feet);
				auto& intent=bowApronIntents_[i];
				const auto wing=IsekaiHighridgeLadderShelter::CityAssaultBowShelterWing(map,slot,here,
					member.grounded && !member.traversing && member.standing.place==FrontPlace::Outside,
					ai.ranged && ai.projectileKind==EcsProjectileKind::Arrow && !wallSidearms_[i].decision.sword);
				if (wing) {
					const auto* action=world.GetCombatActionState(actors[i]);
					const bool free=action && action->current==EcsCombatActionId::None && action->queued==EcsCombatActionId::None &&
						action->moveLockRemaining<=0.f && action->hitStopRemaining<=0.f;
					const bool crossing=finishingEntry || marchingGround_[i] || hasSideTask || stair.lane ||
						sideFlight || courtFlight || IsLadderQueueHead(i);
					if (IsekaiHighridgeLadderShelter::CanOfferAssaultBowShelter(
						ladderGroundShelterThreats_[*wing].ForPost(0).Valid(),crossing,free) && tryScreenSeat(i,*wing,ai)) {
						intent={};
						RestoreBow(ai,bowPaces_[i]); // the same seat also serves non-head waiting infantry
						continue;
					}
				}
				if (HoldsAssaultBowPost(here,point,member.grounded,bowPaces_[i].holding)) {
					intent={};
					ai.localStationActive=false;
					HoldBow(ai,bowPaces_[i],i*kSentryCursorStride);
					UpdateAssaultBowFocus(ai,slot,here,verified);
				} else {
					RestoreBow(ai,bowPaces_[i]);
					if (!member.grounded) ai.localStationActive=false;
					else if (auto step=AssaultBowStep(here,point,true,apronSolids,apronRoute,intent);
						step && (!keepRamCrossing || (step=ramCrossRoute_.TrafficLeg(here,point,static_cast<unsigned>(i))))) {
						const auto target=ToWorld(*step);
						Order(ai,{target.x,target.y,target.z});
					} else Order(ai,feet);
				}
				continue;
			}
			if (IsekaiCastleMap::HasAssaultBowPost(slot)) bowApronIntents_[i]={};
			if (bowPaces_[i].holding) RestoreBow(ai,bowPaces_[i]);
			if (slot.role != Role::Assault && !CanFollowSupportOrders(slot,entryRoutes) &&
				!(wallHeight || inCourt || groundCrossing)) continue;
			if (wallHeight) {
				using namespace IsekaiCastleMap;
				if (const auto enemy=currentContact(i); enemy.IsValid()) {
					// A real landed soldier may fight a defender blocking the
					// landing before ordinary transfer to the main deck.
					OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
					continue;
				}
				const auto local=LocalPoint(feet);
				if (mistbank_ && mistbank && cityWallPursuer(i)) {
					const auto& assignments=mistbank_->wallPursuits;
					const auto pursuit=std::find_if(assignments.begin(),assignments.end(),
						[&](const auto& detail){return detail.actor==i && cityWallTarget(detail.target);});
					if (pursuit!=assignments.end()) {
						const auto target=LocalPoint(members[pursuit->target].feet);
						if (cityWallCourse.ProjectForPursuit(local) && cityWallCourse.ProjectForPursuit(target)) {
							const auto enemy=closeOpponent(i,[&](IsekaiCastleMap::Point at,std::size_t peer) {
								const float reach=(std::min)(ai.attackRange,1.85f);
								return cityWallTarget(peer) && cityWallCourse.LocalContact(local,at,reach) ?
									squared(local.x-at.x)+squared(local.z-at.z) : (std::numeric_limits<float>::infinity)();
							});
							if (enemy.IsValid()) {
								OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
								continue;
							}
							if (const auto corner=cityWallCourse.Next(local,target)) {
								const auto p=ToWorld(*corner);
								Order(ai,{p.x,p.y,p.z},IsekaiLocalStationArrival::Mode::FinalAlignment);
								mistbank_->last[i]=p;
								continue;
							}
						}
					}
				}
				if (perimeter && i<kAttackerCount && sideStairWallGoals_[i]) {
					const auto target=sideWallTargets[sideStairWallGoals_[i]-1];
					if (target) if (const auto next=perimeter->Next(local,*target)) {
						const auto p=ToWorld(*next);
						Order(ai,{p.x,p.y,p.z});
						continue;
					}
					sideStairWallGoals_[i]=0;
				}
				if (current.defenders==1 && perimeterDefender && member.grounded) {
					if (mistbank && !ai.ranged) {
						const auto enemy=closeOpponent(i,[&](IsekaiCastleMap::Point at,std::size_t peer) {
							const float reach=(std::min)(ai.attackRange,1.85f);
							const float sq=squared(local.x-at.x)+squared(local.z-at.z);
							return members[peer].standing.place==FrontPlace::Wall && reach>0.f &&
								std::fabs(local.y-at.y)<.40f && sq<=reach*reach ? sq : (std::numeric_limits<float>::infinity)();
						});
						if (enemy.IsValid()) {
							OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
							continue;
						}
					}
					const auto corner=perimeter ? perimeter->Next(local,*perimeterDefender) :
						mistbank ? IsekaiMistbankRampart::Course(rubbleOpen).Next(local,*perimeterDefender) :
						PerimeterChaseCorner(local,*perimeterDefender,rubbleOpen);
					if (corner) {
						const auto p=ToWorld(*corner);
						Order(ai,{p.x,p.y,p.z},mistbank ? IsekaiLocalStationArrival::Mode::FinalAlignment :
							IsekaiLocalStationArrival::Mode::Standard);
						continue;
					}
				}
				if (const auto target=OnlyDefenderTreadTarget(current,local.x);
					target && member.grounded && OnCourtStairUpperDeck(local,rubbleOpen)) {
					stair=DirectedCourtStair(DescendToTreadTarget(local.x,target,rubbleOpen),false);
					advanceStair(i);
					continue;
				}
				const unsigned localStair=rubbleOpen ? SplitFrontStair(local) : 0;
				if (DescendSplitFront(localStair,rubbleOpen,settledFrontDefenders,settledCourtDefender) ||
					(!current.wallDefenders && current.courtDefenders)) {
					const auto lane=localStair ? localStair : frontDeckStair(local);
					if (lane) {
						stair=DirectedCourtStair(lane,false);
						advanceStair(i);
					}
				}
				// Move sideways off the ladder dismount into the same
				// wing's supported route, not across the open court in XZ.
				else if (const auto exit=ConnectWingToMainDeck({feet.x-kWorldOriginX,feet.y,feet.z-kWorldOriginZ})) {
					const auto p=ToWorld(*exit);
					Order(ai,{p.x,p.y,p.z});
				}
				else ai.localStationActive = false;
				continue;
			}
			if (inCourt && !finishingEntry) {
				if (i==roomSearchActor_ && roomSearchGoal) {
					using namespace IsekaiCastleMap;
					const auto local=LocalPoint(feet);
					const auto enemy=closeOpponent(i,[&](IsekaiCastleMap::Point at,std::size_t) {
						const float reach=(std::min)(ai.attackRange,1.85f);
						const float sq=squared(local.x-at.x)+squared(local.z-at.z);
						return reach>0.f && std::fabs(local.y-at.y)<.40f && sq<=reach*reach ?
							sq : (std::numeric_limits<float>::infinity)();
					});
					if (enemy.IsValid()) OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),enemy,dt);
					else { const auto p=ToWorld(*roomSearchGoal); Order(ai,{p.x,p.y,p.z}); }
					continue;
				}
				// The only way from court to a live higher target is a real
				// staircase. Do not chase the target's XZ into the wall below.
				if (const auto plan=PlanCourtAttackAscent(LocalPoint(feet),member.grounded,rubbleOpen,current,
					settledWallDefender,settledFrontDefenders,courtAscentQueue_,perimeter); plan.lane) {
					stair=plan;
					courtAscentQueue_.Observe(stair);
					advanceStair(i);
				} else if (waitForWardSight) {
					// Move only an idle archer on a certified exterior leg.
					// Reacquisition still measures real sight from current feet.
					const auto* action=world.GetCombatActionState(actors[i]);
					const auto* stats=world.GetCombatStats(actors[i]);
					const bool free=stats && stats->hitStunRemaining<=0.f && action && action->current==EcsCombatActionId::None &&
						action->queued==EcsCombatActionId::None && action->hitStopRemaining<=0.f &&
						action->moveLockRemaining<=0.f;
					const auto next=mistbank_->ReangleWardBow(i,groundContactStep,LocalPoint(feet),ai.preferredDistance,
						ai.moveSpeed,dt,free,[&](std::size_t target) {
							return target>=kAttackerCount && target<members.size() && cityCourtBowTargets[target-kAttackerCount];
						},[&](IsekaiCastleMap::Point goal,std::size_t target) {
							const auto at=IsekaiCastleMap::ToWorld(goal);
							const DirectX::XMFLOAT3 probe{at.x,at.y,at.z};
							return std::isfinite(cityBowShotScoreFrom(i,target,probe)) &&
								readSupportAt(probe).hit && cityBowShotClearFrom(i,target,probe);
						});
					const auto p=next ? IsekaiCastleMap::ToWorld(*next) : IsekaiCastleMap::Point{feet.x,feet.y,feet.z};
					Order(ai,{p.x,p.y,p.z},IsekaiLocalStationArrival::Mode::FinalAlignment);
					mistbank_->last[i]=p;
				} else ai.localStationActive = false;
				continue;
			}
			// A finishing ground crossing retains its verified approach, even
			// when another entry became preferable this step.
			const auto entry=entryFor(i);
			if (ai.enabled && !finishingEntry) ++entryOrders_[entry ? static_cast<std::size_t>(*entry) : 4u];
			if (!entry) {
				// No geometry handoff authorizes entry. Existing combat may still
				// find a reachable opponent; there is no fabricated defeat or warp.
				ai.localStationActive = false;
				groundApronIntents_[i]={};
				continue;
			}
			const auto route=*entry;
			// Once ordered into a verified ground approach, don't pull this
			// grounded soldier back to an apron just because another link opens.
			if (i<marchingGround_.size() && member.grounded && ai.enabled && IsOpenGroundEntry(route,verified))
				marchingGround_[i]=route;
			if (i<divertedLadders_.size() && member.grounded && ai.enabled && StalledLadderDiversion(slot,entryRoutes)==route)
				divertedLadders_[i]=route;
			const unsigned lane = static_cast<unsigned>(route);
			if (member.grounded && ai.enabled && !ai.ranged && (route==Approach::Gate || route==Approach::Rubble)) {
				using namespace IsekaiCastleMap;
				const auto front=route==Approach::Gate ? CourtFront::Gate : CourtFront::WestBreach;
				const bool open=route==Approach::Gate ? approaches.gateOpen : approaches.rubbleOpen;
				const auto local=LocalPoint(feet);
				if (OnGroundEntryThroat(local,front,open) || finishingEntry) {
					auto& sample=entryContacts_[i];
					const auto score=[&](std::size_t hostile) {
						const auto& other=members[hostile];
						const float reject=(std::numeric_limits<float>::infinity)();
						if (!other.grounded) return reject;
						const auto opponent=LocalPoint(other.feet);
						const auto distance=dispersingGround
							? (mistbank ? IsekaiCastleGroundDispersal::ContactSqOnVerifiedFloor(local,opponent,ai.attackRange,
								IsekaiMistbankDistrict::OnFloor) : IsekaiHighridgeGateDispersal::ContactSq(local,opponent,ai.attackRange))
							: GroundEntryMeleeContactSq(local,opponent,front,open,ai.attackRange,finishingEntry.has_value());
						if (!std::isfinite(distance) || !ai.meleeDefenseTargetLimit.AllowsFrom(feet.x,feet.y,feet.z,
							other.feet.x,other.feet.y,other.feet.z)) return reject;
						const auto* hurtbox=world.GetHurtbox(actors[hostile]);
						return hurtbox && hurtbox->enabled ? distance : reject;
					};
					const auto clear=[&](std::size_t hostile) {
						const auto target=members[hostile].feet;
						return CombatWorldObstruction::Query(&physics,actors[i].id,actors[hostile].id,
							{feet.x,feet.y+1.05f,feet.z},{target.x,target.y+1.05f,target.z}).AllowsDamage();
					};
					const auto chosen=sample.Select(groundContactStep,dt,front,finishingEntry.has_value(),open,
						kAttackerCount,actors.size(),score,clear);
					if (chosen<actors.size()) {
						OfferLocalCombat(ai,world.GetCombatActionState(actors[i]),actors[chosen],dt);
						++entryMelee_[static_cast<std::size_t>(front)];
						continue;
					}
				}
			}
			if (finishingEntry) {
				const auto target=IsekaiCastleMap::ToWorld(*finishingEntry);
				Order(ai,{target.x,target.y,target.z});
				continue;
			}
			const auto* link = lane < 2 ? links_[lane] : nullptr;
			if (!link) {
				using namespace IsekaiCastleMap;
				const auto local=LocalPoint(feet);
				if (member.grounded && route==Approach::Gate && !verified.gateOpen && ramTransit) {
					if (auto muster=GateRamMusterPost(slot); muster && LadderApronRoute::OnApron(local)) {
						groundApronIntents_[i]={}; // release legacy closed gate leg until the cart has docked
						muster->y=feet.y;
						if (const auto step=ramMusterRoute_.Next(local,*muster)) {
							const auto p=ToWorld(*step);
							Order(ai,{p.x,feet.y,p.z});
						} else Order(ai,feet);
						continue;
					}
				}
				if (auto step=GuideGroundAssault(route,slot,local,verified.gateOpen,verified.rubbleOpen,
					apronSolids,apronRoute,groundApronIntents_[i],
					{keepGroundCrossing && (route==Approach::Gate || member.grounded),groundCrossing});
					step && (!keepRamCrossing || (step=ramCrossRoute_.TrafficLeg(local,*step,static_cast<unsigned>(i))))) {
					if (keepGroundCrossing && route==Approach::Gate && verified.gateOpen &&
						InCertifiedGateMouthColumn(local) && step->x==local.x && step->z==kGateCourtExitZ)
						++gateMouthStraightOrders_;
					const auto p=ToWorld(*step);
					Order(ai,{p.x,p.y,p.z});
				} else Order(ai,feet);
				continue;
			}
			groundApronIntents_[i]={};
			std::size_t channel = 2;
			Access access=Access::Unavailable;
			if (Ready(lane)) for (std::size_t slotIndex=0; slotIndex<2; ++slotIndex) {
				if (head_[lane].Head(slotIndex)!=i) continue;
				access=readNpcAscentAccess(lane,slotIndex);
				if (access!=Access::Unavailable) channel=slotIndex;
				break;
			}
			if (channel >= 2) {
				const auto staging=IsekaiCastleMap::LadderQueueAnchor(IsekaiCastleMap::kClimbingRoutes[lane],link->Open());
				using namespace IsekaiHighridgeLadderShelter;
				const bool head=head_[lane].Head(0)==i || head_[lane].Head(1)==i;
				if (CanOffer(verified.ladderGear[lane] && link->Open(),head,
					member.grounded && member.standing.place==FrontPlace::Outside && ai.enabled && !ai.ranged &&
					slot.role==Role::Assault && InLocalQueue(map,lane,LocalPoint(feet))) && tryScreenSeat(i,lane,ai))
					continue;
				// Before the lift, keep both crew tracks and the carried ladder
				// clear. Units from a diverted company stage behind the local row.
				const auto goal=IsekaiCastleMap::LadderQueueTarget(staging,LadderQueueRank(slot,lane),0.f,link->Open());
				orderLadderApron(i,ai,feet,goal);
				continue;
			}
			const auto mouth = specs_[lane].channels[channel].lowerLanding;
			const auto goal=approachGoal(lane,channel,access);
			const auto local=LocalPoint(feet);
			const auto sibling=channel^1u;
			std::optional<IsekaiCastleMap::LadderSiblingCorridor> siblingCorridor;
			std::optional<IsekaiCastleMap::LadderApronWalkLeg> nativeYield;
			if (member.grounded && ai.enabled && sibling<specs_[lane].channelCount) {
				if (const auto rider=link->Occupant(sibling); rider && rider->direction==Direction::Ascend) {
					const auto order=link->Order(*rider);
					const auto* pose=world.GetTransform({rider->actor.id,rider->actor.generation});
					const auto& occupied=specs_[lane].channels[sibling];
					// A rider still low enough to overlap a grounded follower gets
					// priority on the marked lane, not in the whole apron.
					float radius=0.f,height=0.f;
					if (order && pose && order->phase!=IsekaiCastleLadder::Phase::Dismount &&
						world.TryGetCharacterBodyCapsule(actors[i],radius,height) && pose->position.y<=local.y+height) {
						using namespace IsekaiCastleMap;
						const auto a=LocalPoint({occupied.lowerLanding.x,occupied.lowerLanding.y,occupied.lowerLanding.z});
						const auto b=LocalPoint({occupied.foot.x,occupied.foot.y,occupied.foot.z});
						siblingCorridor=LadderSiblingCorridor{a,b,radius+specs_[lane].capsuleRadius+specs_[lane].skin};
					}
					if (order && order->phase!=IsekaiCastleLadder::Phase::Dismount)
						nativeYield=ladderPeerYields_[lane][sibling].Walk(apronRoute,*rider,
							{actors[i].id,actors[i].generation},groundContactStep,local);
				}
			}
			// Ground walking must close enough in XZ for the existing 3D gate.
			// No precision order while a rider holds this channel or at a detour waypoint.
			const bool witnessSibling=TraceLadderBlockers() && ladderSiblingWalkReports_<8u;
			auto& lastYield=ladderSiblingWalks_[lane][channel];
			const auto sameWitnessGoal=[&](IsekaiCastleMap::Point test) {
				return std::fabs(test.x-lastYield.goal.x)<=.045f && std::fabs(test.z-lastYield.goal.z)<=.045f;
			};
			if (witnessSibling) {
				const auto previous=LocalPoint(ai.localStation);
				if (!member.grounded || !ai.localStationActive || !Same(lastYield.actor,actors[i]) ||
					!sameWitnessGoal(previous) || lastYield.lastStep+1u!=groundContactStep) lastYield={};
				if (lastYield.actor.IsValid() && !lastYield.reported) {
					const float x=lastYield.goal.x-lastYield.start.x,z=lastYield.goal.z-lastYield.start.z;
					const float forward=(local.x-lastYield.start.x)*x+(local.z-lastYield.start.z)*z;
					const float distance=std::hypot(x,z);
					if (distance>.18f && forward>=.18f*distance) {
						lastYield.reported=true;
						++ladderSiblingWalkReports_;
						std::printf("[CloudbreakSiblingYieldWalk] lane=%u channel=%zu tick=%llu actor=%u:%u from=(%.5f,%.5f,%.5f) "
						"feet=(%.5f,%.5f,%.5f) goal=(%.5f,%.5f,%.5f) projected=%.5f contactDriven=%u\n",
							lane,channel,static_cast<unsigned long long>(groundContactStep),actors[i].id,actors[i].generation,
							lastYield.start.x,lastYield.start.y,lastYield.start.z,
						local.x,local.y,local.z,lastYield.goal.x,lastYield.goal.y,lastYield.goal.z,forward/distance,
						lastYield.contactDriven ? 1u : 0u);
					}
				}
			}
			const auto walk=orderLadderApron(i,ai,feet,goal,access==Access::Entry ? Arrival::FinalAlignment : Arrival::Standard,
				siblingCorridor ? &*siblingCorridor : nullptr,nativeYield ? &*nativeYield : nullptr);
			if (witnessSibling) {
				const auto current=LocalPoint(ai.localStation);
				if (walk!=ApronOrder::SiblingYield) lastYield={};
				else {
					if (!Same(lastYield.actor,actors[i]) || !sameWitnessGoal(current) ||
						lastYield.contactDriven!=nativeYield.has_value())
						lastYield={actors[i],local,current,groundContactStep,false,nativeYield.has_value()};
					else lastYield.lastStep=groundContactStep;
				}
			}
			if (walk==ApronOrder::SiblingYield || walk==ApronOrder::SiblingHold) {
				if (walk==ApronOrder::SiblingYield) head_[lane].RecordWalkingIntent(channel,local,LocalPoint(ai.localStation));
				continue; // a yield waypoint never grants a ticket or marks arrival
			}
			if (walk==ApronOrder::Unreachable) {
				// Measure at the actual walking order. Refill from live costs
				// next fixed step, without touching any real traversal seat.
				if (head_[lane].ReleaseUnreachable(channel,i)) tacticTime_=0.f;
				continue;
			}
			if (access==Access::Standby) {
				if (walk==ApronOrder::Direct && member.grounded && IsekaiCastleMap::AtLadderStandbyPoint(local,goal))
					head_[lane].RecordStandby(channel,i);
				else head_[lane].RecordWalkingIntent(channel,local,LocalPoint(ai.localStation));
				continue; // only a real Entry state may attempt Reserve
			}
			head_[lane].RecordWalkingIntent(channel,local,LocalPoint(ai.localStation));
			if (walk!=ApronOrder::Direct) continue;
			if (!IsekaiCastleLadder::detail::Near({feet.x,feet.y,feet.z},mouth,specs_[lane].nearEndpoint)) continue;
			EcsTraversalMotorFrame frame{};
			PhysicsCharacterDesc capsule{};
			if (world.TryDescribeTraversalActor(actors[i],frame,capsule) &&
				ClearBattleActors(world,actors[i],capsule,IsekaiCastleLadder::native_detail::FromNative(capsule.position),{}) &&
				motors_[lane].Reserve(physics,*links_[lane],specs_[lane],ToFrame(frame),capsule,frame.grounded,Direction::Ascend)) {
				ai.localStationActive = false;
				head_[lane].Finish(channel);
				tacticTime_=0.f; // choose a walking-only follower on the next fixed step
			}
		}
		for (auto& seat:ladderShelters_) seat.EndStep();
	}

private:
	struct Member {
		DirectX::XMFLOAT3 feet{};
		EcsSimpleEnemyAiComponent* ai = nullptr;
		bool alive = false, grounded = false, traversing = false;
		FrontPresence standing{FrontPlace::Outside};
	};
	std::unique_ptr<IsekaiCastleRift::Orders> riftOrders_;
	struct DeckDrop {
		EcsEntity actor{};
		float deckY=0.f;
		bool displaced=false,rejoining=false,local=false,overrideLimit=false;
		MeleeDefenseTargetLimit prior{};
		std::optional<DirectX::XMFLOAT3> station;
		std::optional<IsekaiCastleMap::Point> join;
	};
	std::array<DeckDrop,kDefenderCount> deckDrops_{};
	static bool JoinDropLane(EcsWorld& world,const PhysicsWorld& physics,EcsEntity actor,const Member& m,
		IsekaiCastleMap::Point goal,std::optional<DirectX::XMFLOAT3>& station) {
		float radius=0.f,height=0.f;
		if (!physics.IsQueryAvailable() || !world.TryGetCharacterBodyCapsule(actor,radius,height)) return false;
		const auto p=IsekaiCastleMap::ToWorld(goal);
		const auto& a=m.feet;
		const float dx=p.x-a.x,dz=p.z-a.z;
		PhysicsRaycastRequest down{};
		down.filter.includeCharacters=down.filter.includeTriggers=false;
		down.origin={p.x,a.y+.40f,p.z};
		down.maxDistance=.80f;
		const auto support=physics.Raycast(down);
		if (!support.hit || support.ownerKey!=IsekaiCastleMap::kTerrainOwner ||
			support.role!=PhysicsColliderRole::Ground || !(support.normal.y>=.8f) ||
			!IsekaiLocalStationArrival::AcceptsWaypointHeight(support.position.y-a.y)) return false;
		constexpr float skin=IsekaiCastleMap::kGateApproachSkin;
		const auto hit=physics.SweepCapsule({a.x,a.y+height*.5f+2.f*skin,a.z},radius+skin,height,
			{dx,support.position.y-a.y,dz},down.filter,skin);
		if (hit.startPenetrating || hit.hit) return false;
		station=DirectX::XMFLOAT3{p.x,a.y,p.z};
		Order(*m.ai,*station,IsekaiLocalStationArrival::Mode::FinalAlignment);
		return true;
	}
	bool RecoveringGuard(std::size_t i) const {
		return i>=kAttackerCount && i<kRosterSize && deckDrops_[i-kAttackerCount].local;
	}
	template<class Support>
	void ObserveDeckDrops(EcsWorld& world,const BattleRoster& roster,const BattleWorks& works,
		const std::array<Member,kRosterSize>& members,const std::vector<IsekaiCastleRift::Passage>& passages,
		Support&& support) {
		for (std::size_t i=kAttackerCount;i<kRosterSize;++i) {
			auto& d=deckDrops_[i-kAttackerCount];
			const auto actor=roster.Actors()[i];
			const auto& m=members[i];
			const auto& slot=roster.Slots()[i];
			if (!Same(d.actor,actor)) d={};
			if (!m.alive || !m.ai || !m.ai->enabled || slot.player || slot.role==Role::EngineCrew ||
				m.traversing || stairs_[i].lane || m.standing.stair || works.OwnStationOrder(world,actor)) {
				d.deckY=0.f;
				continue;
			}
			if (!m.grounded) continue; // gravity and native landing own this step
			if (m.standing.place==FrontPlace::Wall) {
				d.actor=actor;
				d.deckY=m.feet.y;
				d.rejoining=false;
				continue;
			}
			if (!curtainChanged_ && passages.empty()) { d.deckY=0.f; continue; }
			if (!d.rejoining && !d.deckY) continue;
			const auto assigned=[i](const auto& t){return t.actor==i;};
			if (m.standing.place==FrontPlace::Transit || HasRiftOrder(i) ||
				std::any_of(sideStairTasks_.begin(),sideStairTasks_.end(),assigned) ||
				std::any_of(sideEgressTasks_.begin(),sideEgressTasks_.end(),assigned) ||
				std::any_of(mistbankFlights_.begin(),mistbankFlights_.end(),assigned) ||
				std::any_of(counterpushFile_.begin(),counterpushFile_.end(),
					[&](const auto& order){return Same(order.actor,actor);})) {
				d.deckY=0.f;
				continue;
			}
			if (d.deckY>0.f && d.deckY-m.feet.y>IsekaiCastleMap::kPlayerMeters && support(m).hit) {
				d.displaced=d.rejoining=true;
				d.deckY=0.f;
				RestoreBow(*m.ai,bowPaces_[i]);
				m.ai->localStationActive=false;
				m.ai->targetRefreshTimer=0.f;
				tacticTime_=0.f;
			}
			if (!d.rejoining) continue;
			d.join=IsekaiCastleRift::LandingStep(IsekaiSiegeTestMaps::Selected(),LocalPoint(m.feet),passages);
			d.local=m.standing.place==FrontPlace::Outside || d.join.has_value();
			if (!d.local) d.rejoining=false;
		}
	}
	void ReleaseDropOrders(EcsWorld& world) {
		for (auto& d:deckDrops_) {
			d.local=false;
			if (!d.overrideLimit && !d.station) continue;
			if (auto* ai=world.GetSimpleEnemyAi(d.actor)) {
				if (d.overrideLimit) {
					d.prior.upperGap=ai->meleeDefenseTargetLimit.upperGap;
					ai->meleeDefenseTargetLimit=d.prior;
				}
				if (d.station && ai->localStationActive && SameStation(*d.station,ai->localStation))
					ai->localStationActive=false;
			}
			d.overrideLimit=false;
			d.station.reset();
		}
	}
	bool HasRiftOrder(std::size_t i) const { return riftOrders_ && riftOrders_->Assigned(i); }
	void ClearRiftTargets(EcsWorld& world) const {
		if (!riftOrders_) return;
		for (std::size_t i=0;i<kRosterSize;++i) if (const auto goal=riftOrders_->Goal(i)) {
			const auto who=riftOrders_->Owner(i);
			auto* ai=world.GetSimpleEnemyAi({who.id,who.generation});
			const auto p=IsekaiCastleMap::ToWorld(*goal);
			if (ai && ai->localStationActive && SameStation(ai->localStation,{p.x,p.y,p.z}))
				ai->localStationActive=false;
		}
	}
	__declspec(noinline) void PrepareRiftOrders(EcsWorld& world,const BattleRoster& roster,const BattleWorks& works,
		const IsekaiCastleMap::Geometry& structure,const std::array<Member,kRosterSize>& members,
		const IsekaiCastleMap::LadderApronRoute::Obstacles& live,
		const std::array<std::optional<Approach>,kAttackerCount>& crossings,
		const std::array<std::optional<IsekaiCastleMap::Point>,kAttackerCount>& exiting,
		const std::vector<IsekaiCastleRift::Passage>& passages,float dt,bool wallRevisionChanged) {
		using namespace IsekaiCastleMap;
		using Map=IsekaiSiegeTestMaps::Map;
		const auto map=IsekaiSiegeTestMaps::Selected();
		const bool city=map==Map::City;
		ClearRiftTargets(world);
		if (passages.empty() || !IsekaiSiegeTestMaps::IsKnown(map)) {
			riftOrders_.reset();
			tacticTime_=splitRefresh_=0.f;
			return;
		}
		if (!riftOrders_ || wallRevisionChanged) {
			// Towers sit outside the sealed perimeter. Use this visit's actual
			// boxes so city and castle corner shapes need no second recipe.
			IsekaiCastleRift::Towers towers{};
			std::array<std::string_view,IsekaiCastleRift::TowerSlots> keys{};
			std::size_t next=0;
			for (const auto root:structure.OwnedCollisionRoots()) {
				const auto* name=world.GetName(root);
				if (!name || name->name.rfind("SiegeTest.Bastion.",0)!=0) continue;
				const auto* pose=world.GetTransform(root);
				const auto* box=world.GetCollider(root);
				if (!pose || !box || !box->enabled || box->isTrigger || box->role!=PhysicsColliderRole::Wall) continue;
				if (box->shape!=EcsColliderShape::Box) continue;
				const auto c=LocalPoint(pose->position);
				const auto h=box->halfExtents,s=pose->scale;
				const auto hull=MarchHull(c,pose->rotationEulerRadians.x,
					{box->center.x*s.x,box->center.y*s.y,box->center.z*s.z},{h.x*s.x,h.y*s.y,h.z*s.z});
				const auto floor=IsekaiSiegeTestMaps::TriangleHeight(map,c.x,c.z);
				if (hull.lower.y>floor+kPlayerMeters+.35f || hull.upper.y<floor-.35f) continue;
				// Fragment publication preserves the authored body name. Use
				// one conservative floor footprint per bastion, not per shard.
				const std::string_view key=name->name;
				const auto n=static_cast<std::size_t>(std::find(keys.begin(),keys.begin()+next,key)-keys.begin());
				if (n==next) {
					if (next==keys.size()) { riftOrders_.reset(); return; }
					keys[next++]=key;
					towers[n]=hull;
				} else {
					auto& b=*towers[n];
					b.lower.x=(std::min)(b.lower.x,hull.lower.x);
					b.lower.z=(std::min)(b.lower.z,hull.lower.z);
					b.upper.x=(std::max)(b.upper.x,hull.upper.x);
					b.upper.z=(std::max)(b.upper.z,hull.upper.z);
				}
			}
			if (riftOrders_) riftOrders_->RefreshTowers(towers);
			else riftOrders_=std::make_unique<IsekaiCastleRift::Orders>(map,towers);
		}
		if (city && !mistbank_) mistbank_=std::make_unique<MistbankOrders>();
		if (map==Map::Castle && !wardNavigation_) wardNavigation_=std::make_unique<IsekaiSiegeHighridgeWard::Navigation>();
		IsekaiCastleRift::Walkers walkers{};
		const auto& actors=roster.Actors();
		const auto& slots=roster.Slots();
		for (std::size_t i=0;i<actors.size();++i) {
			const auto& m=members[i];
			const auto& slot=slots[i];
			if (!m.alive || !m.ai || !m.ai->enabled || m.ai->ranged || slot.player || m.traversing ||
				m.standing.stair || stairs_[i].lane || works.OwnStationOrder(world,actors[i])) continue;
			const auto here=LocalPoint(m.feet);
			if (i<kAttackerCount) {
				if (slot.role!=Role::Assault || crossings[i] || exiting[i] || deckExits_[i] ||
					lipWalks_[i].ticket.Valid() || IsLadderQueueHead(i) || (closingWall_ && closingWall_->actor==i) ||
					(!HasRiftOrder(i) && (OnGroundEntryThroat(here,CourtFront::Gate,true) ||
						OnGroundEntryThroat(here,CourtFront::WestBreach,true)))) continue;
			} else {
				if (!CourtWallResponseEligible(slot) || wallResponse_.Contains(i) ||
					(city && IsekaiMistbankDistrict::ReservePost(slot)) ||
					std::any_of(counterpushFile_.begin(),counterpushFile_.end(),
						[&](const auto& order){ return Same(order.actor,actors[i]); })) continue;
			}
			const auto busy=[i](const auto& assignment){ return assignment.actor==i; };
			if (std::any_of(sideStairTasks_.begin(),sideStairTasks_.end(),busy) ||
				std::any_of(sideEgressTasks_.begin(),sideEgressTasks_.end(),busy) ||
				std::any_of(mistbankFlights_.begin(),mistbankFlights_.end(),busy) ||
				std::any_of(wardSearch_.begin(),wardSearch_.end(),busy) ||
				(city && mistbank_->contact.AssignedElsewhere(i,MistbankOrders::Contacts::Size))) continue;
			if (!m.grounded) {
				if (HasRiftOrder(i)) walkers[i]={{actors[i].id,actors[i].generation},here,false,false,false,true};
				continue;
			}
			if (m.standing.place!=FrontPlace::Outside && m.standing.place!=FrontPlace::Court) continue;
			const auto* action=world.GetCombatActionState(actors[i]);
			const auto* hp=world.GetCombatStats(actors[i]);
			const bool free=action && hp && hp->hitStunRemaining<=0.f && action->current==EcsCombatActionId::None &&
				action->queued==EcsCombatActionId::None && action->moveLockRemaining<=0.f && action->hitStopRemaining<=0.f;
			walkers[i]={{actors[i].id,actors[i].generation},here,m.standing.place==FrontPlace::Outside,
				m.standing.place==FrontPlace::Court,free,false};
		}
		std::array<bool,kAttackerCount> prior{};
		for (std::size_t i=0;i<prior.size();++i) prior[i]=HasRiftOrder(i);
		riftOrders_->Advance(walkers,passages,live,city ? mistbank_->router.get() : nullptr,
			map==Map::Castle ? wardNavigation_.get() : nullptr,dt);
		for (std::size_t i=0;i<kAttackerCount;++i) {
			if (prior[i]==HasRiftOrder(i)) continue;
			splitRefresh_=tacticTime_=0.f;
			if (prior[i]) continue;
			marchingGround_[i].reset();
			divertedLadders_[i].reset();
			groundApronIntents_[i]={};
			ladderApronIntents_[i]={};
		}
	}
	static std::optional<bool> ReadLadderShelter(const EcsWorld& world,PhysicsWorld& physics,const IsekaiCastleMap::Geometry& structure,
		const IsekaiCastleMap::FieldScreen& screen,IsekaiCastleMap::Point shelter,IsekaiSiege::EntityRef source,bool city,
		const std::optional<EcsPlayerArrowReleaseSample>& playerShot) {
		if (!source.Valid()) return {};
		if (!physics.IsQueryAvailable()) return false;
		const EcsEntity shooter{source.id,source.generation};
		if (!world.IsAlive(shooter) || !world.IsCharacterDeployed(shooter)) return {};
		const auto* pose=world.GetTransform(shooter);
		const auto* stats=world.GetCombatStats(shooter);
		const auto* ground=world.GetGrounding(shooter);
		if (!pose || !stats || !stats->alive || !(stats->health>0.f) || !ground || !ground->grounded) return {};
		DirectX::XMFLOAT3 origin{};
		if (world.GetPlayerTag(shooter)) {
			const auto* action=world.GetCombatActionState(shooter);
			const auto* hurtbox=world.GetHurtbox(shooter);
			if (!city || !playerShot || stats->faction!=EcsCombatFaction::Player || !action || action->equippedWeaponSlot!=2 ||
				!hurtbox || !hurtbox->enabled || !IsekaiHighridgeLadderShelter::PlayerArrowLineCurrent(
					LocalPoint(pose->position),LocalPoint(playerShot->shooterFeet),hurtbox->halfExtents.x,hurtbox->halfExtents.z)) return {};
			origin=playerShot->origin;
			if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z)) return {};
		} else {
			const auto* ai=world.GetSimpleEnemyAi(shooter);
			if (!ai || !ai->enabled || !ai->ranged || ai->projectileKind!=EcsProjectileKind::Arrow) return {};
			origin={pose->position.x,pose->position.y+ai->projectileLaunchHeight,pose->position.z};
		}
		if (city) {
			const auto feet=IsekaiCastleMap::ToWorld(shelter);
			PhysicsRaycastRequest down{};
			down.origin={feet.x,feet.y+.22f,feet.z}; down.direction={0.f,-1.f,0.f}; down.maxDistance=.45f;
			down.filter.includeCharacters=down.filter.includeTriggers=false;
			const auto floor=physics.Raycast(down);
			if (!floor.hit || floor.role!=PhysicsColliderRole::Ground || floor.ownerKey!=IsekaiCastleMap::kTerrainOwner ||
			std::fabs(floor.position.y-feet.y)>.024f || floor.normal.y<.80f) return false;
		}
		const auto target=IsekaiCastleMap::ToWorld(IsekaiHighridgeLadderShelter::Torso(shelter));
		PhysicsRaycastRequest trace{};
		trace.origin=origin;
		trace.filter.includeCharacters=trace.filter.includeTriggers=false;
		const float dx=target.x-trace.origin.x,dy=target.y-trace.origin.y,dz=target.z-trace.origin.z;
		trace.maxDistance=std::sqrt(dx*dx+dy*dy+dz*dz);
		if (!std::isfinite(trace.maxDistance) || !(trace.maxDistance>0.f)) return false;
		trace.direction={dx/trace.maxDistance,dy/trace.maxDistance,dz/trace.maxDistance};
		const auto hit=physics.Raycast(trace);
		if (!hit.hit || hit.role!=PhysicsColliderRole::Wall) return false;
		for (const auto root:structure.OwnedCollisionRoots()) {
			if (root.id!=hit.ownerKey || !world.IsAlive(root)) continue;
			const auto* name=world.GetName(root);
			return name && IsekaiHighridgeLadderShelter::Covers(screen,true,true,name->name);
		}
		return false;
	}
	struct CrestCoverOrder {
		Ticket rider{};
		EcsEntity target{};
		std::size_t targetIndex=kRosterSize;
		float scanDelay=0.f;
		bool announced=false, hitReported=false;
	};
	__declspec(noinline) void RefreshCrestCover(const EcsWorld& world,const BattleRoster::ActorArray& actors,
		const std::array<Member,kRosterSize>& members,const Approaches& verified,float dt) {
		using namespace IsekaiCastleMap;
		for (std::size_t wing=0;wing<crestCover_.size();++wing) for (std::size_t ch=0;ch<2;++ch) {
			auto& cover=crestCover_[wing][ch];
			const auto rider=verified.ladderGear[wing] ? links_[wing]->Occupant(ch) : std::optional<Ticket>{};
			// Waiters, downward travel and a ticket pending release do not open
			// an escort assignment. The live link owns this commitment.
			if (!rider || rider->direction!=Direction::Ascend || !links_[wing]->Order(*rider)) { cover={}; continue; }
			if (!SameCrestCoverTicket(*rider,cover.rider)) {
				cover={};
				if (std::none_of(actors.begin(),actors.begin()+kAttackerCount,[&](EcsEntity a) {
					return rider->actor==IsekaiCastleLadder::Actor{a.id,a.generation};
				})) continue;
				cover.rider=*rider;
			}
			const auto score=[&](std::size_t i) {
				const auto& candidate=members[i];
				if (!candidate.alive || !candidate.grounded || candidate.standing.place!=FrontPlace::Wall)
					return StationaryRangedAcquisition::kNoPreference;
				const float distance=CrestCoverTargetScore({candidate.feet.x,candidate.feet.y,candidate.feet.z},
					specs_[wing].channels[ch],true);
				if (!std::isfinite(distance)) return distance;
				const auto* hurtbox=world.GetHurtbox(actors[i]);
				return hurtbox && hurtbox->enabled ? distance : StationaryRangedAcquisition::kNoPreference;
			};
			if (cover.targetIndex<actors.size() && Same(cover.target,actors[cover.targetIndex]) &&
				std::isfinite(score(cover.targetIndex))) continue;
			cover.target={};
			cover.targetIndex=kRosterSize;
			cover.announced=cover.hitReported=false;
			cover.scanDelay-=dt;
			if (cover.scanDelay>0.f) continue;
			cover.scanDelay=.18f;
			float best=StationaryRangedAcquisition::kNoPreference;
			for (std::size_t i=kAttackerCount;i<actors.size();++i) {
				const auto distance=score(i);
				if (!(distance<best)) continue;
				best=distance;
				cover.targetIndex=i;
				cover.target=actors[i];
			}
		}
	}
	std::size_t SelectCrestCover(std::size_t wing,unsigned post) const {
		const auto& orders=crestCover_[wing];
		return IsekaiCastleMap::CrestCoverChannel(post,{orders[0].target.IsValid(),orders[1].target.IsValid()});
	}
	struct CounterpushOrder {
		EcsEntity actor{};
		IsekaiCastleMap::CounterpushLane lane{};
		MeleeDefenseTargetLimit prior{};
		bool overridden=false;
		std::optional<IsekaiCastleMap::Point> outboundStation{};
		std::optional<IsekaiCastleMap::CourtFront> inbound{};
		bool assignmentTraced=false,exitTraced=false,hitTraced=false,reentryTraced=false,returnTraced=false;
		IsekaiCastleMap::Point lastFeet{};
		std::uint64_t lastGroundedStep=0;
	};
	static bool TraceCounterpush() {
		static const bool enabled=TraceLadderBlockers() || GetEnvironmentFlag(L"DX12_ISEKAI_CLOUDBREAK_SORTIE_OBSERVE",false);
		return enabled;
	}
	void TraceCounterpushMember(const char* key,std::uint64_t visit,std::uint64_t step,EcsEntity actor,IsekaiCastleMap::CourtFront front) const {
		std::printf("[CloudbreakCounterpushMember] visit=%llu sortie=%u step=%llu phase=%s actor=%u:%u front=%u\n",
			static_cast<unsigned long long>(visit),counterpushTraceSerial_,static_cast<unsigned long long>(step),key,
			actor.id,actor.generation,static_cast<unsigned>(front));
	}
	void RestoreCounterpushLimits(EcsWorld& world) {
		for (auto& order:counterpushFile_) if (order.overridden) {
			if (auto* ai=world.GetSimpleEnemyAi(order.actor)) {
				order.prior.upperGap=ai->meleeDefenseTargetLimit.upperGap;
				ai->meleeDefenseTargetLimit=order.prior;
				ai->targetRefreshTimer=0.f;
				// Drop only this detachment's last outward order; a later
				// owner may already have replaced the local station.
				if (const auto goal=order.outboundStation; goal &&
					ai->localStation.x==goal->x && ai->localStation.y==goal->y && ai->localStation.z==goal->z)
					ai->localStationActive=false;
			}
			order.outboundStation.reset();
			order.overridden=false;
		}
	}
	void UpdateCounterpush(EcsWorld& world,const BattleWorks& works,float dt,const Approaches& verified,
		const FrontPopulation& population,const std::array<Member,kRosterSize>& members,
		const IsekaiCastleMap::LadderApronRoute::Obstacles& live,IsekaiCastleMap::LadderApronRoute& apron,
		bool mistbank,bool protectGroundPassages) {
		using namespace IsekaiCastleMap;
		if (!roster_) return;
		const auto before=counterpush_.Front();
		const auto guardBefore=counterpush_.GuardFront();
		const auto isOpen=[&](CourtFront front) { return front==CourtFront::Gate ? verified.gateOpen : verified.rubbleOpen; };
		CounterpushFacts facts{population};
		if (protectGroundPassages && (verified.gateOpen || verified.rubbleOpen)) {
			facts.attackerInGroundPassage=std::any_of(members.begin(),members.begin()+kAttackerCount,[&](const Member& m) {
				return m.alive && m.standing.place==FrontPlace::Outside && CounterpushGroundPassageOccupied(
					LocalPoint(m.feet),m.grounded,verified.gateOpen,verified.rubbleOpen);
			});
		}
		if (protectGroundPassages || before) counterpush_.ProtectOccupiedHome(facts);
		if (before && !isOpen(*before)) counterpush_.Recall();
		if (counterpush_.Recalling()) RestoreCounterpushLimits(world);
		// Decision work is deliberately sparse; an occupied home front still
		// recalls on this fixed step, before any further sortie orders.
		counterpushClock_+=dt;
		if (counterpushClock_<.25f) return;
		bool anyLivingAssigned=false,allHome=true;
		for (const auto& order:counterpushFile_) if (order.actor.IsValid() && world.IsAlive(order.actor) &&
			world.IsCharacterDeployed(order.actor)) {
			const auto* hp=world.GetCombatStats(order.actor);
			if (!hp || !hp->alive || !(hp->health>0.f)) continue;
			anyLivingAssigned=true;
			const auto* ground=world.GetGrounding(order.actor);
			const auto* pose=world.GetTransform(order.actor);
			if (!pose || !ground || !CounterpushReturnedToCourt(LocalPoint(pose->position),ground->grounded,order.inbound))
				allHome=false;
		}
		if (counterpush_.EndIfDetachmentLost(anyLivingAssigned)) {
			RestoreCounterpushLimits(world);
			counterpushFile_={};
			counterpushPressure_={};
			counterpushClock_=0.f; // cooldown starts now, not with elapsed time from the lost order
			if (TraceCounterpush()) std::printf("[CloudbreakCounterpush] transition=detachment_lost tick=%llu\n",
				static_cast<unsigned long long>(entryContactStep_));
			return;
		}
		const auto& actors=roster_->Actors();
		const auto& slots=roster_->Slots();
		std::array<std::array<bool,3>,2> usableLanes{};
		counterpushPressure_={};
		for (unsigned f=0;f<2;++f) {
			const auto front=static_cast<CourtFront>(f);
			if (!isOpen(front)) continue;
			const auto lanes=CounterpushLanes(front);
			for (std::size_t k=0;k<lanes.size();++k)
				facts.openings[f].usable|=(usableLanes[f][k]=CounterpushLaneClear(lanes[k],live));
			if (!facts.openings[f].usable) continue;
			for (std::size_t i=0;i<kAttackerCount;++i) if (members[i].grounded) {
				const auto local=LocalPoint(members[i].feet);
				if (CounterpushThreat(local,front)) {
					++facts.openings[f].outsideThreats;
					if (!counterpushPressure_[f] || counterpushPressure_[f]->z<local.z)
						counterpushPressure_[f]=local;
				}
			}
		}
		for (std::size_t i=kAttackerCount;i<members.size();++i) if (members[i].alive) {
			if (const auto duty=CourtReserveDuty(slots[i])) {
				const auto& guard=members[i];
				ObserveCounterpushGuard(facts,*duty,LocalPoint(guard.feet),guard.grounded,
					guard.ai && guard.ai->enabled && !stairs_[i].lane && guard.standing.place==FrontPlace::Court);
			}
		}
		using File=decltype(counterpushFile_);
		std::array<File,2> readyFiles{};
		// A front can reserve the guards' attention only if the live reserve
		// can actually file through it. The snapshot that admits dispatch also
		// supplies the orders, with no second, potentially different selection.
		if (!before && CounterpushCanPrepare(facts)) for (unsigned f=0;f<2;++f) {
			auto& opening=facts.openings[f];
			if (!CounterpushHasContact(opening) ||
				(opening.availableGuards<kCounterpushGuardMinimum && opening.postedGuards<kCounterpushGuardMinimum)) continue;
			const auto front=static_cast<CourtFront>(f);
			const auto lanes=CounterpushLanes(front);
			auto& file=readyFiles[f];
			constexpr std::size_t defenders=kRosterSize-kAttackerCount;
			std::array<std::array<float,3>,defenders> costs{};
			for (auto& row:costs) row.fill((std::numeric_limits<float>::infinity)());
			for (std::size_t i=kAttackerCount;i<members.size();++i) {
				const auto& m=members[i];
				if (!m.alive || !m.grounded || !m.ai || !m.ai->enabled || m.ai->ranged ||
					stairs_[i].lane || wallResponse_.Contains(i) || HasRiftOrder(i) || RecoveringGuard(i) ||
					works.OwnStationOrder(world,actors[i])) continue;
				if (mistbank) {
					const bool cityTransit=m.traversing || m.standing.stair || m.standing.place==FrontPlace::Transit ||
						std::any_of(mistbankFlights_.begin(),mistbankFlights_.end(),[&](const auto& flight) {
							return flight.actor==i && Same(flight.owner,actors[i]);
						});
					if (!IsekaiMistbankDistrict::CanLendToCounterpush(slots[i],cityTransit)) continue;
				}
				const auto* action=world.GetCombatActionState(actors[i]);
				if (!action || action->current!=EcsCombatActionId::None || action->queued!=EcsCombatActionId::None) continue;
				const auto local=LocalPoint(m.feet);
				for (std::size_t lane=0;lane<lanes.size();++lane) {
					if (!usableLanes[f][lane] || !CounterpushReserveCanRally(slots[i],local,lanes[lane],true) ||
						!PlanCounterpushStep(local,lanes[lane],true,live,apron)) continue;
					costs[i-kAttackerCount][lane]=std::hypot(local.x-lanes[lane].x,local.z-GroundEntryExitZ(front));
				}
			}
			const auto matched=MatchCounterpushFile(costs);
			for (std::size_t rank=0;rank<matched.size();++rank) {
				if (matched[rank]>=defenders) continue;
				const auto i=matched[rank]+kAttackerCount;
				file[opening.readyReserves++]={actors[i],lanes[rank%lanes.size()],members[i].ai->meleeDefenseTargetLimit,false};
			}
		}
		counterpush_.Advance(facts,std::exchange(counterpushClock_,0.f),allHome);
		const auto guardAfter=counterpush_.GuardFront();
		if (guardBefore!=guardAfter && TraceCounterpush()) {
			const auto& gate=facts.openings[0];
			const auto& breach=facts.openings[1];
			std::printf("[CloudbreakCounterpushGuard] tick=%llu front=%d gate=%d/%u/%u/%u breach=%d/%u/%u/%u reserve=%u/%u\n",
				static_cast<unsigned long long>(entryContactStep_),guardAfter ? static_cast<int>(*guardAfter) : -1,
				gate.usable,gate.outsideThreats,gate.availableGuards,gate.postedGuards,
				breach.usable,breach.outsideThreats,breach.availableGuards,breach.postedGuards,gate.readyReserves,breach.readyReserves);
		}
		if (counterpush_.Recalling() || !counterpush_.Front()) RestoreCounterpushLimits(world);
		if (!counterpush_.Front()) {
			if (before && TraceCounterpush()) std::printf("[CloudbreakCounterpush] transition=home tick=%llu\n",
				static_cast<unsigned long long>(entryContactStep_));
			counterpushFile_={};
			return;
		}
		if (before) return;
		const auto front=*counterpush_.Front();
		const auto f=static_cast<unsigned>(front);
		const auto count=facts.openings[f].readyReserves;
		counterpushFile_=readyFiles[f];
		if (TraceCounterpush()) { ++counterpushTraceSerial_; counterpushRecallTraced_=false; }
		for (auto& order:counterpushFile_) if (order.actor.IsValid()) {
			auto* ai=world.GetSimpleEnemyAi(order.actor);
			if (!ai) continue;
			ai->meleeDefenseTargetLimit=CounterpushMeleeLimit(front);
			ai->meleeDefenseTargetLimit.upperGap=order.prior.upperGap;
			ai->targetRefreshTimer=0.f;
			order.overridden=true;
		}
		if (TraceCounterpush()) std::printf("[CloudbreakCounterpush] transition=dispatch tick=%llu opening=%u file=%u interior=%u\n",
			static_cast<unsigned long long>(entryContactStep_),f,count,population.courtDefenders+population.wallDefenders);
	}
	__declspec(noinline) bool ClearCourtApproachStart(const EcsWorld& world,PhysicsWorld& physics,EcsEntity actor,
		IsekaiCastleMap::Point waypoint,CourtApproachSample& sample,bool checkWholeSegment) const {
		sample.candidate={waypoint.x-IsekaiCastleMap::kWorldOriginX,waypoint.y,waypoint.z-IsekaiCastleMap::kWorldOriginZ};
		sample.peer={}; sample.owner=0;
		sample.outcome="controller_unready";
		if (!physics.IsQueryAvailable()) return false;
		EcsTraversalMotorFrame frame{};
		PhysicsCharacterDesc capsule{};
		if (!world.TryDescribeTraversalActor(actor,frame,capsule) || !frame.alive || !frame.grounded || !frame.controlAllowed)
			return false;
		const Point feet{capsule.position.x,capsule.position.y,capsule.position.z};
		const float x=waypoint.x-feet.x,z=waypoint.z-feet.z;
		const float dist=std::hypot(x,z);
		sample.outcome="candidate_too_close";
		if (!std::isfinite(dist) || dist<=.32f) return false;
		const float fraction=(checkWholeSegment ? dist : (std::min)(.75f,dist-.14f))/dist;
		const Point delta{x*fraction,0.f,z*fraction};
		PhysicsQueryFilter nonCharacter{};
		nonCharacter.includeTriggers=false;
		nonCharacter.includeCharacters=false;
		const auto hit=physics.SweepCapsule({feet.x,feet.y+capsule.height*.5f+.045f,feet.z},
			capsule.radius,capsule.height,{delta.x,0.f,delta.z},nonCharacter,capsule.skinWidth);
		if (hit.hit || hit.startPenetrating) {
			sample.owner=hit.ownerKey;
			sample.outcome=hit.startPenetrating ? "world_start_overlap" : "world_sweep_hit";
			return false;
		}
		if (!ClearBattleActors(world,actor,capsule,feet,delta,&sample.peer)) {
			sample.outcome="character_clearance";
			return false;
		}
		if (!checkWholeSegment) { sample.outcome="clear_first_segment"; return true; }
		PhysicsRaycastRequest floor{};
		floor.origin={waypoint.x,feet.y+.34f,waypoint.z};
		floor.maxDistance=.63f;
		floor.filter=nonCharacter;
		const auto support=physics.Raycast(floor);
		const bool clear=support.hit && support.role==PhysicsColliderRole::Ground && support.normal.y>=.78f &&
			std::fabs(support.position.y-feet.y)<=.12f;
		sample.outcome=clear ? "side_step_order" : "side_step_support";
		sample.owner=support.ownerKey;
		return clear;
	}
	__declspec(noinline) void ReadCourtAscentQueue(const std::array<Member,kRosterSize>& members,
		const std::array<unsigned,2>& frontDefenders) {
		courtAscentQueue_={};
		stairFrontDefenders_=frontDefenders;
		for (std::size_t i=0;i<members.size();++i)
			if (members[i].alive && members[i].ai && members[i].ai->enabled)
				courtAscentQueue_.Observe(stairs_[i],i<kAttackerCount);
	}
	// Keep this phase outside the large Tick body in MSVC's LTCG pass.
	template<class OpenFronts>
	__declspec(noinline) void RefreshDefensePressure(const std::array<Member,kRosterSize>& members,const OpenFronts& courtOpen) {
		using namespace IsekaiCastleMap;
		const std::array<bool,2> ladderReady{Ready(0),Ready(1)};
		for (std::size_t wing=0;wing<wingPressure_.size();++wing)
			wingPressure_[wing]=ladderReady[wing] && links_[wing]->CountReserved()!=0;
		for (std::size_t attacker=0;attacker<kAttackerCount;++attacker) {
			if (!members[attacker].grounded) continue;
			const auto feet=LocalPoint(members[attacker].feet);
			for (std::size_t i=0;i<courtOpen.size();++i)
				if (PressureAtCourtFront(feet,static_cast<CourtFront>(i),courtOpen[i])) courtPressure_[i]=1.25f;
			const unsigned wing=feet.x<0.f ? 0u : 1u;
			if (InWingBattleStrip(feet,wing) || (ladderReady[wing] && ThreatAtLadderFoot(feet,wing))) wingPressure_[wing]=true;
		}
	}
	__declspec(noinline) void UpdateAssaultBowFocus(EcsSimpleEnemyAiComponent& ai,const Slot& slot,
		IsekaiCastleMap::Point feet,const Approaches& verified) {
		using namespace IsekaiCastleMap;
		const auto home=AssaultBowWing(slot);
		++assaultBowAtPost_[home ? *home+1 : 0];
		std::array<bool,2> active{};
		for (std::size_t i=0;i<active.size();++i)
			active[i]=verified.ladderGear[i] && (ladderSplit_.Counts()[i]!=0 || links_[i]->CountReserved()!=0);
		const auto wing=SelectAssaultBowCoverWing(slot,feet,ai.attackRange,active,reinforcementLimited_);
		if (wing) {
			if (home) ++assaultBowFocused_[*wing];
			else ++assaultCentreFocused_[*wing];
		}
		const unsigned post=home ? slot.formationIndex : slot.formationIndex/2u;
		const auto wound=wing ? ladderBowThreats_[*wing].ForPost(post) : IsekaiSiege::EntityRef{};
		const auto blockedExit=wing ? ladderLandingThreats_[*wing].ForPost(post) : IsekaiSiege::EntityRef{};
		auto shooter=ChooseLadderCoverThreat(post,home.has_value(),wound,blockedExit);
		if (wing && IsCrestCoverPost(post,home.has_value())) {
			const auto ch=SelectCrestCover(*wing,post);
			if (ch<crestCover_[*wing].size()) {
				auto& plan=crestCover_[*wing][ch];
				shooter={plan.target.id,plan.target.generation};
				if (TraceLadderBlockers() && !plan.announced) {
					plan.announced=true;
					std::printf("[CloudbreakCrestCoverOrder] lane=%zu channel=%zu round=%llu ticket=%llu frontlineStep=%llu rider=%u:%u post=%u defender=%u:%u\n",
						*wing,ch,static_cast<unsigned long long>(plan.rider.key.round),static_cast<unsigned long long>(plan.rider.serial),
						static_cast<unsigned long long>(entryContactStep_),plan.rider.actor.id,plan.rider.actor.generation,
						post,shooter.id,shooter.generation);
				}
			}
		}
		const EcsEntity threat{shooter.id,shooter.generation};
		const auto volume=wing ? LadderCoverFocus(*wing) : StationaryRangedAcquisition::FocusVolume{};
		const auto& previous=ai.stationaryRangedFocus;
		if (volume.Enabled()==previous.Enabled() && volume.x==previous.x && volume.z==previous.z &&
			Same(threat,ai.stationaryRangedThreat)) return;
		if (wing && home && post%2u==0 && shooter.Valid() && shooter==blockedExit && TraceLadderBlockers())
			std::printf("[CloudbreakLadderCoverFocus] lane=%zu step=%llu post=%u defender=%u:%u\n",
				*wing,static_cast<unsigned long long>(entryContactStep_),post,shooter.id,shooter.generation);
		if (wing && home && slot.formationIndex==0 && shooter.Valid() &&
			shooter==ladderBowThreats_[*wing].RepeatedPriority()) {
			static const bool trace=GetEnvironmentFlag(L"DX12_ISEKAI_CLOUDBREAK_AI_PROFILE",false);
			if (trace) std::printf("[CloudbreakLadderCounterfire] wing=%zu frontlineStep=%llu defender=%u:%u source=repeat_arrow_wound\n",
				*wing,static_cast<unsigned long long>(entryContactStep_),shooter.id,shooter.generation);
		}
		ai.stationaryRangedFocus=volume;
		ai.stationaryRangedThreat=threat;
		// Retarget on the next acquisition, never in a committed shot.
		ai.targetRefreshTimer=(std::min)(ai.targetRefreshTimer,.03f+static_cast<float>(slot.formationIndex)*.039f);
	}
	static bool Same(EcsEntity a,EcsEntity b) { return a.id==b.id && a.generation==b.generation; }
	static IsekaiCastleMap::Point LocalPoint(const DirectX::XMFLOAT3& p) {
		return {p.x-IsekaiCastleMap::kWorldOriginX,p.y,p.z-IsekaiCastleMap::kWorldOriginZ};
	}
	static bool InCourt(const DirectX::XMFLOAT3& p) {
		return IsekaiCastleMap::InsideCourtGuardLine(LocalPoint(p));
	}
	static unsigned NearestStair(float x,bool breachOpen) {
		return IsekaiCastleMap::StairForDeckX(x-IsekaiCastleMap::kWorldOriginX,breachOpen);
	}
	bool Ready(std::size_t lane) const {
		return links_[lane] && links_[lane]->Open() && links_[lane]->Key()==specs_[lane].key;
	}
	struct BowPace { float walk=0.f,strafe=0.f,back=0.f; bool holding=false; };
	static constexpr std::size_t kSentryCursorStride=17;
	static void HoldBow(EcsSimpleEnemyAiComponent& ai,BowPace& pace,std::size_t scanStart) {
		if (!pace.holding) {
			pace={ai.moveSpeed,ai.strafeSpeed,ai.backoffSpeed,true};
			ai.stationaryRangedAcquisition=true;
			ai.stationaryRangedScanCursor=scanStart;
			ai.targetRefreshTimer=0.f;
		}
		ai.moveSpeed=ai.strafeSpeed=ai.backoffSpeed=0.f;
	}
	static void RestoreBow(EcsSimpleEnemyAiComponent& ai,BowPace& pace) {
		if (!pace.holding) return;
		ai.moveSpeed=pace.walk;
		ai.strafeSpeed=pace.strafe;
		ai.backoffSpeed=pace.back;
		ai.stationaryRangedAcquisition=false;
		ai.stationaryRangedFocus={};
		ai.stationaryRangedThreat={};
		ai.targetRefreshTimer=0.f;
		pace={};
	}
	struct WallArcherLoadout {
		IsekaiCastleMap::WallArcherSidearmDecision decision{};
		float bowRange=0.f,bowPreferred=0.f,bowCadence=0.f,bowVertical=0.f;
		float bowCooldown=0.f,sheathedBladeCooldown=0.f;
		std::uint32_t bowEquipment=0;
		EcsVoxelCombatStance bowStance=EcsVoxelCombatStance::Default;
	};
	static uint64_t ActorArtKey(EcsEntity actor) {
		return (static_cast<uint64_t>(actor.generation)<<32u)|actor.id;
	}
	void RecordArrowResupply(const EcsWorld& world,EcsEntity actor,const EcsCombatStatsComponent& stats,unsigned taken) {
		if (!taken || attachedWorld_!=&world || attachedEpoch_!=world.GetWorldLifetimeEpoch()) return;
		if (const auto* action=world.GetCombatActionState(actor)) {
			if (const auto cue=isekai::character::ArrowResupplyCue::FromTransfer(taken,artSeconds_,
				action->actionSerial,stats.deploymentRevision))
				arrowResupply_.insert_or_assign(ActorArtKey(actor),*cue);
		}
	}
	static bool IsDefenderWallArcher(const Slot& slot) {
		return !slot.player && slot.side==Side::Defenders && slot.role==Role::Archer &&
			slot.formation==Formation::WallWalk;
	}
	static void RestoreWallArcher(EcsWorld& world,EcsEntity actor,WallArcherLoadout& loadout,
		bool keepStation,float swapTime) {
		auto* ai=world.GetSimpleEnemyAi(actor);
		auto* visual=world.GetBattlefieldVoxelVisual(actor);
		if (!ai || !visual) return;
		loadout.sheathedBladeCooldown=ai->cooldownRemaining;
		ai->ranged=true;
		ai->attackRange=loadout.bowRange;
		ai->preferredDistance=loadout.bowPreferred;
		ai->attackCooldown=loadout.bowCadence;
		ai->meleeTargetVerticalReachMeters=loadout.bowVertical;
		ai->cooldownRemaining=(std::max)(swapTime,loadout.bowCooldown);
		ai->stationaryRangedAcquisition=keepStation;
		ai->cachedTarget={};
		ai->targetRefreshTimer=0.f;
		visual->equipmentMask=loadout.bowEquipment;
		visual->combatStance=loadout.bowStance;
	}
	bool TickWallArcherSidearm(EcsWorld& world,PhysicsWorld& physics,EcsEntity actor,EcsSimpleEnemyAiComponent& ai,
		std::size_t index,const Member& member,bool atWall,bool localDefenseSurface,EcsEntity threat,float threatSq,float dt,
		FrontContact* drawContact=nullptr) {
		using namespace IsekaiCastleMap;
		auto& loadout=wallSidearms_[index];
		if (!ai.enabled || (!loadout.decision.sword && !atWall && !localDefenseSurface)) return false;
		if (loadout.decision.sword) loadout.bowCooldown=(std::max)(0.f,loadout.bowCooldown-dt);
		else {
			loadout.sheathedBladeCooldown=(std::max)(0.f,loadout.sheathedBladeCooldown-dt);
			if (!threat.IsValid() || !(threatSq<=kWallArcherDrawDistanceSq)) return false;
		}
		const auto* action=world.GetCombatActionState(actor);
		const auto* stats=world.GetCombatStats(actor);
		auto* visual=world.GetBattlefieldVoxelVisual(actor);
		const bool free=member.grounded && visual && visual->enabled && stats && stats->hitStunRemaining<=0.f &&
			action && action->current==EcsCombatActionId::None && action->queued==EcsCombatActionId::None &&
			action->moveLockRemaining<=0.f && action->hitStopRemaining<=0.f;
		const bool canChange=free && (loadout.decision.sword ||
			(ai.ranged && threat.IsValid() && (visual->equipmentMask&0x4u)!=0u));
		if (canChange && !loadout.decision.sword) {
			// The shortlist is periodic. Recheck once at the transition so a
			// target that has since stepped behind a merlon cannot force a swap.
			const auto* pose=world.GetTransform(threat);
			const auto& p=member.feet;
			if (!pose || !CombatWorldObstruction::Query(&physics,actor.id,threat.id,
				{p.x,p.y+1.05f,p.z},{pose->position.x,pose->position.y+1.05f,pose->position.z}).AllowsDamage()) {
				(drawContact ? *drawContact : frontContacts_[index])={};
				return false;
			}
		}
		const auto change=loadout.decision.Advance(atWall || localDefenseSurface,threatSq,canChange,dt);
		if (change==WallArcherSwap::DrawSword) {
			loadout.bowRange=ai.attackRange;
			loadout.bowPreferred=ai.preferredDistance;
			loadout.bowCadence=ai.attackCooldown;
			loadout.bowVertical=ai.meleeTargetVerticalReachMeters;
			loadout.bowCooldown=ai.cooldownRemaining;
			loadout.bowEquipment=visual->equipmentMask;
			loadout.bowStance=visual->combatStance;
			visual->equipmentMask=(visual->equipmentMask&~0x4u)|0x1u; // existing one-handed blade
			visual->combatStance=EcsVoxelCombatStance::SwordSidearm;
			ai.ranged=false;
			ai.attackRange=kWallArcherSwordRange;
			ai.preferredDistance=1.12f;
			ai.attackCooldown=1.85f;
			ai.meleeTargetVerticalReachMeters=kWallArcherMaxFootGap;
			ai.cooldownRemaining=(std::max)(kWallArcherSwapTime,loadout.sheathedBladeCooldown);
			ai.cachedTarget={};
			ai.targetRefreshTimer=0.f;
		} else if (change==WallArcherSwap::ReadyBow) {
			if (!atWall) RestoreBow(ai,bowPaces_[index]);
			else if (bowPaces_[index].holding) ai.moveSpeed=0.f;
			RestoreWallArcher(world,actor,loadout,atWall && bowPaces_[index].holding,kWallArcherSwapTime);
		}
		if (change!=WallArcherSwap::None) sidearmReady_[ActorArtKey(actor)]={change,artSeconds_};
		if (change!=WallArcherSwap::None && TraceLadderBlockers() && wallSidearmTraceCount_<96u) {
			++wallSidearmTraceCount_;
			std::printf("[CloudbreakArcherSidearm] tick=%llu actor=%u:%u weapon=%s target=%u:%u distanceSq=%.4f quiverLimited=%u arrows=%u\n",
				static_cast<unsigned long long>(entryContactStep_),actor.id,actor.generation,
				change==WallArcherSwap::DrawSword ? "sword" : "bow",threat.id,threat.generation,
				std::isfinite(threatSq) ? threatSq : -1.f,static_cast<unsigned>(stats->arrows.Limited()),stats->arrows.Remaining());
		}
		if (!loadout.decision.sword) return false;
		if (!atWall) {
			if (!localDefenseSurface || !threat.IsValid()) return false;
			RestoreBow(ai,bowPaces_[index]);
			OfferLocalCombat(ai,action,threat,dt);
			return true;
		}
		HoldBow(ai,bowPaces_[index],index*kSentryCursorStride);
		ai.stationaryRangedAcquisition=false;
		// Without a native clear target, hold the current post until the bow
		// returns. Never let ordinary melee acquisition pull us down the stairs.
		if (threat.IsValid()) {
			ai.moveSpeed=kWallArcherApproachSpeed;
			OfferLocalCombat(ai,action,threat,dt);
		} else Order(ai,member.feet);
		return true;
	}
	enum class SupplyLeg { Mouth, Rack, ReturnMouth, ReturnPost };
	struct WallSupplyRun {
		IsekaiCastleMap::WallArrowSupply stock{};
		IsekaiCastleMap::WallSupplyUser outerApproacher{};
		unsigned transfers=0,traceCount=0;
		bool emptyDemandWitnessed=false;
	};
	struct ArmourySupplyTrip {
		std::size_t actor=kRosterSize;
		IsekaiCastleMap::WallSupplyUser user{};
		IsekaiSiegeHighridgeWard::Router::RoutePlan path{};
		IsekaiMistbankRearSupply::Router::RoutePlan cityPath{};
		std::optional<DirectX::XMFLOAT3> orderedGoal;
		float approachTime=0.f;
	};
	bool CanApproachArmoury(IsekaiCastleMap::Point feet) const {
		return cityArmoury_ ? IsekaiMistbankRearSupply::CanStartFromRearWard(feet) :
			IsekaiHighridgeArmourySupply::CanStartFromRearWard(feet);
	}
	bool AtArmouryPickup(IsekaiCastleMap::Point feet) const {
		return cityArmoury_ ? IsekaiMistbankRearSupply::AtPickup(feet) : IsekaiHighridgeArmourySupply::AtPickup(feet);
	}
	bool OnNativeArmouryFloor(const EcsWorld& world,PhysicsWorld& physics,
		const IsekaiCastleMap::Geometry& structure,const DirectX::XMFLOAT3& feet) const {
		if (!physics.IsQueryAvailable()) return false;
		PhysicsRaycastRequest ray{};
		ray.origin={feet.x,feet.y+.16f,feet.z}; ray.direction={0,-1,0}; ray.maxDistance=.30f;
		ray.filter.includeTriggers=ray.filter.includeCharacters=false;
		const auto hit=physics.Raycast(ray);
		if (!hit.hit) return false;
		const auto correctFloor=cityArmoury_ ? IsekaiMistbankRearSupply::CorrectFloor : IsekaiHighridgeArmourySupply::CorrectFloor;
		return correctFloor(structure.OwnsGround(world,hit.ownerKey),hit.role==PhysicsColliderRole::Ground,
			hit.debugName ? hit.debugName : "",hit.position.y,hit.normal.y);
	}
	static bool OnNativeWallSupplyFloor(const EcsWorld& world,const PhysicsWorld& physics,
		const IsekaiCastleMap::Geometry& structure,const DirectX::XMFLOAT3& feet) {
		if (!physics.IsQueryAvailable()) return false;
		PhysicsRaycastRequest ray{};
		ray.origin={feet.x,feet.y+.16f,feet.z};
		ray.maxDistance=.32f;
		ray.filter.includeTriggers=ray.filter.includeCharacters=false;
		const auto hit=physics.Raycast(ray);
		return hit.hit && hit.role==PhysicsColliderRole::Ground && hit.normal.y>=.8f &&
			std::fabs(hit.position.y-IsekaiCastleMap::kWallWalkY)<=.04f && structure.OwnsGround(world,hit.ownerKey);
	}
	static bool OnNativeMistbankSupplyFloor(const EcsWorld& world,PhysicsWorld& physics,
		const IsekaiCastleMap::Geometry& structure,std::size_t bay,const DirectX::XMFLOAT3& feet) {
		if (!physics.IsQueryAvailable()) return false;
		PhysicsRaycastRequest ray{};
		ray.origin={feet.x,feet.y+.16f,feet.z}; ray.direction={0,-1,0}; ray.maxDistance=.30f;
		ray.filter.includeTriggers=ray.filter.includeCharacters=false;
		const auto hit=physics.Raycast(ray);
		return hit.hit && IsekaiMistbankRampart::MatchesSupplyGround(bay,structure.OwnsGround(world,hit.ownerKey),
			hit.role==PhysicsColliderRole::Ground,hit.debugName ? hit.debugName : "",hit.position.y,hit.normal.y);
	}
	struct MistbankBowRun {
		IsekaiMistbankBowSupply::Trip trip;
		std::optional<DirectX::XMFLOAT3> goal;
		bool checked=false;
		void ClearGoal(EcsSimpleEnemyAiComponent* ai) {
			if (goal && ai && ai->localStationActive && ai->localStation.x==goal->x &&
				ai->localStation.y==goal->y && ai->localStation.z==goal->z) ai->localStationActive=false;
			goal.reset();
			checked=false;
		}
	};
	void ClearMistbankBowOrder(IsekaiMistbankBowSupply::Post post,EcsSimpleEnemyAiComponent* ai) {
		auto& run=mistbankBowTrips_[post.wing][post.file];
		run.trip.Cancel(mistbankWallSupply_[post.wing],mistbankBowApproaches_[post.wing]);
		run.ClearGoal(ai);
	}
	bool TickMistbankBowSupply(EcsWorld& world,PhysicsWorld& physics,EcsEntity actor,std::size_t index,
		IsekaiMistbankBowSupply::Post post,const Member& member,
		IsekaiMistbankBowSupply::Footing footing,bool threat,float dt,bool exitOccupied) {
		using namespace IsekaiMistbankBowSupply;
		auto* stats=world.GetCombatStats(actor);
		auto& ai=*member.ai;
		auto& run=mistbankBowTrips_[post.wing][post.file];
		if (!stats || !stats->arrows.Limited() || !ai.ranged || !supplySlots_[wallSupply_.size()+post.wing] ||
			(curtainChanged_ && entryContactStep_<wallSupplyRetry_[index])) {
			ClearMistbankBowOrder(post,&ai);
			return false;
		}
		const auto* action=world.GetCombatActionState(actor);
		const bool mayUse=stats->hitStunRemaining<=0.f && action && action->current==EcsCombatActionId::None &&
			action->queued==EcsCombatActionId::None && action->moveLockRemaining<=0.f && action->hitStopRemaining<=0.f;
		const unsigned before=stats->arrows.Remaining();
		const auto next=run.trip.Step(post,mistbankWallSupply_[post.wing],mistbankBowApproaches_[post.wing],
			{actor.id,actor.generation},stats->arrows,LocalPoint(member.feet),footing,mayUse,
			threat || stats->hitStunRemaining>0.f,dt,exitOccupied);
		const unsigned after=stats->arrows.Remaining();
		if (after>before) RecordArrowResupply(world,actor,*stats,after-before);
		if (next.status==Status::Yield || next.status==Status::HoldPost) {
			run.ClearGoal(&ai);
			if (next.status==Status::Yield) return false;
			HoldBow(ai,bowPaces_[index],index*kSentryCursorStride);
			return true;
		}
		RestoreBow(ai,bowPaces_[index]);
		const auto p=IsekaiCastleMap::ToWorld(next.point);
		if (curtainChanged_ && next.status==Status::Move &&
			(!run.checked || !run.goal || run.goal->x!=p.x || run.goal->z!=p.z) &&
			!ClearWallSupplySegment(world,physics,actor,member.feet,p)) {
			ClearMistbankBowOrder(post,&ai);
			wallSupplyRetry_[index]=entryContactStep_+120u;
			return false;
		}
		run.goal=next.status==Status::UseRack ? member.feet : DirectX::XMFLOAT3{p.x,p.y,p.z};
		run.checked=next.status==Status::Move;
		Order(ai,*run.goal,IsekaiLocalStationArrival::Mode::FinalAlignment);
		return true;
	}
	void EndArmourySupply(std::size_t i,EcsSimpleEnemyAiComponent* ai,bool backoff) {
		if (armouryTrip_.actor!=i) return;
		if (const auto p=armouryTrip_.orderedGoal; p && ai && ai->localStationActive &&
			ai->localStation.x==p->x && ai->localStation.y==p->y && ai->localStation.z==p->z) ai->localStationActive=false;
		armoury_.stock.Release(armouryTrip_.user);
		if (backoff) wallSupplyRetry_[i]=entryContactStep_+120u;
		armouryTrip_={};
	}
	static bool ReadyForRearSupply(const EcsWorld& world,EcsEntity actor,const EcsSimpleEnemyAiComponent& ai) {
		const auto* stats=world.GetCombatStats(actor);
		const auto* action=world.GetCombatActionState(actor);
		return ai.enabled && ai.ranged && stats && stats->hitStunRemaining<=0.f && action &&
			action->current==EcsCombatActionId::None && action->queued==EcsCombatActionId::None &&
			action->moveLockRemaining<=0.f && action->hitStopRemaining<=0.f &&
			IsekaiCastleMap::WallArcherRequestsSupply(stats->arrows);
	}
	bool TickArmourySupply(EcsWorld& world,PhysicsWorld& physics,const IsekaiCastleMap::Geometry& structure,
		EcsEntity actor,std::size_t i,const Member& member,bool safe,bool selected,float dt) {
		using namespace IsekaiCastleMap;
		using namespace IsekaiHighridgeArmourySupply;
		if (armouryTrip_.user.Valid() && armouryTrip_.actor!=i) return false;
		auto& ai=*member.ai;
		const auto from=LocalPoint(member.feet);
		if (!safe || !armoury_.stock.Stock() || !ReadyForRearSupply(world,actor,ai) ||
			!(cityArmoury_ ? CanApproachArmoury(from) : IsekaiSiegeHighridgeWard::OnFloor(from))) {
			EndArmourySupply(i,&ai,false);
			return false;
		}
		auto* stats=world.GetCombatStats(actor);
		const WallSupplyUser who{actor.id,actor.generation};
		if (armouryTrip_.user.Valid() && !(armouryTrip_.user==who)) EndArmourySupply(i,&ai,false);
		if (!armouryTrip_.user.Valid()) {
			if (!selected || !CanApproachArmoury(from) || entryContactStep_<wallSupplyRetry_[i]) return false;
			armouryTrip_.actor=i;
			armouryTrip_.user=who;
			armouryTrip_.approachTime=kWallArrowVisitSeconds;
		}
		const auto stop=[&](){ EndArmourySupply(i,&ai,true); return false; };
		const bool atSlot=AtArmouryPickup(from);
		const bool atRack=atSlot && OnNativeArmouryFloor(world,physics,structure,member.feet);
		if (atRack) {
			if (!armoury_.stock.Holder().Valid() && !armoury_.stock.Claim(who,stats->arrows)) return stop();
			if (!armoury_.stock.Advance(who,dt)) return stop();
			if (const auto taken=armoury_.stock.Collect(who,true,dt,stats->arrows)) {
				++armoury_.transfers;
				RecordArrowResupply(world,actor,*stats,taken);
				EndArmourySupply(i,&ai,false);
				return false;
			}
			armouryTrip_.orderedGoal=member.feet;
		} else {
			// Approach does not own the stock; leaving the real pickup spot
			// puts it back before we attempt to regain the approach.
			armoury_.stock.Release(who);
			if (atSlot || (armouryTrip_.approachTime-=dt)<=0.f) return stop();
			std::optional<IsekaiCastleMap::Point> next;
			if (cityArmoury_) {
				if (mistbank_) next=IsekaiMistbankRearSupply::Next(mistbank_->router.get(),from,armouryTrip_.cityPath);
			} else {
				if (!wardNavigation_) wardNavigation_=std::make_unique<IsekaiSiegeHighridgeWard::Navigation>();
				next=wardNavigation_->NextFloor(from,kPickup,armouryTrip_.path);
			}
			if (!next) return stop();
			const auto to=ToWorld(*next);
			armouryTrip_.orderedGoal=DirectX::XMFLOAT3{to.x,to.y,to.z};
		}
		RestoreBow(ai,bowPaces_[i]);
		if (cityArmoury_) Order(ai,*armouryTrip_.orderedGoal,IsekaiLocalStationArrival::Mode::FinalAlignment);
		else Order(ai,*armouryTrip_.orderedGoal);
		return true;
	}
	struct WallSupplyTrip {
		IsekaiCastleMap::WallSupplyUser user{};
		std::size_t wing=0;
		SupplyLeg leg=SupplyLeg::Mouth;
		IsekaiCastleMap::Point post{};
		float noProgress=0.f,bestDistance=0.f;
		float returnLease=0.f;
		bool segmentChecked=false,rackReleased=false,collected=false,paused=false;
		bool outer=false,joinedReturn=false,returnBreachOpen=false;
		std::optional<IsekaiCastleMap::Point> routeWaypoint{};
	};
	struct OuterSupplyApproach {
		IsekaiCastleMap::WallSupplyUser user{};
		std::size_t wing=0;
		IsekaiCastleMap::Point post{};
		std::optional<IsekaiCastleMap::Point> checkedStep{};
		float bestDistance=0.f,idle=0.f;
	};
	static constexpr std::uint8_t kAllSupplySlots=(1u<<IsekaiCastleMap::kSupplyArtSlots)-1u;
	std::array<std::uint8_t,4> supplySlots_{};
	bool supplyChecked_=false,curtainChanged_=false;
	void RefreshWallSupply(EcsWorld& world,const IsekaiCastleMap::Geometry& structure,const BattleRoster& roster) {
		using namespace IsekaiCastleMap;
		static_assert(kWallArrowStock%kSupplyArtSlots==0 && IsekaiMistbankRearSupply::kLongWallShare%kSupplyArtSlots==0);
		const auto supported=IsekaiCastleRift::Walls::SupplySlots(world,structure);
		supplyChecked_=true;
		// A previously clear walk to a retained rack may have lost a deck.
		for (auto& trip:wallSupplyTrips_) trip.segmentChecked=false;
		for (auto& approach:outerSupplyTrips_) approach.checkedStep.reset();
		for (auto& wing:mistbankBowTrips_) for (auto& run:wing) run.checked=false;
		for (std::size_t slot=0;slot<supported.size();++slot) {
			const bool city=slot>=wallSupply_.size();
			if (city && !cityArmoury_) continue;
			const auto wing=slot%wallSupply_.size();
			const auto prior=supplySlots_[slot];
			const auto surviving=static_cast<std::uint8_t>(prior&supported[slot]);
			if (surviving==prior) continue;
			supplySlots_[slot]=surviving;
			auto& rack=city ? mistbankWallSupply_[wing] : wallSupply_[wing].stock;
			const auto capacity=city ? IsekaiMistbankRearSupply::kLongWallShare : kWallArrowStock;
			const unsigned before=rack.Stock();
			const auto kept=RetainedWallStock(before,capacity,prior,surviving);
			if (kept==before && surviving) continue;
			for (std::size_t i=kAttackerCount;i<kRosterSize;++i) {
				if (city) {
					const auto post=IsekaiMistbankBowSupply::Assigned(roster.Slots()[i]);
					if (post && post->wing==wing)
						ClearMistbankBowOrder(*post,world.GetSimpleEnemyAi(roster.Actors()[i]));
					continue;
				}
				const auto& trip=wallSupplyTrips_[i];
				if (trip.user.Valid() && !trip.rackReleased && trip.wing==wing) CancelWallSupply(i,"damaged_rack");
				if (!kept && outerSupplyTrips_[i].wing==wing) EndOuterSupplyApproach(i);
			}
			rack=WallArrowSupply(kept);
			std::printf("[CastleRiftSupply] rack=%zu rows=%u->%u stock=%u->%u\n",slot,
				static_cast<unsigned>(prior),static_cast<unsigned>(surviving),before,kept);
		}
	}
	void EndOuterSupplyApproach(std::size_t index) {
		auto& trip=outerSupplyTrips_[index];
		if (!trip.user.Valid()) return;
		auto& owner=wallSupply_[trip.wing].outerApproacher;
		if (owner==trip.user) owner={};
		trip={};
	}
	void TraceWallSupply(std::size_t index,const char* phase,
		unsigned prior=(std::numeric_limits<unsigned>::max)(),unsigned after=0,unsigned amount=0) {
		const auto& trip=wallSupplyTrips_[index];
		auto& run=wallSupply_[trip.wing];
		if (!TraceLadderBlockers() || run.traceCount>=128u) return;
		++run.traceCount;
		const auto zone=roster_ ? roster_->Slots()[index].zone : Zone::Courtyard;
		const char* file=zone==Zone::West ? "west" : zone==Zone::East ? "east" : zone==Zone::Gate ? "gate" : "unknown";
		const int before=prior==(std::numeric_limits<unsigned>::max)() ? -1 : static_cast<int>(prior);
		std::printf("[CloudbreakWallSupply] tick=%llu wing=%zu state=%s actor=%u:%u stage=%u stock=%u quiver=%d->%d amount=%u file=%s\n",
			static_cast<unsigned long long>(entryContactStep_),trip.wing,
			phase,trip.user.id,trip.user.generation,static_cast<unsigned>(trip.leg),run.stock.Stock(),
			before,before<0 ? -1 : static_cast<int>(after),amount,file);
	}
	void EndWallSupplyTrip(std::size_t index) {
		auto& trip=wallSupplyTrips_[index];
		if (!trip.rackReleased) wallSupply_[trip.wing].stock.Release(trip.user);
		trip={};
	}
	void CancelWallSupply(std::size_t index,const char* reason) {
		TraceWallSupply(index,reason);
		wallSupplyRetry_[index]=entryContactStep_+120u;
		EndWallSupplyTrip(index);
	}
	void InterruptWallSupply(std::size_t index,const Member& member,bool assignedDeck,bool broken,
		const IsekaiHighridgePerimeter::Course* course,float dt,const char* reason) {
		using namespace IsekaiCastleMap;
		auto& trip=wallSupplyTrips_[index];
		const auto feet=LocalPoint(member.feet);
		const bool outerOnDeck=trip.outer && trip.leg==SupplyLeg::ReturnPost && course &&
			course->Locate(feet) && course->OnExtendedDeck(trip.post);
		if (!CanSuspendWallSupplyReturn(trip.collected,assignedDeck,member.grounded,trip.wing,feet,broken) &&
			!(trip.collected && assignedDeck && member.grounded && outerOnDeck)) {
			CancelWallSupply(index,reason);
			return;
		}
		const auto clock=outerOnDeck && trip.rackReleased
			? WallSupplyClock::DetachedOuterCombat : WallSupplyClock::Ordinary;
		if (!AdvanceWallSupplyVisit(wallSupply_[trip.wing].stock,trip.user,trip.rackReleased,trip.returnLease,dt,clock)) {
			CancelWallSupply(index,"lease_end");
			return;
		}
		if (!trip.paused) TraceWallSupply(index,"return_paused");
		trip.paused=true;
		trip.segmentChecked=false; // combat can move us; confirm the current leg again
	}
	bool ClearWallSupplySegment(const EcsWorld& world,PhysicsWorld& physics,EcsEntity actor,
		const DirectX::XMFLOAT3& from,IsekaiCastleMap::Point to) {
		float radius=0.f,height=0.f;
		if (!world.TryGetCharacterBodyCapsule(actor,radius,height) || !physics.IsQueryAvailable()) return false;
		PhysicsQueryFilter filter{};
		filter.includeTriggers=filter.includeCharacters=false;
		const auto hit=physics.SweepCapsule({from.x,from.y+height*.5f+.065f,from.z},radius,height,
			{to.x-from.x,0.f,to.z-from.z},filter,IsekaiCastleMap::kWallSupplySweepSkin);
		if (hit.hit || hit.startPenetrating) return false;
		const unsigned samples=curtainChanged_ ? (std::max)(4u,static_cast<unsigned>(std::ceil(
			std::hypot(to.x-from.x,to.z-from.z)/IsekaiCastleRift::kRiftProbeSpacing))) : 4u;
		for (unsigned s=1;s<=samples;++s) {
			const float u=static_cast<float>(s)/samples;
			PhysicsRaycastRequest ray{};
			ray.origin={IsekaiCastleMap::Blend(from.x,to.x,u),to.y+.27f,IsekaiCastleMap::Blend(from.z,to.z,u)};
			ray.direction={0,-1,0};
			ray.maxDistance=.52f;
			ray.filter=filter;
			const auto support=physics.Raycast(ray);
			if (!support.hit || support.role!=PhysicsColliderRole::Ground || support.normal.y<.78f ||
				std::fabs(support.position.y-to.y)>.15f) return false;
		}
		return true;
	}
	// The outer approach owns no bullets and no rack lease. Local archers
	// and the player can still collect while this runner is on the curtain.
	bool TickOuterSupplyApproach(EcsWorld& world,PhysicsWorld& physics,EcsEntity actor,std::size_t index,
		const Member& member,bool assigned,const IsekaiHighridgePerimeter::Course& course,float dt) {
		using namespace IsekaiCastleMap;
		using namespace IsekaiHighridgeWallSupplyRoute;
		auto& approach=outerSupplyTrips_[index];
		const WallSupplyUser who{actor.id,actor.generation};
		const auto* stats=world.GetCombatStats(actor);
		const auto* action=world.GetCombatActionState(actor);
		const auto feet=LocalPoint(member.feet);
		if (!assigned || !member.grounded || !member.ai->enabled || !member.ai->ranged ||
			!stats || !WallArcherRequestsSupply(stats->arrows) || stats->hitStunRemaining>0.f ||
			!action || action->current!=EcsCombatActionId::None || action->queued!=EcsCombatActionId::None ||
			action->moveLockRemaining>0.f || action->hitStopRemaining>0.f || !course.Locate(feet)) {
			EndOuterSupplyApproach(index);
			return false;
		}
		if (approach.user.Valid() && !(approach.user==who)) EndOuterSupplyApproach(index);
		if (!approach.user.Valid()) {
			if (entryContactStep_<wallSupplyRetry_[index]) return false;
			const std::array available{
				wallSupply_[0].stock.Stock()>0 && !wallSupply_[0].outerApproacher.Valid(),
				wallSupply_[1].stock.Stock()>0 && !wallSupply_[1].outerApproacher.Valid()};
			const auto wing=ChooseRack(course,feet,available);
			if (!wing) return false;
			approach.user=who;
			approach.wing=*wing;
			approach.post=feet;
			wallSupply_[*wing].outerApproacher=who;
		}
		const auto cancel=[&] {
			EndOuterSupplyApproach(index);
			wallSupplyRetry_[index]=entryContactStep_+120u;
			return false;
		};
		const auto& stock=wallSupply_[approach.wing].stock;
		if (!stock.Stock()) return cancel();
		const auto join=Connector(approach.wing);
		auto& ai=*member.ai;
		const bool arrived=WallSupplyAt(feet,join);
		if (arrived && stock.CanClaim(who,stats->arrows)) return false; // ordinary lane claim below
		if (arrived) {
			approach.idle+=dt;
			if (approach.idle>kWallArrowVisitSeconds) return cancel();
			Order(ai,member.feet);
			return true;
		}
		const auto step=course.Next(feet,join);
		if (!step) return cancel();
		const auto p=ToWorld(*step);
		const float distance=std::hypot(feet.x-step->x,feet.z-step->z);
		if (!approach.checkedStep || step->x!=approach.checkedStep->x || step->z!=approach.checkedStep->z) {
			if (!ClearWallSupplySegment(world,physics,actor,member.feet,p)) return cancel();
			approach.checkedStep=step;
			approach.bestDistance=distance;
			approach.idle=0.f;
		} else if (distance<approach.bestDistance-.08f) {
			approach.bestDistance=distance;
			approach.idle=0.f;
		} else if ((approach.idle+=dt)>3.f) return cancel();
		RestoreBow(ai,bowPaces_[index]);
		Order(ai,{p.x,p.y,p.z});
		return true;
	}
	bool TickWallSupply(EcsWorld& world,PhysicsWorld& physics,const IsekaiCastleMap::Geometry& structure,EcsEntity actor,
		std::size_t index,std::size_t wing,const Member& member,bool assignedDeck,bool noLocalEnemy,bool broken,
		const IsekaiHighridgePerimeter::Course* course,std::optional<IsekaiCastleMap::Point> outerPost,float dt) {
		using namespace IsekaiCastleMap;
		auto& run=wallSupply_[wing];
		auto& trip=wallSupplyTrips_[index];
		const auto& site=kWallSupplySites[wing];
		const WallSupplyUser who{actor.id,actor.generation};
		const bool active=trip.user.Valid();
		if (!supplySlots_[wing] && !trip.rackReleased) {
			if (active) CancelWallSupply(index,"missing_rack");
			return false;
		}
		if (!active && (run.stock.Holder().Valid() || entryContactStep_<wallSupplyRetry_[index])) return false;
		auto* stats=world.GetCombatStats(actor);
		if (!stats || !stats->arrows.Limited()) {
			if (active) CancelWallSupply(index,"carrier_unavailable");
			return false;
		}
		const bool claimRejected=!active && !run.stock.CanClaim(who,stats->arrows);
		if (claimRejected && (!TraceLadderBlockers() || run.emptyDemandWitnessed || run.stock.Stock()!=0u ||
			!who.Valid() || !WallArcherRequestsSupply(stats->arrows))) return false;
		const auto* action=world.GetCombatActionState(actor);
		const auto here=LocalPoint(member.feet);
		auto& ai=*member.ai;
		const bool onOuterReturn=trip.outer && trip.leg==SupplyLeg::ReturnPost && course && course->Locate(here);
		const bool eligible=member.grounded && ai.enabled && ai.ranged && assignedDeck && noLocalEnemy &&
			(WallSupplyReachableSide(wing,here,broken) || onOuterReturn) && stats->hitStunRemaining<=0.f;
		const bool uncommitted=action && action->current==EcsCombatActionId::None &&
			action->queued==EcsCombatActionId::None && action->moveLockRemaining<=0.f && action->hitStopRemaining<=0.f;
		if (!eligible || !uncommitted) {
			if (active) InterruptWallSupply(index,member,assignedDeck && ai.enabled,broken,course,dt,
				eligible ? "action_committed" : "under_pressure_or_off_deck");
			return false;
		}
		if (claimRejected) {
			run.emptyDemandWitnessed=true;
			std::printf("[CloudbreakWallSupplyEmpty] tick=%llu wing=%zu actor=%u:%u stock=0 quiver=%u limit=%u\n",
				static_cast<unsigned long long>(entryContactStep_),wing,actor.id,actor.generation,
				stats->arrows.Remaining(),stats->arrows.Capacity());
			return false; // the same refusal as the production claim gate
		}
		if (!active) {
			if (!run.stock.Claim(who,stats->arrows)) return false;
			wallSupplyShotWitness_[index]=0; // a new trip cannot reuse a previous return witness
			trip.user=who;
			trip.wing=wing;
			trip.leg=here.z>site.mouth.z+.44f ? SupplyLeg::Rack : SupplyLeg::Mouth;
			trip.post=here.z<site.mouth.z-.38f ? IsekaiCastleMap::Point{here.x,kWallWalkY,here.z} : site.fallbackPost;
			trip.outer=outerPost && course && course->OnExtendedDeck(*outerPost);
			if (trip.outer) trip.post=*outerPost;
			TraceWallSupply(index,"depart",stats->arrows.Remaining(),stats->arrows.Remaining());
		}
		const auto returnPace=bowPaces_[index].holding ? bowPaces_[index].walk : ai.moveSpeed;
		if (trip.outer && trip.rackReleased && broken && !trip.returnBreachOpen && course) {
			// Only the irreversible new breach can change the walk budget.
			// The rack's lease was already returned and is not extended.
			trip.returnBreachOpen=true;
			trip.segmentChecked=false;
			trip.returnLease=(std::max)(trip.returnLease,
				IsekaiHighridgeWallSupplyRoute::IndependentReturnBudget(*course,here,trip.post,returnPace));
		}
		if (!AdvanceWallSupplyVisit(run.stock,who,trip.rackReleased,trip.returnLease,dt)) {
			CancelWallSupply(index,"lease_end"); return false;
		}
		const auto resumeReturn=[&] {
			if (!trip.paused) return;
			trip.paused=false;
			TraceWallSupply(index,"return_resumed");
		};
		if ((!trip.outer || !course || !course->OnExtendedDeck(trip.post)) && !WallSupplyReachableSide(wing,trip.post,broken)) {
			trip.outer=false;
			trip.post=site.fallbackPost;
			if (trip.leg==SupplyLeg::ReturnPost) trip.segmentChecked=false;
		}
		IsekaiCastleMap::Point goal=trip.leg==SupplyLeg::Rack ? site.take :
			trip.leg==SupplyLeg::ReturnPost ? trip.post : site.mouth;
		if (WallSupplyAt(here,goal)) {
			if (trip.leg==SupplyLeg::ReturnPost) {
				resumeReturn();
				TraceWallSupply(index,"returned",stats->arrows.Remaining(),stats->arrows.Remaining());
				if (TraceLadderBlockers() && trip.collected)
					wallSupplyShotWitness_[index]=world.GetCombatTransientSerial();
				EndWallSupplyTrip(index);
				return false;
			}
			if (trip.leg==SupplyLeg::Rack) {
				if (!OnNativeWallSupplyFloor(world,physics,structure,member.feet)) {
					CancelWallSupply(index,"lost_pickup_support");
					return false;
				}
				const auto old=stats->arrows.Remaining();
				const unsigned taken=run.stock.Collect(who,true,dt,stats->arrows);
				if (!run.stock.Taken()) { Order(ai,member.feet); return true; }
				if (taken) {
					trip.collected=true;
					++run.transfers;
					RecordArrowResupply(world,actor,*stats,taken);
					TraceWallSupply(index,"collected",old,stats->arrows.Remaining(),taken);
				}
				trip.leg=SupplyLeg::ReturnMouth;
				goal=site.mouth;
			} else {
				trip.leg=trip.leg==SupplyLeg::Mouth ? SupplyLeg::Rack : SupplyLeg::ReturnPost;
				goal=trip.leg==SupplyLeg::Rack ? site.take : trip.post;
			}
			trip.segmentChecked=false;
		} else if (trip.leg==SupplyLeg::Rack) run.stock.Collect(who,false,dt,stats->arrows);
		if (trip.outer && trip.leg==SupplyLeg::ReturnPost) {
			using namespace IsekaiHighridgeWallSupplyRoute;
			if (WallSupplyAt(here,Connector(wing))) trip.joinedReturn=true;
			const auto next=course ? ReturnStep(*course,wing,here,trip.post,trip.joinedReturn) : std::nullopt;
			if (!next) { CancelWallSupply(index,"outer_route_lost"); return false; }
			goal=*next;
			if (!trip.routeWaypoint || goal.x!=trip.routeWaypoint->x || goal.z!=trip.routeWaypoint->z) {
				trip.routeWaypoint=goal;
				trip.segmentChecked=false;
			}
		}
		const auto destination=ToWorld(goal);
		const auto distance=std::hypot(goal.x-here.x,goal.z-here.z);
		if (!trip.segmentChecked) {
			if (!ClearWallSupplySegment(world,physics,actor,member.feet,destination)) {
				CancelWallSupply(index,"blocked_segment");
				return false;
			}
			trip.segmentChecked=true;
			trip.noProgress=0.f;
			trip.bestDistance=distance;
		} else {
			if (distance<trip.bestDistance-.08f) { trip.bestDistance=distance; trip.noProgress=0.f; }
			else trip.noProgress+=dt;
			if (trip.noProgress>3.f) { CancelWallSupply(index,"walking_stalled"); return false; }
		}
		if (trip.leg==SupplyLeg::ReturnPost && trip.collected) {
			float radius=0.f,height=0.f;
			const bool clear=world.TryGetCharacterBodyCapsule(actor,radius,height) && WallSupplyReturnClearsLane(site,here,goal,radius);
			if (trip.rackReleased && !clear) {
				// A knock or an adjusted post cannot order this actor back into
				// the reserved lane, or release the new holder's reservation.
				CancelWallSupply(index,"return_reentered_lane");
				return false;
			}
			if (!trip.rackReleased && clear) {
				resumeReturn();
				trip.returnLease=run.stock.ReleaseForReturn(who);
				trip.rackReleased=trip.returnLease>0.f;
				if (trip.rackReleased && trip.outer && course) {
					trip.returnBreachOpen=broken;
					trip.returnLease=(std::max)(trip.returnLease,
						IsekaiHighridgeWallSupplyRoute::IndependentReturnBudget(*course,here,trip.post,returnPace));
				}
				if (trip.rackReleased) TraceWallSupply(index,"lane_released");
			}
		}
		resumeReturn();
		RestoreBow(ai,bowPaces_[index]);
		Order(ai,{destination.x,destination.y,destination.z});
		return true;
	}
	static Frame ToFrame(const EcsTraversalMotorFrame& f) {
		Frame sample{{f.actor.id,f.actor.generation},f.worldDomain,f.worldEpoch,f.physicsStep,f.alive,f.controlAllowed};
		if (const auto* world=static_cast<const EcsWorld*>(f.worldDomain); world && f.alive && !f.controlAllowed) {
			const auto* stats=world->GetCombatStats(f.actor);
			const auto* action=world->GetCombatActionState(f.actor);
			const auto* ragdoll=world->GetRagdoll(f.actor);
			const auto* tactic=world->GetBattlefieldTactic(f.actor);
			sample.controlDenial=IsekaiCastleLadder::ClassifyControlInterruption(
				(stats && stats->hitStunRemaining>0.f) || (action && action->current==EcsCombatActionId::HitReact),
				(ragdoll && ragdoll->active) || (tactic && tactic->launchTimeRemaining>0.f),
				action && (action->current!=EcsCombatActionId::None || action->moveLockRemaining>0.f));
		}
		return sample;
	}
	PlayerClimbSample SamplePlayerClimb(const EcsWorld& world,EcsEntity player,const DirectX::XMFLOAT3& feet) const {
		using namespace IsekaiCastleLadder::native_detail;
		PlayerClimbSample out{};
		out.mouth=NearestLadderMouth(FromNative(feet),{Ready(0) ? &specs_[0] : nullptr,Ready(1) ? &specs_[1] : nullptr});
		if (!out.mouth) return out;
		out.facts.found=true;
		EcsTraversalMotorFrame frame{};
		if (!world.TryDescribeTraversalActor(player,frame,out.capsule)) return out;
		out.actor=ToFrame(frame);
		const auto mouth=*out.mouth;
		const auto& spec=specs_[mouth.lane];
		out.facts.valid=frame.alive && MatchFrame(out.actor,out.capsule) && ValidCapsule(out.capsule) &&
			MatchesProfile(out.capsule,spec) && !Find(player);
		out.facts.grounded=frame.grounded;
		out.facts.control=frame.controlAllowed;
		out.facts.aligned=mouth.aligned;
		if (!out.facts.valid || !out.facts.grounded || !out.facts.control || !out.facts.aligned) return out;
		const auto& link=*links_[mouth.lane];
		out.facts.canApproach=link.CanApproach(spec.key,out.actor.actor,mouth.direction,FromNative(out.capsule.position));
		if (!out.facts.canApproach) {
			for (std::size_t channel=0;channel<spec.channelCount;++channel) if (const auto rider=link.Occupant(channel)) {
				out.facts.occupied=true;
				out.facts.opposing=out.facts.opposing || rider->direction!=mouth.direction;
			}
		}
		return out;
	}
	static void Order(EcsSimpleEnemyAiComponent& ai, const DirectX::XMFLOAT3& goal,
		IsekaiLocalStationArrival::Mode arrival = IsekaiLocalStationArrival::Mode::Standard) {
		ai.SetLocalStationTarget(goal,arrival);
		ai.localStationActive = true;
	}
	static void OfferLocalCombat(EcsSimpleEnemyAiComponent& ai,const EcsCombatActionStateComponent* action,EcsEntity target,float dt) {
		ai.localStationActive=false;
		// Seed normal acquisition only while idle; never retarget a committed swing.
		if (action && action->current==EcsCombatActionId::None && action->queued==EcsCombatActionId::None &&
			ai.targetRefreshInterval>0.f && !ai.explicitWorldTarget.IsValid()) {
			ai.cachedTarget=target;
			ai.targetRefreshTimer=(std::max)(.05f,dt*2.f);
		}
	}
	using StairOrder=IsekaiCastleMap::CourtStairOrder;
	std::size_t roomSearchActor_=kRosterSize;
	std::unique_ptr<MistbankOrders> mistbank_;
	std::unique_ptr<IsekaiMistbankExteriorRecovery::Guide> mistbankExterior_;
	struct MistbankFlight {
		std::size_t actor=kRosterSize;
		EcsEntity owner{};
		IsekaiMistbankStairTransit::Crossing crossing{};
		MistbankOrders::Router::RoutePlan floorPath{};
		std::optional<DirectX::XMFLOAT3> goal;
		std::size_t reliefPeer=kRosterSize;
		EcsEntity reliefTarget{};
	};
	struct MistbankWallRelief {
		std::size_t actor=kRosterSize,peer=kRosterSize;
		EcsEntity owner{},target{};
		std::optional<DirectX::XMFLOAT3> goal;
	};
	MistbankWallRelief mistbankWallRelief_{};
	static bool SameStation(const DirectX::XMFLOAT3& a,const DirectX::XMFLOAT3& b) {
		return a.x==b.x && a.y==b.y && a.z==b.z;
	}
	void ClearMistbankWallRelief(EcsSimpleEnemyAiComponent* ai) {
		if (ai && mistbankWallRelief_.goal && ai->localStationActive &&
			SameStation(ai->localStation,*mistbankWallRelief_.goal)) ai->localStationActive=false;
		mistbankWallRelief_={};
	}
	static void ClearMistbankFlight(MistbankFlight& f,EcsSimpleEnemyAiComponent* ai) {
		if (ai) {
			if (f.goal && ai->localStationActive && SameStation(ai->localStation,*f.goal)) ai->localStationActive=false;
			auto& limit=ai->meleeDefenseTargetLimit;
			if (limit.floorTarget==IsekaiMistbankStairTransit::DefensiveTarget)
				limit.floorTarget=IsekaiMistbankDistrict::ContainsDefenseTarget;
		}
		f={};
	}
	std::array<MistbankFlight,IsekaiMistbankStairTransit::kCount> mistbankFlights_{};
	struct WardSearch {
		std::unique_ptr<IsekaiSiegeHighridgeWard::Guide> guide;
		std::size_t actor=kRosterSize,target=kRosterSize;
		std::optional<std::size_t> venue;
		std::optional<IsekaiCastleMap::Point> next;
		float retry=0.f;
		void Clear() {
			if (guide) guide->Reset();
			actor=target=kRosterSize;
			venue={};
			next={};
			retry=0.f;
		}
	};
	std::unique_ptr<IsekaiSiegeHighridgeWard::Navigation> wardNavigation_;
	std::array<WardSearch,IsekaiSiegeHighridgeWard::kTotalPursuits> wardSearch_{};
	std::array<IsekaiSiegeHighridgeWard::PursuitRejections,2> wardRejected_{};
	std::size_t wardRefreshCursor_=0;
	struct SideStairTask {
		std::size_t actor=kRosterSize;
		IsekaiHighridgeSideStairs::Traffic purpose=IsekaiHighridgeSideStairs::Traffic::None;
		IsekaiHighridgeSideStairs::Climb order{};
		IsekaiSiegeHighridgeWard::Router::RoutePlan floorPath{};
		bool treadContact=false;
	};
	std::array<SideStairTask,IsekaiHighridgeSideStairs::kCount> sideStairTasks_{};
	struct SideEgressTask {
		std::size_t owner=kRosterSize,actor=kRosterSize;
		IsekaiHighridgeSideStairs::Climb order{};
	};
	std::array<SideEgressTask,IsekaiHighridgeSideStairs::kCount> sideEgressTasks_{};
	std::array<std::size_t,kAttackerCount> sideStairWallGoals_{};
	std::array<IsekaiHighridgeSideStairs::SideRejections,kDefenderCount> sideStairWithdrawalRejected_{};
	std::array<bool,kDefenderCount> sideStairRestaffRejected_{};
	float sideStairReview_=0.f;
	EcsEntity wardTrialAttacker_{},wardTrialDefender_{};
	struct Mounted { unsigned lane = 0; Ticket ticket{}; };
	struct GroundedLipWalk {
		Ticket ticket{};
		std::size_t lane=0;
		std::uint64_t start=0,upperOwner=0;
		bool ordered=false;
	};
	__declspec(noinline) bool AdvanceLadderLipWalk(const EcsWorld& world,PhysicsWorld& physics,EcsEntity actor,
		EcsSimpleEnemyAiComponent& ai,const DirectX::XMFLOAT3& feet,bool grounded,std::uint64_t step,std::size_t index) {
		using namespace IsekaiCastleMap;
		auto& walk=lipWalks_[index];
		const auto& ticket=walk.ticket;
		const auto lane=walk.lane,ch=ticket.channel;
		if (!ai.enabled || !walk.upperOwner || step<walk.start || step-walk.start>=150u ||
			lane>=specs_.size() || ch>=specs_[lane].channelCount || !(ticket.key==specs_[lane].key) ||
			ticket.actor!=IsekaiCastleLadder::Actor{actor.id,actor.generation}) { walk={}; return false; }
		if (!grounded) return false; // gravity / original hit reaction retains control
		const auto& end=specs_[lane].channels[ch].upperLanding;
		const auto here=LocalPoint(feet);
		const LadderDeckExit exit{lane,ch,LocalPoint({end.x,end.y,end.z})};
		if (here.y>exit.signedLanding.y+.052f) return false; // the hit can temporarily lift the capsule off the deck
		float radius=0.f,height=0.f;
		if (!world.TryGetCharacterBodyCapsule(actor,radius,height)) { walk={}; return false; }
		const auto next=PlanLadderLipWalk(exit,here,radius);
		if (!next || !physics.IsQueryAvailable()) { walk={}; return false; }
		const auto supported=[&](IsekaiCastleMap::Point point) {
			const auto p=ToWorld(point);
			PhysicsRaycastRequest down{};
			down.origin={p.x,p.y+.04f,p.z};
			down.direction={0.f,-1.f,0.f};
			down.maxDistance=.10f;
			down.filter.includeTriggers=down.filter.includeCharacters=false;
			down.filter.ignoreOwnerKey=actor.id;
			const auto hit=physics.Raycast(down);
			return hit.hit && hit.ownerKey==walk.upperOwner && hit.role==PhysicsColliderRole::Ground &&
				hit.normal.y>=.78f && std::fabs(hit.position.y-feet.y)<=.052f;
		};
		if (!supported(next->supportProbe)) { walk={}; return false; }
		if (InWingBattleStrip(here,static_cast<unsigned>(lane))) {
			if (TraceLadderBlockers()) std::printf("[CloudbreakLadderLipWalk] lane=%zu channel=%zu ticket=%llu step=%llu "
				"actor=%u:%u stage=deck grounded=1 owner=%llu worldZ=%.5f\n",lane,ch,
				static_cast<unsigned long long>(ticket.serial),static_cast<unsigned long long>(step),actor.id,actor.generation,
				static_cast<unsigned long long>(walk.upperOwner),feet.z);
			deckExits_[index]=exit;
			stairs_[index]={};
			walk={};
			return false; // the normal grounded release orders apply below in this step
		}
		if (!supported(next->goal)) { walk={}; return false; }
		const auto* action=world.GetCombatActionState(actor);
		const auto* hp=world.GetCombatStats(actor);
		if (!action || !hp || action->current!=EcsCombatActionId::None || action->queued!=EcsCombatActionId::None ||
			action->moveLockRemaining>0.f || hp->hitStunRemaining>0.f) {
			ai.localStationActive=false;
			return true;
		}
		const auto target=ToWorld(next->goal);
		if (!walk.ordered && TraceLadderBlockers()) std::printf("[CloudbreakLadderLipWalk] lane=%zu channel=%zu "
			"ticket=%llu step=%llu actor=%u:%u stage=inward grounded=1 owner=%llu worldZ=%.5f goalZ=%.5f\n",lane,ch,
			static_cast<unsigned long long>(ticket.serial),static_cast<unsigned long long>(step),actor.id,actor.generation,
			static_cast<unsigned long long>(walk.upperOwner),feet.z,target.z);
		walk.ordered=true;
		Order(ai,{target.x,feet.y,target.z},IsekaiLocalStationArrival::Mode::FinalAlignment);
		ai.localStationDeckEdgeSupport={walk.upperOwner,ToWorld(next->supportProbe).z};
		return true; // the normal body motor must walk and clear the solid geometry
	}
	struct LadderBlockTraceState {
		std::uint64_t ticket=0, lastStep=0;
		unsigned lines=0;
	};
	static bool TraceLadderBlockers() {
		static const bool trace=GetEnvironmentFlag(L"DX12_ISEKAI_CLOUDBREAK_LADDER_BLOCKERS",false);
		return trace;
	}
	void ObserveContestedLanding(const EcsWorld& world,const Mounted& mount,const EcsTraversalMotorFrame& frame,
		EcsEntity peer,bool approachingCrest) {
		if (approachingCrest && peer.IsValid()) {
			const auto* feet=world.GetTransform(peer);
			if (!feet || std::fabs(feet->position.y-IsekaiCastleMap::kWallWalkY)>.50f ||
				!IsekaiCastleMap::LadderCoveredImpact(mount.lane,LocalPoint(feet->position))) peer={};
		}
		auto& pressure=ladderLandingPressure_[mount.lane][mount.ticket.channel];
		const auto reported=pressure.Observe(mount.ticket.serial,frame.physicsStep,{peer.id,peer.generation});
		if (!reported.Valid() || !roster_) return;
		const auto& actors=roster_->Actors();
		const auto attackersEnd=actors.begin()+kAttackerCount;
		if (std::none_of(actors.begin(),attackersEnd,[&](EcsEntity a) { return Same(a,frame.actor); }) ||
			std::none_of(attackersEnd,actors.end(),[&](EcsEntity a) { return Same(a,peer); })) return;
		const auto* target=world.GetCombatStats(peer);
		if (!target || !target->alive || !(target->health>0.f) || !world.IsCharacterDeployed(peer)) return;
		ladderLandingThreats_[mount.lane].Observe(reported);
		if (TraceLadderBlockers()) std::printf("[CloudbreakLadderCoverRequest] lane=%u channel=%zu ticket=%llu step=%llu defender=%u:%u nearCrest=%u\n",
			mount.lane,mount.ticket.channel,static_cast<unsigned long long>(mount.ticket.serial),
			static_cast<unsigned long long>(frame.physicsStep),peer.id,peer.generation,approachingCrest ? 1u : 0u);
	}
	bool IsLadderQueueHead(std::size_t index) const {
		for (const auto& wing:head_) for (std::size_t ch=0;ch<2;++ch)
			if (wing.Head(ch)==index) return true;
		return false;
	}
	void ObserveSiblingFootBlock(const EcsWorld& world,const Mounted& mount,EcsEntity peer,Point riderFeet) {
		if (!roster_ || !peer.IsValid() || mount.ticket.channel>=2) return;
		const auto& actors=roster_->Actors();
		const auto end=actors.begin()+kAttackerCount;
		const auto found=std::find_if(actors.begin(),end,[&](EcsEntity a) { return Same(a,peer); });
		if (found==end) return; // an enemy blocking a climb is legitimate combat
		const auto index=static_cast<std::size_t>(found-actors.begin());
		if (roster_->Slots()[index].player || Find(peer)) return;
		const auto* support=world.GetGrounding(peer);
		const auto* pose=world.GetTransform(peer);
		const auto* ai=world.GetSimpleEnemyAi(peer);
		if (!pose || !support || !support->grounded || !ai || !ai->enabled) return;
		// ECS applies the request before the director's next consecutive step.
		const auto feet=LocalPoint(pose->position);
		if (index==head_[mount.lane].Head(mount.ticket.channel^1u)) {
			ladderPeerYields_[mount.lane][mount.ticket.channel].Observe(mount.ticket,{peer.id,peer.generation},
				entryContactStep_+1u,feet);
			return;
		}
		if (ai->ranged || !ai->localStationActive || IsLadderQueueHead(index)) return;
		const auto rider=LocalPoint({riderFeet.x,riderFeet.y,riderFeet.z});
		const auto goal=LocalPoint(ai->localStation);
		// The current order must be walking toward or across the rider,
		// not already carrying this soldier away from the contact.
		if (!IsekaiCastleMap::StationWalkWouldCrossLadderRider(feet,goal,rider)) return;
		ladderCrossingYields_[mount.lane][mount.ticket.channel].ObserveCrossing(
			mount.ticket,{peer.id,peer.generation},entryContactStep_+1u,feet,rider);
	}
	void WriteLadderBlockWitness(const Mounted& mount,const EcsTraversalMotorFrame& frame,
		const IsekaiCastleLadder::MotionBlockWitness& witness,const DirectX::XMFLOAT3& feet,
		bool peerRejected=false,EcsEntity peer={},const EcsWorld* world=nullptr,Point motion={}) {
		if (witness.leg==IsekaiCastleLadder::MotionBlockWitness::Leg::None && !peerRejected) return;
		auto& trace=ladderBlockTrace_[mount.lane][mount.ticket.channel];
		if (trace.ticket!=mount.ticket.serial) trace={mount.ticket.serial,0,0};
		if (trace.lines>=8 || (trace.lines && frame.physicsStep-trace.lastStep<45)) return;
		trace.lastStep=frame.physicsStep;
		++trace.lines;
		std::printf("[CloudbreakLadderBlock] lane=%u channel=%zu ticket=%llu step=%llu actor=%u:%u phase=%u "
			"source=%s leg=%u owner=%llu role=%u fraction=%.6f penetrating=%u peer=%u:%u feet=(%.5f,%.5f,%.5f)\n",
			mount.lane,mount.ticket.channel,static_cast<unsigned long long>(mount.ticket.serial),
			static_cast<unsigned long long>(frame.physicsStep),frame.actor.id,frame.actor.generation,
			static_cast<unsigned>(witness.phase),peerRejected ? (peer.IsValid() ? "peer" : "no_peer") : "native",
			static_cast<unsigned>(witness.leg),static_cast<unsigned long long>(witness.owner),
			static_cast<unsigned>(witness.role),witness.fraction,witness.penetrates ? 1u : 0u,
			peer.id,peer.generation,feet.x,feet.y,feet.z);
		if (!peerRejected || !peer.IsValid() || !world || !roster_) return;
		const auto* pose=world->GetTransform(peer);
		const auto* ai=world->GetSimpleEnemyAi(peer);
		const auto* support=world->GetGrounding(peer);
		float radius=0.f,height=0.f;
		if (!pose || !world->TryGetCharacterBodyCapsule(peer,radius,height)) return;
		unsigned headMask=0;
		for (std::size_t ch=0;ch<2;++ch) {
			const auto idx=head_[mount.lane].Head(ch);
			if (idx<kAttackerCount && Same(roster_->Actors()[idx],peer)) headMask|=1u<<ch;
		}
		const auto peerMount=Find(peer);
		const auto local=LocalPoint(pose->position);
		const auto goal=ai && ai->localStationActive ? ai->localStation : pose->position;
		std::printf("[CloudbreakLadderPeerGeometry] lane=%u channel=%zu ticket=%llu step=%llu peer=%u:%u "
			"peerFeet=(%.5f,%.5f,%.5f) goal=(%.5f,%.5f,%.5f) intent=%u grounded=%u onApron=%u "
			"body=(%.5f,%.5f) headMask=%u peerTicket=%llu motion=(%.6f,%.6f,%.6f)\n",
			mount.lane,mount.ticket.channel,static_cast<unsigned long long>(mount.ticket.serial),
			static_cast<unsigned long long>(frame.physicsStep),peer.id,peer.generation,
			pose->position.x,pose->position.y,pose->position.z,goal.x,goal.y,goal.z,
			ai && ai->localStationActive ? 1u : 0u,support && support->grounded ? 1u : 0u,
			IsekaiCastleMap::LadderApronRoute::OnApron(local) ? 1u : 0u,radius,height,headMask,
			static_cast<unsigned long long>(peerMount ? peerMount->ticket.serial : 0u),motion.x,motion.y,motion.z);
	}
	std::optional<Mounted> Find(EcsEntity actor) const {
		for (unsigned lane=0;lane<links_.size();++lane)
			if (links_[lane])
				if (auto ticket=links_[lane]->Find({actor.id,actor.generation})) return Mounted{lane,*ticket};
		return std::nullopt;
	}
	static bool Active(void* state,EcsEntity actor) { return static_cast<Frontline*>(state)->Find(actor).has_value(); }
	bool ClearBattleActors(const EcsWorld& world,EcsEntity actor,const PhysicsCharacterDesc& capsule,Point from,Point delta,
		EcsEntity* blockingPeer=nullptr) const {
		if (!roster_) return false;
		using CharacterBodyContact::Body;
		using BodyPoint=CharacterBodyContact::Point;
		const auto padded=capsule.radius+capsule.skinWidth;
		const BodyPoint first{from.x,from.y,from.z}, last{from.x+delta.x,from.y+delta.y,from.z+delta.z};
		const BodyPoint elbow{last.x,first.y,last.z};
		const bool split=std::fabs(delta.y)>=.0001f && (delta.x*delta.x+delta.z*delta.z)>=1.e-8f;
		// Broad reject around this short step. All Cloudbreak peers in this
		// signed roster use humanoid bodies; the final check uses actual capsule.
		for (const auto peer:roster_->Actors()) {
			if (Same(actor,peer)) continue;
			const auto* pose=world.GetTransform(peer);
			if (!pose || !IsekaiCastleLadder::detail::Finite(IsekaiCastleLadder::native_detail::FromNative(pose->position)) ||
				std::fabs(pose->position.x-first.x)>2.f || std::fabs(pose->position.z-first.z)>2.f ||
				std::fabs(pose->position.y-first.y)>3.f) continue;
			float radius=0,height=0;
			if (!world.TryGetCharacterBodyCapsule(peer,radius,height)) continue;
			const BodyPoint standing{pose->position.x,pose->position.y,pose->position.z};
			const Body other{standing,standing,radius,height,peer.id};
			const auto clear=[&](BodyPoint a,BodyPoint b) { return LadderActorSegmentClear({a,b,padded,capsule.height,actor.id},other); };
			if (!clear(first,last) || (split && (!clear(first,elbow) || !clear(elbow,last)))) {
				if (blockingPeer) *blockingPeer=peer;
				return false;
			}
		}
		return true;
	}
	static EcsTraversalMotorMode Prepare(void* state, PhysicsWorld& physics, const EcsTraversalMotorFrame& frame,
		PhysicsCharacterMoveRequest& move) {
		auto& self=*static_cast<Frontline*>(state);
		const auto mount=self.Find(frame.actor);
		if (!mount) return EcsTraversalMotorMode::Inactive;
		const auto lane=mount->lane;
		const auto* world=static_cast<const EcsWorld*>(frame.worldDomain);
		const bool trace=TraceLadderBlockers();
		IsekaiCastleLadder::MotionBlockWitness witness{};
		EcsEntity peer{};
		Point rejectedMotion{};
		bool peerRejected=false;
		bool checksLanding=false;
		bool approachingCrest=false;
		const auto mode=self.motors_[lane].Prepare(physics,*self.links_[lane],self.specs_[lane],mount->ticket,ToFrame(frame),move,
			[&](IsekaiCastleLadder::Phase phase,Point feet,Point motion) {
				const bool ascend=mount->ticket.direction==IsekaiCastleLadder::Direction::Ascend;
				checksLanding=IsekaiCastleMap::IsLadderLandingPressureSample(mount->ticket.direction,phase,feet,
					self.specs_[lane].channels[mount->ticket.channel]);
				approachingCrest=checksLanding && phase==IsekaiCastleLadder::Phase::Climb;
				const bool checksFoot=ascend && !checksLanding && mount->ticket.channel<2 &&
					feet.y<=self.specs_[lane].channels[mount->ticket.channel].lowerLanding.y+.80f;
				const bool clear=world && self.ClearBattleActors(*world,frame.actor,move.desc,feet,motion,
					trace || checksLanding || checksFoot ? &peer : nullptr);
				if (!clear && world && checksFoot) self.ObserveSiblingFootBlock(*world,*mount,peer,feet);
				peerRejected=trace && !clear;
				if (peerRejected) rejectedMotion=motion;
				return clear;
			},trace ? &witness : nullptr);
		if (checksLanding && world) self.ObserveContestedLanding(*world,*mount,frame,peer,approachingCrest);
		if (trace) self.WriteLadderBlockWitness(*mount,frame,witness,move.desc.position,peerRejected,peer,world,rejectedMotion);
		switch (mode) {
		case MotorMode::Ready: return EcsTraversalMotorMode::Drive;
		case MotorMode::Detached: return EcsTraversalMotorMode::Detach;
		case MotorMode::AlreadyPrepared: return EcsTraversalMotorMode::Defer;
		default: return EcsTraversalMotorMode::Inactive;
		}
	}
	static void Complete(void* state, PhysicsWorld& physics, const EcsTraversalMotorFrame& frame,
		const PhysicsCharacterMoveRequest&, const PhysicsCharacterMoveResult& result,EcsTraversalMotorMode mode) {
		auto& self=*static_cast<Frontline*>(state);
		const auto mount=self.Find(frame.actor);
		if (!mount) return;
		const auto lane=mount->lane;
		if (mode==EcsTraversalMotorMode::Drive) {
			const bool trace=TraceLadderBlockers();
			IsekaiCastleLadder::MotionBlockWitness witness{};
			const auto status=self.motors_[lane].Complete(physics,*self.links_[lane],mount->ticket,ToFrame(frame),result,trace ? &witness : nullptr);
			if (trace) self.WriteLadderBlockWitness(*mount,frame,witness,result.position);
			const auto channel=mount->ticket.channel;
			if (status==IsekaiCastleLadder::Status::Finished && mount->ticket.direction==Direction::Ascend &&
				self.roster_ && channel<2) {
				const auto feet=self.specs_[lane].channels[channel].upperLanding;
				for (std::size_t i=0;i<kAttackerCount;++i)
					if (Same(self.roster_->Actors()[i],frame.actor) && !self.roster_->Slots()[i].player) {
						self.stairs_[i]={};
						self.lipWalks_[i]={};
						self.deckExits_[i]=IsekaiCastleMap::LadderDeckExit{lane,channel,LocalPoint({feet.x,feet.y,feet.z})};
						break;
					}
			}
		} else if (mode==EcsTraversalMotorMode::Detach) {
			self.links_[lane]->Cancel(mount->ticket);
			if (!self.links_[lane]->ConsumeDrop(mount->ticket)) return;
			const auto& drop=self.links_[lane]->Evidence();
			const auto ch=mount->ticket.channel;
			if (!self.roster_ || ch>=self.specs_[lane].channelCount || mount->ticket.direction!=Direction::Ascend ||
				drop.lastPhase!=IsekaiCastleLadder::Phase::Dismount ||
				drop.lastStop!=IsekaiCastleLadder::StopReason::CombatHitReaction) return;
			const auto local=[](Point p) { return LocalPoint({p.x,p.y,p.z}); };
			const auto& channel=self.specs_[lane].channels[ch];
			if (!IsekaiCastleMap::CanSeedLadderLipWalk(local(drop.lastFeet),local(channel.crest),local(channel.upperLanding))) return;
			for (std::size_t i=0;i<kAttackerCount;++i)
				if (Same(self.roster_->Actors()[i],frame.actor) && !self.roster_->Slots()[i].player) {
					self.lipWalks_[i]={mount->ticket,lane,self.entryContactStep_+1u,self.specs_[lane].upperOwner,false};
					break;
				}
		}
	}
	const BattleRoster* roster_=nullptr;
	const EcsWorld* attachedWorld_=nullptr;
	std::uint64_t attachedEpoch_=0;
	std::array<Link*,2> links_{};
	std::array<IsekaiCastleLadder::LinkSpec,2> specs_{};
	std::array<IsekaiCastleLadder::NativeMotor,2> motors_{};
	std::array<std::array<LadderBlockTraceState,IsekaiCastleLadder::MaxChannels>,2> ladderBlockTrace_{};
	std::array<std::array<IsekaiCastleMap::LandingBlockPressure,IsekaiCastleLadder::MaxChannels>,2> ladderLandingPressure_{};
	std::array<IsekaiCastleMap::LadderBowThreats,2> ladderLandingThreats_{};
	std::array<std::array<CrestCoverOrder,2>,2> crestCover_{};
	std::array<IsekaiCastleMap::LadderApproachTurns<kAttackerCount>,2> head_{};
	std::array<std::array<Access,2>,2> queueAccess_{};
	std::array<bool,2> wingPressure_{};
	std::array<FrontContact,kRosterSize> frontContacts_{};
	std::array<FrontContact,kAttackerCount> coverBowContacts_{};
	std::array<WallArcherLoadout,kRosterSize> wallSidearms_{};
	std::unordered_map<uint64_t,IsekaiCastleMap::WallArcherReadyCue> sidearmReady_{};
	std::unordered_map<uint64_t,isekai::character::ArrowResupplyCue> arrowResupply_{};
	double artSeconds_=0.;
	unsigned wallSidearmTraceCount_=0;
	std::array<WallSupplyRun,2> wallSupply_{};
	WallSupplyRun armoury_{};
	ArmourySupplyTrip armouryTrip_{};
	std::array<IsekaiCastleMap::WallArrowSupply,IsekaiMistbankRampart::kAccess.size()> mistbankWallSupply_{};
	std::array<std::array<MistbankBowRun,IsekaiMistbankBowSupply::kPostsPerWing>,IsekaiMistbankRampart::kAccess.size()> mistbankBowTrips_{};
	std::array<IsekaiMistbankBowSupply::ApproachLane,IsekaiMistbankRampart::kAccess.size()> mistbankBowApproaches_{};
	bool armouryEnabled_=false,cityArmoury_=false;
	std::array<WallSupplyTrip,kRosterSize> wallSupplyTrips_{};
	std::array<OuterSupplyApproach,kRosterSize> outerSupplyTrips_{};
	std::array<std::uint64_t,kRosterSize> wallSupplyRetry_{};
	std::array<std::uint64_t,kRosterSize> wallSupplyShotWitness_{};
	std::array<unsigned,2> wingGuardsAtPost_{};
	std::array<float,2> courtPressure_{};
	IsekaiCastleMap::CounterpushDecision counterpush_{};
	std::array<CounterpushOrder,IsekaiCastleMap::kCounterpushMax> counterpushFile_{};
	unsigned counterpushTraceSerial_=0;
	bool counterpushRecallTraced_=false;
	std::array<std::optional<IsekaiCastleMap::Point>,2> counterpushPressure_{};
	float counterpushClock_=0.f;
	std::array<GroundEntryContactScan,kAttackerCount> entryContacts_{};
	std::uint64_t entryContactStep_=0;
	std::array<unsigned,2> entryMelee_{};
	std::array<unsigned,2> courtGuardsAtPost_{};
	std::array<unsigned,5> entryOrders_{}; // west/east ladder, gate, breach, unavailable
	unsigned gateMouthStraightOrders_=0;
	std::array<std::optional<Approach>,kAttackerCount> marchingGround_{};
	LadderAssaultSplit ladderSplit_{};
	LadderAssaultSplit::States lastSplitStates_{};
	std::array<LadderAscentPressure,2> ascentPressure_{};
	std::array<bool,2> reinforcementLimited_{};
	float splitRefresh_=0.f;
	std::optional<ClosingWallAssignment> closingWall_;
	std::array<IsekaiCastleMap::GroundAssaultIntent,kAttackerCount> groundApronIntents_{};
	IsekaiCastleMap::LadderApronRoute apronRoute_{};
	IsekaiCastleMap::GateRamMusterRoute ramMusterRoute_{};
	IsekaiCastleMap::GateRamMusterRoute ramCrossRoute_{};
	std::array<LadderWorkStall,2> ladderWorkStalls_{};
	std::array<std::optional<Approach>,kAttackerCount> divertedLadders_{};
	std::array<IsekaiCastleMap::LadderApronIntent,kAttackerCount> ladderApronIntents_{};
	std::array<std::array<IsekaiCastleMap::LadderPeerYieldPressure,2>,2> ladderPeerYields_{};
	std::array<std::array<IsekaiCastleMap::LadderPeerYieldPressure,2>,2> ladderCrossingYields_{};
	struct CrossingWalk {
		IsekaiCastleLadder::Actor peer{};
		std::uint64_t serial=0,step=0;
		IsekaiCastleMap::Point start{},goal{};
		bool reported=false;
	};
	std::array<std::array<CrossingWalk,2>,2> ladderCrossingWalks_{};
	unsigned ladderSiblingYields_=0,ladderSiblingHolds_=0;
	struct SiblingYieldWalk {
		EcsEntity actor{};
		IsekaiCastleMap::Point start{},goal{};
		std::uint64_t lastStep=0;
		bool reported=false,contactDriven=false;
	};
	std::array<std::array<SiblingYieldWalk,2>,2> ladderSiblingWalks_{};
	unsigned ladderSiblingWalkReports_=0;
	std::array<IsekaiCastleMap::LadderApronIntent,kAttackerCount> bowApronIntents_{};
	std::array<unsigned,2> ladderApronOrderCounts_{}; // Detouring, no clear local guide
	std::array<std::optional<IsekaiCastleMap::LadderDeckExit>,kAttackerCount> deckExits_{};
	std::array<GroundedLipWalk,kAttackerCount> lipWalks_{};
	std::array<std::array<bool,2>,2> blockedUpperLadderExit_{};
	std::array<unsigned,2> deckExitCounts_{}; // Moving off landing; local combat has priority
	std::array<unsigned,2> clearedDeckExits_{}; // Grounded exits during this visit
	std::array<unsigned,3> stairFlowCounts_{}; // Ascending, descending, local combat
	std::array<unsigned,3> stairRecoveries_{}; // Replanned, delivered to another floor, lost route in this visit
	std::array<IsekaiCastleMap::CourtStairApproachProgress,kAttackerCount> stairApproachProgress_{};
	std::array<unsigned,6> stairApproachRecovery_{}; // Stall, branch, bypass order/arrival, refused branch, no different branch
	CourtApproachSample stairApproachSample_{};
	CourtApproachSample stairOriginalApproachSample_{};
	unsigned lastEntryFacts_=0;
	bool bothGroundApproachesLive_=false;
	std::array<StairOrder,kRosterSize> stairs_{};
	IsekaiCastleMap::CourtWallResponseBudget wallResponse_{};
	std::array<BowPace,kRosterSize> bowPaces_{};
	FrontPopulation population_{};
	BattleDirectorFrame director_{};
	std::array<unsigned,4> directorOrders_{}; // yield, reserve, wall melee, wall ranged
	std::array<unsigned,3> assaultBowAtPost_{};
	std::array<unsigned,2> assaultBowFocused_{};
	std::array<unsigned,2> assaultCentreFocused_{};
	CourtAscentQueue courtAscentQueue_{};
	std::array<unsigned,2> stairFrontDefenders_{};
	std::array<IsekaiCastleMap::LadderBowThreats,2> ladderBowThreats_{};
	std::array<IsekaiCastleMap::LadderBowThreats,2> ladderGroundShelterThreats_{};
	struct PlayerShelterShot { std::optional<EcsPlayerArrowReleaseSample> release; std::uint64_t serial=0; };
	std::array<PlayerShelterShot,2> playerShelterShots_{};
	std::array<IsekaiHighridgeLadderShelter::Seat,2> ladderShelters_{};
	std::array<unsigned,2> ladderBowThreatReports_{};
	bool supportDispatched_ = false;
	AttackSupportRelay attackSupportRelay_{};
	std::array<unsigned,2> bowForwardPresence_{}; // grounded court, deck
	float tacticTime_ = 0.f, contactTime_ = 0.f, quietSeconds_ = 0.f;
};
}
