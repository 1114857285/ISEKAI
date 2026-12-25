#include "../../IsekaiSiegeTestMapScene.h"
#include "../../IsekaiCastleLadderApronRoute.h"
#include "../../IsekaiCastleSceneGeometry.h"
#include "../../IsekaiCastleWallSupplyArt.h"
#include "../../IsekaiCastleFrontPresence.h"
#include "../../IsekaiCastleFrontContact.h"
#include "../../IsekaiMistbankStreetOrders.h"
#include "../../IsekaiMistbankBattleDirector.h"
#include "../../IsekaiMistbankRearSupply.h"
#include "../../IsekaiCastleGroundAssaultApproach.h"
#include "../../IsekaiHighridgeGateDispersal.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

namespace {
using namespace IsekaiMistbankWard;
using namespace IsekaiSiegeTestMaps;
using IsekaiCastleMap::GatePathHits;

unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { \
	std::fprintf(stderr,"Mistbank ward line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); \
} } while(false)

struct Domain {
	static constexpr bool AllowOverlapRetreat=false;
	const Site* site;
	bool Contains(Point p,float pad) const {
		return p.x>=site->left-3.f+pad && p.x<=site->right+3.f-pad &&
			p.z>=site->south-3.f+pad && p.z<=site->north+3.f-pad;
	}
};
using Router=IsekaiCastleMap::CastlePlanarRoute<Domain,16>;

void InspectBuilding(const Building& building,const GameplayTestLevelDesc& mapped) {
	const auto& site=building.shell;
	const auto id=std::string(site.name);
	const auto proxy=[&](const std::string& name) {
		return std::find_if(mapped.primitives.begin(),mapped.primitives.end(),[&](const auto& b) { return b.name==name; });
	};
	const auto floor=proxy(id+".Floor");
	CHECK(floor!=mapped.primitives.end() && !floor->hasRenderable && floor->colliderRole==PhysicsColliderRole::Ground);
	const float level=site.floor+kFloorCap;
	CHECK(std::fabs(floor->position.y+floor->scale.y*.5f-level)<.001f);
	CHECK(site.eaves-kFloorCap-.20f>=IsekaiWorldUnits::MinimumInteriorClearHeightMeters);
	Router::Obstacles solids{};
	std::size_t n=0;
	ForEachWall(site,[&](Edge e,unsigned split,Bounds b) {
		const auto wall=proxy(id+".Wall."+std::to_string(static_cast<unsigned>(e))+"."+std::to_string(split));
		CHECK(wall!=mapped.primitives.end() && wall->colliderRole==PhysicsColliderRole::Wall && !wall->hasRenderable);
		if (split==2) {
			CHECK(wall->position.y-wall->scale.y*.5f>=level+IsekaiWorldUnits::MinimumDoorClearHeightMeters);
			return; // above every test capsule, in other respects a solid lintel
		}
		CHECK(n<solids.size()); solids[n++]=b;
	});
	ForEachFurnishing(building.use,[&](const auto& item) {
		CHECK(proxy(id+"."+item.name)!=mapped.primitives.end());
		if (item.kind==FurnishingKind::Dais) return;
		CHECK(n<solids.size()); solids[n++]=FurnishingBox(site,item);
	});
	const auto free=[&](Point a,Point b) {
		return std::none_of(solids.begin(),solids.end(),[&](const auto& box){return box && GatePathHits(a,b,*box,Router::Clearance);});
	};
	const Router::Obstacles copy=solids;
	Router router(copy,{&site});
	std::array<unsigned,3> sampledLanes{};
	ForEachDoorApproach(site,[](float x,float z) { return TriangleHeight(Map::City,x,z); },[&](const DoorApproach& p) {
		CHECK(p.door<site.doorCount);
		++sampledLanes[p.door];
		const auto& door=site.doors[p.door];
		CHECK(std::fabs(p.outside.x-(door.axis+p.sideways))<.001f && p.inside.x==p.outside.x);
		CHECK((p.inside.z-p.outside.z)*Inward(door.edge)>2.54f);
		CHECK(p.outside.y==TriangleHeight(Map::City,p.outside.x,p.outside.z));
		CHECK(p.inside.y==level && p.inside.y-p.outside.y>=0.f && p.inside.y-p.outside.y<=.13f);
		CHECK(free(p.outside,p.inside) && free(p.inside,p.outside));
	});
	std::array<Point,2> interior{};
	for (std::size_t i=0;i<site.doorCount;++i) {
		CHECK(sampledLanes[i]==3u);
		const auto& door=site.doors[i];
		CHECK(AlongX(door.edge) && door.width>=2.60f);
		const auto face=DoorPoint(site,door,0.f);
		interior[i]=DoorPoint(site,door,1.45f);
		CHECK(Weights(Map::City,face.x,face.z).courtSetts>.94f);
		for (const float offset:{-.64f,0.f,.64f}) {
			auto outside=DoorPoint(site,door,-1.10f), inside=interior[i];
			outside.x+=offset; inside.x+=offset;
			CHECK(free(outside,inside) && free(inside,outside));
			for (float d:{-.95f,-.54f,-.14f,0.f,.14f}) {
				const auto p=DoorPoint(site,door,d);
				const float rise=level-TriangleHeight(Map::City,p.x+offset,p.z);
				CHECK(rise>=.00f && rise<=.13f);
			}
		}
		const auto side=Point{door.axis+door.width*.5f+.8f,face.y,face.z};
		CHECK(!free({side.x,side.y,side.z-1.1f},{side.x,side.y,side.z+1.1f}));
	}
	for (unsigned direction:{0u,1u}) {
		auto feet=interior[direction];
		const auto goal=interior[1u-direction];
		Router::RoutePlan plan{};
		unsigned hops=0;
		for (;std::hypot(feet.x-goal.x,feet.z-goal.z)>.01f && hops<14;++hops) {
			const auto next=router.Next(feet,goal,&plan);
			CHECK(next && free(feet,*next));
			CHECK(next->x>site.left && next->x<site.right && next->z>site.south && next->z<site.north);
			feet=*next;
		}
		CHECK(hops>0 && hops<14);
	}
}

void InspectStreetOrders() {
	namespace City=IsekaiMistbankDistrict;
	using IsekaiCastleBattle::FrontPlace;
	using IsekaiCastleBattle::Side;
	using IsekaiCastleBattle::ReadFrontPresence;
	const auto recipe=IsekaiCastleMap::Geometry::Describe(Map::City);
	const auto obstacles=City::CollectWalls(recipe.primitives,[](const auto& p) {return p.colliderRole==PhysicsColliderRole::Wall;});
	CHECK(obstacles);
	auto graph=std::make_unique<City::Router>(*obstacles);
	{
		using namespace IsekaiLocalStationArrival;
		using IsekaiCastleBattle::MistbankOrders;
		using IsekaiCastleBattle::BuildRoster;
		const auto roster=BuildRoster(Side::Defenders);
		const auto orders=std::make_unique<MistbankOrders>();
		CHECK(orders->router && orders->walls);
		const auto south=City::FloorPoint(21.f,146.f);
		const auto north=City::FloorPoint(21.f,216.f);
		const auto ridgeFrom=City::FloorPoint(21.f,178.f);
		const auto ridgeTo=City::FloorPoint(21.f,268.f);
		CHECK(!AcceptsWaypointHeight(north.y-south.y) && !AcceptsWaypointHeight(south.y-north.y));
		CHECK(AcceptsWaypointHeight(ridgeTo.y-ridgeFrom.y) && !AcceptsWaypointHeight(ridgeTo.y-north.y));
		CHECK(AcceptsWaypointHeight(.35f) && AcceptsWaypointHeight(-.35f));
		CHECK(!AcceptsWaypointHeight(std::nextafter(.35f,1.f)) &&
			!AcceptsWaypointHeight((std::numeric_limits<float>::quiet_NaN)()));
		CHECK(!City::FloorWaypoint({south.x,south.y+1.f,south.z},north));
		CHECK(!City::FloorWaypoint(south,City::FloorPoint(21.f,-32.f)));
		for (const auto route:{std::pair{south,north},std::pair{north,south},std::pair{ridgeFrom,ridgeTo}}) {
			auto at=route.first;
			const auto end=route.second;
			const auto original=graph->Next(at,end);
			CHECK(original && original->x==end.x && original->z==end.z); // old planner ignores Y
			orders->contact.Reset();
			orders->eligible[0]=true;
			auto& current=orders->contact.slots[City::StreetVenue(end)];
			current.actor=0; current.goal=end; current.endpointLive=true;
			const auto legLimit=static_cast<unsigned>(std::ceil(std::fabs(end.z-at.z)/
				IsekaiCastleMap::kFieldSpacing))+2u;
			unsigned legs=0;
			for (; legs<legLimit && at.z!=end.z;++legs) {
				const auto next=orders->Issued(0,at,roster[0]);
				CHECK(next && City::OnFloor(*next) && current.endpointLive);
				CHECK(next->x==end.x && (end.z>at.z ? next->z>at.z : next->z<at.z));
				CHECK(AcceptsWaypointHeight(next->y-at.y) && next->y==City::FloorY(*next));
				CHECK(std::fabs(next->z-at.z)<=IsekaiCastleMap::kFieldSpacing+.00001f);
				CHECK(std::none_of(obstacles->begin(),obstacles->end(),[&](const auto& wall) {
					return wall && GatePathHits(at,*next,*wall,City::Router::Clearance);
				}));
				at=*next;
			}
			CHECK(legs>1 && at.x==end.x && at.z==end.z);
		}
	}
	{
		using namespace IsekaiCastleMap;
		using namespace IsekaiCastleBattle;
		using namespace IsekaiCastleGroundDispersal;
		CHECK(UsesCertifiedGroundCrossing(Map::City) && UsesCertifiedGroundCrossing(Map::Castle));
		CHECK(!UsesCertifiedGroundCrossing(Map::Original));
		const Approaches both{{true,true},true,true};
		for (const auto route:{Approach::Gate,Approach::Rubble}) {
			const auto front=route==Approach::Gate ? CourtFront::Gate : CourtFront::WestBreach;
			const auto& plan=front==CourtFront::Gate ? kGateDischarge : kBreachDischarge;
			const auto mouth=City::FloorPoint(plan.axis,route==Approach::Gate ? kGateClearMouthZ : kBreachProbeOutsideZ);
			const auto assembly=City::FloorPoint(plan.axis,kBreachProbeOutsideZ-.10f);
			CHECK(AtCertifiedGroundMouth(mouth,front) && !AtCertifiedGroundMouth(assembly,front));
			CHECK(CommittedGroundAssaultOrder(route,both,mouth,true,false)==route);
			CHECK(!MayRefreshGroundAssaultOrder(route,true,true,mouth,UsesCertifiedGroundCrossing(Map::City)));
			CHECK(MayRefreshGroundAssaultOrder(route,true,true,assembly,UsesCertifiedGroundCrossing(Map::City)));
			CHECK(!CommittedGroundAssaultOrder(route,both,mouth,false,false));
			const auto from=City::FloorPoint(plan.axis,plan.startZ+.03f);
			const auto goal=[&](Point feet,bool owns,bool open,bool grounded,unsigned rank) {
				return ContinueOnVerifiedFloor(feet,owns,open,grounded,rank,front,City::OnFloor,City::FloorY);
			};
			CHECK(!GroundEntryCourtExit(from,front,true,true));
			CHECK(!goal(from,false,true,true,0) && !goal(from,true,false,true,0) && !goal(from,true,true,false,0));
			CHECK(!goal({from.x,kWallWalkY,from.z},true,true,true,0));
			auto closed=both;
			if (route==Approach::Gate) closed.gateOpen=false; else closed.rubbleOpen=false;
			for (int sign:{-1,1}) for (unsigned rank=0;rank<2u*plan.lanes;++rank) {
				const auto column=City::FloorPoint(from.x+sign*(CourtOpeningHalf(front)-.60f),from.z);
				const auto next=goal(column,true,true,true,rank);
				CHECK(next && next->z==plan.endZ && (next->x-column.x)*sign>=0.f);
				CHECK(std::none_of(obstacles->begin(),obstacles->end(),[&](const auto& box) {
					return box && GatePathHits(column,*next,*box,City::Router::Clearance);
				}));
				CHECK(CommittedGroundAssaultOrder(route,both,column,true,true)==route);
				CHECK(!CommittedGroundAssaultOrder(route,closed,column,true,true));
				CHECK(!goal(*next,true,true,true,rank) && !CommittedGroundAssaultOrder(route,both,*next,true,false));
				CHECK(graph->Next(*next,City::FloorPoint(CityRoads[0].a.x,CityRoads[0].a.z))); // yield to the city floor router
				for (unsigned i=0;i<=10;++i) {
					const float t=static_cast<float>(i)*.1f;
					const auto support=City::FloorPoint(Blend(column.x,next->x,t),Blend(column.z,next->z,t));
					CHECK(City::OnFloor(support) && std::fabs(support.y-column.y)<.13f);
				}
			}
			const auto localEnemy=City::FloorPoint(from.x,from.z+.8f);
			CHECK(std::isfinite(ContactSqOnVerifiedFloor(from,localEnemy,1.55f,City::OnFloor)));
			CHECK(!std::isfinite(ContactSqOnVerifiedFloor(from,{localEnemy.x,kWallWalkY,localEnemy.z},1.55f,City::OnFloor)));
		}
	}
	const auto gate=City::FloorPoint(9.f,21.f),back=City::FloorPoint(21.f,287.f);
	CHECK(ReadFrontPresence(back,true,false,false).place==FrontPlace::Outside);
	CHECK(ReadFrontPresence(back,true,false,false,nullptr,true).place==FrontPlace::Court);
	CHECK(ReadFrontPresence(back,false,false,false,nullptr,true).place==FrontPlace::Transit);
	CHECK(ReadFrontPresence({back.x,back.y+5.f,back.z},true,false,false,nullptr,true).place==FrontPlace::Transit);
	CHECK(ReadFrontPresence(City::FloorPoint(170.f,302.f),true,false,false,nullptr,true).place==FrontPlace::Outside);
	CHECK(ReadFrontPresence(City::FloorPoint(9.f,-8.f),true,false,true,nullptr,true).place==FrontPlace::Outside);
	CHECK(!graph->Next(gate,City::FloorPoint(9.f,-8.f)));
	CHECK(!graph->Next(gate,City::FloorPoint(180.f,302.f)));

	const auto roster=IsekaiCastleBattle::BuildRoster(Side::Defenders);
	std::array<std::optional<City::Post>,City::kRooms> districtPosts{};
	std::array<std::size_t,City::kRooms> guards{};
	for (std::size_t i=0;i<roster.size();++i) {
		const auto& slot=roster[i];
		if (const auto post=City::ReservePost(slot)) {
			CHECK(!slot.player && !IsekaiCastleMap::CourtReserveDuty(slot) && slot.side==Side::Defenders);
			auto from=IsekaiCastleMap::SpawnFeet(slot);
			from=City::FloorPoint(from.x,from.z);
			CHECK(graph->Next(from,post->feet));
			CHECK(City::Venue(post->feet)==post->index);
			CHECK(!districtPosts[post->index]);
			districtPosts[post->index]=post;
			guards[post->index]=i;
		}
	}
	for (std::size_t i=0;i<City::kRooms;++i) {
		CHECK(districtPosts[i]);
		const auto& post=*districtPosts[i];
		const auto& building=kBuildings[i].shell;
		for (std::size_t d=0;d<building.doorCount;++d) {
			const auto outside=DoorPoint(building,building.doors[d],-1.f);
			CHECK(graph->Next(post.feet,City::FloorPoint(outside.x,outside.z)));
		}
		for (std::size_t venue=0;venue<City::kVenueCount;++venue)
			CHECK(City::MayRespondTo(post,venue)==(venue==i || venue==post.adjoiningStreet));
		for (std::size_t venue=0;venue<City::kVenueCount;++venue)
			CHECK(City::MayRespondTo(post,venue,true)==(venue==i));
		const auto door=DoorPoint(building,building.doors[1],3.f);
		const auto inside=City::FloorPoint(door.x,door.z);
		CHECK(City::Venue(inside)==i);
		const auto approaches=City::ContactGoals(inside,*obstacles);
		graph->WithApproachOptions(approaches,[&](auto distance) {
			const auto from=i<2 ? gate : back;
			const auto choice=distance(from);
			CHECK(std::isfinite(choice.costSq) && approaches[choice.index]);
			CHECK(graph->Next(from,*approaches[choice.index]));
		});
	}
	// Fixed grounded samples from the real furniture plan.
	// Each target fits a capsule, but the old eight-point comfortable ring
	// has no legal endpoint. Another party must still get a real route.
	constexpr std::array<std::array<float,2>,8> oldDirections{{{1,0},{-1,0},{0,1},{0,-1},
		{.7071f,.7071f},{-.7071f,.7071f},{.7071f,-.7071f},{-.7071f,-.7071f}}};
	const auto oldGoalFits=[&](Point enemy) {
		return std::any_of(oldDirections.begin(),oldDirections.end(),[&](const auto& d) {
			const auto p=City::FloorPoint(enemy.x+d[0]*City::kContactSpacing,enemy.z+d[1]*City::kContactSpacing);
			return City::StandingContactIsClear(p,*obstacles) && City::ClearContactLine(p,enemy,*obstacles);
		});
	};
	const std::array<std::pair<std::size_t,Point>,3> cramped{{
		{0,City::FloorPoint(-25.20f,64.45f)}, {0,City::FloorPoint(-24.60f,64.45f)},
		{4,City::FloorPoint(-133.55f,278.75f)}
	}};
	for (const auto& [room,enemy]:cramped) {
		CHECK(City::Venue(enemy)==room && !oldGoalFits(enemy));
		CHECK(std::none_of(obstacles->begin(),obstacles->end(),[&](const auto& box) {
			return box && GatePathHits(enemy,enemy,*box,IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters);
		}));
		const auto goals=City::ContactGoals(enemy,*obstacles);
		const auto& place=kBuildings[room].shell;
		const auto entry=DoorPoint(place,place.doors[0],-1.10f);
		const auto start=City::FloorPoint(entry.x,entry.z);
		graph->WithApproachOptions(goals,[&](auto select) {
			const auto chosen=select(start);
			CHECK(chosen.index<goals.size() && goals[chosen.index] && std::isfinite(chosen.costSq));
			const auto p=*goals[chosen.index];
			CHECK(graph->Next(start,p) && City::StandingContactIsClear(p,*obstacles) &&
				City::ClearContactLine(p,enemy,*obstacles) && City::WithinContactReach(p,enemy,1.55f));
			CHECK(std::fabs(std::hypot(enemy.x-p.x,enemy.z-p.z)-City::kTightContactSpacing)<.001f);
		});
	}
	CHECK(oldGoalFits(back)); // On open streets the original stand-off wins.
	const auto openGoals=City::ContactGoals(back,*obstacles);
	CHECK(std::any_of(openGoals.begin(),openGoals.end(),[](const auto& p) {return p.has_value();}));
	for (const auto& p:openGoals) if (p)
		CHECK(std::fabs(std::hypot(back.x-p->x,back.z-p->z)-City::kContactSpacing)<.001f);
	const auto otherStorey=City::ContactGoals({back.x,back.y+1.f,back.z},*obstacles);
	CHECK(std::none_of(otherStorey.begin(),otherStorey.end(),[](const auto& p) {return p.has_value();}));
	City::Router::Obstacles sealed{};
	sealed[0]=Bounds{{back.x-2.f,back.y-.02f,back.z-2.f},{back.x+2.f,back.y+1.8f,back.z+2.f}};
	const auto noWallBypass=City::ContactGoals(back,sealed);
	CHECK(std::none_of(noWallBypass.begin(),noWallBypass.end(),[](const auto& p) {return p.has_value();}));
	unsigned crampedResolved=0;
	constexpr float actualRadius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
	for (const auto& building:kBuildings) {
		const auto& site=building.shell;
		for (float z=site.south+.4f;z<site.north-.39f;z+=.15f)
			for (float x=site.left+.4f;x<site.right-.39f;x+=.15f) {
				const auto opponent=City::FloorPoint(x,z);
				if (!City::Inside(opponent,actualRadius) || oldGoalFits(opponent) ||
					std::any_of(obstacles->begin(),obstacles->end(),[&](const auto& box) {
						return box && GatePathHits(opponent,opponent,*box,actualRadius);
					})) continue;
				const auto tight=City::ContactGoals(opponent,*obstacles);
				CHECK(std::any_of(tight.begin(),tight.end(),[&](const auto& p) {
					return p && City::WithinContactReach(*p,opponent,1.55f) &&
						City::StandingContactIsClear(*p,*obstacles) && City::ClearContactLine(*p,opponent,*obstacles);
				}));
				++crampedResolved;
			}
	}
	CHECK(crampedResolved==58);
	CHECK(City::Venue(back)==City::kRooms+2);
	const auto granaryStreet=City::FloorPoint(-124.5f,268.f),watchStreet=City::FloorPoint(120.5f,268.f);
	CHECK(City::Venue(granaryStreet)==City::kRooms+3 && City::Venue(watchStreet)==City::kRooms+4);
	CHECK(districtPosts[4]->adjoiningStreet==City::kRooms+3 && districtPosts[5]->adjoiningStreet==City::kRooms+4);
	CHECK(!City::MayRespondTo(districtPosts[4],*City::Venue(watchStreet)));
	CHECK(!City::MayRespondTo(districtPosts[5],*City::Venue(granaryStreet)));
	const auto traceLeg=[&](Point from,Point to) {
		City::Router::RoutePlan plan{};
		for (unsigned hop=0;std::hypot(from.x-to.x,from.z-to.z)>.02f;++hop) {
			const auto next=graph->Next(from,to,&plan);
			CHECK(hop<32 && next);
			const float span=std::hypot(next->x-from.x,next->z-from.z);
			CHECK(span>.009f);
			const unsigned n=static_cast<unsigned>(std::ceil(span*3.f));
			auto prev=from;
			for (unsigned j=1;j<=n;++j) {
				const float t=static_cast<float>(j)/static_cast<float>(n);
				const auto sample=City::FloorPoint(from.x+(next->x-from.x)*t,from.z+(next->z-from.z)*t);
				CHECK(City::OnFloor(sample) && std::fabs(sample.y-prev.y)<.25f);
				prev=sample;
			}
			from=prev;
		}
	};
	// The public journey must join the real main street to both market
	// portals and continue to the north crossing without changing floors.
	const auto outdoor=[](IsekaiCastleMap::Point p) { return City::FloorPoint(p.x,p.z); };
	const auto& marketShell=kBuildings[1].shell;
	const auto aMarket=marketShell.doors[0],bMarket=marketShell.doors[1];
	const auto xSpine=CityRoads[2].a.x,zMarketCross=CityRoads[4].a.z,zNorthCross=CityRoads[6].a.z;
	const std::array marketCircuit{
		gate,City::FloorPoint(CityRoads[0].b.x,CityRoads[0].b.z),City::FloorPoint(xSpine,CityRoads[2].a.z),
		outdoor(DoorPoint(marketShell,aMarket,-1.10f)),DoorPoint(marketShell,aMarket,1.45f),
		DoorPoint(marketShell,bMarket,1.45f),outdoor(DoorPoint(marketShell,bMarket,-1.10f)),
		City::FloorPoint(bMarket.axis,zMarketCross),City::FloorPoint(xSpine,zMarketCross),
		City::FloorPoint(xSpine,zNorthCross),back};
	for (std::size_t i=1;i<marketCircuit.size();++i) {
		traceLeg(marketCircuit[i-1],marketCircuit[i]);
		traceLeg(marketCircuit[i],marketCircuit[i-1]);
	}
	for (const auto i:{4u,5u}) {
		const auto& site=kBuildings[i].shell;
		const auto outer=DoorPoint(site,site.doors[0],-1.10f),rear=DoorPoint(site,site.doors[1],-1.10f);
		const auto street=i==4 ? granaryStreet : watchStreet;
		const auto sameSideReturn=City::FloorPoint(i==4 ? -104.f : 106.f,i==4 ? 296.f : 295.f);
		traceLeg(street,City::FloorPoint(outer.x,outer.z));
		traceLeg(City::FloorPoint(rear.x,rear.z),sameSideReturn);
		traceLeg(sameSideReturn,back);
		CHECK(!graph->Next(City::FloorPoint(rear.x,rear.z),City::FloorPoint(rear.x,320.f)));
	}
	CHECK(City::ContainsDefenseTarget(back.x+IsekaiCastleMap::kWorldOriginX,back.y,back.z));
	CHECK(!City::ContainsDefenseTarget(back.x+IsekaiCastleMap::kWorldOriginX,back.y+5.f,back.z));

	City::ContactSlots<32> contacts;
	contacts.slots[1].actor=5;
	CHECK(contacts.AssignedElsewhere(5,0) && !contacts.AssignedElsewhere(5,1));
	CHECK(contacts.NextReview()==0u && contacts.NextReview()==1u);
	contacts.Reset();
	CHECK(!contacts.AssignedElsewhere(5,0) && contacts.NextReview()==0u);
	CHECK(contacts.NextRepair()==0u && contacts.NextRepair()==1u && contacts.NextReview()==1u);
	contacts.Reset();
	CHECK(contacts.NextRepair()==0u);

	using namespace IsekaiCastleBattle;
	struct MemberFacts {
		DirectX::XMFLOAT3 feet{};
		EcsSimpleEnemyAiComponent* ai=nullptr;
		bool grounded=false;
		FrontPresence standing{FrontPlace::Outside};
	};
	std::array<MemberFacts,kRosterSize> members{};
	std::array<EcsSimpleEnemyAiComponent,kRosterSize> stations{};
	std::array<bool,kRosterSize> canFight{};
	{
		// These single-door rooms are present in the ordinary city, not in
		// the six-building service ward. Another live enemy prevents this
		// fixture from accidentally exercising only the old last-man search.
		const auto reserve=std::find_if(roster.begin()+kAttackerCount,roster.end(),[](const auto& slot) {
			return IsekaiCastleMap::CourtWallResponseEligible(slot) && !City::ReservePost(slot) &&
				!IsekaiCastleMap::CourtReserveDuty(slot);
		});
		CHECK(reserve!=roster.end());
		const std::array roomTargets{City::FloorPoint(-24.f,14.f),City::FloorPoint(23.f,9.f),City::FloorPoint(-2.5f,32.f)};
		const std::array courtyardStarts{City::FloorPoint(-24.f,8.8f),City::FloorPoint(23.f,14.2f),City::FloorPoint(6.8f,32.f)};
		for (std::size_t room=0;room<roomTargets.size();++room) {
			const auto target=roomTargets[room],start=courtyardStarts[room];
			const auto venue=City::Venue(target);
			CHECK(venue && *venue==City::kGateRoomVenueBegin+room && !City::IsStreetVenue(*venue) && !City::Venue(start));
			CHECK(!City::OtherDoorPosts(*venue,0u)[0]);
			CHECK(!City::Venue({target.x,target.y+1.f,target.z}));
			CHECK(City::HoldContactDuringHit({target.x,target.y+.4f,target.z},true,false,false,.2f));
			for (const bool defending:{false,true}) {
				const auto actor=defending ? static_cast<std::size_t>(reserve-roster.begin()) : 0u;
				const auto enemy=defending ? 0u : kAttackerCount;
				const auto second=enemy+1;
				const auto trial=std::make_unique<MistbankOrders>();
				std::array<MemberFacts,kRosterSize> sample{};
				EcsSimpleEnemyAiComponent actorAi{};
				actorAi.attackRange=1.55f;
				const auto place=[&](std::size_t i,Point feet,EcsSimpleEnemyAiComponent* ai) {
					const auto w=IsekaiCastleMap::ToWorld(feet);
				const auto present=ReadFrontPresence(feet,true,false,false,nullptr,true);
				CHECK(present.place==FrontPlace::Court && !present.stair);
				sample[i]={{w.x,w.y,w.z},ai,true,present};
				};
				place(actor,start,&actorAi);
				place(enemy,target,nullptr);
				place(second,City::FloorPoint(0.f,22.f),nullptr);
				const auto tick=[&](float dt) {
					trial->Prepare(sample,roster,[&](std::size_t i) {
						return i==actor ? City::ContactDuty::Infantry : City::ContactDuty::Unavailable;
					},[&](std::size_t i) { return i==enemy || i==second; },dt);
				};
				CHECK(trial->router && !City::ClearContactLine(start,target,*trial->walls));
				for (unsigned pass=0;pass<3;++pass) tick(.19f);
				const auto& claim=trial->contact.slots[*venue+(defending ? City::kVenueCount : 0u)];
				CHECK(claim.actor==actor && claim.target==enemy && claim.endpointLive);
				CHECK(City::WithinContactReach(claim.goal,target,actorAi.attackRange) &&
					City::ClearContactLine(claim.goal,target,*trial->walls));
				auto feet=start;
				const auto& shell=IsekaiCastleMap::kRooms[room];
				const bool south=shell.door.z==shell.inside.lower.z;
				const auto depth=[&](Point p) {
					return south ? p.z-shell.door.z : (p.x-shell.door.x)*(shell.door.x==shell.inside.lower.x ? 1.f : -1.f);
				};
				bool entered=false;
				for (unsigned leg=0;leg<64 && std::hypot(feet.x-claim.goal.x,feet.z-claim.goal.z)>.04f;++leg) {
					const auto next=trial->Issued(actor,feet,roster[actor]);
					CHECK(next && City::OnFloor(*next));
					CHECK(std::none_of(trial->walls->begin(),trial->walls->end(),[&](const auto& solid) {
						return solid && GatePathHits(feet,*next,*solid,City::Router::Clearance);
					}));
					if (depth(feet)<=0.f && depth(*next)>0.f) {
						const float t=-depth(feet)/(depth(*next)-depth(feet));
						const float tangent=south ? Blend(feet.x,next->x,t)-shell.door.x : Blend(feet.z,next->z,t)-shell.door.z;
						entered|=std::fabs(tangent)<=shell.width*.5f-City::Router::Clearance;
					}
					feet=*next;
				}
				CHECK(entered && std::hypot(feet.x-claim.goal.x,feet.z-claim.goal.z)<=.04f && City::Venue(feet)==venue);
				place(enemy,City::FloorPoint(0.f,22.f),nullptr);
				tick(.01f);
				CHECK(claim.actor==kRosterSize && !claim.endpointLive);
			}
		}
	}
	const auto set=[&](std::size_t i,Point p) {
		const auto w=IsekaiCastleMap::ToWorld(p);
		stations[i].attackRange=1.55f;
		members[i]={{w.x,w.y,w.z},&stations[i],true,{FrontPlace::Court}};
		canFight[i]=true;
	};
	{
		// A test-only stall with a sight slit too narrow for a capsule.
		// The available outer stand can see the target, but the actor's
		// component contains only closer stands. Do not edit the live city.
		City::Router::Obstacles pocket{};
		const auto target=City::FloorPoint(0.f,60.f);
		const auto start=City::FloorPoint(0.f,60.73f);
		const auto wall=[&](float x0,float x1,float z0,float z1) {
			return IsekaiCastleMap::Bounds{{x0,target.y,z0},{x1,target.y+2.f,z1}};
		};
		pocket[0]=wall(-.64f,-.60f,58.80f,61.20f);
		pocket[1]=wall(.60f,.64f,58.80f,59.87f);
		pocket[2]=wall(.60f,.64f,60.13f,61.20f);
		pocket[3]=wall(-.64f,.64f,58.80f,58.84f);
		pocket[4]=wall(-.64f,.64f,61.16f,61.20f);
		const auto nominal=City::PlanContactGoals(target,pocket);
		CHECK(!nominal.tight && nominal.positions[0] && City::ClearContactLine(*nominal.positions[0],target,pocket));
		const auto venue=City::Venue(target);
		CHECK(venue && *venue>=City::kRooms && City::Venue(start)==venue);
		enum class Scenario { Pocket, LeftVenue, Insufficient, Guard, ShortReach };
		const auto guard=std::find_if(roster.begin()+kAttackerCount,roster.end(),[&](const auto& slot) {
			return IsekaiCastleMap::CourtWallResponseEligible(slot) && !City::ReservePost(slot);
		});
		CHECK(guard!=roster.end());
		for (const auto mode:{Scenario::Pocket,Scenario::LeftVenue,Scenario::Insufficient,Scenario::Guard,Scenario::ShortReach}) {
			const bool defending=mode==Scenario::Guard;
			const auto actor=defending ? static_cast<std::size_t>(guard-roster.begin()) : 0u;
			const auto enemy=defending ? 0u : kAttackerCount;
			const auto treatment=mode==Scenario::ShortReach ? City::Router::Obstacles{} : pocket;
			std::array<MemberFacts,kRosterSize> sample{};
			EcsSimpleEnemyAiComponent ai{};
			ai.attackRange=mode==Scenario::Insufficient ? City::kMinContactSpacing-.01f :
				mode==Scenario::ShortReach ? (City::kTightContactSpacing+City::kContactSpacing)*.5f : 1.55f;
			const auto put=[&](std::size_t i,Point p,EcsSimpleEnemyAiComponent* component) {
				const auto w=IsekaiCastleMap::ToWorld(p);
				sample[i]={{w.x,w.y,w.z},component,true,{FrontPlace::Court}};
			};
			put(actor,start,&ai);
			put(enemy,target,nullptr);
			const auto trial=std::make_unique<MistbankOrders>();
			trial->walls=treatment;
			trial->router=std::make_unique<City::Router>(treatment);
			const auto initial=City::PlanContactGoals(target,treatment);
			trial->router->WithApproachOptions(initial.positions,[&](const auto& cost) {
				const auto best=cost(start);
				if (mode==Scenario::ShortReach) {
					CHECK(std::isfinite(best.costSq) && best.index<initial.positions.size());
					CHECK(initial.positions[best.index] && !City::WithinContactReach(*initial.positions[best.index],target,ai.attackRange));
				} else CHECK(!std::isfinite(best.costSq)); // reproduces the old dropped contact
			});
			const auto tick=[&](float dt) {
				trial->Prepare(sample,roster,[&](auto i) { return i==actor ? City::ContactDuty::Infantry : City::ContactDuty::Unavailable; },
					[&](auto i) { return i==enemy; },dt);
			};
			tick(.19f);
			const auto& claim=trial->contact.slots[defending ? City::kVenueCount+*venue : *venue];
			CHECK(claim.actor==kRosterSize && claim.target==enemy && claim.retryTight && !claim.endpointLive);
			CHECK(!trial->Issued(actor,start,roster[actor]));
			if (mode==Scenario::LeftVenue) put(enemy,City::FloorPoint(38.5f,125.1f),nullptr);
			tick(.01f);
			if (mode==Scenario::LeftVenue) CHECK(!claim.retryTight && claim.target==kRosterSize);
			else CHECK(claim.retryTight && !claim.endpointLive); // no second solve in one budget
			tick(.19f);
			if (mode==Scenario::Pocket || mode==Scenario::Guard || mode==Scenario::ShortReach) {
				CHECK(claim.actor==actor && claim.target==enemy && claim.endpointLive && !claim.retryTight);
				CHECK(City::WithinContactReach(claim.goal,target,ai.attackRange) && City::ClearContactLine(claim.goal,target,treatment));
				CHECK(std::fabs(std::hypot(claim.goal.x-target.x,claim.goal.z-target.z)-City::kTightContactSpacing)<.001f);
				CHECK(trial->Issued(actor,start,roster[actor]));
			} else {
				CHECK(!claim.endpointLive && !claim.retryTight && claim.target==kRosterSize);
			}
		}
	}
	{
		// Two independently active streets. An attacker approaching behind the
		// market can take its posted guard off street duty only by entering.
		const auto trial=std::make_unique<MistbankOrders>();
		std::array<MemberFacts,kRosterSize> sample{};
		EcsSimpleEnemyAiComponent marketGuard{},civicGuard{};
		const auto market=guards[1],civic=guards[3];
		const auto marketStreet=City::kVenueCount+districtPosts[1]->adjoiningStreet;
		const auto civicStreet=City::kVenueCount+districtPosts[3]->adjoiningStreet;
		const std::size_t marketRoom=City::kVenueCount+1u;
		const auto at=[&](std::size_t actor,Point feet,EcsSimpleEnemyAiComponent* ai=nullptr) {
			const auto world=IsekaiCastleMap::ToWorld(feet);
			sample[actor]={{world.x,world.y,world.z},ai,true,{FrontPlace::Court}};
			if (ai) ai->attackRange=1.55f;
		};
		const auto front=City::FloorPoint(38.5f,111.f);
		const auto backEntry=outdoor(DoorPoint(marketShell,bMarket,-1.1f));
		const auto inMarket=outdoor(DoorPoint(marketShell,bMarket,1.25f));
		const auto civicFront=City::FloorPoint(-23.f,268.f);
		at(market,front,&marketGuard);
		at(civic,districtPosts[3]->feet,&civicGuard);
		at(0,City::FloorPoint(40.f,110.f));
		at(2,civicFront);
		bool intruderLaunched=false;
		const auto advance=[&] {
			trial->Prepare(sample,roster,[&](std::size_t i) {
				return i==market||i==civic ? City::ContactDuty::Infantry : City::ContactDuty::Unavailable;
			},[&](std::size_t i) { return i<3; },.19f,[&](std::size_t i,bool isActor) {
				return intruderLaunched && !isActor && i==1;
			});
		};
		for (int tick=0;tick<4;++tick) advance();
		CHECK(trial->contact.slots[marketStreet].actor==market && trial->contact.slots[marketStreet].endpointLive);
		CHECK(trial->contact.slots[civicStreet].actor==civic && trial->contact.slots[civicStreet].endpointLive);
		at(1,backEntry);
		advance();
		CHECK(trial->contact.slots[marketStreet].actor==market); // standing outside is not an intrusion
		auto overMarket=inMarket;
		overMarket.y+=1.f;
		at(1,overMarket);
		sample[1].grounded=false;
		intruderLaunched=true;
		advance();
		CHECK(trial->contact.slots[marketStreet].actor==market); // cannot create a room contact in the air
		at(1,inMarket);
		intruderLaunched=false;
		const auto old=trial->Issued(market,front,roster[market]);
		CHECK(old);
		const auto worldOld=IsekaiCastleMap::ToWorld(*old);
		marketGuard.localStation={worldOld.x,worldOld.y,worldOld.z};
		marketGuard.localStationActive=true;
		trial->last[market]=worldOld;
		advance();
		CHECK(!marketGuard.localStationActive && trial->contact.slots[marketStreet].actor==kRosterSize);
		const auto claim=trial->contact.slots[marketRoom];
		CHECK(claim.actor==market && claim.target==1u && claim.endpointLive);
		CHECK(trial->contact.slots[civicStreet].actor==civic);
		traceLeg(front,claim.goal);
		at(1,overMarket);
		sample[1].grounded=false;
		intruderLaunched=true;
		advance();
		CHECK(trial->contact.slots[marketRoom].actor==market && trial->contact.slots[marketRoom].suspendedByHit);
		CHECK(trial->contact.slots[marketStreet].actor==kRosterSize && !trial->Issued(market,front,roster[market]));
		at(1,backEntry);
		intruderLaunched=false;
		for (int tick=0;tick<4;++tick) advance();
		CHECK(trial->contact.slots[marketRoom].actor==kRosterSize);
		CHECK(trial->contact.slots[marketStreet].actor==market && trial->contact.slots[civicStreet].actor==civic);
	}
	{
		const auto& place=kBuildings[0].shell;
		const auto outside=DoorPoint(place,place.doors[0],-1.10f);
		set(0,City::FloorPoint(outside.x,outside.z));
		set(kAttackerCount,cramped[0].second);
		const auto trial=std::make_unique<MistbankOrders>();
		trial->Prepare(members,roster,[&](std::size_t i) {
			return canFight[i] ? City::ContactDuty::Infantry : City::ContactDuty::Unavailable;
		},[&](std::size_t i) { return canFight[i]; },.19f);
		const auto& claim=trial->contact.slots[0];
		CHECK(claim.actor==0 && claim.target==kAttackerCount && claim.endpointLive);
		CHECK(City::WithinContactReach(claim.goal,cramped[0].second,1.55f));
		CHECK(trial->Issued(0,MistbankOrders::LocalFeet(members[0].feet),roster[0],actualRadius));
	}
	// Immediate multiple grounded contacts; no stochastic battle or movement.
	set(0,City::FloorPoint(-23.f,54.5f));
	set(1,City::FloorPoint(38.5f,111.f));
	set(kAttackerCount,districtPosts[0]->feet);
	set(kAttackerCount+1,districtPosts[1]->feet);
	const auto director=std::make_unique<MistbankOrders>();
	using Duty=City::ContactDuty;
	const auto available=[&](std::size_t i) { return canFight[i] ? Duty::Infantry : Duty::Unavailable; };
	const auto targetable=[&](std::size_t i) { return canFight[i]; };
	for (std::size_t i=0;i<MistbankOrders::Contacts::Size;++i)
		director->Prepare(members,roster,available,targetable,.19f);
	const auto a=director->contact.slots[0],b=director->contact.slots[1];
	CHECK(a.actor==0 && a.target==kAttackerCount && a.endpointLive);
	CHECK(b.actor==1 && b.target==kAttackerCount+1 && b.endpointLive);
	CHECK(director->contact.slots[City::kVenueCount+City::kRooms].actor==kAttackerCount);
	CHECK(director->Issued(0,MistbankOrders::LocalFeet(members[0].feet),roster[0]));
	CHECK(director->Issued(1,MistbankOrders::LocalFeet(members[1].feet),roster[1]));

	// Pin the same market contact beside its authored merchant table. This
	// pose clears the body but not the planning skin, as after crowd contact.
	{
		const auto recovery=std::make_unique<MistbankOrders>();
		const auto& hall=kBuildings[1].shell;
		const auto table=FurnishingBox(hall,kMarket[2]);
		const float z=(table.lower.z+table.upper.z)*.5f;
		constexpr float radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
		const float edge=(radius+City::Router::Clearance)*.5f;
		const auto skinContact=City::FloorPoint(table.lower.x-edge,z);
		const auto insideBody=City::FloorPoint(table.lower.x-radius*.5f,z);
		CHECK(City::Venue(skinContact)==1u && !GatePathHits(skinContact,skinContact,table,radius));
		CHECK(GatePathHits(skinContact,skinContact,table,City::Router::Clearance));
		CHECK(!recovery->router->Next(skinContact,b.goal));
		recovery->eligible[b.actor]=true;
		auto& bound=recovery->contact.slots[1];
		bound=b;
		const auto leg=recovery->Issued(b.actor,skinContact,roster[b.actor],radius);
		CHECK(leg && leg->x<skinContact.x && City::Venue(*leg)==1u);
		CHECK(!GatePathHits(skinContact,*leg,table,radius));
		CHECK(bound.actor==b.actor && bound.target==b.target && bound.endpointLive);
		CHECK(recovery->Issued(b.actor,*leg,roster[b.actor],radius));
		CHECK(bound.actor==b.actor && bound.target==b.target && bound.endpointLive);
		CHECK(!recovery->Issued(b.actor,insideBody,roster[b.actor],radius) && !bound.endpointLive);
		bound=b;
		CHECK(!recovery->Issued(b.actor,skinContact,roster[b.actor]) && !bound.endpointLive);
		bound=b;
		const auto above=Point{skinContact.x,skinContact.y+1.f,skinContact.z};
		CHECK(!recovery->Issued(b.actor,above,roster[b.actor],radius) && !bound.endpointLive);
		bound=b;
		bound.suspendedByHit=true;
		CHECK(!recovery->Issued(b.actor,skinContact,roster[b.actor],radius) && bound.suspendedByHit);
		bound={};
		CHECK(!recovery->Issued(b.actor,skinContact,roster[b.actor],radius)); // no current duty to recover
		const auto guard=guards[1];
		recovery->eligible[guard]=true;
		const auto returnLeg=recovery->Issued(guard,skinContact,roster[guard],radius);
		CHECK(returnLeg && !GatePathHits(skinContact,*returnLeg,table,radius));
		CHECK(recovery->Issued(guard,*returnLeg,roster[guard],radius));
		CHECK(!recovery->Issued(guard,insideBody,roster[guard],radius));
	}

	// The target relocates through the same room's real main doorway side.
	// No venue or actor changes: only contact with the old endpoint expires.
	const auto& room=kBuildings[0].shell;
	const auto otherSide=DoorPoint(room,room.doors[0],2.f);
	const auto moved=City::FloorPoint(otherSide.x,otherSide.z);
	CHECK(City::Venue(moved)==0u && !City::WithinContactReach(a.goal,moved,1.55f));
	const auto previous=IsekaiCastleMap::ToWorld(a.goal);
	director->last[a.actor]=previous;
	stations[a.actor].localStation={previous.x,previous.y,previous.z};
	stations[a.actor].localStationActive=true;
	set(a.target,moved);
	director->Prepare(members,roster,available,targetable,.01f);
	CHECK(!stations[a.actor].localStationActive);
	CHECK(director->contact.slots[0].actor==a.actor && !director->contact.slots[0].endpointLive);
	CHECK(!director->Issued(a.actor,MistbankOrders::LocalFeet(members[a.actor].feet),roster[a.actor]));
	CHECK(director->contact.slots[1].endpointLive && director->contact.slots[1].actor==b.actor);
	const auto liveCount=[&] {
		return std::count_if(director->contact.slots.begin(),director->contact.slots.end(),
			[](const auto& claim) { return claim.endpointLive; });
	};
	// New room requests still get their turn even while another room needs
	// repair. Only one search is accepted on each of these two review ticks.
	const auto beforeFairTurn=liveCount();
	set(2,districtPosts[2]->feet);
	set(kAttackerCount+2,districtPosts[2]->feet);
	director->repairFirst=false;
	director->Prepare(members,roster,available,targetable,.19f);
	CHECK(liveCount()==beforeFairTurn+1 && !director->contact.slots[0].endpointLive);
	director->Prepare(members,roster,available,targetable,.19f);
	CHECK(liveCount()==beforeFairTurn+2);
	const auto repaired=director->contact.slots[0];
	CHECK(repaired.actor==a.actor && repaired.target==a.target && repaired.endpointLive);
	CHECK(City::WithinContactReach(repaired.goal,moved,1.55f) &&
		City::ClearContactLine(repaired.goal,moved,*obstacles));
	CHECK(director->Issued(a.actor,MistbankOrders::LocalFeet(members[a.actor].feet),roster[a.actor]));
	// Within reach alone is insufficient when a partition cuts the last leg.
	City::Router::Obstacles partition{};
	const Point nearTarget{moved.x+1.f,moved.y,moved.z};
	CHECK(City::WithinContactReach(nearTarget,moved,1.55f) && City::ClearContactLine(nearTarget,moved,partition));
	partition[0]=Bounds{{moved.x+.4f,moved.y-.01f,moved.z-1.f},{moved.x+.6f,moved.y+2.f,moved.z+1.f}};
	CHECK(!City::ClearContactLine(nearTarget,moved,partition));
	CHECK(!City::WithinContactReach(moved,moved,1.55f));

	// Reuse the existing live room claims and inject hit/grounding facts.
	// No animation, physics sim, timer luck or victory is needed.
	std::array<float,kRosterSize> stun{};
	std::array<bool,kRosterSize> traversing{};
	const auto airborneHit=[&](std::size_t i,bool) {
		return City::HoldContactDuringHit(MistbankOrders::LocalFeet(members[i].feet),canFight[i],
			members[i].grounded,traversing[i],stun[i]);
	};
	const auto knockUp=[&](std::size_t i) {
		members[i].grounded=false;
		members[i].feet.y+=.65f;
		stun[i]=.2f;
	};
	const auto actorGround=MistbankOrders::LocalFeet(members[a.actor].feet);
	director->last[a.actor]=previous;
	stations[a.actor].localStation={previous.x,previous.y,previous.z};
	stations[a.actor].localStationActive=true;
	knockUp(a.target);
	director->Prepare(members,roster,available,targetable,.19f,airborneHit);
	CHECK(!stations[a.actor].localStationActive);
	CHECK(director->contact.slots[0].actor==a.actor && director->contact.slots[0].target==a.target);
	CHECK(director->contact.slots[0].suspendedByHit);
	CHECK(!director->Issued(a.actor,actorGround,roster[a.actor]));
	CHECK(director->contact.slots[1].actor==b.actor && director->contact.slots[1].endpointLive);
	knockUp(a.actor);
	set(a.target,moved); // the target lands, but the assigned soldier is still in the air
	director->Prepare(members,roster,available,targetable,.19f,airborneHit);
	CHECK(director->contact.slots[0].actor==a.actor && director->contact.slots[0].suspendedByHit);
	CHECK(!director->eligible[a.actor] && !director->Issued(a.actor,actorGround,roster[a.actor]));
	set(a.actor,actorGround);
	director->Prepare(members,roster,available,targetable,.01f,airborneHit);
	CHECK(director->contact.slots[0].actor==a.actor && !director->contact.slots[0].suspendedByHit);
	CHECK(director->Issued(a.actor,actorGround,roster[a.actor]));
	knockUp(a.target);
	director->Prepare(members,roster,available,targetable,.01f,airborneHit);
	CHECK(director->contact.slots[0].suspendedByHit);
	set(a.target,districtPosts[2]->feet); // landing, not the old airborne XZ, owns the venue
	director->Prepare(members,roster,available,targetable,.01f,airborneHit);
	CHECK(director->contact.slots[0].actor==kRosterSize);
	CHECK(!director->Issued(a.actor,actorGround,roster[a.actor]));
	CHECK(City::HoldContactDuringHit({moved.x,moved.y+.65f,moved.z},true,false,false,.2f));
	CHECK(!City::HoldContactDuringHit(moved,true,false,true,.2f));
	CHECK(!City::HoldContactDuringHit(moved,true,false,false,0.f));
	CHECK(!City::HoldContactDuringHit(moved,false,false,false,.2f));
	CHECK(!City::HoldContactDuringHit({moved.x,moved.y-.04f,moved.z},true,false,false,.2f));
	CHECK(!City::HoldContactDuringHit({0.f,moved.y+.65f,-20.f},true,false,false,.2f));

	canFight[kAttackerCount]=false;
	members[kAttackerCount].grounded=false;
	director->Prepare(members,roster,available,targetable,.01f);
	CHECK(director->contact.slots[0].actor==kRosterSize);
	CHECK(director->contact.slots[1].actor==b.actor);

	// Guaranteed simultaneous indoor contacts. Artificially put the civic
	// defender closer to the workshop than its own guard; district ownership
	// prevents the distant fight from draining the city hall position.
	members={};
	canFight={};
	set(0,districtPosts[2]->feet);
	set(1,districtPosts[3]->feet);
	const auto y=districtPosts[2]->feet.y;
	set(guards[3],{districtPosts[2]->feet.x-1.f,y,districtPosts[2]->feet.z});
	set(guards[2],City::FloorPoint(66.f,180.5f));
	const auto north=std::make_unique<MistbankOrders>();
	for (std::size_t i=0;i<MistbankOrders::Contacts::Size;++i)
		north->Prepare(members,roster,available,targetable,.19f);
	CHECK(north->contact.slots[City::kVenueCount+2].actor==guards[2]);
	CHECK(north->contact.slots[City::kVenueCount+3].actor==guards[3]);
	canFight[1]=false;
	north->Prepare(members,roster,available,targetable,.01f);
	CHECK(north->contact.slots[City::kVenueCount+3].actor==kRosterSize);
	CHECK(north->Issued(guards[3],MistbankOrders::LocalFeet(members[guards[3]].feet),roster[guards[3]]));

	members={}; canFight={};
	set(0,districtPosts[4]->feet);
	set(1,districtPosts[5]->feet);
	set(guards[4],granaryStreet);
	set(guards[5],watchStreet);
	const auto service=std::make_unique<MistbankOrders>();
	for (std::size_t i=0;i<2*MistbankOrders::Contacts::Size;++i)
		service->Prepare(members,roster,available,targetable,.19f);
	CHECK(service->contact.slots[City::kVenueCount+4].actor==guards[4]);
	CHECK(service->contact.slots[City::kVenueCount+5].actor==guards[5]);
	CHECK(service->Issued(guards[4],MistbankOrders::LocalFeet(members[guards[4]].feet),roster[guards[4]]));
	CHECK(service->Issued(guards[5],MistbankOrders::LocalFeet(members[guards[5]].feet),roster[guards[5]]));
	canFight[0]=false;
	service->Prepare(members,roster,available,targetable,.01f);
	CHECK(service->contact.slots[City::kVenueCount+4].actor==kRosterSize);
	CHECK(service->contact.slots[City::kVenueCount+5].actor==guards[5]);

	// One defender in the real market hall. The closer reserve has a bow,
	// but the infantry gets the connected route before them.
	members={}; canFight={};
	const auto bow=std::find_if(roster.begin(),roster.begin()+kAttackerCount,
		[](const Slot& slot){ return slot.role==Role::Archer && !slot.player; });
	CHECK(bow!=roster.begin()+kAttackerCount);
	const auto bowIndex=static_cast<std::size_t>(bow-roster.begin());
	const auto& market=kBuildings[1].shell;
	const auto door=DoorPoint(market,market.doors[0],-2.f);
	set(bowIndex,City::FloorPoint(door.x,door.z));
	stations[bowIndex].attackRange=18.f;
	set(0,City::FloorPoint(-23.f,54.5f));
	set(kAttackerCount,districtPosts[1]->feet);
	const auto reserveDuty=[&](std::size_t i) {
		return i==bowIndex && canFight[i] ? Duty::BowReserve : available(i);
	};
	const auto lastOpponent=[&](std::size_t i){ return i==kAttackerCount && canFight[i]; };
	const auto seek=std::make_unique<MistbankOrders>();
	seek->Prepare(members,roster,reserveDuty,lastOpponent,.19f);
	CHECK(seek->contact.slots[1].actor==0 && !seek->BowContact(bowIndex));
	{
		// No sword claim exists for the bow: infantry already owns the
		// authored indoor contact. A verified shot can be offered independently.
		constexpr auto target=kAttackerCount;
		const auto unusedBow=std::find_if(std::next(bow),roster.begin()+kAttackerCount,
			[](const Slot& slot){return slot.role==Role::Archer && !slot.player;});
		CHECK(unusedBow!=roster.begin()+kAttackerCount);
		const auto second=static_cast<std::size_t>(unusedBow-roster.begin());
		seek->eligible[second]=true;
		seek->duty[second]=Duty::BowReserve;
		unsigned traces=0;
		const auto rank=[&](std::size_t actor,std::size_t enemy) {
			CHECK(actor==bowIndex || actor==second);
			CHECK(enemy==target);
			return actor==bowIndex ? 12.f : 16.f;
		};
		const auto sight=[&](std::size_t actor,std::size_t enemy) {
			CHECK(enemy==target);
			CHECK(actor==(traces==0 ? bowIndex : second));
			++traces;
			return actor==second;
		};
		const auto shot=seek->SelectDirectBow(1,target,rank,sight);
		CHECK(shot && shot->actor==second && shot->target==target && traces==2u);
		CHECK(seek->contact.slots[1].actor==0 && !seek->BowContact(second));
		CHECK(!seek->SelectDirectBow(2,target,rank,sight));
		CHECK(!seek->SelectDirectBow(1,std::nullopt,rank,sight));
		CHECK(!seek->SelectDirectBow(1,bowIndex,rank,sight) && traces==2u);
		CHECK(!seek->SelectDirectBow(1,target,rank,[](auto,auto){return false;})); // no real safe shot
		const auto onlySupplied=seek->SelectDirectBow(1,target,[&](std::size_t actor,std::size_t) {
			return actor==second ? 16.f : (std::numeric_limits<float>::infinity)();
		},[&](std::size_t actor,std::size_t){return actor==second;});
		CHECK(onlySupplied && onlySupplied->actor==second); // host filters dry/disabled/out-of-range bows
	}
	canFight[0]=false;
	seek->Prepare(members,roster,reserveDuty,lastOpponent,.19f);
	CHECK(seek->BowContact(bowIndex)==kAttackerCount);
	CHECK(City::WithinContactReach(seek->contact.slots[1].goal,districtPosts[1]->feet,IsekaiCastleMap::kWallArcherSwordRange));
	CHECK(seek->Issued(bowIndex,MistbankOrders::LocalFeet(members[bowIndex].feet),roster[bowIndex]));
	knockUp(kAttackerCount);
	seek->Prepare(members,roster,reserveDuty,lastOpponent,.01f,airborneHit);
	CHECK(seek->contact.slots[1].actor==bowIndex && seek->contact.slots[1].suspendedByHit);
	CHECK(!seek->BowContact(bowIndex) && !seek->Issued(bowIndex,MistbankOrders::LocalFeet(members[bowIndex].feet),roster[bowIndex]));
	set(kAttackerCount,districtPosts[1]->feet);
	seek->Prepare(members,roster,reserveDuty,lastOpponent,.01f,airborneHit);
	CHECK(seek->BowContact(bowIndex)==kAttackerCount);
	canFight[kAttackerCount]=false;
	seek->Prepare(members,roster,reserveDuty,lastOpponent,.01f);
	CHECK(!seek->BowContact(bowIndex) && !seek->Issued(bowIndex,MistbankOrders::LocalFeet(members[bowIndex].feet),roster[bowIndex]));
	canFight[kAttackerCount]=true;
	set(bowIndex,{0.f,0.f,0.f}); // outside the district route domain
	seek->Prepare(members,roster,reserveDuty,lastOpponent,.19f);
	CHECK(!seek->BowContact(bowIndex));
	CHECK(!City::PreferContactRoute(Duty::Infantry,(std::numeric_limits<float>::infinity)(),Duty::BowReserve,2.f));
	CHECK(!City::PreferContactRoute(Duty::BowReserve,1.f,Duty::Infantry,9.f));

	// Directly establish the city order; exercise its second door using the
	// real map and street cost field, never a battle or a character simulation.
	{
		members={}; canFight={};
		constexpr std::size_t hall=1, primary=0, streetSpare=1, busy=2, enemy=kAttackerCount;
		const auto enemyFeet=City::FloorPoint(38.5f,126.f);
		const auto primaryFeet=City::FloorPoint(38.5f,124.56f);
		const auto approach=City::FloorPoint(38.5f,118.f);
		const auto rearPosts=City::OtherDoorPosts(hall,0);
		CHECK(rearPosts[0] && rearPosts[1] && !City::OtherDoorPosts(hall,2)[0]);
		CHECK(City::Venue(enemyFeet)==hall && City::Venue(primaryFeet)==hall);
		CHECK(City::WithinContactReach(primaryFeet,enemyFeet,1.55f) &&
			City::ClearContactLine(primaryFeet,enemyFeet,*obstacles));
		for (const auto& guard:rearPosts) {
			CHECK(guard->z>market.north && City::OnFloor(*guard));
			CHECK(std::fabs(guard->x-market.doors[1].axis)>
				market.doors[1].width*.5f+IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters);
		}
		set(primary,approach);
		set(streetSpare,City::FloorPoint(50.8f,119.f));
		set(busy,*rearPosts[0]); // nearest in the street, but already attached to other work
		set(enemy,enemyFeet);
		const auto team=std::make_unique<MistbankOrders>();
		auto& lead=team->contact.slots[hall];
		lead.actor=primary; lead.target=enemy; lead.goal=primaryFeet; lead.observedTarget=enemyFeet; lead.endpointLive=true;
		bool busyAvailable=false; // e.g. already holds a stair or engineering order at the host
		const auto roomDuty=[&](std::size_t i) {
			if (i==busy && busyAvailable) return Duty::BowReserve;
			return (i==primary || i==streetSpare) && canFight[i] ? Duty::Infantry : Duty::Unavailable;
		};
		const auto roomEnemy=[&](std::size_t i) { return i==enemy && canFight[i]; };
		const auto feet=[&](std::size_t i) { return MistbankOrders::LocalFeet(members[i].feet); };
		team->Prepare(members,roster,roomDuty,roomEnemy,.19f);
		CHECK(!team->street && team->streetSupport[hall].actor==kRosterSize);
		set(primary,primaryFeet);
		canFight[streetSpare]=false;
		busyAvailable=true; // an available bow reserve must not become the flank
		team->Prepare(members,roster,roomDuty,roomEnemy,.19f);
		CHECK(!team->street && team->streetSupport[hall].actor==kRosterSize);
		canFight[streetSpare]=true;
		team->Prepare(members,roster,roomDuty,roomEnemy,.19f);
		auto& flank=team->streetSupport[hall];
		CHECK(team->street && flank.actor==streetSpare && flank.primary==primary && flank.target==enemy);
		CHECK(lead.actor==primary && lead.endpointLive);
		CHECK(flank.post.z>market.north);
		CHECK(!team->Issued(busy,feet(busy),roster[busy]));
		auto at=feet(streetSpare);
		const auto streetBoxes=City::StreetOnlyObstacles(*obstacles);
		for (std::size_t r=0;r<kBuildings.size();++r) {
			const auto& site=kBuildings[r].shell;
			for (std::size_t d=0;d<2;++d) {
				const auto outsideDoor=DoorPoint(site,site.doors[d],-.08f);
				const auto insideDoor=DoorPoint(site,site.doors[d],.08f);
				const auto otherInside=DoorPoint(site,site.doors[1-d],.08f);
				const auto floor=[](Point p) { return City::FloorPoint(p.x,p.z); };
				const auto prev=floor(outsideDoor),now=floor(insideDoor),farFeet=floor(otherInside);
				const auto streetVenue=City::Venue(prev);
				CHECK(streetVenue && *streetVenue>=City::kRooms && City::Venue(now)==r && City::Venue(farFeet)==r);
				City::RoomIngressHistory passage;
				passage.Observe(now,City::Venue(now)); // appearing inside proves nothing
				CHECK(!passage.DoorFor(r));
				passage.Observe(prev,streetVenue);
				passage.Observe(now,City::Venue(now));
				CHECK(passage.DoorFor(r)==d);
				passage.Observe(farFeet,City::Venue(farFeet)); // well past the midpoint
				CHECK(passage.DoorFor(r)==d);
				const auto opposite=City::OtherDoorPosts(r,*passage.DoorFor(r));
				// Only the motion samples approach within the street graph's
				// hull clearance; graph queries start in the actual street.
				const auto streetStart=floor(DoorPoint(site,site.doors[d],-1.45f));
				team->street->WithApproachOptions(opposite,[&](const auto& cost) {
					const auto route=cost(streetStart);
					CHECK(std::isfinite(route.costSq) && route.index<opposite.size());
				});
				const auto otherOutside=floor(DoorPoint(site,site.doors[1-d],-.08f));
				City::RoomEgressHistory leaving;
				const auto threshold=floor(DoorPoint(site,site.doors[d],0.f));
				const auto thresholdVenue=City::Venue(threshold);
				CHECK(thresholdVenue && *thresholdVenue>=City::kRooms);
				leaving.Observe(now,r);
				leaving.Observe(threshold,thresholdVenue);
				CHECK(!leaving.Now()); // touching the plane isn't taking the street
				leaving.Observe(now,r);
				CHECK(!leaving.Now()); // backing in still leaves the flank watching its exit
				leaving.Observe(threshold,thresholdVenue);
				leaving.Observe(threshold,thresholdVenue);
				CHECK(!leaving.Now()); // stationary exactly on a door plane
				leaving.Observe(prev,streetVenue);
				CHECK(leaving.Now() && leaving.Now()->room==r && leaving.Now()->door==d &&
					leaving.Now()->street==streetVenue);
				leaving.Observe(prev,streetVenue);
				CHECK(!leaving.Now());
				leaving.Observe(now,r);
				leaving.Observe(threshold,thresholdVenue);
				leaving.Observe(threshold,{});
				leaving.Observe(prev,streetVenue);
				CHECK(!leaving.Now()); // lost grounding at the threshold cancels the sample
				leaving.Observe(now,r);
				CHECK(!leaving.Now());
				leaving.Observe(prev,streetVenue);
				CHECK(leaving.Now() && leaving.Now()->room==r && leaving.Now()->door==d &&
					leaving.Now()->street==streetVenue);
				leaving.Observe(prev,streetVenue);
				CHECK(!leaving.Now()); // one step, never a persistent order
				leaving.Observe(now,r);
				leaving.Observe(now,{});
				leaving.Observe(prev,streetVenue);
				CHECK(!leaving.Now()); // do not promote a target across unobserved/airborne feet
				passage.Observe(otherOutside,City::Venue(otherOutside));
				CHECK(!passage.DoorFor(r));
				passage.Observe(farFeet,City::Venue(farFeet));
				CHECK(passage.DoorFor(r)==1-d); // genuine exit and re-entry changes the branch
				passage.Observe(prev,streetVenue);
				passage.Observe({now.x,now.y+.65f,now.z},{});
				passage.Observe(now,City::Venue(now));
				CHECK(!passage.DoorFor(r)); // discontinuous/airborne history cannot establish a portal
				const auto& testedDoor=site.doors[d];
				auto wallPrev=prev,wallNow=now;
				const float beyond=testedDoor.width*.5f+.02f;
				if (AlongX(testedDoor.edge)) { wallPrev.x+=beyond; wallNow.x+=beyond; }
				else { wallPrev.z+=beyond; wallNow.z+=beyond; }
				wallPrev=floor(wallPrev); wallNow=floor(wallNow);
				CHECK(City::Venue(wallNow)==r && City::Venue(wallPrev)!=r);
				passage.Observe(wallPrev,City::Venue(wallPrev));
				passage.Observe(wallNow,City::Venue(wallNow));
				CHECK(!passage.DoorFor(r));
				leaving.Observe(wallNow,r);
				leaving.Observe(wallPrev,City::Venue(wallPrev));
				CHECK(!leaving.Now()); // both spaces change, but the segment crossed a wall
				auto wallThreshold=threshold;
				if (AlongX(testedDoor.edge)) wallThreshold.x=wallPrev.x;
				else wallThreshold.z=wallPrev.z;
				wallThreshold=floor(wallThreshold);
				leaving.Observe(wallNow,r);
				CHECK(leaving.Observe(wallThreshold,City::Venue(wallThreshold))!=r);
				leaving.Observe(wallPrev,City::Venue(wallPrev));
				CHECK(!leaving.Now()); // only the actual aperture may retain room ownership
			}
		}
		std::size_t legs=0;
		const auto straight=std::hypot(at.x-flank.post.x,at.z-flank.post.z);
		const auto routeLimit=static_cast<std::size_t>(std::ceil(straight/IsekaiCastleMap::kFieldSpacing))+32u;
		for (; legs<routeLimit && (at.x!=flank.post.x || at.z!=flank.post.z);++legs) {
			const auto next=team->Issued(streetSpare,at,roster[streetSpare]);
			CHECK(next && City::OnFloor(*next) && IsekaiLocalStationArrival::AcceptsWaypointHeight(next->y-at.y));
			for (std::size_t shellIndex=0;shellIndex<City::kRooms;++shellIndex)
				CHECK(!GatePathHits(at,*next,*streetBoxes[City::kFloorObstacles+shellIndex],City::StreetRouter::Clearance));
			at=*next;
		}
		CHECK(legs>1 && legs<routeLimit && at.x==flank.post.x && at.z==flank.post.z);
		CHECK(team->Issued(streetSpare,at,roster[streetSpare]));

		// A new primary assignment gets the soldier back immediately. As the
		// target exits to the street the room hold also clears independently.
		auto& itsOtherOrder=team->contact.slots[City::kRooms];
		const auto streetEnemy=City::FloorPoint(0.f,60.f);
		set(enemy+1,streetEnemy);
		itsOtherOrder.actor=streetSpare; itsOtherOrder.target=enemy+1;
		itsOtherOrder.goal=City::FloorPoint(streetEnemy.x+1.44f,streetEnemy.z); itsOtherOrder.observedTarget=streetEnemy;
		itsOtherOrder.endpointLive=true;
		team->Prepare(members,roster,roomDuty,[&](auto i){ return roomEnemy(i) || i==enemy+1; },.01f);
		CHECK(flank.actor==kRosterSize && itsOtherOrder.actor==streetSpare);
		itsOtherOrder={};
		team->Prepare(members,roster,roomDuty,roomEnemy,.19f);
		CHECK(flank.actor==streetSpare);
		set(enemy,*rearPosts[0]);
		team->Prepare(members,roster,roomDuty,roomEnemy,.01f);
		CHECK(flank.actor==kRosterSize && !team->Issued(streetSpare,at,roster[streetSpare]));

		// Forbid both authentic rear posts. Failed paths yield no fake hold.
		set(enemy,enemyFeet);
		lead.actor=primary; lead.target=enemy; lead.goal=primaryFeet; lead.observedTarget=enemyFeet; lead.endpointLive=true;
		auto blockedStreets=streetBoxes;
		for (const auto& p:rearPosts) {
			// The authored budget is full. Move two distant colliders in this
			// synthetic negative to the two posts, rather than enlarging it.
			const auto background=std::find_if(blockedStreets.begin(),blockedStreets.begin()+City::kFloorObstacles,
				[&](const auto& obstacle){ return obstacle && obstacle->lower.z>market.north+30.f; });
			CHECK(background!=blockedStreets.begin()+City::kFloorObstacles);
			*background=IsekaiCastleMap::Bounds{{p->x-.2f,p->y,p->z-.2f},{p->x+.2f,p->y+2.f,p->z+.2f}};
		}
		team->street->UpdateObstacles(blockedStreets);
		team->Prepare(members,roster,roomDuty,roomEnemy,.19f);
		CHECK(lead.endpointLive && flank.actor==kRosterSize && !team->Issued(streetSpare,at,roster[streetSpare]));

		// Both forces are now deep in the hall, beside the far portal. The
		// next assignment still goes to the north side, not back to the
		// already used south door simply because the lead got closer to north.
		team->street->UpdateObstacles(streetBoxes);
		const auto farLead=DoorPoint(market,market.doors[1],1.45f);
		const auto farEnemy=DoorPoint(market,market.doors[1],2.88f);
		set(primary,farLead);
		set(enemy,farEnemy);
		CHECK(City::Venue(farLead)==hall && City::ClearContactLine(farLead,farEnemy,*obstacles));
		lead.actor=primary; lead.target=enemy; lead.goal=farLead; lead.observedTarget=farEnemy; lead.endpointLive=true;
		team->Prepare(members,roster,roomDuty,roomEnemy,.19f);
		CHECK(flank.actor==streetSpare && flank.post.z>market.north);

		// Deterministic contact transfer after the flank arrives on the real
		// northern street. No solution is needed to check the command handoff.
		const auto floor=[](Point p){return City::FloorPoint(p.x,p.z);};
		const auto portalIn=[&](std::size_t d){return floor(DoorPoint(market,market.doors[d],.12f));};
		const auto portalOut=[&](std::size_t d){return floor(DoorPoint(market,market.doors[d],-.12f));};
		const auto readyHandoff=[&](std::size_t targetDoor) {
			members={}; canFight={};
			const auto approachInside=floor(DoorPoint(market,market.doors[targetDoor],1.38f));
			set(primary,approachInside);
			set(enemy,portalIn(targetDoor));
			set(streetSpare,*rearPosts[0]);
			auto scenario=std::make_unique<MistbankOrders>();
			scenario->ingress[primary].Observe(portalOut(0),City::Venue(portalOut(0)));
			scenario->ingress[primary].Observe(portalIn(0),hall);
			auto& prior=scenario->contact.slots[hall];
			prior.actor=primary; prior.target=enemy; prior.goal=approachInside;
			prior.observedTarget=portalIn(targetDoor); prior.endpointLive=true;
			scenario->streetSupport[hall]={streetSpare,primary,enemy,1u,*rearPosts[0],{}};
			scenario->review=.18f; // arrange an observation before the next scheduled solve
			scenario->Prepare(members,roster,roomDuty,roomEnemy,.01f);
			CHECK(scenario->contact.slots[hall].endpointLive && scenario->streetSupport[hall].actor==streetSpare);
			return scenario;
		};
		{
			auto handoff=readyHandoff(1);
			const auto streetAtExit=City::Venue(portalOut(1));
			CHECK(streetAtExit && *streetAtExit>=City::kRooms);
			// The old movement target belonged to the room flank. Changing
			// roles removes it once; it is never used for the street attack.
			const auto oldOrder=ToWorld(*rearPosts[0]);
			handoff->last[streetSpare]=oldOrder;
			stations[streetSpare].localStationActive=true;
			stations[streetSpare].localStation={oldOrder.x,oldOrder.y,oldOrder.z};
			const auto threshold=floor(DoorPoint(market,market.doors[1],0.f));
			set(enemy,threshold);
			// A temporarily stale attack endpoint is not a reason to abandon
			// an already assigned rear door while the same foe is in the room.
			handoff->contact.slots[hall].endpointLive=false;
			handoff->Prepare(members,roster,roomDuty,roomEnemy,.01f);
			CHECK(handoff->contact.slots[hall].actor==primary && handoff->streetSupport[hall].actor==streetSpare);
			CHECK(handoff->contact.slots[*streetAtExit].actor==kRosterSize);
			set(enemy,portalIn(1));
			handoff->Prepare(members,roster,roomDuty,roomEnemy,.01f);
			CHECK(handoff->streetSupport[hall].actor==streetSpare);
			set(enemy,threshold);
			handoff->Prepare(members,roster,roomDuty,roomEnemy,.01f);
			CHECK(handoff->streetSupport[hall].actor==streetSpare && handoff->contact.slots[*streetAtExit].actor==kRosterSize);
			set(enemy,portalOut(1));
			handoff->Prepare(members,roster,roomDuty,roomEnemy,.01f);
			const auto& pursuit=handoff->contact.slots[*streetAtExit];
			CHECK(handoff->contact.slots[hall].actor==kRosterSize && handoff->streetSupport[hall].actor==kRosterSize);
			CHECK(pursuit.actor==streetSpare && pursuit.target==enemy && !pursuit.endpointLive);
			CHECK(!stations[streetSpare].localStationActive && !handoff->Issued(streetSpare,feet(streetSpare),roster[streetSpare]));
			handoff->Prepare(members,roster,roomDuty,roomEnemy,.19f);
			CHECK(pursuit.actor==streetSpare && pursuit.target==enemy && pursuit.endpointLive);
			CHECK(City::WithinContactReach(pursuit.goal,portalOut(1),1.55f) &&
				City::ClearContactLine(pursuit.goal,portalOut(1),*obstacles));
			CHECK(handoff->Issued(streetSpare,feet(streetSpare),roster[streetSpare]));
		}
		{
			auto wrongExit=readyHandoff(0);
			set(enemy,portalOut(0));
			wrongExit->Prepare(members,roster,roomDuty,roomEnemy,.01f);
			CHECK(wrongExit->streetSupport[hall].actor==kRosterSize);
			CHECK(wrongExit->contact.slots[*City::Venue(portalOut(0))].actor==kRosterSize);
		}
		{
			auto untargetable=readyHandoff(1);
			set(enemy,portalOut(1));
			untargetable->Prepare(members,roster,roomDuty,[](std::size_t){return false;},.01f);
			CHECK(untargetable->streetSupport[hall].actor==kRosterSize);
			CHECK(untargetable->contact.slots[*City::Venue(portalOut(1))].actor==kRosterSize);
		}
		{
			auto contested=readyHandoff(1);
			const auto outside=portalOut(1);
			auto& incumbent=contested->contact.slots[*City::Venue(outside)];
			set(enemy+1,outside); set(busy,*rearPosts[1]);
			incumbent.actor=busy; incumbent.target=enemy+1;
			set(enemy,outside);
			contested->Prepare(members,roster,roomDuty,[&](auto i){return roomEnemy(i) || i==enemy+1;},.01f);
			CHECK(incumbent.actor==busy && incumbent.target==enemy+1);
			CHECK(contested->streetSupport[hall].actor==kRosterSize);
		}
		{
			// Ordinary defender roster: two free mobile reserves and a closer
			// guard whose actual home is a different building.
			members={}; canFight={};
			const auto firstGuard=roster.begin()+kAttackerCount;
			const auto mobile=[](const auto& slot) {
				return IsekaiCastleMap::CourtWallResponseEligible(slot) && !City::ReservePost(slot);
			};
			const auto guard=std::find_if(firstGuard,roster.end(),mobile);
			CHECK(guard!=roster.end());
			const auto spare=std::find_if(guard+1,roster.end(),mobile);
			const auto posted=std::find_if(firstGuard,roster.end(),[&](const auto& slot) {
				const auto home=City::ReservePost(slot);
				return home && home->index!=hall;
			});
			CHECK(spare!=roster.end() && posted!=roster.end());
			const auto leadGuard=static_cast<std::size_t>(guard-roster.begin());
			const auto spareGuard=static_cast<std::size_t>(spare-roster.begin());
			const auto otherPostGuard=static_cast<std::size_t>(posted-roster.begin());
			constexpr std::size_t invader=0;
			const auto guardAt=floor(DoorPoint(market,market.doors[1],1.38f));
			set(leadGuard,portalOut(0));
			set(spareGuard,City::FloorPoint(50.8f,119.f));
			set(otherPostGuard,*rearPosts[0]);
			set(invader,portalIn(1));
			const auto defenders=std::make_unique<MistbankOrders>();
			auto& defending=defenders->contact.slots[City::kVenueCount+hall];
			defending.actor=leadGuard; defending.target=invader; defending.goal=guardAt;
			defending.observedTarget=portalIn(1); defending.endpointLive=true;
			const auto guardDuty=[&](auto i) {
				return canFight[i] && (i==leadGuard || i==spareGuard || i==otherPostGuard) ? Duty::Infantry : Duty::Unavailable;
			};
			const auto attacker=[&](auto i) { return i==invader && canFight[i]; };
			const auto findRelief=[&] {
				return std::find_if(defenders->streetSupport.begin(),defenders->streetSupport.end(),
					[&](const auto& support){return support.primary==leadGuard;});
			};
			defenders->Prepare(members,roster,guardDuty,attacker,.19f);
			CHECK(findRelief()==defenders->streetSupport.end()); // supporting a real ingress, not an order to approach
			set(leadGuard,portalIn(0));
			defenders->Prepare(members,roster,guardDuty,attacker,.19f);
			const auto rescue=findRelief();
			CHECK(rescue!=defenders->streetSupport.end());
			CHECK(rescue->actor==spareGuard && rescue->target==invader && rescue->watchedDoor==1u);
			CHECK(defending.actor==leadGuard && defending.endpointLive && rescue->post.z>market.north);
			CHECK(defenders->Issued(spareGuard,feet(spareGuard),roster[spareGuard]));
			const auto exit=portalOut(1);
			const auto streetVenue=City::Venue(exit);
			CHECK(streetVenue && City::IsStreetVenue(*streetVenue));
			auto& streetDefense=defenders->contact.slots[City::kVenueCount+*streetVenue];
			set(invader,floor(DoorPoint(market,market.doors[1],0.f)));
			defenders->Prepare(members,roster,guardDuty,attacker,.01f);
			CHECK(findRelief()==rescue && streetDefense.actor==kRosterSize);
			set(invader,exit);
			defenders->Prepare(members,roster,guardDuty,attacker,.01f);
			CHECK(findRelief()==defenders->streetSupport.end() && defending.actor==kRosterSize);
			CHECK(streetDefense.actor==spareGuard && streetDefense.target==invader && !streetDefense.endpointLive);
			CHECK(defenders->contact.slots[*streetVenue].actor==kRosterSize);
			defenders->Prepare(members,roster,guardDuty,attacker,.19f);
			CHECK(streetDefense.endpointLive && streetDefense.actor==spareGuard);
		}
		{
			// One real market ingress; meanwhile a different defender moves
			// along the city's middle street, invalidating that local order.
			// The market detail must not require the entire city to fall idle.
			members={}; canFight={};
			const auto busyStart=City::FloorPoint(21.f,176.f);
			const auto first=City::FloorPoint(21.f,178.f), second=City::FloorPoint(21.f,184.f);
			const auto otherVenue=City::Venue(first);
			CHECK(otherVenue && City::Venue(second)==otherVenue && *otherVenue!=hall);
			CHECK(!City::WithinContactReach(first,second,2.f*1.55f));
			set(primary,approach);
			set(streetSpare,City::FloorPoint(50.8f,119.f));
			set(busy,busyStart);
			set(enemy,enemyFeet);
			set(enemy+1,first);
			const auto mixed=std::make_unique<MistbankOrders>();
			constexpr std::size_t response=3;
			auto& marketContact=mixed->contact.slots[hall];
			marketContact.actor=primary; marketContact.target=enemy;
			marketContact.goal=primaryFeet; marketContact.observedTarget=enemyFeet; marketContact.endpointLive=true;
			mixed->review=.18f;
			const auto mixedDuty=[&](std::size_t i) {
				return (i==primary || i==streetSpare || i==busy || i==response) && canFight[i] ?
					Duty::Infantry : Duty::Unavailable;
			};
			const auto mixedTarget=[&](std::size_t i) {
				return (i==enemy || i==enemy+1 || i==enemy+2) && canFight[i];
			};
			mixed->Prepare(members,roster,mixedDuty,mixedTarget,.01f);
			set(primary,primaryFeet);
			mixed->Prepare(members,roster,mixedDuty,mixedTarget,.01f);
			CHECK(mixed->ingress[primary].DoorFor(hall)==0u);
			mixed->Prepare(members,roster,mixedDuty,mixedTarget,.19f);
			auto& contact=mixed->contact.slots[*otherVenue];
			CHECK(contact.endpointLive && contact.actor==busy && contact.target==enemy+1);
			CHECK(!mixed->street && mixed->streetSupport[hall].actor==kRosterSize); // first contact has priority
			set(enemy+1,second);
			CHECK(!City::WithinContactReach(contact.goal,second,1.55f));
			mixed->Prepare(members,roster,mixedDuty,mixedTarget,.19f);
			const auto& relief=mixed->streetSupport[hall];
			CHECK(relief.actor==streetSpare && relief.watchedDoor==1u);
			CHECK(marketContact.endpointLive && marketContact.actor==primary && !contact.endpointLive);
			CHECK(!mixed->Issued(busy,busyStart,roster[busy])); // no old, out-of-reach endpoint
			CHECK(mixed->Issued(streetSpare,feet(streetSpare),roster[streetSpare]));
			const auto& customs=kBuildings[0].shell;
			set(response,outdoor(DoorPoint(customs,customs.doors[0],-1.10f)));
			set(enemy+2,cramped[0].second);
			mixed->Prepare(members,roster,mixedDuty,mixedTarget,.19f);
			const auto& newContact=mixed->contact.slots[0];
			CHECK(newContact.endpointLive && newContact.actor==response && newContact.target==enemy+2);
			CHECK(!contact.endpointLive && relief.actor==streetSpare); // first-contact/repair rotation persisted
			mixed->Prepare(members,roster,mixedDuty,mixedTarget,.19f);
			CHECK(contact.endpointLive && contact.actor==busy && contact.target==enemy+1);
			CHECK(City::WithinContactReach(contact.goal,second,1.55f) && relief.actor==streetSpare);
			canFight[streetSpare]=false;
			set(enemy+1,first);
			mixed->Prepare(members,roster,mixedDuty,mixedTarget,.19f);
			CHECK(contact.endpointLive && City::WithinContactReach(contact.goal,first,1.55f));
			CHECK(relief.actor==kRosterSize); // an unavailable borrowed soldier is relinquished
			stations[busy].attackRange=City::kMinContactSpacing*.5f; // this offline fixture cannot reach any legal stance
			set(enemy+1,second);
			mixed->Prepare(members,roster,mixedDuty,mixedTarget,.19f);
			CHECK(!contact.endpointLive && contact.retryTight && relief.actor==kRosterSize);
			canFight[streetSpare]=true;
			mixed->Prepare(members,roster,mixedDuty,mixedTarget,.19f);
			CHECK(relief.actor==streetSpare && !contact.endpointLive && contact.retryTight);
			stations[busy].attackRange=1.55f;
			mixed->Prepare(members,roster,mixedDuty,mixedTarget,.19f);
			CHECK(contact.endpointLive && contact.actor==busy && !contact.retryTight);
		}
	}
}
}

void InspectNorthWatchReserve(const GameplayTestLevelDesc& city,const GameplayTestLevelDesc& castle) {
	namespace Cache=IsekaiMistbankRearSupply;
	namespace City=IsekaiMistbankDistrict;
	using namespace IsekaiCastleMap;
	const auto pickup=Cache::kPickup;
	const auto floor=std::find_if(city.primitives.begin(),city.primitives.end(),[](const auto& part) {
		return part.name==Cache::kSupportName;
	});
	CHECK(floor!=city.primitives.end() && floor->colliderRole==PhysicsColliderRole::Ground);
	CHECK(Cache::CorrectFloor(true,true,floor->name,floor->position.y+floor->scale.y*.5f,1.f));
	CHECK(std::none_of(castle.primitives.begin(),castle.primitives.end(),[](const auto& part) { return part.name==Cache::kSupportName; }));
	CHECK(!Cache::CorrectFloor(false,true,Cache::kSupportName,pickup.y,1.f));
	CHECK(!Cache::CorrectFloor(true,false,Cache::kSupportName,pickup.y,1.f));
	CHECK(!Cache::CorrectFloor(true,true,"Mistbank.NorthGranary.Floor",pickup.y,1.f));
	CHECK(!Cache::CorrectFloor(true,true,Cache::kSupportName,pickup.y,.5f));
	CHECK(!Cache::CorrectFloor(true,true,Cache::kSupportName,pickup.y+.20f,1.f));
	CHECK(std::any_of(city.primitives.begin(),city.primitives.end(),[](const auto& part) {
		return part.name=="Mistbank.NorthWatch.SpareKit" && part.colliderRole==PhysicsColliderRole::Wall;
	}));
	CHECK(Cache::InRoom(pickup) && Cache::Inspect(pickup) && Cache::AtPickup(pickup));
	CHECK(Cache::Inspect({pickup.x-.46f,pickup.y,pickup.z}) && !Cache::AtPickup({pickup.x-.46f,pickup.y,pickup.z}));
	CHECK(!Cache::Inspect({pickup.x,pickup.y+1.f,pickup.z}));
	CHECK(!Cache::CanStartFromRearWard(City::FloorPoint(21.f,106.f)));
	CHECK(!Cache::CanStartFromRearWard(City::FloorPoint(-124.5f,268.f)));

	auto orders=std::make_unique<IsekaiCastleBattle::MistbankOrders>();
	CHECK(orders->router && orders->walls);
	ForEachDoorApproach(Cache::kSite,[](float x,float z) { return TriangleHeight(Map::City,x,z); },
		[&](const DoorApproach& approach) {
			CHECK(!Cache::InRoom(approach.outside) && Cache::InRoom(approach.inside));
			CHECK(Cache::CanStartFromRearWard(approach.outside));
			orders->router->WithApproachCosts({pickup,std::nullopt},[&](auto cost) {
				CHECK(std::isfinite(cost(approach.outside)[0]));
			});
			auto feet=approach.outside;
			Cache::Router::RoutePlan path{};
			CHECK(!Cache::Next(nullptr,feet,path));
			unsigned legs=0;
			for (; !Cache::AtPickup(feet) && legs<32; ++legs) {
				const auto next=Cache::Next(orders->router.get(),feet,path);
				CHECK(next && (next->x!=feet.x || next->z!=feet.z) &&
					IsekaiLocalStationArrival::AcceptsWaypointHeight(next->y-feet.y));
				CHECK(std::none_of(orders->walls->begin(),orders->walls->end(),[&](const auto& wall) {
					return wall && GatePathHits(feet,*next,*wall,IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters);
				}));
				feet=*next;
			}
			CHECK(Cache::AtPickup(feet) && legs>0);
		});

	const auto previous=IsekaiMistbankRampart::kAccess.size()*kWallArrowStock;
	CHECK(IsekaiMistbankRampart::kAccess.size()*Cache::kLongWallShare+Cache::kRearShare==previous);
	const auto full=PlanSupplyLidArt(Cache::kChest,Cache::kRearShare,Cache::kRearShare);
	CHECK(full.count==kSupplyArtSlots && PlanSupplyLidArt(Cache::kChest,0,Cache::kRearShare).count==0);
	CHECK(PlanSupplyLidArt(Cache::kChest,Cache::kRearShare/2u,Cache::kRearShare).count==2);
	CHECK(VisibleSupplyBundles(Cache::kLongWallShare,Cache::kLongWallShare)==kSupplyArtSlots);
	for (unsigned i=0;i<full.count;++i) {
		const auto b=full.origins[i];
		CHECK(b.x>Cache::kChest.lower.x && b.x<Cache::kChest.upper.x &&
			b.z>Cache::kChest.lower.z && b.z<Cache::kChest.upper.z);
		CHECK(std::fabs(b.y+kSupplyBundleMinimumY-Cache::kChest.upper.y)<.001f);
	}
	WallArrowSupply stock{Cache::kRearShare};
	CombatArrowQuiver ai{kWallArrowCapacity},player{kWallArrowCapacity};
	for (unsigned shot=0;shot<kWallArrowCapacity;++shot)
		CHECK(ai.CommitRelease(false) && player.CommitRelease(false));
	const WallSupplyUser a{5,1},b{6,1};
	CHECK(stock.Claim(a,ai) && !stock.Claim(b,player));
	CHECK(stock.ManualCue(true,true,player)==ManualWallSupplyCue::Reserved && stock.TakeManually(true,true,player)==0);
	CHECK(stock.Advance(a,.25f) && stock.Collect(a,true,.25f,ai)==0);
	stock.Release(a); // threat/hit/failed support relinquishes the same reservation without spending
	CHECK(stock.Stock()==Cache::kRearShare && !stock.Holder().Valid() && ai.Remaining()==0);
	CHECK(stock.TakeManually(true,true,player)==kWallArrowBatch);
	CHECK(stock.Claim(a,ai) && stock.Advance(a,kWallArrowPickupSeconds));
	CHECK(stock.Collect(a,true,kWallArrowPickupSeconds,ai)==kWallArrowBatch);
	CHECK(stock.Collect(a,true,kWallArrowPickupSeconds,ai)==0);
	stock.Release(a);
	CHECK(stock.Stock()+player.Remaining()+ai.Remaining()==Cache::kRearShare);
	CHECK(stock.ManualCue(true,true,player,false)==ManualWallSupplyCue::WrongFooting);
}

void InspectWardArcherThreat() {
	namespace City=IsekaiMistbankDistrict;
	using namespace IsekaiCastleBattle;
	using namespace IsekaiCastleMap;
	const auto city=Geometry::Describe(Map::City);
	const auto walls=City::CollectWalls(city.primitives,[](const auto& p) { return p.colliderRole==PhysicsColliderRole::Wall; });
	CHECK(walls);
	const auto guard=City::FloorPoint(41.20f,124.45f); // just inside the Market Hall, east of the south doorway
	const auto outerEnemy=City::FloorPoint(43.70f,guard.z);
	const auto closeEnemy=City::FloorPoint(40.f,guard.z);
	const auto blocked=City::FloorPoint(guard.x,122.80f); // across the real south wall, not the doorway
	auto above=closeEnemy;
	above.y+=1.10f;
	const auto place=[](Point p) { return ReadFrontPresence(p,true,false,false,nullptr,true).place; };
	CHECK(place(guard)==FrontPlace::Court && City::Venue(guard)==1u);
	CHECK(place(closeEnemy)==FrontPlace::Court && City::Venue(closeEnemy)==City::Venue(guard));
	CHECK(place(outerEnemy)==FrontPlace::Court && City::Venue(outerEnemy)==City::Venue(guard));
	CHECK(place(blocked)==FrontPlace::Court && City::ClearContactLine(guard,closeEnemy,*walls));
	CHECK(City::ClearContactLine(guard,outerEnemy,*walls) && !City::ClearContactLine(guard,blocked,*walls));
	const std::array opponents{outerEnemy,closeEnemy,blocked,above};
	const auto score=[&](std::size_t i) {
		const auto p=opponents[i];
		const auto dx=p.x-guard.x,dz=p.z-guard.z;
		return WallArcherThreatScore(place(p)==FrontPlace::Court,p.y-guard.y,dx*dx+dz*dz);
	};
	CHECK(score(0)>kWallArcherDrawDistanceSq && std::isfinite(score(0)));
	CHECK(score(1)<kWallArcherDrawDistanceSq && score(2)<kWallArcherDrawDistanceSq && !std::isfinite(score(3)));
	unsigned probes=0;
	const auto clear=[&](std::size_t i) { ++probes; return City::ClearContactLine(guard,opponents[i],*walls); };
	FrontContact cached;
	cached.Refresh(0,1,score,clear);
	CHECK(cached.Current(score)==0);
	const auto preference=DefenderBowContactPreference(Map::City,place(guard),true);
	auto exposed=cached;
	auto blockedOrAbove=cached;
	probes=0;
	exposed.Refresh(0,4,score,clear,preference);
	CHECK(exposed.Current(score)==1 && probes==2);
	const auto blockedScore=[&](std::size_t i) {
		return i==1 ? FrontContact::kKeepValidContact : score(i);
	};
	probes=0;
	blockedOrAbove.Refresh(0,4,blockedScore,clear,preference);
	CHECK(blockedOrAbove.Current(blockedScore)==0 && probes==2);
	WallArcherSidearmDecision swap;
	CHECK(swap.Advance(true,score(exposed.Current(score)),false,1.f/60.f)==WallArcherSwap::None && !swap.sword);
	CHECK(swap.Advance(true,score(exposed.Current(score)),true,1.f/60.f)==WallArcherSwap::DrawSword && swap.sword);
	CHECK(DefenderBowContactPreference(Map::City,FrontPlace::Wall,true)==kWallArcherDrawDistanceSq);
	CHECK(DefenderBowContactPreference(Map::Castle,FrontPlace::Court,true)==kWallArcherDrawDistanceSq);
	CHECK(std::isinf(DefenderBowContactPreference(Map::City,FrontPlace::Transit,true)));
	CHECK(std::isinf(DefenderBowContactPreference(Map::Original,FrontPlace::Court,true)));
	CHECK(std::isinf(DefenderBowContactPreference(Map::City,FrontPlace::Court,false)));
}

static void InspectWardBowPortalSight() {
	using namespace IsekaiCastleBattle;
	namespace City=IsekaiMistbankDistrict;
	const auto roster=BuildRoster(Side::Defenders);
	const auto bow=static_cast<std::size_t>(std::find_if(roster.begin(),roster.begin()+kAttackerCount,
		[](const Slot& s){return !s.player && s.role==Role::Archer;})-roster.begin());
	if (bow>=kAttackerCount) { CHECK(false); return; }
	struct Member {
		DirectX::XMFLOAT3 feet{};
		EcsSimpleEnemyAiComponent* ai=nullptr;
		bool grounded=false;
		FrontPresence standing{FrontPlace::Outside};
	};
	constexpr auto lead=kAttackerCount, spare=kAttackerCount+1;
	constexpr auto none=FrontContact::None;
	const auto& hall=kBuildings[1].shell;
	const auto door=DoorPoint(hall,hall.doors[0],0.f);
	const auto outside=City::FloorPoint(door.x+1.4f,door.z-.25f);
	const auto inside=City::FloorPoint(door.x+1.4f,door.z+.65f);
	const auto flank=City::FloorPoint(door.x+5.f,door.z-2.f);
	const auto fallback=City::FloorPoint(door.x+5.8f,door.z-2.9f);
	const auto threshold=City::CrossedRoomDoor(1,outside,inside);
	CHECK(threshold && *threshold==0);
	for (const bool shooterCrosses:{false,true}) for (const bool legalPost:{false,true}) {
		auto orders=std::make_unique<MistbankOrders>();
		CHECK(orders->walls);
		const auto clear=[&](Point a,Point b){return City::ClearContactLine(a,b,*orders->walls);};
		CHECK(clear(flank,outside) && !clear(flank,inside));
		const auto backup=shooterCrosses ? City::FloorPoint(door.x,door.z+1.7f) : fallback;
		CHECK(clear(shooterCrosses ? inside : flank,backup));
		std::array<Member,kRosterSize> members{};
		const auto place=[&](std::size_t i,Point local) {
			const auto p=IsekaiCastleMap::ToWorld(local);
			members[i]={{p.x,p.y,p.z},nullptr,true,{FrontPlace::Court}};
		};
		const auto prepare=[&] {
			orders->Prepare(members,roster,[](auto){return City::ContactDuty::Unavailable;},[](auto){return true;},1.f/60.f);
		};
		bool supplied=true;
		const auto score=[&](std::size_t target) {
			return target==lead ? 10.f : target==spare && supplied ? 16.f : (std::numeric_limits<float>::infinity)();
		};
		unsigned probes=0;
		std::size_t released=none;
		const auto trace=[&](std::size_t target) {
			++probes;
			return clear(MistbankOrders::LocalFeet(members[bow].feet),MistbankOrders::LocalFeet(members[target].feet));
		};
		place(bow,shooterCrosses ? outside : flank);
		place(lead,shooterCrosses ? flank : outside);
		place(spare,backup);
		prepare();
		CHECK(orders->WardBowTarget(bow,true,2,1,false,score,trace)==lead && probes==1u);
		prepare();
		CHECK(orders->WardBowTarget(bow,true,2,2,false,score,trace)==lead && probes==1u);
		place(shooterCrosses ? bow : lead,inside);
		prepare();
		CHECK(orders->WardBowTarget(bow,true,2,3,false,score,trace,&released)==spare && probes==3u && released==lead);
		CHECK(orders->WardBowTarget(bow,true,2,3,true,score,trace)==none && probes==3u);
		prepare();
		CHECK(orders->WardBowTarget(bow,true,2,4,false,score,trace)==spare && probes==3u);
		orders=std::make_unique<MistbankOrders>();
		place(shooterCrosses ? bow : lead,outside);
		supplied=false;
		prepare();
		CHECK(orders->WardBowTarget(bow,true,2,1,false,score,trace)==lead);
		place(shooterCrosses ? bow : lead,inside);
		prepare();
		CHECK(orders->WardBowTarget(bow,true,2,2,false,score,trace,&released)==none && released==lead);
		CHECK(orders->WardBowWaitingForSight(bow,2) && !orders->WardBowWaitingForSight(bow,1));
		const auto live=[&](std::size_t target){return target==lead;};
		unsigned candidateProbes=0;
		const auto supportedAndClear=[&](Point p,std::size_t target) {
			++candidateProbes;
			const auto venue=City::Venue(p);
			return legalPost && venue && City::IsStreetVenue(*venue) && clear(p,MistbankOrders::LocalFeet(members[target].feet));
		};
		CHECK(!orders->ReangleWardBow(bow,2,flank,.75f,2.f,1.f/60.f,true,live,supportedAndClear) && candidateProbes==0);
		const auto move=orders->ReangleWardBow(bow,2,flank,8.f,2.f,1.f/60.f,true,live,supportedAndClear);
		if (shooterCrosses || !legalPost) CHECK(!move && orders->bowMove.actor==none);
		else {
			// Same market fixture: no view from the original street position,
			// but a real doorway offers a nearby line without using its throat.
			CHECK(move && orders->bowMove.actor==bow);
			if (move && orders->bowMove.actor==bow) {
				const auto goal=orders->bowMove.goal;
				const auto footing=City::Venue(*move);
				CHECK(footing && City::IsStreetVenue(*footing) && clear(goal,inside));
				const auto plane=City::AuthoredDoorPlane(hall,hall.doors[0]);
				CHECK(plane.Depth(goal)<-hall.doors[0].width && !plane.ClearsJambs(plane.Tangent(goal)));
			}
		}
		CHECK(candidateProbes<=4); // bounded opening samples, not a scan of the city
		const auto finalMove=orders->ReangleWardBow(bow,2,flank,8.f,2.f,1.f/60.f,false,live,supportedAndClear);
		CHECK(!finalMove && orders->bowMove.actor==none); // a committed action wins
		CHECK(!orders->ReangleWardBow(bow,2,flank,8.f,2.f,1.f/60.f,true,live,supportedAndClear));
		CHECK(orders->WardBowTarget(bow,true,2,3,false,score,trace)==none);
		CHECK(orders->WardBowWaitingForSight(bow,3));
		supplied=true;
		CHECK(orders->WardBowTarget(bow,true,2,4,true,score,trace)==spare);
		CHECK(!orders->WardBowWaitingForSight(bow,4));
		CHECK(orders->WardBowTarget(bow,false,2,5,true,score,trace)==none);
		CHECK(!orders->WardBowWaitingForSight(bow,5));
	}
	EcsSimpleEnemyAiComponent ai{};
	EcsCombatActionStateComponent action{};
	const EcsEntity old{12,4};
	ai.cachedTarget={old.id,old.generation+1};
	MistbankOrders::ReleaseWardBowFocus(ai,&action,old);
	CHECK(ai.cachedTarget.generation==old.generation+1);
	ai.cachedTarget=old;
	ai.actionTarget=old;
	action.current=EcsCombatActionId::EnemyShoot;
	MistbankOrders::ReleaseWardBowFocus(ai,&action,old);
	CHECK(ai.cachedTarget.id==old.id && ai.actionTarget.id==old.id);
	action.current=EcsCombatActionId::None;
	ai.explicitWorldTarget={22,1};
	MistbankOrders::ReleaseWardBowFocus(ai,&action,old);
	CHECK(ai.cachedTarget.id==old.id);
	ai.explicitWorldTarget={};
	ai.targetRefreshTimer=.9f;
	MistbankOrders::ReleaseWardBowFocus(ai,&action,old);
	CHECK(!ai.cachedTarget.IsValid() && ai.targetRefreshTimer==0.f && ai.actionTarget.id==old.id);
}

static void InspectWardBowSupport() {
	using namespace IsekaiCastleBattle;
	namespace City=IsekaiMistbankDistrict;
	auto orders=std::make_unique<MistbankOrders>();
	CHECK(orders->walls);
	const auto& hall=kBuildings[1].shell;
	const auto opening=DoorPoint(hall,hall.doors[0],0.f);
	const auto front=City::FloorPoint(opening.x,opening.z-3.f);
	const auto exposed=City::FloorPoint(opening.x,opening.z+2.25f);
	const auto sheltered=City::FloorPoint(opening.x+3.35f,opening.z+.6f);
	CHECK(City::OnFloor(front) && City::OnFloor(exposed) && City::OnFloor(sheltered));
	CHECK(City::ClearContactLine(front,exposed,*orders->walls));
	CHECK(!City::ClearContactLine(front,sheltered,*orders->walls));
	const auto roster=BuildRoster(Side::Defenders);
	const auto first=std::find_if(roster.begin(),roster.begin()+kAttackerCount,
		[](const Slot& slot){return slot.role==Role::Archer && !slot.player;});
	CHECK(first!=roster.begin()+kAttackerCount);
	const auto next=std::find_if(std::next(first),roster.begin()+kAttackerCount,
		[](const Slot& slot){return slot.role==Role::Archer && !slot.player;});
	CHECK(next!=roster.begin()+kAttackerCount);
	const auto bow=static_cast<std::size_t>(first-roster.begin()), second=static_cast<std::size_t>(next-roster.begin());
	constexpr auto nearGuard=kAttackerCount, openGuard=kAttackerCount+1u, wrongFloor=kAttackerCount+2u;
	constexpr auto none=FrontContact::None;
	const auto reject=(std::numeric_limits<float>::infinity)();
	bool marksAlive=true, arrows=true, upper=false;
	unsigned probes=0;
	const auto score=[&](std::size_t guard) {
		if (!arrows) return reject;
		if (guard==nearGuard) return 12.f;
		if (guard==openGuard && marksAlive) return 28.f;
		if (guard==wrongFloor && upper) return 1.f;
		return reject;
	};
	const auto trace=[&](std::size_t guard) {
		++probes;
		return guard==openGuard ? City::ClearContactLine(front,exposed,*orders->walls) :
			guard==nearGuard ? City::ClearContactLine(front,sheltered,*orders->walls) : false;
	};
	// A wall can occupy the nearest candidate, but a different live target
	// at the authored opening must get a turn on the bounded shortlist.
	CHECK(orders->WardBowTarget(bow,true,3,1,false,score,trace)==none);
	CHECK(probes==1u);
	CHECK(orders->WardBowTarget(bow,true,3,2,true,score,trace)==openGuard);
	CHECK(probes==3u);
	CHECK(orders->WardBowTarget(bow,true,3,2,true,score,trace)==none && probes==3u);
	CHECK(orders->WardBowTarget(bow,true,3,3,false,score,trace)==openGuard && probes==3u);
	CHECK(orders->WardBowTarget(second,false,3,3,true,score,trace)==none && probes==3u);
	CHECK(!orders->BowContact(bow) && orders->contact.slots[1].actor==kRosterSize);
	arrows=false;
	CHECK(orders->WardBowTarget(bow,true,3,4,false,score,trace)==none && probes==3u);
	arrows=true;
	marksAlive=false;
	upper=true;
	CHECK(orders->WardBowTarget(bow,true,3,5,true,score,trace)==none);
	CHECK(orders->WardBowTarget(bow,true,1,6,true,score,trace)==none);
	CHECK(orders->WardBowTarget(bow,false,3,7,true,score,trace)==none);
	marksAlive=true;
	upper=false;
	CHECK(orders->WardBowTarget(bow,true,3,8,false,score,trace)==none); // re-entry cannot use old sight
	CHECK(orders->WardBowTarget(bow,true,3,9,true,score,trace)==openGuard);
	CHECK(orders->WardBowTarget(bow,true,3,11,false,score,trace)==none); // committed movement skipped a step
	CHECK(orders->WardBowTarget(kAttackerCount,true,3,11,true,score,trace)==none);
}

int main() {
	GameplayTestLevelDesc city{},castle{};
	AppendGeometry(city,Map::City);
	AppendGeometry(castle,Map::Castle);
	CHECK(city.pointLights.size()==kBuildings.size());
	CHECK(std::none_of(castle.primitives.begin(),castle.primitives.end(),[](const auto& b) { return b.name.rfind("Mistbank.",0)==0; }));
	for (const auto& building:kBuildings) InspectBuilding(building,city);
	unsigned band=0;
	for (const auto& parcel:CityParcels) {
		for (unsigned i=0;i<parcel.count;++i) {
			const auto h=ParcelHouse(parcel,band,i);
			for (const auto road:MistbankWardLinks) {
				const auto radius=road.width*.5f;
				CHECK(std::max(road.a.x,road.b.x)+radius<=h.x-h.width*.5f ||
					std::min(road.a.x,road.b.x)-radius>=h.x+h.width*.5f ||
					std::max(road.a.z,road.b.z)+radius<=h.z-h.depth*.5f ||
					std::min(road.a.z,road.b.z)-radius>=h.z+h.depth*.5f);
			}
		}
		++band;
	}
	InspectStreetOrders();
	InspectNorthWatchReserve(city,castle);
	InspectWardArcherThreat();
	InspectWardBowSupport();
	InspectWardBowPortalSight();
	std::printf("Mistbank: %u authored-map and navigation contracts (no game or physics simulation).\n",checks);
}
