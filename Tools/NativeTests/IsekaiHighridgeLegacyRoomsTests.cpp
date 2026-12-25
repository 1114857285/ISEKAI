#include "../../IsekaiSiegeHighridgeWardRoute.h"
#include "../../IsekaiHighridgeArmourySupply.h"
#include "../../IsekaiHighridgeSideStairs.h"
#include "../../IsekaiCastleWallArcherSidearm.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string_view>
#include <type_traits>

using namespace IsekaiSiegeHighridgeWard;
using IsekaiCastleBattle::Side;

static unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { \
	std::fprintf(stderr,"highridge rooms line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); \
} } while (false)

static Point Floor(Point p) {
	p.y=IsekaiHighridgeCourtyard::SupportHeight(p);
	return p;
}

static bool SameXZ(Point a,Point b) { return std::hypot(a.x-b.x,a.z-b.z)<.05f; }

int main() {
	using namespace IsekaiCastleMap;
	const auto boxes=ReadSolids();
	const auto clear=[&](Point a,Point b) {
		return std::none_of(boxes.begin(),boxes.end(),[&](const auto& box) {
			return box && GatePathHits(a,b,*box,Router::Clearance);
		});
	};
	CHECK(std::all_of(boxes.begin(),boxes.end(),[](const auto& b) {
		return !b || (b->upper.x>b->lower.x && b->upper.z>b->lower.z);
	})); // exact authored set fits the graph, not a truncated approximation
	const auto nav=std::make_unique<Navigation>();
	const auto guide=std::make_unique<Guide>(*nav);
	{
		const auto forecourt=Floor({kGateX,0.f,6.f});
		CHECK(WardFloorVenue(forecourt)==kOpenCourtVenue);
		CHECK(!FloorContactVenue(forecourt,false) && FloorContactVenue(forecourt,true)==kOpenCourtVenue);
		CHECK(!WardFloorVenue(Floor({kGateX,0.f,kFrontOuterZ})));
		CHECK(!WardFloorVenue({forecourt.x,kWallWalkY,forecourt.z}));
		for (std::size_t language=0;language<3;++language) {
			const auto choose=[=](const char* zh,const char* en,const char* ja) {
				return std::array<std::string_view,3>{zh,en,ja}[language];
			};
			CHECK(LocationName(std::nullopt,choose).empty() && LocationName(kMaxPursuits,choose).empty());
			std::array<std::string_view,kMaxPursuits> labels{};
			for (std::size_t i=0;i<labels.size();++i) {
				labels[i]=LocationName(i,choose);
				CHECK(!labels[i].empty());
				CHECK(std::find(labels.begin(),labels.begin()+i,labels[i])==labels.begin()+i);
			}
			using IsekaiHighridgeWardFeedback::Street;
			CHECK(labels[kWestWardVenue]==IsekaiHighridgeWardFeedback::Name(Street::West,choose));
			CHECK(labels[kEastWardVenue]==IsekaiHighridgeWardFeedback::Name(Street::East,choose));
			CHECK(labels[kRearWardVenue]==IsekaiHighridgeWardFeedback::Name(Street::Rear,choose));
		}
	}
	{
		using namespace IsekaiCastleInterior;
		using namespace IsekaiSiegeTestMaps;
		const auto east=Floor(RoomPassage(kRooms[kDuty],0.f).outside);
		const auto middle=Floor(HighridgeDutySouthPassage(0.f).inside);
		const auto south=Floor(HighridgeDutySouthPassage(0.f).outside);
		CHECK(RoomAt(middle)==kLegacyRoomBegin+kDuty && !RoomAt(south) && !RoomAt(east));
		for (const float o:{-.55f,0.f,.55f}) {
			const auto p=HighridgeDutySouthPassage(o);
			const auto a=Floor(p.outside),b=Floor(p.inside);
			CHECK(clear(a,b) && clear(b,a));
			CHECK(std::fabs(a.y-b.y)<.045f);
		}
		const auto old=IsekaiCastleRoomArchitecture::Describe(kDuty,false);
		CHECK(std::any_of(old.parts.begin(),old.parts.begin()+old.count,[&](const auto& p) {
			return p.solid && p.bounds.lower.y<kPlayerMeters &&
				GatePathHits(south,middle,IsekaiCastleRoomArchitecture::At(old.anchor,p.bounds),Router::Clearance);
		}));
		CHECK(std::string_view(IsekaiCastleRoomArchitecture::AssetFor(kDuty,true).path)!=IsekaiCastleRoomArchitecture::AssetFor(kDuty,false).path);
		CHECK(!clear(Floor({-27.5f,0,8.8f}),Floor({-27.5f,0,12.f}))); // adjacent south wall stays solid
		for (const auto start:{south,east}) {
			auto actor=start;
			const auto opposite=SameXZ(start,south) ? east : south;
			for (const auto target:{middle,opposite}) {
				Router::RoutePlan plan{};
				for (unsigned i=0;i<16 && !SameXZ(actor,target);++i) {
					const auto next=nav->NextFloor(actor,target,plan);
					CHECK(next && clear(actor,*next));
					actor=Floor(*next);
					CHECK(OnFloor(actor));
				}
				CHECK(SameXZ(actor,target));
			}
		}
		for (const auto& leg:HighridgeDutyLinks) {
			const auto a=Floor({leg.a.x,0.f,leg.a.z}),b=Floor({leg.b.x,0.f,leg.b.z});
			CHECK(clear(a,b) && clear(b,a));
			for (unsigned step=0;step<=16;++step) {
				const float t=step/16.f,x=Blend(a.x,b.x,t),z=Blend(a.z,b.z,t);
				CHECK(Weights(Map::Castle,x,z).courtSetts>=.5f);
				CHECK(std::fabs(TriangleHeight(Map::Castle,x,z)-kCourtY)<.045f);
			}
		}
	}
	{
		namespace Stairs=IsekaiHighridgeSideStairs;
		for (std::size_t lane=0;lane<Stairs::kCount;++lane) {
			const auto stair=IsekaiSiegeCastleDetail::kStairs[lane];
			constexpr auto count=IsekaiSiegeCastleDetail::kStairTreads;
			std::array<Point,count> centers{};
			const auto grade=IsekaiSiegeTestMaps::TriangleHeight(IsekaiSiegeTestMaps::Map::Castle,
				stair.side*stair.xInward,stair.z);
			IsekaiSiegeCastleDetail::ForEachTread(stair,grade,[&](unsigned i,Bounds b) {
				centers[i]={(b.lower.x+b.upper.x)*.5f,b.upper.y,stair.z};
			});
			const auto low=centers[2],mid=centers[count/2],high=centers[count-3];
			const auto tread=Stairs::IdentifySupport(lane,123u,std::string(Stairs::TreadPrefix(lane))+"2");
			const auto wrong=Stairs::IdentifySupport(lane,123u,std::string(Stairs::TreadPrefix(1-lane))+"2");
			CHECK(tread==Stairs::Surface::Tread && wrong==Stairs::Surface::None);
			CHECK(Stairs::IdentifySupport(lane,123u,std::string(Stairs::TreadPrefix(lane))+"02")==Stairs::Surface::None);
			CHECK(Stairs::IdentifySupport(lane,0u,std::string(Stairs::TreadPrefix(lane))+"2")==Stairs::Surface::None);
			const auto front=static_cast<unsigned>(lane+1);
			const auto tag=std::string(CourtTreadPrefix(front))+"4";
			const auto wrongFront=std::string(CourtTreadPrefix(3u-front))+"4";
			CHECK(!IsCourtTreadSupport(0,tag) && IsCourtTreadSupport(front,tag) && !IsCourtTreadSupport(front,wrongFront));
			CHECK(!IsCourtTreadSupport(front,std::string(CourtTreadPrefix(front))+std::to_string(kCourtStairSteps)));
			CHECK(!IsCourtTreadSupport(front,std::string(CourtTreadPrefix(front))+"4.lintel"));
			const float dx=low.x-centers[3].x, dy=low.y-centers[3].y;
			const auto stairDanger=WallArcherThreatScore(tread==Stairs::Surface::Tread,dy,dx*dx);
			const auto falseDanger=WallArcherThreatScore(wrong==Stairs::Surface::Tread,dy,dx*dx);
			const auto stepA=CourtStairTreadBounds(front,4),stepB=CourtStairTreadBounds(front,5);
			const float frontDz=stepA.lower.z-stepB.lower.z;
			CHECK(WallArcherThreatScore(IsCourtTreadSupport(front,std::string(CourtTreadPrefix(front))+"5"),
				stepA.upper.y-stepB.upper.y,frontDz*frontDz)<kWallArcherDrawDistance*kWallArcherDrawDistance);
			CHECK(!std::isfinite(WallArcherThreatScore(true,kWallWalkY-kCourtY,0.f)));
			CHECK(std::isfinite(stairDanger) && !std::isfinite(falseDanger));
			WallArcherSidearmDecision archer{};
			CHECK(archer.Advance(true,falseDanger,true,.03f)==WallArcherSwap::None);
			CHECK(archer.Advance(true,stairDanger,false,.03f)==WallArcherSwap::None);
			CHECK(archer.Advance(true,stairDanger,true,.03f)==WallArcherSwap::DrawSword);
			CHECK(archer.Advance(true,falseDanger,false,kWallArcherClearTime)==WallArcherSwap::None && archer.sword);
			CHECK(archer.Advance(true,falseDanger,true,.03f)==WallArcherSwap::ReadyBow && !archer.sword);
			Stairs::TreadSpan span{};
			CHECK(!span.Occupied() && Stairs::CanEnterLane(false,span.Occupied()));
			span.Observe(stair.side*low.x,1);
			const auto single=Stairs::RecoverTread(lane,low,true,tread,span,false);
			CHECK(single && !single->order.ascend && single->order.committed);
			const auto sameDirection=Stairs::RecoverTread(lane,low,true,tread,span,false,true);
			CHECK(sameDirection && sameDirection->order.ascend);
			CHECK(!Stairs::RecoverTread(lane,low,false,tread,span,false));
			CHECK(!Stairs::RecoverTread(lane,low,true,wrong,span,false));
			CHECK(!Stairs::RecoverTread(lane,low,true,Stairs::Surface::Foot,span,false));
			CHECK(!Stairs::RecoverTread(lane,low,true,tread,span,true));
			auto atEdge=low;
			atEdge.z+=IsekaiSiegeCastleDetail::kStairHalfWidth-.02f;
			CHECK(IsekaiHighridgePerimeter::GroundedSideTreadLane(atEdge)==lane);
			CHECK(!Stairs::RecoverTread(lane,atEdge,true,tread,span,false));
			span.Observe(stair.side*high.x,3);
			span.Observe(stair.side*mid.x,2);
			CHECK(!Stairs::CanEnterLane(false,span.Occupied()) && Stairs::CanEnterLane(true,span.Occupied()));
			CHECK(span.LeadingActor(false)==1u && span.LeadingActor(true)==3u);
			CHECK(!Stairs::RecoverTread(lane,mid,true,tread,span,false));
			const auto down=Stairs::RecoverTread(lane,low,true,tread,span,false,true);
			const auto up=Stairs::RecoverTread(lane,high,true,tread,span,false,false);
			CHECK(down && !down->order.ascend && up && up->order.ascend);
			for (bool ascending:{false,true}) {
				auto order=(ascending ? up : down)->order;
				const auto start=ascending ? high : low;
				const auto exit=ascending ? Stairs::Deck(lane) : Stairs::Foot(lane);
				const auto support=ascending ? Stairs::Surface::Deck : Stairs::Surface::Foot;
				const auto step=Stairs::Advance(lane,order,start,true,tread);
				CHECK(step.state==Stairs::State::Walk && step.next.y==start.y &&
					std::fabs(step.next.x-exit.x)<std::fabs(start.x-exit.x));
				CHECK(Stairs::Advance(lane,order,exit,true,tread).state!=Stairs::State::Clear);
				CHECK(Stairs::Advance(lane,order,exit,true,support).state==Stairs::State::Clear);

				const Stairs::Climb primary{ascending,true};
				// Preserve a committed actor in the middle. Only the front
				// occupant at its exit can drain; the actor behind cannot.
				const auto relief=Stairs::LeadingTreadEgress(lane,primary,mid,start,true,tread,span);
				CHECK(relief && relief->committed && relief->ascend==ascending);
				CHECK(!Stairs::LeadingTreadEgress(lane,primary,mid,ascending ? low : high,true,tread,span));
				CHECK(!Stairs::LeadingTreadEgress(lane,primary,mid,start,true,wrong,span));
				CHECK(!Stairs::LeadingTreadEgress(lane,primary,mid,start,false,tread,span));
				CHECK(!Stairs::LeadingTreadEgress(lane,primary,Stairs::Foot(lane),start,true,tread,span));
				CHECK(!Stairs::LeadingTreadEgress(lane,{ascending,false},mid,start,true,tread,span));
				CHECK(!Stairs::LeadingTreadEgress(lane,primary,ascending ? low : high,mid,true,tread,span));
				auto egress=*relief;
				CHECK(Stairs::Advance(lane,egress,start,true,tread).state==Stairs::State::Walk);
				CHECK(Stairs::Advance(lane,egress,exit,false,support).state==Stairs::State::AwaitSupport);
				CHECK(Stairs::Advance(lane,egress,exit,true,wrong).state==Stairs::State::Lost);
				CHECK(Stairs::Advance(lane,egress,exit,true,support).state==Stairs::State::Clear);
			}
		}
	}
	{
		using namespace IsekaiCastleInterior;
		const auto* exit=HighridgeNorthExit(kKeep);
		CHECK(exit && exit->width==2.10f);
		CHECK(exit->door.x-kRooms[kKeep].door.x>4.f);
		CHECK(std::string_view(IsekaiCastleRoomArchitecture::AssetFor(kKeep,true).path)!=
			IsekaiCastleRoomArchitecture::AssetFor(kKeep,false).path);
		const auto a=Floor(RoomPassage(kRooms[kKeep],0.f).inside);
		const auto b=Floor(HighridgeNorthPassage(*exit,0.f).outside);
		const auto fromNorth=Floor(HighridgeNorthPassage(*exit,0.f).inside);
		CHECK(RoomAt(a)==kLegacyRoomBegin+kKeep && RoomAt(fromNorth)==kLegacyRoomBegin+kKeep && !RoomAt(b));
		for (const float offset:{-.55f,0.f,.55f}) {
			const auto actual=HighridgeNorthPassage(*exit,offset);
			const auto inside=Floor(actual.inside),outside=Floor(actual.outside);
			CHECK(clear(inside,outside) && clear(outside,inside));
			CHECK(std::fabs(inside.y-outside.y)<.045f);
		}
		const auto old=IsekaiCastleRoomArchitecture::Describe(kKeep,false);
		CHECK(std::any_of(old.parts.begin(),old.parts.begin()+old.count,[&](const auto& p) {
			return p.solid && p.bounds.lower.y<kPlayerMeters &&
				GatePathHits(fromNorth,b,IsekaiCastleRoomArchitecture::At(old.anchor,p.bounds),Router::Clearance);
		}));
		CHECK(!clear(a,Floor({kRooms[kKeep].door.x,0.f,b.z}))); // no second hole on the front axis
		for (const bool northbound:{true,false}) {
			Router::RoutePlan plan{};
			auto feet=northbound ? a : b;
			const auto target=northbound ? b : a;
			bool crossedNorth=false;
			for (unsigned n=0;n<16 && !SameXZ(feet,target);++n) {
				const auto step=nav->NextFloor(feet,target,plan);
				CHECK(step && clear(feet,*step));
				const auto next=Floor(*step);
				if ((feet.z<exit->door.z)!=(next.z<exit->door.z)) {
					const float f=(exit->door.z-feet.z)/(next.z-feet.z);
					const float x=Blend(feet.x,next.x,f);
					if (std::fabs(x-exit->door.x)<=exit->width*.5f-Router::Clearance) crossedNorth=true;
				}
				feet=next;
			}
			CHECK(SameXZ(feet,target) && crossedNorth);
		}
		using namespace IsekaiSiegeTestMaps;
		for (const auto& road:HighridgeKeepLinks) for (unsigned n=1;n<=24;++n) {
			const float t=static_cast<float>(n)/24.f;
			const auto p=Floor({Blend(road.a.x,road.b.x,t),0.f,Blend(road.a.z,road.b.z,t)});
			CHECK(OnFloor(p) && clear(p,p));
			const float stones=InterpolateTerrainTriangle(p.x,p.z,[](float x,float z){ return Weights(Map::Castle,x,z).courtSetts; });
			if (p.z>=b.z) CHECK(stones>=.50f);
		}
	}
	{
		using namespace IsekaiHighridgeArmourySupply;
		const auto southApron=Floor({26.f,0.f,50.f}), westLane=Floor({16.f,0.f,58.f});
		const auto front=Floor({8.f,0.f,9.f}), wall=Point{21.f,kWallWalkY,0.f};
		const auto outside=Floor({67.f,0.f,51.f});
		CHECK(!InRoom(southApron) && !InRoom(westLane));
		CHECK(CanStartFromRearWard(southApron) && CanStartFromRearWard(westLane) && CanStartFromRearWard(kPickup));
		CHECK(!CanStartFromRearWard(front) && !CanStartFromRearWard(wall) && !CanStartFromRearWard(outside));
		CHECK(!CanStartFromRearWard({kPickup.x,kPickup.y+3.f,kPickup.z}));
		const std::array<std::optional<Point>,4> requests{std::nullopt,southApron,westLane,kPickup};
		nav->WithFloorCosts({kPickup,std::nullopt},[&](auto costs) {
			const auto candidate=[&](std::size_t i)->std::optional<float> {
				return requests[i] && CanStartFromRearWard(*requests[i]) ?
					std::optional<float>{costs(*requests[i])[0]} : std::nullopt;
			};
			CHECK(std::isfinite(*candidate(1)) && std::isfinite(*candidate(2)));
			CHECK(NearestSupplyRequest(requests.size(),candidate)==3u);
			CHECK(NearestSupplyRequest(requests.size()-1,candidate)==(*candidate(1)<=*candidate(2) ? 1u : 2u));
			CHECK(!NearestSupplyRequest(1,candidate));
		});
		const std::array<float,5> ranks{(std::numeric_limits<float>::infinity)(),-.1f,2.f,2.f,
			(std::numeric_limits<float>::quiet_NaN)()};
		CHECK(NearestSupplyRequest(ranks.size(),[&](std::size_t i){return std::optional<float>{ranks[i]};})==2u);
		for (auto feet:{southApron,westLane}) {
			Router::RoutePlan supplyPath{};
			CHECK(!AtPickup(feet));
			for (unsigned n=0;n<18 && !SameXZ(feet,kPickup);++n) {
				const auto step=nav->NextFloor(feet,kPickup,supplyPath);
				CHECK(step && clear(feet,*step));
				feet=Floor(*step);
				CHECK(OnFloor(feet));
			}
			CHECK(AtPickup(feet));
		}
		CombatArrowQuiver archer(kWallArrowCapacity), unlimited;
		CHECK(CanHoldRangedContact(archer,false) && CanHoldRangedContact(unlimited,false));
		for (unsigned i=0;i<kWallArrowCapacity;++i) CHECK(archer.CommitRelease(false));
		CHECK(WallArcherRequestsSupply(archer) && !CanHoldRangedContact(archer,false));
		WallArrowSupply stock(kRearShare);
		const WallSupplyUser who{17,1};
		CHECK(!stock.Holder().Valid() && stock.Stock()==kRearShare); // travelling does not reserve stock
		CHECK(stock.Claim(who,archer) && stock.Advance(who,kWallArrowPickupSeconds));
		CHECK(stock.Collect(who,true,kWallArrowPickupSeconds,archer)==kWallArrowBatch);
		CHECK(!CanHoldRangedContact(archer,true) && CanHoldRangedContact(archer,false));
		stock.Release(who);
		CHECK(!stock.Holder().Valid() && stock.Stock()==kRearShare-kWallArrowBatch);
	}
	{
		using namespace IsekaiSiegeTestMaps;
		using namespace IsekaiSiegeCastleDetail::RearService;
		const auto rearRoadSetts=[](Point p) {
			return InterpolateTerrainTriangle(p.x,p.z,[](float x,float z) { return Weights(Map::Castle,x,z).courtSetts; });
		};
		float minPaint=1.f, worstGrade=0.f;
		Point worst{};
		for (const auto& leg:HighridgeRearServiceLinks) {
			const float dx=leg.b.x-leg.a.x,dz=leg.b.z-leg.a.z,metres=std::hypot(dx,dz);
			const unsigned steps=static_cast<unsigned>(std::ceil(metres/.10f));
			const float side=std::min(.90f,kArmoury.doors[1].width*.5f-Router::Clearance-.06f);
			CHECK(side>.55f);
			for (const float offset:{-side,0.f,side}) {
				const auto at=[&](unsigned i) {
					const float t=static_cast<float>(i)/steps;
					return Floor({leg.a.x+dx*t-dz/metres*offset,0.f,leg.a.z+dz*t+dx/metres*offset});
				};
				auto last=at(0);
				CHECK(clear(last,at(steps)) && clear(at(steps),last));
				for (unsigned i=0;i<=steps;++i) {
					const auto p=at(i);
					CHECK(OnFloor(p) && !RoomAt(p));
					minPaint=(std::min)(minPaint,rearRoadSetts(p));
					const auto grade=std::fabs(p.y-last.y)/(metres/steps);
					if (grade>worstGrade) { worstGrade=grade; worst=p; }
					last=p;
				}
			}
		}
		std::printf("Highridge rear service lanes (source): minimum baked setts %.3f, max grade %.3f at (%.2f, %.2f)\n",
			minPaint,worstGrade,worst.x,worst.z);
		CHECK(minPaint>=.47f);
		CHECK(worstGrade<=.30f);
		const auto threshold=[&](const auto& site,const auto& door) {
			using namespace IsekaiSiegeCastleDetail;
			for (const float offset:{-.55f,0.f,.55f}) {
				const auto at=[&](float in) {
					auto p=DoorPoint(site,door,in);
					if (AlongX(door.edge)) p.x+=offset; else p.z+=offset;
					return Floor(p);
				};
				const auto outside=at(-.65f),inside=at(.8f);
				CHECK(clear(outside,inside) && clear(inside,outside));
				CHECK(!RoomAt(outside) && RoomAt(inside));
				CHECK(std::fabs(inside.y-outside.y)<=.10f);
			}
		};
		threshold(kHall,kHall.doors[2]);
		threshold(kArmoury,kArmoury.doors[1]);
		threshold(kArmoury,kArmoury.doors[0]);
		const auto hallSeat=Floor({9.f,0.f,kHallDoor.z});
		const auto fork=Floor({kLaneX,0.f,kWestDoor.z});
		const auto pickup=Floor(IsekaiHighridgeArmourySupply::kPickup);
		const auto rearSide=Floor({kSouthDoor.x,0.f,kCrossStreetZ});
		const auto follow=[&](Point from,Point to) {
			Router::RoutePlan plan{};
			for (unsigned n=0;n<20 && !SameXZ(from,to);++n) {
				const auto next=nav->NextFloor(from,to,plan);
				CHECK(next && clear(from,*next));
				from=Floor(*next);
				CHECK(OnFloor(from));
			}
			CHECK(SameXZ(from,to));
		};
		follow(hallSeat,fork); follow(fork,pickup); follow(pickup,rearSide);
		follow(rearSide,pickup); follow(pickup,fork); follow(fork,hallSeat);
		CHECK(IsekaiHighridgeArmourySupply::AtPickup(pickup));
		CHECK(!clear(Floor({18.f,0.f,56.f}),Floor({21.f,0.f,56.f}))); // the west wall next to the opening stays solid
		CHECK(Weights(Map::City,kLaneX,53.f).courtSetts<rearRoadSetts(Floor({kLaneX,0.f,53.f})));
	}
	{
		using namespace IsekaiSiegeTestMaps;
		// This is the field actually uploaded as vertex weights, not a test
		// of the infinitely sampled authoring brush alone.
		const auto bakedSetts=[](Point p) {
			return InterpolateTerrainTriangle(p.x,p.z,[](float x,float z) { return Weights(Map::Castle,x,z).courtSetts; });
		};
		float total=0.f,maxGrade=0.f,minPaint=1.f;
		for (const auto& road:HighridgeWardLinks) {
			const auto dx=road.b.x-road.a.x,dz=road.b.z-road.a.z;
			const auto metres=std::hypot(dx,dz);
			total+=metres;
			CHECK(road.width>=3.4f && road.width<=4.1f && metres>1.f);
			for (const float lane:{-.9f,0.f,.9f}) {
				const auto at=[&](float t) {
					return Floor({road.a.x+dx*t-dz/metres*lane,0.f,road.a.z+dz*t+dx/metres*lane});
				};
				const auto from=at(0.f),to=at(1.f);
				if (!clear(from,to)) std::fprintf(stderr,"ward link collision %.2f,%.2f to %.2f,%.2f offset %.2f\n",
					from.x,from.z,to.x,to.z,lane);
				CHECK(clear(from,to));
				const auto steps=static_cast<unsigned>(std::ceil(metres/.14f));
				auto last=from;
				for (unsigned i=0;i<=steps;++i) {
					const auto p=at(static_cast<float>(i)/steps);
					CHECK(OnFloor(p) && !RoomAt(p));
					const auto weight=bakedSetts(p);
					minPaint=(std::min)(minPaint,weight);
					if (weight<.47f) std::fprintf(stderr,"ward link paint %.4f at %.2f,%.2f\n",weight,p.x,p.z);
					CHECK(weight>=.47f);
					if (i) maxGrade=(std::max)(maxGrade,std::fabs(p.y-last.y)/(metres/steps));
					last=p;
				}
			}
		}
		std::printf("Highridge yard links: %zu segments, %.2f m, max grade %.3f, minimum baked setts %.3f\n",
			std::size(HighridgeWardLinks),total,maxGrade,minPaint);
		CHECK(maxGrade<=.42f);
		CHECK(!clear(Floor({kGateX,0.f,6.2f}),Floor({kGateX,0.f,47.f}))); // straight avenue would pass through the old keep
		const auto& barracks=IsekaiSiegeCastleDetail::kSites[0];
		for (const auto& door:{barracks.doors[0],barracks.doors[1]}) {
			const auto arrival=Floor(IsekaiSiegeCastleDetail::DoorPoint(barracks,door,-.9f));
			CHECK(bakedSetts(arrival)>=.47f);
			CHECK(clear(arrival,Floor(IsekaiSiegeCastleDetail::DoorPoint(barracks,door,1.f))));
		}
		CHECK(Weights(Map::City,-26.f,24.6f).courtSetts<bakedSetts(Floor({-26.f,0.f,24.6f})));
	}
	{
		const auto eastLane=Floor({51.f,0.f,45.f}), rearYard=Floor({37.f,0.f,68.f});
		const auto westLane=IsekaiHighridgeSideStairs::Foot(0), eastFoot=IsekaiHighridgeSideStairs::Foot(1);
		for (std::size_t lane=0;lane<2;++lane) {
			const auto p=IsekaiHighridgeSideStairs::Foot(lane);
			const auto authored=IsekaiSiegeTestMaps::HighridgeStairRoadEnd(lane);
			const auto old=Floor({lane==0 ? -43.f : 43.f,0.f,p.z});
			CHECK(!clear(old,old) && clear(p,p));
			CHECK(p.x==authored.x && p.z==authored.z);
			CHECK(std::any_of(std::begin(IsekaiSiegeTestMaps::CastleRoads),std::end(IsekaiSiegeTestMaps::CastleRoads),
				[&](const auto& road) { return road.b.x==authored.x && road.b.z==authored.z; }));
		}
		const auto forecourt=Floor({10.f,0.f,12.f});
		const auto roomTarget=Floor({44.5f,0.f,36.f});
		CHECK(FloorContactVenue(eastLane,false)==kEastWardVenue && FloorContactVenue(rearYard,false)==kRearWardVenue);
		CHECK(FloorContactVenue(westLane,false)==kWestWardVenue);
		const auto seam=Floor({37.f,0.f,IsekaiSiegeTestMaps::kHighridgeRearCrossStreetZ});
		CHECK(FloorContactVenue(seam,false)==kRearWardVenue);
		CHECK(!PursuitRoom(kWestWardVenue) && !PursuitRoom(kEastWardVenue) && !PursuitRoom(kRearWardVenue));
		CHECK(!FloorContactVenue(forecourt,false) && FloorContactVenue(forecourt,true)==kOpenCourtVenue);
		CHECK(FloorContactVenue(roomTarget,false)==RoomAt(roomTarget) && RoomAt(roomTarget).has_value());
		using IsekaiHighridgeWardFeedback::Street;
		CHECK(StreetAt(eastLane)==Street::East && StreetAt(rearYard)==Street::Rear && StreetAt(westLane)==Street::West);
		CHECK(!StreetAt(forecourt) && !StreetAt(roomTarget) && !StreetAt({rearYard.x,rearYard.y+3.f,rearYard.z}));
		CHECK(!FloorContactVenue({rearYard.x,rearYard.y+3.f,rearYard.z},true));
		CHECK(!FloorContactVenue(Floor({0.f,0.f,74.f}),true));

		DefenderVenues wardDefenders{};
		Venues<Side::Attackers> wardAttackers{};
		wardDefenders[0]=wardAttackers[0]=FloorContactVenue(roomTarget,false);
		wardDefenders[1]=wardAttackers[1]=FloorContactVenue(rearYard,false);
		wardDefenders[2]=wardAttackers[2]=FloorContactVenue(forecourt,false);
		wardDefenders[3]=wardAttackers[3]=FloorContactVenue(westLane,false);
		wardDefenders[4]=wardAttackers[4]=FloorContactVenue(eastLane,false);
		wardDefenders[5]=wardAttackers[5]=FloorContactVenue(eastLane,false); // never double-fill the same street
		const auto offense=SelectPursuitTargets(EmptyPursuitTargets(),wardDefenders);
		const auto defense=SelectPursuitTargets<Side::Attackers>(EmptyPursuitTargets(),wardAttackers);
		constexpr auto base=kSideBegin<Side::Defenders>;
		CHECK(offense[0]==base && offense[1]==base+3 && offense[2]==base+4 && offense[3]==base+1 && offense[4]==kNoPursuit);
		CHECK(defense[0]==0 && defense[1]==3 && defense[2]==4 && defense[3]==1 && defense[4]==kNoPursuit);
		PursuitVenues previous{};
		for (std::size_t rank=0;rank<4;++rank) previous[rank]=wardDefenders[offense[rank]-base];
		wardDefenders[4]=kRearWardVenue; // the eastern target and an existing rear target meet
		const auto merger=SelectPursuitTargets(offense,wardDefenders,{},previous);
		CHECK(merger[0]==offense[0] && merger[1]==offense[1] && merger[2]==base+5 && merger[3]==base+1);
		wardDefenders[1].reset(); // empty receiving venue: keep the moving contact's original slot
		const auto emptyRear=SelectPursuitTargets(offense,wardDefenders,{},previous);
		CHECK(emptyRear[2]==offense[2] && emptyRear[3]==base+5);
		wardDefenders[1]=kRearWardVenue;
		PursuitRejections failed{};
		failed[kRearWardVenue]=base+1;
		const auto failedRear=SelectPursuitTargets(offense,wardDefenders,failed,previous);
		CHECK(failedRear[2]==base+4 && failedRear[3]==base+5 && failedRear[1]==offense[1]);
		CHECK(!clear(eastLane,rearYard) && !clear(rearYard,eastLane));
		const std::array<std::array<Point,2>,6> moves{{{eastLane,rearYard},{rearYard,eastLane},
			{westLane,rearYard},{rearYard,westLane},{eastFoot,rearYard},{rearYard,eastFoot}}};
		for (const auto& move:moves) {
			const auto from=move[0], to=move[1];
			CHECK(guide->SetTarget(to,std::nullopt));
			auto feet=from;
			for (unsigned hop=0;hop<16 && !SameXZ(feet,to);++hop) {
				const auto next=guide->Next(feet);
				if (!next || !clear(feet,*next)) {
					std::printf("ward route rejected: from (%.2f, %.2f) to (%.2f, %.2f), hop %u at (%.2f, %.2f), endpoints %d/%d\n",
						from.x,from.z,to.x,to.z,hop,feet.x,feet.z,clear(feet,feet),clear(to,to));
					for (const auto& shape:boxes) if (shape && GatePathHits(feet,feet,*shape,Router::Clearance))
						std::printf("origin blocker X %.2f..%.2f Z %.2f..%.2f\n",shape->lower.x,shape->upper.x,shape->lower.z,shape->upper.z);
				}
				CHECK(next && clear(feet,*next));
				feet=Floor(*next);
				CHECK(OnFloor(feet));
			}
			CHECK(SameXZ(feet,to));
		}
	}
	const std::array<Point,kRooms.size()> wrongWall{{{-32.f,0.f,14.f},{32.f,0.f,9.f},{-2.5f,0.f,40.f}}};
	for (std::size_t i=0;i<kRooms.size();++i) {
		const auto& room=kRooms[i];
		const auto passage=IsekaiCastleInterior::RoomPassage(room,0.f);
		const auto outside=Floor(wrongWall[i]), threshold=Floor(passage.outside), target=Floor(passage.inside);
		const auto venue=kLegacyRoomBegin+i;
		CHECK(!RoomAt(outside) && !RoomAt(threshold) && RoomAt(target)==venue);
		CHECK(!RoomAt({target.x,room.inside.upper.y+.6f,target.z}));
		CHECK(clear(threshold,target) && clear(target,threshold));
		CHECK(!clear(outside,target) && !clear(target,outside));
		const auto traverse=[&](Point from,Point to,std::optional<std::size_t> site) {
			CHECK(guide->SetTarget(to,site));
			unsigned corners=0;
			while (!SameXZ(from,to) && corners<16) {
				const auto step=guide->Next(from);
				CHECK(step && clear(from,*step));
				from=Floor(*step);
				++corners;
			}
			CHECK(corners>=2 && SameXZ(from,to)); // can't use the wall-facing straight route
		};
		traverse(outside,target,venue);
		traverse(target,outside,std::nullopt);
		for (const auto& prop:IsekaiCastleInterior::Props(true)) {
			if (prop.room!=i || !prop.solid) continue;
			const auto at=Floor(prop.base);
			CHECK(RoomAt(at)==venue && !clear(at,at)); // real furniture, not empty-room navigation
		}
	}
	{
		using namespace IsekaiCastleInterior;
		namespace Arch=IsekaiCastleRoomArchitecture;
		const auto old=Arch::Describe(kStore);
		const auto updated=Arch::Describe(kStore,true);
		CHECK(updated.count==old.count+2 && kHighridgeStoreNorthWidth==2.40f);
		CHECK(std::string_view(Arch::AssetFor(kStore,true).path)!=Arch::AssetFor(kStore,false).path);
		CHECK(!HighridgeNorthExit(kDuty)); // its new independent door belongs to the west approach, not the rear yard
		CHECK(Arch::Describe(kDuty,true).count==Arch::Describe(kDuty,false).count+2); // south wall becomes two jambs plus lintel
		const auto visibleWest=Floor(RoomPassage(kRooms[kStore],0.f).outside);
		const auto insideTurn=Floor(HighridgeStoreNorthPassage(0.f).inside);
		const auto north=Floor(HighridgeStoreNorthPassage(0.f).outside);
		const auto onNorthWall=Floor({north.x-2.f,north.y,north.z});
		CHECK(RoomAt(insideTurn)==kLegacyRoomBegin+kStore && !RoomAt(north));
		using IsekaiSiegeTestMaps::Map;
		const auto atWalk=IsekaiSiegeTestMaps::Weights(Map::Castle,north.x,north.z);
		CHECK(atWalk.courtSetts>.62f &&
			IsekaiSiegeTestMaps::Weights(Map::Original,north.x,north.z).courtSetts<.1f);
		CHECK(std::fabs(atWalk.grass+atWalk.compactedTrack+atWalk.exposedStone+atWalk.courtSetts-1.f)<.0001f);
		const Point serviceYard[]{north,{north.x,kCourtY,17.2f},{21.f,kCourtY,24.5f},{9.f,kCourtY,24.5f}};
		for (std::size_t n=1;n<std::size(serviceYard);++n) {
			CHECK(clear(serviceYard[n-1],serviceYard[n]));
			for (float f:{.25f,.5f,.75f}) {
				const auto x=Blend(serviceYard[n-1].x,serviceYard[n].x,f);
				const auto z=Blend(serviceYard[n-1].z,serviceYard[n].z,f);
				CHECK(IsekaiSiegeTestMaps::Weights(Map::Castle,x,z).courtSetts>.62f);
			}
		}
		CHECK(clear(visibleWest,insideTurn) && clear(insideTurn,visibleWest));
		CHECK(!clear(onNorthWall,Floor({onNorthWall.x,0.f,10.f})));
		for (const float lateral:{-.55f,0.f,.55f}) {
			const auto leg=HighridgeStoreNorthPassage(lateral);
			CHECK(clear(leg.outside,leg.inside) && clear(leg.inside,leg.outside));
			CHECK(std::fabs(IsekaiHighridgeCourtyard::SupportHeight(leg.outside)-kCourtY)<.005f);
			CHECK(std::any_of(old.parts.begin(),old.parts.begin()+old.count,[&](const auto& part) {
				return part.solid && part.kind==Arch::Kind::Stone &&
					GatePathHits(leg.outside,leg.inside,Arch::At(old.anchor,part.bounds),Router::Clearance);
			})); // default maps still physically closed here
		}
		for (auto first:{visibleWest,north}) {
			auto actor=first;
			const auto last=SameXZ(first,north) ? visibleWest : north;
			IsekaiSiegeHighridgeWard::Router::RoutePlan route{};
			for (auto waypoint:{insideTurn,last}) {
				for (unsigned n=0;n<14 && !SameXZ(actor,waypoint);++n) {
					const auto step=nav->NextFloor(actor,waypoint,route);
					CHECK(step && clear(actor,*step));
					actor=Floor(*step);
				}
				CHECK(SameXZ(actor,waypoint)); // both doors reach the same real interior
			}
		}
	}
	DefenderVenues defenders{};
	Venues<Side::Attackers> attackers{};
	for (std::size_t i=0;i<kOpenCourtVenue;++i) defenders[i]=attackers[i]=i;
	defenders[kOpenCourtVenue]=attackers[kOpenCourtVenue]=kLegacyRoomBegin; // duplicate in first old room
	const auto oldDefense=SelectPursuitTargets(EmptyPursuitTargets(),defenders);
	const auto oldAttack=SelectPursuitTargets<Side::Attackers>(EmptyPursuitTargets(),attackers);
	for (std::size_t i=0;i<kOpenCourtVenue;++i) {
		CHECK(oldDefense[i]==kSideBegin<Side::Defenders>+i && oldAttack[i]==i);
	}
	CHECK(oldDefense.back()==kNoPursuit && oldAttack.back()==kNoPursuit);
	defenders[kLegacyRoomBegin]=attackers[kLegacyRoomBegin]=kOpenCourtVenue; // original target exits its doorway
	const auto newDefense=SelectPursuitTargets(oldDefense,defenders);
	const auto newAttack=SelectPursuitTargets<Side::Attackers>(oldAttack,attackers);
	CHECK(newDefense[kLegacyRoomBegin]==oldDefense[kLegacyRoomBegin] && newAttack[kLegacyRoomBegin]==oldAttack[kLegacyRoomBegin]);
	CHECK(newDefense[kOpenCourtVenue]==kSideBegin<Side::Defenders>+kOpenCourtVenue && newAttack[kOpenCourtVenue]==kOpenCourtVenue);
	{
		// The actual command hall table has no stand point inside its solid.
		// An unreachable selection must not pin the room's only pursuit slot.
		constexpr auto keep=kLegacyRoomBegin+2;
		const auto blocked=Floor(IsekaiCastleInterior::kProps[10].base);
		const auto passage=IsekaiCastleInterior::RoomPassage(kRooms[2],0.f);
		CHECK(RoomAt(blocked)==keep && !guide->SetTarget(blocked,keep));
		DefenderVenues found{};
		found[0]=found[3]=keep;
		found[1]=kLegacyRoomBegin;
		const auto previous=SelectPursuitTargets(EmptyPursuitTargets(),found);
		const auto normal=previous;
		constexpr auto base=kSideBegin<Side::Defenders>;
		CHECK(previous[0]==base+1 && previous[1]==base);
		PursuitRejections failed{};
		failed[keep]=base;
		const auto switched=SelectPursuitTargets(previous,found,failed);
		CHECK(switched[0]==previous[0] && switched[1]==base+3);
		CHECK(guide->SetTarget(Floor(passage.inside),keep) && guide->Next(Floor(passage.outside)));
		CHECK(SelectPursuitTargets(switched,found)==switched); // success keeps the other, no automatic snap back
		failed[keep]=base+3;
		CHECK(SelectPursuitTargets(switched,found,failed)==normal); // both failing: wrap on next bounded retry
		found[3].reset();
		failed[keep]=base;
		CHECK(SelectPursuitTargets(normal,found,failed)==normal); // a sole viable target is never blacklisted
		found[0]=kOpenCourtVenue;
		CHECK(SelectPursuitTargets(normal,found,failed)==normal); // a past room fail doesn't block door handoff
		Venues<Side::Attackers> otherSide{};
		otherSide[0]=otherSide[5]=keep;
		const auto attack=SelectPursuitTargets<Side::Attackers>(EmptyPursuitTargets(),otherSide);
		CHECK(attack[0]==0 && SelectPursuitTargets<Side::Attackers>(attack,otherSide,failed)==attack);
		failed[keep]=0;
		CHECK(SelectPursuitTargets<Side::Attackers>(attack,otherSide,failed)[0]==5);
	}
	{
		// Same main-keep table, two different states: knocked into the
		// planning skin versus starting in real capsule overlap.
		constexpr float radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
		constexpr float skinEdge=(radius+Router::Clearance)*.5f;
		const auto table=IsekaiCastleInterior::Footprint(IsekaiCastleInterior::kProps[10]);
		const auto c=Floor(IsekaiCastleInterior::kProps[10].base);
		const std::array<Point,4> candidates{{{table.lower.x-skinEdge,c.y,c.z},{table.upper.x+skinEdge,c.y,c.z},
			{c.x,c.y,table.lower.z-skinEdge},{c.x,c.y,table.upper.z+skinEdge}}};
		const auto passage=IsekaiCastleInterior::RoomPassage(kRooms[2],0.f);
		const auto target=Floor(passage.inside);
		unsigned repaired=0;
		for (const auto point:candidates) {
			const auto at=Floor(point);
			if (!OnFloor(at)) continue;
			const auto count=std::count_if(boxes.begin(),boxes.end(),[&](const auto& b){
				return b && GatePathHits(at,at,*b,Router::Clearance);
			});
			if (count!=1) continue;
			guide->Reset();
			CHECK(!guide->ResumeFromMargin(at,radius)); // never assigns a new pursuit
			CHECK(guide->SetTarget(target,kLegacyRoomBegin+2));
			CHECK(!guide->Next(at)); // the old path dispatcher discarded the soldier here
			const auto escape=guide->ResumeFromMargin(at,radius);
			CHECK(!guide->ResumeFromMargin(at,Router::Clearance));
			CHECK(!guide->ResumeFromMargin(c,radius)); // genuinely inside the tabletop proxy
			CHECK(!guide->ResumeFromMargin({at.x,at.y+3.f,at.z},radius));
			if (!escape) continue; // face can be pinned by neighboring furniture
			++repaired;
			CHECK(OnFloor(*escape) && clear(*escape,*escape));
			CHECK(std::none_of(boxes.begin(),boxes.end(),[&](const auto& b){
				return b && GatePathHits(at,*escape,*b,radius);
			}));
			CHECK(!guide->ResumeFromMargin(*escape,radius));
			const auto next=guide->Next(*escape);
			CHECK(next && clear(*escape,*next)); // back to ordinary full-clearance pursuit
		}
		CHECK(repaired>0);
		Router::Obstacles pin{};
		pin[0]=Bounds{{-1.0f,0.f,47.0f},{-0.1f,2.f,50.0f}};
		pin[1]=Bounds{{-1.0f,0.f,50.2f},{1.0f,2.f,51.2f}};
		const auto between=Floor({-0.1f+skinEdge,0,49.85f});
		CHECK(GatePathHits(between,between,*pin[0],Router::Clearance) && GatePathHits(between,between,*pin[1],Router::Clearance));
		CHECK(!GatePathHits(between,between,*pin[0],radius) && !GatePathHits(between,between,*pin[1],radius));
		const auto router=std::make_unique<Router>(pin);
		CHECK(!router->RetreatFromPlanningMargin(between,radius)); // two simultaneous skins are not one safe exit
	}
	{
		// An enemy's real body can stand at the edge of the command table,
		// even though its centre fails full planned clearance. Freeze the
		// authored probe and derive the same LOS-checked positions as game AI.
		constexpr auto keep=kLegacyRoomBegin+2;
		const auto table=IsekaiCastleInterior::Footprint(IsekaiCastleInterior::kProps[10]);
		const auto center=Floor(IsekaiCastleInterior::kProps[10].base);
		const float skin=(IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+Router::Clearance)*.5f;
		const auto enemy=Floor({table.upper.x+skin,center.y,center.z});
		CHECK(RoomAt(enemy)==keep && !clear(enemy,enemy));
		const auto east=Floor({enemy.x+.70f,enemy.y,enemy.z});
		const auto southEast=Floor({enemy.x+.707f*.70f,enemy.y,enemy.z-.707f*.70f});
		const auto from=Floor({southEast.x+.05f,southEast.y,southEast.z-.15f});
		CHECK(RoomAt(east)==keep && RoomAt(southEast)==keep && clear(from,southEast) && clear(from,east));
		guide->Reset();
		CHECK(guide->SetTarget(enemy,keep));
		float chosenCost=-1.f;
		guide->WithCosts([&](auto cost) { chosenCost=cost(from); });
		const auto routeChoice=guide->Next(from);
		CHECK(routeChoice && SameXZ(*routeChoice,southEast)); // old order always went due east first
		CHECK(chosenCost>.024f && chosenCost<.026f);
		const auto moving=Floor({enemy.x,enemy.y,enemy.z-.015f});
		CHECK(guide->SetTarget(moving,keep));
		const auto retained=guide->Next(from);
		CHECK(retained && SameXZ(*retained,southEast));
		guide->ResetActorPath();
		const auto chosenFromEast=guide->Next(east);
		CHECK(chosenFromEast && std::hypot(chosenFromEast->x-east.x,chosenFromEast->z-east.z)<.016f);
		CHECK(!guide->SetTarget(Floor(IsekaiCastleInterior::kProps[10].base),keep) && !guide->Next(from));
	}
	{
		// Each authored inner doorway is a real crossing. Positions in its
		// main room and its service room need independent orders, not a shared
		// building-wide target; solid pieces remain blockers in both directions.
		for (const auto split:kInteriorDivisions) {
			const float mid=(split.openingSouth+split.openingNorth)*.5f;
			const auto at=[&](float x,float z) { return Floor({split.axisX+x,0.f,z}); };
			const auto a=at(-1.30f,mid),b=at(1.30f,mid);
			CHECK(RoomAt(a)==split.building && RoomAt(b)==split.building);
			CHECK(RoomEngagementAt(a)==split.building && RoomEngagementAt(b)==split.sideRoom);
			CHECK(WardFloorVenue(a)==split.building && WardFloorVenue(b)==split.sideRoom);
			CHECK(!RoomEngagementAt({b.x,b.y+3.f,b.z}) && !StreetAt(b));
			CHECK(FloorContactVenue(a,false)==split.building && FloorContactVenue(b,false)==split.sideRoom);
			CHECK(clear(a,b) && clear(b,a));
			const auto left=at(-1.30f,split.openingSouth-1.f),right=at(1.30f,split.openingSouth-1.f);
			CHECK(clear(left,left) && clear(right,right) && !clear(left,right) && !clear(right,left));
			// A cover bow already across the fortress threshold can use the
			// actual room path. It cannot exchange that order for outdoor cover
			// or an outstanding doorway/ladder movement claim.
			CHECK(CanUseWardBowReserve(true,true,false,true,true,false));
			CHECK(CanUseWardBowReserve(true,true,false,false,false,true));
			CHECK(!CanUseWardBowReserve(false,true,false,true,true,false));
			CHECK(!CanUseWardBowReserve(true,false,false,true,true,false));
			CHECK(!CanUseWardBowReserve(true,true,true,true,true,false));
			CHECK(!CanUseWardBowReserve(true,true,false,true,false,false));
			CHECK(!CanUseWardBowReserve(true,true,false,false,true,false));
			CHECK(guide->SetTarget(right,split.sideRoom));
			guide->WithCosts([&](auto cost) {
				const float reserveCost=cost(left);
				CHECK(std::isfinite(reserveCost) && reserveCost>0.f);
				WardSeekerChoice choose;
				choose.Consider(12,cost(Floor({800.f,0.f,19.f})),false);
				CHECK(choose.actor==kNoPursuit);
				choose.Consider(40,reserveCost,true);
				CHECK(choose.actor==40 && choose.bowReserve);
				choose.Consider(41,reserveCost,true);
				CHECK(choose.actor==40); // stable tie
				choose.Consider(10,reserveCost+1.f,false);
				choose.Consider(42,reserveCost*.50f,true);
				CHECK(choose.actor==10 && !choose.bowReserve);
				choose.Consider(11,reserveCost,false);
				CHECK(choose.actor==11 && !choose.bowReserve);
			});
			const auto bowStep=guide->Next(left);
			CHECK(bowStep && clear(left,*bowStep) && !SameXZ(*bowStep,right)); // no direct order through the partition
			for (bool eastward:{false,true}) {
				auto feet=eastward ? left : right;
				const auto target=eastward ? right : left;
				const auto venue=eastward ? split.sideRoom : split.building;
				const auto other=eastward ? split.building : split.sideRoom;
				CHECK(!guide->SetTarget(target,other)); // stale other-side command
				CHECK(guide->SetTarget(target,venue));
				bool crossed=false;
				for (unsigned hop=0;hop<12 && !SameXZ(feet,target);++hop) {
					const auto next=guide->Next(feet);
					CHECK(next && clear(feet,*next));
					if ((feet.x<split.axisX)!=(next->x<split.axisX)) {
						const float t=(split.axisX-feet.x)/(next->x-feet.x);
						const float z=feet.z+(next->z-feet.z)*t;
						CHECK(z>=split.openingSouth+Router::Clearance && z<=split.openingNorth-Router::Clearance);
						crossed=true;
					}
					feet=Floor(*next);
				}
				CHECK(crossed && SameXZ(feet,target));
			}
			const auto exercise=[&](auto sideTag,auto venues) {
				constexpr Side side=decltype(sideTag)::value;
				constexpr auto first=kSideBegin<side>;
				venues[0]=FloorContactVenue(a,false);
				auto tracked=SelectPursuitTargets<side>(EmptyPursuitTargets(),venues);
				CHECK(tracked[0]==first);
				PursuitVenues previous{};
				previous[0]=venues[0];
				venues[0]=FloorContactVenue(b,true);
				CHECK(SelectPursuitTargets<side>(tracked,venues,{},previous)[0]==first); // unoccupied destination
				venues[0]=FloorContactVenue(a,false);
				venues[1]=FloorContactVenue(b,false);
				venues[2]=venues[0]; // extra body in the main room cannot duplicate that room's order
				tracked=SelectPursuitTargets<side>(tracked,venues,{},previous);
				CHECK(tracked[0]==first && tracked[1]==first+1 && tracked[2]==kNoPursuit);
				previous[1]=venues[1];
				venues[0]=venues[1];
				const auto merged=SelectPursuitTargets<side>(tracked,venues,{},previous);
				CHECK(merged[0]==first+2 && merged[1]==first+1 && merged[2]==kNoPursuit);
			};
			exercise(std::integral_constant<Side,Side::Defenders>{},DefenderVenues{});
			exercise(std::integral_constant<Side,Side::Attackers>{},Venues<Side::Attackers>{});
			const Point airborne{b.x,b.y+.30f,b.z};
			const auto paused=HoldPursuitDuringHit(airborne,true,false,false,.12f);
			const auto keep=ReadPursuitTargetVenue(airborne,false,false,split.building,paused);
			CHECK(paused && keep==split.building); // report the last real room, not the predicted landing
			CHECK(!ReadPursuitTargetVenue(airborne,false,true,{},paused));
			CHECK(!ReadPursuitTargetVenue(airborne,false,true,split.building,false));
			CHECK(ReadPursuitTargetVenue(b,true,true,keep,false)==split.sideRoom);
			CHECK(!HoldPursuitDuringHit(b,true,true,false,.12f));
			CHECK(!HoldPursuitDuringHit(airborne,false,false,false,.12f));
			CHECK(!HoldPursuitDuringHit(airborne,true,false,true,.12f));
			CHECK(!HoldPursuitDuringHit(airborne,true,false,false,0.f));
			CHECK(!HoldPursuitDuringHit({b.x,b.y-.12f,b.z},true,false,false,.12f));
			CHECK(!HoldPursuitDuringHit({b.x,b.y+.30f,kFrontOuterZ},true,false,false,.12f));
			const auto trackDuringHit=[&](auto sideTag,auto venues) {
				constexpr Side side=decltype(sideTag)::value;
				constexpr auto first=kSideBegin<side>;
				venues[0]=split.building;
				venues[1]=split.building;
				const auto before=SelectPursuitTargets<side>(EmptyPursuitTargets(),venues);
				PursuitVenues previous{};
				previous[0]=split.building;
				venues[0].reset();
				CHECK(SelectPursuitTargets<side>(before,venues,{},previous)[0]==first+1); // old grounded-only result
				venues[0]=keep;
				CHECK(SelectPursuitTargets<side>(before,venues,{},previous)[0]==first);
				venues[0]=ReadPursuitTargetVenue(b,true,true,keep,false);
				const auto landing=SelectPursuitTargets<side>(before,venues,{},previous);
				CHECK(landing[0]==first && landing[1]==first+1);
			};
			trackDuringHit(std::integral_constant<Side,Side::Defenders>{},DefenderVenues{});
			trackDuringHit(std::integral_constant<Side,Side::Attackers>{},Venues<Side::Attackers>{});
		}
	}
	{
		const auto queryCosts=std::make_unique<Router>(boxes);
		const auto left=Floor({-22.f,0.f,7.f}), right=Floor({18.f,0.f,15.f});
		const auto around=Floor({20.f,0.f,17.f});
		const std::array<std::optional<Point>,2> candidates{left,right};
		const std::array<std::optional<Point>,4> withInvalid{left,right,Floor({800.f,0.f,15.f}),std::nullopt};
		const auto keepDoor=Floor(IsekaiCastleInterior::RoomPassage(kRooms[2],0.f).inside);
		unsigned comparedDetours=0;
		queryCosts->WithApproachCosts(candidates,[&](auto baseline) {
			queryCosts->WithApproachOptions(withInvalid,[&](auto best) {
				for (auto p:{left,right,around,keepDoor}) {
					const auto costs=baseline(p);
					const auto actual=best(p);
					if (!clear(p,left) && !clear(p,right) && std::isfinite((std::min)(costs[0],costs[1]))) ++comparedDetours;
					CHECK(actual.index<2 && std::fabs(actual.costSq-(std::min)(costs[0],costs[1]))<.01f);
				}
				CHECK(best(Floor({800.f,0.f,15.f})).index>=withInvalid.size());
			});
		});
		CHECK(comparedDetours>0);
	}
	{
		// A solid from one boundary to the other disconnects the nearest
		// destination. Do not score that partial route or publish a fake leg.
		Router::Obstacles split{};
		split[0]=Bounds{{-.20f,0.f,-100.f},{.20f,6.f,100.f}};
		const auto partition=std::make_unique<Router>(split);
		const auto actor=Floor({-1.f,0.f,19.f}), unreachable=Floor({1.f,0.f,19.f}), reachable=Floor({-8.f,0.f,19.f});
		const std::array<std::optional<Point>,2> goals{unreachable,reachable};
		partition->WithApproachOptions(goals,[&](auto pick) {
			const auto chosen=pick(actor);
			CHECK(chosen.index==1 && chosen.costSq==49.f);
		});
		const std::array<std::optional<Point>,1> deadEnd{unreachable};
		partition->WithApproachOptions(deadEnd,[&](auto pick) { CHECK(!std::isfinite(pick(actor).costSq)); });
	}

	std::printf("Highridge indoor routes, separate service rooms and ward venues: %u source checks\n",checks);
}
