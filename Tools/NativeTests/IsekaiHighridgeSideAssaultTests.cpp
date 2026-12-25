#include "../../IsekaiHighridgeSideAssault.h"
#include "../../IsekaiSiegeHighridgeWardRoute.h"

#include <cstdio>
#include <cstdlib>
#include <memory>

static unsigned checks=0;
#define CHECK(expr) do { ++checks; if (!(expr)) { std::fprintf(stderr,"%d: %s\n",__LINE__,#expr); std::exit(1); } } while(false)

int main() {
	using namespace IsekaiCastleMap;
	using namespace IsekaiHighridgeSideAssault;
	using namespace IsekaiHighridgeSideStairs;
	// Three usable floor units: two independent legal climbs still leave
	// one floor fighter. A claim counts before anyone touches the step.
	CourtCoverage fronts{true,3,0};
	for (std::size_t i=0;i<kCount;++i) {
		CHECK(fronts.ClaimApproach());
		CHECK(fronts.LastSpare()==(i==1));
		++fronts.assignedToAscent;
	}
	CHECK(fronts.Remaining()==1 && fronts.KeepApproach() && !fronts.ClaimApproach());
	fronts.ground=2; // deterministic casualty before both climbs commit
	CHECK(!fronts.KeepApproach() && !fronts.ClaimApproach());
	CHECK(KeepTraffic(Traffic::AttackUp,Traffic::AttackUp,true,true));
	CHECK(!KeepTraffic(Traffic::AttackUp,Traffic::AttackUp,false,fronts.KeepApproach()));
	fronts.Release();
	CHECK(fronts.Remaining()==1 && fronts.KeepApproach() && !fronts.ClaimApproach());
	fronts.Release();
	CHECK(fronts.ClaimApproach());
	fronts.Release(); // late release cannot underflow the allowance
	CHECK(fronts.Remaining()==2);
	const CourtCoverage lone{true,1,0},wallOnly{false,1,0};
	CHECK(!lone.ClaimApproach() && wallOnly.ClaimApproach());
	CHECK(CanBorrowCourtAttacker(true,false,true));
	CHECK(!CanBorrowCourtAttacker(true,true,true)); // ward pursuit owns that actor
	CHECK(!CanBorrowCourtAttacker(true,false,false)); // committed attack/action owns it
	CHECK(!CanBorrowCourtAttacker(false,false,true)); // not a settled eligible floor actor
	CHECK(!KeepTraffic(Traffic::AttackUp,Traffic::None,false,true));
	CHECK(KeepTraffic(Traffic::AttackUp,Traffic::None,true,true));

	for (const bool broken:{false,true}) {
		const auto& walls=IsekaiHighridgePerimeter::For(broken);
		std::array<Traffic,kCount> requests{};
		for (std::size_t i=0;i<kCount;++i) {
			const auto target=Deck(i);
			const auto goal=TargetMouth(walls,target,true);
			CHECK(goal==i);
			requests[i]=RequestTraffic(false,goal==i,false);
		}
		CHECK(requests[0]==Traffic::AttackUp && requests[1]==Traffic::AttackUp);
		const Point front{StairAxisX(2),kWallWalkY,kFrontZ};
		CHECK(!TargetMouth(walls,front,true)); // leave the target on the ordinary front system
		CHECK(TargetMouth(walls,front,false)); // do not change the wall-only sweep
		const auto lower=Foot(0);
		CHECK(!TargetMouth(walls,lower,true)); // a floor opponent cannot pull soldiers upstairs
	}
	for (const bool broken:{false,true}) {
		const auto& walls=IsekaiHighridgePerimeter::For(broken);
		for (std::size_t preferred=0;preferred<kCount;++preferred) {
			const Point rear{preferred==0 ? -6.f : 6.f,kWallWalkY,73.f};
			SideRejections unavailable{};
			const auto usual=PlanDeckAccess(walls,rear,unavailable);
			CHECK(usual && usual->lane==preferred);
			// A real failed deck handoff rejects just this flight. The other
			// flight still beats both front routes from this part of the rear.
			Climb order{false,false};
			const auto denial=Advance(preferred,order,Deck(preferred),true,Surface::Foot);
			CHECK(denial.state==State::Lost && !order.committed);
			unavailable[preferred]=true;
			const auto alternate=PlanDeckAccess(walls,rear,unavailable);
			const auto front=PlanFrontDeckAccess(walls,rear);
			CHECK(alternate && alternate->lane==1u-preferred && alternate->deckMeters>usual->deckMeters);
			CHECK(front && front->lane==preferred+1u && front->deckMeters>alternate->deckMeters);
			unavailable[1u-preferred]=true;
			CHECK(!PlanDeckAccess(walls,rear,unavailable));
			CHECK(FrontStairForWithdrawal(walls,rear,broken)==front->lane);
			const auto lead=walls.ToFrontStair(rear,front->lane);
			CHECK(lead && (preferred==0 ? lead->x<rear.x : lead->x>rear.x));
			if (broken && preferred==0) CHECK(StairForDeckX(rear.x,true)!=front->lane);
			CHECK(KeepTraffic(Traffic::DefendDown,Traffic::None,true,true));
			CHECK(!CanEnterLane(false,true) && CanEnterLane(true,true)); // occupation isn't failure
			const auto fresh=PlanDeckAccess(walls,rear,{});
			CHECK(fresh && fresh->lane==preferred); // a new withdrawal starts fresh
		}
		const Point lowerWest{-56.f,kWallWalkY,20.f};
		const auto lowerRoute=PlanDeckAccess(walls,lowerWest);
		CHECK(lowerRoute && lowerRoute->lane==0);
		CHECK(!PlanDeckAccess(walls,lowerWest,{true,false})); // from here the front is the better alternative
		CHECK(FrontStairForWithdrawal(walls,lowerWest,broken)==1);
		for (const unsigned lane:{1u,2u}) {
			const Point shelf{StairAxisX(lane),kWallWalkY,kStairDeckMouthZ};
			CHECK(!walls.Locate(shelf) && FrontStairForWithdrawal(walls,shelf,broken)==lane);
			auto order=DirectedCourtStair(lane,false);
			CHECK(StepCourtStair(order,shelf,broken) && order.lane==lane);
		}
		CHECK(!FrontStairForWithdrawal(walls,Foot(1),broken));
		CHECK(!FrontStairForWithdrawal(walls,{0,kWallWalkY+2.f,73.f},broken));
		if (broken) {
			CHECK(!FrontStairForWithdrawal(walls,{kBreachX,kWallWalkY,kFrontZ},true));
			CHECK(FrontStairForWithdrawal(walls,{kBreachBay.lower.x-.40f,kWallWalkY,kFrontZ},true)==1);
			CHECK(FrontStairForWithdrawal(walls,{kBreachBay.upper.x+.40f,kWallWalkY,kFrontZ},true)==2);
		}
	}
	auto floor=std::make_unique<IsekaiSiegeHighridgeWard::Navigation>();
	CHECK(CloseHeldSideTread(1,1,1,true,false));
	CHECK(CloseHeldSideTread(2,2,2,true,false));
	CHECK(!CloseHeldSideTread(0,0,0,true,false));
	CHECK(!CloseHeldSideTread(2,1,1,true,false)); // still fighting on another front
	CHECK(!CloseHeldSideTread(2,2,1,true,false)); // other survivor airborne, not on verified stairs
	CHECK(!CloseHeldSideTread(1,1,1,false,false)); // hostile is on the other flight
	CHECK(!CloseHeldSideTread(1,1,1,true,true));  // another attacker is already engaging
	CHECK(CanEnterLane(false,true,true) && !CanEnterLane(false,true,false));
	for (std::size_t lane=0;lane<kCount;++lane) {
		using IsekaiSiegeCastleDetail::kStairDeckJoint;
		const auto& stair=IsekaiSiegeCastleDetail::kStairs[lane];
		TreadSpan lower{},upper{},empty{};
		lower.Observe(stair.xInward+.90f,60);
		upper.Observe(kStairDeckJoint-.90f,61);
		CHECK(SideTreadContactCost(lane,true,2.f,lower)<SideTreadContactCost(lane,false,2.f,lower));
		CHECK(SideTreadContactCost(lane,false,2.f,upper)<SideTreadContactCost(lane,true,2.f,upper));
		CHECK(!std::isfinite(SideTreadContactCost(lane,true,2.f,empty)));
		CHECK(!std::isfinite(SideTreadContactCost(lane,false,-1.f,lower)));
		for (bool ascend:{false,true}) {
			const auto mouth=ascend ? Foot(lane) : Deck(lane);
			const auto support=ascend ? Surface::Foot : Surface::Deck;
			Climb order{ascend,false};
			CHECK(Advance(lane,order,mouth,true,Surface::None).state==State::Lost && !order.committed);
			CHECK(Advance(lane,order,mouth,true,support).state==State::Walk && order.committed);
			CHECK(CanEnterLane(order.committed,true,false)); // own body now occupies the registered flight
			CHECK(Advance(lane,order,mouth,false,support).state==State::AwaitSupport && order.committed);
		}
	}
	floor->WithFloorCosts({Foot(0),Foot(1)},[&](auto cost) {
		for (std::size_t i=0;i<kCount;++i) {
			const auto foot=Foot(i);
			Point flank{foot.x-IsekaiSiegeCastleDetail::kStairs[i].side*3.f,0.f,foot.z};
			flank.y=IsekaiHighridgeCourtyard::SupportHeight(flank);
			const auto approaches=cost(flank);
			CHECK(!InsideCourtGuardLine(flank) && std::isfinite(approaches[i]) && approaches[i]<approaches[1-i]);
			CHECK(RankLastSpare(approaches[i],approaches[1-i])==approaches[i]);
			CHECK(!std::isfinite(RankLastSpare(approaches[1-i],approaches[i])));
			CHECK(!std::isfinite(cost({flank.x,kWallWalkY,flank.z})[i]));
		}
	});
	std::printf("Highridge split ward assault and withdrawal: %u authored rule and route checks (no runtime).\n",checks);
}
