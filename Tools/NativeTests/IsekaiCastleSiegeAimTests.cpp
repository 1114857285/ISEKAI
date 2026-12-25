#include "../../IsekaiCastleSiegeAim.h"
#include "../../IsekaiCastleLadderArt.h"
#include "../../CombatScopedProjectileOrder.h"
#include "../../CombatScopedGroundBurst.h"
#include "../../IsekaiCastleStationHandoff.h"
#include "../../IsekaiMistbankBoltPresentation.h"
#include "../../IsekaiMistbankBoltField.h"

#include <DirectXMath.h>

#include <cstdio>
#include <limits>

namespace {
using namespace IsekaiCastleMap;
unsigned checks=0;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("Manual siege aim failure line %d: %s\n",__LINE__,#x); return false; } } while (false)

bool AuthoredEnvelopeKeepsManualControl() {
	constexpr auto pi=3.14159265358979323846f;
	const Point start{0,2,0};
	SiegeHeading heading{};
	CHECK(!SolveSiegeHeading(start,{0,2,4.99f},42,0,heading));
	CHECK(SolveSiegeHeading(start,{0,2,5},42,0,heading));
	CHECK(SolveSiegeHeading(start,{0,2,42},42,0,heading));
	CHECK(!SolveSiegeHeading(start,{0,2,42.01f},42,0,heading));
	CHECK(!SolveSiegeHeading(start,{0,2,-20},42,0,heading));
	CHECK(SolveSiegeHeading(start,{0,2,-20},40,pi,heading));
	CHECK(!SolveSiegeHeading(start,{0,2,20},40,pi,heading));
	CHECK(!SolveSiegeHeading(start,{20,2,0},42,0,heading));
	CHECK(!SolveSiegeHeading(start,{0,20,20},42,0,heading));
	CHECK(SolveSiegeHeading(start,{4,5,20},42,0,heading) && heading.yaw>0 && heading.pitch<0);
	CHECK(!SolveSiegeHeading(start,{0,2,20},42,std::numeric_limits<float>::infinity(),heading));
	CHECK(SolveSiegeHeading(start,{22,2,-2},42,pi,heading,SiegeTraverse::WallBattery));
	CHECK(!SolveSiegeHeading(start,{22,2,2},42,pi,heading,SiegeTraverse::WallBattery));
	CHECK(!SolveSiegeHeading(start,{22,2,0},42,pi,heading,SiegeTraverse::WallBattery));
	CHECK(!SolveSiegeHeading(start,{42,2,-8},42,pi,heading,SiegeTraverse::WallBattery));
	return true;
}

bool FirstSolidNeverLooksThroughAnObstruction() {
	constexpr Point muzzle{0,2,0}, aimedSurface{0,2,24};
	const auto stone=BuildSiegeFlight(SiegeFlightKind::Cinder,muzzle,aimedSurface);
	const auto bolt=BuildSiegeFlight(SiegeFlightKind::Bolt,muzzle,aimedSurface);
	CHECK(stone.At(stone.seconds*.5f).y>bolt.At(bolt.seconds*.5f).y+4.9f);
	for (const auto& flight : {stone,bolt}) {
		unsigned segments=0;
		CHECK(ClassifyManualFlight(flight,0,[&](Point a,Point b) { ++segments; return AimSolid{b.z<=a.z,0}; })==ManualAimCue::OpenFlight);
		CHECK(segments==flight.previewSegments);
		segments=0;
		CHECK(ClassifyManualFlight(flight,9,[&](Point,Point){ ++segments; return AimSolid{true,0}; })==ManualAimCue::FirstSolid);
		CHECK(segments==1);
		CHECK(ClassifyManualFlight(flight,9,[](Point,Point){ return AimSolid{true,12}; })==ManualAimCue::FirstSolid);
		CHECK(ClassifyManualFlight(flight,0,[](Point,Point){ return AimSolid{true,12}; })==ManualAimCue::FirstSolid);
		CHECK(ClassifyManualFlight(flight,9,[](Point,Point){ return AimSolid{true,9}; })==ManualAimCue::ReticleSolid);
	}
	unsigned calls=0;
	for (unsigned i=1;i<=stone.previewSegments;++i) {
		calls=0;
		const auto result=ClassifyManualFlight(stone,12,[&](Point,Point) {
			++calls;
			return AimSolid{calls>=i,calls==i ? 9u : 12u};
		});
		CHECK(result==ManualAimCue::FirstSolid && calls==i);
	}
	auto bad=stone;
	bad.seconds=std::numeric_limits<float>::infinity();
	CHECK(ClassifyManualFlight(bad,12,[](Point,Point){ return AimSolid{}; })==ManualAimCue::Unavailable);
	return true;
}

bool HideOldReadWhileCameraMoves() {
	CHECK(AimDisplayStillAligned({0,2,0},{0,0,1},{.20f,2,0},{.023f,0,.9997f}));
	CHECK(!AimDisplayStillAligned({0,2,0},{0,0,1},{.26f,2,0},{0,0,1}));
	CHECK(!AimDisplayStillAligned({0,2,0},{0,0,1},{0,2,0},{.10f,0,.9949f}));
	CHECK(!AimDisplayStillAligned({0,2,0},{0,0,1},{0,2,0},{0,0,-1}));
	CHECK(!AimDisplayStillAligned({0,2,0},{0,0,1},{0,2,0},{0,0,std::numeric_limits<float>::quiet_NaN()}));
	CHECK(kManualAimSampleSteps==6);
	return true;
}

bool ExposedPointsStayInsideCurrentTarget() {
	const Point center{8123.f,4.f,-27.f}, half{1.14f,.72f,3.20f};
	for (const auto spot:kSiegeAimSpots) {
		const auto p=SiegeAimSpotInBox(center,half,spot);
		CHECK(p && std::fabs(p->x-center.x)<half.x && std::fabs(p->y-center.y)<half.y && std::fabs(p->z-center.z)<half.z);
		const auto moved=SiegeAimSpotInBox({center.x,center.y,center.z+1.42f},half,spot);
		CHECK(moved && moved->x==p->x && moved->y==p->y && std::fabs((moved->z-p->z)-1.42f)<.00001f);
	}
	unsigned calls=0;
	CHECK(FirstExposedSiegeSpot(center,half,[&](Point,SiegeAimSpot){++calls;return true;})==SiegeAimSpot::Center);
	CHECK(calls==1);
	calls=0;
	CHECK(!FirstExposedSiegeSpot(center,half,[&](Point,SiegeAimSpot){++calls;return false;}));
	CHECK(calls==kSiegeAimSpots.size());
	calls=0;
	CHECK(!FirstExposedSiegeSpot(center,{1,0,1},[&](Point,SiegeAimSpot){++calls;return true;}));
	CHECK(calls==0);
	CHECK(!SiegeAimSpotInBox(center,half,static_cast<SiegeAimSpot>(255)));
	return true;
}

bool RaisedLadderHitsTimberButNotTheOpenSpaces() {
	for (unsigned lane=0;lane<kClimbingRoutes.size();++lane) for (float raise:{.35f,.64f,1.f}) {
		const Point foot=kClimbingRoutes[lane].foot;
		const auto tip=LadderArtTipDelta(lane,raise);
		const Point base=LadderArtAdd(foot,{0,.17f,.15f});
		const auto at=[&](float x,float along) {
			return LadderArtAdd(LadderArtAdd(base,{x,0,0}),LadderArtScale(tip,along));
		};
		const auto from=[&](Point p,float sign) {
			return TraceRaisedLadderTimber(lane,foot,raise,{p.x,p.y,p.z-1.25f*sign},{0,0,sign},2.5f);
		};
		unsigned beams=0;
		VisitLadderTimber(lane,foot,raise,[&](const LadderBeam&) { ++beams; });
		CHECK(beams==18);
		for (float sign:{-1.f,1.f}) {
			for (float x:{-1.11f,0.f,1.11f}) {
				const auto rail=from(at(x,.84f),sign);
				CHECK(rail && rail->distance<1.25f && rail->normal.z*sign<-.1f);
			}
			const auto rung=from(at(.55f,.5f),sign);
			CHECK(rung && std::fabs(rung->distance-(1.25f-.055f))<.0001f);
			CHECK(!from(at(.55f,8.5f/16.f),sign)); // genuinely empty, not an enclosing slab
			CHECK(!from(at(1.32f,.5f),sign));
		}
		const auto onRung=at(.55f,.5f);
		CHECK(!TraceRaisedLadderTimber(lane,foot,raise,onRung,{0,0,1},.024f));
		CHECK(!TraceRaisedLadderTimber(lane,foot,0.f,onRung,{0,0,1},2.5f));
		CHECK(!TraceRaisedLadderTimber(2,foot,raise,onRung,{0,0,1},2.5f));
	}
	using CombatScopedProjectileOrder::ExtraIsFirst;
	CHECK(ExtraIsFirst(1,2,false,0));
	CHECK(ExtraIsFirst(1,2,true,1.1f));
	CHECK(!ExtraIsFirst(1,2,true,.9f));
	CHECK(!ExtraIsFirst(1,2,true,1.001f));
	CHECK(!ExtraIsFirst(0,2,false,0));
	CHECK(!ExtraIsFirst(3,2,false,0));
	CHECK(!ExtraIsFirst(1,2,true,std::numeric_limits<float>::quiet_NaN()));
	return true;
}

bool WindingCrewTracksSameSpotAtABoundedRate() {
	const Point muzzle{16.f,9.6f,0.f}, first{19.f,2.90f,-18.f}, frameHalf{1.14f,.72f,3.20f};
	constexpr float dt=.02f, ladderSpeed=1.48f, pi=3.14159265358979323846f;
	const auto oldSpot=SiegeAimSpotInBox(first,frameHalf,SiegeAimSpot::Upper);
	SiegeHeading visible{};
	CHECK(oldSpot && SolveSiegeHeading(muzzle,*oldSpot,42,pi,visible));
	Point releaseSpot=*oldSpot;
	for (unsigned i=1;i<=47;++i) { // .94 s authored wind-up
		const Point current{first.x,first.y,first.z+ladderSpeed*i*dt};
		const auto spot=SiegeAimSpotInBox(current,frameHalf,SiegeAimSpot::Upper);
		SiegeHeading wanted{};
		CHECK(spot && SolveSiegeHeading(muzzle,*spot,42,pi,wanted));
		CHECK(TrackSiegeHeading(visible,wanted,dt));
		releaseSpot=*spot;
	}
	CHECK(std::fabs(releaseSpot.z-oldSpot->z-ladderSpeed*.94f)<.00001f);
	const auto flight=BuildSiegeFlight(SiegeFlightKind::Bolt,muzzle,releaseSpot);
	CHECK(std::fabs(flight.At(flight.seconds).z-releaseSpot.z)<.00001f);
	// Tracking never authorizes firing through a closer solid or at a different owner.
	CHECK(SiegeFlightSeesTarget(flight,71,[](Point,Point){return 71u;}));
	CHECK(!SiegeFlightSeesTarget(flight,71,[](Point,Point){return 72u;}));
	CHECK(!SiegeFlightSeesTarget(flight,71,[](Point,Point){return 0u;}));
	SiegeHeading cross{pi-.01f,0};
	CHECK(!TrackSiegeHeading(cross,{-pi+.04f,-.20f},.02f));
	CHECK(cross.yaw<0.f && std::fabs(std::remainder(cross.yaw-(pi-.01f),2*pi))<=.86f*dt+.00001f);
	CHECK(cross.pitch<0.f && cross.pitch>=-.72f*dt-.00001f);
	const auto before=cross;
	CHECK(!TrackSiegeHeading(cross,{0,0},-1) && cross.yaw==before.yaw && cross.pitch==before.pitch);
	CHECK(!TrackSiegeHeading(cross,{std::numeric_limits<float>::infinity(),0},dt) && cross.yaw==before.yaw);
	SiegeHeading abrupt{0,0};
	CHECK(!TrackSiegeHeading(abrupt,{.7f,.5f},10.f)); // frame spike does not let the barrel snap
	CHECK(abrupt.yaw<=.08601f && abrupt.pitch<=.07201f);
	return true;
}
}

static bool NearbyPlayerGetsOneFiniteOfferPerRealCycle() {
	using IsekaiCastleBattle::ManualStationOffer;
	using IsekaiCastleBattle::ResolveShotCompletion;
	ManualStationOffer offer;
	CHECK(!offer.DeferReadyCrew(false,.02f)); // no one is waiting to take over
	CHECK(!offer.DeferReadyCrew(true,std::numeric_limits<float>::quiet_NaN()));
	CHECK(offer.DeferReadyCrew(true,1.0f/60.f));
	unsigned deferred=1;
	for (unsigned step=1;step<180;++step) deferred+=offer.DeferReadyCrew(true,1.0f/60.f) ? 1u : 0u;
	CHECK(deferred>=64 && deferred<=66);
	CHECK(!offer.DeferReadyCrew(true,1.0f/60.f)); // still beside it, not a reservation
	CHECK(!offer.DeferReadyCrew(false,.02f) && !offer.DeferReadyCrew(true,.02f));
	offer.OnAcceptedStart(); // only an accepted player or NPC action opens the next cycle
	CHECK(offer.DeferReadyCrew(true,.02f));
	CHECK(!offer.DeferReadyCrew(false,.02f)); // leaving clears the rest of this offer
	CHECK(!offer.DeferReadyCrew(true,.02f));
	offer.OnAcceptedStart();
	CHECK(!offer.DeferReadyCrew(false,.02f));
	CHECK(offer.DeferReadyCrew(true,.02f));
	offer.ObservePresence(false); // left during wind-up/recovery, not a ready-only query
	CHECK(!offer.DeferReadyCrew(true,.02f));
	for (const bool player:{false,true}) {
		const auto noShot=ResolveShotCompletion(false,player);
		CHECK(!noShot.spendRound && !noShot.fullRecovery && noShot.playerInterrupted==player);
		const auto shot=ResolveShotCompletion(true,player);
		CHECK(shot.spendRound && shot.fullRecovery && !shot.playerInterrupted);
	}
	return true;
}

static bool OperatorsShareTheLiveOperatingSurface() {
	using namespace IsekaiCastleBattle;
	using Access=StationOperatorAccess;
	using IsekaiSiegeTestMaps::Map;
	StationOperatorFooting footing{true,true,true,8.40f,8.40f,1.f};
	CHECK(CanUseStationFooting(footing));
	for (bool StationOperatorFooting::* flag:{&StationOperatorFooting::hit,&StationOperatorFooting::ground,
		&StationOperatorFooting::stationFloor}) {
		auto bad=footing; bad.*flag=false;
		CHECK(!CanUseStationFooting(bad));
	}
	auto bad=footing;
	bad.surfaceY=8.19f; CHECK(!CanUseStationFooting(bad));
	bad=footing; bad.normalY=.51f; CHECK(!CanUseStationFooting(bad));
	bad=footing; bad.actorY=std::numeric_limits<float>::quiet_NaN(); CHECK(!CanUseStationFooting(bad));
	unsigned floorReads=0;
	const auto readFloor=[&] { ++floorReads; return CanUseStationFooting(footing); };
	footing.stationFloor=false;
	CHECK(!RequiresNativeStationFloor(Map::Original));
	CHECK(CheckStationOperatorAccess(Map::Original,true,readFloor)==Access::Ready);
	CHECK(CheckStationOperatorAccess(static_cast<Map>(99),true,readFloor)==Access::NotReady);
	CHECK(floorReads==0);
	for (const auto map:{Map::Castle,Map::City}) {
		CHECK(RequiresNativeStationFloor(map)); // also used for a ram already winding
		floorReads=0;
		footing.stationFloor=true;
		CHECK(CheckStationOperatorAccess(map,false,readFloor)==Access::NotReady);
		CHECK(floorReads==0);
		CHECK(CheckStationOperatorAccess(map,true,readFloor)==Access::Ready);
		CHECK(floorReads==1);
		footing.stationFloor=false; // real support, but not this post
		const auto displaced=CheckStationOperatorAccess(map,true,readFloor);
		CHECK(displaced==Access::WrongFooting && floorReads==2);
		CHECK(!CanContinueStationCharge(displaced,true,true,120.f,120.f));
		CHECK(!CanContinueStationCharge(displaced,false,true,64.f,64.f));
		CHECK(!ResolveShotCompletion(false,true).spendRound && !ResolveShotCompletion(false,false).spendRound);
		footing.stationFloor=true;
		const auto restored=CheckStationOperatorAccess(map,true,readFloor);
		CHECK(restored==Access::Ready && floorReads==3);
		CHECK(CanContinueStationCharge(restored,true,false,120.f,120.f)); // human aim was locked
		CHECK(!CanContinueStationCharge(Access::NotReady,true,true,120.f,120.f)); // off post or interrupted
		CHECK(!CanContinueStationCharge(restored,true,true,120.f,119.f));
		CHECK(CanContinueStationCharge(restored,false,true,64.f,64.f));
		CHECK(!CanContinueStationCharge(restored,false,false,64.f,64.f)); // NPC target invalidated
	}
	return true;
}

static bool PassivePlayerDoesNotReserveAnUnlaunchedLadder() {
	using IsekaiCastleBattle::LadderLaunchOrder;
	using Source=LadderLaunchOrder::Source;
	constexpr float step=1.f/60.f;
	LadderLaunchOrder west,east;
	// The crew has not reached the original readiness point. The human may
	// queue a request, but presence alone spends no offer and moves nothing.
	for (unsigned i=0;i<120;++i) CHECK(!west.TryCrew(false,true,step));
	CHECK(!west.RequestPlayer(false) && west.IssuedBy()==Source::None);
	CHECK(!west.TryCrew(true,true,0.f));
	CHECK(!west.TryCrew(true,true,step) && !west.Issued()); // first ready step gives the player priority
	CHECK(east.TryCrew(true,false,step) && east.IssuedBy()==Source::Crew); // independent other wing
	unsigned starts=0;
	for (unsigned i=1;i<180;++i) {
		if (west.TryCrew(true,true,step)) {
			CHECK(i>=64u && i<=66u);
			++starts;
		}
	}
	CHECK(starts==1 && west.IssuedBy()==Source::Crew);
	CHECK(!west.RequestPlayer(true)); // input after the crew issued is stale

	LadderLaunchOrder manual,leaves,interrupted;
	CHECK(!manual.TryCrew(true,true,step) && manual.RequestPlayer(true));
	CHECK(manual.IssuedBy()==Source::Player && !manual.RequestPlayer(true) && !manual.TryCrew(true,false,step));
	CHECK(!leaves.TryCrew(true,true,step));
	CHECK(leaves.TryCrew(true,false,step) && leaves.IssuedBy()==Source::Crew);
	CHECK(!interrupted.TryCrew(true,true,step));
	CHECK(!interrupted.TryCrew(false,false,step)); // both operators no longer ready; human exits
	CHECK(!interrupted.TryCrew(false,true,step)); // re-entering cannot refresh the consumed offer
	CHECK(interrupted.TryCrew(true,true,step) && interrupted.IssuedBy()==Source::Crew);
	interrupted={};
	CHECK(!interrupted.Issued() && !interrupted.TryCrew(true,true,step));
	return true;
}

static bool CameraSelectionPreservesTheMuzzleEnvelope() {
	using namespace IsekaiCastleMap;
	const auto sub=[](Point a,Point b) { return Point{a.x-b.x,a.y-b.y,a.z-b.z}; };
	const auto length=[](Point a) { return std::hypot(a.x,a.y,a.z); };
	const Point muzzle{0.f,9.f,0.f};
	for (const bool defender:{false,true}) {
		const float dir=defender ? -1.f : 1.f,reach=defender ? 40.f : 42.f;
		const float home=defender ? 3.14159265359f : 0.f;
		const auto traverse=defender ? SiegeTraverse::WallBattery : SiegeTraverse::Forward;
		for (const Point eye: {Point{0.f,11.f,-7.f*dir},Point{2.5f,11.f,-7.f*dir},Point{-2.5f,12.f,-7.f*dir}}) {
			for (const float height:{-reach*.64f,0.f,reach*.64f}) {
				const Point target{0.f,muzzle.y+height,(reach-.25f)*dir};
				const auto to=sub(target,eye);
				CHECK(length(to)>reach); // old camera cast misses this legal point
				const auto probe=BuildSiegeReticleRay(eye,to,muzzle,reach);
				CHECK(probe && probe->distance>=length(to) && std::fabs(length(probe->direction)-1.f)<1.e-5f);
				SiegeHeading pose{};
				CHECK(SolveSiegeHeading(muzzle,target,reach,home,pose,traverse));
			}
			const Point out{0.f,9.f,(reach+.8f)*dir};
			const auto probe=BuildSiegeReticleRay(eye,sub(out,eye),muzzle,reach);
			CHECK(probe && probe->distance>length(sub(out,eye))); // don't turn the observed invalid hit into a sky aim
			SiegeHeading pose{};
			CHECK(!SolveSiegeHeading(muzzle,out,reach,home,pose,traverse));
			CHECK(probe->emptyAim && std::fabs(std::hypot(probe->emptyAim->x,probe->emptyAim->z)-.86f*reach)<1.e-4f);
			CHECK(SolveSiegeHeading(muzzle,*probe->emptyAim,reach,home,pose,traverse)); // only for no-hit path
		}
	}
	const auto vertical=BuildSiegeReticleRay({0.f,11.f,-7.f},{0.f,1.f,0.f},muzzle,42.f);
	CHECK(vertical && !vertical->emptyAim);
	CHECK(!BuildSiegeReticleRay(muzzle,{},muzzle,42.f));
	CHECK(!BuildSiegeReticleRay(muzzle,{1.f,0.f,0.f},muzzle,4.f));
	CHECK(!BuildSiegeReticleRay({std::numeric_limits<float>::quiet_NaN(),0,0},{0,0,1},muzzle,42.f));
	return true;
}

bool WestCinderRequiresTheCurrentReleaseAndRoster() {
	using namespace CombatScopedGroundBurst;
	for (const bool west : {false,true}) for (const bool first : {false,true}) for (const bool ground : {false,true}) {
		const auto permit=DefenseBatteryLanding(west,first,ground);
		CHECK(static_cast<bool>(permit)==(west && first && ground));
	}
	const auto enabled=DefenseBatteryLanding(true,true,true);
	CHECK(enabled.radius==2.50f && enabled.maxTargets==6u);
	const Permit invalid{(std::numeric_limits<float>::infinity)(),6u};
	CHECK(!invalid);
	struct Actor { unsigned id,generation; };
	const Actor roster[]={{},{18,4},{25,3}};
	CHECK(Contains(roster,3,Actor{18,4}));
	CHECK(Contains(roster,3,Actor{25,3}));
	CHECK(!Contains(roster,3,Actor{18,3})); // recycled ID from the previous visit
	CHECK(!Contains(roster,3,Actor{27,1})); // nearby actor, outside the visit
	CHECK(!Contains(roster,3,Actor{}));
	CHECK(!Contains(roster,0,Actor{18,4}));
	return true;
}

bool MistbankBoltChannelUsesCommittedLaunch() {
	namespace Art=IsekaiMistbankBoltPresentation;
	using namespace DirectX;
	const Point muzzle{kBoltBatteryOrigin.x,kBoltBatteryOrigin.y+SiegeMuzzleHeight(SiegeFlightKind::Bolt),kBoltBatteryOrigin.z};
	constexpr float cycle=.94f, south=3.14159265358979323846f;
	const auto distance=[](Point a,Point b) { return std::hypot(std::hypot(a.x-b.x,a.z-b.z),a.y-b.y); };
	for (const Point aim: {Point{8.f,3.2f,-25.f},Point{-11.f,9.1f,-24.f},Point{24.f,14.5f,-25.f}}) {
		SiegeHeading solved{};
		CHECK(SolveSiegeHeading(muzzle,aim,40.f,south,solved,SiegeTraverse::WallBattery));
		const auto early=Art::Read(muzzle,solved,true,true,true,3u,cycle,cycle);
		const auto late=Art::Read(muzzle,solved,true,true,true,3u,.002f,cycle);
		CHECK(early && late && early->loadedBolt && late->loadedBolt);
		const auto rotation=XMMatrixRotationX(solved.pitch)*XMMatrixRotationY(solved.yaw);
		XMFLOAT3 channel{};
		XMStoreFloat3(&channel,XMVector3TransformCoord(XMVectorSet(0,Art::kChannelHeight,0,0),rotation*
			XMMatrixTranslation(early->head.x,early->head.y,early->head.z)));
		CHECK(distance({channel.x,channel.y,channel.z},muzzle)<1.e-5f);
		const auto flight=BuildSiegeFlight(SiegeFlightKind::Bolt,muzzle,aim);
		const float speed=std::hypot(std::hypot(flight.velocity.x,flight.velocity.z),flight.velocity.y);
		const Point direction{flight.velocity.x/speed,flight.velocity.y/speed,flight.velocity.z/speed};
		CHECK(distance(direction,early->forward)<1.e-5f);
		CHECK(distance(*early->loadedBolt,{muzzle.x-direction.x*Art::kAssemblyTravel,
			muzzle.y-direction.y*Art::kAssemblyTravel,muzzle.z-direction.z*Art::kAssemblyTravel})<1.e-5f);
		CHECK(distance(*late->loadedBolt,muzzle)<.00001f);
		for (const bool mounted:{false,true}) for (const bool winding:{false,true}) for (const bool crew:{false,true})
			for (const unsigned ammo:{0u,1u}) {
				const auto view=Art::Read(muzzle,solved,mounted,winding,crew,ammo,cycle*.50f,cycle);
				CHECK(view && view->loadedBolt.has_value()==(mounted && winding && crew && ammo!=0));
			}
		for (const float wait:{-1.f,0.f,cycle+.10f,(std::numeric_limits<float>::infinity)()}) {
			const auto view=Art::Read(muzzle,solved,true,true,true,1u,wait,cycle);
			CHECK(view && !view->loadedBolt); // canceled / committed / unrecognized state
		}
	}
	CHECK(!Art::Read(muzzle,{(std::numeric_limits<float>::quiet_NaN)(),0.f},true,true,true,3u,cycle,cycle));
	return true;
}

bool MistbankDirectBoltKeepsCameraAndMuzzleIndependent() {
	const auto delta=[](Point a,Point b){ return Point{a.x-b.x,a.y-b.y,a.z-b.z}; };
	const auto length=[](Point a){return std::hypot(a.x,a.y,a.z);};
	const auto unit=[&](Point a){const auto d=length(a);return Point{a.x/d,a.y/d,a.z/d};};
	const auto at=[](Point from,Point dir,float d){return Point{from.x+dir.x*d,from.y+dir.y*d,from.z+dir.z*d};};
	const auto muzzle=ToWorld({kBoltBatteryOrigin.x,kBoltBatteryOrigin.y+SiegeMuzzleHeight(SiegeFlightKind::Bolt),
		kBoltBatteryOrigin.z});
	const auto eye=ToWorld({2.50f,12.80f,3.50f});
	const auto center=ToWorld({7.82f,3.32f,-14.f});
	const Point body{.42f,.90f,.42f}, expanded{.52f,1.f,.52f};
	const Point view=delta(ToWorld({7.82f,3.80f,-14.f}),eye);
	const auto ray=BuildSiegeReticleRay(eye,view,muzzle,40.f);
	CHECK(ray);
	const auto groundDistance=(2.40f-eye.y)/ray->direction.y;
	const SiegeAimContact ground{at(eye,ray->direction,groundDistance),groundDistance,17};
	const auto bodies=[&](auto visit){visit(73,center,body);};
	const auto picked=FirstSiegeBoltContact(eye,ray->direction,ray->distance,ground,bodies);
	CHECK(picked && picked->owner==73);
	CHECK(std::fabs(picked->point.z+13.58f)<.001f && std::fabs(picked->point.y-4.016f)<.001f);
	const auto old=FirstSiegeBoltContact(eye,ray->direction,ray->distance,ground,[](auto){});
	CHECK(old && old->owner==17); // old foliage/world-only camera sample or no admitted body
	auto flightHitsBody=[&](Point aim,Point boxHalf){
		const auto flight=BuildSiegeFlight(SiegeFlightKind::Bolt,muzzle,aim);
		const auto d=delta(flight.At(flight.seconds),flight.origin);
		return FirstSiegeBoltContact(flight.origin,unit(d),length(d),std::nullopt,[&](auto visit){
			visit(73,center,boxHalf);
		});
	};
	CHECK(!flightHitsBody(old->point,expanded));
	CHECK(flightHitsBody(picked->point,expanded));
	CHECK(flightHitsBody(picked->point,body)); // the preview's zero-radius centerline
	constexpr float south=3.14159265358979323846f;
	SiegeHeading heading{};
	CHECK(SolveSiegeHeading(muzzle,picked->point,40.f,south,heading,SiegeTraverse::WallBattery));
	CHECK(!SolveSiegeHeading(muzzle,picked->point,9.f,south,heading,SiegeTraverse::WallBattery));
	CHECK(!SolveSiegeHeading(muzzle,picked->point,40.f,0.f,heading,SiegeTraverse::WallBattery));

	const auto atWall=[&](float d){return SiegeAimContact{at(eye,ray->direction,d),d,55};};
	for (float offset:{-2.f,0.f,.001f}) {
		const auto hidden=FirstSiegeBoltContact(eye,ray->direction,ray->distance,atWall(picked->distance+offset),bodies);
		CHECK(hidden && hidden->owner==55);
	}
	const auto beyond=FirstSiegeBoltContact(eye,ray->direction,ray->distance,atWall(picked->distance+.02f),bodies);
	CHECK(beyond && beyond->owner==73);
	CHECK(!FirstSiegeBoltContact(eye,ray->direction,picked->distance-.01f,std::nullopt,bodies));
	const auto nearBody=at(eye,ray->direction,10.f);
	const auto nearest=FirstSiegeBoltContact(eye,ray->direction,ray->distance,ground,[&](auto visit){
		bodies(visit);
		visit(38,nearBody,body);
		visit(0,at(eye,ray->direction,5.f),body);
		visit(99,at(eye,ray->direction,5.f),{0,.9f,.42f});
	});
	CHECK(nearest && nearest->owner==38 && nearest->distance<picked->distance);
	const auto flight=BuildSiegeFlight(SiegeFlightKind::Bolt,muzzle,picked->point);
	const auto classify=[&](bool muzzleBlocked){
		return ClassifyManualFlight(flight,picked->owner,[&](Point from,Point to){
			const auto d=delta(to,from), shotDir=unit(d);
			const auto blocker=muzzleBlocked ? std::optional{SiegeAimContact{at(from,shotDir,3.f),3.f,55}} : std::nullopt;
			const auto first=FirstSiegeBoltContact(from,shotDir,length(d),blocker,bodies);
			return first ? AimSolid{true,first->owner} : AimSolid{};
		});
	};
	CHECK(classify(false)==ManualAimCue::ReticleSolid);
	CHECK(classify(true)==ManualAimCue::FirstSolid); // camera saw the actor, muzzle does not
	return true;
}

bool MistbankBoltFieldUsesOneClearOutsideContact() {
	using namespace IsekaiMistbankBoltField;
	struct Target { Point aim; std::uint64_t key; };
	const auto site=kBoltBatteryOrigin;
	const Point muzzle{site.x,site.y+SiegeMuzzleHeight(SiegeFlightKind::Bolt),site.z};
	const Point near{kBoltBatteryOrigin.x,kCourtY+1.f,kFrontOuterZ-22.f};
	const Point open{near.x+9.f,near.y,near.z-3.f};
	CHECK(OutsideApproach({near.x,near.y-1.f,near.z},true,false));
	CHECK(!OutsideApproach({near.x,near.y-1.f,near.z},false,false));
	CHECK(!OutsideApproach({near.x,near.y-1.f,near.z},true,true));
	CHECK(!OutsideApproach({near.x,near.y-1.f,kFrontOuterZ},true,false));
	CHECK(!OutsideApproach({near.x,(std::numeric_limits<float>::quiet_NaN)(),near.z},true,false));
	SiegeHeading heading{};
	for (const auto aim:{near,open}) {
		CHECK(SolveSiegeHeading(muzzle,aim,40.f,3.14159265f,heading,SiegeTraverse::WallBattery));
		const auto line=BuildSiegeFlight(SiegeFlightKind::Bolt,muzzle,aim);
		const auto face=(muzzle.z-kFrontOuterZ)/(muzzle.z-aim.z);
		CHECK(line.At(line.seconds*face).y>kWallWalkY+kFrontParapetHeight);
	}

	const auto clear=[&](Target target,bool cover,bool ally,bool otherAttacker) {
		const auto flight=BuildSiegeFlight(SiegeFlightKind::Bolt,muzzle,target.aim);
		return SiegeFlightSeesTarget(flight,target.key,[&](Point from,Point to) -> std::uint64_t {
			const Point d{to.x-from.x,to.y-from.y,to.z-from.z};
			const auto meters=std::hypot(d.x,d.y,d.z);
			const Point direction{d.x/meters,d.y/meters,d.z/meters};
			const auto shield=cover ? std::optional<SiegeAimContact>{{flight.At(flight.seconds*.70f),meters*.70f,300}} : std::nullopt;
			const auto first=FirstSiegeBoltContact(from,direction,meters,shield,[&](auto visit) {
				visit(target.key,target.aim,{.39f,.78f,.39f});
				if (ally) visit(500,flight.At(flight.seconds*.86f),{.39f,.78f,.39f});
				if (otherAttacker) visit(501,flight.At(flight.seconds*.80f),{.39f,.78f,.39f});
			});
			return first ? first->owner : 0u;
		});
	};
	CHECK(clear({near,1},false,false,false));
	CHECK(!clear({near,1},true,false,false));
	CHECK(!clear({near,1},false,true,false));
	CHECK(!clear({near,1},false,false,true));
	const std::array<std::optional<Target>,5> targets{{Target{open,2},{},Target{near,1},Target{{open.x,open.y,open.z-9.f},3},
		Target{{open.x,open.y,open.z-18.f},4}}};
	unsigned queries=0;
	const auto choose=[&](bool allCovered) {
		return Select<Target>(targets.size(),muzzle,[&](std::size_t i){return targets[i];},[&](Target target) {
			++queries;
			return clear(target,allCovered || target.key==1,false,false);
		});
	};
	const auto selected=choose(false);
	CHECK(selected && selected->key==2 && queries==2);
	queries=0;
	CHECK(!choose(true) && queries==kFirstContactBudget);
	return true;
}

int main() {
	if (!AuthoredEnvelopeKeepsManualControl() || !FirstSolidNeverLooksThroughAnObstruction() || !HideOldReadWhileCameraMoves() ||
		!ExposedPointsStayInsideCurrentTarget() || !WindingCrewTracksSameSpotAtABoundedRate() ||
		!RaisedLadderHitsTimberButNotTheOpenSpaces() || !NearbyPlayerGetsOneFiniteOfferPerRealCycle() ||
		!OperatorsShareTheLiveOperatingSurface() || !PassivePlayerDoesNotReserveAnUnlaunchedLadder() ||
		!CameraSelectionPreservesTheMuzzleEnvelope() || !WestCinderRequiresTheCurrentReleaseAndRoster() ||
		!MistbankBoltChannelUsesCommittedLaunch() || !MistbankDirectBoltKeepsCameraAndMuzzleIndependent() ||
		!MistbankBoltFieldUsesOneClearOutsideContact()) return 1;
	std::printf("Cloudbreak siege aim: %u pure author-rule checks; no native scene, hit or shot executed.\n",checks);
	return 0;
}
