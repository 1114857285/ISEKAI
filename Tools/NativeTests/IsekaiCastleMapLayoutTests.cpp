#include "../../IsekaiCastleMapLayout.h"
#include "../../IsekaiCastleBattlements.h"
#include "../../IsekaiCastleInterior.h"
#include "../../IsekaiCastleGateApproach.h"
#include "../../IsekaiCastleLadderApproach.h"
#include "../../IsekaiCastleLadderApproachTurns.h"
#include "../../IsekaiCastleLadderDeckExit.h"
#include "../../IsekaiCastleDeckContact.h"
#include "../../IsekaiCastleFrontPresence.h"
#include "../../IsekaiCastleGuardReentry.h"
#include "../../IsekaiCastleCounterpush.h"
#include "../../IsekaiCastlePerimeterChase.h"
#include "../../IsekaiCastleWingDefense.h"
#include "../../IsekaiCastleCourtDefense.h"
#include "../../IsekaiCastleGroundEntryContact.h"
#include "../../IsekaiCastleApproach.h"
#include "../../IsekaiCastleSiegeFlight.h"
#include "../../IsekaiCastleSiegeAim.h"
#include "../../IsekaiCastleStairs.h"
#include "../../IsekaiCastleRoomClosing.h"
#include "../../IsekaiCastleLadderArt.h"
#include "../../IsekaiCastleWorkApproach.h"
#include "../../CombatScopedProjectileOrder.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>

int checks;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::cerr << "line " << __LINE__ << ": " << #__VA_ARGS__ << '\n'; std::exit(1); } } while (false)

using namespace IsekaiCastleMap;

static bool InsidePlanar(Point p, const Bounds& b) {
	return p.x >= b.lower.x && p.x <= b.upper.x && p.z >= b.lower.z && p.z <= b.upper.z;
}
static bool FlatWallAnchor(Point p) { return std::fabs(SampleTerrainTriangle(p.x,p.z)-p.y) < .001f; }

static float StairSurface(Point p,bool breachOpen) {
	float h=kCourtY;
	for (const auto& solid:kCurtainSolids)
		if(solid.upper.y==kWallWalkY && InsidePlanar(p,solid)) h=kWallWalkY;
	if(!breachOpen && InsidePlanar(p,kBreachBay)) h=kWallWalkY;
	for (unsigned lane:{1u,2u}) {
		if(std::fabs(p.x-StairAxisX(lane))>kCourtStairHalfWidth) continue;
		for(unsigned i=0;i<kCourtStairSteps;++i) {
			const float z=kCourtStairFront+kCourtStairTread*i;
			if(p.z>=z && p.z<=z+kCourtStairTread) h=(std::max)(h,kWallWalkY-kCourtStairRise*i);
		}
	}
	return h;
}

static void CheckSplitFrontRouting() {
	CHECK(SplitFrontStair({kBreachX,kWallWalkY,-.78f})==0);
	CHECK(SplitFrontStair({-30.9f,kWallWalkY,27.f})==0); // no rear or side-wall claim
	CHECK(SplitFrontStair({-19.f,kCourtY,-.78f})==0);
	CHECK(ChooseSplitFrontFromCourt(0.f,{})==0);
	CHECK(ChooseSplitFrontFromCourt(-7.f,{1,1})==1);
	CHECK(ChooseSplitFrontFromCourt(7.f,{1,1})==2);
	for (const unsigned origin:{1u,2u}) {
		Point feet=kClimbingRoutes[origin-1].clearExit;
		CHECK(SplitFrontStair(feet)==origin);
		const unsigned destination=3-origin;
		std::array<unsigned,2> defenders{};
		defenders[destination-1]=1;
		CHECK(!DescendSplitFront(origin,false,defenders,false));
		CHECK(DescendSplitFront(origin,true,defenders,false));
		CHECK(DescendSplitFront(origin,true,{},true));
		CHECK(!DescendSplitFront(origin,true,{},false));
		CHECK(!DescendSplitFront(origin,true,{1,1},true)); // local fight takes priority
		const auto walk=[&](CourtStairOrder order) {
			for (unsigned leg=0;leg<12;++leg) {
				const auto goal=StepCourtStair(order,feet,true);
				if (!goal) return true;
				const Point from=feet;
				const float length=std::hypot(goal->x-from.x,goal->z-from.z);
				CHECK(length>.14f);
				for (unsigned i=1;i<=192;++i) {
					const float f=(1.f-.14f/length)*i/192.f;
					Point step{Blend(from.x,goal->x,f),feet.y,Blend(from.z,goal->z,f)};
					step.y=StairSurface(step,true);
					CHECK(std::fabs(step.y-feet.y)<=kCourtStairRise+.001f);
					if (step.y>kCourtY+.30f) CHECK(step.x<=kBreachBay.lower.x || step.x>=kBreachBay.upper.x);
					feet=step;
				}
			}
			return false;
		};
		CHECK(walk({origin,false}));
		CHECK(feet.y==kCourtY && feet.z>22.40f);
		CHECK(ChooseSplitFrontFromCourt(feet.x,defenders)==destination);
		CHECK(walk({destination,true}));
		CHECK(feet.y==kWallWalkY && feet.z<kStairDeckCrossZ+.22f && SplitFrontStair(feet)==destination);
	}
}

static void CheckLadderDeckExitSeparation() {
	using IsekaiCastleBattle::LadderActorSegmentClear;
	constexpr float radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
	constexpr float height=IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
	constexpr float pad=radius+.035f;
	const auto bodyPoint=[](Point p){ return CharacterBodyContact::Point{p.x,p.y,p.z}; };
	const auto avoids=[&](Point start,Point end,Point peer) {
		const auto p=bodyPoint(peer);
		return LadderActorSegmentClear({bodyPoint(start),bodyPoint(end),pad,height,1},{p,p,radius,height,2});
	};
	for (std::size_t wing=0;wing<2;++wing) for (std::size_t channel=0;channel<2;++channel) {
		const auto& route=kClimbingRoutes[wing];
		const float sign=channel==0 ? -1.f : 1.f;
		const Point land{route.clearExit.x+sign*.55f,kWallWalkY,route.clearExit.z};
		const Point peer{route.clearExit.x-sign*.55f,kWallWalkY,route.clearExit.z};
		const LadderDeckExit exit{wing,channel,land};
		const auto old=ConnectWingToMainDeck(land);
		CHECK(old);
		const bool outer=wing==0 ? channel==0 : channel==1;
		CHECK(avoids(land,*old,peer)!=outer); // Exactly the outer rider used to cross the live sibling lane.
		CHECK(PlanLadderDeckExit(exit,land,false).phase==DeckExitPhase::AwaitSupport);
		CHECK(PlanLadderDeckExit(exit,{land.x,land.y,kStairDeckCrossZ},true).phase==DeckExitPhase::SpreadSideways);
		CHECK(PlanLadderDeckExit(exit,peer,true).phase==DeckExitPhase::Invalid);
		CHECK(PlanLadderDeckExit(exit,{land.x,kCourtY,land.z},true).phase==DeckExitPhase::Invalid);
		CHECK(PlanLadderDeckExit(exit,{land.x,kWallWalkY,kCourtStairFront+.1f},true).phase==DeckExitPhase::Invalid);
		CHECK(PlanLadderDeckExit({2,channel,land},land,true).phase==DeckExitPhase::Invalid);
		CHECK(PlanLadderDeckExit({wing,2,land},land,true).phase==DeckExitPhase::Invalid);
		CHECK(std::isfinite(LadderDeckExitThreatSq(land,{land.x-.30f,kWallWalkY,land.z-1.f},1.55f)));
		CHECK(!std::isfinite(LadderDeckExitThreatSq(land,{land.x,kWallWalkY,land.z-2.1f},27.f)));
		CHECK(!std::isfinite(LadderDeckExitThreatSq(land,{land.x,kCourtY,land.z-.8f},1.55f)));
		CHECK(!std::isfinite(LadderDeckExitThreatSq(land,land,0.f)));
		const DeckExitCapsule walker{radius,height};
		const auto spread=PlanLadderDeckExit(exit,land,true);
		const auto at=[&](float outward,float dz) { return Point{land.x+sign*outward,land.y,land.z+dz}; };
		const auto blocks=[&](Point target) { return BlocksLadderSideExit(spread,land,walker,target,walker); };
		CHECK(spread.phase==DeckExitPhase::SpreadSideways);
		CHECK(std::isfinite(LadderDeckExitThreatSq(land,peer,1.85f)) && !blocks(peer));
		CHECK(blocks(at(.85f,0.f)) && blocks(at(.10f,0.f))); // ahead, including a guard already overlapping
		CHECK(!blocks(at(-.20f,0.f))); // an overlap decreases when leaving in the other direction
		CHECK(blocks(at(.70f,-.68f)));
		CHECK(std::isfinite(LadderDeckExitThreatSq(land,at(.70f,-.90f),1.85f)) && !blocks(at(.70f,-.90f)));
		CHECK(std::isfinite(LadderDeckExitThreatSq(land,at(1.83f,0.f),1.85f)) && !blocks(at(1.83f,0.f)));
		CHECK(!blocks(at(.55f,-.76f)));
		CHECK(BlocksLadderSideExit(spread,land,walker,at(.55f,-.76f),{.42f,height}));
		CHECK(!blocks({at(.85f,0.f).x,kCourtY,land.z}));
		CHECK(!BlocksLadderSideExit(spread,land,{-1.f,height},at(.85f,0.f),walker));
		CHECK(!BlocksLadderSideExit(spread,land,walker,{(std::numeric_limits<float>::quiet_NaN)(),land.y,land.z},walker));
		CHECK(!BlocksLadderSideExit({DeckExitPhase::SpreadSideways,land},land,walker,at(.10f,0.f),walker));
		CHECK(!BlocksLadderSideExit(PlanLadderDeckExit(exit,land,false),land,walker,at(.85f,0.f),walker));
		const auto clearMouth=at(.94f,0.f);
		CHECK(PlanLadderDeckExit(exit,clearMouth,true).phase==DeckExitPhase::JoinWallWalk);
		CHECK(std::isfinite(LadderDeckExitThreatSq(clearMouth,at(.30f,0.f),1.85f))); // ordinary near contact returns after spreading
		for (const bool breach:{false,true}) for (const float ox:{-.10f,0.f,.10f}) for (const float oz:{-.10f,0.f,.10f}) {
			Point feet{land.x+ox,land.y,land.z+oz};
			for (const auto phase:{DeckExitPhase::SpreadSideways,DeckExitPhase::JoinWallWalk}) {
				const auto next=PlanLadderDeckExit(exit,feet,true);
				CHECK(next.phase==phase && next.goal.y==feet.y);
				CHECK(avoids(feet,next.goal,peer));
				for (unsigned sample=0;sample<=16;++sample) {
					const float t=static_cast<float>(sample)/16.f;
					CHECK(avoids(feet,next.goal,{peer.x,peer.y,Blend(kFrontOuterZ,peer.z,t)}));
					if (phase==DeckExitPhase::JoinWallWalk)
						CHECK(avoids(feet,next.goal,{land.x,land.y,Blend(kFrontOuterZ,land.z,t)}));
					const Point p{Blend(feet.x,next.goal.x,t),feet.y,Blend(feet.z,next.goal.z,t)};
					for (const float px:{-pad,0.f,pad}) for (const float pz:{-pad,0.f,pad})
						CHECK(StairSurface({p.x+px,p.y,p.z+pz},breach)==kWallWalkY);
				}
				const float leg=std::hypot(next.goal.x-feet.x,next.goal.z-feet.z);
				CHECK(leg>.14f);
				const float travel=(leg-.14f)/leg;
				feet={Blend(feet.x,next.goal.x,travel),feet.y,Blend(feet.z,next.goal.z,travel)};
			}
			CHECK(PlanLadderDeckExit(exit,feet,true).phase==DeckExitPhase::Clear);
			CHECK(!ConnectWingToMainDeck(feet));
		}
	}
}

static void CheckLadderUpperHandoff() {
	using Access=IsekaiCastleLadder::ApproachAccess;
	constexpr DeckExitCapsule body{IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters,
		IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters};
	constexpr float skin=.035f;
	CHECK(LadderFollowerAccess(Access::Entry,false)==Access::Entry);
	CHECK(LadderFollowerAccess(Access::Standby,false)==Access::Standby);
	CHECK(LadderFollowerAccess(Access::Unavailable,false)==Access::Unavailable);
	CHECK(LadderFollowerAccess(Access::Standby,true)==Access::Standby);
	CHECK(LadderFollowerAccess(Access::Unavailable,true)==Access::Unavailable);
	for (std::size_t wing=0;wing<kClimbingRoutes.size();++wing) for (std::size_t ch=0;ch<2;++ch) {
		const auto& route=kClimbingRoutes[wing];
		const float side=ch==0 ? -1.f : 1.f;
		const Point land{route.clearExit.x+side*.55f,route.clearExit.y,route.clearExit.z};
		const LadderDeckExit arriving{wing,ch,land};
		IsekaiCastleLadder::Channel signedRoute{};
		signedRoute.crest={land.x,route.crest.y,route.crest.z};
		signedRoute.upperLanding={land.x,land.y,land.z};
		const auto at=[&](float outward,float along) { return Point{land.x+outward*side,land.y,land.z+along}; };
		const auto blocksWithCapsule=[&](Point feet,bool grounded,DeckExitCapsule teammate) {
			return LandedTeammateBlocksLadderExit(arriving,feet,grounded,teammate,signedRoute,body,skin);
		};
		const auto blocks=[&](Point feet,bool grounded=true) { return blocksWithCapsule(feet,grounded,body); };
		for (const bool breach:{false,true}) {
			CHECK(IsekaiCastleBattle::ReadFrontPresence(land,true,false,breach).place==IsekaiCastleBattle::FrontPlace::Wall);
			CHECK(IsekaiCastleBattle::ReadFrontPresence(at(.68f,-1.25f),true,false,breach).place==IsekaiCastleBattle::FrontPlace::Wall);
		}
		CHECK(blocks(land));
		CHECK(blocks(at(.68f,-1.25f))); // Occupies the approach segment even while off the signed endpoint.
		CHECK(!blocks(at(.78f,-1.25f)));
		CHECK(blocksWithCapsule(at(.78f,-1.25f),true,{.45f,body.height}));
		CHECK(!blocks(at(kDeckExitSideMeters,0.f)));
		CHECK(!blocks(land,false));
		CHECK(!blocks({land.x,kCourtY,land.z}));
		CHECK(!blocksWithCapsule(land,true,{}));
		CHECK(LadderFollowerAccess(Access::Entry,blocks(land))==Access::Standby);
		CHECK(LadderFollowerAccess(Access::Entry,blocks(at(kDeckExitSideMeters,0.f)))==Access::Entry);
		const float peerX=route.clearExit.x-side*.55f;
		const LadderDeckExit peerArrival{wing,1-ch,{peerX,land.y,land.z}};
		auto peerRoute=signedRoute;
		peerRoute.crest.x=peerRoute.upperLanding.x=peerX;
		CHECK(!LandedTeammateBlocksLadderExit(peerArrival,land,true,body,peerRoute,body,skin));
	}
	const auto land=LadderUpperLanding(1,.55f);
	const LadderDeckExit reentry{1,1,land};
	const Point edgeDrop{8139.55f-kWorldOriginX,8.57926f,-3.14454f};
	const Point edgeGround{8139.54980f-kWorldOriginX,8.40f,-3.14454f};
	const Point crest{land.x,kClimbingRoutes[1].crest.y,kClimbingRoutes[1].crest.z};
	CHECK(CanSeedLadderLipWalk(edgeDrop,crest,land));
	CHECK(!CanSeedLadderLipWalk({land.x,7.62237f,-3.86412f},crest,land));
	CHECK(!CanSeedLadderLipWalk({land.x-1.10f,8.57926f,edgeDrop.z},crest,land));
	CHECK(IsekaiCastleBattle::ReadFrontPresence(edgeGround,true,false,false).place==IsekaiCastleBattle::FrontPlace::Outside);
	const auto edgePlan=PlanLadderLipWalk(reentry,edgeGround,body.radius);
	CHECK(edgePlan && edgePlan->goal.x==edgeGround.x && edgePlan->supportProbe.z>=kFrontOuterZ &&
		edgePlan->supportProbe.z-edgeGround.z<body.radius &&
		InWingBattleStrip({edgePlan->goal.x,edgePlan->goal.y,edgePlan->goal.z-.07f},1));
	CHECK(!PlanLadderLipWalk(reentry,edgeDrop,body.radius));
	CHECK(!PlanLadderLipWalk(reentry,{land.x,kWallWalkY,-3.30f},body.radius));
	CHECK(!PlanLadderLipWalk(reentry,{land.x,kCourtY,edgeGround.z},body.radius));
	CHECK(!PlanLadderLipWalk(reentry,{land.x,kWallWalkY,land.z+.45f},body.radius));
	CHECK(!PlanLadderLipWalk(reentry,{land.x+.55f,kWallWalkY,edgeGround.z},body.radius));
	std::cout << "Cloudbreak upper handoff: landed bodies hold only their blocked follower queue.\n";
}

static void CheckNearLadderLanding() {
	constexpr float body=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+.035f;
	for (unsigned wing=0;wing<2;++wing) for (unsigned ch=0;ch<2;++ch) {
		const float sign=ch ? 1.f : -1.f;
		const auto land=LadderUpperLanding(wing,sign*.55f);
		const auto peer=LadderUpperLanding(wing,-sign*.55f);
		const auto& route=kClimbingRoutes[wing];
		const LadderDeckExit exit{wing,ch,land};
		CHECK(land.z-route.crest.z>1.80f && land.z-route.crest.z<1.82f);
		CHECK(std::fabs(land.z-route.clearExit.z)>5.f && land.y==kWallWalkY);
		CHECK(land.z-body>kFrontOuterZ+kFrontParapetDepth);
		CHECK(PlanLadderDeckExit(exit,land,false).phase==DeckExitPhase::AwaitSupport);
		const auto step=PlanLadderDeckExit(exit,land,true);
		CHECK(step.phase==DeckExitPhase::SpreadSideways && step.goal.z==land.z);
		CHECK(sign*(step.goal.x-land.x)>2.f*body);
		CHECK(std::fabs(step.goal.x-peer.x)>std::fabs(land.x-peer.x));
		for(const bool breach:{false,true}) for(unsigned i=0;i<=12;++i)
			for(const float x:{-body,0.f,body}) for(const float z:{-body,0.f,body})
				CHECK(StairSurface({Blend(land.x,step.goal.x,i/12.f)+x,land.y,land.z+z},breach)==kWallWalkY);
		CHECK(PlanLadderDeckExit(exit,step.goal,true).phase==DeckExitPhase::Clear);
	}
}

static void CheckStairsStayOnSupport() {
	const Point roof{0,kWallWalkY,-.78f};
	const Point lostOldLine{Blend(roof.x,kCourtStairAxis,.40f),roof.y,Blend(roof.z,kStairDeckMouthZ,.40f)};
	CHECK(StairSurface(lostOldLine,false)==kCourtY); // the original single diagonal misses the wing
	for(const bool breached:{false,true}) for(const auto lane:{1u,2u}) for(const bool ascend:{false,true})
	for(const int line:{-1,0,1}) {
		CourtStairOrder order{lane,ascend,CourtStairPhase::Approach,line};
		constexpr float bodyPad=.34f+.035f;
		CHECK(std::fabs(StairRouteX(lane,line)-StairAxisX(lane))+bodyPad<kCourtStairHalfWidth);
		CHECK(kStairResponseLineSpacing>2.f*bodyPad);
		Point feet = ascend ? Point{0,kCourtY,14.f}
			: Point{lane==1 ? (breached ? -19.f : -4.f) : 0.f,kWallWalkY,-.78f};
		bool done=false;
		for(unsigned leg=0;leg<10;++leg) {
			const auto goal=StepCourtStair(order,feet,breached);
			if(!goal){done=true;break;}
			const float dx=goal->x-feet.x,dz=goal->z-feet.z,length=std::hypot(dx,dz);
			CHECK(length>.14f);
			const float travel=(length-.14f)/length; // station motor stops just short
			const auto before=feet;
			for(unsigned i=1;i<=192;++i) {
				const float f=travel*static_cast<float>(i)/192.f;
				Point at{before.x+dx*f,feet.y,before.z+dz*f};
				const auto nextY=StairSurface(at,breached);
				if (std::fabs(nextY-feet.y)>kCourtStairRise+.001f)
					std::cerr<<"stair support lane="<<lane<<" line="<<line<<" ascend="<<ascend<<" breach="<<breached
						<<" leg="<<leg<<" feet="<<at.x<<','<<at.y<<','<<at.z<<" nextY="<<nextY
						<<" goal="<<goal->x<<','<<goal->z<<'\n';
				CHECK(std::fabs(nextY-feet.y)<=kCourtStairRise+.001f);
				if (feet.y==kWallWalkY && nextY==kWallWalkY &&
					at.z<kCourtStairFront-.34f && at.z>=-.8f) {
					// Footprint as well as centre remains over the actual deck union.
					CHECK(StairSurface({at.x-.34f,at.y,at.z},breached)==kWallWalkY);
					CHECK(StairSurface({at.x+.34f,at.y,at.z},breached)==kWallWalkY);
					CHECK(StairSurface({at.x,at.y,at.z+.34f},breached)==kWallWalkY);
				}
				feet={at.x,nextY,at.z};
			}
		}
		CHECK(done);
		CHECK(ascend ? (feet.y==kWallWalkY && feet.z<kStairDeckCrossZ+.22f) : (feet.y==kCourtY && feet.z>22.40f));
	}
	CourtStairOrder westBeforeBreach{1,false};
	const auto eastAfterBreach=StepCourtStair(westBeforeBreach,{-4.f,kWallWalkY,.20f},true);
	CHECK(eastAfterBreach && westBeforeBreach.lane==2 && eastAfterBreach->x==kCourtStairAxis);
	CHECK(!StepCourtStair(westBeforeBreach,{kCourtStairAxis,kCourtY,kStairDeckMouthZ},true));
	for(const unsigned lane:{1u,2u}) {
		Point dismount{lane==1 ? -19.f : 19.f,kWallWalkY,3.8f};
		const auto align=ConnectWingToMainDeck(dismount);
		CHECK(align && align->x==StairAxisX(lane) && align->z==dismount.z);
		const auto through=ConnectWingToMainDeck(*align);
		CHECK(through && through->x==align->x && through->z==kStairDeckCrossZ);
		CHECK(!ConnectWingToMainDeck(*through));
		for (const int line:{-1,0,1}) {
			CourtStairOrder climb{lane,true,CourtStairPhase::Approach,line};
			const float inside=lane==1 ? 1.f : -1.f;
			const Point nearSide{StairAxisX(lane)+inside*(kCourtStairHalfWidth+.415f),kCourtY,14.f};
			const auto flank=StepCourtStair(climb,nearSide,false);
			CHECK(flank && flank->z==nearSide.z);
			const Point stopping{flank->x-inside*.14f,kCourtY,flank->z};
			CHECK(std::fabs(stopping.x-StairAxisX(lane))>kCourtStairHalfWidth+.375f);
			const auto lower=StepCourtStair(climb,stopping,false);
			CHECK(lower && lower->x==stopping.x && lower->z==kStairCourtMouthZ);
			const auto alignLow=StepCourtStair(climb,{lower->x,lower->y,lower->z-.14f},false);
			CHECK(alignLow && alignLow->x==StairRouteX(lane,line) && alignLow->z==kStairCourtMouthZ);
		}
	}
}

static void CheckOutdoorStairApproach() {
	constexpr float pad=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kGateApproachSkin;
	const auto clearRoomWalls=[pad](Point from,Point to) {
		for (std::size_t room=0;room<kRooms.size();++room) {
			const auto shell=IsekaiCastleRoomArchitecture::Describe(room);
			for (std::size_t part=0;part<shell.count;++part) {
				const auto& item=shell.parts[part];
				if (!item.solid || item.bounds.lower.y>=kPlayerMeters) continue;
				if (GatePathHits(from,to,IsekaiCastleRoomArchitecture::At(shell.anchor,item.bounds),pad)) return false;
			}
		}
		return true;
	};
	const std::array<Point,7> starts{{{-24.f,kCourtY,7.f},{24.f,kCourtY,3.5f},{-4.f,kCourtY,38.7f},
		{-28.8f,kCourtY,8.5f},{28.8f,kCourtY,3.5f},{-.5f,kCourtY,38.6f},{-9.8f,kCourtY,37.9f}}};
	for (auto start:starts) for (const unsigned lane:{1u,2u}) {
		const Point old{start.z<kStairCourtMouthZ ? start.x : StairRouteX(lane,1),kCourtY,kStairCourtMouthZ};
		CHECK(!clearRoomWalls(start,old)); // previous live walking target crossed real parts
		CHECK(!RouteCourtAscentAroundRooms(kRooms[0].inside.lower,old)); // not an indoor exit planner
		auto order=DirectedCourtStair(lane,true);
		Point feet=start;
		for (unsigned tick=0;tick<320 && order.phase==CourtStairPhase::Approach;++tick) {
			const auto goal=StepCourtStair(order,feet,true);
			CHECK(goal);
			if (order.phase!=CourtStairPhase::Approach) break;
			CHECK(clearRoomWalls(feet,*goal));
			CHECK(goal->y==kCourtY && InsideCourtGuardLine(*goal));
			for (const auto stair:{1u,2u}) {
				const auto axis=StairAxisX(stair);
				const Bounds treads{{axis-kCourtStairHalfWidth,kCourtY,kCourtStairFront},
					{axis+kCourtStairHalfWidth,kWallWalkY,kCourtStairFront+kCourtStairSteps*kCourtStairTread}};
				CHECK(!GatePathHits(feet,*goal,treads,pad));
			}
			const auto distance=std::hypot(feet.x-goal->x,feet.z-goal->z);
			CHECK(distance>.14f);
			const float step=(std::min)(.27f,distance-.14f)/distance;
			feet.x=Blend(feet.x,goal->x,step);
			feet.z=Blend(feet.z,goal->z,step);
		}
		const bool arrived=order.phase==CourtStairPhase::Traverse && OnCourtStairContactSurface(feet,lane);
		if (!arrived) std::cerr << "start " << start.x << ',' << start.z << " lane " << lane
			<< " feet " << feet.x << ',' << feet.z << " phase " << static_cast<int>(order.phase) << '\n';
		CHECK(arrived);
	}
	for (const unsigned lane:{1u,2u}) {
		auto order=DirectedCourtStair(lane,true);
		constexpr Point clearStart{0.f,kCourtY,3.20f};
		const auto first=StepCourtStair(order,clearStart,true);
		CHECK(first && first->x==clearStart.x && first->y==clearStart.y && first->z==kStairCourtMouthZ);
		const auto align=StepCourtStair(order,*first,true);
		CHECK(align && align->x==StairRouteX(lane,1) && align->z==kStairCourtMouthZ);
	}
}

static void CheckCourtStairApproachRecovery() {
	const auto order=DirectedCourtStair(1,true);
	const Point feet{-11.f,kCourtY,25.f};
	auto planned=order;
	const auto target=StepCourtStair(planned,feet,true);
	CHECK(target && planned.phase==CourtStairPhase::Approach);
	CourtStairApproachProgress walk;
	CHECK(!walk.Observe(order,feet,*target,true,1,1.f));
	CHECK(!walk.Observe(order,feet,*target,true,2,2.f));
	CHECK(!walk.Observe(order,feet,*target,true,4,2.f)); // inactive tick doesn't continue old order
	CHECK(!walk.Observe(order,feet,*target,false,5,3.f)); // hit/queued action does not measure walking
	CHECK(!walk.Observe(order,feet,*target,true,6,1.f));
	CHECK(!walk.Observe(order,feet,*target,true,7,2.f));
	CHECK(walk.Observe(order,feet,*target,true,8,1.f));
	walk.Redirected();
	CHECK(!walk.Observe(order,feet,*target,true,9,1.f));
	const Point advanced{Blend(feet.x,target->x,.5f),kCourtY,Blend(feet.z,target->z,.5f)};
	CHECK(!walk.Observe(order,advanced,*target,true,10,3.f)); // actual progress restarts the clock
	CHECK(!walk.Observe(order,*target,*target,true,11,5.f)); // motor arrival

	const auto allow=[](Point) { return true; };
	const auto reject=[](Point) { return false; };
	const auto centre=RedirectCourtApproach(order,feet,*target,true,false,true,allow);
	CHECK(centre && centre->first.lane==1 && centre->first.line==0);
	CHECK(!RedirectCourtApproach(order,feet,*target,true,false,false,allow));
	CHECK(!RedirectCourtApproach(order,feet,*target,true,true,true,reject));
	const auto other=RedirectCourtApproach(order,feet,*target,true,true,false,allow);
	CHECK(other && other->first.lane==2 && other->first.line==1);
	auto boarding=order;
	boarding.phase=CourtStairPhase::Traverse;
	CHECK(!RedirectCourtApproach(boarding,feet,*target,true,true,true,allow));
	CHECK(!walk.Observe(boarding,feet,*target,true,12,10.f));
	CHECK(!RedirectCourtApproach(DirectedCourtStair(1,false),feet,*target,true,true,true,allow));

	CourtStairApproachProgress bounded;
	CHECK(!bounded.Observe(order,feet,*target,true,1,1.f));
	CHECK(bounded.Observe(order,feet,*target,true,2,3.f));
	bounded.Redirected();
	CHECK(!bounded.Observe(order,feet,*target,true,3,1.f));
	CHECK(bounded.Observe(order,feet,*target,true,4,3.f));
	bounded.Redirected();
	CHECK(!bounded.Observe(order,feet,*target,true,5,1.f));
	CHECK(!bounded.Observe(order,feet,*target,true,6,9.f)); // no endless right/centre oscillation
	CHECK(!bounded.Observe(boarding,feet,*target,true,7,1.f));
	CHECK(!bounded.Observe(order,feet,*target,true,8,1.f));
	CHECK(bounded.Observe(order,feet,*target,true,9,3.f)); // after a real climb, new approach can recover again
	const Point shoulder{StairAxisX(1),kCourtY,9.f};
	auto around=order;
	const auto flank=StepCourtStair(around,shoulder,true);
	CHECK(flank && around.phase==CourtStairPhase::Approach);
	CHECK(!RedirectCourtApproach(around,shoulder,*flank,true,false,true,allow)); // same shared corner is not an alternate

	const Point middle{0.f,kCourtY,14.f}, ahead{0.f,kCourtY,23.10f};
	unsigned probes=0;
	const auto side=FindCourtStairSideStep(middle,ahead,true,[&](Point goal) { ++probes; return goal.x<0.f; });
	CHECK(side && probes==2 && side->x<-.90f && side->z>middle.z && side->y==kCourtY);
	CHECK(!FindCourtStairSideStep(middle,ahead,true,reject));
	CHECK(!FindCourtStairSideStep(shoulder,Point{shoulder.x,kCourtY,14.f},true,allow));
	auto skirt=order;
	skirt.approachBypass=side;
	const auto move=StepCourtStair(skirt,middle,true);
	CHECK(move && move->x==side->x && move->z==side->z && skirt.approachBypass);
	const auto after=StepCourtStair(skirt,*side,true);
	CHECK(after && !skirt.approachBypass && after->z!=side->z);
}

static void CheckCourtRoomClosing() {
	constexpr float pad=CourtRoomRoute::Clearance;
	const auto canWalk=[](Point feet,Point goal) {
		for (std::size_t room=0;room<kRooms.size();++room) {
			const auto shell=IsekaiCastleRoomArchitecture::Describe(room);
			for (std::size_t part=0;part<shell.count;++part) {
				const auto& p=shell.parts[part];
				if (p.solid && p.bounds.lower.y<kPlayerMeters &&
					GatePathHits(feet,goal,IsekaiCastleRoomArchitecture::At(shell.anchor,p.bounds),CourtRoomRoute::Clearance)) return false;
			}
		}
		for (const auto& prop:IsekaiCastleInterior::kProps)
			if (prop.solid && GatePathHits(feet,goal,IsekaiCastleInterior::Footprint(prop),CourtRoomRoute::Clearance)) return false;
		const auto boxes=CourtExteriorSolids();
		return !GatePathHits(feet,goal,*boxes[kRooms.size()],CourtRoomRoute::Clearance) &&
			!GatePathHits(feet,goal,*boxes[kRooms.size()+1],CourtRoomRoute::Clearance);
	};
	struct Trial { std::size_t room; Point feet,target; bool legacyBlocked; };
	const std::array<Trial,8> trials{{
		{0,{-25.f,kCourtY,7.f},{-24.f,kCourtY,14.f},true},
		{1,{24.f,kCourtY,3.5f},{25.f,kCourtY,9.f},true},
		{2,{-4.f,kCourtY,38.7f},{-3.f,kCourtY,32.f},true},
		{0,{0.f,kCourtY,13.f},{-24.f,kCourtY,15.f},true},
		{1,{.2f,kCourtY,18.f},{26.f,kCourtY,8.f},true},
		{2,{-4.5f,kCourtY,34.95f},{.4f,kCourtY,34.95f},true}, // Dispatch desk blocks the apparent contact
		{2,{-4.f,kCourtY,24.f},{-2.5f,kCourtY,32.f},false},
		{2,{-2.5f,kCourtY,32.f},{-1.22f,kCourtY,34.95f},true}, // Target pressed against padded desk
	}};
	for (const auto& trial:trials) {
		const auto room=trial.room;
		CourtExteriorRoute outside(CourtExteriorSolids());
		CourtRoomRoute inside(CourtRoomSolids(room),{kRooms[room].inside});
		CHECK(GroundedClosingRoom(trial.target,true)==room);
		CHECK(!GroundedClosingRoom(trial.target,false));
		CHECK(!GroundedClosingRoom({trial.target.x,8.4f,trial.target.z},true));
		CHECK(!GroundedClosingRoom(kRooms[room].door,true));
		CHECK(!PlanClosingRoomStep(trial.feet,trial.target,false,room,outside,inside));
		CHECK(!PlanClosingRoomStep(trial.feet,trial.target,true,(room+1)%kRooms.size(),outside,inside));
		if (trial.legacyBlocked) CHECK(!canWalk(trial.feet,trial.target));
		Point feet=trial.feet;
		bool arrived=false, entered=GroundedClosingRoom(feet,true)==room;
		for (unsigned tick=0;tick<320;++tick) {
			const bool interior=GroundedClosingRoom(feet,true)==room;
			if (interior && !entered) {
				const auto door=kRooms[room].door;
				const bool south=door.z==kRooms[room].inside.lower.z;
				CHECK(std::fabs(south ? feet.x-door.x : feet.z-door.z)<=.38f);
				entered=true;
			}
			bool blocked=false;
			for (const auto& prop:IsekaiCastleInterior::kProps)
				if (prop.solid && GatePathHits(feet,trial.target,IsekaiCastleInterior::Footprint(prop),.025f)) { blocked=true; break; }
			if (interior && !blocked && std::hypot(feet.x-trial.target.x,feet.z-trial.target.z)<=1.55f) { arrived=true; break; }
			const auto goal=PlanClosingRoomStep(feet,trial.target,true,room,outside,inside);
			CHECK(goal && canWalk(feet,*goal));
			CHECK(CourtExteriorDomain{}.Contains(*goal,pad) && goal->y==kCourtY);
			const float distance=std::hypot(feet.x-goal->x,feet.z-goal->z);
			CHECK(distance>.14f);
			const float step=(std::min)(.28f,distance-.14f)/distance;
			feet.x=Blend(feet.x,goal->x,step);
			feet.z=Blend(feet.z,goal->z,step);
		}
		if (!arrived) std::cerr << "room " << room << " start " << trial.feet.x << ',' << trial.feet.z << " final " << feet.x << ',' << feet.z << '\n';
		CHECK(entered && arrived);
	}
}

static void CheckDirectedStairContact() {
	using IsekaiCastleBattle::LadderActorSegmentClear;
	constexpr float radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
	constexpr float pad=radius+.035f;
	constexpr float height=IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
	CHECK(2.f*(kStairResponseLineSpacing-kStairLineAlign)>2.f*pad);
	CHECK(kStairResponseLineSpacing+kStairLineAlign+pad<kCourtStairHalfWidth);
	for (const unsigned lane:{1u,2u}) {
		const auto asc=DirectedCourtStair(lane,true),desc=DirectedCourtStair(lane,false);
		CHECK(asc.ascend && asc.line==1 && !desc.ascend && desc.line==-1 && asc.lane==desc.lane);
		CHECK(asc.phase==CourtStairPhase::Approach && desc.phase==CourtStairPhase::Approach);
		const float axis=StairAxisX(lane);
		for (unsigned i=0;i<kCourtStairSteps;++i) {
			const float z=kCourtStairFront+kCourtStairTread*(static_cast<float>(i)+.50f);
			const float y=StairSurface({axis,0.f,z},true);
			const auto clear=[&](float x1,float x2) {
				const CharacterBodyContact::Point feet{x2,y,z};
				return LadderActorSegmentClear({{x1,y,z-.30f},{x1,y,z+.30f},pad,height,1},{feet,feet,radius,height,2});
			};
			CHECK(!clear(axis,axis)); // Old order sends both to the centre.
			const float up=StairRouteX(lane,asc.line)-kStairLineAlign;
			const float down=StairRouteX(lane,desc.line)+kStairLineAlign;
			CHECK(clear(up,down) && clear(down,up));
			CHECK(StairSurface({up+pad,0.f,z},true)==y && StairSurface({down-pad,0.f,z},true)==y);
			const Point source{up,y,z};
			CHECK(std::isfinite(CourtStairContactSq(source,{down,y,z},lane,1.55f)));
			CHECK(!std::isfinite(CourtStairContactSq(source,{down,y,z},3-lane,1.55f)));
			CHECK(!std::isfinite(CourtStairContactSq(source,{down,y-.40f,z},lane,1.55f)));
			const Point lipA{up,y+.28f,z},lipB{down,y-.28f,z};
			CHECK(OnCourtStairContactSurface(lipA,lane) && OnCourtStairContactSurface(lipB,lane));
			CHECK(!std::isfinite(CourtStairContactSq(lipA,lipB,lane,1.55f)));
			CHECK(!std::isfinite(CourtStairContactSq({axis+1.15f,y,z},{axis-1.15f,y,z},lane,27.f)));
			// Resume the same committed direction and column after close combat.
			auto resume=asc;
			resume.phase=CourtStairPhase::Traverse;
			const auto next=StepCourtStair(resume,source,true);
			CHECK(next && next->x==StairRouteX(lane,1) && resume.ascend && resume.lane==lane);
			resume=desc; resume.phase=CourtStairPhase::Traverse;
			const auto back=StepCourtStair(resume,{down,y,z},true);
			CHECK(back && back->x==StairRouteX(lane,-1) && !resume.ascend && resume.lane==lane);
		}
		CHECK(!OnCourtStairContactSurface({axis,kCourtY,kStairDeckMouthZ},lane));
		CHECK(!OnCourtStairContactSurface({axis,kWallWalkY,kStairCourtMouthZ},lane));
		CHECK(OnCourtStairContactSurface({axis,kCourtY,kStairCourtMouthZ},lane));
		CHECK(OnCourtStairContactSurface({axis,kWallWalkY,kStairDeckMouthZ},lane));
	}
}

static void CheckDisplacedStairOrders() {
	using Recovery=CourtStairRecovery;
	for (unsigned lane:{1u,2u}) for (bool breach:{false,true}) {
		const float axis=StairAxisX(lane);
		for (float side:{-1.f,1.f}) {
			Point feet{axis+side*(kCourtStairHalfWidth+.40f),kCourtY,12.f};
			auto order=DirectedCourtStair(lane,true);
			order.phase=CourtStairPhase::Traverse;
			// The old high-end goal would cut directly into an elevated tread
			// before reaching the legitimate first riser at the low mouth.
			const Point oldLine{Blend(feet.x,StairRouteX(lane,order.line),.80f),feet.y,Blend(feet.z,kStairDeckExitZ,.80f)};
			CHECK(StairSurface(oldLine,breach)>kCourtY+2.f*kCourtStairRise);
			Recovery actual{};
			const auto flank=StepCourtStair(order,feet,breach,&actual);
			CHECK(actual==Recovery::ReenterFromCourt && order.phase==CourtStairPhase::Approach);
			CHECK(flank && flank->z==feet.z && (flank->x-feet.x)*side>0.f);
			CHECK(std::fabs(flank->x-axis)>kCourtStairHalfWidth+.375f);
			bool arrived=false, reachedLowEnd=false;
			for (unsigned leg=0;leg<14;++leg) {
				const auto goal=StepCourtStair(order,feet,breach,&actual);
				if (!goal) { arrived=feet.y==kWallWalkY && feet.z<kStairDeckCrossZ+.22f; break; }
				const auto dx=goal->x-feet.x,dz=goal->z-feet.z;
				const auto length=std::hypot(dx,dz);
				CHECK(length>.14f && order.ascend && order.lane==lane && order.line==1);
				const auto start=feet;
				for (unsigned i=1;i<=128;++i) {
					const float f=(length-.14f)/length*static_cast<float>(i)/128.f;
					const Point p{start.x+dx*f,feet.y,start.z+dz*f};
					const float y=StairSurface(p,breach);
					if (p.z>kStairCourtMouthZ-.23f && y==kCourtY) reachedLowEnd=true;
					CHECK(y==kCourtY || reachedLowEnd);
					CHECK(std::fabs(y-feet.y)<=kCourtStairRise+.001f);
					feet={p.x,y,p.z};
				}
			}
			CHECK(reachedLowEnd && arrived);
		}
		Recovery actual{};
		const Point court{axis+2.15f,kCourtY,11.f};
		auto desc=DirectedCourtStair(lane,false);
		desc.phase=CourtStairPhase::Traverse;
		CHECK(!StepCourtStair(desc,court,breach,&actual) && actual==Recovery::ReachedFloor);
		const float midZ=kCourtStairFront+kCourtStairTread*4.5f;
		const Point knockedSideways{axis-.52f,StairSurface({axis,0.f,midZ},breach),midZ};
		auto asc=DirectedCourtStair(lane,true);
		asc.phase=CourtStairPhase::ClearDeck;
		const auto realign=StepCourtStair(asc,knockedSideways,breach,&actual);
		CHECK(realign && realign->z==midZ && realign->x==StairRouteX(lane,1));
		CHECK(actual==Recovery::ResumeTreads && asc.phase==CourtStairPhase::Traverse && asc.ascend);
		const Point centered{realign->x,knockedSideways.y,midZ};
		const auto resume=StepCourtStair(asc,centered,breach,&actual);
		CHECK(resume && resume->z==kStairDeckExitZ && actual==Recovery::None);
		asc.phase=CourtStairPhase::ClearDeck;
		CHECK(StepCourtStair(asc,court,breach,&actual) && actual==Recovery::ReenterFromCourt);
		desc.phase=CourtStairPhase::Traverse;
		const Point outside{axis-3.f,kCourtY,kFrontOuterZ-2.f};
		CHECK(!StepCourtStair(desc,outside,breach,&actual) && actual==Recovery::LostRoute);
	}
	Recovery actual{};
	auto west=DirectedCourtStair(1,false);
	west.phase=CourtStairPhase::Traverse;
	const auto east=StepCourtStair(west,{-4.f,kWallWalkY,kStairDeckCrossZ},true,&actual);
	CHECK(east && actual==Recovery::ReenterFromDeck && west.lane==2 && east->x==StairRouteX(2,-1));
	auto ascent=DirectedCourtStair(1,true);
	ascent.phase=CourtStairPhase::ClearDeck;
	CHECK(!StepCourtStair(ascent,{-4.f,kWallWalkY,kStairDeckCrossZ},true,&actual) && actual==Recovery::ReachedFloor);
	CHECK(!StepCourtStair(ascent,{kBreachX,kWallWalkY,kStairDeckCrossZ},true,&actual) && actual==Recovery::LostRoute);
}

static void CheckStairPresenceAndClosingOrders() {
	using namespace IsekaiCastleBattle;
	const Point outside{0.f,kCourtY,-10.f};
	const Point court{0.f,kCourtY,14.f};
	const Point wall{0.f,kWallWalkY,kStairDeckCrossZ};
	CHECK(ReadFrontPresence(outside,false,false,false).place==FrontPlace::Outside);
	CHECK(ReadFrontPresence(court,false,false,false).place==FrontPlace::Transit);
	CHECK(ReadFrontPresence(wall,false,false,false).place==FrontPlace::Transit);
	CHECK(ReadFrontPresence(wall,true,false,false).place==FrontPlace::Wall);
	CHECK(ReadFrontPresence(court,true,false,false).place==FrontPlace::Court);
	constexpr float bottom=kCourtStairFront+kCourtStairTread*kCourtStairSteps;
	for (unsigned lane:{1u,2u}) {
		const float x=StairRouteX(lane,1);
		CHECK(ReadFrontPresence({x,kWallWalkY,kStairDeckMouthZ},true,false,false).place==FrontPlace::Wall);
		CHECK(ReadFrontPresence({x,kCourtY,kStairCourtMouthZ},true,false,false).place==FrontPlace::Court);
		CHECK(ReadFrontPresence({x,kWallWalkY,kCourtStairFront+.02f},true,false,false).stair==lane);
		CHECK(ReadFrontPresence({x,kCourtY+kCourtStairRise,bottom+.05f},true,false,false).stair==lane);
		CHECK(ReadFrontPresence({x,kCourtY,bottom+.05f},true,false,false).place==FrontPlace::Court);
		for (unsigned tread=0;tread<kCourtStairSteps;++tread) for (float sample:{.15f,.50f,.85f}) {
			const float z=kCourtStairFront+(static_cast<float>(tread)+sample)*kCourtStairTread;
			const Point p{x,StairSurface({x,0.f,z},false),z};
			const auto transit=ReadFrontPresence(p,true,false,false);
			CHECK(transit.place==FrontPlace::Transit && transit.stair==lane);
			const auto floating=ReadFrontPresence(p,false,false,false),riding=ReadFrontPresence(p,true,true,false);
			CHECK(floating.place==FrontPlace::Transit && !floating.stair);
			CHECK(riding.place==FrontPlace::Transit && !riding.stair);
			FrontPopulation pop{};
			AccumulateFrontPresence(pop,Side::Attackers,transit,true);
			AccumulateFrontPresence(pop,Side::Defenders,ReadFrontPresence(wall,true,false,false),false);
			CHECK(pop.attackers==1 && !pop.courtAttackers && !pop.wallAttackers && !pop.outsideAutonomousAssault);
			CHECK(pop.transitingAttackers==1 && pop.attackStair[lane-1]==1 && pop.defenders==1 && pop.wallDefenders==1);
			CHECK(!SelectClosingOrders(pop,60.f).sendDeckToCourt && !SelectClosingOrders(pop,60.f).sendReserveOntoWall);
			pop={};
			AccumulateFrontPresence(pop,Side::Defenders,transit,false);
			CHECK(OnlyDefenderTreadTarget(pop,0.f)==lane);
			CHECK(DescendToTreadTarget(StairAxisX(3-lane),lane,true)==3-lane);
			CHECK(DescendToTreadTarget(StairAxisX(3-lane),lane,false)==lane);
			AccumulateFrontPresence(pop,Side::Defenders,floating,false);
			CHECK(!OnlyDefenderTreadTarget(pop,0.f) && pop.defenders==2 && pop.transitingDefenders==2);
		}
	}
	FrontPopulation mixed{};
	AccumulateFrontPresence(mixed,Side::Attackers,ReadFrontPresence(outside,false,false,false),true);
	AccumulateFrontPresence(mixed,Side::Attackers,ReadFrontPresence(court,true,false,false),false);
	AccumulateFrontPresence(mixed,Side::Defenders,ReadFrontPresence(wall,true,false,false),false);
	AccumulateFrontPresence(mixed,Side::Defenders,ReadFrontPresence(outside,true,false,false),false);
	AccumulateFrontPresence(mixed,Side::Defenders,{FrontPlace::Transit,2},false);
	CHECK(mixed.attackers==mixed.outsideAttackers+mixed.courtAttackers+mixed.wallAttackers+mixed.transitingAttackers);
	CHECK(mixed.defenders==mixed.outsideDefenders+mixed.courtDefenders+mixed.wallDefenders+mixed.transitingDefenders);
	CHECK(!OnlyDefenderTreadTarget(mixed,0.f) && mixed.outsideAutonomousAssault==1);
	FrontPopulation landed{};
	AccumulateFrontPresence(landed,Side::Attackers,ReadFrontPresence(court,true,false,false),false);
	AccumulateFrontPresence(landed,Side::Defenders,ReadFrontPresence(wall,true,false,false),false);
	CHECK(SelectClosingOrders(landed,0.f).sendDeckToCourt);
	FrontPopulation twoStairs{};
	AccumulateFrontPresence(twoStairs,Side::Defenders,{FrontPlace::Transit,1},false);
	AccumulateFrontPresence(twoStairs,Side::Defenders,{FrontPlace::Transit,2},false);
	CHECK(OnlyDefenderTreadTarget(twoStairs,-5.f)==1 && OnlyDefenderTreadTarget(twoStairs,5.f)==2);
}

static void CheckReacquireActualTread() {
	using namespace IsekaiCastleBattle;
	using Phase=CourtStairPhase;
	using Recovery=CourtStairRecovery;
	for (const bool breach:{false,true}) for (const unsigned standing:{1u,2u}) for (const unsigned assigned:{1u,2u})
	for (const bool ascend:{false,true}) for (const auto phase:{Phase::Approach,Phase::Traverse,Phase::ClearDeck})
	for (const unsigned tread:{0u,4u,8u,19u}) {
		if (!ascend && phase==Phase::ClearDeck) continue;
		const float z=kCourtStairFront+(static_cast<float>(tread)+.50f)*kCourtStairTread;
		const float x=StairAxisX(standing);
		const Point feet{x,StairSurface({x,0.f,z},breach),z};
		const auto nativeClass=ReadFrontPresence(feet,true,false,breach);
		CHECK(nativeClass.place==FrontPlace::Transit && nativeClass.stair==standing);
		CHECK(!ReadFrontPresence(feet,false,false,breach).stair && !ReadFrontPresence(feet,true,true,breach).stair);
		auto order=DirectedCourtStair(assigned,ascend);
		order.phase=phase;
		Recovery result{};
		const auto align=StepCourtStair(order,feet,breach,&result);
		const auto expected=phase==Phase::Traverse && standing==assigned ? Recovery::None : Recovery::ResumeTreads;
		CHECK(result==expected && order.phase==Phase::Traverse && order.lane==standing && order.ascend==ascend);
		CHECK(align && align->x==StairRouteX(standing,ascend ? 1 : -1) && align->z==feet.z && align->y==feet.y);
		CHECK(StairSurface(*align,breach)==feet.y);
		const auto onward=StepCourtStair(order,*align,breach,&result);
		CHECK(onward && result==Recovery::None && onward->x==align->x);
		CHECK(onward->z==(ascend ? kStairDeckExitZ : kStairCourtMouthZ));
		CHECK(ascend ? onward->z<feet.z : onward->z>feet.z);
		Point now=*align;
		unsigned walks=0;
		for (;walks<4;++walks) {
			const auto goal=StepCourtStair(order,now,breach);
			if (!goal) break;
			const auto start=now;
			const float dz=goal->z-start.z;
			CHECK(std::fabs(dz)>.14f && (ascend ? dz<0.f : dz>0.f));
			const float distance=std::fabs(dz)-.14f;
			const auto samples=static_cast<unsigned>(std::ceil(distance/.13f));
			for (unsigned i=1;i<=samples;++i) {
				const float nextZ=start.z+std::copysign(distance*i/samples,dz);
				const float nextY=StairSurface({start.x,0.f,nextZ},breach);
				CHECK(std::fabs(nextY-now.y)<=kCourtStairRise+.001f);
				CHECK(ascend ? nextY>=now.y : nextY<=now.y);
				now={start.x,nextY,nextZ};
			}
		}
		CHECK(walks<4 && (ascend ? now.y==kWallWalkY : now.y==kCourtY));
	}
	for (const auto lane:{1u,2u}) {
		const float x=StairAxisX(lane), z=kCourtStairFront+5.50f*kCourtStairTread;
		const float y=StairSurface({x,0.f,z},false);
		CHECK(!GroundedCourtTread({x,kWallWalkY,kStairDeckMouthZ})); // actual upper pad
		CHECK(!GroundedCourtTread({x,kCourtY,kStairCourtMouthZ})); // actual lower pad
		CHECK(!GroundedCourtTread({x,kCourtY,z})); // court below stairs
		CHECK(!GroundedCourtTread({x+kCourtStairHalfWidth+.3f,y,z})); // outside footprint
		CHECK(!GroundedCourtTread({x,y+.55f,z})); // coincident XZ is not support
		Recovery result{};
		auto down=DirectedCourtStair(lane,false);
		CHECK(!StepCourtStair(down,{x,kCourtY,kStairCourtMouthZ},false,&result) && result==Recovery::ReachedFloor);
		auto up=DirectedCourtStair(lane,true);
		CHECK(!StepCourtStair(up,{x,kWallWalkY,kStairDeckMouthZ},false,&result) && result==Recovery::ReachedFloor);
	}
}

static void CheckFrontIdentityAtSimilarHeights() {
	using namespace IsekaiCastleBattle;
	for (const auto playerSide:{Side::Attackers,Side::Defenders}) {
		FrontPopulation staged{};
		for (const auto& slot:BuildRoster(playerSide)) {
			const auto standing=ReadFrontPresence(SpawnFeet(slot),true,false,false);
			const auto expected=slot.side==Side::Attackers ? FrontPlace::Outside :
				slot.formation==Formation::CourtReserve ? FrontPlace::Court : FrontPlace::Wall;
			CHECK(standing.place==expected && standing.stair==0);
			AccumulateFrontPresence(staged,slot.side,standing,false);
		}
		CHECK(staged.attackers==144 && staged.defenders==96);
		CHECK(staged.outsideAttackers==144 && staged.courtDefenders==24 && staged.wallDefenders==72);
	}

	const Point bay{kBreachX,kWallWalkY,kFrontZ};
	const Point court{0.f,kCourtY,14.f};
	const Point highInside{0.f,kWallWalkY,32.f};
	CHECK(ReadFrontPresence(bay,true,false,false).place==FrontPlace::Wall);
	CHECK(ReadFrontPresence(bay,true,false,true).place==FrontPlace::Transit);
	CHECK(ReadFrontPresence({bay.x,kCourtY,bay.z},true,false,true).place==FrontPlace::Outside);
	for (const bool breach:{false,true}) {
		unsigned higherGround=0;
		for (float z=42.f;z<=69.f;z+=1.125f) for (float x=-51.f;x<=51.f;x+=2.25f) {
			const Point hill{x,SampleTerrainTriangle(x,z),z};
			if (hill.y<=kWallWalkY-.45f) continue;
			++higherGround;
			CHECK(ReadFrontPresence(hill,true,false,breach).place==FrontPlace::Outside);
			CHECK(!IsCourtAscentWallTarget(hill,true,breach));
		}
		CHECK(higherGround>100); // real samples reproduce the old height-only match
		for (const auto p:{Point{-31.2f,kWallWalkY,16.f},Point{31.2f,kWallWalkY,16.f},
			Point{0.f,kWallWalkY,40.25f}, kClimbingRoutes[0].clearExit,kClimbingRoutes[1].clearExit}) {
			CHECK(ReadFrontPresence(p,true,false,breach).place==FrontPlace::Wall);
			CHECK(IsCourtAscentWallTarget(p,true,breach));
			CHECK(ReadFrontPresence(p,false,false,breach).place==FrontPlace::Transit);
			CHECK(ReadFrontPresence(p,true,true,breach).place==FrontPlace::Transit);
		}
		const Point rearHill{0.f,SampleTerrainTriangle(0.f,67.f),67.f};
		FrontPopulation pressure{};
		AccumulateFrontPresence(pressure,Side::Attackers,ReadFrontPresence(court,true,false,breach),true);
		AccumulateFrontPresence(pressure,Side::Defenders,ReadFrontPresence(rearHill,true,false,breach),false);
		AccumulateFrontPresence(pressure,Side::Defenders,ReadFrontPresence(highInside,true,false,breach),false);
		CHECK(pressure.defenders==2 && pressure.outsideDefenders==1 && pressure.transitingDefenders==1);
		CHECK(!pressure.wallDefenders && !pressure.courtDefenders);
		CHECK(!SelectCourtAttackAscent(court,true,breach,pressure,rearHill,{}));
	}
}

static void CheckCourtAttackAscentHandoff() {
	using namespace IsekaiCastleBattle;
	const Point courtyard{0.f,kCourtY,10.f};
	const Point eastWall{20.f,kWallWalkY,kFrontZ},westWall{-20.f,kWallWalkY,kFrontZ};
	const Point highRoof{0.f,kWallWalkY,32.f},removedDeck{kBreachX,kWallWalkY,kFrontZ};
	FrontPopulation pop{};
	AccumulateFrontPresence(pop,Side::Defenders,{FrontPlace::Wall},false);
	CHECK(IsCourtAscentWallTarget(eastWall,true,false) && IsCourtAscentWallTarget(westWall,true,true));
	CHECK(!IsCourtAscentWallTarget(eastWall,false,false));
	CHECK(ReadFrontPresence(highRoof,true,false,false).place==FrontPlace::Transit); // height is not a route witness
	CHECK(!IsCourtAscentWallTarget(highRoof,true,false));
	CHECK(IsCourtAscentWallTarget(removedDeck,true,false) && !IsCourtAscentWallTarget(removedDeck,true,true));
	CHECK(!SelectCourtAttackAscent(courtyard,true,false,pop,{},{}));
	CHECK(!SelectCourtAttackAscent(courtyard,true,false,pop,highRoof,{}));
	CHECK(!SelectCourtAttackAscent(courtyard,true,true,pop,removedDeck,{}));
	CHECK(!SelectCourtAttackAscent(courtyard,false,false,pop,eastWall,{}));
	CHECK(!SelectCourtAttackAscent({0.f,kCourtY+.30f,10.f},true,false,pop,eastWall,{}));
	CHECK(SelectCourtAttackAscent(courtyard,true,false,pop,eastWall,{})==2);
	CHECK(SelectCourtAttackAscent(courtyard,true,true,pop,westWall,{1,0})==1);
	CHECK(SelectCourtAttackAscent({-9.f,kCourtY,10.f},true,true,pop,westWall,{1,1})==1);
	CHECK(SelectCourtAttackAscent({9.f,kCourtY,10.f},true,true,pop,westWall,{1,1})==2);
	CourtAscentQueue queue;
	const Point westCourt{-9.f,kCourtY,10.f};
	const auto primary=PlanCourtAttackAscent(westCourt,true,true,pop,westWall,{1,1},queue);
	CHECK(primary.lane==1 && primary.ascend && primary.line==1);
	for (unsigned i=0;i<22;++i) queue.Observe(primary);
	CHECK(PlanCourtAttackAscent(westCourt,true,true,pop,westWall,{1,1},queue).lane==2);
	const auto central=PlanCourtAttackAscent(westCourt,true,true,pop,westWall,{1,0},queue);
	CHECK(central.lane==1 && central.line==0);
	CHECK(std::fabs(StairRouteX(central.lane,central.line)-StairRouteX(primary.lane,primary.line))>2.f*kPerimeterRouteFootprint);
	CHECK(!PlanCourtAttackAscent(westCourt,false,true,pop,westWall,{1,1},queue).lane);
	CHECK(!PlanCourtAttackAscent(westCourt,true,true,pop,removedDeck,{},queue).lane);
	queue.Observe(DirectedCourtStair(1,false),false);
	CHECK(PlanCourtAttackAscent(westCourt,true,true,pop,westWall,{1,0},queue).line==1);
	queue.Observe(DirectedCourtStair(2,true),false);
	CHECK(queue.ForStair(2)==0); // defender relief is not attack demand

	auto order=DirectedCourtStair(2,true);
	CHECK(!RecallCourtAttackAscent(order,courtyard,true,false));
	CHECK(!RecallCourtAttackAscent(order,courtyard,false,true));
	CHECK(!RecallCourtAttackAscent(order,{0.f,kCourtY+.30f,10.f},true,true));
	CHECK(!RecallCourtAttackAscent(DirectedCourtStair(2,false),courtyard,true,true));
	CHECK(!RecallCourtAttackAscent({},courtyard,true,true));
	CHECK(RecallCourtAttackAscent(order,courtyard,true,true));
	AccumulateFrontPresence(pop,Side::Defenders,{FrontPlace::Court},false);
	CHECK(!SelectCourtAttackAscent(courtyard,true,false,pop,eastWall,{}));
	for (const auto phase:{CourtStairPhase::Traverse,CourtStairPhase::ClearDeck}) {
		order.phase=phase;
		CHECK(!RecallCourtAttackAscent(order,courtyard,true,true)); // commitment survives even on the bottom landing
	}
	pop={};
	AccumulateFrontPresence(pop,Side::Defenders,{FrontPlace::Transit,1},false);
	CHECK(SelectCourtAttackAscent(courtyard,true,true,pop,{},{})==1); // the remaining enemy is on real treads
	AccumulateFrontPresence(pop,Side::Defenders,{FrontPlace::Transit},false);
	CHECK(!SelectCourtAttackAscent(courtyard,true,true,pop,{},{})); // don't infer the destination of a falling unit
	pop={};
	AccumulateFrontPresence(pop,Side::Defenders,{FrontPlace::Wall},false);
	CHECK(SelectCourtAttackAscent(courtyard,true,false,pop,eastWall,{})==2); // fresh ascent after the court clears
}

static void CheckRecallFrontWallDefense() {
	using namespace IsekaiCastleBattle;
	const Point court{0.f,kCourtY,14.f},roof{0.f,kWallWalkY,32.f};
	const Point wallBay{kBreachX,kWallWalkY,kFrontZ};
	for (const bool breach:{false,true}) for (const unsigned wing:{1u,2u}) {
		const Point self{wing==1 ? -20.f : 20.f,kWallWalkY,kFrontZ};
		const Point other{-self.x,kWallWalkY,kFrontZ};
		const auto observed=[&](Point p) { return ReadFrontPresence(p,true,false,breach); };
		const auto standing=observed(self);
		auto order=DirectedCourtStair(wing,false);
		std::array<bool,2> active{};
		const auto watch=[&](Point p,bool grounded,bool mounted) {
			if (const auto side=FrontWallThreatWing(p,ReadFrontPresence(p,grounded,mounted,breach),breach)) active[side-1]=true;
		};
		FrontPopulation front{};
		AccumulateFrontPresence(front,Side::Attackers,observed(court),true);
		AccumulateFrontPresence(front,Side::Defenders,standing,false);
		CHECK(SelectClosingOrders(front,0.f).sendDeckToCourt);
		watch(self,false,false);
		watch(kClimbingRoutes[wing-1].clearExit,true,true);
		watch({self.x,kWallWalkY,51.f},true,false);
		watch(roof,true,false);
		watch({wing==1 ? -31.2f : 31.2f,kWallWalkY,3.f},true,false);
		CHECK(!active[0] && !active[1]);
		CHECK(!RecallWallDefenseDescent(order,self,standing,breach,active));
		watch(other,true,false);
		CHECK(active[2-wing] && !active[wing-1]);
		CHECK(!RecallWallDefenseDescent(order,self,standing,breach,active));
		watch(kClimbingRoutes[wing-1].clearExit,true,false);
		AccumulateFrontPresence(front,Side::Attackers,observed(kClimbingRoutes[wing-1].clearExit),true);
		CHECK(!SelectClosingOrders(front,0.f).sendDeckToCourt);
		CHECK(RecallWallDefenseDescent(order,self,standing,breach,active));
		CHECK(!RecallWallDefenseDescent({},self,standing,breach,active));
		CHECK(!RecallWallDefenseDescent(DirectedCourtStair(wing,true),self,standing,breach,active));
		CHECK(!RecallWallDefenseDescent(order,self,{FrontPlace::Transit},breach,active));
		const Point mouth{StairAxisX(wing),kWallWalkY,kStairDeckMouthZ};
		CHECK(observed(mouth).place==FrontPlace::Wall && !RecallWallDefenseDescent(order,mouth,observed(mouth),breach,active));
		for (const auto committed:{CourtStairPhase::Traverse,CourtStairPhase::ClearDeck}) {
			order.phase=committed;
			CHECK(!RecallWallDefenseDescent(order,self,standing,breach,active));
		}
		CHECK(CanReturnToFrontWallPost(self,{self.x+1.f,kWallWalkY,kFrontZ},breach));
		CHECK(CanReturnToFrontWallPost(self,other,breach)==!breach);
		CHECK(CanReturnToFrontWallPost(self,wallBay,breach)==!breach);
		CHECK((FrontWallThreatWing(wallBay,observed(wallBay),breach)==0)==breach);
	}
}

static void CheckLastDefenderPerimeterChase() {
	constexpr float westX=-31.2f,eastX=31.2f,northZ=40.25f;
	const std::array<Point,9> starts{{{-19.f,kWallWalkY,-1.f},{17.f,kWallWalkY,-1.8f},
		{-5.3f,kWallWalkY,-1.f},{-7.01f,kWallWalkY,-1.f},{westX,kWallWalkY,15.f},
		{eastX,kWallWalkY,15.f},{1.f,kWallWalkY,northZ},{westX,kWallWalkY,northZ},{eastX,kWallWalkY,northZ}}};
	const std::array<Point,5> targets{{{westX,kWallWalkY,20.f},{eastX,kWallWalkY,20.f},
		{0.f,kWallWalkY,northZ},{westX,kWallWalkY,3.f},{eastX,kWallWalkY,39.40f}}};
	const auto supported=[](Point p,bool breached) {
		if (!breached && InsidePlanar(p,kBreachBay)) return true;
		for (const auto& span:kCurtainSolids) if (InsidePlanar(p,span)) return true;
		return false;
	};
	const auto checkSegment=[&](Point a,Point b,bool breached) {
		for (unsigned s=0;s<=96;++s) {
			const auto t=static_cast<float>(s)/96.f;
			const Point at{Blend(a.x,b.x,t),kWallWalkY,Blend(a.z,b.z,t)};
			for (const float x : {-kPerimeterRouteFootprint,0.f,kPerimeterRouteFootprint})
				for (const float z : {-kPerimeterRouteFootprint,0.f,kPerimeterRouteFootprint}) {
					const Point sample{at.x+x,at.y,at.z+z};
					CHECK(supported(sample,breached));
					CHECK(!breached || !InsidePlanar(sample,kBreachBay));
					CHECK(sample.z>=kFrontOuterZ+kFrontParapetDepth);
				}
		}
	};
	for (bool breached : {false,true}) {
		for (auto start:starts) for (const auto target:targets) {
			CHECK(OnSideOrRearCurtain(target));
			unsigned steps=0;
			while (const auto corner=PerimeterChaseCorner(start,target,breached)) {
				CHECK(++steps <= 3);
				checkSegment(start,*corner,breached);
				// The actual stock motor can stop with 14cm of approach left.
				const float dx=corner->x-start.x,dz=corner->z-start.z;
				const float length=std::hypot(dx,dz);
				CHECK(length>.14f);
				start={corner->x-dx*.14f/length,corner->y,corner->z-dz*.14f/length};
			}
			checkSegment(start,target,breached);
		}
	}
	const Point westApproach{-19.f,kWallWalkY,-1.f},eastSide{eastX,kWallWalkY,20.f};
	const auto around=PerimeterChaseCorner(westApproach,eastSide,true);
	CHECK(around && around->x==westX && around->z<kFrontInnerZ);
	CHECK(!PerimeterChaseCorner({kBreachX,kWallWalkY,-1.f},eastSide,true));
	CHECK(!PerimeterChaseCorner({westX,kCourtY,20.f},eastSide,true));
	CHECK(!PerimeterChaseCorner(westApproach,{0.f,kWallWalkY,15.f},true));
	CHECK(!PerimeterChaseCorner(westApproach,{westX,kWallWalkY+.3f,15.f},true));
	CHECK(!PerimeterChaseCorner(westApproach,{19.f,kWallWalkY,-1.f},true));
	CHECK(!OnSideOrRearCurtain({(std::numeric_limits<float>::quiet_NaN)(),kWallWalkY,northZ}));
}

static void CheckPerimeterStairDescent() {
	constexpr float west=-31.2f,east=31.2f,rear=40.25f;
	const std::array<Point,10> starts{{{west,kWallWalkY,1.12f},{east,kWallWalkY,1.12f},
		{west,kWallWalkY,21.f},{east,kWallWalkY,21.f},{west,kWallWalkY,rear},{east,kWallWalkY,rear},
		{-23.f,kWallWalkY,rear},{-10.f,kWallWalkY,rear},{-5.f,kWallWalkY,rear},{12.f,kWallWalkY,rear}}};
	// Old rear-to-front single move went straight across the open courtyard.
	CHECK(StairSurface({starts[7].x,kWallWalkY,(rear+kStairDeckCrossZ)*.5f},false)==kCourtY);
	for (const auto from:starts) for (const bool breach:{false,true}) for (const unsigned requested:{1u,2u})
	for (const bool recovering:{false,true}) {
		Point feet=from;
		const unsigned connected=breach ? StairForDeckX(from.x,true) : requested;
		auto order=DirectedCourtStair(requested,false);
		if (recovering) order.phase=CourtStairPhase::Traverse;
		unsigned leg=0;
		bool sawTreads=false;
		for (;leg<10;++leg) {
			CourtStairRecovery detail{};
			const auto goal=StepCourtStair(order,feet,breach,&detail);
			if (recovering && leg==0) CHECK(detail==CourtStairRecovery::ReenterFromDeck);
			CHECK(order.lane==connected);
			if (!goal) break;
			const auto start=feet;
			const float length=std::hypot(goal->x-start.x,goal->z-start.z);
			CHECK(length>.14f);
			const unsigned samples=static_cast<unsigned>(std::ceil(length/.12f));
			for (unsigned s=1;s<=samples;++s) {
				const auto t=static_cast<float>(s)/samples*(1.f-.14f/length);
				Point step{Blend(start.x,goal->x,t),feet.y,Blend(start.z,goal->z,t)};
				step.y=StairSurface(step,breach);
				CHECK(std::fabs(step.y-feet.y)<=kCourtStairRise+.001f);
				if (step.y>kCourtY+.12f) {
					if (step.y<kWallWalkY-.12f) sawTreads=true;
					for (const float dx:{-kPerimeterRouteFootprint,0.f,kPerimeterRouteFootprint})
						for (const float dz:{-kPerimeterRouteFootprint,0.f,kPerimeterRouteFootprint}) {
							const Point p{step.x+dx,step.y,step.z+dz};
							CHECK(StairSurface(p,breach)>=step.y-kCourtStairRise-.001f);
							CHECK(!breach || !InsidePlanar(p,kBreachBay));
						}
				}
				feet=step;
			}
		}
		CHECK(leg<10 && sawTreads && feet.y==kCourtY);
		CHECK(std::fabs(feet.x-StairRouteX(connected,-1))<=.42f && feet.z>22.4f);
	}
	for (const bool breach:{false,true}) {
		auto off=DirectedCourtStair(1,false);
		off.phase=CourtStairPhase::Traverse;
		CHECK(!OnCourtStairUpperDeck({0.f,kWallWalkY,14.f},breach));
		CHECK(!OnCourtStairUpperDeck({-10.f,kCourtY,rear},breach));
		CHECK(!StepCourtStair(off,{0.f,kWallWalkY,14.f},breach));
	}
}

static void CheckBoundedCounterpush() {
	using IsekaiCastleBattle::BuildRoster;
	using IsekaiCastleBattle::Role;
	using IsekaiCastleBattle::Side;
	CounterpushFacts f{};
	f.front.attackers=16; f.front.outsideAttackers=16;
	f.front.defenders=40; f.front.wallDefenders=12; f.front.courtDefenders=28;
	f.openings[0]={true,4,4,4,3}; f.openings[1]={true,3,4,4,3};
	CounterpushDecision command;
	for (int i=0;i<11;++i) command.Advance(f,.25f,true);
	CHECK(!command.Front());
	command.Advance(f,.25f,true);
	CHECK(command.Front()==CourtFront::WestBreach && !command.Recalling());
	auto crowded=f; crowded.openings[1].outsideThreats=7;
	command.Advance(crowded,.25f,false);
	CHECK(command.Recalling() && command.Front()==CourtFront::WestBreach);
	CHECK(command.GuardFront()==CourtFront::WestBreach);
	command.Advance(f,.25f,false);
	CHECK(command.Recalling()); // no premature second order while men are outside
	command.Advance(f,.25f,true);
	CHECK(!command.Front() && !command.Recalling() && !command.GuardFront());
	for (int i=0;i<20;++i) command.Advance(f,.25f,true);
	CHECK(!command.Front());

	auto shortOfGuard=f; shortOfGuard.openings[0]={true,4,2,2,3}; shortOfGuard.openings[1]={true,3,0,2,3};
	auto shortOfReserve=f; shortOfReserve.openings[0].readyReserves=shortOfReserve.openings[1].readyReserves=2;
	auto behind=f; behind.front.attackers=30; behind.front.outsideAttackers=30;
	auto invading=f; invading.front.outsideAttackers=15; invading.front.wallAttackers=1;
	auto noEnemy=f; noEnemy.openings[0].outsideThreats=noEnemy.openings[1].outsideThreats=0;
	auto shut=f; shut.openings[0].usable=shut.openings[1].usable=false;
	for (auto bad : {shortOfGuard,shortOfReserve,behind,invading,noEnemy,shut}) {
		CounterpushDecision reject;
		for (int i=0;i<30;++i) reject.Advance(bad,.25f,true);
		CHECK(!reject.Front() && !reject.GuardFront());
	}
	// The old allocator spent the nearest reserve on lane 0, leaving
	// nobody for lane 1 and a third sword idle despite a valid file of three.
	const float inf=(std::numeric_limits<float>::infinity)();
	const std::array<std::array<float,3>,3> unequalLanes{{{{1.f,1.f,inf}},{{2.f,inf,inf}},{{3.f,inf,inf}}}};
	const auto matched=MatchCounterpushFile(unequalLanes);
	CHECK(matched[1]==0 && matched[0]>0 && matched[0]<3 && matched[3]>0 && matched[3]<3 && matched[0]!=matched[3]);
	CHECK(std::count(matched.begin(),matched.end(),unequalLanes.size())==3);
	// Small independent oracle: all three-reserve / three-lane availability
	// matrices, including missing lanes and multiple equally near reserves.
	for (unsigned edges=0;edges<(1u<<9);++edges) {
		std::array<std::array<float,3>,3> candidates{};
		for (unsigned actor=0;actor<3;++actor) for (unsigned lane=0;lane<3;++lane)
			candidates[actor][lane]=(edges&(1u<<(3*actor+lane))) ? 1.f : inf;
		const auto file=MatchCounterpushFile(candidates);
		std::array<bool,3> seen{};
		for (std::size_t rank=0;rank<file.size();++rank) if (file[rank]<3) {
			CHECK(!seen[file[rank]] && std::isfinite(candidates[file[rank]][rank%3]));
			seen[file[rank]]=true;
		}
		int best=0;
		for (unsigned a=0;a<4;++a) for (unsigned b=0;b<4;++b) for (unsigned c=0;c<4;++c) {
			if ((a<3 && !std::isfinite(candidates[0][a])) || (b<3 && !std::isfinite(candidates[1][b])) ||
				(c<3 && !std::isfinite(candidates[2][c])) || (a==b && b==c && c<3)) continue;
			best=(std::max)(best,int(a<3)+int(b<3)+int(c<3));
		}
		CHECK(std::count(seen.begin(),seen.end(),true)==best);
	}
	auto starvedBreach=f;
	starvedBreach.openings[1].readyReserves=2;
	CounterpushDecision usableGate;
	for (int i=0;i<11;++i) usableGate.Advance(starvedBreach,.25f,true);
	CHECK(usableGate.GuardFront()==CourtFront::Gate && !usableGate.Front());
	usableGate.Advance(starvedBreach,.25f,true);
	CHECK(usableGate.Front()==CourtFront::Gate);

	CounterpushDecision losesReserveBeforeLaunch;
	for (int i=0;i<11;++i) losesReserveBeforeLaunch.Advance(f,.25f,true);
	losesReserveBeforeLaunch.Advance(starvedBreach,.25f,true);
	CHECK(!losesReserveBeforeLaunch.Front() && losesReserveBeforeLaunch.GuardFront()==CourtFront::Gate);
	for (int i=0;i<10;++i) losesReserveBeforeLaunch.Advance(starvedBreach,.25f,true);
	CHECK(!losesReserveBeforeLaunch.Front());
	losesReserveBeforeLaunch.Advance(starvedBreach,.25f,true);
	CHECK(losesReserveBeforeLaunch.Front()==CourtFront::Gate);

	for (const auto front : {CourtFront::Gate,CourtFront::WestBreach}) {
		const auto wing=static_cast<unsigned>(front);
		// Interior presence and a completed recall have different thresholds.
		// A returning file still owns its opening until the signed exit leg.
		const Point innerLeg{CourtFrontX(front),kCourtY,GroundEntryExitZ(front)-kGateLaneEntrySlack-.015f};
		CHECK(OnCourtyardResponseFloor(innerLeg,true) && !CounterpushReturnedToCourt(innerLeg,true));
		const Point court{CourtFrontX(front),kCourtY,GroundEntryExitZ(front)};
		CHECK(CounterpushReturnedToCourt(court,true));
		CHECK(!CounterpushReturnedToCourt(court,false));
		CHECK(!CounterpushReturnedToCourt({court.x,kWallWalkY,court.z},true));
		const Point throat{court.x,kCourtY,kFrontOuterZ+.08f}, out{court.x+.02f,kCourtY,kFrontOuterZ-.03f};
		CHECK(ObservedCounterpushExit(throat,out,front));
		CHECK(!ObservedCounterpushExit(out,throat,front));
		CHECK(!ObservedCounterpushExit({throat.x,kWallWalkY,throat.z},out,front));
		CHECK(!ObservedCounterpushExit({throat.x,kCourtY,throat.z+1.4f},out,front));
		CHECK(!ObservedCounterpushExit(throat,out,front==CourtFront::Gate ? CourtFront::WestBreach : CourtFront::Gate));
		CHECK(!ObservedCounterpushExit({throat.x+3.4f,kCourtY,throat.z},{out.x+3.4f,kCourtY,out.z},front));
		const Point beyondPressure{CourtFrontX(front),kCourtY,kCounterpushOuterZ+.25f};
		CHECK(CounterpushThreat(beyondPressure,front) && !PressureAtCourtFront(beyondPressure,front,true));
		auto openOpportunity=f;
		openOpportunity.openings={};
		openOpportunity.openings[wing]={true,2,0,3,3};
		CounterpushDecision rally;
		for (int i=0;i<24;++i) rally.Advance(openOpportunity,.25f,true);
		CHECK(!rally.Front() && rally.GuardFront()==front);
		openOpportunity.openings[wing].postedGuards=3;
		for (int i=0;i<11;++i) rally.Advance(openOpportunity,.25f,true);
		CHECK(!rally.Front()); // preparation seconds must not count toward three staffed seconds
		openOpportunity.openings[wing].postedGuards=2;
		rally.Advance(openOpportunity,.25f,true);
		CHECK(!rally.Front() && rally.GuardFront()==front);
		openOpportunity.openings[wing].postedGuards=3;
		for (int i=0;i<11;++i) rally.Advance(openOpportunity,.25f,true);
		CHECK(!rally.Front()); // losing even one stillness gate resets the window
		rally.Advance(openOpportunity,.25f,true);
		CHECK(rally.Front()==front && rally.GuardFront()==front);
		CounterpushDecision canceled;
		openOpportunity.openings[wing].postedGuards=0;
		canceled.Advance(openOpportunity,.25f,true);
		CHECK(canceled.GuardFront()==front);
		openOpportunity.front.outsideAttackers-=1;
		openOpportunity.front.courtAttackers=1;
		canceled.Advance(openOpportunity,.25f,true);
		CHECK(!canceled.GuardFront() && !canceled.Front());

		LadderApronRoute::Obstacles boxes{};
		LadderApronRoute apron(boxes);
		for (const auto playerSide:{Side::Attackers,Side::Defenders}) {
			const auto roster=BuildRoster(playerSide);
			std::size_t reserves=0;
			for (const auto& slot:roster) {
				const auto feet=SpawnFeet(slot);
				const auto lanes=CounterpushLanes(front);
				const bool starter=std::any_of(lanes.begin(),lanes.end(),[&](auto lane) {
					return CounterpushReserveCanRally(slot,feet,lane,true) &&
						PlanCounterpushStep(feet,lane,true,boxes,apron).has_value();
				});
				if (starter) {
					CHECK(!slot.player && !CourtReserveDuty(slot) && slot.role==Role::Reserve);
					++reserves;
				}
			}
			CHECK(reserves>=3); // the actual authored roster can use either front
		}
		for (const auto lane:CounterpushLanes(front)) {
			const Point start{lane.x+.50f,kCourtY,GroundEntryExitZ(front)+3.f};
			const auto door=PlanCounterpushStep(start,lane,true,boxes,apron);
			CHECK(door && door->z==GroundEntryExitZ(front) && door->x==lane.x);
			if (!door) continue;
			const auto align=PlanCounterpushStep(*door,lane,true,boxes,apron);
			CHECK(align && align->z==kGuardReentryAlignZ && align->x==lane.x);
			if (!align) continue;
			const auto bound=PlanCounterpushStep(*align,lane,true,boxes,apron,
				Point{CourtFrontX(front),kCourtY,kCounterpushOuterZ-50.f});
			CHECK(bound && bound->z==kCounterpushOuterZ && bound->x==lane.x);
			const Point flank{CourtFrontX(front)+3.1f,kCourtY,kCounterpushOuterZ+1.f};
			const auto follow=PlanCounterpushStep(*align,lane,true,boxes,apron,flank);
			CHECK(follow && follow->z==flank.z && follow->x>flank.x-1.06f &&
				std::fabs(follow->x-CourtFrontX(front))<=kCounterpushFrontHalfWidth);
			for (float z=kCounterpushOuterZ;z<=door->z;z+=.25f)
				CHECK(std::fabs(SampleTerrainTriangle(lane.x,z)-kCourtY)<.35f);
			CHECK(!PlanCounterpushStep(*door,lane,false,boxes,apron));
			const auto back=PlanGuardReentry(*align,true,front==CourtFront::Gate,front==CourtFront::WestBreach,boxes,apron);
			CHECK(back && back->front==front && back->goal.z>align->z);
			auto blocked=boxes;
			blocked[0]=Bounds{{lane.x-.30f,kCourtY,kFrontOuterZ-.25f},{lane.x+.30f,kCourtY+1.f,kFrontOuterZ+.25f}};
			CHECK(!PlanCounterpushStep(*door,lane,true,blocked,apron));
		}
		const auto lanes=CounterpushLanes(front);
		const auto preferred=lanes.back();
		const Point drifted{lanes.front().x,kCourtY,kGuardReentryAlignZ-2.f};
		const auto generic=PlanGuardReentry(drifted,true,true,true,boxes,apron);
		const auto recalled=PlanGuardReentry(drifted,true,true,true,boxes,apron,preferred);
		CHECK(generic && generic->goal.x==lanes.front().x);
		CHECK(recalled && recalled->front==front && recalled->goal.x==preferred.x);
		const auto closeOriginal=PlanGuardReentry(drifted,true,front!=CourtFront::Gate,
			front!=CourtFront::WestBreach,boxes,apron,preferred);
		CHECK(closeOriginal && closeOriginal->front!=front);
		auto obstructed=boxes;
		obstructed[0]=Bounds{{preferred.x-.12f,kCourtY,kFrontOuterZ-.10f},
			{preferred.x+.12f,kCourtY+1.f,kFrontOuterZ+.10f}};
		LadderApronRoute obstructedApron(obstructed);
		const auto safeFallback=PlanGuardReentry(drifted,true,true,true,obstructed,obstructedApron,preferred);
		CHECK(safeFallback && safeFallback->front==front && safeFallback->goal.x==lanes.front().x);
		const auto other=CounterpushLanes(front==CourtFront::Gate ? CourtFront::WestBreach : CourtFront::Gate)[1];
		const Point underway{other.x,kCourtY,kFrontOuterZ+.20f};
		const auto keepThroat=PlanGuardReentry(underway,true,true,true,boxes,apron,preferred);
		CHECK(keepThroat && keepThroat->front==other.front && keepThroat->goal.x==underway.x &&
			keepThroat->goal.z==GroundEntryExitZ(other.front));
		// A peer can shift a soldier between two verified staging lanes. Once
		// in the opening, the physical passage matters, not distance to a rank.
		const Point between{(lanes[0].x+lanes[1].x)*.5f,kCourtY,kFrontOuterZ+.20f};
		const auto finishCrossing=PlanGuardReentry(between,true,true,true,boxes,apron,preferred);
		CHECK(finishCrossing && finishCrossing->front==front && finishCrossing->goal.x==between.x &&
			finishCrossing->goal.z==GroundEntryExitZ(front));
		const auto continueSortie=PlanCounterpushStep(between,lanes[0],true,boxes,apron);
		CHECK(continueSortie && continueSortie->x==between.x && continueSortie->z==kGuardReentryAlignZ);
		const Point halfOut{between.x,kCourtY,kFrontOuterZ-.12f};
		const auto finishSortie=PlanCounterpushStep(halfOut,lanes[0],true,boxes,apron);
		CHECK(finishSortie && finishSortie->x==between.x && finishSortie->z==kGuardReentryAlignZ);
		const Point nearJamb{CourtFrontX(front)+CourtOpeningHalf(front)-LadderApronRoute::Clearance+.01f,
			between.y,between.z};
		CHECK(!PlanGuardReentry(nearJamb,true,true,true,boxes,apron,preferred));
		CHECK(!PlanCounterpushStep(nearJamb,lanes[0],true,boxes,apron));
		auto throatBlocked=boxes;
		throatBlocked[0]=Bounds{{between.x-.03f,kCourtY,between.z+.80f},{between.x+.03f,kCourtY+1.f,between.z+1.f}};
		LadderApronRoute blockedThroat(throatBlocked);
		CHECK(!PlanGuardReentry(between,true,true,true,throatBlocked,blockedThroat,preferred));
		CHECK(!PlanGuardReentry(between,true,front!=CourtFront::Gate,front!=CourtFront::WestBreach,boxes,apron,preferred));
		CHECK(!PlanGuardReentry(drifted,false,true,true,boxes,apron,preferred));
		CHECK(!PlanGuardReentry(drifted,true,false,false,boxes,apron,preferred));
		const Point outside{preferred.x,kCourtY,kFrontOuterZ-.10f};
		const Point inside{preferred.x,kCourtY,kFrontOuterZ+.10f};
		CHECK(ObservedCounterpushReentry(outside,inside)==front);
		CHECK(!ObservedCounterpushReentry(inside,outside));
		CHECK(!ObservedCounterpushReentry(outside,{inside.x,kWallWalkY,inside.z}));
		CHECK(!ObservedCounterpushReentry(outside,{inside.x,kCourtY,inside.z+1.1f}));
		CHECK(!ObservedCounterpushReentry({kCurtainX,kCourtY,outside.z},{kCurtainX,kCourtY,inside.z}));
		const auto limit=CounterpushMeleeLimit(front);
		CHECK(!limit.Allows(kCourtY,kWorldOriginX+CourtFrontX(front),kWorldOriginZ+kCounterpushOuterZ-1.f));
		CHECK(!CounterpushThreat({CourtFrontX(front),kWallWalkY,kFrontOuterZ-1.f},front));
	}
	std::cout << "Cloudbreak reserve sortie: verified lanes, bounded targets, contested recall and garrison retention.\n";
}

static void CheckDisplacedGuardReentry() {
	constexpr float pad=LadderApronRoute::Clearance;
	const LadderApronRoute::Obstacles works{{std::nullopt,std::nullopt,kGateArc.Footprint(),kGateRam.Footprint()}};
	LadderApronRoute apron(works);
	const Point belowWall{-19.f,kCourtY,kFrontOuterZ-.12f};
	CHECK(OnGuardRecoveryFrontage(belowWall));
	CHECK(!PlanGuardReentry(belowWall,true,false,false,works,apron));
	CHECK(!PlanGuardReentry(belowWall,false,true,true,works,apron));
	CHECK(!PlanGuardReentry({belowWall.x,kWallWalkY,belowWall.z},true,true,true,works,apron));
	CHECK(!PlanGuardReentry({0.f,kCourtY,9.f},true,true,true,works,apron));
	CHECK(!PlanGuardReentry({0.f,kCourtY,-26.f},true,true,true,works,apron));
	CHECK(!PlanGuardReentry({-35.f,kCourtY,-7.f},true,true,true,works,apron));
	CHECK(!PlanGuardReentry({(std::numeric_limits<float>::quiet_NaN)(),kCourtY,-4.f},true,true,true,works,apron));
	const auto retreat=PlanGuardReentry(belowWall,true,true,true,works,apron);
	CHECK(retreat && retreat->goal.x==belowWall.x && retreat->goal.z==kGuardReentryAlignZ);

	const Point inGate{kGateApproachLanes[1],kCourtY,kFrontOuterZ+.30f};
	const Point inBreach{BreachLaneX(1),kCourtY,kFrontOuterZ+.30f};
	const auto fromGate=PlanGuardReentry(inGate,true,true,true,works,apron);
	const auto fromBreach=PlanGuardReentry(inBreach,true,true,true,works,apron);
	CHECK(fromGate && fromGate->front==CourtFront::Gate && fromGate->goal.x==inGate.x && fromGate->goal.z==kGateCourtExitZ);
	CHECK(fromBreach && fromBreach->front==CourtFront::WestBreach && fromBreach->goal.x==inBreach.x && fromBreach->goal.z==kBreachInsideExitZ);
	CHECK(!PlanGuardReentry(inGate,true,false,true,works,apron));
	CHECK(!PlanGuardReentry(inBreach,true,true,false,works,apron));

	for (const float x : {-19.f,-12.f,-6.f,0.f,10.f,19.f}) {
		for (const float z : {-15.5f,-9.f,-5.2f,kFrontOuterZ-.12f}) for (const auto openings : {1,2,3}) {
			auto feet=Point{x,kCourtY,z};
			unsigned steps=0;
			while (!InsideCourtGuardLine(feet)) {
				CHECK(++steps<=8);
				const auto step=PlanGuardReentry(feet,true,(openings&1)!=0,(openings&2)!=0,works,apron);
				CHECK(step);
				CHECK((openings & (step->front==CourtFront::Gate ? 1 : 2))!=0);
				const Point goal=step->goal;
				for (const auto& box:works) if (box) CHECK(!GatePathHits(feet,goal,*box,pad));
				if (goal.z>=kCourtGuardFront) {
					CHECK(goal.x==feet.x);
					CHECK(std::fabs(goal.x-CourtFrontX(step->front))+pad < CourtOpeningHalf(step->front));
				} else CHECK(goal.z<kFrontOuterZ-pad);
				const float dx=goal.x-feet.x,dz=goal.z-feet.z;
				const float length=std::hypot(dx,dz);
				CHECK(length>.14f);
				feet={goal.x-dx*.14f/length,goal.y,goal.z-dz*.14f/length};
			}
		}
	}

	auto blocked=works;
	blocked[0]=Bounds{{-3.2f,kCourtY,-3.9f},{.55f,kCourtY+2.f,-3.3f}};
	LadderApronRoute blockedApron(blocked);
	const Point blockedStart{-1.0f,kCourtY,-9.f};
	CHECK(!PlanGuardReentry(blockedStart,true,true,false,blocked,blockedApron));
	const auto canDivert=PlanGuardReentry(blockedStart,true,true,true,blocked,blockedApron);
	CHECK(canDivert && canDivert->front==CourtFront::WestBreach);
}

static void CheckApronGraphAcrossFixedSteps() {
	const auto carriage=[](unsigned lane,float z) {
		const float x=kClimbingRoutes[lane].foot.x;
		const Point feet{x,SampleTerrainTriangle(x,z),z};
		return KeepLadderCrewLanes(WorkFootprint(feet,{0,kLadderCarryHalfY,kLadderCarryCenterZ},
			{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ}),feet);
	};
	const auto raised=[](unsigned lane) {
		const auto feet=kClimbingRoutes[lane].foot;
		return WorkFootprint(feet,{lane ? 1.42f : -1.42f,.58f,-.12f},{.17f,.58f,.51f});
	};
	LadderApronRoute cached;
	const Point blockedFrom{4.20f,kCourtY,-32.f}, blockedGoal{4.20f,kCourtY,-18.f};
	const auto emptyPath=cached.Next(blockedFrom,blockedGoal);
	CHECK(emptyPath && emptyPath->z==blockedGoal.z && !cached.HasPreparedGraph());
	unsigned oldBuilds=0, newBuilds=0, paths=0;
	for (unsigned step=0;step<150;++step) {
		const float westZ=step<48 ? kLadderStagingZ : step<78 ? kLadderStagingZ+.44f*static_cast<float>(step-47) : kClimbingRoutes[0].foot.z;
		LadderApronRoute::Obstacles boxes{step<78 ? carriage(0,westZ) : raised(0),
			carriage(1,kLadderStagingZ),kGateArc.Footprint(),kGateRam.Footprint()};
		if (step>=110) boxes[0].reset();  // destroyed support brace
		if (step==127) boxes[1]->upper.y=(std::numeric_limits<float>::quiet_NaN)();
		const bool changed=cached.UpdateObstacles(boxes);
		CHECK(changed==(step==0 || (step>=48 && step<=78) || step==110 || step==127 || step==128));
		if (changed) CHECK(!cached.HasPreparedGraph());
		const bool wasPrepared=cached.HasPreparedGraph();
		LadderApronRoute oldStyle(boxes); // one graph per step before this change
		const auto compare=[&](Point from,Point goal) {
			const auto before=oldStyle.Next(from,goal);
			const auto after=cached.Next(from,goal);
			CHECK(before.has_value()==after.has_value());
			if (before) CHECK(before->x==after->x && before->z==after->z && before->y==after->y);
			++paths;
			return after;
		};
		const auto around=compare(blockedFrom,blockedGoal);
		if (step==127) CHECK(!around && !cached.HasPreparedGraph());
		else CHECK(around && around->x!=blockedGoal.x && cached.HasPreparedGraph());
		for (float x : {-26.f,-19.f,-13.f,0.f,7.f,14.f,19.f,26.f}) for (float z : {-36.f,-27.f,-22.f,-13.f}) {
			const Point from{x,2.4f,z}, goal{x*.65f,2.4f,-6.f};
			compare(from,goal);
			compare(goal,from);
		}
		if (oldStyle.HasPreparedGraph()) ++oldBuilds;
		if (!wasPrepared && cached.HasPreparedGraph()) ++newBuilds;
	}
	CHECK(oldBuilds==149 && newBuilds==34 && paths==9750);
	cached={}; // actual visit reset has no old topology or obstacle state
	const auto afterReset=cached.Next(blockedFrom,blockedGoal);
	CHECK(afterReset && afterReset->x==blockedGoal.x && afterReset->z==blockedGoal.z && !cached.HasPreparedGraph());
	std::cout << "Cloudbreak apron graph: " << oldBuilds << " -> " << newBuilds << " builds, " << paths
		<< " equivalent offline route queries.\n";
}

static void CheckApronDetourSuffixRevalidation() {
	constexpr float pad=LadderApronRoute::Clearance;
	const auto sameXZ=[](Point a,Point b) { return a.x==b.x && a.z==b.z; };
	const Point feet{4.20f,kCourtY,-32.f}, goal{4.20f,kCourtY,-18.f};
	LadderApronRoute::Obstacles fixed{std::nullopt,std::nullopt,kGateArc.Footprint(),kGateRam.Footprint()};
	LadderApronRoute current(fixed);
	LadderApronIntent intent;
	const auto first=intent.Step(current,feet,goal);
	CHECK(first && !sameXZ(*first,goal));
	CHECK(first->z<kGateArc.Footprint().lower.z);
	CHECK(GatePathHits(feet,goal,kGateArc.Footprint(),pad));
	// Prove the stable plan can advance after its first corner, not only
	// return the very same point forever on an unchanged map.
	const auto second=intent.Step(current,*first,goal);
	CHECK(second && !sameXZ(*second,*first) && second->z>first->z);
	intent={};
	const auto again=intent.Step(current,feet,goal);
	CHECK(again && sameXZ(*again,*first));
	const auto withPrior=intent;
	const auto expect=[&](Point from,Point next,const LadderApronRoute::Obstacles& blocks) {
		for (const auto& box:blocks) if (box) CHECK(!GatePathHits(from,next,*box,pad));
	};
	const Point advanced{Blend(feet.x,first->x,.38f),feet.y,Blend(feet.z,first->z,.38f)};
	auto unrelated=fixed;
	unrelated[0]=Bounds{{-20.f,kCourtY,-17.f},{-18.f,kCourtY+1.f,-11.f}};
	CHECK(current.UpdateObstacles(unrelated) && !current.HasPreparedGraph());
	const auto retained=intent.Step(current,advanced,goal);
	CHECK(retained && sameXZ(*first,*retained) && !current.HasPreparedGraph());

	auto moved=fixed;
	// Counterexample: the new obstruction is beyond the corner, not on the
	// leg the legacy planner would have checked. The alternative flank is open.
	moved[0]=Bounds{{first->x-.45f,kCourtY,-25.65f},{first->x+.45f,kCourtY+1.f,-24.40f}};
	CHECK(!GatePathHits(advanced,*first,*moved[0],pad));
	CHECK(GatePathHits(*first,*second,*moved[0],pad));
	CHECK(current.UpdateObstacles(moved));
	const auto next=intent.Step(current,advanced,goal);
	CHECK(next && !sameXZ(*next,*first) && current.HasPreparedGraph());
	LadderApronRoute fresh(moved);
	const auto freshChoice=fresh.Next(advanced,goal);
	CHECK(freshChoice && sameXZ(*freshChoice,*next));
	auto at=advanced;
	for (unsigned n=0;;++n) {
		CHECK(n<8);
		const auto leg=intent.Step(current,at,goal);
		CHECK(leg);
		expect(at,*leg,moved);
		at=*leg;
		if (sameXZ(at,goal)) break;
	}

	// A closed cross-field cut is not a licence to walk toward a dead end.
	auto cut=fixed;
	cut[0]=Bounds{{-kFieldHalfSpan,kCourtY,-21.f},{kFieldHalfSpan,kCourtY+1.f,-20.f}};
	CHECK(!GatePathHits(feet,*first,*cut[0],pad));
	CHECK(current.UpdateObstacles(cut));
	intent=withPrior;
	CHECK(!intent.Step(current,feet,goal));
	CHECK(current.UpdateObstacles(fixed));
	intent=withPrior;
	const Point newGoal{11.f,kCourtY,-19.f};
	const auto changed=intent.Step(current,feet,newGoal);
	const auto newCold=current.Next(feet,newGoal);
	CHECK(changed && newCold && sameXZ(*changed,*newCold));
	CHECK(current.UpdateObstacles({}));
	const auto cleared=intent.Step(current,feet,goal);
	CHECK(cleared && sameXZ(*cleared,goal) && !current.HasPreparedGraph());
	CHECK(!intent.Step(current,feet,{goal.x,(std::numeric_limits<float>::quiet_NaN)(),goal.z}));
	intent={};
	const auto restarted=intent.Step(current,feet,goal);
	CHECK(restarted && sameXZ(*restarted,goal));
	std::cout << "Cloudbreak apron detour suffix: changed, retained, and fully blocked offline cases passed.\n";
}

static void CheckApronCornerHandoffFromActualFeet() {
	constexpr float pad=LadderApronRoute::Clearance;
	const auto sameXZ=[](Point a,Point b) { return a.x==b.x && a.z==b.z; };
	const Point start{4.20f,kCourtY,-32.f}, goal{4.20f,kCourtY,-18.f};
	const auto arc=kGateArc.Footprint();
	LadderApronRoute::Obstacles boxes{std::nullopt,std::nullopt,arc,kGateRam.Footprint()};
	LadderApronRoute apron(boxes), cold(boxes);
	LadderApronIntent intent;
	const auto first=intent.Step(apron,start,goal);
	CHECK(first && !sameXZ(*first,goal));
	const auto second=cold.Next(*first,goal);
	CHECK(second && !sameXZ(*second,goal));
	const float fraction=.16f/std::hypot(start.x-first->x,start.z-first->z);
	const Point near{Blend(first->x,start.x,fraction),kCourtY,Blend(first->z,start.z,fraction)};
	CHECK(GatePathHits(near,goal,arc,pad) && !GatePathHits(near,*second,arc,pad));

	// A different wing changed, leaving the exact successor reachable. The
	// prior implementation discards the plan and rebuilds at this sample.
	boxes[1]=Bounds{{17.f,kCourtY,-17.f},{20.f,kCourtY+1.f,-11.f}};
	CHECK(apron.UpdateObstacles(boxes) && !apron.HasPreparedGraph());
	const auto handed=intent.Step(apron,near,goal);
	CHECK(handed && sameXZ(*handed,*second) && !apron.HasPreparedGraph());

	const Point nudgedBack{first->x,kCourtY,first->z-.24f};
	const auto afterNudge=intent.Step(apron,nudgedBack,goal);
	CHECK(afterNudge && sameXZ(*afterNudge,*second) && !apron.HasPreparedGraph());

	const Point past{first->x,kCourtY,first->z+1.f};
	boxes[0]=Bounds{{first->x-.13f,kCourtY,first->z-.17f},{first->x+.13f,kCourtY+1.f,first->z+.17f}};
	CHECK(apron.UpdateObstacles(boxes));
	CHECK(GatePathHits(past,*first,*boxes[0],pad) && !GatePathHits(past,*second,*boxes[0],pad));
	const auto afterBoxBehind=intent.Step(apron,past,goal);
	CHECK(afterBoxBehind && sameXZ(*afterBoxBehind,*second) && !apron.HasPreparedGraph());

	boxes[0]=Bounds{{first->x-.45f,kCourtY,-25.65f},{first->x+.45f,kCourtY+1.f,-24.40f}};
	CHECK(GatePathHits(near,*second,*boxes[0],pad));
	CHECK(apron.UpdateObstacles(boxes));
	LadderApronRoute forBlocked(boxes);
	const auto expected=forBlocked.Next(near,goal);
	const auto blocked=intent.Step(apron,near,goal);
	CHECK(expected && blocked && sameXZ(*blocked,*expected) && !sameXZ(*blocked,*second) && apron.HasPreparedGraph());
	CHECK(!GatePathHits(near,*blocked,*boxes[0],pad));
	std::cout << "Cloudbreak apron corner handoff: reachable successor retained; blocked successor replanned.\n";
}

static void CheckReachableLadderQueueHeads() {
	using Turns=LadderApproachTurns<3>;
	const auto lower=kClimbingRoutes[0].foot;
	const Point west{lower.x-.55f,lower.y,lower.z-kLadderLowerLandingSetback};
	const Point east{lower.x+.55f,lower.y,west.z};
	const Point nearer{west.x,west.y,west.z-3.f};
	const Point farther{west.x-4.15f,west.y,west.z};
	const Point other{east.x+2.f,east.y,east.z};
	const std::array<Point,3> candidates{nearer,farther,other};
	const std::array one{true,false}, both{true,true};
	const std::array<std::optional<Point>,2> oneGoal{west,std::nullopt}, rightGoal{std::nullopt,east}, pair{west,east};
	LadderApronRoute::Obstacles live{};
	LadderApronRoute route;
	Turns heads;
	const auto select=[&](const auto& goals,const auto& ready,bool includeOther=false) {
		route.WithApproachCosts(goals,[&](auto costAt) {
			heads.Fill(ready,[&](std::size_t i)->std::optional<std::array<float,2>> {
				if (i==2 && !includeOther) return {};
				return costAt(candidates[i]);
			});
		});
	};
	const auto flatScore=[&](Point a) {
		const float x=a.x-west.x,z=a.z-west.z;
		return x*x+z*z;
	};
	LadderHeadPlanner old(one);
	old.Consider(0,{flatScore(nearer),0.f});
	old.Consider(1,{flatScore(farther),0.f});
	CHECK(old.Assign()[0]==0);
	select(oneGoal,one);
	CHECK(heads.Head(0)==0 && heads.Head(1)==Turns::None && !route.HasPreparedGraph());

	// The closer soldier has a path, but a much longer one than its peer.
	live[0]=Bounds{{-22.30f,kCourtY,-9.55f},{-16.60f,kCourtY+1.f,-8.55f}};
	CHECK(route.UpdateObstacles(live));
	route.WithApproachCosts(oneGoal,[&](auto costAt) {
		const auto a=costAt(nearer), b=costAt(farther);
		CHECK(std::isfinite(a[0]) && a[0]>b[0] && b[0]==flatScore(farther));
		CHECK(!std::isfinite(a[1]) && !std::isfinite(b[1]));
	});
	CHECK(route.HasPreparedGraph() && route.Next(nearer,west));
	CHECK(route.GoalFieldBuildCount()==1); // assignment and walking use the same reverse field
	const auto samePoint=[](const std::optional<Point>& a,const std::optional<Point>& b) {
		return a.has_value()==b.has_value() && (!a || (a->x==b->x && a->y==b->y && a->z==b->z));
	};
	const auto verifyWithFreshSearch=[&](Point goal,LadderApronRoute::RoutePlan& plan) {
		const std::array<std::optional<Point>,2> targets{goal,std::nullopt};
		using FreshRoute=CastlePlanarRoute<LadderApronDomain,std::tuple_size<LadderApronRoute::Obstacles>::value>;
		FreshRoute fresh(live);
		std::array<float,2> expected{};
		fresh.WithApproachCosts(targets,[&](auto score) { expected=score(nearer); });
		route.WithApproachCosts(targets,[&](auto score) { CHECK(score(nearer)==expected); });
		FreshRoute::RoutePlan freshPlan;
		const auto first=route.Next(nearer,goal,&plan);
		const auto reference=fresh.Next(nearer,goal,&freshPlan);
		CHECK(samePoint(first,reference));
		if (first && reference) CHECK(samePoint(route.Next(*first,goal,&plan),fresh.Next(*reference,goal,&freshPlan)));
	};
	for (unsigned repeat=0;repeat<120;++repeat) {
		CHECK(!route.UpdateObstacles(live));
		LadderApronRoute::RoutePlan plan;
		verifyWithFreshSearch(west,plan);
	}
	CHECK(route.GoalFieldBuildCount()==1);
	CHECK(route.GoalFieldReuseCount()>=240);
	for (unsigned column=0;column<12;++column) {
		LadderApronRoute::RoutePlan plan;
		const auto offset=.04f*static_cast<float>(column+1u);
		verifyWithFreshSearch({west.x+offset,west.y,west.z},plan);
	}
	CHECK(route.GoalFieldBuildCount()==13);
	{
		LadderApronRoute::RoutePlan plan;
		verifyWithFreshSearch(west,plan);
		CHECK(route.GoalFieldBuildCount()==14); // bounded eviction keeps exact results
		live[0]->lower.z+=.12f; // same goal, actual cart hull moved
		CHECK(route.UpdateObstacles(live));
		plan={};
		verifyWithFreshSearch(west,plan);
		CHECK(route.GoalFieldBuildCount()==15);
		live[0]->lower.z-=.12f;
		CHECK(route.UpdateObstacles(live));
	}
	heads={}; select(oneGoal,one);
	CHECK(heads.Head(0)==1 && heads.Head(1)==Turns::None);

	// No wait for a timeout when the closer soldier has no route at all.
	CHECK(route.UpdateObstacles({}));
	heads={}; select(oneGoal,one);
	CHECK(heads.Head(0)==0); // initial head already walking on the original clear route
	live[0]->lower.x=-kFieldHalfSpan;
	live[0]->upper.x=kFieldHalfSpan;
	CHECK(route.UpdateObstacles(live) && !route.Next(nearer,west));
	route.WithApproachCosts(pair,[&](auto costAt) {
		const auto blocked=costAt(nearer);
		CHECK(!std::isfinite(blocked[0]) && !std::isfinite(blocked[1]));
	});
	const auto stillGrounded=[&](std::size_t i) -> std::optional<Point> { return candidates[i]; };
	CHECK(!heads.Advance(1.f/60.f,one,stillGrounded) && heads.Head(0)==0); // progress timeout alone doesn't release this frame
	CHECK(heads.ReleaseUnreachable(0,0) && heads.Head(0)==Turns::None);
	select(oneGoal,one);
	CHECK(heads.Head(0)==1 && heads.UnreachableHandoffs()==1 && heads.StalledHandoffs()==0);
	heads={};
	route.WithApproachCosts(pair,[&](auto costAt) {
		heads.Fill(both,[&](std::size_t i)->std::optional<std::array<float,2>> {
			return i==0 ? std::optional<std::array<float,2>>{costAt(nearer)} : std::nullopt;
		});
	});
	CHECK(heads.Head(0)==Turns::None && heads.Head(1)==Turns::None); // everyone in this subset is cut off
	heads={}; select(pair,both,true);
	CHECK(heads.Head(0)==1 && heads.Head(1)==2 && heads.StalledHandoffs()==0);

	// An occupied or physically boxed mouth cannot consume the other slot.
	live[0]=Bounds{{west.x-.10f,kCourtY,west.z-.10f},{west.x+.10f,kCourtY+1.f,west.z+.10f}};
	CHECK(route.UpdateObstacles(live));
	heads={}; select(pair,both,true);
	CHECK(heads.Head(0)==Turns::None && heads.Head(1)==2);
	heads={}; select(rightGoal,std::array{false,true},true);
	CHECK(heads.Head(0)==Turns::None && heads.Head(1)==2);
	CHECK(route.UpdateObstacles({}));
	heads={}; select(oneGoal,one);
	CHECK(heads.Head(0)==0 && heads.Head(1)==Turns::None);
	std::cout << "Cloudbreak ladder walking heads: reachable detours ranked; newly sealed routes release the head.\n";
}

static float FirstOnSweep(Point from,Point to,Bounds body) {
	float entry=0.f, exit=1.f;
	const auto clip = [&](float start,float end,float low,float high) {
		const float direction=end-start;
		if (direction==0.f) return start>=low && start<=high;
		const float a=(low-start)/direction,b=(high-start)/direction;
		entry=(std::max)(entry,(std::min)(a,b));
		exit=(std::min)(exit,(std::max)(a,b));
		return entry<=exit;
	};
	return clip(from.x,to.x,body.lower.x,body.upper.x) && clip(from.y,to.y,body.lower.y,body.upper.y) &&
		clip(from.z,to.z,body.lower.z,body.upper.z) ? entry : 2.f;
}

static void CheckSiegeFlightVisibility() {
	const auto plus=[](Point a,Point b){return Point{a.x+b.x,a.y+b.y,a.z+b.z};};
	const auto diff=[](Point a,Point b){return Point{a.x-b.x,a.y-b.y,a.z-b.z};};
	constexpr std::uint64_t arcId=1, boltId=2, ramId=3, railId=4, wallId=5;
	const auto boltPoint=plus(kBoltBatteryOrigin,kBoltBatteryCenter);
	const Bounds boltBody{diff(boltPoint,kBoltBatteryHalf),plus(boltPoint,kBoltBatteryHalf)};
	const Bounds rail{{2.40f,kWallWalkY,kFrontOuterZ},{17.86f,kWallWalkY+.78f,kFrontOuterZ+.31f}};
	const auto castAgainst = [&](Point a,Point b,bool includeBolt) -> std::uint64_t {
		float best=2.f;
		std::uint64_t owner=0;
		const auto test=[&](Bounds obstacle,std::uint64_t key) {
			const float first=FirstOnSweep(a,b,obstacle);
			if(first<best){best=first; owner=key;}
		};
		for(const auto& wall:kCurtainSolids) test(wall,wallId);
		test(rail,railId);
		test(kGateArc.Footprint(),arcId);
		test(kGateRam.Footprint(),ramId);
		if(includeBolt) test(boltBody,boltId);
		return owner;
	};
	const auto cast = [&](Point a,Point b) { return castAgainst(a,b,true); };
	const auto launchArc=plus(kGateArc.origin,{0,SiegeMuzzleHeight(SiegeFlightKind::Cinder),0});
	const auto launchBolt=plus(kBoltBatteryOrigin,{0,SiegeMuzzleHeight(SiegeFlightKind::Bolt),0});
	const auto arcToBolt=BuildSiegeFlight(SiegeFlightKind::Cinder,launchArc,boltPoint);
	const auto boltToArc=BuildSiegeFlight(SiegeFlightKind::Bolt,launchBolt,plus(kGateArc.origin,kGateArc.offset));
	const auto boltToRam=BuildSiegeFlight(SiegeFlightKind::Bolt,launchBolt,plus(kGateRam.origin,kGateRam.offset));
	CHECK(SiegeFlightSeesTarget(arcToBolt,boltId,cast));
	CHECK(SiegeFlightSeesTarget(boltToArc,arcId,cast));
	CHECK(!SiegeFlightSeesTarget(boltToRam,ramId,cast));
	const auto ramAim=boltToRam.At(boltToRam.seconds);
	CHECK(cast(launchBolt,ramAim)==boltId); // the steep near shot first hits the firing fixture's own box
	const auto behindBattery=castAgainst(launchBolt,ramAim,false); // author-space attribution only; runtime never ignores the fixture
	CHECK(behindBattery==wallId || behindBattery==railId);
	CHECK(!SiegeFlightSeesTarget(arcToBolt,boltId,[](Point,Point){return 0u;}));
	unsigned n=0;
	CHECK(!SiegeFlightSeesTarget(arcToBolt,boltId,[&](Point,Point){++n;return 17u;}));
	CHECK(n==1); // an earlier friendly tool shields the intended target
	const auto arcEnd=arcToBolt.At(arcToBolt.seconds);
	CHECK(std::fabs(arcEnd.y-boltPoint.y)<.0001f);
	CHECK(arcToBolt.At(arcToBolt.seconds*.50f).y>(launchArc.y+boltPoint.y)*.5f+4.99f);
}

static void CheckRaisedLadderSightFromBattery() {
	constexpr float pi=3.14159265358979323846f;
	CHECK(kBoltBatteryOrigin.z-kBoltBatteryHalf.z>kFrontOuterZ+kFrontParapetDepth+.03f);
	const Point muzzle{kBoltBatteryOrigin.x,kBoltBatteryOrigin.y+SiegeMuzzleHeight(SiegeFlightKind::Bolt),kBoltBatteryOrigin.z};
	for (unsigned lane=0;lane<kClimbingRoutes.size();++lane) {
		Point feet=kClimbingRoutes[lane].foot;
		feet.y=SampleTerrainTriangle(feet.x,feet.z);
		bool genuineShot=false;
		for (int rail:{-1,0,1}) {
			const Point aim=RaisedLadderRailAim(lane,feet,1.f,rail,true);
			SiegeHeading heading{};
			CHECK(!SolveSiegeHeading(muzzle,aim,40.f,pi,heading)); // original forward cone missed both ladders
			CHECK(SolveSiegeHeading(muzzle,aim,40.f,pi,heading,SiegeTraverse::WallBattery));
			const Point delta=LadderArtDelta(aim,muzzle);
			const float meters=std::sqrt(LadderArtDot(delta,delta));
			const Point direction=LadderArtScale(delta,1.f/meters);
			const auto ladder=TraceRaisedLadderTimber(lane,feet,1.f,muzzle,direction,meters);
			CHECK(ladder.has_value());
			float first=2.f;
			const auto consider=[&](const Bounds& b) { first=(std::min)(first,FirstOnSweep(muzzle,aim,b)); };
			const auto battery=LadderArtAdd(kBoltBatteryOrigin,kBoltBatteryCenter);
			consider({LadderArtDelta(battery,kBoltBatteryHalf),LadderArtAdd(battery,kBoltBatteryHalf)});
			for (const auto& b:kCurtainSolids) consider(b);
			consider(kBreachBay);
			ForEachFrontBattlement([&](BattlementPart,std::size_t,unsigned,const Bounds& b) { consider(b); });
			consider(kGateArc.Footprint()); consider(kGateRam.Footprint());
			const bool clear=CombatScopedProjectileOrder::ExtraIsFirst(ladder->distance,meters,first<=1.f,first*meters);
			if (clear) {
				genuineShot=true;
				CHECK(!CombatScopedProjectileOrder::ExtraIsFirst(ladder->distance,meters,true,ladder->distance-.05f));
			}
		}
		CHECK(genuineShot); // at least one real timber line, not guaranteed damage
	}
}

static void CheckExposedMovingCarriages() {
	constexpr std::uint64_t target=1, battery=2, parapet=3, wall=4, otherWorks=5;
	constexpr float pi=3.14159265358979323846f;
	const auto box=[](Point c,Point h) { return Bounds{{c.x-h.x,c.y-h.y,c.z-h.z},{c.x+h.x,c.y+h.y,c.z+h.z}}; };
	const auto cast=[&](Point a,Point b,const Bounds& cart,const Bounds& base,bool legacyParapet) {
		float best=2.f;
		std::uint64_t owner=0;
		const auto test=[&](Bounds obstacle,std::uint64_t key){
			const float first=FirstOnSweep(a,b,obstacle);
			if(first<best){best=first;owner=key;}
		};
		test(base,battery);
		if (legacyParapet) {
			for (const auto& p:kFrontParapetSpans) test({{p[0],kWallWalkY,kFrontOuterZ},
				{p[1],kWallWalkY+kFrontParapetHeight,kFrontOuterZ+kFrontParapetDepth}},parapet);
		}
		else ForEachFrontBattlement([&](BattlementPart,std::size_t,unsigned,const Bounds& b) { test(b,parapet); });
		for (const auto& span:kCurtainSolids) test(span,wall);
		test(kGateRam.Footprint(),otherWorks); test(kGateArc.Footprint(),otherWorks);
		test(cart,target);
		return owner;
	};
	constexpr Point half{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ};
	for (unsigned lane=0;lane<kClimbingRoutes.size();++lane) {
		const auto find=[&](float z,bool requireCenterFailure,bool oldStand) {
			const Point origin=oldStand ? Point{7.82f,kWallWalkY,-1.32f} : kBoltBatteryOrigin;
			const Point muzzle{origin.x,origin.y+(oldStand ? 1.60f : SiegeMuzzleHeight(SiegeFlightKind::Bolt)),origin.z};
			const Point standHalf=oldStand ? Point{1.136f,.64f,.72f} : kBoltBatteryHalf;
			const Bounds stand=box({origin.x,origin.y+standHalf.y,origin.z},standHalf);
			const float x=kClimbingRoutes[lane].foot.x;
			const Point center{x,SampleTerrainTriangle(x,z)+half.y,z+kLadderCarryCenterZ};
			const auto cart=box(center,half);
			const auto exposed=[&](Point aim,SiegeAimSpot) {
				SiegeHeading heading{};
				return SolveSiegeHeading(muzzle,aim,40.f,pi,heading,oldStand ? SiegeTraverse::Forward : SiegeTraverse::WallBattery) &&
					SiegeFlightSeesTarget(BuildSiegeFlight(SiegeFlightKind::Bolt,muzzle,aim),target,
						[&](Point a,Point b){return cast(a,b,cart,stand,oldStand);});
			};
			if(requireCenterFailure) CHECK(!exposed(center,SiegeAimSpot::Center));
			return FirstExposedSiegeSpot(center,half,exposed);
		};
		const auto moving=find(lane ? -14.1f : -15.9f,true,true); // retain original counterexample
		CHECK(moving && *moving!=SiegeAimSpot::Center);
		CHECK(find(-24.30f,false,true)==SiegeAimSpot::Center); // retain the old exposed on-road position
		CHECK(!find(-7.30f,true,true)); // Original close/obscured negative.
		CHECK(!find(kLadderStagingZ,false,false)); // the far camp is outside direct ballista range
		CHECK(find(-24.30f,false,false).has_value()); // moving gear becomes targetable later on the road
		CHECK(find(-19.f,false,false).has_value());
	}
}

static void CheckStagedLadderQueues() {
	using namespace IsekaiCastleBattle;
	constexpr float pad=.34f+.035f;
	const auto roster=BuildRoster(Side::Defenders);
	constexpr std::array<std::array<bool,2>,3> layouts{{{true,true},{true,false},{false,true}}};
	for (const auto& gear:layouts) for (const auto z:{kLadderStagingZ,-18.f,-6.40f}) {
		for (const auto& slot:roster) {
			if (slot.side!=Side::Attackers || slot.role!=Role::Assault) continue;
			const auto approach=SelectApproach(slot,{gear,false,false});
			if (approach!=Approach::WestLadder && approach!=Approach::EastLadder) continue;
			const auto i=static_cast<unsigned>(approach);
			const auto& ladder=kClimbingRoutes[i];
			const Point carrier{ladder.foot.x,kCourtY,z};
			const Bounds hull{{carrier.x-kLadderCarryHalfX,kCourtY,z+kLadderCarryCenterZ-kLadderCarryHalfZ},
				{carrier.x+kLadderCarryHalfX,kCourtY+.70f,z+kLadderCarryCenterZ+kLadderCarryHalfZ}};
			const bool own=(i==0 && slot.zone==Zone::West) || (i==1 && slot.zone==Zone::East);
			const auto goal=LadderQueueTarget(ladder.staging,slot.formationIndex,own ? 0.f : slot.zone==Zone::Gate ? 9.25f : 18.50f,false);
			auto feet=SpawnFeet(slot);
			for (unsigned leg=0;leg<6;++leg) {
				const auto next=LadderQueueStep(carrier,feet,goal);
				CHECK(!GatePathHits(feet,next,hull,pad));
				for (const auto side:{-1.f,1.f}) {
					const Point crew{carrier.x+side*kLadderCrewX,kCourtY,z+kLadderCrewZ};
					CHECK(!GatePathHits(feet,next,{crew,crew},.75f));
				}
				const float dx=next.x-feet.x, dz=next.z-feet.z;
				const float length=std::sqrt(dx*dx+dz*dz);
				if (length<=.141f) break;
				feet={next.x-.14f*dx/length,kCourtY,next.z-.14f*dz/length};
			}
			CHECK(std::hypot(feet.x-goal.x,feet.z-goal.z)<.15f);
		}
	}
}

static void CheckCourtWallResponseBudget() {
	using namespace IsekaiCastleBattle;
	for (const auto side:{Side::Attackers,Side::Defenders}) {
		const auto roster=BuildRoster(side);
		CourtWallResponseBudget budget;
		std::array<std::size_t,CourtWallResponseBudget::Limit> first{};
		std::size_t waiting=kRosterSize, added=0;
		for (std::size_t i=0;i<roster.size();++i) {
			const auto& slot=roster[i];
			if (budget.Dispatch(i,slot,true,1)) {
				CHECK(added<first.size() && CourtWallResponseEligible(slot));
				CHECK(!slot.player && !CourtReserveDuty(slot));
				first[added++]=i;
			} else if (waiting==kRosterSize && CourtWallResponseEligible(slot)) waiting=i;
		}
		CHECK(added==first.size() && waiting<kRosterSize);
		for (const auto i:first) CHECK(budget.Contains(i));
		for (unsigned tick=0;tick<120;++tick) {
			// The previous six actors are still on a staircase or on duty
			// upstairs. A new fixed tick must not reset their assignments.
			for (std::size_t i=0;i<roster.size();++i) CHECK(!budget.Dispatch(i,roster[i],true,2));
			CHECK(budget.Count()==CourtWallResponseBudget::Limit);
		}
		budget.Release(first[0]);
		budget.Release(first[0]); // stale release cannot free a second place
		CHECK(budget.Count()==CourtWallResponseBudget::Limit-1);
		CHECK(!budget.Dispatch(waiting,roster[waiting],false,1));
		CHECK(!budget.Dispatch(waiting,roster[waiting],true,0));
		CHECK(!budget.Dispatch(waiting,roster[waiting],true,3));
		CHECK(budget.Dispatch(waiting,roster[waiting],true,2));
		CHECK(!budget.Contains(first[0]) && budget.Contains(waiting));
		CHECK(budget.Count()==CourtWallResponseBudget::Limit);
		CHECK(budget.AssignedByStair()==std::array<unsigned,2>{5,1});
		budget={}; // new visit starts uncommitted
		CHECK(budget.Count()==0);
	}
	for (const auto& route:kClimbingRoutes) {
		CHECK(ReadFrontPresence(route.clearExit,true,false,false).place==FrontPlace::Wall);
		CHECK(ReadFrontPresence(route.crest,false,true,false).place==FrontPlace::Transit);
		CHECK(ReadFrontPresence(route.clearExit,true,true,false).place==FrontPlace::Transit);
		CHECK(ReadFrontPresence(route.clearExit,false,false,false).place==FrontPlace::Transit);
	}
	CHECK(ReadFrontPresence({kGateX,kWallWalkY,0},true,false,false).place==FrontPlace::Wall);
	CHECK(ReadFrontPresence({40,kWallWalkY,47},true,false,false).place==FrontPlace::Outside);
	CHECK(ReadFrontPresence({0,std::numeric_limits<float>::quiet_NaN(),0},true,false,false).place==FrontPlace::Transit);
	const Point court{0,kCourtY,10};
	CHECK(RecallCourtWallResponse(court,true,true,true));
	CHECK(!RecallCourtWallResponse(court,true,false,true));
	CHECK(!RecallCourtWallResponse(court,false,true,true));
	CHECK(!RecallCourtWallResponse(court,true,true,false));
	CHECK(!RecallCourtWallResponse({0,kCourtY+.30f,10},true,true,true));
}

static void CheckSplitCourtWallRelief() {
	using namespace IsekaiCastleBattle;
	const auto roster=BuildRoster(Side::Defenders);
	std::array<std::size_t,CourtWallResponseBudget::Limit> reserves{};
	std::size_t used=0;
	for (std::size_t i=kAttackerCount;i<roster.size() && used<reserves.size();++i)
		if (CourtWallResponseEligible(roster[i])) reserves[used++]=i;
	CHECK(used==reserves.size());
	for (const unsigned preferred:{1u,2u}) {
		for (unsigned west=0;west<=12;++west) for (unsigned east=0;east<=12;++east) for (unsigned mask=0;mask<4;++mask) {
			CourtWallResponseBudget budget;
			const std::array<unsigned,2> pressure{west,east};
			const std::array<bool,2> routes{(mask&1)!=0,(mask&2)!=0};
			const bool useWest=west && routes[0],useEast=east && routes[1];
			for (const auto i:reserves) {
				const auto stair=budget.ChooseStair(pressure,routes,preferred);
				if (!useWest && !useEast) { CHECK(!stair && !budget.Count()); break; }
				CHECK((stair==1 && useWest) || (stair==2 && useEast));
				CHECK(budget.Dispatch(i,roster[i],true,stair));
				CHECK(!budget.Dispatch(i,roster[i],true,3-stair)); // never reassign an actor in flight
				if (budget.Count()==2 && useWest && useEast)
					CHECK(budget.AssignedByStair()==std::array<unsigned,2>{1,1});
			}
			if (!useWest && !useEast) continue;
			CHECK(budget.Count()==reserves.size() && !budget.ChooseStair(pressure,routes,preferred));
			const auto counts=budget.AssignedByStair();
			if (!useWest || !useEast) CHECK(counts[useWest ? 0 : 1]==reserves.size());
			else if (west==east) CHECK(counts==std::array<unsigned,2>{3,3});
			else CHECK(west>east ? counts[0]>=counts[1] : counts[1]>=counts[0]);
			budget.Release(reserves[0]);
			const auto replacement=budget.ChooseStair(pressure,routes,preferred);
			CHECK(replacement && budget.Dispatch(reserves[0],roster[reserves[0]],true,replacement));
			CHECK(budget.Count()==reserves.size());
		}
	}
}

static void CheckCourtReliefApproachReview() {
	using namespace IsekaiCastleBattle;
	const auto roster=BuildRoster(Side::Defenders);
	const auto actor=static_cast<std::size_t>(std::find_if(roster.begin(),roster.end(),CourtWallResponseEligible)-roster.begin());
	CHECK(actor<roster.size());
	for (const unsigned hf:{30u,60u,120u}) for (const unsigned stair:{1u,2u}) {
		CourtWallResponseBudget budget;
		const float dt=1.f/hf;
		const auto until=static_cast<unsigned>(std::ceil(hf*CourtWallResponseBudget::VacancySeconds));
		const unsigned rival=3-stair;
		std::array<unsigned,2> opposite{};
		opposite[rival-1]=3;
		CHECK(budget.Dispatch(actor,roster[actor],true,stair));
		const auto partial=[&](bool groundedCourtMotion) {
			for (unsigned i=1;i<until;++i)
				CHECK(!budget.InspectApproach(actor,stair,groundedCourtMotion,false,opposite,dt));
		};
		partial(true);
		CHECK(!budget.RedirectApproach(actor,{stair,rival})); // can't apply early
		CHECK(!budget.InspectApproach(actor,stair,true,true,opposite,dt)); // an attacker stepped off the edge
		partial(true);
		std::array<unsigned,2> both{1,1};
		CHECK(!budget.InspectApproach(actor,stair,true,false,both,dt)); // same wing occupied again
		partial(true);
		CHECK(!budget.InspectApproach(actor,stair,true,false,opposite,.50f)); // not a contiguous fixed step
		partial(true);
		CHECK(!budget.InspectApproach(actor,stair,true,false,opposite,(std::numeric_limits<float>::quiet_NaN)()));
		partial(true);
		CHECK(!budget.InspectApproach(actor,rival,true,false,opposite,dt)); // route identity no longer matches booking
		partial(true);
		CHECK(!budget.InspectApproach(actor,stair,false,false,opposite,dt)); // now on a stair, off the ground, or at post
		partial(false);
		CHECK(budget.Count()==1 && budget.AssignedByStair()[stair-1]==1);
		partial(true);
		const auto review=budget.InspectApproach(actor,stair,true,false,opposite,dt);
		CHECK(review && review->from==stair && review->alternative==rival);
		CHECK(budget.RedirectApproach(actor,*review));
		CHECK(!budget.RedirectApproach(actor,*review)); // cannot replay a completed reassignment
		CHECK(budget.Count()==1 && budget.AssignedByStair()[rival-1]==1 && !budget.AssignedByStair()[stair-1]);
		for (unsigned i=1;i<until;++i) CHECK(!budget.InspectApproach(actor,rival,true,false,{},dt));
		const auto returnToCourt=budget.InspectApproach(actor,rival,true,false,{},dt);
		CHECK(returnToCourt && returnToCourt->from==rival && !returnToCourt->alternative);
		CHECK(!budget.RedirectApproach(actor,*returnToCourt));
		budget.Release(actor);
		CHECK(!budget.Contains(actor) && budget.Count()==0);
		CHECK(budget.Dispatch(actor,roster[actor],true,rival));
		CHECK(!budget.InspectApproach(actor,rival,true,false,{},dt)); // new booking has no previous timer
		budget={};
		CHECK(!budget.InspectApproach(actor,rival,true,false,{},dt) && !budget.Count());
	}
}

static void CheckCourtDefense() {
	using namespace IsekaiCastleBattle;
	for (const auto playerSide : {Side::Attackers,Side::Defenders}) {
		const auto roster=BuildRoster(playerSide);
		std::array<std::array<bool,4>,2> occupied{};
		for (const auto& slot:roster) {
			const auto duty=CourtReserveDuty(slot);
			if (!duty) continue;
			CHECK(!slot.player && slot.side==Side::Defenders && slot.role==Role::Reserve);
			auto& seat=occupied[static_cast<unsigned>(duty->front)][duty->post];
			CHECK(!seat);
			seat=true;
			const auto home=SpawnFeet(slot), post=CourtGuardPost(*duty);
			CHECK(FlatWallAnchor(post));
			CHECK(std::fabs(post.x-CourtFrontX(duty->front))>CourtOpeningHalf(duty->front));
			for (unsigned i=0;i<=20;++i) {
				const float t=static_cast<float>(i)/20.f;
				const Point p{home.x+(post.x-home.x)*t,kCourtY,home.z+(post.z-home.z)*t};
				for (float dx:{-.375f,.375f}) for(float dz:{-.375f,.375f}) {
					const Point edge{p.x+dx,p.y,p.z+dz};
					CHECK(FlatWallAnchor(edge));
					// A platform over the route is not the support surface.
					// The baseline stair helper returns the highest surface.
					for (const auto& solid:kCurtainSolids) if (InsidePlanar(edge,solid))
						CHECK(solid.lower.y>=kCourtY+kPlayerMeters+.15f);
					if (edge.z>=kCourtStairFront)
						CHECK(std::fabs(edge.x-StairAxisX(1))>kCourtStairHalfWidth &&
							std::fabs(edge.x-StairAxisX(2))>kCourtStairHalfWidth);
					CHECK(!InsidePlanar(edge,kBreachBay));
				}
			}
			const Point inward{CourtFrontX(duty->front),kCourtY,kCourtGuardFront+.25f};
			const Point outside{CourtFrontX(duty->front),kCourtY,kFrontOuterZ-.25f};
			CHECK(InsideCourtGuardLine(inward) && !InsideCourtGuardLine(outside));
			CHECK(InsideCourtGuardLine({inward.x,kCourtY,kCourtGuardFront}));
			CHECK(!InsideCourtGuardLine({inward.x,kCourtY,kCourtGuardFront-.01f}));
			CHECK(CourtGuardContact(post,inward));
			CHECK(!CourtGuardContact(post,outside));
			CHECK(PressureAtCourtFront(outside,duty->front,true));
			CHECK(!PressureAtCourtFront(outside,duty->front,false));
			CHECK(!PressureAtCourtFront(outside,duty->front==CourtFront::Gate ? CourtFront::WestBreach : CourtFront::Gate,true));
			CHECK(!PressureAtCourtFront({outside.x,kWallWalkY,outside.z},duty->front,true));
			const auto targetInside=ToWorld(inward), targetOutside=ToWorld(outside);
			const auto limit=CourtMeleeLimit();
			CHECK(limit.Allows(kCourtY,targetInside.x,targetInside.z));
			CHECK(!limit.Allows(kCourtY,targetOutside.x,targetOutside.z));
			CHECK(limit.Allows(kWallWalkY,targetOutside.x,targetOutside.z));
			CHECK(MeleeDefenseTargetLimit{}.Allows(kCourtY,targetOutside.x,targetOutside.z));
		}
		for (const auto& row:occupied) for (const auto post:row) CHECK(post);
	}
	for (const auto front:{CourtFront::Gate,CourtFront::WestBreach}) {
		constexpr float authoredAttackRange=1.55f;
		const float center=CourtFrontX(front);
		const Point guard{center,kCourtY,kCourtGuardFront+.07f};
		const Point blocked{center,kCourtY,guard.z-2.f*IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters};
		CHECK(!InsideCourtGuardLine(blocked)); // The original entry order would still suppress melee.
		CHECK(OnGroundEntryThroat(blocked,front,true));
		CHECK(std::fabs(GroundEntryMeleeContactSq(blocked,guard,front,true,authoredAttackRange)-.68f*.68f)<.0001f);
		CHECK(!std::isfinite(GroundEntryMeleeContactSq(blocked,guard,front,false,authoredAttackRange)));
		CHECK(!std::isfinite(GroundEntryMeleeContactSq(blocked,guard,front,true,.67f)));
		CHECK(!std::isfinite(GroundEntryMeleeContactSq(blocked,guard,front,true,0.f)));
		CHECK(!std::isfinite(GroundEntryMeleeContactSq(blocked,{center,kWallWalkY,guard.z},front,true,authoredAttackRange)));
		CHECK(!std::isfinite(GroundEntryMeleeContactSq(blocked,{center,kCourtY+.41f,guard.z},front,true,authoredAttackRange)));
		CHECK(!std::isfinite(GroundEntryMeleeContactSq(blocked,{center,kCourtY,guard.z+2.f},front,true,authoredAttackRange)));
		CHECK(!std::isfinite(GroundEntryMeleeContactSq(blocked,{center,kCourtY,kFrontOuterZ-.02f},front,true,authoredAttackRange)));
		CHECK(!OnGroundEntryThroat({center+CourtOpeningHalf(front)-.33f,kCourtY,blocked.z},front,true));
		CHECK(!OnGroundEntryThroat({center,kCourtY,kFrontOuterZ-.01f},front,true));
		CHECK(!OnGroundEntryThroat(guard,front,true)); // Already governed by ordinary court orders.
		CHECK(std::isfinite(GroundEntryMeleeContactSq(blocked,{center,kCourtY,kCourtGuardFront-.02f},front,true,authoredAttackRange)));
		const auto other=front==CourtFront::Gate ? CourtFront::WestBreach : CourtFront::Gate;
		CHECK(!OnGroundEntryThroat(blocked,other,true));
		const float nan=(std::numeric_limits<float>::quiet_NaN)();
		CHECK(!std::isfinite(GroundEntryMeleeContactSq(blocked,{center,kCourtY,nan},front,true,authoredAttackRange)));
		const std::array candidates{Point{center,kCourtY,kCourtGuardFront+.03f},guard,Point{center,kCourtY,guard.z+.10f}};
		const auto rank=[&](std::size_t i) { return GroundEntryMeleeContactSq(blocked,candidates[i],front,true,authoredAttackRange); };
		std::size_t probes=0;
		CHECK(SelectGroundEntryMeleeTarget(0,candidates.size(),rank,[&](std::size_t i) { ++probes; return i!=0; })==1u);
		CHECK(probes==2); // Obstructed nearest yields to the next candidate; farther ones need no query.
		CHECK(!SelectGroundEntryMeleeTarget(0,candidates.size(),rank,[](std::size_t){ return false; }));
		const auto closed=[&](std::size_t i) { return GroundEntryMeleeContactSq(blocked,candidates[i],front,false,authoredAttackRange); };
		CHECK(!SelectGroundEntryMeleeTarget(0,candidates.size(),closed,[&](std::size_t){ ++probes; return true; }));
		CHECK(probes==2);

		const float exit=GroundEntryExitZ(front);
		const Point justInside{center,kCourtY,kCourtGuardFront+.08f};
		const Point nearGuard{center,kCourtY,justInside.z+.75f};
		CHECK(InsideCourtGuardLine(justInside) && !OnGroundEntryThroat(justInside,front,true));
		const auto checkLane=[&](float x) {
			for (const float z:{kCourtGuardFront,(kCourtGuardFront+exit)*.5f,exit-.20f}) {
				const Point feet{x,kCourtY,z};
				const auto goal=GroundEntryCourtExit(feet,front,true,true);
				CHECK(goal && goal->x==x && goal->y==feet.y && goal->z==exit && goal->z>z);
				CHECK(FlatWallAnchor(*goal));
			}
			CHECK(!GroundEntryCourtExit({x,kCourtY,exit-.14f},front,true,true)); // ordinary motor has arrived
			CHECK(!GroundEntryCourtExit({x,kCourtY,kCourtGuardFront-.01f},front,true,true)); // use original route to enter
		};
		if (front==CourtFront::Gate) for (float x:kGateApproachLanes) checkLane(x);
		else for (float x:kVerifiedBreachLanes) checkLane(center+x);
		CHECK(!GroundEntryCourtExit(justInside,front,false,true));
		CHECK(!GroundEntryCourtExit(justInside,front,true,false));
		CHECK(!GroundEntryCourtExit(justInside,other,true,true));
		CHECK(!GroundEntryCourtExit({center+CourtOpeningHalf(front),kCourtY,justInside.z},front,true,true));
		CHECK(!GroundEntryCourtExit({center,kCourtY+.20f,justInside.z},front,true,true));
		CHECK(!GroundEntryCourtExit({center,kCourtY,nan},front,true,true));
		if (front==CourtFront::Gate) {
			// Same local footprints as the two bodies seen frozen near the
			// open left leaf in the 144/96 arena run, plus the mirrored edge.
			for (const auto feet : {Point{-3.07373f,kCourtY,2.13997f},
				Point{-2.75977f,kCourtY,1.44325f}, Point{2.05f,kCourtY,1.44325f}}) {
				const auto clear=GroundEntryCourtExit(feet,front,true,true);
				CHECK(clear && clear->z==feet.z && clear->y==feet.y && !InGateShoulder(*clear));
				const Point actuallyStopped{clear->x+(feet.x<kGateX ? -.14f : .14f),clear->y,clear->z};
				CHECK(!InGateShoulder(actuallyStopped));
				const auto continueForward=GroundEntryCourtExit(actuallyStopped,front,true,true);
				CHECK(continueForward && continueForward->x==actuallyStopped.x && continueForward->z==kGateCourtExitZ);
				const auto inThroat=GateTarget(0,{feet.x,kCourtY,kFrontZ+.25f},true,kGateApproachSkin);
				CHECK(inThroat.x==clear->x && inThroat.z==kFrontZ+.25f);
				CHECK(!GroundEntryCourtExit(feet,front,false,true) && !GroundEntryCourtExit(feet,front,true,false));
			}
		}
		CHECK(!std::isfinite(GroundEntryMeleeContactSq(justInside,nearGuard,front,true,authoredAttackRange)));
		CHECK(std::fabs(GroundEntryMeleeContactSq(justInside,nearGuard,front,true,authoredAttackRange,true)-.5625f)<.0001f);
		CHECK(!std::isfinite(GroundEntryMeleeContactSq(justInside,nearGuard,front,true,.70f,true)));
		CHECK(!std::isfinite(GroundEntryMeleeContactSq(justInside,nearGuard,front,false,authoredAttackRange,true)));
		const auto exitRank=[&](std::size_t) { return GroundEntryMeleeContactSq(justInside,nearGuard,front,true,authoredAttackRange,true); };
		CHECK(!SelectGroundEntryMeleeTarget(0,1,exitRank,[](std::size_t) { return false; }));
		CHECK(SelectGroundEntryMeleeTarget(0,1,exitRank,[](std::size_t) { return true; })==0u);
	}
}

static void CheckWingDefense() {
	using namespace IsekaiCastleBattle;
	for (const auto playerSide : {Side::Attackers,Side::Defenders}) {
		const auto roster=BuildRoster(playerSide);
		std::array<unsigned,2> guards{};
		for (const auto& slot:roster) {
			const auto wing=WingSentryAssignment(slot);
			if (!wing) continue;
			++guards[*wing];
			const auto home=SpawnFeet(slot), post=WingSentryPost(slot);
			const auto& route=kClimbingRoutes[*wing];
			CHECK(InWingBattleStrip(home,*wing) && InWingBattleStrip(post,*wing));
			CHECK(!InWingBattleStrip(post,1-*wing));
			for (unsigned i=0;i<=12;++i) {
				const float t=static_cast<float>(i)/12.f;
				const Point p{home.x+(post.x-home.x)*t,kWallWalkY,home.z+(post.z-home.z)*t};
				CHECK(InWingBattleStrip(p,*wing));
				for (const float pad:{-.34f,.34f}) {
					CHECK(StairSurface({p.x+pad,p.y,p.z+pad},false)==kWallWalkY);
					CHECK(StairSurface({p.x+pad,p.y,p.z+pad},true)==kWallWalkY);
				}
				for (const float channel:{-.55f,.55f})
					CHECK(std::fabs(p.x-route.foot.x-channel)>.90f);
			}
			CHECK(SameWingCombatContact(post,route.clearExit));
			CHECK(!SameWingCombatContact(post,route.foot));
			CHECK(!SameWingCombatContact(post,kClimbingRoutes[1-*wing].clearExit));
			CHECK(!SameWingCombatContact(post,{route.clearExit.x,kWallWalkY-.40f,route.clearExit.z}));
			CHECK(ThreatAtLadderFoot(route.foot,*wing));
			CHECK(!ThreatAtLadderFoot(route.clearExit,*wing));
		}
		CHECK(guards[0]==2 && guards[1]==2);
	}
}

static void CheckOpenLadderQueues() {
	using Heads=LadderHeadPlanner;
	Heads dual({true,true});
	dual.Consider(0,{1.f,2.f});
	dual.Consider(1,{2.f,100.f});
	dual.Consider(2,{9.f,8.f});
	const auto crossed=dual.Assign();
	CHECK(crossed[0]==1 && crossed[1]==0);
	Heads secondFree({false,true});
	secondFree.Consider(0,{1.f,10.f});
	secondFree.Consider(1,{100.f,2.f});
	const auto second=secondFree.Assign();
	CHECK(second[0]==Heads::None && second[1]==1);
	Heads noEntries({false,false});
	noEntries.Consider(3,{1.f,1.f});
	const auto none=noEntries.Assign();
	CHECK(none[0]==Heads::None && none[1]==Heads::None);
	Heads alone({true,true});
	alone.Consider(3,{12.f,1.f});
	const auto single=alone.Assign();
	CHECK(single[0]==Heads::None && single[1]==3);
	Heads tied({true,true});
	tied.Consider(5,{2.f,1.f});
	tied.Consider(2,{2.f,1.f});
	const auto stable=tied.Assign();
	CHECK(stable[0]==2 && stable[1]==5);
	for (const auto& route:kClimbingRoutes) {
		const auto opened=LadderQueueAnchor(route,true);
		const auto stowed=LadderQueueAnchor(route,false);
		const auto mouth=route.foot.z-kLadderLowerLandingSetback;
		CHECK(std::fabs((mouth-opened.z)-kOpenLadderQueueGap)<.001f);
		CHECK(std::fabs(stowed.z-opened.z)<.001f); // Keep the existing field-scale staging.
		for (const auto diverted:{0.f,9.25f,18.50f}) for (unsigned index=0;index<36;++index) {
			const auto feet=LadderQueueTarget(opened,index,diverted,true);
			CHECK(feet.z<=mouth-kOpenLadderQueueGap+.001f && InField(feet.x,feet.z));
			const auto height=SampleTerrainTriangle(feet.x,feet.z);
			CHECK(std::isfinite(height));
			for(const auto delta:{-.34f,.34f}) {
				CHECK(std::fabs(SampleTerrainTriangle(feet.x+delta,feet.z)-height)<.16f);
				CHECK(std::fabs(SampleTerrainTriangle(feet.x,feet.z+delta)-height)<.16f);
			}
		}
	}
}

static void CheckLadderStandbyClearances() {
	constexpr float clearance=LadderApronRoute::Clearance;
	CHECK(1.10f-2.f*kLadderStandbyArrival>2.f*clearance);
	CHECK(kLadderStandbySetback-kLadderStandbyArrival>2.f*clearance+.15f);
	for (unsigned wing=0;wing<kClimbingRoutes.size();++wing) {
		const auto& route=kClimbingRoutes[wing];
		const auto brace=WorkFootprint(route.foot,{wing ? 1.42f : -1.42f,.58f,-.12f},{.17f,.58f,.51f});
		for (float offset : {-.55f,.55f}) {
			const Point mouth{route.foot.x+offset,route.foot.y,route.foot.z-kLadderLowerLandingSetback};
			const auto standby=LadderStandbyPoint(mouth);
			const Point siblingMouth{route.foot.x-offset,mouth.y,mouth.z};
			const Point siblingFoot{siblingMouth.x,siblingMouth.y,route.foot.z};
			constexpr float combined=.715f;
			const Point cuttingAcross{siblingMouth.x,mouth.y,mouth.z+.20f};
			const auto retreat=LadderSiblingYieldWaypoint(cuttingAcross,standby,siblingMouth,siblingFoot,combined);
			CHECK(retreat && retreat->x==cuttingAcross.x && retreat->y==cuttingAcross.y && retreat->z<mouth.z-combined-.3f);
			CHECK(LadderApronRoute::OnApron(*retreat) && std::fabs(SampleTerrainTriangle(retreat->x,retreat->z)-mouth.y)<.035f);
			CHECK(!LadderSiblingYieldWaypoint(*retreat,standby,siblingMouth,siblingFoot,combined));
			CHECK(!LadderSiblingYieldWaypoint(standby,mouth,siblingMouth,siblingFoot,combined));
			CHECK(!LadderSiblingYieldWaypoint(cuttingAcross,standby,siblingMouth,siblingFoot,0.f));
			CHECK(LadderApronRoute::OnApron(standby) && !AtLadderStandbyPoint(mouth,standby));
			CHECK(AtLadderStandbyPoint({standby.x,standby.y,standby.z-.14f},standby));
			CHECK(!AtLadderStandbyPoint({standby.x,standby.y+.28f,standby.z},standby));
			for (const auto& box : {brace,kGateArc.Footprint(),kGateRam.Footprint()})
				CHECK(!GatePathHits(standby,mouth,box,clearance+kLadderStandbyArrival));
			for (const float d : {-clearance,0.f,clearance}) {
				CHECK(std::fabs(SampleTerrainTriangle(standby.x+d,standby.z)-standby.y)<.035f);
				CHECK(std::fabs(SampleTerrainTriangle(standby.x,standby.z+d)-standby.y)<.035f);
			}
		}
	}
	// The ultimate goal is on the original side, but these live apron
	// obstacles make the old first detour cross the occupied neighbour.
	const LadderSiblingCorridor corridor{{0.f,kCourtY,-6.f},{0.f,kCourtY,-4.f},.715f};
	const Point feet{.90f,kCourtY,-4.f},target{1.10f,kCourtY,-12.f};
	LadderApronRoute::Obstacles boxes{};
	boxes[0]=Bounds{{-.20f,kCourtY,-10.f},{4.f,kCourtY+1.f,-9.f}};
	LadderApronRoute withDetour(boxes);
	CHECK(!LadderSiblingYieldWaypoint(feet,target,corridor.mouth,corridor.foot,corridor.combinedRadius));
	const auto first=withDetour.Next(feet,target);
	CHECK(first && first->x<0.f);
	CHECK(ProtectLadderWalkingLeg(withDetour,feet,*first,nullptr).kind==LadderApronWalk::Ordinary);
	const auto safe=ProtectLadderWalkingLeg(withDetour,feet,*first,&corridor);
	CHECK(safe.kind==LadderApronWalk::Yield && safe.target.x==feet.x && safe.target.z<-7.f);
	boxes[0]->lower.z+=2.f;
	boxes[0]->upper.z+=2.f;
	CHECK(withDetour.UpdateObstacles(boxes));
	const auto blocked=withDetour.Next(feet,target);
	CHECK(blocked && blocked->x<0.f);
	const auto hold=ProtectLadderWalkingLeg(withDetour,feet,*blocked,&corridor);
	CHECK(hold.kind==LadderApronWalk::Hold && hold.target.x==feet.x && hold.target.z==feet.z);
	// A stationary head outside the nominal chord can still block an
	// adjacent rider. Only the same real contact on consecutive steps reacts.
	LadderPeerYieldPressure pressure;
	const IsekaiCastleLadder::Ticket rider{{7,2,{911,1},4},{345,6},8,1,IsekaiCastleLadder::Direction::Ascend};
	const IsekaiCastleLadder::Actor peer{346,5}, nextGeneration{346,6};
	LadderApronRoute open;
	pressure.Observe(rider,peer,20,feet);
	pressure.Observe(rider,peer,20,feet);
	pressure.Observe(rider,peer,22,feet);
	pressure.Observe(rider,peer,23,feet);
	CHECK(!pressure.Walk(open,rider,peer,23,feet));
	pressure.Observe(rider,peer,24,feet);
	const auto stepBack=pressure.Walk(open,rider,peer,24,feet);
	CHECK(stepBack && stepBack->kind==LadderApronWalk::Yield && stepBack->target.x==feet.x &&
		stepBack->target.z < feet.z-.70f);
	CHECK(!pressure.Walk(open,rider,nextGeneration,24,feet));
	auto revised=rider; ++revised.key.revision;
	CHECK(!pressure.Walk(open,revised,peer,24,feet));
	auto boarded=rider; ++boarded.serial;
	CHECK(!pressure.Walk(open,boarded,peer,24,feet));
	if (stepBack) {
		const Point nudged{feet.x+.22f,feet.y,feet.z};
		const auto afterNudge=pressure.Walk(open,rider,peer,25,nudged);
		CHECK(afterNudge && afterNudge->kind==LadderApronWalk::Yield &&
			afterNudge->target.x==nudged.x && afterNudge->target.z==stepBack->target.z);
		// Motion has cleared the contact, but keep the rear target until
		// the preset pause ends. Then normal standby can resume.
		const auto wait=pressure.Walk(open,rider,peer,25,stepBack->target);
		CHECK(wait && wait->kind==LadderApronWalk::Hold);
		CHECK(!pressure.Walk(open,rider,peer,24+LadderPeerYieldPressure::YieldSteps,feet));
		LadderApronRoute::Obstacles obstructed{};
		obstructed[0]=Bounds{{feet.x-.15f,kCourtY,stepBack->target.z-.10f},
			{feet.x+.15f,kCourtY+1.f,stepBack->target.z+.10f}};
		LadderApronRoute sealed(obstructed);
		const auto stopped=pressure.Walk(sealed,rider,peer,25,feet);
		CHECK(stopped && stopped->kind==LadderApronWalk::Hold);
	}
	// West ticket 9, step 4101 in the recorded defending session. The
	// non-head's rally destination is behind the low rider, so a rear
	// order would lead through the same occupied foot instead of clearing it.
	const Point westRider{8100.47510f-kWorldOriginX,2.39944f,-6.68883f};
	const Point westPeer{8100.42578f-kWorldOriginX,2.40000f,-6.00561f};
	const Point rally{8098.97510f-kWorldOriginX,2.40000f,-13.f};
	CHECK(StationWalkWouldCrossLadderRider(westPeer,rally,westRider));
	CHECK(!StationWalkWouldCrossLadderRider(westPeer,westPeer,westRider));
	CHECK(!StationWalkWouldCrossLadderRider(westPeer,{westPeer.x,westPeer.y,-5.f},westRider));
	CHECK(!StationWalkWouldCrossLadderRider(westPeer,{westPeer.x,westPeer.y,INFINITY},westRider));
	LadderPeerYieldPressure crossing;
	crossing.ObserveCrossing(rider,peer,30,westPeer,westRider);
	crossing.ObserveCrossing(rider,peer,30,westPeer,westRider);
	crossing.ObserveCrossing(rider,peer,31,westPeer,westRider);
	CHECK(!crossing.ActiveCrossingPeer(rider,31).Valid());
	crossing.ObserveCrossing(rider,peer,32,westPeer,westRider);
	const auto side= crossing.WalkCrossing(open,rider,peer,32,westPeer,westRider);
	CHECK(side && side->kind==LadderApronWalk::Yield && side->target.x<westPeer.x-.70f &&
		side->target.y==westPeer.y && side->target.z==westPeer.z);
	CHECK(!crossing.Walk(open,rider,peer,32,westPeer));
	CHECK(!crossing.ActiveCrossingPeer(revised,32).Valid());
	CHECK(!crossing.WalkCrossing(open,rider,nextGeneration,32,westPeer,westRider));
	CHECK(!crossing.WalkCrossing(open,rider,peer,32,westPeer,{westPeer.x-.10f,westRider.y,westRider.z}));
	CHECK(!crossing.WalkCrossing(open,rider,peer,32+LadderPeerYieldPressure::YieldSteps,westPeer,westRider));
	if (side) {
		const auto wait=crossing.WalkCrossing(open,rider,peer,33,side->target,westRider);
		CHECK(wait && wait->kind==LadderApronWalk::Hold);
		LadderApronRoute::Obstacles wall{};
		wall[0]=Bounds{{side->target.x-.08f,kCourtY,side->target.z-.08f},
			{side->target.x+.08f,kCourtY+1.f,side->target.z+.08f}};
		LadderApronRoute closed(wall);
		CHECK(!crossing.WalkCrossing(closed,rider,peer,33,westPeer,westRider));
	}
	LadderPeerYieldPressure mirror;
	const Point eastPeer{-westPeer.x,westPeer.y,westPeer.z};
	const Point eastRider{-westRider.x,westRider.y,westRider.z};
	for (std::uint64_t tick=40;tick<=42;++tick) mirror.ObserveCrossing(rider,peer,tick,eastPeer,eastRider);
	const auto right=mirror.WalkCrossing(open,rider,peer,42,eastPeer,eastRider);
	CHECK(right && right->kind==LadderApronWalk::Yield && right->target.x>eastPeer.x+.70f &&
		right->target.z==eastPeer.z);
	std::cout << "Cloudbreak ladder standby: four approach marks and bounded native peer yields.\n";
}

static void CheckGateApproach() {
	constexpr float radius=.34f, pad=radius+kGateApproachSkin;
	constexpr auto ram=kGateRam.Footprint(), arc=kGateArc.Footprint();
	constexpr Bounds closedGate{{kGateOpening.lower.x,kCourtY,kFrontZ-.20f},
		{kGateOpening.upper.x,kGateOpening.upper.y,kFrontZ+.20f}};
	static_assert(GatePathHits({.88f,kCourtY,kGateMergeZ},{.88f,kCourtY,-4.40f},ram,pad));
	static_assert(GatePathHits({8.f,kCourtY,-32.f},{-1.f,kCourtY,-16.f},arc,pad));
	static_assert(GatePathHits({3.20f,kCourtY,kGateMergeZ},{3.20f,kCourtY,kGateCourtExitZ},kCurtainSolids[1],pad));
	CHECK(kGateRamSeat.z-kGateMergeZ>radius*2.f+kGateApproachSkin);
	constexpr Point arcFlank{5.90f,kCourtY,-25.5f};
	static_assert(GatePathHits(arcFlank,{kGateApproachLanes[0],kCourtY,kGateMergeZ},arc,pad));
	constexpr auto arcWait=GateTarget(0,arcFlank,true,pad);
	CHECK(kGateArcSeat.z-(arcWait.z+kGateLaneEntrySlack)>radius*2.f+kGateApproachSkin);
	for (const auto x:kGateApproachLanes) for (const auto shift:{-kGateLaneEntrySlack,0.f,kGateLaneEntrySlack}) {
		const auto a=Point{x+shift,kCourtY,kGateMergeZ};
		const auto b=Point{x,kCourtY,kGateCourtExitZ};
		CHECK(!GatePathHits(a,b,ram,pad) && !GatePathHits(b,a,ram,pad));
		CHECK(!GatePathHits(a,b,kCurtainSolids[1],pad) && !GatePathHits(a,b,kCurtainSolids[8],pad));
		CHECK(GatePathHits(a,b,closedGate,pad) && GatePathHits(b,a,closedGate,pad));
		CHECK(a.x>kGateOpening.lower.x+.20f+pad && a.x<kGateOpening.upper.x-.20f-pad);
		for (unsigned i=0;i<=16;++i) {
			const float t=static_cast<float>(i)/16.f;
			CHECK(FlatWallAnchor({Blend(a.x,b.x,t),kCourtY,Blend(a.z,b.z,t)}));
		}
	}
	// An AI move request stops slightly short. Verify the ordered segments
	// against authored footprints, rather than assuming the NPC hits coordinates.
	for (unsigned lane=0;lane<kGateApproachLanes.size();++lane) {
		for (const auto spawn:{Point{3.45f,kCourtY,-38.f},Point{8.f,kCourtY,-32.f},Point{7.f,kCourtY,-25.f},arcFlank,
			Point{5.f,kCourtY,-23.f},Point{3.20f,kCourtY,-3.5f},Point{-3.01f,kCourtY,-6.65f},
			Point{.50f,kCourtY,-2.35f},Point{.50f,kCourtY,-2.425f}}) { // knocked back just north of the ram
			auto feet=spawn;
			for (unsigned leg=0;leg<8 && feet.z<kFrontInnerZ+.80f;++leg) {
				const auto order=GateTarget(lane,feet,true,pad);
				CHECK(!GatePathHits(feet,order,ram,pad) && !GatePathHits(feet,order,arc,pad));
				CHECK(!GatePathHits(feet,order,kCurtainSolids[1],pad) && !GatePathHits(feet,order,kCurtainSolids[8],pad));
				const float dx=order.x-feet.x, dz=order.z-feet.z;
				const float length=std::sqrt(dx*dx+dz*dz);
				CHECK(length>.14f);
				feet={order.x-.14f*dx/length,kCourtY,order.z-.14f*dz/length};
			}
			CHECK(feet.z>kFrontInnerZ+.80f);
		}
		const auto wait=GateTarget(lane,{kGateApproachLanes[lane],kCourtY,-12.f},false,pad);
		CHECK(wait.z==kGateMergeZ && wait.x==kGateApproachLanes[lane]);
	}
}

static void DrawAuthorDiagram(std::ostream& out) {
	out << "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 860 670' role='img' aria-label='Cloudbreak Castle, metres, terrain and 240 design slots'>\n"
		"<rect width='860' height='670' fill='#ede5d2'/><text x='24' y='36' fill='#352d27' font-family='sans-serif' font-size='23'>CLOUDBREAK CASTLE / ONE-SHOULDER DESIGN</text>\n"
		"<text x='24' y='56' fill='#544842' font-family='sans-serif' font-size='13'>PROJECT SOURCE · DESIGN, NOT ENGINE CAPTURE · 1.80 m CHARACTER SCALE</text>\n"
		"<g transform='translate(306,357) scale(3.8,-3.8)'>\n";
	for (int z=-72; z<72; z+=2) for (int x=-72; x<72; x+=2) {
		const auto w = SurfaceWeights(x+1.f,z+1.f);
		const auto h = AuthoredHeight(x+1.f,z+1.f);
		const float shade = .96f - (std::max)(0.f,h)*.025f;
		const int r = static_cast<int>((103*w.grass+172*w.compactedTrack+144*w.exposedStone+186*w.courtSetts)*shade);
		const int g = static_cast<int>((143*w.grass+131*w.compactedTrack+123*w.exposedStone+164*w.courtSetts)*shade);
		const int b = static_cast<int>((100*w.grass+88*w.compactedTrack+95*w.exposedStone+139*w.courtSetts)*shade);
		out << "<rect x='"<<x<<"' y='"<<z<<"' width='2.02' height='2.02' fill='rgb("<<r<<','<<g<<','<<b<<")'/>\n";
	}
	const auto footprint = [&](const Bounds& b, const char* fill, float opacity) {
		out << "<rect x='"<<b.lower.x<<"' y='"<<b.lower.z<<"' width='"<<b.upper.x-b.lower.x<<"' height='"<<b.upper.z-b.lower.z
			<<"' fill='"<<fill<<"' opacity='"<<opacity<<"' stroke='#211e1b' stroke-width='.20'/>\n";
	};
	for(const auto& wall:kCurtainSolids) footprint(wall,"#49423d",.95f);
	footprint(kGateOpening,"#c89755",1.f);
	footprint(kBreachBay,"#69526f",1.f);
	for(const auto& room:kRooms) footprint(room.inside,"#ded0b4",.92f);
	for(float x:{-13.6f,13.6f}) footprint({{x-1.75f,0,5.2f},{x+1.75f,0,22.4f}},"#b2a295",1.f);
	for(const auto& route:kClimbingRoutes) out << "<path d='M "<<route.staging.x<<' '<<route.staging.z<<" L "<<route.foot.x<<' '<<route.foot.z
		<<" L "<<route.clearExit.x<<' '<<route.clearExit.z<<"' fill='none' stroke='#edd276' stroke-width='.65' stroke-dasharray='1.25 .6'/>\n";
	for(const auto& slot:IsekaiCastleBattle::BuildRoster(IsekaiCastleBattle::Side::Attackers)) {
		const auto p=SpawnFeet(slot);
		out << "<circle cx='"<<p.x<<"' cy='"<<p.z<<"' r='.37' stroke='#211e1b' stroke-width='.10' fill='"
			<<(slot.side==IsekaiCastleBattle::Side::Attackers ? "#dc775b" : "#85cfe5")<<"'/>\n";
	}
	out << "</g><g font-family='sans-serif' fill='#302920' font-size='15'>"
		"<text x='604' y='119' font-weight='bold'>64 × 44 m stone circuit</text>"
		"<text x='604' y='143'>South gate · 5.60 × 4.80 m</text>"
		"<text x='604' y='167'>Court +2.40 / wallwalk +8.40 m</text>"
		"<text x='604' y='191'>Two independent climb approaches</text>"
		"<circle cx='612' cy='221' r='6' fill='#dc775b'/><text x='625' y='226'>144 assault slots</text>"
		"<circle cx='612' cy='248' r='6' fill='#85cfe5'/><text x='625' y='253'>96 guardian slots</text>"
		"<text x='604' y='287'>West: duty room</text><text x='604' y='311'>East: engineering stores</text><text x='604' y='335'>North: command hall</text>"
		"<text x='604' y='359'>Purple: west breach · 3.80 m</text>"
		"<path d='M 608 410 v -34 l -6 15 h 12 l -6 -15 M 608 450 h 38 m 0 -4 v 8 M 608 446 v 8' stroke='#302920' fill='none'/>"
		"<text x='622' y='389'>N</text><text x='654' y='455'>10 m</text>"
		"<text x='604' y='512' font-size='13'>Current deliverable: editable design +</text>"
		"<text x='604' y='532' font-size='13'>author-space checks. No battle proof.</text></g></svg>\n";
}

static void CheckGroundEntryContactRefresh() {
	using Scan=IsekaiCastleBattle::GroundEntryContactScan;
	constexpr float rejected=(std::numeric_limits<float>::infinity)();
	for (const auto front:{CourtFront::Gate,CourtFront::WestBreach}) for (const bool exiting:{false,true}) {
		Scan contact;
		const float x=CourtFrontX(front);
		const Point feet{x,kCourtY,exiting ? kCourtGuardFront+.1f : kCourtGuardFront-.1f};
		const std::array<Point,4> enemies{{{x,kCourtY,feet.z+.60f},{x,kCourtY,feet.z+.78f},
			{x,kCourtY,feet.z+.94f},{x,kWallWalkY,feet.z+.50f}}};
		std::array<bool,4> exposed{true,true,false,true},stillHere{true,true,true,true};
		std::array<unsigned,4> perTarget{};
		unsigned rays=0;
		const auto score=[&](std::size_t i) {
			return stillHere[i] ? GroundEntryMeleeContactSq(feet,enemies[i],front,true,1.85f,exiting) : rejected;
		};
		const auto clear=[&](std::size_t i) { ++rays; ++perTarget[i]; return exposed[i]; };
		const auto step=[&](std::uint64_t tick,bool verified=true) {
			rays=0;
			perTarget={};
			return contact.Select(tick,.02f,front,exiting,verified,0,enemies.size(),score,clear);
		};
		CHECK(step(1)==0 && rays==1);
		CHECK(step(2)==0 && rays==1); // authoritative cover is rechecked, without a whole new search
		CHECK(step(2)==Scan::None && !rays);
		exposed[0]=false; // the former threat went behind the jamb
		CHECK(step(3)==1 && perTarget[0]==1 && rays==2);
		stillHere[1]=false; // target dropped or left the line; another guard can take over immediately
		exposed[2]=true;
		CHECK(step(4)==2 && perTarget[1]==0 && rays<=2);
		exposed[2]=false;
		CHECK(step(5)==Scan::None && perTarget[2]==1 && rays<=3);
		for (unsigned tick=6;tick<=9;++tick) CHECK(step(tick)==Scan::None && !rays);
		CHECK(perTarget[3]==0); // opponent directly overhead never tests cover here
		exposed[0]=true;
		CHECK(step(10,false)==Scan::None && !rays); // native route withdrew
		CHECK(step(11)==0 && rays==1);
		exposed[0]=false;
		CHECK(step(12)==Scan::None);
		exposed[0]=true;
		CHECK(step(14)==0 && rays==1); // leave/reenter uses fresh contacts, not the old retry age
		exposed[0]=false;
		CHECK(step(15)==Scan::None);
		exposed[0]=true;
		rays=0;
		CHECK(contact.Select(16,.02f,front,!exiting,true,0,enemies.size(),score,clear)==0 && rays==1);
	}

	// A permanently covered nearest guard cannot hide every later candidate.
	Scan clustered;
	bool acquired=false;
	for (unsigned tick=1;tick<=96 && !acquired;++tick) {
		unsigned rays=0;
		const auto result=clustered.Select(tick,.02f,CourtFront::Gate,true,true,0,9,
			[](std::size_t i) { return static_cast<float>(i+1); },[&](std::size_t i) { ++rays; return i==8; });
		CHECK(rays<=2);
		acquired=result==8;
	}
	CHECK(acquired);
}

static void CheckBattlementSlotRoles() {
	unsigned merlons=0, open=0, battery=0;
	float priorRight=0.f;
	ForEachFrontBattlement([&](BattlementPart part,std::size_t span,unsigned index,const Bounds& box) {
		if (part!=BattlementPart::Pier) return;
		++merlons;
		if (index!=0u) {
			CHECK(box.lower.x>priorRight);
			const float center=(priorRight+box.lower.x)*.5f;
			const bool hasStand=BattlementGapHasBoltStand(center);
			CHECK(hasStand==(span==3u && index==2u));
			if (hasStand) ++battery;
			else ++open;
		}
		priorRight=box.upper.x;
	});
	CHECK(merlons==24 && open==17 && battery==1);
	CHECK(std::fabs(kBattlementBoltFrontZ-(kFrontOuterZ+kFrontParapetDepth)-.04f)<.001f);
	CHECK(!BattlementGapHasBoltStand(kBoltBatteryOrigin.x-kBoltBatteryHalf.x-.001f));
	CHECK(!BattlementGapHasBoltStand(kBoltBatteryOrigin.x+kBoltBatteryHalf.x+.001f));
}

int main(int argc, char** argv) {
	CheckBattlementSlotRoles();
	CheckGroundEntryContactRefresh();
	CheckGateApproach();
	CheckStagedLadderQueues();
	CheckOpenLadderQueues();
	CheckLadderStandbyClearances();
	CheckWingDefense();
	CheckCourtDefense();
	CheckCourtAttackAscentHandoff();
	CheckRecallFrontWallDefense();
	CheckCourtWallResponseBudget();
	CheckSplitCourtWallRelief();
	CheckCourtReliefApproachReview();
	CheckSiegeFlightVisibility();
	CheckRaisedLadderSightFromBattery();
	CheckExposedMovingCarriages();
	CheckStairsStayOnSupport();
	CheckOutdoorStairApproach();
	CheckCourtStairApproachRecovery();
	CheckCourtRoomClosing();
	CheckDirectedStairContact();
	CheckDisplacedStairOrders();
	CheckStairPresenceAndClosingOrders();
	CheckReacquireActualTread();
	CheckFrontIdentityAtSimilarHeights();
	CheckLastDefenderPerimeterChase();
	CheckPerimeterStairDescent();
	CheckDisplacedGuardReentry();
	CheckBoundedCounterpush();
	CheckApronGraphAcrossFixedSteps();
	CheckApronDetourSuffixRevalidation();
	CheckApronCornerHandoffFromActualFeet();
	CheckReachableLadderQueueHeads();
	CheckLadderDeckExitSeparation();
	CheckLadderUpperHandoff();
	CheckNearLadderLanding();
	CheckSplitFrontRouting();
	CHECK(kTerrainResolution==129 && kFieldHalfSpan==72.f);
	CHECK(OwnsWorldPoint(8120.f,0.f) && !OwnsWorldPoint(1040.f,0.f) && !OwnsWorldPoint(7760.f,0.f));
	CHECK(std::fabs((kWallWalkY-kCourtY)/kPlayerMeters-3.333333f)<.0001f);
	CHECK(std::fabs(kGateOpening.upper.x-kGateOpening.lower.x-kGateWidth)<.0001f);
	CHECK(std::fabs(kBreachBay.upper.x-kBreachBay.lower.x-kBreachWidth)<.0001f);
	CHECK(kBreachBay.lower.z==kFrontOuterZ && kBreachBay.upper.z==kFrontInnerZ && kBreachBay.upper.x<kGateOpening.lower.x);
	CHECK(kCurtainSolids[0].upper.x==kBreachBay.lower.x && kCurtainSolids.back().lower.x==kBreachBay.upper.x);
	constexpr Point breachCenter{kBreachX,kCourtY,kFrontZ};
	for (const auto& span:kCurtainSolids) CHECK(!InsidePlanar(breachCenter,span));
	// Map shape only: this checks the reserved ground approaches and spawn
	// clearance from the seam. It does not execute any native collision.
	for (float z=kFrontOuterZ-1.5f; z<=kFrontInnerZ+1.5f; z+=.125f)
		for (float offset:{-.96f,-.32f,.32f,.96f}) CHECK(FlatWallAnchor({kBreachX+offset,kCourtY,z}));
	for (unsigned row=0; row<kTerrainResolution; ++row) for(unsigned col=0; col<kTerrainResolution; ++col) {
		const float x=col*kFieldSpacing-kFieldHalfSpan, z=row*kFieldSpacing-kFieldHalfSpan;
		CHECK(std::fabs(SampleTerrainTriangle(x,z)-AuthoredHeight(x,z))<.0001f);
		const auto w=SurfaceWeights(x,z);
		CHECK(std::isfinite(w.grass) && w.grass>=0 && w.compactedTrack>=0 && w.exposedStone>=0 && w.courtSetts>=0);
		CHECK(std::fabs(w.grass+w.compactedTrack+w.exposedStone+w.courtSetts-1.f)<.0001f);
	}
	for(float z=-63; z<-31; z+=.25f)
		CHECK(SampleTerrainTriangle(-.5f,z+.25f)-SampleTerrainTriangle(-.5f,z) <= .051f);
	for(const auto& route:kClimbingRoutes) {
		CHECK(FlatWallAnchor(route.foot) && FlatWallAnchor(route.staging));
		CHECK(route.crest.y>=kWallWalkY && route.crest.z<kFrontOuterZ-.34f);
		CHECK(route.clearExit.y==kWallWalkY && (InsidePlanar(route.clearExit,kCurtainSolids[6]) || InsidePlanar(route.clearExit,kCurtainSolids[7])));
	}
	for(const auto& room:kRooms) {
		CHECK(room.width>=1.8f && room.inside.upper.y-room.inside.lower.y>=2.70f);
		CHECK(InsidePlanar(room.door,room.inside) && FlatWallAnchor(room.door));
		for (const float lateral:{-.38f,0.f,.38f}) {
			const auto path=IsekaiCastleInterior::RoomPassage(room,lateral);
			CHECK(!InsidePlanar(path.outside,room.inside) && InsidePlanar(path.inside,room.inside));
			CHECK(FlatWallAnchor(path.outside) && FlatWallAnchor(path.inside));
		}
	}
	CHECK(IsekaiCastleInterior::Validate());
	const auto roster=IsekaiCastleBattle::BuildRoster(IsekaiCastleBattle::Side::Attackers);
	for(std::size_t i=0; i<roster.size(); ++i) {
		const auto p=SpawnFeet(roster[i]);
		CHECK(InField(p.x,p.z) && std::isfinite(p.y));
		if(p.y==kWallWalkY) {
			bool hasDeck=false;
			for(const auto& span:kCurtainSolids) hasDeck=hasDeck || (span.upper.y==p.y && InsidePlanar(p,span));
			CHECK(hasDeck && (p.x+.375f < kBreachBay.lower.x || p.x-.375f > kBreachBay.upper.x ||
				p.z+.375f < kFrontOuterZ || p.z-.375f > kFrontInnerZ));
		} else CHECK(FlatWallAnchor(p));
		for(std::size_t j=0;j<i;++j) {
			const auto b=SpawnFeet(roster[j]);
			const float dx=p.x-b.x, dz=p.z-b.z;
			CHECK(std::fabs(p.y-b.y)>=kPlayerMeters || dx*dx+dz*dz>.70f*.70f);
		}
	}
	if(argc==2) { std::ofstream asset(argv[1],std::ios::binary); CHECK(asset.good()); DrawAuthorDiagram(asset); asset.flush(); CHECK(asset.good()); }
	std::cout << "Cloudbreak Castle layout: " << checks << " offline layout assertions. No scene started.\n";
}
