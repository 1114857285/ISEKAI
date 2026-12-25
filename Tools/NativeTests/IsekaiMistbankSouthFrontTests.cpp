#include "../../IsekaiCastleSceneGeometry.h"
#include "../../IsekaiCastleCinderDeployment.h"
#include "../../IsekaiCastleLadderApronRoute.h"
#include "../../IsekaiHighridgeWatchPosts.h"
#include "../../IsekaiHighridgeLadderShelter.h"
#include "../../IsekaiMistbankBoltRelief.h"
#include "../../IsekaiMistbankExteriorRecovery.h"
#include "../../IsekaiCastleGroundAssaultApproach.h"
#include "../../IsekaiCastleBattleDirector.h"

#include <cstdio>
#include <cstdlib>
#include <memory>

namespace {
using namespace IsekaiCastleMap;
using IsekaiSiegeTestMaps::Map;
using IsekaiSiegeTestMaps::TriangleHeight;
using IsekaiCastleBattle::Side;
unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { \
	std::fprintf(stderr,"Mistbank frontage line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); \
} } while(false)

template<class Primitive>
Bounds LocalBox(const Primitive& p) {
	const Point a{p.position.x-kWorldOriginX,p.position.y,p.position.z-kWorldOriginZ};
	return {{a.x-p.scale.x*.5f,a.y-p.scale.y*.5f,a.z-p.scale.z*.5f},
		{a.x+p.scale.x*.5f,a.y+p.scale.y*.5f,a.z+p.scale.z*.5f}};
}
std::optional<float> EntryFraction(Point from,Point to,Bounds box) {
	float start=0.f,end=1.f;
	const auto axis=[&](float a,float b,float low,float high) {
		if (a==b) return a>=low && a<=high;
		const auto t0=(low-a)/(b-a),t1=(high-a)/(b-a);
		start=(std::max)(start,(std::min)(t0,t1));
		end=(std::min)(end,(std::max)(t0,t1));
		return start<=end;
	};
	if (!axis(from.x,to.x,box.lower.x,box.upper.x) || !axis(from.y,to.y,box.lower.y,box.upper.y) ||
		!axis(from.z,to.z,box.lower.z,box.upper.z)) return {};
	return start;
}
bool Hits(Point from,Point to,Bounds box) { return EntryFraction(from,to,box).has_value(); }

void VerifyExteriorRecovery(const GameplayTestLevelDesc& city) {
	namespace Exterior=IsekaiMistbankExteriorRecovery;
	LadderApronRoute::Obstacles apron{};
	AppendFieldScreens(apron,Map::City);
	auto guide=std::make_unique<Exterior::Guide>(Exterior::Obstacles(apron));
	std::vector<Bounds> allCurtains;
	for (const auto& piece:city.primitives) {
		const auto name=std::string_view(piece.name);
		if (piece.hasCollider && piece.colliderRole==PhysicsColliderRole::Wall &&
			((name.rfind("SiegeTest.Curtain.",0)==0 && name.find(".Stone")!=std::string_view::npos) ||
			 name.rfind("SiegeTest.Corner.",0)==0 || name.rfind("Mistbank.SouthCurtainFoot.",0)==0 ||
			 name.rfind("Mistbank.GateFoot.",0)==0))
			allCurtains.push_back(LocalBox(piece));
	}
	CHECK(allCurtains.size()>=29u);
	const auto onGround=[](float x,float z) {return Point{x,TriangleHeight(Map::City,x,z),z};};
	LadderApronRoute finalApron(apron);
	for (auto end:Exterior::ApronEnds()) {
		CHECK(end && OnGuardRecoveryFrontage(*end) && !Exterior::OutsideApproach(*end));
		CHECK(PlanGuardReentry(*end,true,true,false,apron,finalApron));
		CHECK(PlanGuardReentry(*end,true,false,true,apron,finalApron));
		CHECK(!PlanGuardReentry(*end,true,false,false,apron,finalApron));
	}
	for (const auto start:{onGround(-147.f,-9.f),onGround(151.f,-7.f),onGround(-192.f,148.f),
		onGround(192.f,180.f),onGround(-86.f,321.f),onGround(99.f,331.f),
		onGround(-94.f,-28.f),onGround(96.f,-29.f)}) {
		CHECK(Exterior::OutsideApproach(start));
		CHECK(!PlanGuardReentry(start,true,true,true,apron,finalApron)); // original 64 m front cannot start this route
		CHECK(!Exterior::Next(*guide,start,true,false));
		CHECK(!Exterior::Next(*guide,start,false,true));
		const auto home=kClimbingRoutes[0].clearExit; // control: moving directly home ignores the real curtain
		if (start.z>50.f) {
			CHECK(std::any_of(allCurtains.begin(),allCurtains.end(),[&](auto b) {
				return GatePathHits(start,home,b,Exterior::Guide::Clearance);
			}));
		}
		auto feet=start;
		for (unsigned n=0;n<20u && !OnGuardRecoveryFrontage(feet);++n) {
			const auto next=Exterior::Next(*guide,feet,true,true);
			CHECK(next);
			const float length=std::hypot(next->x-feet.x,next->z-feet.z);
			CHECK(length>.015f);
			for (const auto& box:allCurtains)
				if (box.lower.y<=kCourtY && box.upper.y>kCourtY)
					CHECK(!GatePathHits(feet,*next,box,Exterior::Guide::Clearance));
			const auto slices=static_cast<unsigned>(std::ceil(length/kFieldSpacing))*2u;
			auto last=feet;
			for (unsigned i=1;i<=slices;++i) {
				const float t=static_cast<float>(i)/static_cast<float>(slices);
				const auto p=onGround(Blend(feet.x,next->x,t),Blend(feet.z,next->z,t));
				CHECK(Exterior::Domain{}.Contains(p,Exterior::Guide::Clearance));
				CHECK(!IsekaiMistbankDistrict::Inside(p));
				const float rise=p.y-last.y;
				if (rise>.38f || rise<-.42f)
					std::fprintf(stderr,"Exterior terrain %.2f,%.2f,%.2f toward %.2f,%.2f,%.2f: step %.3f at %.2f,%.2f\n",
						feet.x,feet.y,feet.z,next->x,next->y,next->z,p.y-last.y,p.x,p.z);
				CHECK(rise<=.38f && rise>=-.42f); // existing siege motor's asymmetric step limits
				last=p;
			}
			feet=last;
		}
		CHECK(OnGuardRecoveryFrontage(feet));
		CHECK(PlanGuardReentry(feet,true,true,true,apron,finalApron));
	}
	{
		using namespace IsekaiCastleBattle;
		const auto roster=BuildRoster(Side::Defenders);
		const auto infantry=std::find_if(roster.begin(),roster.end(),[](const auto& slot) {
			return slot.side==Side::Attackers && slot.zone==Zone::Gate && slot.role==Role::Assault && !slot.player;
		});
		CHECK(infantry!=roster.end());
		std::optional<Point> reserveRam;
		for (const auto& member:roster) if ((reserveRam=GateRamReserveCrewPost(member))) break;
		CHECK(reserveRam && LadderApronRoute::OnApron(*reserveRam));
		const auto ladderCrew=std::find_if(roster.begin(),roster.end(),[](const auto& slot) {
			return slot.side==Side::Attackers && slot.zone==Zone::West && slot.role==Role::EngineCrew && !slot.player;
		});
		CHECK(ladderCrew!=roster.end());
		const auto reserveLadder=LadderSpareCrewPost(*ladderCrew,0u,kClimbingRoutes[0].staging);
		CHECK(LadderApronRoute::OnApron(reserveLadder));
		for (const auto start:{onGround(-192.f,148.f),onGround(99.f,331.f)}) {
			CHECK(Exterior::NeedsAttackHandoff(Map::City,start));
			CHECK(!Exterior::NeedsAttackHandoff(Map::Castle,start) && !Exterior::NeedsAttackHandoff(Map::Original,start));
			GroundAssaultIntent old{};
			CHECK(!GuideGroundAssault(Approach::Gate,*infantry,start,true,false,apron,finalApron,old));
			const auto westernQueue=LadderQueueTarget(LadderQueueAnchor(kClimbingRoutes[0],true),0,0.f,true);
			CHECK(std::any_of(allCurtains.begin(),allCurtains.end(),[&](const auto& b) {
				return GatePathHits(start,westernQueue,b,Exterior::Guide::Clearance);
			}));
			for (const auto post:{*reserveRam,reserveLadder}) {
				CHECK(std::any_of(allCurtains.begin(),allCurtains.end(),[&](const auto& b) {
					return GatePathHits(start,post,b,Exterior::Guide::Clearance);
				}));
				const auto next=Exterior::Next(*guide,start,true,true); // local reserve order already owns its post
				CHECK(next && std::none_of(allCurtains.begin(),allCurtains.end(),[&](const auto& b) {
					return GatePathHits(start,*next,b,Exterior::Guide::Clearance);
				}));
			}
			const auto join=[&](Point feet,bool terrain,AssaultRoutes routes,bool bowCover=false) {
				if (!Exterior::NeedsAttackHandoff(Map::City,feet)) return std::optional<Point>{};
				return Exterior::Next(*guide,feet,terrain,Exterior::HasAttackHandoffDuty(AssignOutsideEntry(*infantry,routes),bowCover));
			};
			CHECK(!join(start,true,{}));
			CHECK(join(start,true,{},true)); // displaced cover archer still owns a bow post
			for (const auto expected:{Approach::Gate,Approach::Rubble,Approach::WestLadder,Approach::EastLadder}) {
				AssaultRoutes r{};
				r.verified.gateOpen=expected==Approach::Gate;
				r.verified.rubbleOpen=expected==Approach::Rubble;
				if (expected==Approach::WestLadder || expected==Approach::EastLadder) {
					const auto lane=static_cast<std::size_t>(expected);
					r.planned.ladderGear[lane]=r.verified.ladderGear[lane]=true;
				}
				CHECK(AssignOutsideEntry(*infantry,r)==expected && !join(start,false,r));
				auto feet=start;
				for (unsigned leg=0;leg<20u && Exterior::NeedsAttackHandoff(Map::City,feet);++leg) {
					const auto next=join(feet,true,r);
					CHECK(next && !IsekaiMistbankDistrict::Inside(*next));
					CHECK(std::none_of(allCurtains.begin(),allCurtains.end(),[&](const auto& b) {
						return GatePathHits(feet,*next,b,Exterior::Guide::Clearance);
					}));
					feet=onGround(next->x,next->z);
				}
				CHECK(LadderApronRoute::OnApron(feet) && !join(feet,true,r));
				CHECK(AssignOutsideEntry(*infantry,r)==expected); // route/ownership never rewritten by the outer leg
				GroundAssaultIntent inbound{};
				if (r.verified.gateOpen || r.verified.rubbleOpen)
					CHECK(GuideGroundAssault(expected,*infantry,feet,r.verified.gateOpen,r.verified.rubbleOpen,apron,finalApron,inbound));
			}
		}
	}
	const auto remoteStart=onGround(-190.f,70.f);
	const auto block=[](Point p) {return Bounds{{p.x-1.f,p.y,p.z-1.f},{p.x+1.f,p.y+2.f,p.z+1.f}};};
	apron[0]=block(*Exterior::ApronEnds()[0]);
	CHECK(guide->UpdateObstacles(Exterior::Obstacles(apron)) && Exterior::Next(*guide,remoteStart,true,true));
	apron[1]=block(*Exterior::ApronEnds()[1]);
	CHECK(guide->UpdateObstacles(Exterior::Obstacles(apron)) && !Exterior::Next(*guide,remoteStart,true,true));
	CHECK(!Exterior::Next(*guide,onGround(0.f,123.f),true,true));
	CHECK(!Exterior::Next(*guide,onGround(220.f,123.f),true,true));
}

void VerifyBoltRelief(const GameplayTestLevelDesc& city) {
	using namespace IsekaiMistbankBoltRelief;
	using IsekaiCastleBattle::StationOperatorFooting;
	using IsekaiHighridgeBatteryRelief::VacatesStation;
	const Wall::WalkCourse intact(false),breached(true);
	const auto realFloor=[&](Point p) -> std::string_view {
		const Point top{p.x,p.y+.16f,p.z},bottom{p.x,p.y-.14f,p.z};
		std::string_view name{};
		float first=2.f;
		for (const auto& part:city.primitives) {
			if (!part.hasCollider || part.colliderRole==PhysicsColliderRole::Trigger) continue;
			const auto hit=EntryFraction(top,bottom,LocalBox(part));
			if (!hit || *hit>=first) continue;
			first=*hit;
			name=part.colliderRole==PhysicsColliderRole::Ground ? part.name : std::string_view{};
		}
		return name;
	};
	const auto native=[](Point p,bool owned=true) { return StationOperatorFooting{true,true,owned,p.y,p.y,1.f}; };
	CHECK(UsesRoute(Map::City,true) && !UsesRoute(Map::City,false) &&
		!UsesRoute(Map::Castle,true) && !UsesRoute(Map::Original,true));
	CHECK(realFloor(kSeat)==kFixedBoltSite.deckName);
	for (auto point:kEntries) CHECK(realFloor(point)==kFixedBoltSite.deckName && OnOperatingSpan(point));
	for (Point start:{Point{4.9f,kWallWalkY,-1.80f},Point{10.9f,kWallWalkY,-1.80f}}) {
		CHECK(realFloor(start)==kFixedBoltSite.deckName);
		CHECK(GatePathHits(start,kSeat,kHull,kClear)); // straight arrival tries to cross the launcher
		const auto route=Plan(intact,start,native(start),true,true);
		CHECK(route.connection==Connection::Connected && route.meters>Meters(start,kSeat));
		float meters=0.f;
		for (unsigned leg=0;leg<6 && Meters(start,kSeat)>.001f;++leg) {
			const auto hop=Plan(intact,start,native(start),true,true);
			CHECK(hop.connection==Connection::Connected && !GatePathHits(start,hop.next,kHull,kClear));
			for (unsigned i=0;i<=8;++i) {
				const float t=static_cast<float>(i)/8.f;
				CHECK(realFloor({Blend(start.x,hop.next.x,t),kWallWalkY,Blend(start.z,hop.next.z,t)})==kFixedBoltSite.deckName);
			}
			meters+=Meters(start,hop.next);
			start=hop.next;
		}
		CHECK(Meters(start,kSeat)<.001f && std::fabs(meters-route.meters)<.001f);
	}
	const Point farSide{kBreachBay.lower.x-1.8f,kWallWalkY,kFrontZ};
	CHECK(!realFloor(farSide).empty() && realFloor(farSide)!=kFixedBoltSite.deckName);
	CHECK(Plan(intact,farSide,native(farSide),true,false).connection==Connection::Connected);
	const auto disconnected=Plan(breached,farSide,native(farSide),true,false);
	CHECK(disconnected.connection==Connection::NoLocalRoute && VacatesStation(disconnected,true,false));
	CHECK(!VacatesStation(disconnected,true,true)); // interruption still belongs to the windup
	const auto wrongDeck=Plan(intact,kSeat,native(kSeat),false,false);
	CHECK(wrongDeck.connection==Connection::OffDeck && VacatesStation(wrongDeck,true,false));
	const auto missing=Plan(intact,kSeat,native(kSeat,false),true,true);
	CHECK(missing.connection==Connection::Unobserved && !VacatesStation(missing,true,false) &&
		VacatesStation(missing,false,false)); // no owner observation is not a verified fall
	const Point unmodeled{kSeat.x,kSeat.y,kOperatingDeck.upper.z+9.f};
	const auto unknown=Plan(intact,unmodeled,native(unmodeled),true,false);
	CHECK(unknown.connection==Connection::Unobserved && !VacatesStation(unknown,true,false));
	CHECK(Plan(intact,unmodeled,native(unmodeled),true,true).connection==Connection::Unobserved);
	unsigned localEngineers=0;
	for (const auto slot:IsekaiCastleBattle::BuildRoster(Side::Defenders)) {
		if (!IsekaiCastleBattle::IsLocalRelief(slot,Side::Defenders,Zone::Gate) || slot.formationIndex==3) continue;
		const auto point=IsekaiHighridgeWatchPosts::DeploymentFeet(Map::City,slot);
		const auto name=realFloor(point);
		const auto route=Plan(intact,point,native(point,!name.empty()),IsekaiMistbankDefenseBattery::NamedDeck(name),
			name==kFixedBoltSite.deckName);
		if (route.connection==Connection::Connected) ++localEngineers;
	}
	CHECK(localEngineers>0); // actual roster can fill a vacated gun without creating actors
}

void VerifyOperatingSurfaces(const GameplayTestLevelDesc& city) {
	using namespace IsekaiCastleBattle;
	for (const auto& site:{FixedStationSite{kGateRam,kGateRamSeat,nullptr},kFixedCinderSite,
		kFixedBoltSite,IsekaiMistbankDefenseBattery::kSite}) {
		const auto p=site.operatorFeet;
		const Point start{p.x,p.y+.16f,p.z},end{p.x,p.y-.14f,p.z};
		const float terrain=TriangleHeight(Map::City,p.x,p.z);
		float first=(terrain<=start.y && terrain>=end.y) ? (start.y-terrain)/.30f : 2.f;
		bool ground=first<=1.f;
		std::string_view owner{};
		for (const auto& part:city.primitives) {
			if (!part.hasCollider || part.colliderRole==PhysicsColliderRole::Trigger) continue;
			const auto entry=EntryFraction(start,end,LocalBox(part));
			if (!entry || *entry>=first) continue;
			first=*entry;
			owner=part.name;
			ground=part.colliderRole==PhysicsColliderRole::Ground;
		}
		const bool expected=site.deckName ? owner==site.deckName : owner.empty();
		const auto read=[&]{return CanUseStationFooting({first<=1.f,ground,expected,p.y,Blend(start.y,end.y,first),1.f});};
		CHECK(CheckStationOperatorAccess(Map::City,true,read)==StationOperatorAccess::Ready);
		CHECK(CheckStationOperatorAccess(Map::City,true,[]{return false;})==StationOperatorAccess::WrongFooting);
		if (!site.deckName) for (const auto& d:{Point{.10f,0.f,0.f},Point{0.f,0.f,.10f}})
			CHECK(std::fabs(terrain-TriangleHeight(Map::City,p.x+d.x,p.z+d.z))<.05f);
	}
}

void VerifyTerrainAndWorks(const GameplayTestLevelDesc& map) {
	using namespace IsekaiMistbankSouthFront;
	CHECK(!IsekaiSiegeTestMaps::UsesCampCinder(Map::Original) && IsekaiSiegeTestMaps::UsesCampCinder(Map::Castle) &&
		IsekaiSiegeTestMaps::UsesCampCinder(Map::City));
	for (const auto& slot:IsekaiCastleBattle::BuildRoster(Side::Attackers)) {
		if (slot.side!=Side::Attackers || slot.formation!=Formation::EngineDetail || slot.zone!=Zone::Gate ||
			slot.formationIndex!=IsekaiCastleBattle::kArcCrewSlot) continue;
		const auto a=IsekaiHighridgeWatchPosts::DeploymentFeet(Map::City,slot);
		const auto b=IsekaiHighridgeWatchPosts::DeploymentFeet(Map::Castle,slot);
		const auto original=IsekaiHighridgeWatchPosts::DeploymentFeet(Map::Original,slot);
		CHECK(a.x==kCinderTrackX && a.z==kCinderCampZ+kCinderTowOffsetZ && a.x==b.x && a.z==b.z);
		CHECK(original.z!=a.z);
	}
	unsigned stoneBases=0,coverBoards=0;
	for (const auto& part:map.primitives) {
		const auto id=std::string_view(part.name);
		if (id.rfind("Mistbank.SouthCurtainFoot.",0)!=0 && id.rfind("Mistbank.GateFoot.",0)!=0 &&
			id.rfind("Mistbank.FieldScreen.",0)!=0) continue;
		CHECK(part.colliderRole==PhysicsColliderRole::Wall && !part.hasRenderable);
		CHECK(std::any_of(map.staticVisuals.begin(),map.staticVisuals.end(),[&](const auto& v){return v.name==part.name;}));
		const auto h=LocalBox(part);
		if (id.rfind("Mistbank.FieldScreen.",0)==0) ++coverBoards;
		else ++stoneBases;
		for (float axis:{kRamLaneX,kClimbingRoutes[0].foot.x,kClimbingRoutes[1].foot.x})
			CHECK(!GatePathHits({axis,0.f,kRamCampZ},{axis,0.f,kGateRam.origin.z},h,2.4f));
		CHECK(!GatePathHits({kCinderTrackX,0.f,kCinderCampZ},{kCinderTrackX,0.f,kGateArc.origin.z},h,2.4f));
		for (const float axis:kGateApproachLanes)
			CHECK(!GatePathHits({axis,0,kGateMergeZ},{axis,0,kGateCourtExitZ},h,LadderApronRoute::Clearance));
		for (const float offset:kVerifiedBreachLanes)
			CHECK(!GatePathHits({kBreachX+offset,0,-6.f},{kBreachX+offset,0,3.f},h,LadderApronRoute::Clearance));
		for (int side:{-1,1}) for (float offset:{-kWalkWidth*.5f,0.f,kWalkWidth*.5f})
			CHECK(!GatePathHits({44.f*side,0,kWalkAxisZ+offset},{131.f*side,0,kWalkAxisZ+offset},h,LadderApronRoute::Clearance));
	}
	CHECK(stoneBases==2+kFootStations.size()*4 && coverBoards==10);
	for (int side:{-1,1}) {
		for (float x:{77.f,85.5f,94.f,116.f}) {
			const float worldX=side*x,z=DryDitchAxis(worldX);
			CHECK(DitchCut(worldX,z)>.95f);
			CHECK(TriangleHeight(Map::City,worldX,z)+1.10f<TriangleHeight(Map::City,worldX,kWalkAxisZ));
		}
		for (float cross:kCrossings) {
			const float x=side*cross,from=DryDitchAxis(x)-6.f;
			CHECK(DitchCut(x,DryDitchAxis(x))==0.f);
			for (float z=from;z<kWalkAxisZ;z+=.3f)
				CHECK(std::fabs(TriangleHeight(Map::City,x,z+.3f)-TriangleHeight(Map::City,x,z))<.13f);
		}
		for (float x=54.f;x<126.f;x+=.4f) for(float offset:{-1.0f,0.f,1.0f}) {
			const float rise=std::fabs(TriangleHeight(Map::City,side*x,kWalkAxisZ+offset)-
				TriangleHeight(Map::City,side*(x+.4f),kWalkAxisZ+offset));
			if (rise>=.085f) std::fprintf(stderr,"Foot path x=%.3f z=%.3f 40cm rise=%.4f\n",side*x,kWalkAxisZ+offset,rise);
			CHECK(rise<.085f);
		}
	}
	const auto sameTerrain=[&](const WorkTrackPose& pose,WorkTrack track) {
		for (const auto& s:WorkTrackGroundSites(pose.feet,track))
			CHECK(std::fabs(TriangleHeight(Map::City,s.x,s.z)-SampleTerrainTriangle(s.x,s.z))<.0001f);
		return true;
	};
	CHECK(InspectRamRoute([&](auto pose){return sameTerrain(pose,kRamTrack);},[](auto,auto){return 0u;}).Passed());
	const auto& route=kMistbankCinderRoute;
	CHECK(CinderTrackPassed(InspectCinderTrack(route,[&](auto pose){return sameTerrain(pose,kCinderTrack);},[](auto,auto){return 0u;})));
	const auto camp=route.Pose(0.f);
	CHECK(!CinderCanFire(CinderDeployment::March));
	CHECK(!AdvanceCinder(route,CinderDeployment::March,0.f,true,false,.05f));
	const auto depart=AdvanceCinder(route,CinderDeployment::March,0.f,true,true,.05f);
	CHECK(depart && depart->pose.feet.z>camp.feet.z && depart->pose.feet.x==camp.feet.x);
	const auto arrived=AdvanceCinder(route,CinderDeployment::March,route.Length()-.01f,true,true,.05f);
	CHECK(arrived && CinderAtDock(arrived->pose.feet,arrived->pose.pitch) && CinderCanFire(arrived->state));
	for (const auto& link:kClimbingRoutes)
		for (float z=kLadderCampZ;z<=link.foot.z;z+=.25f) {
			const auto pose=MarchPose(link.foot.x,z,kLadderTrack);
			CHECK(pose && sameTerrain(*pose,kLadderTrack));
		}
}

void VerifyCover(const GameplayTestLevelDesc& city,const GameplayTestLevelDesc& castle) {
	CHECK(FieldScreenCount(Map::City)==4 && FieldScreenCount(Map::Castle)==4 && FieldScreenCount(Map::Original)==2);
	CHECK(std::none_of(castle.primitives.begin(),castle.primitives.end(),[](const auto& part){
		return part.name.rfind("Mistbank.FieldScreen.",0)==0 || part.name.rfind("Mistbank.GateFoot.",0)==0 ||
			part.name.rfind("Mistbank.SouthCurtainFoot.",0)==0;
	}));
	LadderApronRoute::Obstacles blocks{};
	blocks[2]=kGateArc.Footprint(); blocks[3]=kGateRam.Footprint();
	AppendFieldScreens(blocks,Map::City);
	LadderApronRoute guide(blocks);
	for (const auto& screen:kMistbankFootScreens) {
		for (const auto& witness:FieldScreenShotWitness(screen)) {
			unsigned panels=0;
			for (const auto& part:city.primitives)
				if (part.name.rfind(std::string(screen.id)+".Panel.",0)==0 && Hits(witness.from,witness.to,LocalBox(part))) ++panels;
			CHECK(panels==(witness.panel ? 1u : 0u));
		}
		const auto floor=FieldScreenShelter(screen);
		CHECK(std::fabs(TriangleHeight(Map::City,floor.x,floor.z)-floor.y)<.001f);
		for (int side:{-1,1}) {
			const auto bypass=FieldScreenBypass(screen,side);
			CHECK(!GatePathHits(bypass[0],bypass[1],FieldScreenFootprint(screen),LadderApronRoute::Clearance));
			CHECK(guide.Next(bypass[0],bypass[1]));
		}
		const auto p=FieldScreenBase(screen);
		const Point oldLine{p.x,p.y,p.z-2.f},toward{p.x,p.y,p.z+2.f};
		CHECK(GatePathHits(oldLine,toward,FieldScreenFootprint(screen),LadderApronRoute::Clearance));
		const auto around=guide.Next(oldLine,toward);
		CHECK(around && around->x!=toward.x);
	}
}

void VerifyFrontageAssetReplacement(const GameplayTestLevelDesc& fallback) {
	const auto both=Geometry::Describe(Map::City,{true,true});
	const auto walls=Geometry::Describe(Map::City,{true,false});
	const auto boards=Geometry::Describe(Map::City,{false,true});
	const auto equalXYZ=[](auto a,auto b) { return a.x==b.x && a.y==b.y && a.z==b.z; };
	const auto matches=[](std::string_view a,std::string_view prefix) { return a.rfind(prefix,0)==0; };
	const auto isCurtain=[&](std::string_view name) {
		return matches(name,"Cloudbreak.Curtain.") || matches(name,CourtTreadPrefix(1)) || matches(name,CourtTreadPrefix(2));
	};
	const auto isBoard=[&](std::string_view name) {
		return matches(name,"Mistbank.FieldScreen.");
	};
	const auto draws=[](const GameplayTestLevelDesc& desc,std::string_view name) {
		return std::any_of(desc.staticVisuals.begin(),desc.staticVisuals.end(),[&](const auto& v){return v.name==name;});
	};
	CHECK(both.primitives.size()==fallback.primitives.size() && walls.primitives.size()==fallback.primitives.size() &&
		boards.primitives.size()==fallback.primitives.size());
	for (std::size_t i=0;i<fallback.primitives.size();++i) {
		const auto& a=fallback.primitives[i];
		for (const auto* candidate:{&both,&walls,&boards}) {
			const auto& b=candidate->primitives[i];
			CHECK(a.name==b.name && a.colliderRole==b.colliderRole && a.hasCollider==b.hasCollider &&
				equalXYZ(a.position,b.position) && equalXYZ(a.scale,b.scale));
		}
	}
	unsigned curtainCount=0,boardCount=0;
	for (const auto& v:fallback.staticVisuals) {
		const bool curtain=isCurtain(v.name),board=isBoard(v.name);
		curtainCount+=curtain;
		boardCount+=board;
		CHECK(draws(both,v.name)==(!curtain && !board));
		CHECK(draws(walls,v.name)==!curtain && draws(boards,v.name)==!board);
	}
	CHECK(curtainCount==12u+2u*kCourtStairSteps && boardCount==14u);
	CHECK(both.staticVisuals.size()+curtainCount+boardCount==fallback.staticVisuals.size());
	VerifyCover(both,Geometry::Describe(Map::Castle));
	for (const auto map:{Map::Original,Map::Castle}) {
		const auto normal=Geometry::Describe(map),other=Geometry::Describe(map,{true,true});
		CHECK(normal.staticVisuals.size()==other.staticVisuals.size());
		for (std::size_t i=0;i<normal.staticVisuals.size();++i) CHECK(normal.staticVisuals[i].name==other.staticVisuals[i].name);
	}
}

void VerifyQueueShelter(const GameplayTestLevelDesc& city) {
	using namespace IsekaiHighridgeLadderShelter;
	using namespace IsekaiCastleBattle;
	CHECK(!QueueScreen(Map::Original,0) && !QueueScreen(Map::City,2));
	LadderApronRoute::Obstacles blocks{};
	blocks[2]=kGateArc.Footprint(); blocks[3]=kGateRam.Footprint();
	AppendFieldScreens(blocks,Map::City);
	LadderApronRoute guide(blocks);
	const Actor retired{52,2},current{52,3},alternate{53,1};
	const std::array<Actor,4> reports{retired,retired,current,alternate};
	unsigned sourceReads=0;
	CHECK(FirstUsableShelterEvidence(reports,[&](Actor source)->std::optional<bool> {
		++sourceReads;
		if (source==retired) return {};
		return source==current;
	}) && sourceReads==2); // dead old generation skipped, duplicates never traced
	sourceReads=0;
	CHECK(!FirstUsableShelterEvidence(reports,[&](Actor source)->std::optional<bool> {
		++sourceReads;
		if (source==retired) return {};
		return source==alternate;
	}) && sourceReads==2); // live but insufficient protection does not fall through
	CHECK(!FirstUsableShelterEvidence({},[](Actor) { return std::optional<bool>{true}; }));
	CHECK(CanRecordCityPlayerArrow(Map::City,true,true,true,42,40,41));
	CHECK(!CanRecordCityPlayerArrow(Map::City,false,true,true,42,40,41)); // climbers are a separate threat system
	CHECK(!CanRecordCityPlayerArrow(Map::City,true,false,true,42,40,41)); // not this visit's defending player
	CHECK(!CanRecordCityPlayerArrow(Map::City,true,true,false,42,40,41)); // magic may share the same action id
	CHECK(!CanRecordCityPlayerArrow(Map::City,true,true,true,40,40,0)); // player generation may survive a visit
	CHECK(!CanRecordCityPlayerArrow(Map::City,true,true,true,42,39,42)); // duplicate impact
	CHECK(!CanRecordCityPlayerArrow(Map::City,true,true,true,41,40,42)); // slow older shot cannot replace the newer lane
	CHECK(!CanRecordCityPlayerArrow(Map::Castle,true,true,true,42,40,41));
	CHECK(!CanRecordCityPlayerArrow(Map::Original,true,true,true,42,40,41));
	const Point firingFootprint{29.f,kWallWalkY,kFrontZ};
	CHECK(PlayerArrowLineCurrent(firingFootprint,firingFootprint,.45f,.35f));
	CHECK(PlayerArrowLineCurrent({29.1f,kWallWalkY,kFrontZ+.15f},firingFootprint,.45f,.35f));
	CHECK(!PlayerArrowLineCurrent({29.6f,kWallWalkY,kFrontZ},firingFootprint,.45f,.35f));
	CHECK(!PlayerArrowLineCurrent({29.f,kWallWalkY,kFrontZ+.40f},firingFootprint,.45f,.35f));
	CHECK(!PlayerArrowLineCurrent({29.f,kWallWalkY-1.f,kFrontZ},firingFootprint,.45f,.35f));
	CHECK(!PlayerArrowLineCurrent(firingFootprint,firingFootprint,0.f,.35f));
	CHECK(!PlayerArrowLineCurrent(firingFootprint,firingFootprint,.45f,std::numeric_limits<float>::infinity()));
	for (std::size_t wing=0;wing<2;++wing) {
		const auto* screen=QueueScreen(Map::City,wing);
		CHECK(screen==&kMistbankFootScreens[wing] && QueueScreen(Map::Castle,wing)==&kHighridgeFootScreens[wing]);
		const auto shelter=FieldScreenShelter(*screen);
		CHECK(CityGroundThreatWing(Map::City,shelter,true,{true,true})==wing);
		CHECK(!CityGroundThreatWing(Map::City,shelter,false,{true,true}));
		CHECK(!CityGroundThreatWing(Map::City,shelter,true,{wing!=0,wing!=1}));
		CHECK(!CityGroundThreatWing(Map::Castle,shelter,true,{true,true}));
		CHECK(!CityGroundThreatWing(Map::City,{shelter.x,shelter.y,kLadderCampZ},true,{true,true}));
		CHECK(!CityGroundThreatWing(Map::City,{shelter.x,kWallWalkY,kFrontZ},true,{true,true}));
		CHECK(!InLocalQueue(Map::City,wing^1u,shelter));
		CHECK(!Covers(*screen,true,true,std::string(kHighridgeFootScreens[wing].id)+".Panel.1"));
		CHECK(!Covers(*screen,true,true,std::string(screen->id)+".Foot.0"));
		CHECK(!Covers(*screen,false,true,std::string(screen->id)+".Panel.1"));
		CHECK(!CanOffer(true,true,true)&&!CanOffer(false,false,true)&&CanOffer(true,false,true));
		Seat seat;
		const Actor a{5,2},b{8,1},reused{5,3};
		seat.Refresh(a); seat.EndStep();
		CHECK(seat.Allows(a)&&!seat.Allows(b)&&!seat.Allows(reused));
		seat.EndStep(); // no current qualified order: promotion, threat loss, off-lane, etc.
		CHECK(seat.Allows(b)&&seat.Allows(reused));

		unsigned connectedWaiters=0;
		const auto staging=LadderQueueAnchor(kClimbingRoutes[wing],true);
		for (unsigned rank=0;rank<48;++rank) {
			const auto p=LadderQueueTarget(staging,rank,0.f,true);
			if (InLocalQueue(Map::City,wing,p)&&guide.Next(p,shelter)&&guide.Next(shelter,p)) ++connectedWaiters;
		}
		CHECK(connectedWaiters>1);

		unsigned connectedBows=0;
		for (const auto& slot:BuildRoster(Side::Defenders)) {
			if (!HasAssaultBowPost(slot)) continue;
			const auto post=AssaultBowPost(slot);
			const auto here=CityAssaultBowShelterWing(Map::City,slot,post,true,true);
			if (slot.zone==Zone::Gate) { CHECK(!here); continue; }
			if (AssaultBowWing(slot)!=wing) { CHECK(here!=wing); continue; }
			CHECK(here==wing);
			CHECK(!CityAssaultBowShelterWing(Map::City,slot,post,false,true));
			CHECK(!CityAssaultBowShelterWing(Map::City,slot,post,true,false));
			CHECK(!CityAssaultBowShelterWing(Map::Castle,slot,post,true,true));
			CHECK(!CityAssaultBowShelterWing(Map::City,slot,{post.x,post.y,kLadderCampZ},true,true));
			CHECK(!CityAssaultBowShelterWing(Map::City,slot,{post.x,kWallWalkY,post.z},true,true));
			CHECK(!CityAssaultBowShelterWing(Map::City,slot,
				FieldScreenShelter(kMistbankFootScreens[wing^1u]),true,true));
			CHECK(CityAssaultBowShelterWing(Map::City,slot,shelter,true,true)==wing);
			CHECK(guide.Next(post,shelter) && guide.Next(shelter,post));
			CHECK(std::fabs(IsekaiSiegeTestMaps::TriangleHeight(Map::City,post.x,post.z)-post.y)<.024f);
			++connectedBows;
		}
		CHECK(connectedBows==8u); // both original ranks on each wing can borrow, but never a new seat

		LadderBowThreats freshImpact;
		CHECK(!CanOfferAssaultBowShelter(freshImpact.ForPost(0).Valid(),false,true));
		freshImpact.Observe(current);
		CHECK(CanOfferAssaultBowShelter(freshImpact.ForPost(0).Valid(),false,true));
		CHECK(!CanOfferAssaultBowShelter(freshImpact.ForPost(0).Valid(),true,true));
		CHECK(!CanOfferAssaultBowShelter(freshImpact.ForPost(0).Valid(),false,false));
		seat.Refresh(a);
		CHECK(!seat.Allows(b)); // same exclusive seat for waiting infantry and the arriving bow
		seat.EndStep();
		freshImpact.Advance(LadderBowThreats::LifetimeSeconds);
		CHECK(!CanOfferAssaultBowShelter(freshImpact.ForPost(0).Valid(),false,true));
		seat.EndStep();
		CHECK(seat.Allows(b)); // return to the original task releases the exclusive seat

		// Use actual deployment and described city solids, not an invented
		// low synthetic shooter whose line makes the waiting seat unreachable in play.
		unsigned qualifiedShooters=0;
		for (const auto& slot:BuildRoster(Side::Defenders)) {
			if (slot.role!=Role::Archer || slot.formation!=Formation::WallWalk ||
				slot.zone!=(wing==0 ? Zone::West : Zone::East)) continue;
			auto origin=IsekaiHighridgeWatchPosts::DeploymentFeet(Map::City,slot);
			origin.y+=1.25f;
			const auto to=Torso(shelter);
			float first=1.f;
			std::string_view name;
			for (const auto& part:city.primitives) {
				if (!part.hasCollider || part.colliderRole==PhysicsColliderRole::Trigger) continue;
				const auto entry=EntryFraction(origin,to,LocalBox(part));
				if (entry&&*entry<first) { first=*entry; name=part.name; }
			}
			if (Covers(*screen,true,true,name)) ++qualifiedShooters;
		}
		CHECK(qualifiedShooters>0);
	}
}
}

int main() {
	const auto city=Geometry::Describe(Map::City);
	VerifyExteriorRecovery(city);
	VerifyTerrainAndWorks(city);
	VerifyOperatingSurfaces(city);
	VerifyBoltRelief(city);
	VerifyCover(city,Geometry::Describe(Map::Castle));
	VerifyQueueShelter(city);
	VerifyFrontageAssetReplacement(city);
	std::printf("Mistbank south front: %u descriptor, corridor and state contracts (no engine or physics simulation).\n",checks);
}
