#include "../../IsekaiCastleVisitRelease.h"
#include "../../IsekaiCastleRecap.h"
#include "../../IsekaiCastleRecoveryFeedback.h"
#include "../../IsekaiCampaignOutcomePresentation.h"
#include "../../ScenePhysicsPublication.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string_view>

using namespace IsekaiCastleBattle;

static unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { \
	std::fprintf(stderr,"siege release:%d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); \
} } while (false)

int main() {
	{
		using namespace std::literals;
		const std::array words{
			std::array{"可重试"sv,"请等待"sv,"存档"sv,"再从竞技场入口"sv,"仍在"sv},
			std::array{"You can retry"sv,"Please wait"sv,"Load a save"sv,"relaunch the arena"sv,"Still at"sv},
			std::array{"再試行"sv,"お待ちください"sv,"セーブ"sv,"闘技場を起動し直し"sv,"入口にいます"sv}};
		for (std::size_t lang=0;lang<words.size();++lang) {
			const auto text=[=](const char* zh,const char* en,const char* ja) { return std::array{zh,en,ja}[lang]; };
			const auto mentions=[&](const char* copy,std::size_t index) { return std::string_view(copy).find(words[lang][index])!=std::string_view::npos; };
			CHECK(mentions(ReturnRecoveryText(VisitReturnStatus::Returned,false,true,text),0));
			CHECK(!mentions(ReturnRecoveryText(VisitReturnStatus::Returned,false,false,text),0));
			for (const bool saved:{false,true}) {
				CHECK(mentions(ReturnRecoveryText(VisitReturnStatus::AwaitingDestination,saved,true,text),1));
				CHECK(!mentions(ReturnRecoveryText(VisitReturnStatus::AwaitingDestination,saved,true,text),3));
			}
			CHECK(mentions(ReturnRecoveryText(VisitReturnStatus::Unverified,false,true,text),3));
			CHECK(!mentions(ReturnRecoveryText(VisitReturnStatus::Unverified,false,true,text),2));
			CHECK(mentions(ReturnRecoveryText(VisitReturnStatus::Unverified,true,true,text),2));
			VisitMountRollbackReceipt mount{};
			mount.sameWorld=mount.scopeReleased=mount.preparationReleased=mount.mapReleased=mount.campaignRetained=true;
			CHECK(mentions(MountRollbackRecoveryText(mount,false,text),4));
			CHECK(mentions(MountRollbackRecoveryText(mount,false,text),0));
			mount.roots.live=1;
			CHECK(!mentions(MountRollbackRecoveryText(mount,false,text),0));
			CHECK(mentions(MountRollbackRecoveryText(mount,false,text),3));
		}
	}
	{
		using namespace IsekaiCampaignOutcomePresentation;
		Inbox<unsigned> outcomes;
		const bool strategic=OnCampaignMap(true,false,false);
		CHECK(strategic && !OnCampaignMap(true,true,false) && !OnCampaignMap(false,false,false));
		CHECK(!OnCampaignMap(true,false,true));
		const auto paint=[&](bool world,bool localBusy=false,bool panel=false) {
			return outcomes.Read(CanPresent(world,localBusy,panel));
		};
		const auto tick=[&](float seconds,bool world,bool localBusy=false,bool panel=false) {
			outcomes.Advance(CanPresent(world,localBusy,panel),seconds);
		};
		outcomes.Post(1u,3.6f); // committed road dispute while the arena is active
		tick(80.f,false);
		CHECK(!paint(false) && !paint(true));
		tick(2.f,strategic,true); // protected return/withdrawal toast
		CHECK(!paint(true,true) && !paint(true));
		tick(10.f,strategic,false,true); // both the arena menu and arrival HUD gate this way
		CHECK(!paint(true,false,true) && !paint(true));
		tick(.1f,strategic);
		CHECK(paint(true) && *paint(true)==1u);
		outcomes.Post(2u,2.f);
		tick(1.f,true);
		tick(80.f,false); // another pending or active visit can interrupt an outcome mid-display
		CHECK(!paint(false) && paint(true) && *paint(true)==1u);
		tick(2.f,true);
		CHECK(paint(true) && *paint(true)==1u);
		tick(1.f,true);
		CHECK(paint(true) && *paint(true)==2u);
		tick(2.f,true);
		CHECK(!paint(true));
		tick(2.f,true);
		CHECK(!paint(true)); // no duplicate delivery after expiry
		outcomes.Post(1u,1.f);
		tick(0.f,true);
		for (unsigned i=2u;i<=Inbox<unsigned>::kPendingLimit+2u;++i) outcomes.Post(i,1.f);
		CHECK(paint(true) && *paint(true)==1u); // overflow never evicts what's being read
		tick(1.f,true);
		CHECK(paint(true) && *paint(true)==3u);
		outcomes.Reset();
		outcomes.Post(99u,0.f);
		outcomes.Post(100u,std::numeric_limits<float>::quiet_NaN());
		tick(.1f,true);
		CHECK(!paint(true));
	}
	constexpr EntityRef campaignPlayer{17,3},otherGeneration{17,4},unrelated{44,1};
	constexpr std::uint64_t beforeEntry=314,atReturn=375;
	CHECK(IsVisitOwnedTransient(campaignPlayer,campaignPlayer,315,beforeEntry,atReturn));
	CHECK(IsVisitOwnedTransient(campaignPlayer,campaignPlayer,375,beforeEntry,atReturn));
	CHECK(!IsVisitOwnedTransient(campaignPlayer,campaignPlayer,314,beforeEntry,atReturn));
	CHECK(!IsVisitOwnedTransient(campaignPlayer,campaignPlayer,313,beforeEntry,atReturn));
	CHECK(!IsVisitOwnedTransient(campaignPlayer,campaignPlayer,376,beforeEntry,atReturn));
	CHECK(!IsVisitOwnedTransient(otherGeneration,campaignPlayer,340,beforeEntry,atReturn));
	CHECK(!IsVisitOwnedTransient(unrelated,campaignPlayer,340,beforeEntry,atReturn));
	CHECK(!IsVisitOwnedTransient({}, {},340,beforeEntry,atReturn));
	CHECK(MatchesReturnAnchor(0,0,0) && MatchesReturnAnchor(.004f,.004f,.004f));
	CHECK(!MatchesReturnAnchor(0,2.f,0));
	CHECK(!MatchesReturnAnchor(.009f,.009f,0));
	CHECK(!MatchesReturnAnchor(0,(std::numeric_limits<float>::quiet_NaN)(),0));

	VisitReleaseReceipt release{};
	release.sameWorld=release.scopeReleased=release.playerReturned=true;
	release.roster.checked=kRosterSize-1;
	release.geometry.checked=100;
	release.fixtures.checked=8;
	release.masonry.checked=2;
	CHECK(!release.AllowsRematch()); // ECS-only retirement cannot queue the next battle.
	CHECK(!HasReturnedScenePhysics(true,true,10,10));
	CHECK(!HasReturnedScenePhysics(false,true,10,11));
	CHECK(!HasReturnedScenePhysics(false,false,10,10));
	CHECK(!HasReturnedScenePhysics(true,false,0,0));
	CHECK(!HasReturnedScenePhysics(true,true,0,11));
	CHECK(HasReturnedScenePhysics(true,false,10,10)); // staged, never published to the arena backend
	release.campaignPhysicsReady=HasReturnedScenePhysics(true,true,10,11);
	CHECK(release.AllowsRematch());
	{
		using Hold = ArenaCommandHold;
		const auto ready=VisitReentryState::Ready;
		CHECK(ReadArenaCommandHold(ready,false,EntryRoute::None,false)==Hold::None);
		CHECK(ReadArenaCommandHold(ready,true,EntryRoute::ArenaMenu,false)==Hold::PreparingSiege);
		CHECK(ReadArenaCommandHold(ready,true,EntryRoute::RecapRematch,false)==Hold::PreparingSiege);
		CHECK(ReadArenaCommandHold(ready,true,EntryRoute::None,true)==Hold::InSiege);
		CHECK(ReadArenaCommandHold(ready,false,EntryRoute::ArenaMenu,false)==Hold::None); // stale world reservation
		CHECK(ReadArenaCommandHold(ready,false,EntryRoute::None,true)==Hold::None); // stale mounted visit
		CHECK(ReadArenaCommandHold(ready,true,EntryRoute::None,false)==Hold::None); // reservation not yet published
	}
	{
		VisitReentryInterlock returnGate;
		VisitReleaseReceipt late=release;
		late.campaignPhysicsReady=false;
		CHECK(late.ReleasedArena() && !late.AllowsRematch());
		returnGate.ObserveReturn(8,301,late,true,campaignPlayer,true,10);
		CHECK(returnGate.State(8)==VisitReentryState::AwaitingDestination && !returnGate.AllowsEntry(8));
		const auto commandHold=[&](std::uint64_t world) {
			return ReadArenaCommandHold(returnGate.State(world),false,EntryRoute::None,false);
		};
		CHECK(commandHold(8)==ArenaCommandHold::Returning && commandHold(9)==ArenaCommandHold::None);
		CHECK(returnGate.AwaitedVisit(8)==301 && returnGate.AwaitedVisit(9)==0);
		CHECK(!returnGate.CompleteDestination(9,301,campaignPlayer,true,11));
		CHECK(!returnGate.CompleteDestination(8,302,campaignPlayer,true,11));
		CHECK(!returnGate.CompleteDestination(8,301,otherGeneration,true,11));
		CHECK(!returnGate.CompleteDestination(8,301,campaignPlayer,false,11));
		CHECK(!returnGate.CompleteDestination(8,301,campaignPlayer,true,10));
		CHECK(returnGate.CompleteDestination(8,301,campaignPlayer,true,11));
		CHECK(returnGate.AllowsEntry(8) && !returnGate.AwaitedVisit(8));
		CHECK(commandHold(8)==ArenaCommandHold::None);
		CHECK(!returnGate.CompleteDestination(8,301,campaignPlayer,true,11));

		returnGate.ObserveReturn(8,302,late,true,campaignPlayer,false,11);
		CHECK(!returnGate.CompleteDestination(8,301,campaignPlayer,true,11));
		CHECK(returnGate.CompleteDestination(8,302,campaignPlayer,true,11)); // cancelled before publishing arena physics

		returnGate.ObserveReturn(8,303,late,false,campaignPlayer,true,11);
		CHECK(returnGate.State(8)==VisitReentryState::CleanupFailed && !returnGate.AllowsEntry(8));
		CHECK(commandHold(8)==ArenaCommandHold::CleanupUnverified && commandHold(9)==ArenaCommandHold::None);
		returnGate.ObserveReturn(8,304,late,true,campaignPlayer,true,11);
		CHECK(!returnGate.CompleteDestination(8,303,campaignPlayer,true,12) && !returnGate.AwaitedVisit(8));
		CHECK(returnGate.AllowsEntry(9));

		VisitReentryInterlock residual;
		late.combatProjectiles.live=1;
		residual.ObserveReturn(8,305,late,true,campaignPlayer,true,12);
		CHECK(residual.State(8)==VisitReentryState::CleanupFailed);
		CHECK(!residual.CompleteDestination(8,305,campaignPlayer,true,13));
	}

	{
		using Status=VisitReturnStatus;
		constexpr ScenePhysicsPublication early{8,11,4}; // backend changed before the authored map committed
		constexpr ScenePhysicsPublication destination{8,11,5};
		CHECK(!ScenePhysicsPublication{}.Matches(destination));
		CHECK(!early.Matches(destination)); // same scene and physics visit alone are insufficient
		CHECK(destination.Matches(destination));
		CHECK(!destination.Matches({9,11,5}) && !destination.Matches({8,12,5}));
		CHECK((ScenePhysicsPublication{8,11,0}.Matches({8,11,0}))); // non-authored campaign
		CHECK(!destination.Matches({8,11,0}));
		using Backend=PhysicsBackendPreference;
		ScenePhysicsVisitState physics;
		CHECK(!physics.CanReuse("OverworldMap",Backend::KinematicFallback,true,false));
		CHECK(!physics.PublishPrepared({},8,4,true));
		physics.BeginVisit("OverworldMap",Backend::KinematicFallback);
		const auto strategic=physics.Current(8,4);
		CHECK(physics.CanReuse("OverworldMap",Backend::KinematicFallback,true,false));
		CHECK(!physics.CanReuse("OverworldMap",Backend::KinematicFallback,true,true));
		CHECK(!physics.CanReuse("OverworldMap",Backend::KinematicFallback,false,false));
		CHECK(!physics.CanReuse("OverworldMap",Backend::Jolt,true,false));
		CHECK(!physics.CanReuse("Castle",Backend::KinematicFallback,true,false));
		CHECK(!physics.PublishPrepared(strategic,8,4,false));
		CHECK(!physics.PublishPrepared(strategic,8,5,true)); // authored commit changed during staging
		CHECK(!physics.PublishPrepared(strategic,9,4,true)); // ECS world was replaced
		CHECK(physics.PublishPrepared(strategic,8,4,true));
		using Residence=CampaignOverworldResidence;
		CHECK(physics.CanReturnToOverworld(strategic,true,true,Residence::AuthoredScene));
		CHECK(!physics.CanReturnToOverworld(strategic,true,true,Residence::Unavailable));
		CHECK(!physics.CanReturnToOverworld(strategic,true,true,Residence::LegacyProjection));
		CHECK(!physics.CanReturnToOverworld(strategic,false,true,Residence::AuthoredScene));
		CHECK(!physics.CanReturnToOverworld(strategic,true,false,Residence::AuthoredScene));
		CHECK(!physics.CanReturnToOverworld(physics.Current(8,5),true,true,Residence::AuthoredScene));
		physics.BeginVisit("Castle",Backend::KinematicFallback);
		CHECK(!physics.published.Matches(strategic) && !physics.PublishPrepared(strategic,8,4,true));
		const auto castle=physics.Current(8,5);
		CHECK(physics.PublishPrepared(castle,8,5,true));
		CHECK(!physics.CanReturnToOverworld(castle,true,true,Residence::AuthoredScene));
		physics.BeginVisit("OverworldMap",Backend::KinematicFallback);
		CHECK(!physics.PublishPrepared(strategic,8,4,true)); // same map on return is not the old visit
		CHECK(!physics.PublishPrepared(castle,8,5,true));
		const auto returned=physics.Current(8,6);
		CHECK(physics.PublishPrepared(returned,8,6,true));
		physics.Retire();
		CHECK(!physics.published.Matches(returned) && !physics.PublishPrepared(returned,8,6,true));
		physics.BeginVisit("OverworldMap",Backend::KinematicFallback);
		CHECK(!physics.PublishPrepared(returned,8,6,true));
		const auto legacy=physics.Current(8,0);
		CHECK(physics.PublishPrepared(legacy,8,0,true));
		CHECK(physics.CanReturnToOverworld(legacy,true,true,Residence::LegacyProjection));
		CHECK(!physics.CanReturnToOverworld(legacy,true,true,Residence::AuthoredScene));
		auto receipt=release;
		receipt.campaignPhysicsReady=HasReturnedScenePhysics(early.Matches(destination),true,10,11);
		VisitReentryInterlock gate;
		CHECK(gate.ObserveReturn(8,601,receipt,true,campaignPlayer,true,10)==Status::AwaitingDestination);
		CHECK(!gate.AllowsEntry(8) && gate.AwaitedVisit(8)==601);
		CHECK(gate.ObserveReturn(8,601,receipt,true,campaignPlayer,true,10)==Status::AwaitingDestination);
		CHECK(gate.ObserveReturn(8,602,receipt,true,campaignPlayer,true,10)==Status::Unverified);
		CHECK(gate.ObserveReturn(8,602,receipt,false,campaignPlayer,true,10)==Status::Unverified);
		CHECK(gate.AwaitedVisit(8)==601); // A stale failure cannot overwrite the active return.
		CHECK(!gate.CompleteDestination(8,601,campaignPlayer,early.Matches(destination),11));
		CHECK(!gate.CompleteDestination(8,601,campaignPlayer,destination.Matches(destination),10));
		ConfirmedRematch none{};
		CHECK(gate.CompleteDestination(8,601,campaignPlayer,destination.Matches(destination),11,&none) &&
			gate.AllowsEntry(8) && !none.Valid()); // cancelled deployment / ordinary Return never requeues
		CHECK(!gate.CompleteDestination(8,601,campaignPlayer,true,11));
		receipt.campaignPhysicsReady=HasReturnedScenePhysics(destination.Matches(destination),true,10,11);
		CHECK(gate.ObserveReturn(8,603,receipt,true,campaignPlayer,true,10)==Status::Returned);
		CHECK(gate.ObserveReturn(8,604,receipt,false,campaignPlayer,true,10)==Status::Unverified);
		CHECK(gate.State(8)==VisitReentryState::CleanupFailed);
		CHECK(gate.ObserveReturn(8,605,receipt,true,campaignPlayer,true,10)==Status::Unverified);
		CHECK(gate.ObserveReturn(0,605,receipt,true,campaignPlayer,true,10)==Status::Unverified);
		VisitReentryInterlock bad;
		receipt.masonry.live=1;
		CHECK(bad.ObserveReturn(8,606,receipt,true,campaignPlayer,true,10)==Status::Unverified);
		CHECK(!bad.AllowsEntry(8) && !bad.CompleteDestination(8,606,campaignPlayer,true,11));
	}

	{
		using IsekaiSiegeTestMaps::Map;
		constexpr ConfirmedRematch city{8,401,campaignPlayer,66,NextRecapSide(Side::Attackers,RecapChoice::OtherSide),Map::City};
		static_assert(city.Valid() && city.side==Side::Defenders);
		auto late=release;
		late.campaignPhysicsReady=false;
		VisitReentryInterlock gate;
		ConfirmedRematch handedOff{};
		CHECK(!gate.RememberRematch(city)); // No closed visit: cannot manufacture a rematch.
		gate.ObserveReturn(8,401,release,true,campaignPlayer,true,90);
		CHECK(gate.AllowsEntry(8) && !gate.RememberRematch(city)); // Synchronous return uses the ordinary queue directly.
		gate.ObserveReturn(8,401,late,true,campaignPlayer,true,90);
		auto stale=city;
		stale.world=9;
		CHECK(!gate.RememberRematch(stale));
		stale=city;
		stale.visit++;
		CHECK(!gate.RememberRematch(stale));
		stale=city;
		stale.player=otherGeneration;
		CHECK(!gate.RememberRematch(stale));
		stale=city;
		stale.map=static_cast<Map>(255);
		CHECK(!gate.RememberRematch(stale));
		CHECK(gate.RememberRematch(city));
		stale=city;
		stale.map=Map::Original;
		CHECK(!gate.RememberRematch(stale)); // The first confirmed selection owns the request.
		CHECK(gate.HasRematch(8,campaignPlayer) && !gate.HasRematch(9,campaignPlayer) && !gate.HasRematch(8,otherGeneration));
		CHECK(!gate.CompleteDestination(8,401,campaignPlayer,true,90,&handedOff) && !handedOff.Valid());
		CHECK(!gate.CompleteDestination(9,401,campaignPlayer,true,91,&handedOff) && !handedOff.Valid());
		CHECK(!gate.CompleteDestination(8,401,otherGeneration,true,91,&handedOff) && !handedOff.Valid());
		CHECK(gate.CompleteDestination(8,401,campaignPlayer,true,91,&handedOff) && handedOff.Valid());
		CHECK(handedOff.map==Map::City && handedOff.side==Side::Defenders && handedOff.arenaNode==66 &&
			handedOff.world==8 && handedOff.visit==401 && handedOff.player==campaignPlayer && gate.AllowsEntry(8));
		CHECK(!gate.CompleteDestination(8,401,campaignPlayer,true,91,&handedOff) && !handedOff.Valid());

		gate.ObserveReturn(8,401,late,true,campaignPlayer,true,90);
		CHECK(gate.RememberRematch(city) && !gate.CancelRematch(8,otherGeneration));
		const auto cancelled=gate.CancelRematch(8,campaignPlayer);
		CHECK(cancelled && cancelled->map==Map::City && !gate.CancelRematch(8,campaignPlayer) && !gate.AllowsEntry(8));
		CHECK(gate.CompleteDestination(8,401,campaignPlayer,true,91,&handedOff) && !handedOff.Valid() && gate.AllowsEntry(8));

		gate.ObserveReturn(8,401,late,true,campaignPlayer,true,90);
		CHECK(gate.RememberRematch(city));
		gate.ObserveRelease(8,401,false);
		CHECK(!gate.HasRematch(8,campaignPlayer) && !gate.RememberRematch(city));
		CHECK(!gate.CompleteDestination(8,401,campaignPlayer,true,91,&handedOff) && !gate.AllowsEntry(8));
	}

	constexpr EntityRef oldShot{61,5},newShot{61,6};
	constexpr std::array roots{oldShot,campaignPlayer};
	release.combatProjectiles=ObserveRetiredVisitRoots(roots,campaignPlayer,[&](auto live) {
		return live==oldShot || live==campaignPlayer;
	});
	CHECK(release.combatProjectiles.checked==1 && release.combatProjectiles.firstLive==oldShot);
	CHECK(!release.AllowsRematch());

	VisitReentryInterlock entry;
	CHECK(entry.AllowsEntry(8));
	entry.ObserveRelease(8,301,release.AllowsRematch());
	CHECK(!entry.AllowsEntry(8)); // also when the old travel/event UI state is gone
	CHECK(entry.AllowsEntry(9));
	entry.ObserveRelease(0,301,false);
	entry.ObserveRelease(9,0,false);
	CHECK(!entry.AllowsEntry(8) && entry.AllowsEntry(9));
	entry.ObserveRelease(9,302,true);
	CHECK(!entry.AllowsEntry(8) && entry.AllowsEntry(9)); // a different release can't unlock this world

	release.combatProjectiles=ObserveRetiredVisitRoots(roots,campaignPlayer,[&](auto live) { return live==newShot; });
	CHECK(release.combatProjectiles.checked==1 && release.combatProjectiles.live==0 && release.AllowsRematch());
	release.preset=RosterPreset::DefenderTrial;
	CHECK(!release.AllowsRematch()); // cannot relabel a 240-member muster as a trial
	release.roster.checked=kDefenderTrialAttackerCount+kDefenderCount-1;
	CHECK(release.AllowsRematch());
	release.preset=static_cast<RosterPreset>(255);
	CHECK(!release.AllowsRematch());

	VisitMountRollbackReceipt rollback{};
	CHECK(!rollback.AllowsRetry());
	rollback.sameWorld=rollback.scopeReleased=rollback.preparationReleased=true;
	rollback.mapReleased=rollback.campaignRetained=true;
	CHECK(rollback.AllowsRetry()); // failure before any stable root was allocated
	constexpr std::array partial{EntityRef{400,1},campaignPlayer,EntityRef{},EntityRef{401,2}};
	rollback.roots=ObserveRetiredVisitRoots(partial,campaignPlayer,[](auto id) { return id==EntityRef{401,3}; });
	CHECK(rollback.roots.checked==2 && rollback.AllowsRetry()); // the new generation is not ours
	rollback.roots=ObserveRetiredVisitRoots(partial,campaignPlayer,[](auto id) { return id==EntityRef{401,2}; });
	CHECK(rollback.roots.live==1 && !rollback.AllowsRetry());
	rollback.roots={};
	for (auto flag:{&VisitMountRollbackReceipt::sameWorld,&VisitMountRollbackReceipt::scopeReleased,
		&VisitMountRollbackReceipt::preparationReleased,&VisitMountRollbackReceipt::mapReleased,
		&VisitMountRollbackReceipt::campaignRetained}) {
		rollback.*flag=false;
		CHECK(!rollback.AllowsRetry());
		rollback.*flag=true;
	}
	std::printf("siege visit release: %u scoped cleanup/reentry source checks\n",checks);
}
