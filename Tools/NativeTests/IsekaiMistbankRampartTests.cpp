#include "../../IsekaiCastleSceneGeometry.h"
#include "../../IsekaiCastleFrontPresence.h"
#include "../../IsekaiCastleWallArcherSidearm.h"
#include "../../IsekaiMistbankStreetOrders.h"
#include "../../IsekaiMistbankWallPursuit.h"

#include <cstdio>
#include <cstdlib>

namespace {
using namespace IsekaiMistbankRampart;
unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { \
	std::fprintf(stderr,"Mistbank rampart line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); \
} } while(false)

struct NamedBox { std::string_view id; Bounds box; bool ground; };
std::vector<NamedBox> Boxes(const GameplayTestLevelDesc& map) {
	std::vector<NamedBox> result;
	for (const auto& p:map.primitives) {
		const auto x=p.position.x-kWorldOriginX,y=p.position.y,z=p.position.z-kWorldOriginZ;
		const auto a=p.scale.x*.5f,b=p.scale.y*.5f,c=p.scale.z*.5f;
		result.push_back({p.name,{{x-a,y-b,z-c},{x+a,y+b,z+c}},p.colliderRole==PhysicsColliderRole::Ground});
	}
	return result;
}
bool Near(Point p,Bounds box,float margin=0.f) {
	return p.x>=box.lower.x-margin && p.x<=box.upper.x+margin &&
		p.z>=box.lower.z-margin && p.z<=box.upper.z+margin;
}
bool HasDeck(const std::vector<NamedBox>& map,Point p,float supportSlack=.001f) {
	return std::any_of(map.begin(),map.end(),[&](const auto& part) {
		return part.ground && Near(p,part.box,supportSlack) && std::fabs(part.box.upper.y-p.y)<=supportSlack;
	});
}
bool CanStand(const std::vector<NamedBox>& map,Point p) {
	constexpr float radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
	constexpr float height=IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
	for (const auto& part:map) {
		if (part.ground || part.box.lower.y>=p.y+height || part.box.upper.y<=p.y+.035f || !Near(p,part.box,radius)) continue;
		std::fprintf(stderr,"Clearance at (%.2f %.2f %.2f), blocked by %.*s\n",p.x,p.y,p.z,
			static_cast<int>(part.id.size()),part.id.data());
		return false;
	}
	return true;
}

void ReadCityDeck(const std::vector<NamedBox>& map) {
	for (std::size_t i=1;i<std::size(CityWalls);++i) {
		const auto a=CityWalls[i-1],b=CityWalls[i],normal=Outward(i);
		const unsigned steps=static_cast<unsigned>(std::ceil(std::hypot(a.x-b.x,a.z-b.z)));
		for (unsigned j=0;j<=steps;++j) for(float lane:{-.58f,0.f,.58f}) {
			const float t=j/static_cast<float>(steps);
			const Point p{Blend(a.x,b.x,t)+normal.x*lane,kWallWalkY,Blend(a.z,b.z,t)+normal.z*lane};
			CHECK(OnDeck(p) && HasDeck(map,p) && CanStand(map,p));
		}
		for (int side:{-1,1}) {
			// Confirm the outer/inner joint itself is sewn to the adjacent
			// segment, not just the middle support path on its own.
			for (auto corner:{i-1,i}) {
				if (corner==0 || corner+1==std::size(CityWalls)) continue;
				const auto end=GuardJoint(corner,side*kDeckHalf);
				const Point p{end.x,kWallWalkY+.40f,end.z};
				CHECK(std::any_of(map.begin(),map.end(),[&](const auto& b) {
					return b.id.rfind("Mistbank.Rampart.Rail.",0)==0 && Near(p,b.box,.001f) &&
						p.y>=b.box.lower.y && p.y<=b.box.upper.y;
				}));
			}
		}
	}
}

void ReadFlightsAndRacks(const std::vector<NamedBox>& map) {
	using IsekaiCastleBattle::FrontPlace;
	using IsekaiCastleBattle::ReadFrontPresence;
	std::array<WallArrowSupply,kAccess.size()> stock{};
	for (std::size_t i=0;i<kAccess.size();++i) {
		const auto& site=kAccess[i];
		const float grade=FootY(site);
		unsigned count=0;
		float prevY=grade,prevZ=kStairFootZ;
		ForEachTread(site,[&](unsigned j,Bounds box){
			++count;
			CHECK(std::fabs(box.upper.z-prevZ)<.0001f && box.upper.y>prevY && box.upper.y-prevY<=kMaxRiser+.0001f);
			CHECK(box.upper.z-box.lower.z>.34f);
			const Point p{site.stairX,box.upper.y,(box.lower.z+box.upper.z)*.5f};
			for (float shift:{-.80f,0.f,.80f}) {
				const Point lane{p.x+shift,p.y,p.z};
				CHECK(HasDeck(map,lane) && CanStand(map,lane) && OnStair(lane));
				CHECK(lane.y>IsekaiSiegeTestMaps::TriangleHeight(Map::City,lane.x,lane.z));
			}
			CHECK(ReadFrontPresence(p,true,false,false,nullptr,true).place==FrontPlace::Transit);
			CHECK(std::any_of(map.begin(),map.end(),[&](const auto& item) {
				return item.id==std::string(site.id)+".Stair.Tread."+std::to_string(j) && item.ground && Near(p,item.box);
			}));
			prevY=box.upper.y; prevZ=box.lower.z;
		});
		CHECK(count>=24 && prevY==kWallWalkY && prevZ==kInnerEdgeZ);
		for (float x:{-.8f,0.f,.8f})
			for (float z=kFrontZ;z<kInnerEdgeZ;z+=.16f) {
				const Point p{site.stairX+x,kWallWalkY,z};
				CHECK(HasDeck(map,p) && CanStand(map,p));
			}
		const auto arrival=DeckMouth(site);
		CHECK(ReadFrontPresence(arrival,true,false,false,nullptr,true).place==FrontPlace::Wall);
		CHECK(ReadFrontPresence(arrival,false,false,false,nullptr,true).place==FrontPlace::Transit);
		const auto pickup=Pickup(site);
		for (float z=kFrontZ;z<=pickup.z;z+=.12f) {
			const Point at{pickup.x,pickup.y,z};
			CHECK(HasDeck(map,at) && CanStand(map,at));
		}
		CHECK(InspectSupply(pickup)==i);
		CHECK(InspectSupply({pickup.x,grade,pickup.z})==std::nullopt);
		CHECK(MatchesSupplyGround(i,true,true,site.supplyDeck,kWallWalkY,1.f));
		CHECK(!MatchesSupplyGround(i,false,true,site.supplyDeck,kWallWalkY,1.f));
		CHECK(!MatchesSupplyGround(i,true,true,kAccess[1u-i].supplyDeck,kWallWalkY,1.f));
		CHECK(!MatchesSupplyGround(i,true,true,site.supplyDeck,kWallWalkY-0.5f,1.f));
	}
	CombatArrowQuiver arrows{12};
	for (unsigned i=0;i<12;++i) CHECK(arrows.CommitRelease(false));
	CHECK(stock[0].TakeManually(true,true,arrows)==8);
	CHECK(stock[0].Stock()==kWallArrowStock-8 && stock[1].Stock()==kWallArrowStock);
	CHECK(stock[1].TakeManually(true,false,arrows)==0);
	stock={};
	CHECK(stock[0].Stock()==kWallArrowStock);
}

void ReadDeckChase(const std::vector<NamedBox>& map) {
	const Point west{-37.f,kWallWalkY,kFrontZ},east{34.f,kWallWalkY,kFrontZ};
	const auto quick=Course(false).Next(west,east);
	CHECK(quick && std::fabs(quick->x)<36.f && quick->z==kFrontZ);
	const auto longWay=Course(true).Next(west,east);
	CHECK(longWay && longWay->x==CityWalls[1].x && longWay->z==CityWalls[1].z);
	auto p=west;
	bool movedAround=false;
	for (unsigned hop=0;hop<32 && std::hypot(p.x-east.x,p.z-east.z)>.01f;++hop) {
		const auto next=Course(true).Next(p,east);
		CHECK(next && (next->x!=p.x || next->z!=p.z));
		CHECK(next->x==p.x || next->z==p.z); // no diagonal cuts across the yard
		const float length=std::hypot(p.x-next->x,p.z-next->z);
		const unsigned pieces=static_cast<unsigned>(std::ceil(length*.4f));
		for (unsigned i=0;i<=pieces;++i) {
			const float t=static_cast<float>(i)/pieces;
			const Point q{Blend(p.x,next->x,t),kWallWalkY,Blend(p.z,next->z,t)};
			CHECK(HasDeck(map,q) && CanStand(map,q));
			if (q.z>100.f) movedAround=true;
		}
		p=*next;
	}
	CHECK(movedAround && p.x==east.x && p.z==east.z);
	CHECK(!Course(true).Next({kBreachX,kWallWalkY,kFrontZ},east));
	const auto& bay=kAccess[0];
	const Point junction{bay.bayX,kWallWalkY,kFrontZ};
	CHECK(Course(false).Next(junction,Pickup(bay))->z==Pickup(bay).z);
	CHECK(Course(false).Next(Pickup(bay),west)->z==kFrontZ);
}

void ReadWallPursuits(const std::vector<NamedBox>& map) {
	namespace Pursuit=IsekaiMistbankWallPursuit;
	using IsekaiCastleBattle::FrontPlace;
	using IsekaiCastleBattle::ReadFrontPresence;
	static_assert(Pursuit::Active(2,2,2) && !Pursuit::Active(1,2,1) &&
		!Pursuit::Active(5,2,0) && !Pursuit::Active(7,0,2));
	const Point west{-37.f,kWallWalkY,kFrontZ},westTarget{-63.f,kWallWalkY,kFrontZ};
	const Point east{34.f,kWallWalkY,kFrontZ},eastTarget{110.f,kWallWalkY,kFrontZ};
	for (const auto p:{west,east,westTarget,eastTarget}) {
		CHECK(HasDeck(map,p) && CanStand(map,p));
		CHECK(ReadFrontPresence(p,true,false,false,nullptr,true).place==FrontPlace::Wall);
	}
	const auto checkLocal=[&](bool breached) {
		std::array<std::optional<Point>,6> fighters{west,east,std::nullopt,westTarget,eastTarget,std::nullopt};
		const auto& course=Course(breached);
		const auto paired=Pursuit::Assign(course,fighters,3,{});
		CHECK(paired[0].actor==0 && paired[0].target==3);
		CHECK(paired[1].actor==1 && paired[1].target==4);
		CHECK(course.Next(west,westTarget)->x==westTarget.x && course.Next(east,eastTarget)->x==eastTarget.x);
		// Both wing assignments stay distinct even if a closer third ally appears.
		fighters[2]=Point{-62.f,kWallWalkY,kFrontZ};
		const auto retained=Pursuit::Assign(course,fighters,3,paired);
		CHECK(retained[0].actor==0 && retained[1].actor==1);
		// A stair or work order removes the actor from the eligible snapshot.
		fighters[0].reset();
		const auto replaced=Pursuit::Assign(course,fighters,3,retained);
		CHECK(replaced[0].actor==2 && replaced[0].target==3 && replaced[1].actor==1);
		// The western defender fell off the real walking surface.
		fighters[3]=Point{westTarget.x,kWallWalkY-1.f,westTarget.z};
		const auto onlyEast=Pursuit::Assign(course,fighters,3,replaced);
		CHECK(onlyEast[0].actor==Pursuit::None && onlyEast[1].target==4);
		fighters[5]=Pickup(kAccess[0]); // reachable via the actual supply mouth
		CHECK(HasDeck(map,*fighters[5]) && course.ProjectForPursuit(*fighters[5]));
		const auto bay=Pursuit::Assign(course,fighters,3,onlyEast);
		CHECK(bay[0].actor==2 && bay[0].target==5);
	};
	checkLocal(false);
	checkLocal(true);
	// All free infantry on one side can still follow an unclaimed opponent
	// on the opposite wall. A changed breach must replace the forward hop
	// with a supported corner, never use the short line over the hole.
	const std::array<std::optional<Point>,3> flank{west,east,std::nullopt};
	const auto assignment=Pursuit::Assign(Course(false),flank,1,{});
	CHECK(assignment[0].actor==0 && assignment[0].target==1);
	const auto reissued=Pursuit::Assign(Course(true),flank,1,assignment);
	CHECK(reissued[0].actor==0 && reissued[0].target==1);
	const auto direct=Course(false).Next(west,east),around=Course(true).Next(west,east);
	CHECK(direct && around && direct->x>west.x && around->x<west.x && HasDeck(map,*around));
	const Point removed{kBreachX,kWallWalkY,kFrontZ};
	CHECK(Course(false).ProjectForPursuit(removed) && !Course(true).ProjectForPursuit(removed));
	const auto withoutDeck=Pursuit::Assign(Course(true),std::array<std::optional<Point>,2>{west,removed},1,{});
	CHECK(withoutDeck[0].actor==Pursuit::None);
	const auto deepBay=Point{kBatteryMouthX,kWallWalkY,kBatteryDeck.upper.z-.36f};
	CHECK(HasDeck(map,deepBay) && Course(true).ProjectForPursuit(deepBay));
}

void ReadCloseDefense(const std::vector<NamedBox>& map) {
	using IsekaiCastleBattle::FrontPlace;
	const float reach=kWallArcherKeepDistance;
	const Point a{-47.f,kWallWalkY,kFrontZ+.82f*kDeckHalf},b{a.x-.35f,a.y,a.z};
	CHECK(HasDeck(map,a) && HasDeck(map,b));
	CHECK(Course(false).Distance(a,b)>reach); // a centerline detour is not a contact distance
	CHECK(Course(true).LocalContact(a,b,reach));
	const Point east{105.f,kWallWalkY,kFrontZ+.82f*kDeckHalf};
	CHECK(HasDeck(map,east) && HasDeck(map,{east.x+1.4f,east.y,east.z}));
	CHECK(Course(true).LocalContact(east,{east.x+1.4f,east.y,east.z},reach));
	const auto low=Point{b.x,b.y-.41f,b.z};
	CHECK(!Course(true).LocalContact(a,low,reach));
	const Point edge{kBreachBay.lower.x-.20f,kWallWalkY,kFrontZ},over{kBreachBay.lower.x+.20f,kWallWalkY,kFrontZ};
	CHECK(Course(false).LocalContact(edge,over,reach));
	CHECK(!Course(true).LocalContact(edge,over,reach));
	CHECK(!Course(true).LocalContact({kBreachBay.lower.x,kWallWalkY,kFrontZ},
		{kBreachBay.upper.x,kWallWalkY,kFrontZ},reach));
	CHECK(!Course(true).LocalContact(a,{a.x-4.f,a.y,a.z},reach));
	CHECK(!Course(true).LocalContact(a,b,0.f));
	const auto bay=Pickup(kAccess[0]);
	const Point beside{bay.x+.28f,bay.y,bay.z};
	CHECK(InspectSupply(bay)==InspectSupply(beside) && InspectSupply(bay));
	CHECK(Course(true).LocalContact(bay,beside,reach));
	// A hostile stepping across an authored parapet mouth remains a local
	// opponent. The same spacing across a solid shoulder must be rejected.
	for (const auto& access:kAccess) {
		const Point rampart{access.bayX,kWallWalkY,kInnerEdgeZ-.65f};
		const auto supply=Pickup(access);
		CHECK(HasDeck(map,rampart) && HasDeck(map,supply));
		CHECK(Course(true).LocalContact(rampart,supply,reach));
		CHECK(Course(true).LocalContact(supply,rampart,reach));
		CHECK(!Course(true).LocalContact({rampart.x,rampart.y-.7f,rampart.z},supply,reach));
		const Point nextToBay{access.bayX+kBayHalfWidth+.55f,kWallWalkY,kInnerEdgeZ-.65f};
		const Point shoulder{access.bayX+kBayHalfWidth-.30f,kWallWalkY,kInnerEdgeZ+.40f};
		CHECK(HasDeck(map,nextToBay) && HasDeck(map,shoulder));
		CHECK(!Course(true).LocalContact(shoulder,nextToBay,reach));
	}
	const Point batteryApproach{kBatteryMouthX,kWallWalkY,kInnerEdgeZ-.65f};
	const Point batteryThreshold{kBatteryMouthX,kWallWalkY,kInnerEdgeZ+.65f};
	CHECK(HasDeck(map,batteryApproach) && HasDeck(map,batteryThreshold));
	CHECK(Course(true).LocalContact(batteryApproach,batteryThreshold,reach));
	CHECK(Course(true).LocalContact(batteryThreshold,batteryApproach,reach));
	const Point batteryOutsideMouth{kBatteryMouthX+kBatteryMouthHalf+.45f,kWallWalkY,batteryApproach.z};
	const Point behindParapet{batteryOutsideMouth.x,kWallWalkY,batteryThreshold.z};
	CHECK(HasDeck(map,batteryOutsideMouth) && HasDeck(map,behindParapet));
	CHECK(!Course(true).LocalContact(batteryOutsideMouth,behindParapet,reach));
	CHECK(!Course(false).LocalContact(batteryOutsideMouth,behindParapet,reach));
	for (const auto i:kSharedLadderLandingSpans) {
		const auto& deck=kCurtainSolids[i];
		const auto x=(deck.lower.x+deck.upper.x)*.5f;
		const Point landing{x,kWallWalkY,kInnerEdgeZ+.65f};
		const Point adjacent{x,kWallWalkY,kInnerEdgeZ-.65f};
		CHECK(HasDeck(map,landing) && HasDeck(map,adjacent));
		CHECK(Course(true).LocalContact(landing,adjacent,reach));
		CHECK(Course(true).LocalContact(adjacent,landing,reach));
		CHECK(Course(true).LocalContact(landing,{x+.4f,landing.y,landing.z+.2f},reach));
	}
	CHECK(!Course(true).LocalContact(batteryThreshold,
		{batteryApproach.x,(std::numeric_limits<float>::quiet_NaN)(),batteryApproach.z},reach));
	const float dx=a.x-b.x;
	const auto score=AssaultBowThreatScore(false,AssaultBowSharesDefenseSurface(FrontPlace::Wall,
		FrontPlace::Wall,Course(true).LocalContact(a,b,reach)),0.f,dx*dx);
	WallArcherSidearmDecision archer{};
	CHECK(archer.Advance(AssaultBowCanDefend(FrontPlace::Wall,true,false),score,true,.02f)==WallArcherSwap::DrawSword);
	CHECK(archer.Advance(AssaultBowCanDefend(FrontPlace::Wall,true,true),score,false,.02f)==WallArcherSwap::None);
	CHECK(archer.Advance(AssaultBowCanDefend(FrontPlace::Wall,true,true),score,true,.02f)==WallArcherSwap::ReadyBow);
	const auto defenderScore=[&](Point from,Point to) {
		const auto x=from.x-to.x,z=from.z-to.z;
		return WallArcherThreatScore(Course(true).LocalContact(from,to,reach),from.y-to.y,x*x+z*z);
	};
	CHECK(archer.Advance(true,defenderScore(behindParapet,batteryOutsideMouth),true,.02f)==WallArcherSwap::None);
	CHECK(archer.Advance(true,defenderScore(batteryThreshold,batteryApproach),true,.02f)==WallArcherSwap::DrawSword);
	for (unsigned i=0;i<4;++i)
		CHECK(archer.Advance(true,defenderScore(batteryThreshold,batteryApproach),true,.25f)==WallArcherSwap::None);
	CHECK(archer.Advance(true,defenderScore(batteryThreshold,batteryOutsideMouth),true,.25f)==WallArcherSwap::None);
	for (unsigned i=0;i<3;++i)
		CHECK(archer.Advance(true,defenderScore(behindParapet,batteryOutsideMouth),true,.25f)==WallArcherSwap::None);
	CHECK(archer.Advance(true,defenderScore(behindParapet,batteryOutsideMouth),true,.25f)==WallArcherSwap::ReadyBow);
}
}

int main() {
	const auto city=Geometry::Describe(Map::City);
	const auto castle=Geometry::Describe(Map::Castle);
	CHECK(std::none_of(castle.primitives.begin(),castle.primitives.end(),[](const auto& p) {
		return std::string_view(p.name).rfind(kRampartPrefix,0)==0;
	}));
	const auto boxes=Boxes(city);
	ReadCityDeck(boxes);
	ReadFlightsAndRacks(boxes);
	ReadDeckChase(boxes);
	ReadWallPursuits(boxes);
	ReadCloseDefense(boxes);
	std::printf("Mistbank rampart: %u authored layout and stock rules (no game or native physics).\n",checks);
}
