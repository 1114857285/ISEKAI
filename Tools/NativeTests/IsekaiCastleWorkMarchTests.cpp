#include "../../IsekaiCastleFieldCover.h"
#include "../../IsekaiCastleCrewRelief.h"
#include "../../IsekaiCastleCinderDeployment.h"
#include "../../IsekaiCastleGroundAssaultApproach.h"
#include "../../IsekaiCastleWorkMarch.h"
#include "../../CharacterDrivenContactBatch.h"
#include "../../IsekaiHighridgeSiegeWheels.h"
#include "../../IsekaiMistbankLadderCarry.h"
#include "../../IsekaiSiegeTestMaps.h"

#include <array>
#include <cstdio>
#include <limits>

namespace {
using namespace IsekaiCastleMap;
unsigned checks=0, failures=0;
#define CHECK(test) do { ++checks; if (!(test)) { ++failures; std::printf("Work march line %d: %s\n",__LINE__,#test); } } while(false)

bool Overlaps(Bounds a,Bounds b) {
	return a.lower.x<b.upper.x && a.upper.x>b.lower.x && a.lower.z<b.upper.z && a.upper.z>b.lower.z &&
		a.lower.y<b.upper.y && a.upper.y>b.lower.y;
}

void Route(float x,float start,float finish,float speed,WorkTrack track,Point center,Point half,bool ram) {
	const auto staged=MarchPose(x,start,track);
	CHECK(staged.has_value());
	if (!staged) return;
	if (ram) CHECK(!RamAtGate(staged->feet));
	const auto stagedVolume=MarchHull(staged->feet,staged->pitch,center,half);
	for (const auto& slot:IsekaiCastleBattle::BuildRoster(IsekaiCastleBattle::Side::Attackers)) {
		const auto p=SpawnFeet(slot);
		CHECK(!Overlaps(stagedVolume,{{p.x-.34f,p.y,p.z-.34f},{p.x+.34f,p.y+1.80f,p.z+.34f}}));
	}
	const auto check=[&](const WorkTrackPose& pose) {
		const auto volume=MarchHull(pose.feet,pose.pitch,center,half);
		CHECK(!Overlaps(volume,kGateArc.Footprint()));
		for (const auto& screen:kFieldScreens) CHECK(!Overlaps(volume,FieldScreenFootprint(screen)));
		CHECK(std::fabs(pose.grade)<=kMaxWorkGrade);
		for (float dz:{track.frontZ,track.rearZ}) {
			const float plane=pose.feet.y+dz*pose.grade;
			CHECK(std::fabs(plane-SampleTerrainTriangle(x,pose.feet.z+dz))<.070f);
		}
	};
	auto at=*staged;
	unsigned steps=0, pitched=0;
	while (at.feet.z<finish && steps<2000u) {
		check(at);
		auto next=NextMarchPose(at.feet,finish,speed,.0625f,track);
		CHECK(next.has_value());
		if (!next) return;
		CHECK(next->feet.x==x && next->feet.z>at.feet.z && next->feet.z-at.feet.z<=speed*.0625f+.00001f);
		if (std::fabs(at.pitch)>.04f) ++pitched;
		at=*next; ++steps;
	}
	CHECK(steps>400u && steps<2000u && pitched>80u);
	CHECK(at.feet.z==finish && std::fabs(at.feet.y-kCourtY)<.001f && std::fabs(at.pitch)<.001f);
	CHECK(!NextMarchPose(at.feet,finish,speed,.0625f,track));
	if (ram) CHECK(RamAtGate(at.feet));
}

void FixedRamRoute() {
	const auto hull=[](const WorkTrackPose& pose) {
		return MarchHull(pose.feet,pose.pitch,kGateRam.offset,kGateRam.half);
	};
	unsigned poses=0,segments=0;
	const auto safe=InspectRamRoute([&](const WorkTrackPose&) { ++poses; return true; },
		[&](const WorkTrackPose& from,const WorkTrackPose& to) -> std::uint64_t {
			++segments;
			CHECK(from.feet.x==kRamLaneX && to.feet.x==kRamLaneX && from.feet.z<to.feet.z);
			const auto a=hull(from),b=hull(to);
			const Bounds cover{{(std::min)(a.lower.x,b.lower.x),(std::min)(a.lower.y,b.lower.y),(std::min)(a.lower.z,b.lower.z)},
				{(std::max)(a.upper.x,b.upper.x),(std::max)(a.upper.y,b.upper.y),(std::max)(a.upper.z,b.upper.z)}};
			for (const auto& wall:kCurtainSolids) if (Overlaps(cover,wall)) return 1;
			for (const auto& screen:kFieldScreens) if (Overlaps(cover,FieldScreenFootprint(screen))) return 2;
			return Overlaps(cover,kGateArc.Footprint()) ? 3 : 0;
		});
	CHECK(safe.Passed() && safe.supported==poses && poses>1 && segments+1==poses);
	unsigned swept=0;
	const auto supportLost=InspectRamRoute([](const WorkTrackPose& at){ return at.feet.z<kRamCampZ+2.f; },
		[&](const auto&,const auto&) -> std::uint64_t { ++swept; return 0; });
	CHECK(!supportLost.Passed() && supportLost.failure==RamRouteFault::Ground && supportLost.owner==0);
	CHECK(swept+1==supportLost.supported && supportLost.z>=kRamCampZ+2.f);
	const auto blocked=InspectRamRoute([](const auto&) { return true; },[&](const auto&,const WorkTrackPose& to) -> std::uint64_t {
		return to.feet.z==kGateRam.origin.z ? 4172 : 0; });
	CHECK(!blocked.Passed() && blocked.failure==RamRouteFault::Solid && blocked.owner==4172 && blocked.z==kGateRam.origin.z);

	const auto nearDock=MarchPose(kRamLaneX,kGateRam.origin.z-.04f,kRamTrack);
	CHECK(nearDock.has_value());
	if (!nearDock) return;
	CHECK(!NextRamRoutePose(nearDock->feet,false,.10f)); // operator interrupted or gone
	const auto resumed=NextRamRoutePose(nearDock->feet,true,.10f);
	CHECK(resumed && resumed->feet.z==kGateRam.origin.z && RamAtGate(resumed->feet));
	if (resumed) CHECK(!NextRamRoutePose(resumed->feet,true,.10f));
	CHECK(!NextRamRoutePose({kRamLaneX+.2f,kCourtY,nearDock->feet.z},true,.10f));
}
}

static void PublishedDistanceRollsWheels() {
	using namespace IsekaiHighridgeSiegeWheels;
	using IsekaiCastleMap::Point;
	constexpr float tau=6.283185307f;
	for (const auto a:{kRam,kCinder}) {
		const Point p{2.f,1.f,-10.f};
		const Point slope{2.f,1.3f,-9.6f}; // exactly half a metre on a 3:4 incline
		const auto rolled=Advance(0.f,p,slope,a);
		CHECK(std::fabs(rolled*a.radius-.5)<1e-5);
		CHECK(Advance(rolled,slope,slope,a)==rolled); // stopped, aiming, loading, or inspection
		CHECK(Advance(rolled,slope,p,a)==rolled);
		CHECK(Advance(rolled,slope,{slope.x+1.f,slope.y,slope.z+1.f},a)==rolled); // off-track
		CHECK(Advance(rolled,p,{p.x,p.y,std::numeric_limits<float>::quiet_NaN()},a)==rolled);
		const auto halfway=Advance(0.f,p,{p.x,1.15f,-9.8f},a);
		CHECK(std::fabs(Advance(halfway,{p.x,1.15f,-9.8f},slope,a)-rolled)<1e-5f);
		CHECK(std::fabs(Advance(tau-.25f,{0,0,0},{0,0,static_cast<float>(a.radius*.5)},a)-.25f)<1e-5f);
	}
	CHECK(kRam.radius!=kCinder.radius);
}

static void MistbankCampWheelBinding() {
	using namespace IsekaiHighridgeSiegeWheels;
	using namespace IsekaiSiegeTestMaps;
	// Both transports retain physical travel-to-wheel-roll binding.
	const auto ram=MarchPose(kRamLaneX,kRamCampZ,kRamTrack);
	const auto& route=kMistbankCinderRoute;
	const auto cinder=route.Pose(0.f);
	CHECK(ram && CinderRouteFor(Map::City)==&route);
	if (!ram) return;
	const auto stepRam=NextRamRoutePose(ram->feet,true,.1f);
	const auto stepCinder=AdvanceCinder(route,CinderDeployment::March,0.f,true,true,.1f);
	CHECK(stepRam && stepCinder);
	if (!stepRam || !stepCinder) return;
	const auto verify=[](WorkTrackPose start,WorkTrackPose landed,WorkTrack track,Axles wheel) {
		for (const auto& pose:{start,landed}) for (const auto& sample:WorkTrackGroundSites(pose.feet,track))
			CHECK(std::fabs(TriangleHeight(Map::City,sample.x,sample.z)-SampleTerrainTriangle(sample.x,sample.z))<.0001f);
		const auto roll=Advance(0.f,start.feet,landed.feet,wheel);
		const auto distance=std::hypot(landed.feet.z-start.feet.z,landed.feet.y-start.feet.y);
		CHECK(roll>0.f && std::fabs(roll*wheel.radius-distance)<.00001);
		CHECK(Advance(roll,landed.feet,landed.feet,wheel)==roll);
	};
	verify(*ram,*stepRam,kRamTrack,kRam);
	verify(cinder,stepCinder->pose,kCinderTrack,kCinder);
	CHECK(!NextRamRoutePose(ram->feet,false,.1f));
	CHECK(!AdvanceCinder(route,CinderDeployment::March,0.f,true,false,.1f));
}

static void RamForcedTransport() {
	using namespace IsekaiSiegeTestMaps;
	CHECK(RamRouteFor(Map::Original)!=RamRouteFor(Map::Castle));
	CHECK(RamRouteFor(Map::Castle)!=RamRouteFor(Map::City));
	CHECK(RamRouteFor(static_cast<Map>(90))==nullptr);
	for (const auto map:kMenuMaps) {
		const auto& route=*RamRouteFor(map);
		const auto start=route.Pose(0.f);
		CHECK(start.feet.x==kRamLaneX && start.feet.z==kRamCampZ);
		CHECK(route.TowSeat(0.f,kRamMarchCrewOffsetZ).z==kRamCampZ+kRamMarchCrewOffsetZ);
		for (float m=0; m<route.Length(); m+=.25f) {
			const auto pose=route.Pose(m);
			const auto y=TriangleHeight(map,pose.feet.x,pose.feet.z);
			CHECK(std::fabs(pose.feet.y-y)<.020f && pose.grade>=0.f && pose.grade<=kMaxWorkGrade);
		}
		// Failed authoring probes and an unresolved character batch are not
		// transport permissions. Start before the old blocked gate apron.
		const auto audit=InspectRamRoute([](auto){return false;},[](auto,auto){return 17u;});
		CHECK(audit.failure==RamRouteFault::Ground);
		const auto wall=InspectRamRoute([](auto){return true;},[](auto,auto){return 17u;});
		CHECK(wall.failure==RamRouteFault::Solid);
		const float beforeApron=route.Length()-9.f;
		const float dt=1.f/60.f;
		CHECK(!AdvanceRam(route,beforeApron,true,false,dt));
		CHECK(!AdvanceRam(route,beforeApron,false,true,dt));
		const auto resume=AdvanceRam(route,beforeApron,true,true,dt);
		CHECK(resume && std::fabs((resume->meters-beforeApron)-kRamMarchMetersPerSecond*dt)<.00001f);
		auto moved=beforeApron;
		unsigned steps=0;
		for (;moved<route.Length() && steps<500;++steps) {
			const auto next=AdvanceRam(route,moved,true,true,dt);
			CHECK(next && next->meters>moved && next->pose.feet.x==kRamLaneX &&
				next->arrived==(next->meters==route.Length()));
			if (!next) break;
			moved=next->meters;
		}
		const auto end=route.Pose(moved);
		CHECK(steps==416 && moved==route.Length() && end.feet.z==kGateRam.origin.z &&
			end.pitch==0.f && RamAtGate(end.feet));
		CHECK(MarchHull(end.feet,end.pitch,kGateRam.offset,kGateRam.half).upper.z<kFrontOuterZ);
		CHECK(!AdvanceRam(route,moved,true,true,dt));
	}
}

static void CinderForcedDeployment() {
	using namespace IsekaiCastleMap;
	using Map=IsekaiSiegeTestMaps::Map;
	CHECK(CinderRouteFor(Map::Original)==nullptr);
	CHECK(CinderRouteFor(Map::Castle)!=CinderRouteFor(Map::City));
	for (const auto map:{Map::Castle,Map::City}) {
		const auto& route=*CinderRouteFor(map);
		// Failed geometry is useful for level authoring, but cannot hold
		// the cart at 77%, even with every wheel missing or a solid ahead.
		const auto noGround=InspectCinderTrack(route,[](auto){return false;},[](auto,auto){return 0u;});
		const auto solid=InspectCinderTrack(route,[](auto){return true;},[](auto,auto){return 17u;});
		CHECK(noGround.failure==RamRouteFault::Ground && solid.failure==RamRouteFault::Solid);
		const auto authored=InspectCinderTrack(route,[&](WorkTrackPose p) {
			const auto floor=IsekaiSiegeTestMaps::TriangleHeight(map,p.feet.x,p.feet.z);
			return std::fabs(floor-p.feet.y)<.016f && p.grade>=0.f && p.grade<=.20f;
		},[](auto,auto){return 0u;});
		CHECK(CinderTrackPassed(authored));
		auto meters=route.Length()*.77f;
		auto state=CinderDeployment::March;
		unsigned steps=0;
		for (;state==CinderDeployment::March && steps<400;++steps) {
			CHECK(!CinderCanFire(state));
			CHECK(!AdvanceCinder(route,state,meters,true,false,1.f/60.f));
			CHECK(!AdvanceCinder(route,state,meters,false,true,1.f/60.f));
			const auto next=AdvanceCinder(route,state,meters,true,true,1.f/60.f);
			CHECK(next && next->meters>meters);
			if (!next) break;
			meters=next->meters;
			state=next->state;
		}
		CHECK(steps>=280 && steps<=290 && meters==route.Length() && CinderCanFire(state));
		const auto end=route.Pose(meters);
		CHECK(CinderAtDock(end.feet,end.pitch) && end.feet.z==kGateArc.origin.z);
		CHECK(!AdvanceCinder(route,state,meters,true,true,1.f/60.f));
	}
}

int main() {
	RamForcedTransport();
	CinderForcedDeployment();
	using IsekaiCastleBattle::AssignedLadderCarrier;
	using IsekaiCastleBattle::LadderCrewPhase;
	// Prepared roster: a bound but parked crew is the only valid one.
	CHECK(AssignedLadderCarrier(LadderCrewPhase::Staging,true,true,false));
	CHECK(!AssignedLadderCarrier(LadderCrewPhase::Staging,true,true,true));
	CHECK(!AssignedLadderCarrier(LadderCrewPhase::Staging,false,true,false));
	CHECK(!AssignedLadderCarrier(LadderCrewPhase::Staging,true,false,false));
	// In combat, a parked or retired carrier cannot operate a moving ladder.
	CHECK(AssignedLadderCarrier(LadderCrewPhase::Fighting,true,true,true));
	CHECK(!AssignedLadderCarrier(LadderCrewPhase::Fighting,true,true,false));
	CHECK(!AssignedLadderCarrier(LadderCrewPhase::Fighting,false,true,true));
	CHECK(!AssignedLadderCarrier(LadderCrewPhase::Fighting,true,false,true));
	{
		using IsekaiCastleBattle::PickApronRelief;
		using IsekaiCastleBattle::LadderReliefCandidate;
		using IsekaiCastleBattle::LadderReliefState;
		using IsekaiCastleBattle::PlanApronLadderRelief;
		using IsekaiSiegeTestMaps::Map;
		for (const auto map:{Map::Castle,Map::City}) {
			LadderApronRoute::Obstacles obstacles{};
			AppendFieldScreens(obstacles,map);
			obstacles[2]=kGateArc.Footprint();
			obstacles[3]=kGateRam.Footprint();
			LadderApronRoute apron(obstacles);
			const std::array<std::optional<Point>,4> feet{{
				Point{kRamLaneX,kGateRamSeat.y,kFrontInnerZ+.30f}, // nearer, but inside the curtain
				Point{kRamLaneX-6.f,kGateRamSeat.y,kGateRamSeat.z-9.f},
				Point{kRamLaneX,kGateRamSeat.y+1.f,kGateRamSeat.z-2.f}, // wrong level
				std::nullopt, // assigned elsewhere / unavailable
			}};
			CHECK(PickApronRelief(apron,kGateRamSeat,feet.size(),[&](std::size_t i){return feet[i];})==1);
			CHECK(PickApronRelief(apron,kGateRamSeat,1,[&](std::size_t i){return feet[i];})==1);
			const auto clear=apron.Next(*feet[1],kGateRamSeat);
			CHECK(clear && clear->x==kGateRamSeat.x && clear->z==kGateRamSeat.z);
			// A real field shield is a routing obstacle, not a change to the
			// underlying approach floor or the NPC's movement authority.
			const auto screen=FieldScreenSite(2,map);
			const Point beforeScreen{screen.x,kCourtY,screen.z-2.f}, afterScreen{screen.x,kCourtY,screen.z+2.f};
			CHECK(GatePathHits(beforeScreen,afterScreen,FieldScreenFootprint(screen),LadderApronRoute::Clearance));
			const auto aroundScreen=apron.Next(beforeScreen,afterScreen);
			CHECK(aroundScreen && aroundScreen->x!=beforeScreen.x &&
				!GatePathHits(beforeScreen,*aroundScreen,FieldScreenFootprint(screen),LadderApronRoute::Clearance));
			const auto oldSeat=Point{kCinderTrackX,SampleTerrainTriangle(kCinderTrackX,kCinderCampZ+kCinderTowOffsetZ),
				kCinderCampZ+kCinderTowOffsetZ};
			const auto cinder=MarchPose(kCinderTrackX,kCinderCampZ,kCinderTrack);
			CHECK(cinder.has_value());
			if (cinder) {
				obstacles[2]=MarchHull(cinder->feet,cinder->pitch,kGateArc.offset,kGateArc.half);
				apron.UpdateObstacles(obstacles);
				const auto front=Point{oldSeat.x,oldSeat.y,kCinderCampZ+2.7f};
				const auto behind=Point{oldSeat.x,oldSeat.y,oldSeat.z-6.0f};
				CHECK(GatePathHits(front,oldSeat,*obstacles[2],LadderApronRoute::Clearance));
				const auto detour=apron.Next(front,oldSeat);
				CHECK(detour && detour->x!=oldSeat.x &&
					!GatePathHits(front,*detour,*obstacles[2],LadderApronRoute::Clearance));
				const std::array choices{front,behind};
				CHECK(PickApronRelief(apron,oldSeat,choices.size(),
					[&](std::size_t i){ return std::optional{choices[i]}; })==1);
				CHECK(PickApronRelief(apron,oldSeat,1,[&](std::size_t){return std::optional{front};})==0);
			}
			// Both ladder seats stay on the same authored apron along all
			// ordinary carry poses, including alongside the other work hulls.
			for (std::size_t wing=0;wing<kClimbingRoutes.size();++wing) {
				const auto seatAt=[&](Point carrier,std::size_t seat) {
					const float x=carrier.x+(seat ? kLadderCrewX : -kLadderCrewX), z=carrier.z+kLadderCrewZ;
					return Point{x,SampleTerrainTriangle(x,z),z};
				};
				const auto dock=kClimbingRoutes[wing].foot.z;
				for (float z=kLadderStagingZ;;z=(std::min)(z+kFieldSpacing,dock)) {
					const auto body=IsekaiMistbankLadderCarry::CarryPose(wing,z);
					const auto peer=IsekaiMistbankLadderCarry::CarryPose(1-wing,z);
					CHECK(body && peer);
					if (!body || !peer) break;
					obstacles[wing]=IsekaiMistbankLadderCarry::Hull(*body);
					obstacles[1-wing]=IsekaiMistbankLadderCarry::Hull(*peer);
					apron.UpdateObstacles(obstacles);
					for (std::size_t side=0;side<2;++side) {
						const auto seat=seatAt(body->feet,side);
						CHECK(apron.OnApron(seat) && apron.Next(seat,seat));
					}
					if (z==dock) break;
				}
				const auto body=IsekaiMistbankLadderCarry::CarryPose(wing,dock);
				if (!body) continue;
				const std::array seats{seatAt(body->feet,0),seatAt(body->feet,1)};
				const Point across{seats[0].x,seats[1].y,seats[1].z-.4f};
				const Point sameSide{seats[1].x,seats[1].y,seats[1].z-4.4f};
				const Point inside{seats[1].x,seats[1].y,kFrontInnerZ+.3f};
				CHECK(GatePathHits(across,seats[1],*obstacles[wing],LadderApronRoute::Clearance));
				const auto around=apron.Next(across,seats[1]);
				CHECK(around && around->z!=seats[1].z &&
					!GatePathHits(across,*around,*obstacles[wing],LadderApronRoute::Clearance));
				const auto pool=[&] {
					std::array<LadderReliefCandidate,4> c{};
					for (auto& candidate:c) candidate.eligible=true;
					c[0].seatCost[0]=0.f; // Original left worker owns that seat.
					for (std::size_t i=1;i<c.size();++i) {
						const auto from=i==1 ? across : i==2 ? sameSide : inside;
						c[i].seatCost[1]=IsekaiCastleBattle::ReliefDistanceSq(from.x-seats[1].x,from.y-seats[1].y,from.z-seats[1].z);
					}
					return c;
				};
				const std::array<std::optional<Point>,4> starts{std::nullopt,across,sameSide,inside};
				auto candidates=pool();
				const auto direct=IsekaiCastleBattle::PlanLadderRelief(candidates,candidates.size());
				CHECK(direct.state==LadderReliefState::Assigned && direct.seats[1]==1);
				const auto routed=PlanApronLadderRelief(apron,seats,candidates,starts,candidates.size());
				CHECK(routed.state==LadderReliefState::Assigned && routed.seats[0]==0 && routed.seats[1]==2);
				CHECK(!std::isfinite(candidates[3].seatCost[1]));
				candidates=pool();
				const std::array<std::optional<Point>,4> unresolved{std::nullopt,std::nullopt,std::nullopt,inside};
				candidates[1].seatCost[1]=candidates[2].seatCost[1]=std::numeric_limits<float>::infinity();
				CHECK(PlanApronLadderRelief(apron,seats,candidates,unresolved,candidates.size()).state==LadderReliefState::Waiting);
				candidates[1].eligible=candidates[2].eligible=candidates[3].eligible=false;
				CHECK(PlanApronLadderRelief(apron,seats,candidates,unresolved,candidates.size()).state==LadderReliefState::Exhausted);
			}
		}
	}
	PublishedDistanceRollsWheels();
	MistbankCampWheelBinding();
	using namespace IsekaiCastleMap;
	Route(kRamLaneX,kRamCampZ,kGateRam.origin.z,kRamMarchMetersPerSecond,kRamTrack,kGateRam.offset,kGateRam.half,true);
	FixedRamRoute();
	for (const auto& wing:kClimbingRoutes) Route(wing.foot.x,kLadderStagingZ,wing.foot.z,kLadderMarchMetersPerSecond,kLadderTrack,
		{0,kLadderCarryHalfY,kLadderCarryCenterZ},{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ},false);
	CHECK(!MarchPose(71.9f,-60.f,kRamTrack));
	CHECK(!MarchPose(kRamLaneX,-70.f,kLadderTrack));
	CHECK(!NextMarchPose({kRamLaneX,0,kRamCampZ},kGateRam.origin.z,kRamMarchMetersPerSecond,0.f,kRamTrack));
	CHECK(!NextMarchPose({kRamLaneX,0,kRamCampZ},kGateRam.origin.z,kRamMarchMetersPerSecond,std::numeric_limits<float>::quiet_NaN(),kRamTrack));
	CHECK(!RamAtGate({kRamLaneX,kCourtY,kGateRam.origin.z-.25f}));
	CHECK(!RamAtGate({kRamLaneX+.25f,kCourtY,kGateRam.origin.z}));
	CHECK(!RamAtGate({kRamLaneX,kCourtY+.10f,kGateRam.origin.z}));
	CHECK(CheckWorkPublication({true,true,true,true,true})==WorkPublicationGate::Ready);
	CHECK(CheckWorkPublication({false,true,true,true,true})==WorkPublicationGate::TargetEnded);
	CHECK(CheckWorkPublication({true,false,true,true,true})==WorkPublicationGate::WorkUnavailable);
	CHECK(CheckWorkPublication({true,true,false,true,true})==WorkPublicationGate::DriverChanged);
	CHECK(CheckWorkPublication({true,true,true,false,true})==WorkPublicationGate::DriverNotReady);
	CHECK(CheckWorkPublication({true,true,true,true,false})==WorkPublicationGate::SourcePoseChanged);
	{
		using namespace IsekaiSiege;
		CHECK(ReadPressuredRamStrike(EnginePhase::Ready)==PressuredRamStep::NoAdvance);

		EngineCycle ram;
		StrokeSequence stroke;
		CHECK(ram.Begin(.5f,1.f));
		CHECK(ram.Advance(.25f,true)==EngineCue::None);
		CHECK(ReadPressuredRamStrike(ram.Phase())==PressuredRamStep::InterruptCharge);
		// Match native hard cancellation for an unspent windup; this serial
		// cannot later publish a hit when the operator returns.
		ram={};
		CHECK(stroke.Consume(1));
		CHECK(!stroke.Consume(1) && ram.Advance(.5f,true)==EngineCue::None);
		CHECK(ram.Begin(.5f,1.f) && ram.Advance(.5f,true)==EngineCue::Release);
		CHECK(stroke.Consume(2));

		auto unpressured=ram;
		for (int i=0;i<8;++i) {
			CHECK(ReadPressuredRamStrike(ram.Phase())==PressuredRamStep::AdvanceRecovery);
			CHECK(!ram.Begin(.5f,1.f));
			CHECK(ram.Advance(.125f,false)==EngineCue::None);
			CHECK(unpressured.Advance(.125f,true)==EngineCue::None);
			CHECK(unpressured.Phase()==ram.Phase());
			CHECK(ram.Phase()==(i==7 ? EnginePhase::Ready : EnginePhase::Recovering));
		}
		CHECK(ReadPressuredRamStrike(ram.Phase())==PressuredRamStep::NoAdvance);
		CHECK(!stroke.Consume(2) && ram.Begin(.5f,1.f)); // cleared pressure permits only a new stroke
	}
	const Point signedSource{19.f,2.40f,-6.40f};
	CHECK(SameWorkSourcePose(signedSource,0.f,signedSource,0.f));
	CHECK(!SameWorkSourcePose(signedSource,.01f,signedSource,0.f));
	CHECK(!SameWorkSourcePose(Point{19.f,2.40f,-6.39f},0.f,signedSource,0.f));
	CHECK(!SameWorkSourcePose(Point{19.f,2.41f,-6.40f},0.f,signedSource,0.f));
	CHECK(CheckWorkPublication({false,true,false,false,false})==WorkPublicationGate::TargetEnded);
	{
		RamPressureWitnessBudget budget;
		CHECK(!budget.Take(0,16) && !budget.Take(17,16));
		for (int i=0;i<7;++i) CHECK(budget.Take(1,16));
		CHECK(budget.Take(6,16)); // all six after seven solo steps, never only five
		CHECK(budget.rowsLeft==5 && !budget.Take(6,16));
		for (int i=0;i<5;++i) CHECK(budget.Take(1,16));
		CHECK(!budget.Take(1,16) && !budget.Take(2,16));
		budget={};
		for (int i=0;i<12;++i) CHECK(budget.Take(1,16));
		CHECK(budget.Take(16,16) && !budget.Take(2,16)); // absolute bounded reserve
		budget={};
		CHECK(budget.Take(6,16) && budget.Take(6,16) && !budget.Take(2,16));
	}
	{
		const WorkGroundObservation clear{true,true,kTerrainOwner,kCourtY,.99f};
		const float nan=std::numeric_limits<float>::quiet_NaN();
		CHECK(CheckWorkGround(kCourtY,clear)==WorkGroundFault::Clear);
		CHECK(CheckWorkGround(nan,clear)==WorkGroundFault::Invalid);
		CHECK(CheckWorkGround(kCourtY,{true,true,kTerrainOwner,kCourtY,nan})==WorkGroundFault::Invalid);
		CHECK(CheckWorkGround(kCourtY,{false,true,kTerrainOwner,kCourtY,.99f})==WorkGroundFault::Missing);
		CHECK(CheckWorkGround(kCourtY,{true,true,275,kCourtY,.99f})==WorkGroundFault::WrongSurface);
		CHECK(CheckWorkGround(kCourtY,{true,false,kTerrainOwner,kCourtY,.99f})==WorkGroundFault::WrongSurface);
		CHECK(CheckWorkGround(kCourtY,{true,true,kTerrainOwner,kCourtY,.79f})==WorkGroundFault::TooSteep);
		CHECK(CheckWorkGround(kCourtY,{true,true,kTerrainOwner,kCourtY+.13f,.99f})==WorkGroundFault::HeightMismatch);
		const Point edge{kRamLaneX,0.f,-kFieldHalfSpan-kRamTrack.rearZ-.20f};
		const auto sites=WorkTrackGroundSites(edge,kRamTrack);
		CHECK(!MarchPose(edge.x,edge.z,kRamTrack));
		CHECK(!InField(sites[0].x,sites[0].z) && !InField(sites[2].x,sites[2].z) && !InField(sites[4].x,sites[4].z));
		CHECK(InField(sites[1].x,sites[1].z) && InField(sites[3].x,sites[3].z) && InField(sites[5].x,sites[5].z));
		CHECK(InField(sites[6].x,sites[6].z));
	}
	{
		// The current rear contact can be the only missing point even
		// when all seven sites at the proposed pose would be supported.
		const Point before{kRamLaneX,kCourtY,-14.f}, after{kRamLaneX,kCourtY,-13.98f};
		static constexpr auto samplesToFail=std::array{WorkGroundFault::Missing,WorkGroundFault::WrongSurface,
			WorkGroundFault::TooSteep,WorkGroundFault::HeightMismatch};
		for (const auto sampleFailure:samplesToFail) {
			for (const bool failAtSource:{true,false}) {
				std::array<float,2> queried{};
				std::size_t count=0;
				const auto outcome=CheckWorkTrackStep(before,after,[&](Point p) {
					if (count>=queried.size()) return false;
					queried[count++]=p.z;
					for (std::size_t i=0;i<WorkTrackGroundSites(p,kRamTrack).size();++i) {
						WorkGroundObservation hit{true,true,kTerrainOwner,kCourtY,1.f};
						if (i==0 && (p.z==before.z)==failAtSource) {
							if (sampleFailure==WorkGroundFault::Missing) hit.hit=false;
							else if (sampleFailure==WorkGroundFault::WrongSurface) hit.owner=17;
							else if (sampleFailure==WorkGroundFault::TooSteep) hit.normalY=.55f;
							else hit.y+=.30f;
						}
						if (CheckWorkGround(kCourtY,hit)!=WorkGroundFault::Clear) return false;
					}
					return true;
				});
				CHECK(outcome==(failAtSource ? WorkTrackStepSupport::UnsupportedSource : WorkTrackStepSupport::UnsupportedDestination));
				CHECK(count==(failAtSource ? 1u : 2u) && queried[0]==before.z);
				if (!failAtSource) CHECK(queried[1]==after.z);
			}
		}
		std::size_t count=0;
		CHECK(CheckWorkTrackStep(before,after,[&](Point) { ++count; return true; })==WorkTrackStepSupport::Clear);
		CHECK(count==2);
	}
	{
		const auto a=MarchPose(kRamLaneX,-14.f,kRamTrack), b=MarchPose(kRamLaneX,-13.98f,kRamTrack);
		CHECK(a && b);
		if (a && b) {
			const auto first=MarchHull(a->feet,a->pitch,kRamTransportCenter,kRamTransportHalf);
			const auto next=MarchHull(b->feet,b->pitch,kRamTransportCenter,kRamTransportHalf);
			for (float side:{-1.f,1.f}) {
				const Point shoulder{kRamLaneX+side*(kRamBodyHalfWidth+.33f),kCourtY,next.upper.z-.09f};
				const auto candidates=RamPressureDeltas(first,next,shoulder,.34f,1.80f);
				CHECK(candidates && candidates->front().x*side>0.f);
				if (candidates) CHECK(!RamTouchesCapsule(next,{shoulder.x+candidates->front().x,shoulder.y,shoulder.z+candidates->front().z},.34f,1.8f));
			}
			const Point face{kRamLaneX,kCourtY,first.upper.z+.351f};
			const auto forward=RamPressureDeltas(first,next,face,.34f,1.80f);
			CHECK(forward && forward->front().z>0.f);
			if (forward) CHECK(!RamTouchesCapsule(next,{face.x+forward->front().x,face.y,face.z+forward->front().z},.34f,1.80f));
			CHECK(!RamPressureDeltas(first,first,face,.34f,1.80f));
			CHECK(!RamPressureDeltas(first,next,{kRamLaneX,kCourtY,next.lower.z-.20f},.34f,1.80f));
			CHECK(!RamPressureDeltas(first,next,{kRamLaneX,kCourtY+2.6f,next.upper.z},.34f,1.80f));
		}
	}
	{
		// Use the authored hulls and the production planner, with a fixture
		// motor that can explicitly reject a sweep/support endpoint.
		using CharacterBodyContact::Body;
		using ContactPoint=CharacterBodyContact::Point;
		using CharacterDrivenContact::BatchState;
		for (const bool catapult:{false,true}) {
			const auto track=catapult ? kCinderTrack : kRamTrack;
			const float x=catapult ? kGateArc.origin.x : kRamLaneX;
			const float z=(catapult ? kCinderCampZ : kRamCampZ)+4.f;
			const auto start=MarchPose(x,z,track), step=MarchPose(x,z+.022f,track);
			CHECK(start && step);
			if (!start || !step) continue;
			const auto offset=catapult ? kGateArc.offset : kRamTransportCenter;
			const auto half=catapult ? kGateArc.half : kRamTransportHalf;
			const auto a=MarchHull(start->feet,start->pitch,offset,half);
			const auto b=MarchHull(step->feet,step->pitch,offset,half);
			constexpr float radius=.34f;
			const ContactPoint near{x,start->feet.y,a.upper.z+radius+.012f};
			std::array<Body,3> row{};
			for (std::size_t i=0;i<row.size();++i) {
				const ContactPoint p{near.x,near.y,near.z+2.f*radius*static_cast<float>(i)};
				row[i]={p,p,radius,1.8f,static_cast<unsigned>(i+1)};
			}
			const auto read=[&](std::size_t i) { return row[i]; };
			int motorCalls=0;
			const auto forwardInLane=[&](std::size_t i,ContactPoint d)->std::optional<ContactPoint> {
				++motorCalls;
				if (d.x!=0.f) return {};
				return ContactPoint{row[i].start.x,row[i].start.y,row[i].start.z+d.z};
			};
			const auto clear=PlanDrivenWorkContacts<3,3>(a,b,0,32,read,forwardInLane);
			CHECK(clear.state==BatchState::Ready && clear.count==0 && motorCalls==0);
			const auto queue=PlanDrivenWorkContacts<3,3>(a,b,row.size(),32,read,forwardInLane);
			CHECK(queue.state==BatchState::Ready && queue.count==3);
			for (std::size_t i=0;i<queue.count;++i) CHECK(queue.moves[i].end.z>row[queue.moves[i].bodyIndex].start.z);
			const auto held=PlanDrivenWorkContacts<3,3>(a,b,row.size(),32,read,
				[&](std::size_t i,ContactPoint d)->std::optional<ContactPoint> {
					if (i==2) return {}; // last body's real motor would not admit it
					return forwardInLane(i,d);
				});
			CHECK(held.state==BatchState::Unresolved && held.count==0);
			const auto limited=PlanDrivenWorkContacts<3,3>(a,b,row.size(),1,read,forwardInLane);
			CHECK(limited.state==BatchState::Budget && limited.count==0);
			CHECK((PlanDrivenWorkContacts<3,3>(a,b,4,32,read,forwardInLane).state==BatchState::InvalidInput));
			const Point from{near.x,near.y,near.z};
			const Point ahead{near.x,near.y,b.upper.z+radius+.025f};
			const Point behind{near.x,near.y,b.lower.z-radius-.025f};
			CHECK(WorkContactDeparture(a,b,from,ahead,radius,1.8f));
			CHECK(!WorkContactDeparture(a,b,from,behind,radius,1.8f));
			CHECK(!WorkContactDeparture(a,b,from,from,radius,1.8f));
			const Point side{a.upper.x+radius+.005f,near.y,(a.lower.z+a.upper.z)*.5f};
			const Point away{b.upper.x+radius+.075f,near.y,side.z};
			CHECK(WorkContactDeparture(a,b,side,away,radius,1.8f));
			CHECK(!WorkContactDeparture(a,b,side,{b.lower.x-radius-.075f,near.y,side.z},radius,1.8f));
		}
	}
	{
		// A touching queue has no spare gap, but the same-step translation
		// should work. Testing the first body against a static second locks it.
		using CharacterBodyContact::Body;
		const Body pusher{{0.f,0.f,0.f},{0.f,0.f,.06f},.32f,1.8f,1};
		const Body queued{{0.f,0.f,.64f},{0.f,0.f,.64f},.32f,1.8f,2};
		CHECK(!RamContactStepClear(pusher,queued));
		const auto shares=RamTransferredPressure({0.f,0.f,.06f},{0.f,0.f,0.f},{0.f,0.f,.64f},queued.radius);
		auto advancing=queued;
		advancing.end.z+=shares.front().z;
		CHECK(RamContactStepClear(pusher,advancing));
		const Body third{{0.f,0.f,1.28f},{0.f,0.f,1.28f},.32f,1.8f,3};
		CHECK(!RamContactStepClear(advancing,third));
		auto thirdAdvancing=third;
		thirdAdvancing.end.z+=shares.front().z;
		CHECK(RamContactStepClear(advancing,thirdAdvancing));
		auto fallingBehind=advancing;
		fallingBehind.end.z-=.02f;
		CHECK(!RamContactStepClear(pusher,fallingBehind));
		CHECK(RamContactStepClear(advancing,pusher));
		const Body glancing{{-.5f,0.f,.60f},{.5f,0.f,.60f},.32f,1.8f,4};
		const Body stopped{{0.f,0.f,0.f},{0.f,0.f,0.f},.32f,1.8f,5};
		CHECK(!RamContactStepClear(glancing,stopped));
	}
	{
		using CharacterBodyContact::Body;
		using ContactPoint=CharacterBodyContact::Point;
		using CharacterDrivenContact::BatchState;
		const std::array<Body,2> bodies{{
			{{-.34f,0.f,0.f},{-.34f,0.f,0.f},.32f,1.80f,1},
			{{ .34f,0.f,0.f},{ .34f,0.f,0.f},.32f,1.80f,2}
		}};
		const std::size_t roots[]{0,1};
		const auto read=[&](std::size_t i) { return bodies[i]; };
		const auto candidate=[](std::size_t i,const auto& accept) {
			if (i==1) return accept({-.03f,0.f,0.f});
			return accept({.03f,0.f,0.f}) || accept({0.f,0.f,.04f});
		};
		const auto noExtraDirection=[](std::size_t,std::size_t,ContactPoint,const auto&) { return false; };
		const auto end=[&](std::size_t i,ContactPoint delta)->std::optional<ContactPoint> {
			return ContactPoint{bodies[i].start.x+delta.x,0.f,bodies[i].start.z+delta.z};
		};
		const auto first=*end(0,{.03f,0.f,0.f}), second=*end(1,{-.03f,0.f,0.f});
		auto a=bodies[0], b=bodies[1];
		a.end=first;
		CHECK(RamContactStepClear(a,b));
		b.end=second;
		CHECK(!RamContactStepClear(a,b));
		const auto tryPair=[&](auto&& planEnd,unsigned budget) {
			return CharacterDrivenContact::PlanBatch<2,2>(2,roots,2,budget,
				read,candidate,noExtraDirection,planEnd,RamContactStepClear);
		};
		const auto batch=tryPair(end,4);
		CHECK(batch.state==BatchState::Ready && batch.count==2 &&
			batch.moves[0].bodyIndex==0 && batch.moves[0].end.z==.04f && batch.moves[1].bodyIndex==1);
		if (batch.count==2) {
			a.end=batch.moves[0].end; b.end=batch.moves[1].end;
			CHECK(RamContactStepClear(a,b));
		}
		const auto refused=tryPair([&](std::size_t i,ContactPoint delta)->std::optional<ContactPoint> {
			return i==0 && delta.z>.03f ? std::nullopt : end(i,delta);
		},4);
		CHECK(refused.state==BatchState::Unresolved && refused.count==0);
		const auto bounded=tryPair(end,3);
		CHECK(bounded.state==BatchState::Budget && bounded.count==0);
	}
	{
		// Independent three-slot oracle: compare every non-empty set of
		// available native proposals with a direct distinct-slot assignment.
		using CharacterBodyContact::Body;
		using ContactPoint=CharacterBodyContact::Point;
		using CharacterDrivenContact::BatchState;
		const std::size_t roots[]{0,1,2};
		const auto read=[](std::size_t i) { return Body{{},{},0.f,0.f,static_cast<std::uint32_t>(i)}; };
		const auto candidate=[](std::size_t,const auto& accept) {
			return accept({1.f,0.f,0.f}) || accept({2.f,0.f,0.f}) || accept({3.f,0.f,0.f});
		};
		const auto noChain=[](std::size_t,std::size_t,ContactPoint,const auto&) { return false; };
		const auto clear=[](const Body& a,const Body& b) {
			return a.end.x==0.f || b.end.x==0.f || a.end.x!=b.end.x;
		};
		for (unsigned p=1;p<8;++p) for (unsigned q=1;q<8;++q) for (unsigned r=1;r<8;++r) {
			const std::array<unsigned,3> masks{p,q,r};
			bool possible=false;
			for (unsigned a:{1u,2u,4u}) for (unsigned b:{1u,2u,4u}) for (unsigned c:{1u,2u,4u})
				possible|=(p&a)!=0u && (q&b)!=0u && (r&c)!=0u && a!=b && a!=c && b!=c;
			const auto end=[&](std::size_t actor,ContactPoint delta)->std::optional<ContactPoint> {
				const auto bit=1u<<(static_cast<unsigned>(delta.x)-1u);
				if (masks[actor]&bit) return delta;
				return {};
			};
			const auto actual=CharacterDrivenContact::PlanBatch<3,3>(3,roots,3,48,read,candidate,noChain,end,clear);
			CHECK(actual.state==(possible ? BatchState::Ready : BatchState::Unresolved));
			CHECK(actual.count==(possible ? 3u : 0u));
		}
	}
	{
		const auto oldDock=MarchHull({kRamLaneX,kCourtY,-4.10f},0.f,kRamTransportCenter,kRamTransportHalf);
		const auto provenDock=kGateRam.Footprint();
		CHECK(Overlaps(oldDock,kCurtainSolids[1]));
		CHECK(!Overlaps(provenDock,kCurtainSolids[1]));
		CHECK(provenDock.upper.z+kGateApproachSkin+.06f<kCurtainSolids[1].lower.z);
		const float strikeTravel=kFrontZ+kRamStrikeGatePointZ-(kRamGateDockZ+kRamStrikeOriginZ);
		CHECK(strikeTravel>0 && strikeTravel<kRamStrikeReach);
		CHECK(kRamLaneX>kGateOpening.lower.x && kRamLaneX<kGateOpening.upper.x);
	}
	{
		using namespace IsekaiCastleBattle;
		const auto roster=BuildRoster(Side::Attackers);
		constexpr auto lane=GateRamMusterRoute::TransportLane();
		LadderApronRoute::Obstacles actual{};
		actual[2]=kGateArc.Footprint();
		actual[3]=GateApproachWork{{kRamLaneX,kCourtY,kRamCampZ},kGateRam.offset,kGateRam.half}.Footprint();
		AppendFieldScreens(actual);
		GateRamMusterRoute stage;
		CHECK(stage.Update(actual));
		std::array<Point,36> posts{};
		std::array<std::optional<Point>,4> engineeringPosts{};
		for (std::size_t i=0;i<roster.size();++i) {
			const auto initial=SpawnFeet(roster[i]);
			if (roster[i].side==Side::Attackers && !(roster[i].zone==Zone::Gate &&
				roster[i].formation==Formation::EngineDetail && roster[i].formationIndex==1u))
				CHECK(!GatePathHits(initial,initial,lane,LadderApronRoute::Clearance));
			if (const auto bench=GateRamReserveCrewPost(roster[i])) {
				CHECK(i>=44u && i<=47u);
				CHECK(!GatePathHits(*bench,*bench,lane,LadderApronRoute::Clearance));
				for (const auto& other:engineeringPosts) if (other)
					CHECK(std::hypot(bench->x-other->x,bench->z-other->z)>1.f);
				for (const auto& object:actual) if (object)
					CHECK(!GatePathHits(*bench,*bench,*object,LadderApronRoute::Clearance));
				if (roster[i].formationIndex!=1u) CHECK(stage.TrafficLeg(initial,*bench,static_cast<unsigned>(i)).has_value());
				engineeringPosts[roster[i].formationIndex]=bench;
			}
			const auto post=GateRamMusterPost(roster[i]);
			CHECK(post.has_value()==(i>0 && i<36));
			if (!post) continue;
			posts[i]=*post;
			CHECK(!GatePathHits(*post,*post,lane,.60f));
			for (std::size_t j=1;j<i;++j) CHECK(std::hypot(post->x-posts[j].x,post->z-posts[j].z)>.90f);
			Point feet=initial;
			for (unsigned n=0;n<175u && std::hypot(feet.x-post->x,feet.z-post->z)>.20f;++n) {
				const bool outside=!GatePathHits(feet,feet,lane,.375f);
				const auto leg=stage.Next(feet,*post);
				if (!leg) break;
				if (outside) CHECK(!GatePathHits(feet,*leg,lane,.375f));
				const float d=std::hypot(leg->x-feet.x,leg->z-feet.z);
				if (d<.05f) break;
				const float t=(std::min)(1.f,.30f/d);
				feet={Blend(feet.x,leg->x,t),feet.y,Blend(feet.z,leg->z,t)};
			}
			CHECK(std::hypot(feet.x-post->x,feet.z-post->z)<.21f);
		}
		CHECK(std::all_of(engineeringPosts.begin(),engineeringPosts.end(),[](const auto& post){return post.has_value();}));
		const auto travel=GateApproachWork{{kRamLaneX,kCourtY,-13.70f},kGateRam.offset,kGateRam.half}.Footprint();
		CHECK(!RamCrossingReleased(actual[3]->lower.z,true));
		CHECK(!RamCrossingReleased(actual[3]->lower.z,false));
		const auto waitingWest=stage.TrafficLeg({kRamLaneX-5.f,kCourtY,-26.f},{kRamLaneX+6.f,kCourtY,-10.f},0);
		const auto waitingEast=stage.TrafficLeg({kRamLaneX+6.f,kCourtY,-27.f},{kRamLaneX-6.f,kCourtY,-10.f},23);
		CHECK(waitingWest && waitingWest->x<lane.lower.x && waitingWest->z<RamCrossingRail(false));
		CHECK(waitingEast && waitingEast->x>lane.upper.x && waitingEast->z<RamCrossingRail(true));
		actual[3]=travel;
		const float rear=travel.lower.z;
		const auto reserved=GateRamMusterRoute::TransportLane(rear);
		CHECK(stage.Update(actual,rear));
		for (const float direction:{-1.f,1.f}) {
			Point feet{kRamLaneX+direction*4.50f,kCourtY,-11.f};
			const Point destination{kRamLaneX-direction*4.50f,kCourtY,-10.20f};
			float furthestBack=feet.z;
			for (unsigned n=0;n<300 && std::hypot(feet.x-destination.x,feet.z-destination.z)>.20f;++n) {
				const auto leg=stage.TrafficLeg(feet,destination,direction>0.f ? 22u : 21u);
				if (!leg) break;
				CHECK(!GatePathHits(feet,*leg,reserved,.375f));
				CHECK(!GatePathHits(feet,*leg,travel,.375f));
				const float distance=std::hypot(feet.x-leg->x,feet.z-leg->z);
				if (distance<.08f) break;
				const float t=(std::min)(1.f,.25f/distance);
				feet={Blend(feet.x,leg->x,t),feet.y,Blend(feet.z,leg->z,t)};
				furthestBack=(std::min)(furthestBack,feet.z);
			}
			CHECK(furthestBack<=RamCrossingRail(direction>0.f)+.30f && std::hypot(feet.x-destination.x,feet.z-destination.z)<.21f);
		}
	}
	std::printf("Cloudbreak camp-to-wall march: %u/%u authored track and hull checks (offline).\n",checks-failures,checks);
	return failures ? 1 : 0;
}
