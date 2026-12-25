#include "../../IsekaiCastleCurtainArt.h"
#include "../../IsekaiCastleFrontPresence.h"
#include "../../IsekaiCastleWallSupply.h"
#include "../../IsekaiHighridgeSideStairs.h"
#include "../../IsekaiHighridgeWallJoints.h"
#include "../../IsekaiHighridgeWallSupplyRoute.h"
#include "../../IsekaiHighridgeWatchPosts.h"

#include <cstdlib>
#include <iostream>
#include <vector>

using namespace IsekaiCastleMap;
using namespace IsekaiSiegeTestMaps;
using namespace IsekaiCastleBattle;
using IsekaiHighridgePerimeter::For;

static unsigned checks=0;
#define CHECK(v) do { ++checks; if (!(v)) { std::cerr<<__LINE__<<": "<<#v<<'\n'; std::exit(1); } } while (false)

// Static map arithmetic only. Compare the production route geometry against
// the planar collider recipes; no motor, engine scene or physics is started.
static std::vector<Bounds> Decks(bool breached) {
	std::vector<Bounds> result;
	for (std::size_t i=0;i<kCurtainSolids.size();++i)
		if (IsSharedSouthCurtainSpan(i)) result.push_back(CurtainSectionAt(i).deck);
	if (!breached) result.push_back(kBreachBay);
	for (std::size_t i=1;i<std::size(CastleWalls);++i) {
		ForEachCurtainPart(CastleWalls[i-1],CastleWalls[i],true,[&](const char*,Bounds b,MasonryKind kind,bool) {
			if (kind==MasonryKind::Deck) result.push_back(b);
		});
		if (i+1<std::size(CastleWalls)) result.push_back(CurtainCorner(CastleWalls[i],true));
	}
	return result;
}

static std::vector<Bounds> Guards() {
	std::vector<Bounds> result;
	for (std::size_t i=1;i<std::size(CastleWalls);++i) {
		ForEachCurtainPart(CastleWalls[i-1],CastleWalls[i],true,[&](const char*,Bounds b,MasonryKind,bool solid) {
			if (solid && b.lower.y==kWallWalkY) result.push_back(b);
		});
		if (i+1<std::size(CastleWalls)) for (auto b:IsekaiHighridgeWallJoints::At(i).guards) result.push_back(b);
	}
	return result;
}

static void CheckRoute(Point start,Point goal,bool breached) {
	auto decks=Decks(breached);
	auto guards=Guards();
	const auto& course=For(breached);
	for (unsigned waypoint=0;waypoint<16;++waypoint) {
		const auto next=course.Next(start,goal);
		CHECK(next.has_value());
		const auto length=std::hypot(next->x-start.x,next->z-start.z);
		CHECK(length>.01f);
		const auto divisions=std::max(1u,static_cast<unsigned>(std::ceil(length/.18f)));
		for (unsigned n=0;n<=divisions;++n) {
			const float f=static_cast<float>(n)/static_cast<float>(divisions);
			const Point p{Blend(start.x,next->x,f),kWallWalkY,Blend(start.z,next->z,f)};
			constexpr auto pad=kPerimeterRouteFootprint;
			const auto guard=std::find_if(guards.begin(),guards.end(),[&](auto b){return InPerimeterStrip(p,b,-pad);});
			if (guard!=guards.end())
				std::cerr<<"Route "<<start.x<<','<<start.z<<" -> "<<next->x<<','<<next->z
					<<" crossed guard at "<<p.x<<','<<p.z<<" guard min "<<guard->lower.x<<','<<guard->lower.z<<'\n';
			CHECK(guard==guards.end());
			for (const auto shift:std::array<PlanPoint,5>{{{0,0},{pad,0},{-pad,0},{0,pad},{0,-pad}}}) {
				const Point spot{p.x+shift.x,p.y,p.z+shift.z};
				CHECK(std::any_of(decks.begin(),decks.end(),[&](auto b){return InPerimeterStrip(spot,b);}));
			}
		}
		start=*next;
		if (std::hypot(start.x-goal.x,start.z-goal.z)<.001f) return;
	}
	CHECK(false);
}

static void CheckWatchPosts() {
	using namespace IsekaiHighridgeWatchPosts;
	const auto arcSeat=kHighridgeDefenseArc.operatorFeet;
	for (const bool breached:{false,true}) {
		const auto& course=For(breached);
		const auto exit=course.Next(arcSeat,kDefenseArcDock);
		const auto enter=course.Next(kDefenseArcDock,arcSeat);
		CHECK(course.OnExtendedDeck(arcSeat));
		CHECK(exit && exit->x==kDefenseArcService.x && exit->z==kDefenseArcService.z);
		CHECK(enter && enter->x==kDefenseArcService.x && enter->z==kDefenseArcService.z);
	}
	const auto guards=Guards();
	const auto decks=Decks(false);
	constexpr auto radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
	for (const auto playerSide:{Side::Attackers,Side::Defenders}) {
		const auto roster=BuildRoster(playerSide);
		std::array<unsigned,2> occupied{};
		for (const auto& slot:roster) {
			CHECK(!Assigned(Map::Original,slot) && !Assigned(Map::City,slot));
			const auto p=DeploymentFeet(Map::Castle,slot);
			const auto post=Assigned(Map::Castle,slot);
			if (!post) {
				const auto expected=HighridgeDefenseArcCrew(slot) ? kHighridgeDefenseArc.operatorFeet : SpawnFeet(slot,true);
				CHECK(p.x==expected.x && p.y==expected.y && p.z==expected.z);
				CHECK(OnHighridgeDefenseArcDeck(p)==HighridgeDefenseArcCrew(slot));
				if (HighridgeDefenseArcCrew(slot)) CHECK(!OnHighridgeDefenseArcDeck(DeploymentFeet(Map::Original,slot)));
				continue;
			}
			CHECK(slot.side==Side::Defenders && slot.role==Role::Archer && !slot.player);
			const auto wing=slot.zone==Zone::West ? 0u : 1u;
			++occupied[wing];
			CHECK(AtPost(p,*post) && !AtPost({p.x,p.y-1.f,p.z},*post));
			for (const bool breached:{false,true}) {
				const auto temporary=IsekaiHighridgeSideStairs::Deck(wing);
				const auto recover=IsekaiHighridgeWallSupplyRoute::ReturnPost(For(breached),temporary,post->feet);
				CHECK(recover && AtPost(*recover,*post));
				const auto fromLocal=IsekaiHighridgeWallSupplyRoute::ReturnPost(For(breached),std::nullopt,post->feet);
				CHECK(fromLocal && AtPost(*fromLocal,*post));
			}
			CHECK(std::fabs(std::sin(post->FacingYaw())-post->outwardX)<.001f);
			for (const float dx:{-radius,0.f,radius}) for (const float dz:{-radius,0.f,radius})
				CHECK(std::any_of(decks.begin(),decks.end(),[&](auto b) {
					return b.upper.y==p.y && InPerimeterStrip({p.x+dx,p.y,p.z+dz},b);
				}));
			CHECK(std::none_of(guards.begin(),guards.end(),[&](auto b){return InPerimeterStrip(p,b,-radius);}));
			CHECK(std::fabs(p.z-IsekaiHighridgeSideStairs::Deck(wing).z)>=IsekaiSiegeCastleDetail::kRailOpening+radius);
			for (const auto& peer:roster) {
				if (&peer==&slot) continue;
				const auto q=DeploymentFeet(Map::Castle,peer);
				CHECK(std::fabs(q.y-p.y)>IsekaiWorldUnits::GameplayHumanoidHeightMeters ||
					std::hypot(p.x-q.x,p.z-q.z)>2.f*radius);
			}
			// A descending sight line towards the outer flank crosses the
			// sill, not a merlon. Actual aiming/projectile casts stay native.
			for (unsigned i=1;i<=25;++i) {
				const float t=static_cast<float>(i)*.08f;
				const Point eye{p.x+post->outwardX*t,p.y+1.38f-.36f*t,p.z};
				CHECK(std::none_of(guards.begin(),guards.end(),[&](auto b) {
					return eye.y>=b.lower.y && eye.y<=b.upper.y && InPerimeterStrip(eye,b);
				}));
			}
			for (const bool breached:{false,true}) {
				CHECK(For(breached).OnExtendedDeck(p));
				CheckRoute(IsekaiHighridgeSideStairs::Deck(wing),p,breached);
				CheckRoute(p,{StairAxisX(wing+1),kWallWalkY,kFrontZ},breached);
			}
		}
		CHECK(occupied[0]==2 && occupied[1]==2);
	}
}

int main() {
	CheckWatchPosts();
	constexpr Point west{-56.f,kWallWalkY,44.9f},east{56.f,kWallWalkY,47.9f};
	constexpr Point rear{0,kWallWalkY,73},ghost{-31.4f,kWallWalkY,30},roof{-56,11.4f,45},
		below{-56,3.f,45},gap{kBreachX,kWallWalkY,kFrontZ};
	CHECK(OnSideOrRearCurtain(ghost) && !For(false).OnExtendedDeck(ghost));
	CHECK(ReadFrontPresence(ghost,true,false,false,&For(false)).place!=FrontPlace::Wall);
	CHECK(!For(false).Locate(roof) && !For(false).Locate(below) && !For(true).Locate(gap));
	CHECK(For(false).Locate(gap).has_value());
	CHECK(ReadFrontPresence(rear,true,false,false,&For(false)).place==FrontPlace::Wall);
	CHECK(ReadFrontPresence(rear,false,false,false,&For(false)).place!=FrontPlace::Wall);
	CHECK(ReadFrontPresence(rear,true,true,false,&For(false)).place==FrontPlace::Transit);
	for (std::size_t wing=0;wing<kWallSupplySites.size();++wing) {
		const auto& site=kWallSupplySites[wing];
		for (const bool breached:{false,true}) {
			const auto deck=Decks(breached);
			CHECK(ReadFrontPresence(site.take,true,false,breached,&For(breached)).place==FrontPlace::Wall);
			CHECK(WallSupplyInspectionSite(site.take,breached)==wing);
			CHECK(WallSupplyInspectionSite({site.take.x,kCourtY,site.take.z},breached)==kWallSupplySites.size());
			for (unsigned sample=0;sample<=12;++sample) {
				const auto z=Blend(site.mouth.z,site.take.z,static_cast<float>(sample)/12.f);
				for (const float offset:{-kPerimeterRouteFootprint,0.f,kPerimeterRouteFootprint})
					CHECK(std::any_of(deck.begin(),deck.end(),[&](auto b) {
						return InPerimeterStrip({site.take.x+offset,kWallWalkY,z},b);
					}));
			}
		}
	}
	CHECK(For(true).DirectContact(west,{-56,kWallWalkY,42}));
	CHECK(!For(true).DirectContact(west,{-56,3.f,42}));
	CHECK(!For(true).DirectContact({-55,kWallWalkY,54},{-52,kWallWalkY,55}));
	CHECK(!For(true).DirectContact({kBreachBay.lower.x-.41f,kWallWalkY,kFrontZ},
		{kBreachBay.upper.x+.41f,kWallWalkY,kFrontZ}));
	for (const auto stair:IsekaiSiegeCastleDetail::kStairs) {
		const auto grade=TriangleHeight(Map::Castle,stair.side*stair.xInward,stair.z);
		IsekaiSiegeCastleDetail::ForEachTread(stair,grade,[&](unsigned,Bounds b) {
			const Point p{(b.lower.x+b.upper.x)*.5f,b.upper.y,stair.z};
			CHECK(IsekaiHighridgePerimeter::GroundedSideTread(p));
			const auto standing=ReadFrontPresence(p,true,false,false,&For(false));
			CHECK(standing.place==FrontPlace::Transit && !standing.stair);
		});
	}

	const Point frontW{StairAxisX(1),kWallWalkY,kFrontZ},frontE{StairAxisX(2),kWallWalkY,kFrontZ};
	{
		using namespace IsekaiHighridgeWallSupplyRoute;
		for (const bool breach:{false,true}) {
			const auto& course=For(breach);
			const auto westRack=Connector(0),eastRack=Connector(1);
			CHECK(WallSupplyReachableSide(0,westRack,breach) && WallSupplyReachableSide(1,eastRack,breach));
			CHECK(!WallSupplyReachableSide(0,west,breach) && !WallSupplyReachableSide(1,east,breach));
			CHECK(ChooseRack(course,west,{true,true})==0 && ChooseRack(course,east,{true,true})==1);
			CHECK(ChooseRack(course,west,{false,true})==1 && !ChooseRack(course,east,{false,false}));
			CHECK(!ChooseRack(course,below,{true,true}) && !ChooseRack(course,roof,{true,true}));
			const auto stillAssigned=ReturnPost(course,rear,west);
			CHECK(stillAssigned && stillAssigned->x==west.x && stillAssigned->z==west.z);
			const auto localPickup=ReturnPost(course,std::nullopt,east);
			CHECK(localPickup && localPickup->x==east.x && localPickup->z==east.z);
			const auto mobilePost=ReturnPost(course,rear,std::nullopt);
			CHECK(mobilePost && mobilePost->x==rear.x && mobilePost->z==rear.z);
			CHECK(!ReturnPost(course,below,roof));
			for (std::size_t wing=0;wing<2;++wing) {
				const auto connector=Connector(wing);
				const auto post=wing==0 ? west : east;
				CheckRoute(rear,connector,breach);
				CheckRoute(connector,rear,breach);
				CheckRoute(post,connector,breach);
				CheckRoute(connector,post,breach);
				const auto& rack=kWallSupplySites[wing];
				const auto join=ReturnStep(course,wing,rack.mouth,post,false);
				CHECK(join && join->x==connector.x && join->z==connector.z);
				const auto lead=ReturnStep(course,wing,connector,post,true);
				CHECK(lead && (lead->x!=post.x || lead->z!=post.z));
				CHECK(!ReturnStep(course,wing,connector,roof,true));
				CHECK(IndependentReturnBudget(course,connector,rear,1.25f)>kWallArrowVisitSeconds);
				CHECK(IndependentReturnBudget(course,connector,rear,0.f)==0.f);
			}
			if (breach) {
				// An empty west box may not send the archer across the gap:
				// the alternate route must walk the real rear perimeter.
				CHECK(*course.Distance(west,eastRack)>*course.Distance(west,westRack)+50.f);
				CheckRoute(west,eastRack,true);
			}
		}
	}
	for (const bool breach:{false,true}) {
		CHECK(For(breach).ToFrontStair(rear,1).has_value());
		CHECK(!For(breach).ToFrontStair(below,1));
		CHECK(For(breach).ToFrontStair(rear,2).has_value());
		CHECK(!For(breach).ToFrontStair(frontW,1));
		for (const Point a:{frontW,frontE,west,east,rear}) {
			for (auto b:{frontW,frontE,west,east,rear}) {
				if (a.x==b.x && a.z==b.z) continue;
				CheckRoute(a,b,breach);
			}
		}
	}
	FrontPopulation p{}; p.defenders=p.wallDefenders=1;
	CHECK(PlanCourtAttackAscent({0,kCourtY,14.f},true,true,p,east,{0,0},{},&For(true)).lane==2u);
	CHECK(PlanCourtAttackAscent({0,kCourtY,14.f},true,true,p,west,{0,0},{},&For(true)).lane==1u);
	CHECK(!PlanCourtAttackAscent({0,kCourtY,14.f},true,true,p,ghost,{0,0},{},&For(true)).lane);
	std::cout<<"Highridge perimeter: "<<checks<<" planar source checks\n";
}
