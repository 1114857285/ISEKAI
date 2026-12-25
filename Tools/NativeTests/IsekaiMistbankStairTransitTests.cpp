#include "../../IsekaiCastleSceneGeometry.h"
#include "../../IsekaiMistbankStairTransit.h"
#include "../../IsekaiMistbankStreetOrders.h"
#include "../../IsekaiMistbankBattleDirector.h"
#include "../../IsekaiCastleWallArcherSidearm.h"

#include <cstdio>
#include <cstdlib>

namespace {
namespace Flight=IsekaiMistbankStairTransit;
using namespace IsekaiCastleMap;
using namespace Flight;
unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::fprintf(stderr,"Mistbank stair line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); } } while(false)

Surface DescribeSupport(const GameplayTestLevelDesc& geometry,std::size_t lane,Point point) {
	const auto p=ToWorld(point);
	for (std::size_t i=0;i<geometry.primitives.size();++i) {
		const auto& b=geometry.primitives[i];
		if (b.colliderRole!=PhysicsColliderRole::Ground ||
			std::fabs(p.x-b.position.x)>b.scale.x*.5f+.001f ||
			std::fabs(p.z-b.position.z)>b.scale.z*.5f+.001f) continue;
		const auto floor=Identify(lane,point,i+1,b.name,b.position.y+b.scale.y*.5f);
		if (floor!=Surface::None) return floor;
	}
	return Surface::None;
}

void Cross(const GameplayTestLevelDesc& city,std::size_t lane,Duty duty,const std::vector<Point>& treads) {
	const bool up=Ascending(duty);
	const auto entry=End(lane,!up),exit=End(lane,up);
	const auto in=up ? Surface::Court : Surface::Deck,out=up ? Surface::Deck : Surface::Court;
	Crossing order{duty,false};
	CHECK(Advance(lane,order,entry,true,Surface::None,false).state==State::Lost && !order.committed);
	CHECK(Advance(lane,order,entry,true,in,true).state==State::Pause && !order.committed);
	const auto enter=Advance(lane,order,entry,true,in,false);
	CHECK(enter.state==State::Walk && order.committed && enter.goal.y==entry.y);
	CHECK((enter.goal.z<entry.z)==up);
	for (std::size_t i=0;i<treads.size();++i) {
		const auto pos=treads[up ? i : treads.size()-i-1];
		const auto support=DescribeSupport(city,lane,pos);
		CHECK(support==Surface::Tread);
		CHECK(Advance(lane,order,pos,false,Surface::None,false).state==State::Pause && order.committed);
		CHECK(Advance(lane,order,pos,true,Surface::None,false).state==State::Lost);
		const auto next=Advance(lane,order,pos,true,support,false);
		CHECK(next.state==State::Walk && next.goal.x==pos.x && next.goal.y==pos.y && (next.goal.z<pos.z)==up);
	}
	CHECK(Advance(lane,order,exit,true,out,false).state==State::Clear);
	CHECK(Advance(lane,order,{exit.x,exit.y+.60f,exit.z},true,out,false).state!=State::Clear);
	CHECK(Advance(1-lane,order,exit,true,out,false).state==State::Lost);
}

void CheckArcherRecovery(const GameplayTestLevelDesc& city,std::size_t lane,const std::vector<Point>& treads) {
	for (const bool bowEquipped:{false,true}) {
		CHECK(!AllowsLoadout(Admission::FreshOrder,true,bowEquipped));
		for (const auto purpose:{Admission::FreshOrder,Admission::RecoverOnTread,Admission::RetainOrder})
			CHECK(AllowsLoadout(purpose,false,bowEquipped)==!bowEquipped);
		CHECK(AllowsLoadout(Admission::RecoverOnTread,true,bowEquipped));
		CHECK(AllowsLoadout(Admission::RetainOrder,true,bowEquipped));
	}
	const auto matchTread=[&](std::size_t wing,Point feet,bool grounded)->std::optional<std::size_t> {
		return grounded && DescribeSupport(city,wing,feet)==Surface::Tread ? std::optional{wing} : std::nullopt;
	};
	const auto a=treads[2],b=treads[3],other=treads[5];
	const auto onTread=matchTread(lane,a,true);
	CHECK(ShareTread(onTread,matchTread(lane,b,true)));
	CHECK(!ShareTread(onTread,matchTread(lane,b,false)));
	CHECK(!ShareTread(onTread,matchTread(1-lane,b,true)));
	CHECK(!ShareTread(onTread,matchTread(lane,End(lane,true),true)));
	CHECK(!ShareTread(onTread,std::optional{1-lane}));
	CHECK(!ShareTread({},{}));
	const auto threat=[&](Point p,bool grounded) {
		const auto dz=a.z-p.z;
		return WallArcherThreatScore(ShareTread(onTread,matchTread(lane,p,grounded)),a.y-p.y,dz*dz);
	};
	CHECK(std::isfinite(threat(b,true))); // contact on the next actual rise
	CHECK(!std::isfinite(threat(other,true))); // another actual tread does not grant vertical reach
	CHECK(!std::isfinite(threat(b,false)));
	auto route=Recover(lane,a);
	const auto original=route;
	const auto before=Advance(lane,route,a,true,DescribeSupport(city,lane,a),false);
	CHECK(before.state==State::Walk && route.committed);
	WallArcherSidearmDecision swap{};
	CHECK(swap.Advance(true,threat(b,true),false,.10f)==WallArcherSwap::None && !swap.sword);
	CHECK(swap.Advance(true,threat(b,true),true,.10f)==WallArcherSwap::DrawSword);
	CHECK(AllowsLoadout(Admission::RetainOrder,true,!swap.sword));
	CHECK(swap.Advance(true,threat(b,false),false,kWallArcherClearTime)==WallArcherSwap::None && swap.sword);
	CHECK(swap.Advance(true,threat(b,false),true,.10f)==WallArcherSwap::ReadyBow);
	CHECK(AllowsLoadout(Admission::RetainOrder,true,!swap.sword));
	const auto resumed=Advance(lane,route,a,true,DescribeSupport(city,lane,a),false);
	CHECK(route.duty==original.duty && route.committed && resumed.state==State::Walk && resumed.goal.z==before.goal.z);
	const auto top=Ascending(route.duty);
	const auto dest=End(lane,top);
	const auto support=top ? DescribeSupport(city,lane,dest) : Identify(lane,dest,kTerrainOwner,"terrain",dest.y);
	CHECK(support==(top ? Surface::Deck : Surface::Court));
	CHECK(Advance(lane,route,dest,true,support,false).state==State::Clear);
}

void CheckReleasedEngineers(IsekaiMistbankDistrict::Router& geometryRouter) {
	using namespace IsekaiCastleBattle;
	namespace City=IsekaiMistbankDistrict;
	using Contact=City::ContactDuty;
	const auto roster=BuildRoster(Side::Defenders);
	AttackEngineeringWork retired{false,false,{false,false}};
	const AttackEngineeringWork active{};
	std::array<unsigned,3> recruited{};
	std::size_t west=kRosterSize;
	for (std::size_t i=0;i<roster.size();++i) {
		const auto& slot=roster[i];
		if (slot.side==Side::Attackers && slot.role==Role::Assault) {
			CHECK(CityAttackInfantry(slot,active) && CityAttackInfantry(slot,retired));
			continue;
		}
		CHECK(!CityAttackInfantry(slot,active));
		const bool knowsWork=slot.side==Side::Attackers && slot.role==Role::EngineCrew;
		CHECK(CityAttackInfantry(slot,retired)==knowsWork);
		if (!knowsWork) continue;
		const auto zone=slot.zone==Zone::West ? 0u : slot.zone==Zone::Gate ? 1u : 2u;
		++recruited[zone];
		AssaultRoutes orders{};
		orders.supportDispatched=true;
		CHECK(CanFollowSupportOrders(slot,orders) && !CityAttackInfantry(slot,orders.engineering));
		const auto left=AttackEngineeringWork{false,false,{true,false}};
		CHECK(CityAttackInfantry(slot,left)==(slot.zone!=Zone::West));
		const auto right=AttackEngineeringWork{false,false,{false,true}};
		CHECK(CityAttackInfantry(slot,right)==(slot.zone!=Zone::East));
		if (slot.zone==Zone::Gate) {
			CHECK(!CityAttackInfantry(slot,{true,false,{false,false}}));
			CHECK(!CityAttackInfantry(slot,{false,true,{false,false}}));
		}
		if (slot.zone==Zone::West) west=i;
	}
	CHECK((recruited==std::array<unsigned,3>{4,4,4}) && west<kAttackerCount);
	for (const auto p:BuildRoster(Side::Attackers))
		if (p.player) CHECK(!CityAttackInfantry(p,retired));

	// Use the actual city contact director with one available attacker and
	// one defender in the market. No engine, NPC movement or damage executed.
	struct Member {
		DirectX::XMFLOAT3 feet{};
		EcsSimpleEnemyAiComponent* ai=nullptr;
		bool grounded=false;
		FrontPresence standing{FrontPlace::Outside};
	};
	std::array<Member,kRosterSize> members{};
	EcsSimpleEnemyAiComponent engineer{};
	engineer.attackRange=1.85f;
	const auto setFloor=[&](std::size_t i,Point p,EcsSimpleEnemyAiComponent* ai) {
		const auto w=ToWorld(p);
		members[i]={{w.x,w.y,w.z},ai,true,{FrontPlace::Court}};
	};
	const auto from=City::FloorPoint(9.f,21.f);
	std::size_t defender=kRosterSize;
	std::optional<City::Post> target;
	for (std::size_t i=kAttackerCount;i<roster.size();++i) {
		target=City::ReservePost(roster[i]);
		if (target) { defender=i; break; }
	}
	CHECK(target);
	setFloor(west,from,&engineer);
	setFloor(defender,target->feet,nullptr);
	MistbankOrders director{};
	auto context=active;
	bool crossing=false;
	const auto issue=[&] {
		director.Prepare(members,roster,[&](std::size_t i) {
			return i==west && !crossing && CityAttackInfantry(roster[i],context) ? Contact::Infantry : Contact::Unavailable;
		},[&](std::size_t i){return i==defender;},.25f);
		return director.Issued(west,from,roster[west],IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters);
	};
	CHECK(!issue());
	context=retired;
	CHECK(issue());
	crossing=true;
	CHECK(!issue());

	// If the opponent is up on the wall, the same freed engineer can be
	// considered for a legal cross-wing flight instead of stalling below.
	const auto wall=End(0,true);
	const auto deck=ClosingDeckCost(IsekaiMistbankRampart::Course(true),0,wall);
	CHECK(deck && Request(Side::Attackers,FrontPlace::Court,{false,false,true})==Duty::AssaultUp);
	geometryRouter.WithApproachCosts({Foot(0),Foot(1)},[&](auto read) {
		CHECK(std::isfinite(ClosingAscentCost(read(from)[0],deck)));
	});
}

void CheckDefenseEngineeringRelease() {
	using namespace IsekaiCastleBattle;
	namespace City=IsekaiMistbankDistrict;
	using Work=DefenseWorkState;
	using Contact=City::ContactDuty;
	CHECK(ObserveDefenseWork(false,true,false,0,false,false)==Work::Unknown);
	CHECK(ObserveDefenseWork(true,false,false,0,false,false)==Work::Unknown);
	CHECK(ObserveDefenseWork(true,false,true,1,false,false)==Work::Reserved);
	CHECK(ObserveDefenseWork(true,false,true,0,true,false)==Work::Reserved);
	CHECK(ObserveDefenseWork(true,false,true,0,false,true)==Work::Reserved);
	CHECK(ObserveDefenseWork(true,false,true,0,false,false)==Work::Retired);
	CHECK(ObserveDefenseWork(true,true,false,3,false,false)==Work::Retired);
	const auto roster=BuildRoster(Side::Defenders);
	const DefenseEngineeringWork armed{true,{{{Zone::Gate,Work::Reserved},{Zone::West,Work::Reserved}}}};
	const DefenseEngineeringWork westEnded{true,{{{Zone::Gate,Work::Reserved},{Zone::West,Work::Retired}}}};
	const DefenseEngineeringWork allEnded{true,{{{Zone::Gate,Work::Retired},{Zone::West,Work::Retired}}}};
	const DefenseEngineeringWork westUnknown{true,{{{Zone::Gate,Work::Retired},{Zone::West,Work::Unknown}}}};
	auto invalid=armed;
	invalid.posts[1].zone=Zone::Gate;
	std::array<unsigned,3> released{};
	std::size_t west=kRosterSize;
	for (std::size_t i=0;i<roster.size();++i) {
		const auto& slot=roster[i];
		const bool defender=slot.side==Side::Defenders && !slot.player;
		const bool crew=defender && slot.role==Role::EngineCrew;
		const bool ordinary=defender && (slot.role==Role::WallGuard || slot.role==Role::Reserve);
		CHECK(!ReleasedDefenseEngineer(slot,{}));
		CHECK(!ReleasedDefenseEngineer(slot,invalid));
		CHECK(CityDefenseInfantry(slot,{})==ordinary);
		CHECK(ReleasedDefenseEngineer(slot,armed)==(crew && slot.zone==Zone::East));
		CHECK(ReleasedDefenseEngineer(slot,westEnded)==(crew && slot.zone!=Zone::Gate));
		CHECK(ReleasedDefenseEngineer(slot,allEnded)==crew);
		CHECK(ReleasedDefenseEngineer(slot,westUnknown)==(crew && slot.zone==Zone::Gate));
		CHECK(CityDefenseInfantry(slot,westEnded)==(ordinary || (crew && slot.zone!=Zone::Gate)));
		if (!crew) continue;
		const auto zone=slot.zone==Zone::Gate ? 0u : slot.zone==Zone::West ? 1u : 2u;
		++released[zone];
		if (slot.zone==Zone::West) west=i;
	}
	CHECK((released==std::array<unsigned,3>{4u,4u,4u}) && west<kRosterSize);

	struct Member {
		DirectX::XMFLOAT3 feet{};
		EcsSimpleEnemyAiComponent* ai=nullptr;
		bool grounded=false;
		FrontPresence standing{FrontPlace::Outside};
	};
	std::array<Member,kRosterSize> members{};
	EcsSimpleEnemyAiComponent engineer{};
	engineer.attackRange=1.85f;
	const auto from=City::FloorPoint(9.f,21.f);
	const auto& market=IsekaiMistbankWard::kBuildings[1].shell;
	const auto approach=IsekaiMistbankWard::DoorPoint(market,market.doors[0],1.35f);
	const auto enemy=City::FloorPoint(approach.x,approach.z);
	const auto place=[&](std::size_t i,Point p,EcsSimpleEnemyAiComponent* ai) {
		const auto w=ToWorld(p);
		members[i]={{w.x,w.y,w.z},ai,true,{FrontPlace::Court}};
	};
	place(west,from,&engineer);
	place(0,enemy,nullptr);
	CHECK(City::Venue(enemy)==1u);
	MistbankOrders director{};
	bool busy=false;
	const auto order=[&](const DefenseEngineeringWork& context) {
		director.Prepare(members,roster,[&](std::size_t i) {
			return i==west && !busy && ReleasedDefenseEngineer(roster[i],context) ? Contact::Infantry : Contact::Unavailable;
		},[](std::size_t i){return i==0;},.25f);
		return director.Issued(west,from,roster[west],IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters);
	};
	CHECK(!order(armed));
	CHECK(!order(westUnknown));
	CHECK(order(westEnded));
	CHECK(CityDefenseInfantry(roster[west],westEnded) &&
		Request(Side::Defenders,FrontPlace::Wall,{true,false,false,false,false,true})==Duty::RetreatDown);
	busy=true;
	CHECK(!order(westEnded)); // a real stair/operation still has first claim
}
}

int main() {
	using IsekaiSiegeTestMaps::Map;
	namespace City=IsekaiMistbankDistrict;
	const auto city=Geometry::Describe(Map::City);
	const auto obstacles=City::CollectWalls(city.primitives,[](const auto& p){return p.colliderRole==PhysicsColliderRole::Wall;});
	CHECK(obstacles);
	const auto router=std::make_unique<City::Router>(*obstacles);
	CheckReleasedEngineers(*router);
	CheckDefenseEngineeringRelease();
	CHECK(Request(Side::Attackers,FrontPlace::Wall,{true,true,true})==Duty::AssaultDown);
	CHECK(Request(Side::Attackers,FrontPlace::Court,{true,true,true})==Duty::None);
	CHECK(Request(Side::Attackers,FrontPlace::Court,{false,false,true})==Duty::AssaultUp);
	CHECK(Request(Side::Attackers,FrontPlace::Court,{false,false,false,true})==Duty::AssaultUp);
	CHECK(Request(Side::Attackers,FrontPlace::Outside,{true,true,true})==Duty::None);
	CHECK(Request(Side::Defenders,FrontPlace::Court,{true,true,true})==Duty::ReliefUp);
	CHECK(Request(Side::Defenders,FrontPlace::Court,{})==Duty::None);
	CHECK(Request(Side::Defenders,FrontPlace::Wall,{true,false,false,false,false,true})==Duty::RetreatDown);
	CHECK(Request(Side::Defenders,FrontPlace::Court,{true,true,false,false,true,true})==Duty::None);
	CHECK(RetainApproach({Duty::ReliefUp,false},Duty::ReliefUp,false));
	CHECK(!RetainApproach({Duty::ReliefUp,false},Duty::ReliefUp,true));
	CHECK(!RetainApproach({Duty::ReliefUp,false},Duty::None,false));
	CHECK(RetainApproach({Duty::ReliefUp,true},Duty::None,true));
	{
		constexpr std::size_t west=0;
		constexpr auto firstGuard=IsekaiCastleBattle::kAttackerCount;
		Demand pressure{};
		pressure.wallAttackers=true;
		CHECK(CanBorrowWallRelief(pressure,true,false));
		CHECK(!CanBorrowWallRelief(pressure,false,false)); // the flight already carries traffic
		CHECK(!CanBorrowWallRelief(pressure,true,true)); // local relief has first claim
		pressure.treadDefenders=true;
		CHECK(!CanBorrowWallRelief(pressure,true,false));
		pressure.treadDefenders=false;
		pressure.retreat=true;
		CHECK(!CanBorrowWallRelief(pressure,true,false));
		pressure.retreat=false;
		pressure.wallAttackers=false;
		pressure.treadAttackers=true;
		CHECK(!CanBorrowWallRelief(pressure,true,false)); // borrow only for a confirmed wall threat
		const auto eastGuard=City::FloorPoint(9.f,21.f);
		const auto westGuard=City::FloorPoint(-9.f,21.f);
		const Point hostile{-76.f,kWallWalkY,kFrontZ};
		const auto& breached=IsekaiMistbankRampart::Course(true);
		const auto upper=ClosingDeckCost(breached,west,hostile);
		CHECK(upper && *upper>0.f && Wing(eastGuard)!=west);
		const Point gap{(kBreachBay.lower.x+kBreachBay.upper.x)*.5f,kWallWalkY,kFrontZ};
		CHECK(!ClosingDeckCost(breached,west,gap));
		router->WithApproachCosts({Foot(west),std::nullopt},[&](auto readCost) {
			const auto eastCost=readCost(eastGuard)[west];
			const auto westCost=readCost(westGuard)[west];
			CHECK(std::isfinite(eastCost) && std::isfinite(westCost));
			CrossWingReliefChoice choice{};
			choice.Consider(firstGuard,westGuard,west,westCost,upper);
			choice.Consider(firstGuard,eastGuard,west,eastCost,std::nullopt);
			choice.Consider(firstGuard,End(1,true),west,eastCost,upper); // wrong bearing surface
			choice.Consider(0,eastGuard,west,0.f,upper); // opposing faction
			choice.Consider(firstGuard,eastGuard,west,(std::numeric_limits<float>::infinity)(),upper);
			CHECK(choice.actor==IsekaiCastleBattle::kRosterSize);
			choice.Consider(firstGuard+1u,eastGuard,west,eastCost,upper);
			CHECK(choice.actor==firstGuard+1u && choice.lane==west && std::isfinite(choice.metres));
			choice.Consider(firstGuard+2u,eastGuard,west,eastCost+4.f,upper);
			CHECK(choice.actor==firstGuard+1u);
		});
		auto crossing=Crossing{Duty::ReliefUp,false};
		const auto foot=Foot(west),deck=End(west,true);
		CHECK(Advance(west,crossing,foot,true,Surface::Court,false).state==State::Walk && crossing.committed);
		CHECK(!RetainApproach({Duty::ReliefUp,false},Duty::None,false));
		CHECK(RetainApproach(crossing,Duty::None,false));
		CHECK(Advance(west,crossing,deck,true,Surface::Deck,false).state==State::Clear);
		CHECK(breached.Next(deck,hostile)); // continue on the authored deck, not the stair or the ground
		CHECK(!breached.Next(deck,gap));
	}
	{
		// The only free attacker starts in the east but is seeking a real
		// western wall defender. Both routes must be priced end to end.
		const Point w=End(0,true),e=End(1,true);
		const auto start=City::FloorPoint(9.f,21.f);
		CHECK(Wing(start)==1u);
		const auto& breached=IsekaiMistbankRampart::Course(true);
		const auto opposite=ClosingDeckCost(breached,1,w);
		const auto local=ClosingDeckCost(breached,0,w);
		CHECK(local && *local==0.f);
		CHECK(opposite && *opposite>std::fabs(w.x-e.x)); // cannot take the short line across the gap
		router->WithApproachCosts({Foot(0),Foot(1)},[&](auto readCost) {
			const auto lower=readCost(start);
			CHECK(std::isfinite(lower[0]) && std::isfinite(lower[1]));
			CHECK(ClosingAscentCost(lower[0],local)<ClosingAscentCost(lower[1],opposite));
			CHECK(!std::isfinite(ClosingAscentCost(lower[0],std::nullopt)));
			CHECK(!std::isfinite(ClosingAscentCost(readCost({211.f,0.f,211.f})[0],local))); // off the city route
		});
		const Point gap{(kBreachBay.lower.x+kBreachBay.upper.x)*.5f,kWallWalkY,kFrontZ};
		CHECK(!ClosingDeckCost(breached,0,gap) && !ClosingDeckCost(breached,1,gap));
		CHECK(!ClosingDeckCost(breached,0,Foot(0)) && !ClosingDeckCost(breached,kCount,w));
		CHECK(ClosingDeckCost(breached,0,Pickup(kAccess[0])));
		CHECK(ClosingDeckCost(breached,0,kBatteryService));
		CHECK(!RetainApproach({Duty::AssaultUp,false},Duty::None,false));
		CHECK(RetainApproach({Duty::AssaultUp,true},Duty::None,true));
	}
	for (std::size_t lane=0;lane<kCount;++lane) {
		const auto foot=Foot(lane),deck=End(lane,true);
		CHECK(Identify(lane,foot,kTerrainOwner,"terrain",foot.y)==Surface::Court && City::OnFloor(foot));
		CHECK(DescribeSupport(city,lane,deck)==Surface::Deck && IsekaiMistbankRampart::OnDeck(deck));
		CHECK(IsekaiCastleBattle::ReadFrontPresence(deck,true,false,true,nullptr,true).place==FrontPlace::Wall);
		CHECK(IsekaiCastleBattle::ReadFrontPresence(foot,true,false,true,nullptr,true).place==FrontPlace::Court);
		CHECK(router->Next(City::FloorPoint(9.f,21.f),foot));
		const Point wallStart{lane ? 19.f : -19.f,kWallWalkY,kFrontZ};
		CHECK(IsekaiMistbankRampart::Course(true).Next(wallStart,deck));
		CHECK(Wing(wallStart)==lane);
		CHECK(DescribeSupport(city,1-lane,deck)==Surface::None);
		CHECK(Identify(lane,deck,11,"Cloudbreak.Curtain.1.Deck",deck.y)==Surface::None);
		CHECK(Identify(lane,deck,0,"SiegeTest.Curtain.1.Walk",deck.y)==Surface::None);
		std::vector<Point> treads;
		ForEachTread(kAccess[lane],[&](unsigned i,Bounds b) {
			const auto p=Point{kAccess[lane].stairX,b.upper.y,(b.lower.z+b.upper.z)*.5f};
			treads.push_back(p);
			CHECK(IsekaiCastleBattle::ReadFrontPresence(p,true,false,true,nullptr,true).place==FrontPlace::Transit);
			CHECK(Identify(lane,p,kTerrainOwner,"terrain",p.y)==Surface::None);
			const auto bad=std::string(kAccess[lane].id)+".Stair.Tread."+std::to_string(i+1);
			CHECK(Identify(lane,p,11,bad,p.y)==Surface::None);
			const auto w=ToWorld(p);
			CHECK(DefensiveTarget(w.x,w.y,w.z) && !DefensiveTarget(w.x,w.y+4.f,w.z));
		});
		CHECK(treads.size()>=24);
		for (auto d:{Duty::AssaultDown,Duty::AssaultUp,Duty::ReliefUp,Duty::RetreatDown}) Cross(city,lane,d,treads);
		CheckArcherRecovery(city,lane,treads);
		CHECK(Recover(lane,treads.front()).duty==Duty::RecoverDown && Recover(lane,treads.back()).duty==Duty::RecoverUp);
	}
	std::printf("Mistbank stair transit: %u native descriptor and state contracts passed (no runtime)\n",checks);
}
