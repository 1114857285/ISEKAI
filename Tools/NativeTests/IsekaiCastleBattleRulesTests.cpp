#include "../../IsekaiCastleBattleRules.h"
#include "../../IsekaiCastleApproach.h"
#include "../../IsekaiCastleAssaultFlow.h"
#include "../../IsekaiCastleClosingOrders.h"
#include "../../IsekaiCastleRecap.h"
#include "../../IsekaiCastleVisitRelease.h"
#include "../../IsekaiCastleBattleDirector.h"
#include "../../IsekaiCastleLadderApronRoute.h"
#include "../../LayeredMeleeTargetPolicy.h"
#include "../../PhysicsOwnerKeys.h"
#include "../../StationaryRangedAcquisition.h"
#include "../../IsekaiCastleCrewRelief.h"
#include "../../IsekaiCastleCrewPressure.h"
#include "../../IsekaiCastleBattleHud.h"
#include "../../IsekaiCastleAdmission.h"
#include "../../IsekaiCastleGatePublication.h"
#include "../../IsekaiCastleWorkMarch.h"
#include "../../IsekaiCastleFallenPlayer.h"
#include "../../IsekaiCastleWithdrawal.h"
#include "../../IsekaiSiegeTestMaps.h"
#include "../../IsekaiSiegeLivery.h"
#include "../../MeleeDefenseTargetLimit.h"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string_view>

namespace {
using namespace IsekaiCastleBattle;

#define REQUIRE(condition) do { if (!(condition)) { \
	std::fprintf(stderr, "castle rules:%d: %s\n", __LINE__, #condition); \
	std::exit(1); \
} } while (false)

constexpr auto kAttackRoster = BuildRoster(Side::Attackers);
constexpr auto kDefenseRoster = BuildRoster(Side::Defenders);
static_assert(kAttackRoster.size() == 240);
static_assert(kAttackRoster[0].player && !kDefenseRoster[0].player);
static_assert(kDefenseRoster[216].player && !kAttackRoster[216].player);
static_assert(kAttackRoster[12].role == Role::Assault);
static_assert(kAttackRoster[47].role == Role::EngineCrew);
static_assert(kAttackRoster[144].formation == Formation::WallWalk);
static_assert(kAttackRoster[239].zone == Zone::Courtyard);

void CheckSiegeUniforms() {
	using namespace IsekaiSiegeLivery;
	using Colour=std::array<float,4>;
	struct Palette {
		Colour tunic{.2f,.3f,.4f,1.f}, sleeve{.3f,.4f,.5f,1.f}, shield{.6f,.5f,.4f,1.f};
		Colour skin{.8f,.6f,.5f,1.f}, steel{.8f,.8f,.85f,1.f};
	};
	const Palette original;
	const auto same=[](const Palette& a,const Palette& b) {
		return a.tunic==b.tunic && a.sleeve==b.sleeve && a.shield==b.shield && a.skin==b.skin && a.steel==b.steel;
	};
	const auto luma=[](const Colour& c) { return .2126f*c[0]+.7152f*c[1]+.0722f*c[2]; };
	Palette attack,defend,attackCrew,defendCrew;
	REQUIRE(Apply(Uniform::Attacker,attack) && Apply(Uniform::Defender,defend));
	REQUIRE(Apply(Uniform::AttackerCrew,attackCrew) && Apply(Uniform::DefenderCrew,defendCrew));
	REQUIRE(attack.tunic[0]>attack.tunic[2] && defend.tunic[0]<defend.tunic[2]);
	REQUIRE(luma(attack.tunic)-luma(defend.tunic)>.15f); // separation is not hue-only in source colours
	REQUIRE(attack.tunic==attack.shield && defend.tunic==defend.shield);
	REQUIRE(attackCrew.tunic==attack.tunic && defendCrew.tunic==defend.tunic);
	REQUIRE(attackCrew.shield==attack.shield && defendCrew.shield==defend.shield);
	REQUIRE(luma(attackCrew.sleeve)>luma(attack.sleeve) && luma(defendCrew.sleeve)>luma(defend.sleeve));
	unsigned actors=0,crewMembers=0,humans=0;
	for (const auto& roster:{kAttackRoster,kDefenseRoster}) for (const auto& slot:roster) {
		const bool crew=slot.role==Role::EngineCrew;
		const auto uniform=ForSlot(slot.side,crew,slot.player,true);
		Palette styled=original;
		REQUIRE(ForSlot(slot.side,crew,slot.player,false)==Uniform::None);
		if (slot.player) {
			REQUIRE(uniform==Uniform::None && !Apply(uniform,styled) && same(styled,original));
			++humans;
			continue;
		}
		REQUIRE(Apply(uniform,styled));
		REQUIRE(same(styled,slot.side==Side::Attackers ? (crew ? attackCrew : attack) : (crew ? defendCrew : defend)));
		REQUIRE(styled.skin==original.skin && styled.steel==original.steel);
		++actors;
		crewMembers+=crew;
	}
	REQUIRE(actors==478u && humans==2u && crewMembers>0u);
	Palette unrecognized=original;
	REQUIRE(ForSlot(static_cast<Side>(255),true,false,true)==Uniform::None);
	REQUIRE(!Apply(static_cast<Uniform>(255),unrecognized) && same(unrecognized,original));
	std::printf("Real-scale siege livery: %u NPC slots including %u crew, %u player slots preserved (pure).\n",actors,crewMembers,humans);
}

void CheckOpeningCannotLeakACandidateStep() {
	using Result=GateOpeningResult;
	GatePublication publication;
	unsigned submits=0, probes=0;
	bool closedInWorld=true;
	const auto publish=[&] { ++submits; closedInWorld=publication.ClosedSlab(); };
	const auto clear=[&] {
		++probes;
		REQUIRE(!closedInWorld && !publication.Open() && !publication.Failed());
		return true;
	};
	for (const auto progress : {-1.f,0.f,.20f,.60f,.99f,1.01f,std::numeric_limits<float>::infinity(),
		std::numeric_limits<float>::quiet_NaN()}) {
		REQUIRE(publication.TryOpen(progress,true,true,publish,clear)==Result::NoChange);
		REQUIRE(publication.ClosedSlab() && closedInWorld && !publication.Open());
	}
	REQUIRE(publication.TryOpen(1.f,false,true,publish,clear)==Result::NoChange);
	REQUIRE(publication.TryOpen(1.f,true,false,publish,clear)==Result::NoChange);
	REQUIRE(!submits && !probes);
	REQUIRE(publication.TryOpen(1.f,true,true,publish,clear)==Result::Opened);
	REQUIRE(!publication.ClosedSlab() && !closedInWorld && publication.Open());
	REQUIRE(publication.TryOpen(1.f,true,true,publish,clear)==Result::NoChange);
	REQUIRE(submits==1 && probes==1);

	publication={}; // ordinary same-side / opposite-side new visit
	closedInWorld=true;
	submits=probes=0;
	REQUIRE(publication.ClosedSlab() && !publication.Open() && !publication.Failed());
	unsigned nestedPublishes=0;
	const auto blocked=[&] {
		++probes;
		REQUIRE(!closedInWorld && !publication.Open());
		const auto forbidden=[&] { ++nestedPublishes; };
		REQUIRE(publication.TryOpen(1.f,true,true,forbidden,clear)==Result::NoChange);
		return false;
	};
	REQUIRE(publication.TryOpen(1.f,true,true,publish,blocked)==Result::Blocked);
	REQUIRE(!nestedPublishes && submits==2 && probes==1 && closedInWorld && publication.ClosedSlab());
	REQUIRE(publication.Failed() && !publication.Open());
	REQUIRE(StructureStatus(true,publication.Open(),publication.Failed(),true)==RouteStatus::Blocked);
	REQUIRE(publication.TryOpen(1.f,true,true,publish,clear)==Result::NoChange);
	REQUIRE(submits==2 && probes==1 && closedInWorld);

	// Native ownership stays blocked if the former hit was a wall, the
	// live device was only disabled, or its solid has not yet retired.
	REQUIRE(!GateBlockerRetired(false,false,false,true));
	REQUIRE(!GateBlockerRetired(true,true,true,true));
	REQUIRE(!GateBlockerRetired(true,true,false,false));
	REQUIRE(GateBlockerRetired(true,false,false,false)); // stale generation, not a replacement body
	const auto retired=GateBlockerRetired(true,true,false,true);
	REQUIRE(retired);
	REQUIRE(publication.TryOpen(1.f,true,false,publish,clear,retired)==Result::NoChange);
	REQUIRE(publication.TryOpen(.9f,true,true,publish,clear,retired)==Result::NoChange);
	REQUIRE(publication.TryOpen(1.f,false,true,publish,clear,retired)==Result::NoChange);
	REQUIRE(submits==2 && probes==1 && closedInWorld && publication.Failed());
	REQUIRE(publication.TryOpen(1.f,true,true,publish,blocked,retired)==Result::Blocked);
	REQUIRE(!nestedPublishes && submits==4 && probes==2 && closedInWorld && publication.Failed());
	REQUIRE(publication.TryOpen(1.f,true,true,publish,clear)==Result::NoChange); // second failure has no reusable witness
	REQUIRE(publication.TryOpen(1.f,true,true,publish,clear,retired)==Result::Opened);
	REQUIRE(submits==5 && probes==3 && !closedInWorld && publication.Open());
	REQUIRE(publication.TryOpen(1.f,true,true,publish,clear,retired)==Result::NoChange);
}

void CheckGateRechecksAfterWholeLiveWorkHullLeaves() {
	using namespace IsekaiCastleMap;
	using Result=GateOpeningResult;
	const auto hull=[](Point pose,float pitch=0.f) { return MarchHull(pose,pitch,kGateRam.offset,kGateRam.half); };
	const auto docked=hull(kGateRam.origin);
	const auto blocked=hull({kGateApproachLanes.back(),kGateRam.origin.y,kGateRam.origin.z});
	const auto partlyMoved=hull({kGateApproachLanes.back()+.30f,kGateRam.origin.y,kGateRam.origin.z},.10f);
	const bool wasInSweep=ClassifyGateWorkPassage(blocked)==WorkSweepOccupancy::InSweep;
	REQUIRE(wasInSweep);
	REQUIRE(!WorkLeftPassageSweeps(wasInSweep,ClassifyGateWorkPassage(partlyMoved)));
	REQUIRE(!WorkLeftPassageSweeps(false,ClassifyGateWorkPassage(docked)));
	REQUIRE(!WorkLeftPassageSweeps(wasInSweep,ClassifyGateWorkPassage({})));
	const float actualLaneEdge=kGateX+kGateMouthProbeOffsets.back()+
		(IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kGateApproachSkin);
	const Bounds touching{{actualLaneEdge,kCourtY,0.f},{actualLaneEdge+.1f,kCourtY+1.f,.1f}};
	REQUIRE(ClassifyGateWorkPassage(touching)==WorkSweepOccupancy::InSweep);
	REQUIRE(!GateBlockerRetired(true,true,true,false)); // the same live work still exists
	const bool mayRecheck=WorkLeftPassageSweeps(wasInSweep,ClassifyGateWorkPassage(docked));
	REQUIRE(mayRecheck);

	using Map=IsekaiSiegeTestMaps::Map;
	REQUIRE(!SupportsPassageWorkRecovery(static_cast<Map>(255)));
	for (const auto map:IsekaiSiegeTestMaps::kMenuMaps) {
		const bool canTrack=SupportsPassageWorkRecovery(map);
		REQUIRE(canTrack==(map==Map::Castle || map==Map::City));
		if (canTrack) {
			// Read the actual two authored terrain profiles. This retry shares
			// the signed mouth and full approach, not merely a UI map label.
			for(const auto x:kGateApproachLanes) for(unsigned i=0;i<=16;++i) {
				const auto z=Blend(kGateMergeZ,kGateCourtExitZ,static_cast<float>(i)/16.f);
				REQUIRE(std::fabs(IsekaiSiegeTestMaps::TriangleHeight(map,x,z)-kCourtY)<=.025f);
			}
		}
		for(bool recordedFixture:{false,true}) for(bool nativeClear:{false,true}) {
			GatePublication gate;
			unsigned publishes=0,checks=0;
			const auto publish=[&] { ++publishes; };
			const auto check=[&] { ++checks; return nativeClear; };
			REQUIRE(gate.TryOpen(1.f,true,true,publish,[] { return false; })==Result::Blocked);
			REQUIRE(gate.TryOpen(1.f,true,true,publish,check,false)==Result::NoChange);
			REQUIRE(publishes==2 && !checks);
			// No tracked first-hit fixture (wall, unknown, foreign owner) and the
			// original drill cannot promote even potentially clear probe output.
			const bool eligible=canTrack && recordedFixture;
			REQUIRE(gate.TryOpen(1.f,true,true,publish,check,eligible && mayRecheck)==
				(!eligible ? Result::NoChange : (nativeClear ? Result::Opened : Result::Blocked)));
			REQUIRE(checks==(eligible ? 1u : 0u) && publishes==(!eligible ? 2u : (nativeClear ? 3u : 4u)));
			REQUIRE(gate.ClosedSlab()==!(eligible && nativeClear));
			REQUIRE(gate.TryOpen(1.f,true,true,publish,check,false)==Result::NoChange);
		}
	}
}

void CheckAdmissionGateAndSurface() {
	REQUIRE(FirstWorksGate(false,true,true,true) == AdmissionStage::NativeQueries);
	REQUIRE(FirstWorksGate(true,false,false,false) == AdmissionStage::ClosedGate);
	REQUIRE(FirstWorksGate(true,true,false,false) == AdmissionStage::WestLadder);
	REQUIRE(FirstWorksGate(true,true,false,true) == AdmissionStage::WestLadder);
	REQUIRE(FirstWorksGate(true,true,true,false) == AdmissionStage::EastLadder);
	REQUIRE(FirstWorksGate(true,true,true,true) == AdmissionStage::Ready);
	REQUIRE(!IsCurrentAdmissionProbe(0,0));
	REQUIRE(!IsCurrentAdmissionProbe(32,0));
	REQUIRE(!IsCurrentAdmissionProbe(32,31));
	REQUIRE(!IsCurrentAdmissionProbe(32,33));
	REQUIRE(IsCurrentAdmissionProbe(32,32));
	int calls=0;
	const auto run=[&](bool query,bool gate,bool west,bool east) {
		calls=0;
		return ProbeAdmissionWorksInOrder(query,
			[&] { calls=calls*10+1; return gate; },
			[&] { calls=calls*10+2; return west; },
			[&] { calls=calls*10+3; return east; });
	};
	REQUIRE(run(false,true,true,true)==AdmissionStage::NativeQueries && calls==0);
	REQUIRE(run(true,false,true,true)==AdmissionStage::ClosedGate && calls==1);
	REQUIRE(run(true,true,true,false)==AdmissionStage::EastLadder && calls==123);
	// A later retry must read the previously clear west site, rather than
	// jumping back into the previous east failure.
	REQUIRE(run(true,true,false,true)==AdmissionStage::WestLadder && calls==12);
	REQUIRE(run(true,true,true,true)==AdmissionStage::Ready && calls==123);
	const EntityRef returningPlayer{28,2};
	using SiegeMap=IsekaiSiegeTestMaps::Map;
	AdmissionReturnNotice returned{103,9,returningPlayer,14,SiegeMap::Castle,Side::Defenders,
		AdmissionReturnKind::Blocked,AdmissionStage::Formation};
	REQUIRE(returned.IsVisibleAt(9,returningPlayer,14));
	REQUIRE(!returned.IsVisibleAt(9,{28,3},14));
	REQUIRE(!returned.IsVisibleAt(9,returningPlayer,15));
	REQUIRE(!returned.IsVisibleAt(10,returningPlayer,14));
	REQUIRE(!returned.IsVisibleAt(9,{},14));
	returned.map.reset();
	REQUIRE(!returned.IsVisibleAt(9,returningPlayer,14));
	returned.map=static_cast<SiegeMap>(99);
	REQUIRE(!returned.IsVisibleAt(9,returningPlayer,14));
	returned.map=SiegeMap::Castle;
	returned.stage=AdmissionStage::Ready;
	REQUIRE(!returned.IsVisibleAt(9,returningPlayer,14));
	returned.kind=AdmissionReturnKind::Cancelled;
	REQUIRE(returned.IsVisibleAt(9,returningPlayer,14));
	returned={};
	REQUIRE(!returned.IsVisibleAt(9,returningPlayer,14));
	struct EarlyIssueCase { AdmissionEntryIssue issue; const char* logKey; };
	constexpr EarlyIssueCase earlyIssues[]{
		{AdmissionEntryIssue::HostUnavailable,"stale_entry_or_host_unavailable"},
		{AdmissionEntryIssue::StaleArenaMarker,"stale_arena_marker"},
		{AdmissionEntryIssue::RematchOrigin,"rematch_origin_not_rebound"},
		{AdmissionEntryIssue::RematchQueue,"rematch_entrance_unavailable"},
		{AdmissionEntryIssue::TravelRevision,"player_movement_visit_exhausted"},
		{AdmissionEntryIssue::Terrain,"terrain_load"},
		{AdmissionEntryIssue::GatehouseArt,"gatehouse_asset_load"},
		{AdmissionEntryIssue::RoomShellArt,"room_shell_asset_load"},
		{AdmissionEntryIssue::SiegeArt,"siege_asset_load"},
		{AdmissionEntryIssue::InteriorArt,"interior_asset_load"},
		{AdmissionEntryIssue::GameplayScope,"gameplay_scope_already_owned"},
		{AdmissionEntryIssue::BattlefieldMount,"battlefield_mount"},
		{AdmissionEntryIssue::SiegeFixtures,"siege_fixtures"},
		{AdmissionEntryIssue::MasonryFixture,"masonry_fixture"},
		{AdmissionEntryIssue::PlayerChanged,"player_movement_visit_changed_during_mount"},
	};
	for (const auto& item:earlyIssues) for (const auto requested:{Side::Attackers,Side::Defenders}) {
		const auto* key=AdmissionEntryIssueKey(item.issue);
		REQUIRE(key && std::string_view(key)==item.logKey);
		AdmissionReturnNotice early{104,9,returningPlayer,14,SiegeMap::Castle,requested,AdmissionReturnKind::BeforeDeployment,
			AdmissionStage::Waiting,item.issue};
		REQUIRE(early.IsVisibleAt(9,returningPlayer,14) && early.side==requested && early.map==SiegeMap::Castle);
		REQUIRE(!early.IsVisibleAt(9,{returningPlayer.id,returningPlayer.generation+1},14));
		REQUIRE(!early.IsVisibleAt(9,returningPlayer,15));
		REQUIRE(!early.IsVisibleAt(10,returningPlayer,14));
		early.stage=AdmissionStage::ClosedGate; // don't treat an asset failure as a measured gate
		REQUIRE(!early.IsVisibleAt(9,returningPlayer,14));
		early.kind=AdmissionReturnKind::Blocked;
		REQUIRE(!early.IsVisibleAt(9,returningPlayer,14));
	}
	AdmissionReturnNotice invalidEarly{103,9,returningPlayer,14,SiegeMap::Original,Side::Defenders,
		AdmissionReturnKind::BeforeDeployment};
	REQUIRE(!invalidEarly.IsVisibleAt(9,returningPlayer,14));
	invalidEarly.issue=static_cast<AdmissionEntryIssue>(255);
	REQUIRE(!invalidEarly.IsVisibleAt(9,returningPlayer,14));
	invalidEarly.issue=AdmissionEntryIssue::RematchQueue;
	REQUIRE(invalidEarly.IsVisibleAt(9,returningPlayer,14));
	invalidEarly.visit=0;
	REQUIRE(!invalidEarly.IsVisibleAt(9,returningPlayer,14));
	AdmissionReturnNotice cancelledRematch{105,9,returningPlayer,14,SiegeMap::Castle,Side::Attackers,
		AdmissionReturnKind::RematchCancelled};
	REQUIRE(cancelledRematch.IsVisibleAt(9,returningPlayer,14));
	REQUIRE(!cancelledRematch.IsVisibleAt(9,{28,3},14) && !cancelledRematch.IsVisibleAt(10,returningPlayer,14));
	cancelledRematch.stage=AdmissionStage::ClosedGate;
	REQUIRE(!cancelledRematch.IsVisibleAt(9,returningPlayer,14));
	cancelledRematch.stage=AdmissionStage::Waiting;
	cancelledRematch.issue=AdmissionEntryIssue::RematchOrigin;
	REQUIRE(!cancelledRematch.IsVisibleAt(9,returningPlayer,14));
	// Failure publishing keeps the captured map after the visit is released,
	// even if there was no startup preference and the selector fell to Original.
	constexpr auto chooseChinese=[](const char* zh,const char*,const char*) { return zh; };
	constexpr auto chooseEnglish=[](const char*,const char* en,const char*) { return en; };
	constexpr auto chooseJapanese=[](const char*,const char*,const char* ja) { return ja; };
	const auto unboundPreference=IsekaiSiegeTestMaps::Parse(L"");
	REQUIRE(unboundPreference==SiegeMap::Original && cancelledRematch.map==SiegeMap::Castle);
	REQUIRE(AdmissionFailureMessage(*cancelledRematch.map,"the arena entrance is unavailable",chooseEnglish)==
		"Highridge Castle did not deploy: the arena entrance is unavailable");
	REQUIRE(AdmissionFailureMessage(unboundPreference,"the arena entrance is unavailable",chooseEnglish)==
		"Cloudbreak Castle did not deploy: the arena entrance is unavailable");
	REQUIRE(AdmissionHistoryPrefix(*cancelledRematch.map,Side::Defenders,chooseChinese)=="上次 高岭堡 · 守方：");
	REQUIRE(AdmissionHistoryPrefix(*cancelledRematch.map,Side::Attackers,chooseJapanese)=="前回：高嶺砦・攻撃：");
	for (const auto& roster : {kAttackRoster,kDefenseRoster}) {
		unsigned deckCount = 0, terrainCount = 0;
		for (const Slot& slot : roster) {
			// A coincident generic Ground proxy is neither expected surface.
			REQUIRE(!MatchesDeploymentSurface(slot,false,false));
			REQUIRE(!MatchesDeploymentSurface(slot,true,true));
			if (slot.side == Side::Defenders && slot.zone != Zone::Courtyard) {
				REQUIRE(MatchesDeploymentSurface(slot,false,true));
				REQUIRE(!MatchesDeploymentSurface(slot,true,false));
				++deckCount;
			} else {
				REQUIRE(MatchesDeploymentSurface(slot,true,false));
				REQUIRE(!MatchesDeploymentSurface(slot,false,true));
				++terrainCount;
			}
		}
		REQUIRE(deckCount == 72 && terrainCount == 168);
	}
}

void CheckTravelDoesNotReplayCampaignOrArenaMotion() {
	constexpr auto max=(std::numeric_limits<std::uint64_t>::max)();
	using Issue=AdmissionEntryIssue;
	REQUIRE(InspectSourceDeployment(0u,0u,true)==Issue::None);
	REQUIRE(InspectSourceDeployment(314u,314u,true)==Issue::None);
	REQUIRE(InspectSourceDeployment(314u,314u,false)==Issue::SourceDeploymentChanged);
	REQUIRE(InspectSourceDeployment(314u,315u,true)==Issue::SourceDeploymentChanged);
	REQUIRE(InspectSourceDeployment(314u,316u,true)==Issue::SourceDeploymentChanged); // same actor, redeployed
	REQUIRE(InspectSourceDeployment(std::nullopt,0u,true)==Issue::SourceDeploymentChanged);
	REQUIRE(InspectSourceDeployment(316u,316u,true)==Issue::None); // player can now confirm again
	REQUIRE(InspectSourceDeployment(max-2,max-2,true)==Issue::None);
	REQUIRE(InspectSourceDeployment(max-1,max-1,true)==Issue::TravelRevision);
	REQUIRE(InspectSourceDeployment(max-2,max-1,true)==Issue::SourceDeploymentChanged);
	REQUIRE(std::string_view(AdmissionEntryIssueKey(Issue::SourceDeploymentChanged))=="player_movement_visit_changed_during_preparation");
	REQUIRE(CanBeginTravel(0) && CanBeginTravel(max-2));
	REQUIRE(!CanBeginTravel(max-1) && !CanBeginTravel(max));
	REQUIRE(NextTravelRevision(max)==max && ReturnTravelRevision(max-2,max)==max);
	REQUIRE(ReturnTravelRevision(21,21)==23); // Never restore a stale saved revision.
	REQUIRE(ReturnTravelRevision(21,30)==31); // Do not rewind a newer deployment.
	std::uint64_t campaign=0;
	for (unsigned rematch=0;rematch<200;++rematch) {
		const auto entry=NextTravelRevision(campaign);
		const auto next=ReturnTravelRevision(campaign,entry);
		REQUIRE(entry>campaign && next>entry);
		campaign=next;
	}
	struct ActionFixture {
		int current=0,queued=0,equippedWeaponSlot=1;
		std::array<int,2> combatArtSlots{};
		std::array<float,2> combatArtCooldownRemaining{};
		float rangedCooldownRemaining=0.f,moveLockRemaining=0.f;
		unsigned actionSerial=0;
		bool shieldGuardRequested=false,projectileReleased=false;
	};
	ActionFixture saved{};
	saved.current=4; saved.queued=8; saved.moveLockRemaining=.6f;
	saved.projectileReleased=saved.shieldGuardRequested=true;
	saved.equippedWeaponSlot=2; saved.combatArtSlots={2,3};
	saved.combatArtCooldownRemaining={.5f,3.f}; saved.rangedCooldownRemaining=1.4f;
	saved.actionSerial=41;
	const auto restored=ReturnCampaignActions(saved);
	REQUIRE(restored.current==0 && restored.queued==0 && restored.moveLockRemaining==0.f);
	REQUIRE(!restored.shieldGuardRequested && !restored.projectileReleased);
	REQUIRE(restored.equippedWeaponSlot==2 && restored.actionSerial==41);
	REQUIRE(restored.combatArtSlots==saved.combatArtSlots);
	REQUIRE(restored.combatArtCooldownRemaining==saved.combatArtCooldownRemaining && restored.rangedCooldownRemaining==1.4f);
}

void CheckArenaRematchRebindsTheStrategicProjection() {
	constexpr std::uint32_t arena=14;
	const EntityRef original{83,1}, rebound{83,2}, another{84,1};
	constexpr auto first=EntryRoute::ArenaMenu;
	constexpr auto rematch=EntryRoute::RecapRematch;
	REQUIRE(IsArenaReturnNode(arena,arena,true,true));
	REQUIRE(IsCurrentArenaProjection(first,original,original,true));
	REQUIRE(!IsCurrentArenaProjection(first,{},original,true)); // missing original witness can't become rematch
	REQUIRE(!IsCurrentArenaProjection(EntryRoute::None,original,original,true));
	// The strategic projection is normally absent inside the small castle;
	// the recap keeps the stable origin but cannot start from an absent node.
	REQUIRE(IsArenaReturnNode(arena,arena,true,true) && !IsCurrentArenaProjection(rematch,{},{},false));
	REQUIRE(!IsCurrentArenaProjection(rematch,{},rebound,false));
	REQUIRE(!IsCurrentArenaProjection(first,original,rebound,true));
	REQUIRE(!IsCurrentArenaProjection(first,original,another,true));
	REQUIRE(IsCurrentArenaProjection(rematch,{},rebound,true));
	REQUIRE(!IsCurrentArenaProjection(rematch,original,rebound,true));
	REQUIRE(!IsCurrentArenaProjection(rematch,{0,7},rebound,true));
	using Binding=ArenaProjectionBinding;
	REQUIRE(DecideArenaProjectionBinding(first,original,original,true,-1.)==Binding::Proceed);
	REQUIRE(DecideArenaProjectionBinding(first,original,rebound,true,.1)==Binding::Reject);
	REQUIRE(DecideArenaProjectionBinding(first,original,{},false,.1)==Binding::Reject);
	REQUIRE(DecideArenaProjectionBinding(first,{},rebound,true,.1)==Binding::Reject);
	REQUIRE(DecideArenaProjectionBinding(rematch,original,{},false,.1)==Binding::Reject);
	REQUIRE(DecideArenaProjectionBinding(EntryRoute::None,{},{},false,.1)==Binding::Reject);
	REQUIRE(DecideArenaProjectionBinding(rematch,{},{},false,0.)==Binding::WaitForReturn);
	REQUIRE(DecideArenaProjectionBinding(rematch,{},original,false,.25)==Binding::WaitForReturn);
	REQUIRE(DecideArenaProjectionBinding(rematch,{},rebound,true,.25)==Binding::Proceed);
	REQUIRE(DecideArenaProjectionBinding(rematch,{},rebound,true,.999)==Binding::Proceed);
	REQUIRE(DecideArenaProjectionBinding(rematch,{},rebound,true,kRematchProjectionWaitSeconds)==Binding::Reject);
	REQUIRE(DecideArenaProjectionBinding(rematch,{},{},false,kRematchProjectionWaitSeconds)==Binding::Reject);
	REQUIRE(DecideArenaProjectionBinding(rematch,{},rebound,true,-1.)==Binding::Reject);
	REQUIRE(DecideArenaProjectionBinding(rematch,{},{},false,(std::numeric_limits<double>::quiet_NaN)())==Binding::Reject);
	REQUIRE(DecideArenaProjectionBinding(rematch,{},{},false,(std::numeric_limits<double>::infinity)())==Binding::Reject);
	REQUIRE(!IsArenaReturnNode(arena,arena+1,true,true));
	REQUIRE(!IsArenaReturnNode(arena,arena,false,true));
	REQUIRE(!IsArenaReturnNode(arena,arena,true,false));
	REQUIRE(!IsArenaReturnNode(0,0,true,true));
	REQUIRE(MatchesEntryPlayer(original,original,19,19));
	REQUIRE(!MatchesEntryPlayer(original,rebound,19,19));
	REQUIRE(!MatchesEntryPlayer(original,another,19,19));
	REQUIRE(!MatchesEntryPlayer(original,original,19,20));
	REQUIRE(!MatchesEntryPlayer({},{},19,19));
	for (bool otherPanel : {false,true}) {
		REQUIRE(OwnsBattleTransitionInput(rematch,false,false,otherPanel));
		REQUIRE(OwnsBattleTransitionInput(first,false,false,otherPanel));
		REQUIRE(!OwnsBattleTransitionInput(EntryRoute::None,false,false,otherPanel));
		REQUIRE(OwnsBattleTransitionInput(EntryRoute::None,true,false,otherPanel)==!otherPanel);
		REQUIRE(OwnsBattleTransitionInput(EntryRoute::None,false,true,otherPanel));
	}
}

constexpr bool ClosingOrdersKeepRealRoutes() {
	const FrontPopulation opening{144,96,144,107,0,0,24,72};
	if (SelectClosingOrders(opening,60.f).marchSupport) return false;
	const FrontPopulation bowsAndCrew{10,15,10,0,0,0,15,0};
	if (!SelectClosingOrders(bowsAndCrew,0.f).marchSupport ||
		SelectClosingOrders(bowsAndCrew,60.f).sendDeckToCourt) return false;
	if (SelectOpenApproach(kAttackRoster[0],{})) return false;
	if (SelectOpenApproach(kAttackRoster[0],{{true,false},false,false}) != Approach::WestLadder ||
		SelectOpenApproach(kAttackRoster[50],{{true,false},true,true}) != Approach::Rubble) return false;
	const FrontPopulation isolatedCourt{5,23,0,2,5,0,0,23};
	if (!SelectClosingOrders(isolatedCourt,0.f).sendDeckToCourt ||
		SelectClosingOrders(isolatedCourt,0.f).marchSupport) return false;
	const FrontPopulation isolatedDeck{3,6,0,0,0,3,6,0};
	if (!SelectClosingOrders(isolatedDeck,0.f).sendReserveOntoWall ||
		SelectClosingOrders(isolatedDeck,0.f).sendDeckToCourt) return false;
	// A rider who hasn't transferred to real support is still alive, but
	// neither wall nor court is fully isolated while they are in transit.
	const FrontPopulation courtAndRider{5,23,0,0,4,0,0,23,1,0};
	const FrontPopulation wallAndRider{3,6,0,0,0,2,6,0,1,0};
	const FrontPopulation wallAndDefenderRider{3,6,0,0,0,3,5,0,0,1};
	if (SelectClosingOrders(courtAndRider,60.f).sendDeckToCourt ||
		SelectClosingOrders(wallAndRider,60.f).sendReserveOntoWall ||
		SelectClosingOrders(wallAndDefenderRider,60.f).sendReserveOntoWall) return false;
	const FrontPopulation defeated{0,6,0,0,0,0,6,0};
	const auto closed=SelectClosingOrders(defeated,60.f);
	return !closed.marchSupport && !closed.sendDeckToCourt && !closed.sendReserveOntoWall;
}
static_assert(ClosingOrdersKeepRealRoutes());

void CheckAttackSupportRelay() {
	FrontPopulation f{47,50,34,3,10,2,0,50};
	AttackSupportRelay relay;
	relay.Observe(f,false,60.f);
	REQUIRE(!relay.Probe() && !relay.Commit() && relay.Seconds()==0.f);
	for (int i=0;i<13;++i) { --f.attackers; --f.outsideAttackers; relay.Observe(f,true,1.f); }
	REQUIRE(!relay.Probe());
	relay.Observe(f,true,1.f);
	REQUIRE(relay.Probe() && !relay.Commit());
	--f.defenders; --f.wallDefenders;
	relay.Observe(f,true,1.f);
	REQUIRE(relay.Probe() && !relay.Commit() && relay.Seconds()==0.f);
	f.wallAttackers=4;
	relay.Observe(f,true,33.f);
	REQUIRE(relay.Seconds()==0.f && !relay.Commit());
	f.wallAttackers=1;
	f.outsideAttackers=20;
	f.courtAttackers=1;
	relay.Observe(f,true,31.f);
	REQUIRE(!relay.Commit());
	relay.Observe(f,true,1.f);
	REQUIRE(relay.Commit());
	relay={};
	f.attackers=49;
	relay.Observe(f,true,60.f);
	REQUIRE(!relay.Probe());
	f.attackers=30; ++f.courtDefenders; --f.wallDefenders;
	relay.Observe(f,true,60.f);
	REQUIRE(!relay.Probe());
}

void CheckRouteBoardAndUseOwnership() {
	const UseFacts blockedMouth{false,true,false,false,false,false,false};
	REQUIRE(ResolveUseFocus(blockedMouth)==UseFocus::WaitAtMouth);
	REQUIRE(!CanWithdrawAt(ResolveUseFocus(blockedMouth),false,true,true));
	bool armed=UpdateWithdrawArmed(true,true,ResolveUseFocus(blockedMouth),false);
	REQUIRE(!armed);
	armed=UpdateWithdrawArmed(armed,true,UseFocus::Clear,false);
	REQUIRE(!armed && !CanWithdrawAt(UseFocus::Clear,false,true,armed));
	armed=UpdateWithdrawArmed(armed,false,UseFocus::Clear,false);
	REQUIRE(CanWithdrawAt(UseFocus::Clear,false,true,armed));
	REQUIRE(!UpdateWithdrawArmed(armed,true,UseFocus::Clear,true));
	REQUIRE(!CanWithdrawAt(UseFocus::Climbing,false,true,armed));
	REQUIRE(!CanWithdrawAt(UseFocus::StationUnavailable,false,true,armed));
	REQUIRE(!CanWithdrawAt(UseFocus::WaitForCrew,false,true,armed));
	REQUIRE(!CanWithdrawAt(UseFocus::Clear,false,false,armed));
	const UseFacts both{false,true,true,true,true,true,true};
	const UseFacts onlyStation{false,false,false,false,false,true,true};
	REQUIRE(ResolveUseFocus(both)==UseFocus::Mount);
	REQUIRE(ResolveUseFocus(onlyStation)==UseFocus::Operate);
	// The destroyed link no longer owns a seat, but landing still owns E.
	auto falling=both;
	falling.awaitingLanding=true;
	REQUIRE(ResolveUseFocus(falling)==UseFocus::AwaitLanding);
	REQUIRE(!CanWithdrawAt(ResolveUseFocus(falling),false,true,true));
	armed=UpdateWithdrawArmed(true,true,ResolveUseFocus(falling),false);
	REQUIRE(!armed && !UpdateWithdrawArmed(armed,true,UseFocus::Clear,false));
	REQUIRE(!CanWithdrawAt(UseFocus::Clear,false,true,armed));
	armed=UpdateWithdrawArmed(armed,false,UseFocus::Clear,false);
	REQUIRE(CanWithdrawAt(UseFocus::Clear,false,true,armed));

	REQUIRE(StructureStatus(true,false,false,true)==RouteStatus::Working);
	REQUIRE(StructureStatus(true,false,true,true)==RouteStatus::Blocked);
	REQUIRE(StructureStatus(true,true,false,false)==RouteStatus::Open);
	REQUIRE(StructureStatus(false,false,false,false)==RouteStatus::Unknown);
	REQUIRE(LadderStatus(true,true,false,true,false,false)==RouteStatus::Busy);
	REQUIRE(LadderStatus(true,true,true,true,false,false)==RouteStatus::Open);
	REQUIRE(LadderStatus(true,false,false,true,true,false)==RouteStatus::NeedsCrew);
	REQUIRE(LadderStatus(true,false,false,true,false,true)==RouteStatus::Blocked);
	REQUIRE(LadderStatus(false,false,false,true,true,false)==RouteStatus::Lost);
	RouteBoard sealed{RouteStatus::Sealed,RouteStatus::Blocked,RouteStatus::Lost,RouteStatus::Lost};
	REQUIRE(NoEntryCanOpen(sealed,{}));
	REQUIRE(!NoEntryCanOpen(sealed,{true,true,false,false,false}));
	REQUIRE(!NoEntryCanOpen(sealed,{false,true,false,true,false}));
	REQUIRE(!NoEntryCanOpen(sealed,{false,true,false,false,true}));
	REQUIRE(NoEntryCanOpen(sealed,{false,false,true,true,true})); // ammunition can't repair the failed west opening
	const RouteBoard blocked{RouteStatus::Blocked,RouteStatus::Blocked,RouteStatus::Lost,RouteStatus::Lost};
	REQUIRE(NoEntryCanOpen(blocked,{true,true,true,true,true}));
	const RouteBoard westOnly{RouteStatus::Blocked,RouteStatus::Sealed,RouteStatus::Lost,RouteStatus::Lost};
	REQUIRE(!NoEntryCanOpen(westOnly,{false,false,true,true,false}));
	REQUIRE(NoEntryCanOpen(westOnly,{true,true,false,false,false}));
	for (unsigned mask=0;mask<16;++mask) {
		const bool realFlight=CountsAsOpeningFlight((mask&1u)!=0,(mask&2u)!=0,(mask&4u)!=0,(mask&8u)!=0);
		REQUIRE(realFlight==(mask==15));
		REQUIRE(NoEntryCanOpen(westOnly,{false,false,true,false,realFlight})==(mask!=15));
	}
	auto stillOpening=sealed;
	stillOpening[0]=RouteStatus::Working;
	REQUIRE(!NoEntryCanOpen(stillOpening,{}));
	for (const auto status : {RouteStatus::Busy,RouteStatus::Unknown,RouteStatus::NeedsCrew,RouteStatus::Open}) {
		auto pending=sealed;
		pending.back()=status;
		REQUIRE(!NoEntryCanOpen(pending,{}));
	}
}

void CheckCrewReliefScope() {
	for (const auto& roster : {kAttackRoster,kDefenseRoster}) {
		for (const auto side : {Side::Attackers,Side::Defenders}) {
			for (const auto zone : kApproachZones) {
				unsigned qualified=0;
				for (const auto& slot : roster) if (IsLocalRelief(slot,side,zone)) {
					REQUIRE(!slot.player && slot.side==side && slot.zone==zone && slot.role==Role::EngineCrew);
					++qualified;
				}
				REQUIRE(qualified==4);
			}
		}
	}
	Slot playerCrew{Side::Attackers,Role::EngineCrew,Zone::Gate,Formation::EngineDetail,0,0,true};
	REQUIRE(!IsLocalRelief(playerCrew,Side::Attackers,Zone::Gate));
	playerCrew.player=false;
	REQUIRE(IsLocalRelief(playerCrew,Side::Attackers,Zone::Gate));
	REQUIRE(!IsLocalRelief(playerCrew,Side::Attackers,Zone::West));
	REQUIRE(!IsLocalRelief(playerCrew,Side::Defenders,Zone::Gate));
	REQUIRE(ReliefDistanceSq(3,.80f,4)==25.f);
	REQUIRE(ReliefDistanceSq(0,0,32)==1024.f);
	REQUIRE(!std::isfinite(ReliefDistanceSq(0,.81f,0)));
	REQUIRE(!std::isfinite(ReliefDistanceSq(0,6.0f,0))); // Deck and court are distinct.
	REQUIRE(!std::isfinite(ReliefDistanceSq(0,0,32.01f)));
	REQUIRE(!std::isfinite(ReliefDistanceSq((std::numeric_limits<float>::quiet_NaN)(),0,0)));
}

static void CheckEngineeringCapacityAfterCrewLoss() {
	using namespace IsekaiCastleBattle;
	const RouteBoard sealed{RouteStatus::Sealed,RouteStatus::Sealed,RouteStatus::Lost,RouteStatus::Lost};
	const auto noEntry=[&](AttackWorkCapacity work,bool signedStoneInFlight=false) {
		EntryOpeningFacts opening{};
		opening.liveGate=opening.liveWestWall=true;
		opening.ramCanOpenGate=work.ram;
		opening.arcCanFire=work.arcFire;
		opening.arcCanDeploy=work.arcDeploy;
		opening.arcInFlight=signedStoneInFlight;
		return NoEntryCanOpen(sealed,opening);
	};
	AttackWorkCapacityFacts facts{};
	facts.signedLiveRam=true;
	facts.liveArcWithAmmo=true;
	facts.arcHasRoute=true;
	REQUIRE(noEntry(ReadAttackWorkCapacity(facts))); // intact machines, no operator or relief
	facts.ramCrew=true; // a signed living replacement can be assigned
	const auto relief=ReadAttackWorkCapacity(facts);
	REQUIRE(relief.ram && !noEntry(relief));
	REQUIRE(!CanAwaitGateRam(true,true,true,false)); // it is not yet an assigned gate assault
	facts.ramCrew=false;
	facts.humanOperator=true;
	REQUIRE(noEntry(ReadAttackWorkCapacity(facts))); // player cannot push the undocked catapult
	facts.arcCrew=true;
	auto deployment=ReadAttackWorkCapacity(facts);
	REQUIRE(!deployment.arcFire && deployment.arcDeploy && !noEntry(deployment));
	facts.arcHasRoute=false;
	REQUIRE(noEntry(ReadAttackWorkCapacity(facts)));
	facts.arcHasRoute=true;
	facts.arcCrew=false;
	REQUIRE(noEntry(ReadAttackWorkCapacity(facts))); // no crew, even close to the post
	facts.arcAtPost=true;
	const auto manual=ReadAttackWorkCapacity(facts);
	REQUIRE(manual.arcFire && !manual.arcDeploy && !noEntry(manual));
	facts.humanOperator=false;
	REQUIRE(noEntry(ReadAttackWorkCapacity(facts)));
	facts.arcCrew=true;
	REQUIRE(ReadAttackWorkCapacity(facts).arcFire);
	facts.liveArcWithAmmo=false;
	const auto empty=ReadAttackWorkCapacity(facts);
	REQUIRE(!empty.arcFire && !empty.arcDeploy && noEntry(empty));
	REQUIRE(!noEntry(empty,true)); // last signed stone can still open the way
	facts.signedLiveRam=false;
	facts.ramCrew=true;
	REQUIRE(!ReadAttackWorkCapacity(facts).ram && noEntry(ReadAttackWorkCapacity(facts)));
	std::puts("Siege engineering capacity: crew loss, qualified relief, deployment, manual fallback, and last flight (pure).");
}

void CheckLadderReliefPair() {
	using State = LadderReliefState;
	const float blocked=(std::numeric_limits<float>::infinity)();
	std::array<LadderReliefCandidate,4> pool{};
	pool[0]={true,{0.f,blocked}}; // Keep the original surviving left operator.
	pool[1]={true,{blocked,blocked}}; // Right replacement still recovering/landing.
	pool[2]={false,{1.f,1.f}}; // A dead or ineligible slot cannot fill a vacant post.
	const auto waiting=PlanLadderRelief(pool,4);
	REQUIRE(waiting.state==State::Waiting);
	const auto west=kAttackRoster[48];
	const auto stageRoute=[&](LadderReliefState state,bool eastReady) {
		const AssaultRoutes routes{{{state==State::Assigned,eastReady},false,false},{{false,eastReady},false,false}};
		return AssignOutsideEntry(west,routes);
	};
	REQUIRE(stageRoute(waiting.state,true)==Approach::EastLadder);
	REQUIRE(!stageRoute(waiting.state,false));
	pool[1].seatCost[1]=4.f;
	const auto resumed=PlanLadderRelief(pool,4);
	REQUIRE(resumed.state==State::Assigned && resumed.seats[0]==0 && resumed.seats[1]==1);
	REQUIRE(stageRoute(resumed.state,true)==Approach::WestLadder); // Approach order, not an opened link.
	pool[1].eligible=false;
	REQUIRE(PlanLadderRelief(pool,4).state==State::Exhausted);
	REQUIRE(PlanLadderRelief(pool,5).state==State::Exhausted);

	// Both originals died. The nearest left candidate also has the only right
	// approach. A greedy first claim would lose the ladder with two valid crew.
	pool={};
	pool[0]={true,{1.f,1.f}};
	pool[1]={true,{4.f,blocked}};
	const auto paired=PlanLadderRelief(pool,4);
	REQUIRE(paired.state==State::Assigned && paired.seats[0]==1 && paired.seats[1]==0);
	pool[1].seatCost[0]=blocked;
	REQUIRE(PlanLadderRelief(pool,4).state==State::Waiting); // One engineer cannot hold both posts.
	pool[2]={true,{2.f,2.f}};
	const auto tie=PlanLadderRelief(pool,4);
	REQUIRE(tie.state==State::Assigned && tie.seats[0]==0 && tie.seats[1]==2);

	for (unsigned living=0; living<16; ++living) for (unsigned left=0; left<16; ++left)
		for (unsigned right=0; right<16; ++right) {
			pool={};
			unsigned population=0;
			for (unsigned i=0; i<4; ++i) {
				const unsigned bit=1u<<i;
				pool[i]={bool(living&bit),{left&bit ? float(i+1) : blocked, right&bit ? float(i+1) : blocked}};
				if (pool[i].eligible) ++population;
			}
			const unsigned l=living&left, r=living&right, reachable=l|r;
			const State expected=(!l || !r || !(reachable & (reachable-1)))
				? (population<2 ? State::Exhausted : State::Waiting) : State::Assigned;
			const auto result=PlanLadderRelief(pool,4);
			REQUIRE(result.state==expected);
			if (expected==State::Assigned) {
				REQUIRE(result.seats[0]!=result.seats[1]);
				REQUIRE((l&(1u<<result.seats[0])) && (r&(1u<<result.seats[1])));
			}
		}
}

void CheckStationaryRangedAcquisition() {
	using namespace StationaryRangedAcquisition;
	std::size_t cursor = 0, probes = 0;
	const auto exposed = [&](std::size_t ordinal) { ++probes; return ordinal == 1; };
	Scan wallRoot(4, cursor, 10.f);
	wallRoot.Consider(0, 4.f);   // Nearest target has cover.
	wallRoot.Consider(1, 64.f);  // Farther target crosses the open lane.
	wallRoot.Consider(2, 121.f); // Outside the weapon's range.
	wallRoot.Consider(3, (std::numeric_limits<float>::quiet_NaN)());
	REQUIRE(wallRoot.Select(cursor, exposed) == 1);
	REQUIRE(probes == 2);
	REQUIRE(cursor == 2);
	probes = 0;
	REQUIRE(wallRoot.Select(cursor, [&](std::size_t ordinal) {
		++probes;
		REQUIRE(ordinal <= 1);
		return false;
	}) == kNoCandidate);
	REQUIRE(probes == 2);
	probes = 0;
	REQUIRE(wallRoot.Select(cursor, [&](std::size_t ordinal) {
		++probes;
		return ordinal == 0;
	}) == 0 && probes == 1);

	// Farther exposed target can never be masked indefinitely by the
	// nearest five covered opponents. Work stays bounded per refresh.
	constexpr std::size_t attackers = kAttackerCount;
	cursor = 0;
	std::size_t selected = kNoCandidate;
	for (std::size_t i = 0; i < (attackers+kAlternateProbes-1)/kAlternateProbes; ++i) {
		Scan field(attackers, cursor, 39.f);
		for (std::size_t id = 0; id < attackers; ++id) field.Consider(id,static_cast<float>(id+1));
		probes = 0;
		selected = field.Select(cursor, [&](std::size_t id) { ++probes; return id == attackers-1; });
		REQUIRE(probes <= kMaxProbes);
		if (selected != kNoCandidate) break;
	}
	REQUIRE(selected == attackers-1);

	// Prefer the ladder contact without inventing a ray, exceeding the old
	// budget, or selecting an off-range threat over a viable ordinary target.
	const FocusVolume landing{21.f,8.4f,-1.55f,7.f,.70f};
	REQUIRE(std::isfinite(landing.Score(22.f,8.4f,-1.55f)));
	REQUIRE(!std::isfinite(landing.Score(22.f,0.f,-1.55f)));
	REQUIRE(!std::isfinite(landing.Score(-21.f,8.4f,-1.55f)));
	Scan cover(12,0,10.f);
	for (std::size_t id=0;id<12;++id) cover.Consider(id,float(id+1),id>=9 ? float(id-8) : kNoPreference);
	cover.Consider(8,101.f,0.f);
	std::vector<std::size_t> visited;
	cursor=0;
	REQUIRE(cover.Select(cursor,[&](std::size_t id) { visited.push_back(id); return id==10; })==10);
	REQUIRE((visited==std::vector<std::size_t>{9,10}));
	visited.clear();
	REQUIRE(cover.Select(cursor,[&](std::size_t id) { visited.push_back(id); return id==0; })==0);
	REQUIRE((visited==std::vector<std::size_t>{9,10,0}));
	visited.clear();
	REQUIRE(cover.Select(cursor,[&](std::size_t id) { visited.push_back(id); return false; })==kNoCandidate);
	REQUIRE((visited==std::vector<std::size_t>{9,10,0,1,2,3}));
	REQUIRE(visited.size()==kMaxProbes && cursor==4);

	// The ECS pool may shrink, reorder or be empty between refreshes.
	cursor = 900;
	Scan shrunk(2, cursor, 10.f);
	shrunk.Consider(1, 100.f);
	shrunk.Consider(2, 1.f);
	REQUIRE(shrunk.Select(cursor, [](std::size_t id) { return id == 1; }) == 1);
	Scan empty(0, cursor, 10.f);
	REQUIRE(empty.Select(cursor, [](std::size_t) { return true; }) == kNoCandidate);
	Scan disabled(1, 0, 0.f);
	disabled.Consider(0, 0.f);
	REQUIRE(disabled.Select(cursor, [](std::size_t) { return true; }) == kNoCandidate);
}

void CheckNativeOwnerAndLayeredTargets() {
	constexpr auto playerOwner = PhysicsOwnerKeys::CharacterController(531,7);
	static_assert(playerOwner == 0x0000000700000213ull);
	static_assert(playerOwner != 531u);
	static_assert(playerOwner != PhysicsOwnerKeys::CharacterController(531,8));
	static_assert(playerOwner != PhysicsOwnerKeys::CharacterController(532,7));
	using LayeredMeleeTargetPolicy::Allows;
	constexpr float court = 2.40f, deck = 8.40f;
	REQUIRE(!Allows(court,deck,kMeleeFootDeltaMeters));
	REQUIRE(!Allows(deck,court,kMeleeFootDeltaMeters));
	REQUIRE(Allows(deck,deck-.90f,kMeleeFootDeltaMeters));
	REQUIRE(Allows(deck-.90f,deck,kMeleeFootDeltaMeters));
	REQUIRE(!Allows(court,court+1.20f,kMeleeFootDeltaMeters));
	REQUIRE(Allows(court,deck,LayeredMeleeTargetPolicy::kDisabled));
	REQUIRE(!Allows(court,(std::numeric_limits<float>::quiet_NaN)(),kMeleeFootDeltaMeters));
	REQUIRE(!Allows(court,deck,(std::numeric_limits<float>::infinity)()));
}

void CheckRecap() {
	using Choice = RecapChoice;
	for (const auto result : {Outcome::AttackersWin, Outcome::DefendersWin, Outcome::Draw,
		Outcome::AttackersWithdrew, Outcome::DefendersWithdrew}) REQUIRE(CanRematch(result));
	for (const auto result : {Outcome::Preparing, Outcome::Fighting, Outcome::IntegrityLost}) {
		REQUIRE(!CanRematch(result));
		REQUIRE(MoveRecapChoice(Choice::OtherSide, -1, CanRematch(result)) == Choice::Return);
	}
	REQUIRE(MoveRecapChoice(Choice::Return, 1, true) == Choice::SameSide);
	REQUIRE(MoveRecapChoice(Choice::SameSide, 1, true) == Choice::OtherSide);
	REQUIRE(MoveRecapChoice(Choice::OtherSide, 1, true) == Choice::Return);
	REQUIRE(MoveRecapChoice(Choice::Return, -1, true) == Choice::OtherSide);
	REQUIRE(MoveRecapChoice(Choice::OtherSide, 0, true) == Choice::OtherSide);
	for (const auto side : {Side::Attackers, Side::Defenders}) {
		REQUIRE(NextRecapSide(side, Choice::Return) == side);
		REQUIRE(NextRecapSide(side, Choice::SameSide) == side);
		REQUIRE(NextRecapSide(side, Choice::OtherSide) != side);
	}
	RecapControls controls;
	const auto held = controls.Update(true,0,-.9f,true,true);
	REQUIRE(!held.confirm && held.navigation == 0 && !controls.Ready());
	REQUIRE(!controls.Update(true,0,0.f,false,false).confirm && controls.Ready());
	REQUIRE(controls.Update(true,0,-.8f,false,false).navigation == 1);
	REQUIRE(controls.Update(true,0,-.8f,false,false).navigation == 0);
	REQUIRE(controls.Update(true,0,.30f,false,false).navigation == 0);
	REQUIRE(controls.Update(true,0,.8f,false,false).navigation == 0);
	REQUIRE(controls.Update(true,0,.1f,false,false).navigation == 0);
	REQUIRE(controls.Update(true,-1,.8f,false,false).navigation == -1);
	REQUIRE(!controls.Update(false,1,-.8f,true,true).confirm && !controls.Ready());
	REQUIRE(!controls.Update(true,0,0.f,true,true).confirm && !controls.Ready());
	REQUIRE(!controls.Update(true,0,0.f,false,false).confirm && controls.Ready());
	const auto remappedConfirm = controls.Update(true,-1,0.f,true,true);
	REQUIRE(remappedConfirm.confirm && remappedConfirm.navigation == 0 && !controls.Ready());
	REQUIRE(!controls.Update(true,0,0.f,true,true).confirm);
}

void CheckRecapAssets() {
	using A = RecapAsset;
	REQUIRE(RecordAssetCondition(true,56.f,56.f,true,false) == A::Intact);
	REQUIRE(RecordAssetCondition(true,1.f,56.f,true,false) == A::Damaged);
	REQUIRE(RecordAssetCondition(true,0.f,56.f,false,true) == A::Lost);
	REQUIRE(RecordAssetCondition(false,0.f,56.f,false,true) == A::Unknown);
	REQUIRE(RecordAssetCondition(true,0.f,56.f,true,false) == A::Unknown);
	REQUIRE(RecordAssetCondition(true,1.f,56.f,false,true) == A::Unknown);
	REQUIRE(RecordAssetCondition(true,1.f,56.f,false,false) == A::Unknown);
	REQUIRE(RecordAssetCondition(true,57.f,56.f,true,false) == A::Unknown);
	REQUIRE(RecordAssetCondition(true,-1.f,56.f,true,false) == A::Unknown);
	REQUIRE(RecordAssetCondition(true,0.f,0.f,false,true) == A::Unknown);
	REQUIRE(RecordAssetCondition(true,1.f,(std::numeric_limits<float>::infinity)(),true,false) == A::Unknown);
	REQUIRE(RecordAssetCondition(true,(std::numeric_limits<float>::quiet_NaN)(),56.f,true,false) == A::Unknown);
}

void CheckRecapPointer() {
	using C=RecapChoice;
	for (const auto viewport : {std::array<float,2>{1920.f,1080.f}, {2560.f,1080.f},
			{853.f,480.f}, {400.f,300.f}, {1600.f,220.f}}) {
		for (bool rematch : {false,true}) {
			const auto layout=BuildRecapLayout(viewport[0],viewport[1],rematch);
			REQUIRE(layout.optionCount==(rematch ? 3 : 1));
			REQUIRE(layout.panel.x>0.f && layout.panel.y>0.f && layout.scale>0.f);
			for (int i=0; i<layout.optionCount; ++i) {
				const auto& box=layout.options[i];
				REQUIRE(layout.OptionAt(box.x,box.y)==static_cast<C>(i));
				REQUIRE(layout.OptionAt(box.x+box.w*.5f,box.y+box.h*.5f)==static_cast<C>(i));
				REQUIRE(!layout.OptionAt(box.x+box.w,box.y));
				REQUIRE(!layout.OptionAt(box.x+box.w*.5f,box.y+box.h));
			}
			REQUIRE(!layout.OptionAt(layout.panel.x,layout.panel.y));
			REQUIRE(!layout.OptionAt(-1.f,-1.f));
			REQUIRE(!layout.OptionAt((std::numeric_limits<float>::quiet_NaN)(),layout.panel.y));
		}
	}
	REQUIRE(BuildRecapLayout(0.f,1080.f,true).optionCount==0);
	REQUIRE(BuildRecapLayout(1920.f,(std::numeric_limits<float>::infinity)(),true).optionCount==0);

	RecapControls controls;
	const auto pointer=[&](bool down, bool pressed, std::optional<C> choice, bool allow=true, bool owns=true) {
		return controls.Update(owns,0,0.f,false,false,{down,pressed,choice,allow});
	};
	REQUIRE(!pointer(true,true,C::Return).selected); // finishing swing still held on open
	REQUIRE(!pointer(false,false,C::Return).confirm);
	for (const auto choice : {C::Return,C::SameSide,C::OtherSide}) {
		const auto pressed=pointer(true,true,choice);
		REQUIRE(pressed.selected==choice && !pressed.confirm);
		REQUIRE(!pointer(true,false,choice).confirm);
		const auto released=pointer(false,false,choice);
		REQUIRE(released.confirm && released.selected==choice);
		REQUIRE(!pointer(false,false,choice).confirm);
	}
	REQUIRE(pointer(true,true,C::OtherSide).selected==C::OtherSide);
	REQUIRE(!pointer(false,false,C::SameSide).confirm);
	REQUIRE(!pointer(true,true,std::nullopt).selected);
	REQUIRE(!pointer(false,false,C::OtherSide).confirm); // down started outside
	REQUIRE(pointer(true,true,C::OtherSide).selected==C::OtherSide);
	REQUIRE(!pointer(false,false,std::nullopt).confirm); // up outside
	REQUIRE(pointer(true,true,C::OtherSide).selected==C::OtherSide);
	REQUIRE(!pointer(true,false,C::OtherSide,true,false).confirm);
	REQUIRE(!pointer(true,true,C::OtherSide).selected); // focus restored with button down
	REQUIRE(!pointer(false,false,C::OtherSide).confirm);
	REQUIRE(pointer(true,true,C::OtherSide).selected==C::OtherSide);
	REQUIRE(!pointer(true,false,C::Return,false).confirm);
	REQUIRE(!pointer(false,false,C::OtherSide).confirm); // availability changed mid-click
	REQUIRE(!pointer(true,true,C::OtherSide,false).selected);
	REQUIRE(!pointer(false,false,C::OtherSide,false).confirm);
	REQUIRE(pointer(true,true,C::Return,false).selected==C::Return);
	REQUIRE(pointer(false,false,C::Return,false).confirm);
	controls={};
	REQUIRE(!pointer(false,false,C::OtherSide).confirm); // stale release after rematch reset
}

void CheckApproaches() {
	for (unsigned mask=0;mask<16;++mask) {
		const Approaches routes{{(mask&1u)!=0,(mask&2u)!=0},(mask&4u)!=0,(mask&8u)!=0};
		for (const Slot& slot:kAttackRoster) {
			if (slot.side!=Side::Attackers || slot.role!=Role::Assault) continue;
			switch (SelectApproach(slot,routes)) {
			case Approach::WestLadder: REQUIRE(routes.ladderGear[0]); break;
			case Approach::EastLadder: REQUIRE(routes.ladderGear[1]); break;
			case Approach::Rubble: REQUIRE(routes.rubbleOpen); break;
			case Approach::Gate: break; // on a closed gate the order waits outside
			}
		}
	}
	const auto west = kAttackRoster[48];
	const auto east = kAttackRoster[96];
	const auto center = kAttackRoster[0];
	REQUIRE(SelectApproach(west,{{true,true},false,false}) == Approach::WestLadder);
	REQUIRE(SelectApproach(west,{{true,true},false,true}) == Approach::Rubble);
	REQUIRE(SelectApproach(east,{{true,false},true,true}) == Approach::Gate);
	REQUIRE(SelectApproach(east,{{true,false},false,true}) == Approach::Rubble);
	REQUIRE(SelectApproach(center,{{false,false},false,false}) == Approach::Gate);
	REQUIRE(SelectApproach(center,{{false,false},false,true}) == Approach::Rubble);
}

void CheckRoster() {
	for (Side side : { Side::Attackers, Side::Defenders }) {
		const auto roster = BuildRoster(side);
		unsigned playerCount = 0;
		std::array<std::array<unsigned, 5>, 4> attackerRoles{};
		std::array<std::array<unsigned, 5>, 4> defenderRoles{};
		std::array<std::array<std::array<unsigned, 6>, 4>, 2> formed{};
		for (std::size_t i = 0; i < roster.size(); ++i) {
			const auto& slot = roster[i];
			const bool attacker = i < kAttackerCount;
			REQUIRE(slot.side == (attacker ? Side::Attackers : Side::Defenders));
			REQUIRE(slot.sideIndex == i - (attacker ? 0 : kAttackerCount));
			const auto zone = static_cast<std::size_t>(slot.zone);
			const auto role = static_cast<std::size_t>(slot.role);
			const auto formation = static_cast<std::size_t>(slot.formation);
			REQUIRE(zone < 4 && role < 5 && formation < 6);
			REQUIRE(slot.formationIndex == formed[attacker ? 0 : 1][zone][formation]++);
			++(attacker ? attackerRoles : defenderRoles)[zone][role];
			if (slot.player) { ++playerCount; REQUIRE(slot.side == side); }
		}
		REQUIRE(playerCount == 1);
		for (Zone zone : kApproachZones) {
			const auto index = static_cast<std::size_t>(zone);
			REQUIRE(attackerRoles[index][static_cast<std::size_t>(Role::Assault)] == 36);
			REQUIRE(attackerRoles[index][static_cast<std::size_t>(Role::Archer)] == 8);
			REQUIRE(attackerRoles[index][static_cast<std::size_t>(Role::EngineCrew)] == 4);
			REQUIRE(defenderRoles[index][static_cast<std::size_t>(Role::Archer)] == 12);
			REQUIRE(defenderRoles[index][static_cast<std::size_t>(Role::WallGuard)] == 8);
			REQUIRE(defenderRoles[index][static_cast<std::size_t>(Role::EngineCrew)] == 4);
		}
		REQUIRE(defenderRoles[static_cast<std::size_t>(Zone::Courtyard)][static_cast<std::size_t>(Role::Reserve)] == 24);
	}
}

RosterFrame AllAlive(std::uint64_t step, std::uint32_t generation = 1) {
	RosterFrame frame{};
	frame.step = step;
	for (std::size_t i = 0; i < kRosterSize; ++i) {
		frame.members[i] = { {static_cast<std::uint32_t>(1000 + i), generation}, Presence::Alive };
	}
	return frame;
}

void CheckDefenderTrial() {
	for (const auto side:{Side::Attackers,Side::Defenders}) {
		const auto slots=BuildRoster(side);
		auto initial=AllAlive(20);
		std::array<int,3> assault{},archers{},crew{};
		std::size_t empty=kRosterSize, active=kRosterSize;
		for (std::size_t i=0;i<slots.size();++i) {
			const auto& s=slots[i];
			const bool selected=IsRosterSlotSelected(s,RosterPreset::DefenderTrial);
			REQUIRE(IsRosterSlotSelected(s,RosterPreset::Standard));
			if (s.player || s.side==Side::Defenders) REQUIRE(selected);
			if (!selected) { initial.members[i]={}; empty=i; continue; }
			if (s.side!=Side::Attackers) continue;
			active=i;
			const auto z=static_cast<std::size_t>(s.zone);
			if (s.role==Role::Assault) ++assault[z];
			if (s.role==Role::Archer) ++archers[z];
			if (s.role==Role::EngineCrew) ++crew[z];
		}
		REQUIRE((assault==std::array{4,3,3}) && (archers==std::array{2,1,1}) && (crew==std::array{2,2,2}));
		REQUIRE(empty<kAttackerCount && active<kAttackerCount);
		Round round;
		REQUIRE(!round.Start(1,side,initial)); // Formal admission is never relaxed.
		REQUIRE(!round.Start(1,side,AllAlive(20),RosterPreset::DefenderTrial));
		auto missing=initial;
		missing.members[active]={};
		REQUIRE(!round.Start(1,side,missing,RosterPreset::DefenderTrial));
		REQUIRE(round.Start(1,side,initial,RosterPreset::DefenderTrial));
		REQUIRE(round.Attackers().initial==20 && round.Attackers().remaining==20);
		REQUIRE(round.Defenders().initial==96 && round.Defenders().remaining==96);
		auto one=initial;
		one.step++;
		one.members[active].presence=Presence::Dead;
		REQUIRE(round.Observe(1,one) && round.Attackers().remaining==19 && round.State()==Outcome::Fighting);
		auto complete=one;
		complete.step++;
		for (std::size_t i=0;i<kAttackerCount;++i)
			if (complete.members[i].member.Valid()) complete.members[i].presence=Presence::Dead;
		REQUIRE(round.Observe(1,complete) && round.State()==Outcome::DefendersWin && round.Attackers().remaining==0);
		REQUIRE(round.Retry(2,side,AllAlive(23,2)) && round.Attackers().initial==144);
		Round recap;
		REQUIRE(recap.Start(3,side,initial,RosterPreset::DefenderTrial));
		auto forced=initial;
		forced.step++;
		REQUIRE(!InjectDefenderRecapTrial(forced,RosterPreset::Standard));
		REQUIRE(forced.members[active].presence==Presence::Alive);
		REQUIRE(InjectDefenderRecapTrial(forced,RosterPreset::DefenderTrial));
		REQUIRE(forced.members[active].member==initial.members[active].member);
		REQUIRE(forced.members[empty].presence==Presence::Missing && forced.members.back().presence==Presence::Alive);
		REQUIRE(recap.Observe(3,forced) && recap.State()==Outcome::DefendersWin && recap.Defenders().remaining==96);
		Round injected;
		REQUIRE(injected.Start(3,side,initial,RosterPreset::DefenderTrial));
		auto extra=one;
		extra.members[empty]={{5000,1},Presence::Alive};
		REQUIRE(!injected.Observe(3,extra) && injected.State()==Outcome::IntegrityLost);
	}
}

void CheckRound() {
	auto frame = AllAlive(20);
	Round round;
	REQUIRE(!round.Start(0, Side::Attackers, frame));
	REQUIRE(!round.Start(1, static_cast<Side>(3), frame));
	{
		auto duplicate = frame;
		duplicate.members.back().member = { duplicate.members.front().member.id, 2 };
		REQUIRE(!round.Start(1, Side::Attackers, duplicate));
		duplicate = frame;
		duplicate.members.back().presence = Presence::Undeployed;
		REQUIRE(!round.Start(1, Side::Attackers, duplicate));
		duplicate.members.back().presence = Presence::Dead;
		REQUIRE(!round.Start(1, Side::Attackers, duplicate));
		REQUIRE(round.State() == Outcome::Preparing && round.RoundId() == 0);
	}
	REQUIRE(round.Start(1, Side::Defenders, frame));
	REQUIRE(round.PlayerSide() == Side::Defenders);
	REQUIRE(round.Attackers().initial == 144 && round.Attackers().remaining == 144);
	REQUIRE(round.Defenders().initial == 96 && round.Defenders().remaining == 96);
	REQUIRE(!round.Start(2, Side::Attackers, frame));
	REQUIRE(!round.Retry(2, Side::Attackers, frame));
	REQUIRE(!round.Observe(1, frame)); // Duplicate step.
	++frame.step;
	REQUIRE(!round.Observe(2, frame)); // Wrong round, no mutation.
	frame.members.front().presence = Presence::Dead;
	REQUIRE(round.Observe(1, frame));
	REQUIRE(round.Attackers().remaining == 143 && round.Defenders().remaining == 96);
	++frame.step;
	frame.members.front() = {}; // A witnessed corpse may disappear.
	REQUIRE(round.Observe(1, frame));
	REQUIRE(round.Attackers().remaining == 143);
	++frame.step;
	frame.members[1].presence = Presence::Dead; // Candidate update is atomic.
	frame.members[2] = {};
	REQUIRE(!round.Observe(1, frame));
	REQUIRE(round.State() == Outcome::IntegrityLost && round.Attackers().remaining == 143);
	REQUIRE(!round.Retry(1, Side::Attackers, AllAlive(0)));

	frame = AllAlive(2, 2);
	REQUIRE(round.Retry(2, Side::Attackers, frame));
	++frame.step;
	for (std::size_t i = 0; i < kAttackerCount; ++i) frame.members[i].presence = Presence::Dead;
	REQUIRE(round.Observe(2, frame));
	REQUIRE(round.State() == Outcome::DefendersWin);
	REQUIRE(round.Attackers().initial == 144 && round.Attackers().remaining == 0);
	REQUIRE(!round.Withdraw(2, Side::Defenders));

	frame = AllAlive(1, 3);
	REQUIRE(round.Retry(3, Side::Defenders, frame));
	++frame.step;
	for (std::size_t i = kAttackerCount; i < kRosterSize; ++i) frame.members[i].presence = Presence::Dead;
	REQUIRE(round.Observe(3, frame));
	REQUIRE(round.State() == Outcome::AttackersWin && round.Defenders().remaining == 0);

	frame = AllAlive(1, 4);
	REQUIRE(round.Retry(4, Side::Attackers, frame));
	++frame.step;
	for (auto& member : frame.members) member.presence = Presence::Dead;
	REQUIRE(round.Observe(4, frame));
	REQUIRE(round.State() == Outcome::Draw && round.Finished());
	REQUIRE(round.Attackers().remaining == 0 && round.Defenders().remaining == 0);

	REQUIRE(round.Retry(5, Side::Attackers, AllAlive(1, 5)));
	REQUIRE(!round.Withdraw(4, Side::Attackers));
	REQUIRE(round.Withdraw(5, Side::Attackers) && round.State() == Outcome::AttackersWithdrew);
	REQUIRE(round.Retry(6, Side::Defenders, AllAlive(1, 6)));
	REQUIRE(round.Withdraw(6, Side::Defenders) && round.State() == Outcome::DefendersWithdrew);
	REQUIRE(round.Attackers().remaining == 144 && round.Defenders().remaining == 96);

	frame = AllAlive(1, 7);
	REQUIRE(round.Retry(7, Side::Defenders, frame));
	++frame.step;
	frame.members.front().presence = Presence::Dead;
	REQUIRE(round.Observe(7, frame));
	++frame.step;
	frame.members.front().presence = Presence::Alive;
	REQUIRE(!round.Observe(7, frame)); // No same-generation resurrection.
	REQUIRE(round.State() == Outcome::IntegrityLost && round.Attackers().remaining == 143);
	frame = AllAlive(1, 8);
	REQUIRE(round.Retry(8, Side::Attackers, frame));
	++frame.step;
	frame.members.front().member.generation = 9;
	frame.members.front().presence = Presence::Dead;
	REQUIRE(!round.Observe(8, frame)); // No old-round / foreign-generation casualty.
	REQUIRE(round.State() == Outcome::IntegrityLost && round.Attackers().remaining == 144);
	frame = AllAlive(1, 9);
	REQUIRE(round.Retry(9, Side::Attackers, frame));
	++frame.step;
	frame.members.front().presence = Presence::Undeployed;
	REQUIRE(!round.Observe(9, frame));
	REQUIRE(round.State() == Outcome::IntegrityLost && round.Attackers().remaining == 144);
}

void CheckSettlementSnapshot() {
	using A=RecapAsset;
	RecapAssets assets{};
	Round round;
	SettlementRecord record;
	REQUIRE(round.Start(31,Side::Attackers,AllAlive(100)));
	REQUIRE(!record.Capture(31,round,assets) && !record.ForVisit(31));
	auto decisive=AllAlive(101);
	for (std::size_t i=kAttackerCount; i<kRosterSize; ++i) decisive.members[i].presence=Presence::Dead;
	decisive.members[0].presence=Presence::Dead;
	assets[5]=RecordAssetCondition(true,0.f,90.f,false,true);
	REQUIRE(round.Observe(31,decisive));
	REQUIRE(!round.Withdraw(31,Side::Attackers));
	REQUIRE(!record.Capture(30,round,assets) && !record.ForVisit(30));
	REQUIRE(record.Capture(31,round,assets));
	const auto* settled=record.ForVisit(31);
	REQUIRE(settled && settled->decisionStep==101 && settled->lastVerifiedStep==101);
	REQUIRE(settled->outcome==Outcome::AttackersWin && settled->attackers.remaining==kAttackerCount-1);
	REQUIRE(settled->defenders.remaining==0 && settled->defenders.initial==kDefenderCount);
	REQUIRE(settled->assets[5]==A::Lost && settled->assets[6]==A::Unknown);
	assets[5]=A::Intact;
	REQUIRE(!record.Capture(31,round,assets) && settled->assets[5]==A::Lost);

	REQUIRE(round.Retry(32,Side::Defenders,AllAlive(102,2)));
	REQUIRE(round.DecisionStep()==0 && !record.ForVisit(32));
	auto twoLosses=AllAlive(103,2);
	twoLosses.members[1].presence=twoLosses.members[kAttackerCount].presence=Presence::Dead;
	REQUIRE(round.Observe(32,twoLosses));
	REQUIRE(!round.Observe(31,AllAlive(104,2)));
	REQUIRE(round.Withdraw(32,Side::Defenders));
	SettlementRecord withdraw;
	REQUIRE(withdraw.Capture(32,round,assets));
	const auto* left=withdraw.ForVisit(32);
	REQUIRE(left && left->outcome==Outcome::DefendersWithdrew && left->decisionStep==103 && left->lastVerifiedStep==103);
	REQUIRE(left->attackers.remaining==kAttackerCount-1 && left->defenders.remaining==kDefenderCount-1);
	REQUIRE(left->assets[5]==A::Intact && !withdraw.ForVisit(31));

	REQUIRE(round.Retry(33,Side::Defenders,AllAlive(105,3)));
	auto draw=AllAlive(106,3);
	for (auto& member : draw.members) member.presence=Presence::Dead;
	REQUIRE(round.Observe(33,draw));
	SettlementRecord bothLost;
	REQUIRE(bothLost.Capture(33,round,{}));
	const auto* tie=bothLost.ForVisit(33);
	REQUIRE(tie && tie->outcome==Outcome::Draw && tie->decisionStep==106 && tie->lastVerifiedStep==106);
	REQUIRE(tie->attackers.remaining==0 && tie->defenders.remaining==0);

	REQUIRE(round.Retry(34,Side::Attackers,AllAlive(107,4)));
	auto invalid=AllAlive(108,4);
	invalid.members[0].presence=Presence::Dead;
	invalid.members.back().presence=Presence::Missing;
	REQUIRE(!round.Observe(34,invalid));
	SettlementRecord aborted;
	REQUIRE(aborted.Capture(34,round,{}));
	const auto* lost=aborted.ForVisit(34);
	REQUIRE(lost && lost->outcome==Outcome::IntegrityLost && !CanRematch(lost->outcome));
	REQUIRE(lost->decisionStep==108 && lost->lastVerifiedStep==107);
	REQUIRE(lost->attackers.remaining==kAttackerCount && lost->defenders.remaining==kDefenderCount);
}
} // namespace

static void CheckSplitDeckAcquisition() {
	MeleeDefenseTargetLimit rule{true,-23.f,25.f,1.f,36.f,7.9f};
	REQUIRE(rule.AllowsFrom(-15.f,8.4f,0.f,-4.f,8.4f,0.f)); // intact
	rule.upperGap={true,-11.2f,-7.4f,8.22f,-2.85f,5.20f};
	REQUIRE(!rule.AllowsFrom(-15.f,8.4f,0.f,-4.f,8.4f,0.f));
	REQUIRE(!rule.AllowsFrom(-4.f,8.4f,0.f,-15.f,8.4f,0.f));
	REQUIRE(!rule.AllowsFrom(-4.f,8.4f,0.f,-9.f,8.4f,0.f));
	REQUIRE(rule.AllowsFrom(-15.f,8.4f,0.f,-11.2f,8.4f,4.f));
	REQUIRE(rule.AllowsFrom(-4.f,8.4f,0.f,-7.4f,8.4f,4.f));
	REQUIRE(rule.AllowsFrom(-15.f,8.4f,37.f,-4.f,8.4f,37.f)); // rear not changed
	REQUIRE(rule.AllowsFrom(-15.f,2.4f,9.f,-4.f,2.4f,8.f)); // court not changed
	REQUIRE(!rule.AllowsFrom(-15.f,2.4f,9.f,-4.f,2.4f,-3.f)); // court limits still apply
	REQUIRE(!rule.AllowsFrom(-15.f,8.4f,0.f,-4.f,8.4f,std::numeric_limits<float>::infinity()));
}

static void CheckFallenPlayerKeepsRoundAndOwnsExit() {
	REQUIRE(ConfirmedFallen(false,0.f));
	REQUIRE(!ConfirmedFallen(true,0.f));
	REQUIRE(!ConfirmedFallen(false,5.f));
	REQUIRE(!ConfirmedFallen(false,std::numeric_limits<float>::quiet_NaN()));
	REQUIRE(FallenSpectatorScore(4.f,0,1.f)<FallenSpectatorScore(0,6.f,0));
	REQUIRE(!std::isfinite(FallenSpectatorScore(std::numeric_limits<float>::quiet_NaN(),0,0)));
	for (const auto side : {Side::Attackers,Side::Defenders}) {
		Round round;
		auto frame=AllAlive(1);
		REQUIRE(round.Start(42,side,frame));
		const auto roster=BuildRoster(side);
		for (std::size_t i=0;i<roster.size();++i) if (roster[i].player) frame.members[i].presence=Presence::Dead;
		++frame.step;
		REQUIRE(round.Observe(42,frame) && round.State()==Outcome::Fighting);
		const auto attackers=round.Attackers().remaining, defenders=round.Defenders().remaining;
		REQUIRE(attackers==(side==Side::Attackers ? 143 : 144) && defenders==(side==Side::Defenders ? 95 : 96));
		FallenExitHold exit{};
		for (unsigned i=0;i<30;++i) REQUIRE(!exit.Advance(true,true,i==0,.05f,1.5f));
		REQUIRE(!exit.Armed() && exit.Seconds()==0.f); // inherited hold is not an order
		REQUIRE(ReadFallenExitCue(true,exit.Armed())==FallenExitCue::ReleaseFirst);
		REQUIRE(!exit.Advance(true,false,false,.05f,1.5f) && exit.Armed());
		REQUIRE(ReadFallenExitCue(true,exit.Armed())==FallenExitCue::HoldToWithdraw);
		REQUIRE(!exit.Advance(true,true,true,.05f,1.5f));
		REQUIRE(ReadFallenExitCue(false,exit.Armed())==FallenExitCue::WatchOnly);
		REQUIRE(!exit.Advance(false,true,false,.05f,1.5f) && !exit.Armed());
		REQUIRE(!exit.Advance(true,true,false,.05f,1.5f) && exit.Seconds()==0.f);
		REQUIRE(ReadFallenExitCue(true,exit.Armed())==FallenExitCue::ReleaseFirst);
		REQUIRE(!exit.Advance(true,false,false,.05f,1.5f) && exit.Armed());
		for (unsigned i=0;i<29;++i) REQUIRE(!exit.Advance(true,true,i==0,.05f,1.5f));
		REQUIRE(exit.Advance(true,true,false,.05f,1.5f));
		REQUIRE(round.Withdraw(42,side) && CanRematch(round.State()));
		REQUIRE(round.Attackers().remaining==attackers && round.Defenders().remaining==defenders);
		RecapControls recap;
		REQUIRE(!recap.Update(true,0,0,true,true).confirm); // held through settlement
		REQUIRE(!recap.Update(true,0,0,false,false).confirm);
		REQUIRE(recap.Update(true,0,0,true,true).confirm);
	}
}

static void CheckAdmissionRetriesDoNotRunEveryStep() {
	REQUIRE(HasArrivalFooting(true,8.4f,8.4f));
	REQUIRE(!HasArrivalFooting(false,8.4f,8.4f));
	REQUIRE(!HasArrivalFooting(true,8.4f,-1000.f));
	REQUIRE(!HasArrivalFooting(true,8.4f,8.31f));
	REQUIRE(!HasArrivalFooting(true,8.4f,std::numeric_limits<float>::quiet_NaN()));
	for (const int hz:{30,60,120}) {
		const float dt=1.f/hz;
		AdmissionProbeSchedule retry{};
		REQUIRE(!retry.Advance(dt,true) && !retry.Settled());
		REQUIRE(retry.Advance(dt,true) && retry.Checks()==1);
		bool finalFresh=false;
		for (int i=2;i<2*hz && !retry.Expired();++i) {
			const bool inspected=retry.Advance(dt,true);
			if (retry.Expired()) finalFresh=inspected;
		}
		REQUIRE(retry.Expired() && finalFresh && retry.Checks()<=13 && retry.Checks()>2);
		const auto count=retry.Checks();
		REQUIRE(!retry.Advance(dt,true) && retry.Checks()==count);
	}
	AdmissionProbeSchedule interrupted{};
	REQUIRE(!interrupted.Advance(.02f,true));
	REQUIRE(!interrupted.Advance(.02f,false) && !interrupted.Settled());
	REQUIRE(!interrupted.Advance(.02f,true)); // consecutive samples, not accumulated grounded ticks
	REQUIRE(interrupted.Advance(.02f,true));
	REQUIRE(!interrupted.Advance(std::numeric_limits<float>::quiet_NaN(),false) && interrupted.Settled());
	AdmissionProbeSchedule ungrounded{};
	for (unsigned i=0;i<84;++i) REQUIRE(!ungrounded.Advance(1.f/60,false));
	REQUIRE(!ungrounded.Settled() && ungrounded.Expired() && ungrounded.Checks()==0);
}

static void CheckAdmissionFailureHistoryIsEvidenceOnly() {
	AdmissionFailureHistory history{};
	AdmissionProbeSchedule schedule{};
	REQUIRE(!history.Record(0,AdmissionStage::ClosedGate,"impossible"));
	REQUIRE(!history.Record(1,AdmissionStage::Waiting) && !history.Record(1,AdmissionStage::NativeQueries));
	REQUIRE(!schedule.Advance(.02f,true) && schedule.Advance(.02f,true));
	char firstReason[]="closed_gate_wrong_contact";
	REQUIRE(history.Record(2,AdmissionStage::ClosedGate,firstReason,47));
	firstReason[0]='X'; // history must outlive/own the reason supplied by the live check
	REQUIRE(!history.Record(1,AdmissionStage::WestLadder) && !history.Record(2,AdmissionStage::Geometry));
	REQUIRE(!history.Record(3,AdmissionStage::Ready));
	for (unsigned i=3;i<10;++i) {
		const bool attempt=schedule.Advance(.02f,true);
		if (attempt) REQUIRE(history.Record(i,AdmissionStage::Formation,"roster_rejected",14,80,7));
	}
	REQUIRE(history.Latest().step>history.First().step);
	REQUIRE(history.First().reason=="closed_gate_wrong_contact" && history.First().contactOwner==47);
	REQUIRE(history.Latest().stage==AdmissionStage::Formation && history.Latest().contactOwner==14 &&
		history.Latest().failedSlot==80 && history.Latest().rosterFailure==7);
	const auto measuredStep=history.Latest().step;
	for (unsigned i=0;i<75;++i) REQUIRE(!schedule.Advance(.02f,false));
	REQUIRE(schedule.Expired() && !schedule.Settled() && history.Latest().step==measuredStep);
	REQUIRE(!IsCurrentAdmissionProbe(0,measuredStep) && history.First().step==2);
	history={}; // new visit (including rematch)
	REQUIRE(!history.First().step && !history.Latest().step);
	REQUIRE(history.Record(2,AdmissionStage::FixtureIdentity) && history.Latest().reason=="not_observed");
}

static void CheckCrewCombatCanPreemptWorkAndSettle() {
	REQUIRE(InCrewThreatRange(2.60f,.63f,0));
	REQUIRE(!InCrewThreatRange(0,5.85f,0)); // below the wall
	REQUIRE(!InCrewThreatRange(1.9f,0,1.9f));
	REQUIRE(!InCrewThreatRange(0,std::numeric_limits<float>::infinity(),0));
	REQUIRE(!InCrewThreatRange(std::numeric_limits<float>::quiet_NaN(),0,0));
	CrewPressureWindow pressure{};
	unsigned scans=0;
	bool visible=false;
	const auto read=[&](){++scans;return visible;};
	REQUIRE(!pressure.Tick(.02f,read) && scans==1); // blocked does not trigger defence
	visible=true;
	for (unsigned i=0;i<4;++i) REQUIRE(!pressure.Tick(.02f,read));
	for (unsigned i=0;i<4 && !pressure.Active();++i) pressure.Tick(.02f,read);
	REQUIRE(pressure.Active() && scans==2);
	for (unsigned i=0;i<40;++i) REQUIRE(pressure.Tick(.02f,read)); // true pressure holds past .58 s
	REQUIRE(scans>=7 && scans<=9); // no every-frame scan across the whole roster
	visible=false;
	REQUIRE(pressure.Tick(.02f,read)); // no immediate work/attack oscillation
	const unsigned before=scans;
	REQUIRE(pressure.Tick(std::numeric_limits<float>::quiet_NaN(),read) && before==scans);
	for (unsigned i=0;i<30;++i) pressure.Tick(.02f,read);
	REQUIRE(!pressure.Active());
	pressure={};
	REQUIRE(!pressure.Tick(.02f,read)); // a fresh crew / visit starts clear
}

static void CheckWithdrawalMenu() {
	constexpr EntityRef player{9,2};
	REQUIRE(IsWithdrawalForVisit(Outcome::Fighting,11,11,player,player));
	REQUIRE(!IsWithdrawalForVisit(Outcome::Fighting,11,10,player,player));
	REQUIRE(!IsWithdrawalForVisit(Outcome::Fighting,0,0,player,player));
	REQUIRE(!IsWithdrawalForVisit(Outcome::Fighting,11,11,player,{9,3}));
	REQUIRE(!IsWithdrawalForVisit(Outcome::Fighting,11,11,player,{8,2}));
	REQUIRE(!IsWithdrawalForVisit(Outcome::Preparing,11,11,player,player));
	REQUIRE(!IsWithdrawalForVisit(Outcome::DefendersWin,11,11,player,player));
	REQUIRE(!IsWithdrawalForVisit(Outcome::Draw,11,11,player,player));
	REQUIRE(!IsWithdrawalForVisit(Outcome::AttackersWithdrew,11,11,player,player));
	REQUIRE(!IsWithdrawalForVisit(Outcome::IntegrityLost,11,11,player,player));
	Round withdrawing;
	auto roster=AllAlive(1);
	REQUIRE(withdrawing.Start(11,Side::Attackers,roster));
	roster.step=2;
	roster.members[1].presence=Presence::Dead;
	roster.members[kAttackerCount].presence=Presence::Dead;
	REQUIRE(withdrawing.Observe(11,roster));
	REQUIRE(IsWithdrawalForVisit(withdrawing.State(),withdrawing.RoundId(),11,player,player));
	REQUIRE(withdrawing.Withdraw(11,Side::Attackers));
	REQUIRE(withdrawing.Attackers().remaining==143 && withdrawing.Defenders().remaining==95);
	REQUIRE(!withdrawing.Withdraw(11,Side::Attackers));
	Round finishedBeforeConfirm;
	REQUIRE(finishedBeforeConfirm.Start(12,Side::Attackers,AllAlive(1)));
	for (std::size_t i=kAttackerCount;i<kRosterSize;++i) roster.members[i].presence=Presence::Dead;
	REQUIRE(finishedBeforeConfirm.Observe(12,roster));
	REQUIRE(finishedBeforeConfirm.State()==Outcome::AttackersWin);
	REQUIRE(!IsWithdrawalForVisit(finishedBeforeConfirm.State(),finishedBeforeConfirm.RoundId(),12,player,player));
	REQUIRE(!finishedBeforeConfirm.Withdraw(12,Side::Attackers));
	WithdrawalConfirmEdge edge;
	REQUIRE(!edge.Accept(true,true,true)); // input that opened the menu cannot confirm
	REQUIRE(!edge.Accept(true,true,false));
	REQUIRE(!edge.Accept(true,false,false)); // release arms
	REQUIRE(!edge.Accept(false,false,false)); // focus loss disarms
	REQUIRE(!edge.Accept(true,true,true));   // held across reacquisition is not fresh
	REQUIRE(!edge.Accept(true,false,false));
	REQUIRE(edge.Accept(true,true,true));
	REQUIRE(!edge.Accept(true,true,true));   // one edge, one request
	for (int lang=0;lang<3;++lang) {
		int index=MoveWithdrawalMenuSelection(lang,lang,0,-1);
		REQUIRE(index==3);
		index=MoveWithdrawalMenuSelection(index,lang,0,-1);
		REQUIRE(index==4);
		REQUIRE(MoveWithdrawalMenuSelection(index,lang,0,-1)==5);
		REQUIRE(MoveWithdrawalMenuSelection(index,lang,1,0)==5);
		REQUIRE(MoveWithdrawalMenuSelection(5,lang,-1,0)==4);
		REQUIRE(MoveWithdrawalMenuSelection(5,lang,0,-1)==lang);
	}
	for (float width : {504.f,760.f}) for (float height : {432.f,518.f,540.f}) {
		const auto m=BuildWithdrawalMenuLayout(0,0,width,height);
		for (const auto box : {m.resume,m.offer,m.keepFighting,m.confirm}) {
			REQUIRE(box.w>0.f && box.h>0.f && box.x>=0.f && box.x+box.w<=width &&
				box.y>=0.f && box.y+box.h<=height-44.f);
			REQUIRE(box.Contains(box.x+box.w*.5f,box.y+box.h*.5f));
			REQUIRE(!box.Contains(box.x+box.w,box.y+box.h*.5f));
		}
		REQUIRE(m.resume.x+m.resume.w<m.offer.x);
		REQUIRE(m.keepFighting.x+m.keepFighting.w<m.confirm.x);
	}
}

static void CheckWithdrawalConfirmationPointer() {
	using Choice=WithdrawalChoice;
	const auto layout=BuildWithdrawalMenuLayout(32.f,24.f,630.f,490.f);
	const auto moved=BuildWithdrawalMenuLayout(35.f,24.f,630.f,490.f);
	WithdrawalConfirmation confirmation{};
	const auto tick=[&](WithdrawalInput input) { return confirmation.Update(input,Choice::Withdraw,layout); };
	const WithdrawalInput idle{true}, press{true,false,false,true,true,true,layout.confirm.x+12.f,layout.confirm.y+12.f};
	const WithdrawalInput held{true,false,false,true,false,true,press.x,press.y};
	const WithdrawalInput release{true,false,false,false,false,true,press.x,press.y};
	const WithdrawalInput keepRelease{true,false,false,false,false,true,layout.keepFighting.x+12.f,press.y};
	const WithdrawalInput dragAway{true,false,false,true,false,true,keepRelease.x,keepRelease.y};
	REQUIRE(tick(press)==Choice::None); // button inherited from entering the confirmation page
	REQUIRE(tick(release)==Choice::None);
	REQUIRE(tick(press)==Choice::None && confirmation.PressedOver()==Choice::Withdraw);
	REQUIRE(tick(held)==Choice::None && confirmation.PressedOver()==Choice::Withdraw);
	REQUIRE(tick(dragAway)==Choice::None && confirmation.PressedOver()==Choice::None);
	REQUIRE(tick(keepRelease)==Choice::None); // releasing on the opposite action cannot choose either
	REQUIRE(tick(press)==Choice::None && tick(idle)==Choice::None); // no valid position on release
	REQUIRE(tick(press)==Choice::None && tick(release)==Choice::Withdraw);
	REQUIRE(tick(release)==Choice::None); // one request only
	REQUIRE(tick(press)==Choice::None && tick({false})==Choice::None && tick(release)==Choice::None);
	REQUIRE(tick(press)==Choice::None);
	REQUIRE(confirmation.Update(release,Choice::Withdraw,moved)==Choice::None); // resized/repositioned UI
	REQUIRE(tick(idle)==Choice::None && tick(press)==Choice::None);
	auto mixed=held;
	mixed.confirmDown=mixed.confirmPressed=true;
	REQUIRE(tick(mixed)==Choice::None && tick(keepRelease)==Choice::None);
	REQUIRE(tick({true,true,true})==Choice::Withdraw); // keyboard or gamepad after release
	REQUIRE(tick({true,true,true})==Choice::None);
	REQUIRE(tick(idle)==Choice::None);
	auto keepPress=press;
	keepPress.x=keepRelease.x;
	REQUIRE(tick(keepPress)==Choice::None && confirmation.PressedOver()==Choice::KeepFighting);
	REQUIRE(tick(keepRelease)==Choice::KeepFighting);
	REQUIRE(tick(press)==Choice::None);
	confirmation={};
	REQUIRE(tick(release)==Choice::None); // round/page replacement cannot consume a previous mouse-down
	auto outsidePress=press;
	outsidePress.x=layout.confirm.x+layout.confirm.w+1.f;
	REQUIRE(tick(outsidePress)==Choice::None && tick(release)==Choice::None);
}

static void CheckVisitReleaseBeforeRematch() {
	using namespace IsekaiCastleBattle;
	const EntityRef player{10,4},oldFixture{640,2},reusedId{640,3};
	std::array<EntityRef,kRosterSize> roster{};
	roster[0]=player;
	for (std::size_t i=1;i<roster.size();++i) roster[i]={static_cast<std::uint32_t>(100+i),1};
	const std::array fixture{oldFixture,EntityRef{641,1},EntityRef{}};
	const auto aliveAfterClose=[&](EntityRef e) { return e==player || e==reusedId; };
	VisitReleaseReceipt receipt{};
	REQUIRE(!receipt.AllowsRematch());
	receipt.sameWorld=receipt.scopeReleased=receipt.playerReturned=true;
	receipt.roster=ObserveRetiredVisitRoots(roster,player,aliveAfterClose);
	REQUIRE(receipt.roster.checked==239 && receipt.roster.live==0);
	receipt.fixtures=ObserveRetiredVisitRoots(fixture,player,aliveAfterClose);
	REQUIRE(receipt.fixtures.checked==2 && !receipt.fixtures.live && !receipt.fixtures.firstLive.Valid());
	REQUIRE(!receipt.AllowsRematch());
	const std::array geometry{EntityRef{642,1}},masonry{EntityRef{643,1}},shots{EntityRef{644,1}};
	receipt.geometry=ObserveRetiredVisitRoots(geometry,player,aliveAfterClose);
	receipt.masonry=ObserveRetiredVisitRoots(masonry,player,aliveAfterClose);
	receipt.projectiles=ObserveRetiredVisitRoots(shots,player,aliveAfterClose);
	REQUIRE(!receipt.AllowsRematch()); // Roots retired, destination physics not handed back yet.
	receipt.campaignPhysicsReady=true;
	REQUIRE(receipt.AllowsRematch());
	for (auto flag : {&VisitReleaseReceipt::sameWorld,&VisitReleaseReceipt::scopeReleased,&VisitReleaseReceipt::playerReturned,
		&VisitReleaseReceipt::campaignPhysicsReady}) {
		receipt.*flag=false;
		REQUIRE(!receipt.AllowsRematch());
		receipt.*flag=true;
	}
	for (auto group : {&VisitReleaseReceipt::roster,&VisitReleaseReceipt::geometry,&VisitReleaseReceipt::fixtures,
		&VisitReleaseReceipt::masonry,&VisitReleaseReceipt::projectiles}) {
		(receipt.*group).live=1;
		REQUIRE(!receipt.AllowsRematch());
		(receipt.*group).live=0;
	}
	roster[1]={};
	receipt.roster=ObserveRetiredVisitRoots(roster,player,aliveAfterClose);
	REQUIRE(receipt.roster.checked==238 && !receipt.AllowsRematch());
	const auto residue=ObserveRetiredVisitRoots(fixture,player,[&](EntityRef e) { return e==oldFixture; });
	REQUIRE(residue.checked==2 && residue.live==1 && residue.firstLive==oldFixture);
	std::puts("Cloudbreak return gate: exact old generations and campaign handoff required for rematch.");
}

static void CheckBattleDirector() {
	using namespace IsekaiCastleBattle;
	using namespace IsekaiCastleMap;
	FrontPopulation front{};
	front.attackers=kAttackerCount; front.defenders=kDefenderCount; front.outsideAttackers=kAttackerCount;
	AssaultRoutes routes{};
	routes.planned.ladderGear={true,true};
	const auto roster=BuildRoster(Side::Attackers);
	const auto& guard=roster[kAttackerCount+13];
	REQUIRE(guard.role==Role::WallGuard);
	const FrontPresence deck{FrontPlace::Wall},air{FrontPlace::Transit};
	REQUIRE(ReadBattleDirector(front,routes,{}).focus==BattleFocus::Approach);
	routes.verified.gateOpen=true;
	auto frame=ReadBattleDirector(front,routes,{});
	REQUIRE(frame.focus==BattleFocus::OpenedFront);
	REQUIRE(!frame.AssignWallContact(guard,deck));
	REQUIRE(frame.EntryFor(roster[1],{},{})==Approach::Gate);
	front.wallAttackers=2;
	frame=ReadBattleDirector(front,routes,{});
	REQUIRE(frame.focus==BattleFocus::WallContact && frame.AssignWallContact(guard,deck));
	REQUIRE(!frame.AssignWallContact(guard,air));
	auto human=guard; human.player=true;
	REQUIRE(!frame.AssignWallContact(human,deck));
	front.courtAttackers=8;
	frame=ReadBattleDirector(front,routes,{});
	REQUIRE(frame.focus==BattleFocus::CourtyardContact && frame.wallThreat && frame.courtThreat);
	REQUIRE(frame.AssignWallContact(guard,deck)); // The open gates don't override the wall fight.
	REQUIRE(WallReliefContact({-15,kWallWalkY,-1},{-18,kWallWalkY,-1},true));
	REQUIRE(!WallReliefContact({-12.4f,kWallWalkY,-1},{-6.6f,kWallWalkY,-1},true));
	REQUIRE(!WallReliefContact({-15,kWallWalkY,-1},{-16,kCourtY,-1},true));
	for(std::size_t lane=0;lane<2;++lane) {
		const auto& route=kClimbingRoutes[lane];
		const Point cart{route.foot.x,kCourtY,kLadderStagingZ};
		const auto hull=GateApproachWork{cart,{0,kLadderCarryHalfY,kLadderCarryCenterZ},
			{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ}}.Footprint();
		const auto crew=KeepLadderCrewLanes(hull,cart);
		const auto transport=ReserveLadderMarchLane(hull,cart,route.foot);
		REQUIRE(transport.lower.z==hull.lower.z && transport.upper.z>crew.upper.z);
		REQUIRE(transport.lower.x<=cart.x-kLadderCrewX-.34f+1.e-5f && transport.upper.x>=cart.x+kLadderCrewX+.34f-1.e-5f);
		// A walk across the planned corridor can be outside today's nose,
		// but still intersects the transport domain. No actor is displaced.
		const float futureZ=(crew.upper.z+transport.upper.z)*.5f;
		const float pad=LadderApronRoute::Clearance;
		const Point a{transport.lower.x-pad-.25f,cart.y,futureZ}, b{transport.upper.x+pad+.25f,cart.y,futureZ};
		REQUIRE(!GatePathHits(a,b,crew,pad) && GatePathHits(a,b,transport,pad));
		const float rearZ=transport.lower.z-pad-.25f;
		REQUIRE(!GatePathHits({a.x,a.y,rearZ},{b.x,b.y,rearZ},transport,pad));
		for(const auto& slot:roster) if(slot.zone==LadderCompany(lane) && slot.side==Side::Attackers && slot.role==Role::EngineCrew) {
			const auto post=LadderSpareCrewPost(slot,lane,cart);
			REQUIRE(std::fabs(post.x-cart.x)>=3.14f && post.z<cart.z+kLadderCarryCenterZ-kLadderCarryHalfZ-1.f);
		}
	}
	std::puts("Cloudbreak director: verified openings, concurrent wall pressure and physical carriage clearance passed.");
}

static void CheckParallelAssault() {
	using namespace IsekaiCastleBattle;
	using namespace IsekaiCastleMap;
	LadderAssaultSplit split;
	LadderAssaultSplit::Candidates candidates{};
	const auto slots=BuildRoster(Side::Attackers);
	for (std::size_t i=0;i<candidates.size();++i) {
		const auto& slot=slots[i];
		const auto base=slot.zone==Zone::East ? kClimbingRoutes[1].foot :
			slot.zone==Zone::West ? kClimbingRoutes[0].foot : Point{};
		candidates[i]={{base.x,base.y,base.z-4.f-.3f*slot.formationIndex},true};
	}
	AssaultRoutes facts{};
	facts.planned.ladderGear={true,true};
	const auto states=[&]{return LadderAssaultSplit::States{
		ReadLadderAssaultState(facts,0,true),ReadLadderAssaultState(facts,1,true)};};
	split.Plan(states(),slots,candidates);
	REQUIRE((split.Counts()==std::array<unsigned,2>{0,0}));
	facts.verified.gateOpen=true; // Same order as the real round: the gate goes first.
	candidates[48].availableOutside=false; // Already on the contested ground throat.
	split.Plan(states(),slots,candidates);
	REQUIRE((split.Counts()==std::array<unsigned,2>{4,4}));
	REQUIRE(!split.Order(0,states()) && !split.Order(48,states()) && !split.Order(84,states()));
	const auto surviving=split.Order(49,states());
	REQUIRE(surviving==Approach::WestLadder);
	facts.verified.rubbleOpen=true;
	facts.verified.ladderGear={true,true};
	split.Plan(states(),slots,candidates);
	REQUIRE((split.Counts()==std::array<unsigned,2>{6,6}));
	{
		LadderAscentPressure pressure;
		REQUIRE(!pressure.Observe(true,0,1,0.f));
		REQUIRE(!pressure.Observe(true,0,2,2.f));
		REQUIRE(pressure.Observe(true,0,3,2.f));
		REQUIRE(!pressure.Observe(true,1,4,1.f)); // actual arrival, not time or just a new order
		REQUIRE(pressure.Observe(true,1,7,1.f));
		REQUIRE(!pressure.Observe(true,1,7,LadderAscentPressure::WoundWindow));
		REQUIRE(pressure.Observe(true,1,10,.1f));
		REQUIRE(!pressure.Observe(false,1,10,.1f));
		REQUIRE(!pressure.Observe(true,0,0,.1f)); // new dock or new round

		auto busy=split;
		busy.Plan(states(),slots,candidates,{true,false});
		REQUIRE((busy.Counts()==std::array<unsigned,2>{6,6})); // never pull assigned climbers
		auto afterFirstGroup=candidates;
		for (std::size_t i=0;i<candidates.size();++i)
			if (busy.Order(i,states())==Approach::WestLadder) afterFirstGroup[i].availableOutside=false;
		busy.Plan(states(),slots,afterFirstGroup,{true,false});
		REQUIRE((busy.Counts()==std::array<unsigned,2>{2,6}));
		busy.Plan(states(),slots,afterFirstGroup);
		REQUIRE((busy.Counts()==std::array<unsigned,2>{6,6}));
	}
	std::array<unsigned,4> payments{};
	const auto director=ReadBattleDirector({},facts,{});
	for (std::size_t i=1;i<candidates.size();++i) if (slots[i].role==Role::Assault) {
		const auto marching=slots[i].zone==Zone::West ? Approach::Rubble : Approach::Gate;
		const auto order=director.EntryFor(slots[i],marching,{},split.Order(i,states()));
		REQUIRE(order);
		++payments[static_cast<std::size_t>(*order)];
	}
	REQUIRE(payments[0]==6 && payments[1]==6 && payments[2]>40 && payments[3]>20);
	REQUIRE(director.EntryFor(slots[48],Approach::Gate,{},split.Order(48,states()))==Approach::Gate);
	facts.planned.ladderGear[0]=false;
	REQUIRE(!split.Order(49,states())); // Closed route releases even before the next planning tick.
	split.Plan(states(),slots,candidates);
	REQUIRE((split.Counts()==std::array<unsigned,2>{0,6}));
	facts.verified.ladderGear[1]=false;
	facts.stalledLadders[1]=true;
	split.Plan(states(),slots,candidates);
	REQUIRE((split.Counts()==std::array<unsigned,2>{0,0}));
	candidates={};
	candidates[49]={{kClimbingRoutes[0].foot.x,kClimbingRoutes[0].foot.y,kClimbingRoutes[0].foot.z},true};
	facts.planned.ladderGear[0]=true;
	split.Plan(states(),slots,candidates);
	REQUIRE(!split.Order(49,states())); // No token squad is dragged away at low strength.
	std::puts("Cloudbreak tactical assault: gate-first replay, both flanks, ground commitment, lost front and endgame passed (pure).");
}

static void CheckClosingWallAssault() {
	using namespace IsekaiCastleBattle;
	FrontPopulation fromPlay{};
	fromPlay.attackers=5; fromPlay.defenders=29;
	fromPlay.outsideAttackers=4; fromPlay.courtAttackers=1; fromPlay.wallDefenders=29;
	REQUIRE(!NeedsClosingWallAssault(fromPlay,23.f));
	REQUIRE(NeedsClosingWallAssault(fromPlay,24.f));
	fromPlay.transitingAttackers=1;
	REQUIRE(!NeedsClosingWallAssault(fromPlay,24.f));
	fromPlay.transitingAttackers=0;
	fromPlay.wallAttackers=1;
	REQUIRE(!NeedsClosingWallAssault(fromPlay,24.f) && HasClosingWallFront(fromPlay));
	--fromPlay.wallDefenders;
	++fromPlay.courtDefenders;
	REQUIRE(!HasClosingWallFront(fromPlay));
	const float blocked=std::numeric_limits<float>::infinity();
	const auto measured=[blocked](std::size_t actor) -> std::optional<std::array<float,2>> {
		if (actor==49) return std::array<float,2>{blocked,40.f};
		if (actor==97) return std::array<float,2>{64.f,100.f};
		return {}; // Player, crew still at work, already committed, or absent.
	};
	REQUIRE(!SelectClosingWallAssault({false,false},measured));
	REQUIRE((SelectClosingWallAssault({true,true},measured)==ClosingWallAssignment{49,1}));
	REQUIRE((SelectClosingWallAssault({true,false},measured)==ClosingWallAssignment{97,0}));
	std::puts("Cloudbreak closing assault: wall-only stalemate, actual route costs and closed-link recovery passed (pure).");
}

static void CheckLostSoldierStopsWithoutAwardingKill() {
	using namespace IsekaiCastleBattle;
	static_assert(!BelowBattlefieldFloor(kBattlefieldSafetyFloorY));
	static_assert(LivingRosterPresence(-12.25f,false)==Presence::BelowBattlefield);
	static_assert(LivingRosterPresence(-12.25f,true)==Presence::Alive); // player follows the original withdrawal flow
	static_assert(LivingRosterPresence(-11.99f,false)==Presence::Alive);
	// Check the actual owned ground grids that use this safety boundary. A
	// heightfield triangle cannot go below the minimum of its own vertices.
	using IsekaiSiegeTestMaps::Map;
	for (const auto map:{Map::Original,Map::Castle,Map::City}) {
		const auto profile=IsekaiSiegeTestMaps::ProfileFor(map);
		const float radius=IsekaiSiegeTestMaps::HalfSpan(profile.core);
		for (unsigned z=0;z<profile.core;++z) for (unsigned x=0;x<profile.core;++x) {
			const float step=IsekaiCastleMap::kFieldSpacing;
			const float y=IsekaiSiegeTestMaps::Height(map,x*step-radius,profile.centerZ+z*step-radius);
			REQUIRE(std::isfinite(y) && !BelowBattlefieldFloor(y));
		}
	}
	for (const auto lostSide:{Side::Attackers,Side::Defenders}) {
		const std::size_t first=lostSide==Side::Attackers ? 0 : kAttackerCount;
		const std::size_t last=lostSide==Side::Attackers ? kAttackerCount-1 : kRosterSize-1;
		const auto remaining=[&](const Round& battle) {
			return lostSide==Side::Attackers ? battle.Attackers().remaining : battle.Defenders().remaining;
		};
		const auto original=AllAlive(100,3);
		Round battle;
		REQUIRE(battle.Start(41,lostSide,original));
		auto end=original;
		++end.step;
		for (auto actor=first;actor<last;++actor) end.members[actor].presence=Presence::Dead;
		REQUIRE(battle.Observe(41,end) && remaining(battle)==1 && !battle.Finished());
		const auto witness=end.members[last].member;
		end.members[last].presence=LivingRosterPresence(-12.25f,false);
		REQUIRE(!battle.Observe(41,end) && !battle.Finished()); // stale observations don't abort the live round
		++end.step;
		REQUIRE(!battle.Observe(40,end) && !battle.Finished());
		REQUIRE(!battle.Observe(41,end) && battle.Finished() && battle.State()==Outcome::IntegrityLost);
		REQUIRE(battle.BelowBattlefieldMember()==witness && remaining(battle)==1);
		REQUIRE(battle.DecisionStep()==102 && battle.LastVerifiedStep()==101 && !CanRematch(battle.State()));
		const auto restored=AllAlive(1,4);
		REQUIRE(battle.Retry(42,lostSide,restored) && !battle.BelowBattlefieldMember().Valid());
		REQUIRE(!battle.Observe(41,end) && battle.State()==Outcome::Fighting);
		auto rosterMismatch=restored;
		++rosterMismatch.step;
		rosterMismatch.members[last]={witness,Presence::BelowBattlefield};
		REQUIRE(!battle.Observe(42,rosterMismatch) && battle.State()==Outcome::IntegrityLost);
		REQUIRE(!battle.BelowBattlefieldMember().Valid()); // a replaced generation is not reported as a native fall
		Round validDeath;
		REQUIRE(validDeath.Start(43,lostSide,original));
		end.members[last].presence=Presence::Dead; // a real death may finish the round even at a low height
		REQUIRE(validDeath.Observe(43,end) && remaining(validDeath)==0 && !validDeath.BelowBattlefieldMember().Valid());
		REQUIRE(validDeath.State()==(lostSide==Side::Attackers ? Outcome::DefendersWin : Outcome::AttackersWin));
	}
	std::puts("Siege lost soldier: all three ground grids, stale/foreign samples, normal death and non-scoring abort passed (pure).");
}

int main() {
	CheckAttackSupportRelay();
	CheckWithdrawalConfirmationPointer();
	CheckRoster();
	CheckSiegeUniforms();
	CheckDefenderTrial();
	CheckApproaches();
	CheckRound();
	CheckLostSoldierStopsWithoutAwardingKill();
	CheckFallenPlayerKeepsRoundAndOwnsExit();
	CheckRecap();
	CheckWithdrawalMenu();
	CheckRecapAssets();
	CheckRecapPointer();
	CheckSettlementSnapshot();
	CheckNativeOwnerAndLayeredTargets();
	CheckSplitDeckAcquisition();
	CheckStationaryRangedAcquisition();
	CheckCrewReliefScope();
	CheckEngineeringCapacityAfterCrewLoss();
	CheckLadderReliefPair();
	CheckCrewCombatCanPreemptWorkAndSettle();
	CheckRouteBoardAndUseOwnership();
	CheckAdmissionGateAndSurface();
	CheckOpeningCannotLeakACandidateStep();
	CheckGateRechecksAfterWholeLiveWorkHullLeaves();
	CheckAdmissionRetriesDoNotRunEveryStep();
	CheckAdmissionFailureHistoryIsEvidenceOnly();
	CheckTravelDoesNotReplayCampaignOrArenaMotion();
	CheckArenaRematchRebindsTheStrategicProjection();
	CheckVisitReleaseBeforeRematch();
	CheckBattleDirector();
	CheckParallelAssault();
	CheckClosingWallAssault();
	std::puts("Castle roster, round, approach, and settlement rules passed (pure, no game or engine).");
	return 0;
}
