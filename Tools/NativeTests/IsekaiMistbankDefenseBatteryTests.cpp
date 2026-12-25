#include "../../CombatScopedGroundBurst.h"
#include "../../IsekaiCastleCrewRelief.h"
#include "../../IsekaiCastleSceneGeometry.h"
#include "../../IsekaiCastleSiegeAim.h"
#include "../../IsekaiHighridgeWatchPosts.h"

#include <cstdio>
#include <cstdlib>

namespace {
using namespace IsekaiCastleMap;
using namespace IsekaiCastleBattle;
namespace City=IsekaiMistbankDefenseBattery;
namespace Wall=IsekaiMistbankRampart;
using IsekaiSiegeTestMaps::Map;
unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { \
	std::fprintf(stderr,"Mistbank battery line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); \
} } while(false)

struct Part { std::string_view id; Bounds b; bool ground; };
std::vector<Part> Parts(const GameplayTestLevelDesc& scene) {
	std::vector<Part> out;
	for (const auto& p:scene.primitives) {
		const Point c{p.position.x-kWorldOriginX,p.position.y,p.position.z-kWorldOriginZ};
		const auto a=p.scale.x*.5f,b=p.scale.y*.5f,d=p.scale.z*.5f;
		out.push_back({p.name,{{c.x-a,c.y-b,c.z-d},{c.x+a,c.y+b,c.z+d}},p.colliderRole==PhysicsColliderRole::Ground});
	}
	return out;
}
bool InXZ(Point p,Bounds b) {
	return p.x>=b.lower.x-.001f && p.x<=b.upper.x+.001f && p.z>=b.lower.z-.001f && p.z<=b.upper.z+.001f;
}
bool HasFloor(const std::vector<Part>& parts,Point p,std::string_view name={}) {
	return std::any_of(parts.begin(),parts.end(),[&](const auto& part) {
		return part.ground && (name.empty() || part.id==name) && InXZ(p,part.b) && std::fabs(p.y-part.b.upper.y)<.001f;
	});
}
bool GroundLeg(const std::vector<Part>& parts,Point a,Point b) {
	constexpr float pad=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kGateApproachSkin;
	if (GatePathHits(a,b,Wall::kBatteryBodyFootprint,pad)) return false;
	for (const auto& p:parts) if (!p.ground && p.b.upper.y>a.y+.035f &&
		p.b.lower.y<a.y+IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters && GatePathHits(a,b,p.b,pad)) {
		std::fprintf(stderr,"Battery corridor meets %.*s\n",static_cast<int>(p.id.size()),p.id.data());
		return false;
	}
	for (unsigned i=0;i<=24;++i)
		if (!HasFloor(parts,{Blend(a.x,b.x,i/24.f),a.y,Blend(a.z,b.z,i/24.f)})) return false;
	return true;
}

void InspectPlacement(const std::vector<Part>& parts) {
	CHECK(City::Site(Map::City)==&City::kSite && City::Site(Map::Castle)==&kHighridgeDefenseArc);
	CHECK(!City::Site(Map::Original));
	CHECK(City::NamedDeck(Wall::kBatteryDeckName));
	CHECK(City::NamedDeck("Cloudbreak.Curtain.0.Deck"));
	CHECK(City::NamedDeck("SiegeTest.Curtain.1.Walk"));
	CHECK(!City::NamedDeck(kHighridgeDefenseArcDeck));
	CHECK(!City::NamedDeck("Mistbank.Rampart.West.Stair.Tread.25") && !City::NamedDeck("Cloudbreak.Curtain.0.Masonry"));
	for (const auto p:FixedStationFooting(City::kSite)) CHECK(HasFloor(parts,p,Wall::kBatteryDeckName));
	const auto seat=City::kSite.operatorFeet;
	CHECK(HasFloor(parts,seat,Wall::kBatteryDeckName));
	CHECK(GroundLeg(parts,Wall::kBatteryDock,Wall::kBatteryService));
	CHECK(GroundLeg(parts,Wall::kBatteryService,seat));
	CHECK(GroundLeg(parts,seat,Wall::kBatteryService));
	CHECK(GroundLeg(parts,Wall::kBatteryService,Wall::kBatteryDock));
	for (float lane:{-.55f,0.f,.55f})
		CHECK(GroundLeg(parts,{-47.f,kWallWalkY,kFrontZ+lane},{-32.f,kWallWalkY,kFrontZ+lane}));
	CHECK(Wall::OnDeck(seat) && !Wall::OnDeck({seat.x,2.40f,seat.z}));
	const auto unchanged=kFixedBoltSite.operatorFeet;
	CHECK(HasFloor(parts,unchanged,kFixedBoltSite.deckName));
}

void InspectHandoffs(const std::vector<Part>& parts) {
	using City::Connection;
	using IsekaiHighridgeBatteryRelief::VacatesStation;
	const auto footing=[](Point p) {return StationOperatorFooting{true,true,true,p.y,p.y,1.f};};
	const auto& broken=Wall::Course(true);
	const auto& intact=Wall::Course(false);
	unsigned baseCrew=0,alternates=0;
	for (const auto& slot:BuildRoster(Side::Defenders)) {
		if (!IsLocalRelief(slot,Side::Defenders,Zone::West)) continue;
		const auto from=IsekaiHighridgeWatchPosts::DeploymentFeet(Map::City,slot);
		if (HighridgeDefenseArcCrew(slot)) {
			++baseCrew;
			CHECK(from.x==City::kSite.operatorFeet.x && from.z==City::kSite.operatorFeet.z);
		} else {
			++alternates;
			const auto route=City::Plan(broken,from,footing(from),true);
			CHECK(route.connection==Connection::Connected && GroundLeg(parts,from,route.next));
		}
	}
	CHECK(baseCrew==1 && alternates==3);
	const auto start=Wall::kBatteryDock;
	const auto dock=City::Plan(intact,start,footing(start),true);
	CHECK(dock.connection==Connection::Connected && dock.next.z==Wall::kBatteryService.z);
	const auto next=City::Plan(intact,dock.next,footing(dock.next),true);
	CHECK(next.connection==Connection::Connected && next.next.x==City::kSite.operatorFeet.x && next.meters<dock.meters);
	const auto wrong=City::Plan(intact,{start.x,kCourtY,start.z},footing({start.x,kCourtY,start.z}),false);
	CHECK(wrong.connection==Connection::OffDeck && IsekaiHighridgeBatteryRelief::VacatesStation(wrong,true,false));
	auto missing=footing(start);
	missing.stationFloor=false;
	const auto unobserved=City::Plan(intact,start,missing,true);
	CHECK(unobserved.connection==Connection::Unobserved && !IsekaiHighridgeBatteryRelief::VacatesStation(unobserved,true,false));
	const Point east{8.f,kWallWalkY,kFrontZ};
	const auto before=City::Plan(intact,east,footing(east),true);
	CHECK(before.connection==Connection::Connected && !VacatesStation(before,true,false));
	const auto detour=broken.Distance(east,Wall::kBatteryDock);
	CHECK(detour && broken.Next(east,Wall::kBatteryDock));
	const auto cut=City::Plan(broken,east,footing(east),true);
	CHECK(cut.connection==Connection::NoLocalRoute && VacatesStation(cut,true,false));
	CHECK(cut.meters>*detour && cut.meters>before.meters);
	CHECK(!VacatesStation(cut,true,true)); // the live charge must finish/cancel under the original rules
	const auto lostProbe=City::Plan(broken,east,StationOperatorFooting{},true);
	CHECK(lostProbe.connection==Connection::Unobserved && !VacatesStation(lostProbe,true,false));
	// A trusted collider outside the graph is not a measured detour.
	const Point unmapped{0.f,kWallWalkY,100.f};
	CHECK(!broken.Distance(unmapped,Wall::kBatteryDock));
	CHECK(City::Plan(broken,unmapped,footing(unmapped),true).connection==Connection::Unobserved);
	std::printf("Authored west battery route: intact %.2f m, breached detour %.2f m, local alternates %u.\n",
		before.meters,cut.meters,alternates);
	CHECK(CheckStationOperatorAccess(Map::City,true,[]{return false;})==StationOperatorAccess::WrongFooting);
	CHECK(!CanContinueStationCharge(StationOperatorAccess::WrongFooting,false,true,10.f,10.f));
	CHECK(!ResolveShotCompletion(false,true).spendRound);
}

bool SegmentHits(Point a,Point b,Bounds v) {
	float lo=0.f,hi=1.f;
	const auto clip=[&](float from,float to,float min,float max) {
		if (from==to) return from>=min && from<=max;
		const float t0=(min-from)/(to-from),t1=(max-from)/(to-from);
		lo=(std::max)(lo,(std::min)(t0,t1)); hi=(std::min)(hi,(std::max)(t0,t1));
		return lo<=hi;
	};
	return clip(a.x,b.x,v.lower.x,v.upper.x) && clip(a.y,b.y,v.lower.y,v.upper.y) && clip(a.z,b.z,v.lower.z,v.upper.z);
}
void InspectFire(const std::vector<Part>& parts) {
	CounterThreats situation{{LadderThreat::Moving,LadderThreat::Ready},false,true};
	CHECK(City::TargetOrder(situation)[0]==CounterTarget::WestLadder);
	CHECK(CounterTargetOrder(Side::Defenders,situation)[0]==CounterTarget::EastLadder);
	const auto muzzle=City::kSite.body.origin;
	const Point launch{muzzle.x,muzzle.y+SiegeMuzzleHeight(SiegeFlightKind::Cinder),muzzle.z};
	const Point west{kClimbingRoutes[0].foot.x,4.5f,-24.f}; // fixed exposed carriage envelope
	SiegeHeading heading{};
	CHECK(SolveSiegeHeading(launch,west,kDefenseArcReach,3.14159265f,heading));
	CHECK(!SolveSiegeHeading(launch,{west.x,west.y,24.f},kDefenseArcReach,3.14159265f,heading));
	const auto flight=BuildSiegeFlight(SiegeFlightKind::Cinder,launch,west);
	CHECK(SiegeFlightSeesTarget(flight,100,[&](Point a,Point b) -> std::uint64_t {
		for (const auto& part:parts) if (SegmentHits(a,b,part.b)) {
			std::fprintf(stderr,"Battery authored trajectory blocked by %.*s\n",static_cast<int>(part.id.size()),part.id.data());
			return 200;
		}
		return SegmentHits(a,b,{{west.x-.4f,west.y-.5f,west.z-.55f},{west.x+.4f,west.y+.5f,west.z+.55f}}) ? 100 : 0;
	}));
	for (bool registered:{false,true}) for (bool firstImpact:{false,true}) for (bool ground:{false,true})
		CHECK(static_cast<bool>(CombatScopedGroundBurst::DefenseBatteryLanding(registered,firstImpact,ground))==
			(registered && firstImpact && ground));
}

void InspectFieldPressure(const std::vector<Part>& parts) {
	const auto ground=[](float x,float z) {
		return Point{x,IsekaiSiegeTestMaps::TriangleHeight(Map::City,x,z),z};
	};
	const auto target=ground(kClimbingRoutes[0].foot.x,-24.f);
	const auto support=ground(target.x+1.25f,target.z+.5f);
	const auto scattered=ground(target.x+4.f,target.z);
	const auto friendly=ground(target.x-.6f,target.z);
	CHECK(City::PressureGroundCandidate(target,true,false));
	CHECK(!City::PressureGroundCandidate(target,false,false));
	CHECK(!City::PressureGroundCandidate(target,true,true));
	CHECK(!City::PressureGroundCandidate(ground(target.x,kFrontOuterZ-City::kPressureRadius*.5f),true,false));
	CHECK(!City::PressureGroundCandidate(ground(target.x,7.f),true,false));
	CHECK(!City::PressureGroundCandidate({target.x,(std::numeric_limits<float>::quiet_NaN)(),target.z},true,false));
	const std::array<std::optional<Point>,2> group{target,support};
	const std::array<std::optional<Point>,2> spread{target,scattered};
	const std::array<std::optional<Point>,1> noFriend{}, nearFriend{friendly}, farFriend{scattered};
	CHECK(City::ReadPressureCount(target,noFriend,group)==2);
	CHECK(City::ReadPressureCount(target,nearFriend,group)==0);
	CHECK(City::ReadPressureCount(target,farFriend,group)==2);
	CHECK(City::ReadPressureCount(target,noFriend,spread)==0);
	const auto muzzle=City::kSite.body.origin;
	const Point launch{muzzle.x,muzzle.y+SiegeMuzzleHeight(SiegeFlightKind::Cinder),muzzle.z};
	const Point aim{target.x,target.y-City::kPressureAimSink,target.z};
	SiegeHeading heading{};
	CHECK(SolveSiegeHeading(launch,aim,kDefenseArcReach,3.14159265f,heading));
	const auto flight=BuildSiegeFlight(SiegeFlightKind::Cinder,launch,aim);
	struct GroundContact { Point at{}; bool currentTerrain=false; };
	const auto gap=[&](Point p) { return p.y-ground(p.x,p.z).y; };
	const auto actualGeometry=[&](Point a,Point b)->std::optional<GroundContact> {
		for (const auto& part:parts) if (SegmentHits(a,b,part.b)) {
			std::fprintf(stderr,"Ground trajectory blocked by %.*s\n",static_cast<int>(part.id.size()),part.id.data());
			return GroundContact{b,false};
		}
		if (gap(b)>0.f) return {};
		// The fixtures use the same authored City terrain triangle, not a
		// flat plane or a new real-time physics world.
		for (unsigned i=0;i<16;++i) {
			const Point mid{(a.x+b.x)*.5f,(a.y+b.y)*.5f,(a.z+b.z)*.5f};
			if (gap(mid)>0.f) a=mid; else b=mid;
		}
		return GroundContact{b,true};
	};
	const auto accepts=[&](const std::optional<GroundContact>& hit) {
		return City::PressureLandingMatches(target,hit->at,hit->currentTerrain);
	};
	CHECK(SiegeFlightMatchesFirstSolid(flight,actualGeometry,accepts));
	CHECK(!City::PressureLandingMatches(target,target,false)); // deck/wall/unsigned terrain
	CHECK(!City::PressureLandingMatches(target,scattered,true));  // same terrain owner, earlier patch
	CHECK(!City::PressureLandingMatches(target,{target.x,target.y-.10f,target.z},true));
	unsigned read=0;
	CHECK(!SiegeFlightMatchesFirstSolid(flight,[&](Point,Point)->std::optional<GroundContact> {
		++read;
		return read==1 ? GroundContact{scattered,true} : GroundContact{target,true};
	},accepts) && read==1);
	read=0;
	CHECK(!SiegeFlightMatchesFirstSolid(flight,[&](Point,Point)->std::optional<GroundContact> {
		++read;
		return GroundContact{target,false};
	},accepts) && read==1);
	CHECK(!SiegeFlightMatchesFirstSolid(flight,[](Point,Point) { return std::optional<GroundContact>{}; },accepts));
}
}

int main() {
	const auto scene=Geometry::Describe(Map::City);
	const auto parts=Parts(scene);
	InspectPlacement(parts);
	InspectHandoffs(parts);
	InspectFire(parts);
	InspectFieldPressure(parts);
	std::printf("Mistbank defense battery: %u spatial, station and handoff contracts (offline).\n",checks);
}
