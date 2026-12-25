#include "../../IsekaiCastleCurtainArt.h"
#include "../../IsekaiCastleFixedStation.h"
#include "../../IsekaiCastleCinderDeployment.h"
#include "../../IsekaiCastleBattleHud.h"
#include "../../IsekaiCastleAssaultFlow.h"
#include "../../IsekaiCastleSiegeAim.h"
#include "../../IsekaiHighridgeBatteryRelief.h"
#include "../../IsekaiCastleFieldCover.h"
#include "../../IsekaiSiegeTestMaps.h"
#include "../../IsekaiSiegeTestSelection.h"
#include "../../IsekaiSiegeDrillPolicy.h"
#include "../../IsekaiWorldUnits.h"

#include <cstdlib>
#include <iostream>
#include <limits>

using namespace IsekaiCastleMap;

static unsigned checks=0;
#define CHECK(expr) do { ++checks; if (!(expr)) { std::cerr << __LINE__ << ": " << #expr << '\n'; std::exit(1); } } while(false)

int main() {
	using namespace IsekaiSiegeTestMaps;
	CHECK(Parse(L"castle")==Map::Castle && Parse(L"city")==Map::City);
	CHECK(Parse(L"CASTLE")==Map::Original); // The Windows launcher must hand off a canonical ID.
	for (const auto preference:kMenuMaps) {
		auto selected=preference;
		for (std::size_t picked=0;picked<kMenuMaps.size();++picked,selected=Cycle(selected,+1)) {
			// The player can change the preselection. Only the mounted map
			// determines whether an explicitly enabled old fixture may run.
			for (bool saves:{false,true}) for (bool bridge:{false,true}) {
				const auto visit=BindVisitMap(17,3,3,selected);
				CHECK(visit && AllowsCloudbreakDrill(visit->map,saves,bridge)==
					(selected==Map::Original && !saves && !bridge));
			}
		}
	}
	CHECK(!AllowsCloudbreakDrill(static_cast<Map>(99),false,false));
	const auto deck=CurtainSectionAt(1).deck;
	CHECK(IsSharedSouthCurtainSpan(1));
	CHECK(deck.upper.y==kWallWalkY);
	constexpr float radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
	constexpr float skin=kGateApproachSkin;
	for (const auto& post:{kFixedCinderSite,kFixedBoltSite}) {
		const auto hull=post.body.Footprint();
		const auto stand=post.operatorFeet;
		CHECK(stand.z+radius+skin<hull.lower.z || stand.z-radius-skin>hull.upper.z);
		for (const auto p:FixedStationFooting(post)) {
			CHECK(p.x>hull.lower.x && p.x<hull.upper.x && p.z>hull.lower.z && p.z<hull.upper.z);
			if (post.deckName) {
				CHECK(p.x>deck.lower.x && p.x<deck.upper.x && p.z>deck.lower.z && p.z<deck.upper.z);
				CHECK(std::fabs(p.y-deck.upper.y)<=.001f);
			} else {
				for (const auto map:kMenuMaps) CHECK(std::fabs(TriangleHeight(map,p.x,p.z)-p.y)<=.024f);
			}
		}
		for (float offset:{-.24f,0.f,.24f}) {
			if (post.deckName) {
				CHECK(stand.x+offset-radius-skin>deck.lower.x && stand.x+offset+radius+skin<deck.upper.x);
				CHECK(stand.z-radius-skin>deck.lower.z && stand.z+radius+skin<deck.upper.z);
				CHECK(stand.y==deck.upper.y);
			} else for (const auto map:kMenuMaps) CHECK(std::fabs(TriangleHeight(map,stand.x+offset,stand.z)-stand.y)<=.024f);
		}
	}
	const float nan=(std::numeric_limits<float>::quiet_NaN)();
	{
		using namespace IsekaiHighridgeBatteryRelief;
		using IsekaiCastleBattle::StationOperatorFooting;
		const auto liveDeck=[](Point p) { return StationOperatorFooting{true,true,true,p.y,p.y,1.f}; };
		CHECK(NamedWallWalk(kHighridgeDefenseArcDeck) && NamedWallWalk("Cloudbreak.Curtain.0.Deck"));
		CHECK(NamedWallWalk("SiegeTest.Curtain.2.Walk") && NamedWallWalk("SiegeTest.Corner.4.Walk"));
		CHECK(!NamedWallWalk("SiegeTest.Corner.4.Walk.Extra") && !NamedWallWalk("SiegeTest.Corner..Walk"));
		CHECK(!NamedWallWalk("SiegeTest.WallStair.West.Tread.29") && !NamedWallWalk("Highridge.Armoury.Deck"));
		const Point rear{-56.f,kWallWalkY,44.9f};
		const auto longApproach=Plan(IsekaiHighridgePerimeter::kIntact,rear,liveDeck(rear),true);
		CHECK(!DefenseArcNextOperatorPoint(rear)); // old candidate failed despite the existing corner
		CHECK(longApproach.connection==Connection::Connected && longApproach.next.x==rear.x && longApproach.next.z<rear.z);
		const auto dock=Plan(IsekaiHighridgePerimeter::kIntact,kDefenseArcDock,liveDeck(kDefenseArcDock),true);
		CHECK(dock.connection==Connection::Connected && dock.next.x==kDefenseArcService.x && dock.next.z==kDefenseArcService.z);
		const auto service=Plan(IsekaiHighridgePerimeter::kIntact,kDefenseArcService,liveDeck(kDefenseArcService),true);
		CHECK(service.connection==Connection::Connected && service.next.x==kHighridgeDefenseArc.operatorFeet.x);
		CHECK(longApproach.meters>dock.meters && dock.meters>service.meters);
		const Point east{12.f,kWallWalkY,kFrontZ};
		const auto eastOpen=Plan(IsekaiHighridgePerimeter::kBreached,east,liveDeck(east),true);
		const auto eastIntact=Plan(IsekaiHighridgePerimeter::kIntact,east,liveDeck(east),true);
		CHECK(eastOpen.connection==Connection::Connected && eastIntact.connection==Connection::Connected);
		CHECK(eastOpen.meters>eastIntact.meters && eastOpen.next.x>east.x && eastIntact.next.x<east.x);
		const auto floor=Plan(IsekaiHighridgePerimeter::kIntact,kDefenseArcDock,liveDeck(kDefenseArcDock),false);
		CHECK(floor.connection==Connection::OffDeck && VacatesStation(floor,true,false));
		CHECK(!VacatesStation(floor,true,true)); // old charge interruption always owns this step
		auto unknown=liveDeck(rear);
		unknown.stationFloor=false;
		const auto transient=Plan(IsekaiHighridgePerimeter::kIntact,rear,unknown,true);
		CHECK(transient.connection==Connection::Unobserved && !VacatesStation(transient,true,false));
		CHECK(VacatesStation(transient,false,false));
	}
	{
		using namespace IsekaiCastleBattle;
		const auto stand=kHighridgeDefenseArc.operatorFeet;
		const auto body=kHighridgeDefenseArc.body.Footprint();
		const auto platform=kHighridgeDefenseArcDeckBounds;
		const auto support=IsekaiCastleMap::CurtainSectionAt(0).deck;
		CHECK(platform.lower.z==support.upper.z && platform.upper.y==support.upper.y);
		CHECK(body.lower.z>platform.lower.z && body.upper.z<platform.upper.z);
		CHECK(platform.upper.x<kCurtainSolids[6].lower.x);
		CHECK(platform.upper.z<kRooms[0].inside.lower.z);
		CHECK(stand.z-radius-skin>body.upper.z && stand.z+radius+skin<platform.upper.z-.17f);
		for (const auto p:FixedStationFooting(kHighridgeDefenseArc)) CHECK(OnHighridgeDefenseArcDeck(p));
		CHECK(!GatePathHits(kDefenseArcDock,kDefenseArcService,body,radius+skin));
		CHECK(!GatePathHits(kDefenseArcService,stand,body,radius+skin));
		CHECK(!DefenseArcNextOperatorPoint({kDefenseArcDock.x,kCourtY,kDefenseArcDock.z}));
		const auto reachesService=DefenseArcNextOperatorPoint(kDefenseArcDock);
		CHECK(reachesService && reachesService->z==kDefenseArcService.z);
		const auto reachesSeat=DefenseArcNextOperatorPoint(kDefenseArcService);
		CHECK(reachesSeat && reachesSeat->x==stand.x && reachesSeat->z==stand.z);
		CHECK(DefenseArcExitPoint(stand).x==kDefenseArcService.x);
		CHECK(DefenseArcExitPoint(kDefenseArcService).z==kDefenseArcDock.z);
		CHECK(!UsesMobileCinder(true,false) && UsesMobileCinder(true,true) && !UsesMobileCinder(false,false));
		for (auto side:{Side::Attackers,Side::Defenders}) {
			unsigned arcCrew=0;
			for (const auto slot:BuildRoster(side)) if (HighridgeDefenseArcCrew(slot)) ++arcCrew;
			CHECK(arcCrew==1);
		}
		CHECK(CounterTargetOrder(Side::Attackers,{{},false,true})[1]==CounterTarget::DefenseArc);
		CHECK(CounterTargetOrder(Side::Attackers,{{},false,false})[0]==CounterTarget::WestWall);
		auto launch=kHighridgeDefenseArc.body.origin;
		launch.y+=SiegeMuzzleHeight(SiegeFlightKind::Cinder);
		auto target=kClimbingRoutes[0].foot;
		target.y+=1.f;
		SiegeHeading heading{};
		constexpr float south=3.141592654f;
		CHECK(SolveSiegeHeading(launch,target,kDefenseArcReach,south,heading));
		const auto lob=BuildSiegeFlight(SiegeFlightKind::Cinder,launch,target);
		const auto line=BuildSiegeFlight(SiegeFlightKind::Bolt,launch,target);
		const auto heightOn=[&](const SiegeFlight& flight,float z) { return flight.At((z-launch.z)/flight.velocity.z).y; };
		for (float z:{kFrontInnerZ,kFrontZ,kFrontOuterZ}) CHECK(heightOn(lob,z)>kWallWalkY+1.3f);
		CHECK(heightOn(line,kFrontOuterZ)<kWallWalkY+1.3f);
		CHECK(!SolveSiegeHeading(launch,{launch.x,launch.y,launch.z+12.f},kDefenseArcReach,south,heading));
	}
	CHECK(FixedStationFirstSurface(11,11,true,true,8.4f,8.416f,1.f));
	CHECK(!FixedStationFirstSurface(11,11,true,true,8.4f,8.431f,1.f));
	CHECK(!FixedStationFirstSurface(11,11,true,true,8.4f,8.369f,1.f));
	CHECK(!FixedStationFirstSurface(11,13,true,true,8.4f,8.4f,1.f));
	CHECK(!FixedStationFirstSurface(0,0,true,true,8.4f,8.4f,1.f));
	CHECK(!FixedStationFirstSurface(11,11,false,true,8.4f,8.4f,1.f));
	CHECK(!FixedStationFirstSurface(11,11,true,false,8.4f,8.4f,1.f));
	CHECK(!FixedStationFirstSurface(11,11,true,true,8.4f,8.4f,.79f));
	CHECK(!FixedStationFirstSurface(11,11,true,true,8.4f,8.4f,1.02f));
	CHECK(!FixedStationFirstSurface(11,11,true,true,nan,8.4f,1.f));
	CHECK(!FixedStationFirstSurface(11,11,true,true,8.4f,nan,1.f));
	CHECK(!FixedStationFirstSurface(11,11,true,true,8.4f,8.4f,nan));
	using IsekaiCastleBattle::Side;
	const auto& route=kHighridgeCinderRoute;
	const auto camp=route.Pose(0.f);
	CHECK(route.Length()>=30.f);
	CHECK(!CinderAtDock(camp.feet,camp.pitch));
	CHECK(!AdvanceCinder(route,CinderDeployment::March,0.f,true,false,.1f));
	CHECK(!AdvanceCinder(route,CinderDeployment::March,0.f,true,true,-.1f));
	CHECK(CinderCanFire(CinderDeployment::OriginalPost) && CinderCanFire(CinderDeployment::Ready));
	CHECK(!CinderCanFire(CinderDeployment::March));
	const auto hull=[](const WorkTrackPose& pose) { return MarchHull(pose.feet,pose.pitch,kGateArc.offset,kGateArc.half); };
	const auto clearGround=[&](const WorkTrackPose& pose) {
		// The nearest allowable pusher plus its capsule must stay clear of
		// the moving rear hull for every grade, not just at initial spawn.
		if (pose.feet.z+kCinderTowOffsetZ+.69f+radius+skin>=hull(pose).lower.z) return false;
		for (const auto p:WorkTrackGroundSites(pose.feet,kCinderTrack))
			if (std::fabs(TriangleHeight(Map::Castle,p.x,p.z)-SampleTerrainTriangle(p.x,p.z))>.0001f) return false;
		return true;
	};
	const auto clearSolids=[&](const WorkTrackPose& previous,const WorkTrackPose& next) -> std::uint64_t {
		const auto a=hull(previous),b=hull(next);
		const auto overlaps=[&](Bounds box) {
			return std::max(a.upper.x,b.upper.x)>box.lower.x && std::min(a.lower.x,b.lower.x)<box.upper.x &&
				std::max(a.upper.z,b.upper.z)>box.lower.z && std::min(a.lower.z,b.lower.z)<box.upper.z;
		};
		for (const auto& screen:kFieldScreens) if (overlaps(FieldScreenFootprint(screen))) return 1;
		const auto ram=MarchPose(kRamLaneX,next.feet.z,kRamTrack);
		if (!ram || overlaps(MarchHull(ram->feet,ram->pitch,kGateRam.offset,kGateRam.half))) return 2;
		return 0;
	};
	const auto fullTrack=InspectCinderTrack(route,clearGround,clearSolids);
	CHECK(CinderTrackPassed(fullTrack) && fullTrack.supported>100);
	CHECK(InspectCinderTrack(route,[](auto){ return false; },clearSolids).failure==RamRouteFault::Ground);
	const auto obstructed=InspectCinderTrack(route,clearGround,[](auto,auto){return std::uint64_t{808};});
	CHECK(!CinderTrackPassed(obstructed) && obstructed.failure==RamRouteFault::Solid && obstructed.owner==808);
	for (const auto side:{Side::Attackers,Side::Defenders}) {
		auto count=0u;
		for (const auto& actor:IsekaiCastleBattle::BuildRoster(side)) {
			if (actor.side!=Side::Attackers) continue;
			const auto p=SpawnFeet(actor,true);
			const bool crew=actor.zone==Zone::Gate && actor.formation==Formation::EngineDetail &&
				actor.formationIndex==IsekaiCastleBattle::kArcCrewSlot;
			if (crew) {
				++count;
				CHECK(p.x==kCinderTrackX && p.z==kCinderCampZ+kCinderTowOffsetZ);
				CHECK(p.z+radius+skin<hull(camp).lower.z);
			} else if (p.z>=kCinderCampZ && p.z<kGateArc.origin.z) {
				CHECK(std::fabs(p.x-kCinderTrackX)>kGateArc.half.x+radius+skin);
			}
		}
		CHECK(count==1);
	}
	CinderAdvance cursor{0.f,camp,CinderDeployment::March};
	unsigned legs=0;
	while (const auto next=AdvanceCinder(route,cursor.state,cursor.meters,true,true,.05f)) {
		CHECK(next->pose.feet.z>cursor.pose.feet.z && next->meters>cursor.meters);
		CHECK(++legs<500);
		cursor=*next;
	}
	CHECK(legs>400 && CinderAtDock(cursor.pose.feet,cursor.pose.pitch) && cursor.meters==route.Length());
	CHECK(!CinderAtDock(cursor.pose.feet,.1f));
	CHECK(CinderCanFire(cursor.state));
	using namespace IsekaiCastleBattle;
	const RouteBoard lost{RouteStatus::Sealed,RouteStatus::Sealed,RouteStatus::Lost,RouteStatus::Lost};
	EntryOpeningFacts waiting{};
	waiting.liveWestWall=true;
	CHECK(NoEntryCanOpen(lost,waiting));
	waiting.arcCanDeploy=true;
	CHECK(!NoEntryCanOpen(lost,waiting) && !waiting.arcCanFire);
	std::cout << "Fixed siege station source checks: " << checks << '\n';
}
