#include "../../IsekaiSiegeHighridgeWardRoute.h"
#include "../../IsekaiHighridgeWardTrial.h"
#include "../../IsekaiCastleFrontPresence.h"
#include "../../IsekaiHighridgeSideStairs.h"
#include "../../IsekaiHighridgeWatchPosts.h"
#include "../../IsekaiHighridgeArmourySupply.h"

#include <cstdlib>
#include <iostream>
#include <memory>

using namespace IsekaiSiegeHighridgeWard;
using namespace IsekaiSiegeCastleDetail;
using IsekaiSiegeTestMaps::Map;
using IsekaiSiegeTestMaps::TriangleHeight;

int checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::cerr << "line " << __LINE__ << ": " << #__VA_ARGS__ << '\n'; std::exit(1); } } while (false)

static Point Floor(float x,float z) { return {x,TriangleHeight(Map::Castle,x,z),z}; }
// Keep these fixture queries on the ordinary guarded slab clip; MSVC
// can report C4723 after folding an axis-aligned constant into the lambda.
#ifdef _MSC_VER
__declspec(noinline)
#endif
static bool ClipFixture(Point a,Point b,Bounds box) {
	return IsekaiCastleMap::GatePathHits(a,b,box,Router::Clearance);
}

int main() {
	const auto nav=std::make_unique<Navigation>();
	const auto guide=std::make_unique<Guide>(*nav);
	const auto walls=ReadSolids();
	const auto clear=[&](Point a, Point b) {
		return std::none_of(walls.begin(),walls.end(),[&](const auto& box) {
			return box && ClipFixture(a,b,*box);
		});
	};
	{
		using namespace IsekaiHighridgeArmourySupply;
		using namespace IsekaiCastleMap;
		CHECK(kForwardShare*2u+kRearShare==kWallArrowStock*2u);
		CHECK(Inspect(kPickup) && AtPickup(kPickup) && clear(kPickup,kPickup));
		CHECK(!Inspect({kPickup.x,kPickup.y+4.f,kPickup.z}));
		CHECK(!Inspect(Floor(31.8f,kPickup.z)) && !AtPickup(Floor(25.8f,kPickup.z)));
		CHECK(CorrectFloor(true,true,kSupportName,kPickup.y,1.f));
		CHECK(!CorrectFloor(false,true,kSupportName,kPickup.y,1.f));
		CHECK(!CorrectFloor(true,false,kSupportName,kPickup.y,1.f));
		CHECK(!CorrectFloor(true,true,"another-floor",kPickup.y,1.f));
		CHECK(!CorrectFloor(true,true,kSupportName,kPickup.y-.1f,1.f));
		CHECK(!CorrectFloor(true,true,kSupportName,kPickup.y,.5f));
		CHECK(Bundles(0u)==0u && Bundles(kRearShare/4u)==1u && Bundles(kRearShare)==kSupplyArtSlots);
		WallArrowSupply rack(kRearShare),front(kForwardShare);
		const WallSupplyUser bowman{9,1},stale{9,2};
		CombatArrowQuiver player(kWallArrowCapacity),archer(kWallArrowCapacity);
		for (unsigned i=0;i<kWallArrowCapacity;++i) { CHECK(player.CommitRelease(false)); CHECK(archer.CommitRelease(false)); }
		CHECK(rack.ManualCue(true,true,player)==ManualWallSupplyCue::Ready);
		CHECK(rack.Claim(bowman,archer));
		CHECK(!rack.Collect(bowman,true,kWallArrowPickupSeconds*.5f,archer));
		rack.Release(bowman); // interrupted before loading: new player/NPC can take the same stock
		CHECK(rack.Stock()==kRearShare && !rack.Advance(bowman,1.f) && !rack.Holder().Valid());
		CHECK(rack.Claim(bowman,archer) && rack.TakeManually(true,true,player)==0u);
		CHECK(!rack.Collect(stale,true,1.f,archer) && rack.Stock()==kRearShare);
		CHECK(rack.Collect(bowman,true,kWallArrowPickupSeconds,archer)==kWallArrowBatch);
		CHECK(!rack.Collect(bowman,true,1.f,archer));
		rack.Release(bowman);
		CHECK(rack.TakeManually(true,true,player)==kWallArrowBatch);
		CHECK(rack.Stock()==kRearShare-2u*kWallArrowBatch && front.Stock()==kForwardShare);
		while (rack.Stock()) {
			while (player.Remaining()) CHECK(player.CommitRelease(false));
			CHECK(rack.TakeManually(true,true,player)>0u);
		}
		CHECK(rack.ManualCue(true,true,player)==ManualWallSupplyCue::Empty && rack.TakeManually(true,true,player)==0u);
		for (std::size_t d=0;d<kSites[kRoom].doorCount;++d) {
			Router::RoutePlan plan;
			auto from=DoorPoint(kSites[kRoom],kSites[kRoom].doors[d],.98f);
			for (unsigned i=0;i<12 && !AtPickup(from);++i) {
				const auto next=nav->NextFloor(from,kPickup,plan);
				CHECK(next && clear(from,*next));
				from=Floor(next->x,next->z);
			}
			CHECK(AtPickup(from));
		}
	}
	const std::array<Point,5> starts{{Floor(-41.f,17.f),Floor(34.f,37.f),Floor(-23.f,48.f),Floor(-7.f,50.f),Floor(35.f,63.f)}};
	const std::array<Point,5> targets{{Floor(-40.5f,30.f),Floor(44.5f,36.f),Floor(-28.f,64.f),Floor(2.f,63.5f),Floor(26.5f,57.5f)}};
	{
		using IsekaiCastleBattle::kAttackerCount;
		DefenderVenues areas{};
		const auto none=EmptyPursuitTargets();
		CHECK(SelectPursuitTargets(none,areas)==none);
		areas[0]=RoomAt(targets[0]);
		areas[1]=RoomAt(targets[1]);
		areas[2]=RoomAt(targets[1]); // second body in the forge, not a duplicate route
		areas[3]=RoomAt(targets[2]);
		areas[4]=RoomAt(targets[3]);
		areas[5]=RoomAt(targets[4]);
		const auto initial=SelectPursuitTargets(none,areas);
		CHECK(initial[0]==kAttackerCount && initial[1]==kAttackerCount+1 && initial[2]==kAttackerCount+3);
		CHECK(initial[3]==kAttackerCount+4 && initial[4]==kAttackerCount+5 && initial[5]==kNoPursuit);
		const auto second=std::make_unique<Guide>(*nav);
		CHECK(guide->SetTarget(targets[0],0) && second->SetTarget(targets[1],1));
		const auto west=guide->Next(starts[0]),east=second->Next(starts[1]);
		CHECK(west && east && clear(starts[0],*west) && clear(starts[1],*east));
		areas[1]=kOpenCourtVenue; // forge defender goes through its door
		auto stepped=initial;
		stepped[5]=kAttackerCount+2; // now the other defender still in that room can be assigned
		CHECK(SelectPursuitTargets(initial,areas)==stepped);
		areas[0].reset(); // no longer grounded/targetable
		const auto reassigned=SelectPursuitTargets(stepped,areas);
		stepped[0]=kNoPursuit;
		CHECK(reassigned==stepped);
		areas[1]=areas[2]; // only one target when they meet again in the same room
		const auto merged=SelectPursuitTargets(reassigned,areas);
		stepped[5]=kNoPursuit;
		CHECK(merged==stepped);
		areas={};
		areas[0]=kMaxPursuits; // invalid venue does not index a slot
		auto invalid=none;
		invalid[0]=0;
		invalid[1]=kAttackerCount;
		CHECK(SelectPursuitTargets(invalid,areas)==none);
		const auto wallSide=Floor(52.f,36.f);
		CHECK(!clear(wallSide,targets[1]) && second->Next(wallSide));
		const auto builds=nav->GoalFieldsBuilt();
		CHECK(builds>0 && guide->SetTarget(targets[1],1) && guide->Next(wallSide));
		CHECK(nav->GoalFieldsBuilt()==builds); // same static graph and same destination field
		using IsekaiCastleBattle::Side;
		Venues<Side::Attackers> invaders{};
		invaders[0]=0;
		invaders[1]=0;
		invaders[kAttackerCount-1]=1;
		auto defended=SelectPursuitTargets<Side::Attackers>(none,invaders);
		CHECK(defended[0]==0 && defended[1]==kAttackerCount-1 && defended[2]==kNoPursuit);
		invaders[0]=kOpenCourtVenue;
		defended=SelectPursuitTargets<Side::Attackers>(defended,invaders);
		CHECK(defended[0]==0 && defended[1]==kAttackerCount-1 && defended[2]==1);
		invaders[0]={};
		defended=SelectPursuitTargets<Side::Attackers>(defended,invaders);
		CHECK(defended[0]==kNoPursuit && defended[1]==kAttackerCount-1 && defended[2]==1);
		auto foreign=none;
		foreign[5]=kAttackerCount;
		CHECK(SelectPursuitTargets<Side::Attackers>(foreign,{})==none);
	}
	for (std::size_t room=0;room<kSites.size();++room) {
		CHECK(RoomAt(targets[room])==room);
		CHECK(guide->SetTarget(targets[room],room));
		auto p=starts[room];
		bool arrived=false;
		for (unsigned hops=0;hops<18;++hops) {
			const auto next=guide->Next(p);
			if (!next) std::cerr<<kSites[room].name<<" blocked from ("<<p.x<<","<<p.z<<")\n";
			CHECK(next && clear(p,*next));
			p=Floor(next->x,next->z);
			if (std::hypot(p.x-targets[room].x,p.z-targets[room].z)<.05f) { arrived=true; break; }
		}
		CHECK(arrived && RoomAt(p)==room);
	}
	// Farther in raw distance, but the forge south door is actually usable.
	CHECK(guide->SetTarget(targets[1],1));
	guide->WithCosts([&](auto cost) {
		CHECK(!std::isfinite(cost(Floor(48.15f,36.f)))); // capsule starts intersecting solid east wall
		CHECK(std::isfinite(cost(Floor(42.f,27.f))));
	});
	CHECK(!clear(Floor(52.f,36.f),targets[1]));
	const auto corner=guide->Next(Floor(52.f,36.f));
	CHECK(corner && clear(Floor(52.f,36.f),*corner));
	CHECK(std::hypot(corner->x-targets[1].x,corner->z-targets[1].z)>.75f);
	auto airborne=targets[1]; airborne.y+=1.2f;
	CHECK(!RoomAt(airborne));
	CHECK(!guide->SetTarget(airborne,1) && !guide->Next(starts[1]));
	CHECK(!guide->SetTarget(targets[1],0)); // stale room assignment is discarded
	const auto& perimeter=IsekaiHighridgePerimeter::For(false);
	const auto place=[&](Point p,bool grounded=true) {
		return IsekaiCastleBattle::ReadFrontPresence(p,grounded,false,false,&perimeter).place;
	};
	using IsekaiCastleBattle::FrontPlace;
	for (auto belly:targets) {
		belly.y=IsekaiHighridgeCourtyard::SupportHeight(belly);
		CHECK(place(belly)==FrontPlace::Court && place(belly,false)==FrontPlace::Transit);
		belly.y+=3.2f;
		CHECK(place(belly)==FrontPlace::Transit); // indoor roof isn't the court
	}
	const auto south=Floor(0,.8f),westCut=Floor(-50,62),eastCut=Floor(50,68);
	for (const auto p:{south,westCut,eastCut,Floor(0,74)}) {
		CHECK(place(p)==FrontPlace::Outside);
		CHECK(!OnFloor(p) && !guide->SetTarget(p,{}));
	}
	const auto oldCourtEdge=Floor(-40.5f,30.f);
	CHECK(place(oldCourtEdge)==FrontPlace::Court);
	CHECK(IsekaiCastleBattle::ReadFrontPresence(oldCourtEdge,true,false,false).place==FrontPlace::Outside);
	{
		using namespace IsekaiCastleMap;
		const auto old=CourtMeleeLimit();
		const auto ward=IsekaiHighridgeCourtyard::DefenseLimit(old);
		const auto allowed=[&](const auto& filter,Point from,Point to) {
			from=ToWorld(from); to=ToWorld(to);
			return filter.AllowsFrom(from.x,from.y,from.z,to.x,to.y,to.z);
		};
		const auto southYard=Floor(10,12),rearYard=Floor(6,65),roof=Point{oldCourtEdge.x,oldCourtEdge.y+3.f,oldCourtEdge.z};
		CHECK(!allowed(old,southYard,oldCourtEdge) && allowed(ward,southYard,oldCourtEdge));
		CHECK(allowed(old,southYard,southYard) && allowed(ward,southYard,southYard));
		CHECK(allowed(ward,oldCourtEdge,rearYard) && !allowed(ward,rearYard,roof));
		CHECK(!allowed(ward,rearYard,westCut) && !allowed(ward,rearYard,eastCut));
		auto breached=ward;
		breached.upperGap={true,kWorldOriginX+kBreachBay.lower.x,kWorldOriginX+kBreachBay.upper.x,
			kWallWalkY-.18f,kWorldOriginZ+kFrontOuterZ,kWorldOriginZ+kCourtStairFront};
		const Point west{kBreachBay.lower.x-1.f,kWallWalkY,kFrontZ};
		const Point east{kBreachBay.upper.x+1.f,kWallWalkY,kFrontZ};
		CHECK(!allowed(breached,west,east) && allowed(breached,west,west));
	}
	// Track the same actor after they leave the forge through the west door.
	CHECK(guide->SetTarget(targets[1],1) && guide->Next(starts[1]));
	const auto serviceLane=Floor(51,45),forgeApron=Floor(34,36);
	CHECK(!RoomAt(forgeApron) && guide->SetTarget(forgeApron,{}));
	CHECK(guide->Next(targets[1]) && !clear(serviceLane,targets[1]));
	// Both endpoints are inside; the diagonal between them is not.
	const auto northApron=Floor(37,68);
	CHECK(place(serviceLane)==FrontPlace::Court && place(northApron)==FrontPlace::Court);
	CHECK(!clear(serviceLane,northApron) && guide->SetTarget(northApron,{}));
	CHECK(!guide->Next(Floor(51,46))); // accepted sector, but overlaps the side stair clearance
	Point edge=serviceLane;
	for (unsigned step=0;step<12 && std::hypot(edge.x-northApron.x,edge.z-northApron.z)>.05f;++step) {
		const auto next=guide->Next(edge);
		if (!next) std::cerr<<"No authored court leg from "<<edge.x<<','<<edge.z<<'\n';
		CHECK(next && clear(edge,*next));
		edge=Floor(next->x,next->z);
		CHECK(OnFloor(edge));
	}
	CHECK(std::hypot(edge.x-northApron.x,edge.z-northApron.z)<.05f);
	{
		using namespace IsekaiHighridgeSideStairs;
		for (const auto committed:{false,true}) {
			CHECK(KeepTraffic(Traffic::AttackUp,Traffic::DefendDown,committed,true)==committed);
			CHECK(KeepTraffic(Traffic::DefendDown,Traffic::None,committed,true)==committed);
			CHECK(KeepTraffic(Traffic::DefendDown,Traffic::DefendDown,committed,true));
			CHECK(!KeepTraffic(Traffic::DefendDown,Traffic::DefendDown,committed,false));
			CHECK(KeepTraffic(Traffic::DefendUp,Traffic::DefendDown,committed,true)==committed);
			CHECK(KeepTraffic(Traffic::DefendUp,Traffic::None,committed,true)==committed);
			CHECK(!KeepTraffic(Traffic::DefendUp,Traffic::DefendUp,committed,false));
		}
		CHECK(RequestTraffic(true,true,false)==Traffic::DefendDown);
		CHECK(RequestTraffic(false,true,false)==Traffic::AttackUp);
		CHECK(RequestTraffic(false,false,true)==Traffic::AttackDown);
		CHECK(RequestTraffic(false,false,false)==Traffic::None);
		CHECK(RequestTraffic(true,true,true,true)==Traffic::DefendDown);
		CHECK(RequestTraffic(false,true,true,true)==Traffic::DefendUp);
		CHECK(IsDefender(Traffic::DefendUp) && Ascends(Traffic::DefendUp));
		CHECK(IsDefender(Traffic::DefendDown) && !Ascends(Traffic::DefendDown));
		for (unsigned situation=0;situation<16;++situation)
			CHECK(CanRestaffWatch(situation&1u,situation&2u,situation&4u,situation&8u)==(situation==8u));
		CHECK(!CanEnterLane(false,true) && CanEnterLane(false,false) && CanEnterLane(true,true));
		for (const auto breached:{false,true}) {
			const auto& course=IsekaiHighridgePerimeter::For(breached);
			CHECK(!PlanDeckAccess(course,{19.f,IsekaiCastleMap::kWallWalkY,IsekaiCastleMap::kFrontZ}));
			CHECK(!PlanDeckAccess(course,{-56.f,IsekaiCastleMap::kWallWalkY,IsekaiCastleMap::kFrontZ})); // front closer at the corner
			CHECK(!PlanDeckAccess(course,Foot(0)) && !PlanDeckAccess(course,Foot(1)));
			unsigned posts=0;
			for (const auto& slot:IsekaiCastleBattle::BuildRoster(IsekaiCastleBattle::Side::Defenders)) {
				const auto post=IsekaiHighridgeWatchPosts::Assigned(Map::Castle,slot);
				if (!post) continue;
				const auto route=PlanDeckAccess(course,post->feet);
				CHECK(route && route->lane==(post->outwardX<0.f ? 0u : 1u));
				CHECK(route->deckMeters>0.f);
				const auto next=course.Next(post->feet,Deck(route->lane));
				CHECK(next && next->x==Deck(route->lane).x && next->z==Deck(route->lane).z);
				const auto home=course.Next(Deck(route->lane),post->feet);
				CHECK(home && IsekaiHighridgeWatchPosts::AtPost(*home,*post));
				++posts;
			}
			CHECK(posts==4u);
		}
		for (std::size_t lane=0;lane<kCount;++lane) {
			const auto stair=kStairs[lane];
			const auto foot=Foot(lane),deck=Deck(lane);
			CHECK(OnFloor(foot) && !IsekaiCastleMap::InsideCourtGuardLine(foot));
			// The direction relevant to the new defender behavior: from
			// the actual foot of each stair, find a real doorway to an invader.
			CHECK(!clear(foot,targets[lane]) && guide->SetTarget(targets[lane],lane));
			auto descentContact=foot;
			for (unsigned hop=0;hop<18 && std::hypot(descentContact.x-targets[lane].x,
				descentContact.z-targets[lane].z)>.05f;++hop) {
				const auto next=guide->Next(descentContact);
				CHECK(next && clear(descentContact,*next));
				descentContact=Floor(next->x,next->z);
				CHECK(OnFloor(descentContact));
			}
			CHECK(RoomAt(descentContact)==lane && std::hypot(descentContact.x-targets[lane].x,
				descentContact.z-targets[lane].z)<.05f);
			CHECK(perimeter.OnExtendedDeck(deck) && NearestDeckMouth(perimeter,deck)==lane);
			const auto span=lane==0 ? 2u : 8u;
			bool boundDeck=false;
			IsekaiSiegeTestMaps::ForEachCurtainPart(IsekaiHighridgePerimeter::CastleWalls[span-1],
				IsekaiHighridgePerimeter::CastleWalls[span],true,[&](std::string_view suffix,Bounds b,
					IsekaiSiegeTestMaps::MasonryKind kind,bool solid) {
				if (kind==IsekaiSiegeTestMaps::MasonryKind::Deck && solid) {
					const auto owner="SiegeTest.Curtain."+std::to_string(span)+std::string(suffix);
					boundDeck=IdentifySupport(lane,12,owner)==Surface::Deck && deck.y==b.upper.y &&
						IsekaiCastleMap::InPerimeterStrip(deck,b);
				}
			});
			CHECK(boundDeck);
			CHECK(IdentifySupport(lane,0,DeckName(lane))==Surface::None);
			CHECK(IdentifySupport(lane,12,DeckName(1-lane))==Surface::None);
			CHECK(IdentifySupport(lane,12,TreadPrefix(1-lane))==Surface::None);
			CHECK(IdentifySupport(lane,12,std::string(TreadPrefix(lane))+"30")==Surface::None);
			CHECK(IdentifySupport(lane,12,std::string(TreadPrefix(lane))+"00")==Surface::None);
			CHECK(IdentifySupport(lane,12,std::string(TreadPrefix(lane))+"29")==Surface::Tread);
			const float grade=TriangleHeight(Map::Castle,stair.side*stair.xInward,stair.z);
			std::array<Point,kStairTreads> treads{};
			ForEachTread(stair,grade,[&](unsigned i,Bounds b) {
				treads[i]={(b.lower.x+b.upper.x)*.5f,b.upper.y,stair.z};
				CHECK(IsekaiHighridgePerimeter::GroundedSideTreadLane(treads[i])==lane);
			});
			CHECK(!IsekaiHighridgePerimeter::GroundedSideTreadLane(foot) && !IsekaiHighridgePerimeter::GroundedSideTreadLane(deck));
			for (const bool ascending:{true,false}) {
				const auto end=ascending ? deck : foot,begin=ascending ? foot : deck;
				const auto source=ascending ? Surface::Foot : Surface::Deck;
				const auto destination=ascending ? Surface::Deck : Surface::Foot;
				Climb order{ascending};
				CHECK(Advance(lane,order,begin,false,source).state==State::AwaitSupport && !order.committed);
				CHECK(Advance(lane,order,begin,true,Surface::None).state==State::Lost && !order.committed);
				CHECK(Advance(lane,order,begin,true,source).state==State::Walk && order.committed);
				auto first=treads[ascending ? 0 : kStairTreads-1];
				CHECK(Advance(lane,order,first,false,Surface::Tread).state==State::AwaitSupport);
				CHECK(Advance(lane,order,first,true,Surface::Foot).state==State::Lost);
				first.z+=kStairHalfWidth;
				CHECK(Advance(lane,order,first,true,Surface::Tread).state==State::Lost);
				for (std::size_t i=0;i<treads.size();++i) {
					const auto p=treads[ascending ? i : treads.size()-1-i];
					const auto step=Advance(lane,order,p,true,Surface::Tread);
					CHECK(step.state==State::Walk && step.next.y==p.y && step.next.z==stair.z);
					CHECK((ascending ? 1 : -1)*stair.side*(step.next.x-p.x)>.20f);
				}
				CHECK(Advance(lane,order,end,true,Surface::None).state==State::Lost);
				CHECK(Advance(lane,order,end,true,destination).state==State::Clear);
			}
			for (auto p:{targets[lane],IsekaiHighridgeArmourySupply::kPickup}) {
				nav->WithFloorCosts({foot,std::nullopt},[&](auto costs) { CHECK(std::isfinite(costs(p)[0])); });
				Router::RoutePlan route;
				for (unsigned i=0;i<32 && std::hypot(p.x-foot.x,p.z-foot.z)>.05f;++i) {
					const auto step=nav->NextFloor(p,foot,route);
					CHECK(step && clear(p,*step));
					p=Floor(step->x,step->z);
				}
				CHECK(std::hypot(p.x-foot.x,p.z-foot.z)<.05f);
			}
		}
	}
	using namespace IsekaiHighridgeWardTrial;
	CHECK(Parse(L"same-room")==Case::SameRoom && Parse(L"around-wall")==Case::AroundWall);
	CHECK(Parse(L"")==Case::Off && Parse(L"unknown")==Case::Off);
	CHECK(RoomAt(ActorStart(Case::SameRoom))==IsekaiHighridgeWardTrial::Forge && !RoomAt(ActorStart(Case::AroundWall)));
	CHECK(RoomAt(DefenderStart())==IsekaiHighridgeWardTrial::Forge);
	CHECK(clear(ActorStart(Case::SameRoom),DefenderStart()));
	CHECK(!clear(ActorStart(Case::AroundWall),DefenderStart()));
	CHECK(CrossedForgeDoor(Floor(42.f,29.93f),Floor(42.f,30.09f))==0);
	CHECK(CrossedForgeDoor(Floor(36.92f,36.f),Floor(37.06f,36.f))==1);
	CHECK(!CrossedForgeDoor(Floor(48.08f,36.f),Floor(47.93f,36.f)));
	CHECK(!CrossedForgeDoor(Floor(43.3f,29.93f),Floor(43.3f,30.09f)));
	// The entire east service lane must support the diagonally approaching
	// capsule, not just the initial fixed fixture coordinate.
	for (float z=28.5f;z<=43.0f;z+=.5f)
		for (float x=49.8f;x<=52.8f;x+=.5f)
			CHECK(std::fabs(Floor(x+.5f,z).y-Floor(x-.5f,z).y)<.20f &&
				std::fabs(Floor(x,z+.5f).y-Floor(x,z-.5f).y)<.19f);
	std::cout<<checks<<" ward source checks; five rooms, open court, outside notches and unsupported planes\n";
}
