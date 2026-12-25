#include "../../IsekaiCastleAssaultFlow.h"
#include "../../IsekaiCastleCourtDefense.h"
#include "../../IsekaiCastleFrontContact.h"
#include "../../IsekaiCastleGroundAssaultApproach.h"
#include "../../IsekaiCastleLadderApronRoute.h"
#include "../../IsekaiCastleRoomArchitecture.h"

#include <cstdio>
#include <cmath>

namespace {
using namespace IsekaiCastleBattle;
using namespace IsekaiCastleMap;
unsigned checks=0;
#define CHECK(x) do { ++checks; if(!(x)) { std::printf("Assault flow failure line %d: %s\n",__LINE__,#x); return false; } } while(false)

bool AvoidClosedOrdersAndPreserveNormalPush() {
	const auto roster=BuildRoster(Side::Attackers);
	const auto center=roster[1], west=roster[48], east=roster[96];
	const AssaultRoutes starts{{{true,true},false,false},{},true,false};
	CHECK(AssignOutsideEntry(center,starts)==Approach::Gate);
	CHECK(AssignOutsideEntry(west,starts)==Approach::WestLadder);
	CHECK(AssignOutsideEntry(east,starts)==Approach::EastLadder);
	CHECK(!AssignOutsideEntry(roster[0],starts)); // actual player owns input
	const AssaultRoutes noRam{{{true,true},false,false},{{false,true},false,false},false,false};
	CHECK(AssignOutsideEntry(center,noRam)==Approach::EastLadder);
	CHECK(AssignOutsideEntry(west,noRam)==Approach::WestLadder);
	const AssaultRoutes noWest{{{false,true},false,false},{{true,true},false,false},false,false};
	CHECK(AssignOutsideEntry(west,noWest)==Approach::EastLadder); // stale open bit cannot resurrect gear
	const AssaultRoutes noGear{{{false,false},true,true},{{true,true},false,false},false,true};
	CHECK(!AssignOutsideEntry(center,noGear));
	CHECK(!AssignOutsideEntry(roster[36],noGear)); // bow ordered only in late verified case
	const AssaultRoutes lastBreach{{},{{false,false},false,true},false,true};
	CHECK(AssignOutsideEntry(east,lastBreach)==Approach::Rubble);
	CHECK(AssignOutsideEntry(roster[36],lastBreach)==Approach::Rubble);
	CHECK(AssignOutsideEntry(roster[46],lastBreach)==Approach::Rubble);
	CHECK(!AssignOutsideEntry(roster[145],lastBreach));
	CHECK(EntryFactsKey(starts)!=EntryFactsKey(noRam) && EntryFactsKey(noRam)!=EntryFactsKey(noWest));
	for (unsigned mask=0;mask<256;++mask) {
		const AssaultRoutes facts{
			{{bool(mask&1u),bool(mask&2u)},bool(mask&8u),bool(mask&16u)},
			{{bool(mask&4u),bool(mask&128u)},bool(mask&16u),bool(mask&32u)},bool(mask&64u),bool(mask&8u)};
		for (const auto& slot:roster) if (const auto route=AssignOutsideEntry(slot,facts)) {
			CHECK(slot.side==Side::Attackers && !slot.player);
			switch(*route) {
			case Approach::WestLadder: CHECK(facts.planned.ladderGear[0]); break;
			case Approach::EastLadder: CHECK(facts.planned.ladderGear[1]); break;
			case Approach::Gate: CHECK(facts.verified.gateOpen || facts.ramCanKeepGateOrder); break;
			case Approach::Rubble: CHECK(facts.verified.rubbleOpen); break;
			}
			if (slot.role!=Role::Assault) {
				CHECK(facts.supportDispatched);
				if (*route==Approach::WestLadder) CHECK(facts.verified.ladderGear[0]);
				if (*route==Approach::EastLadder) CHECK(facts.verified.ladderGear[1]);
			}
		}
	}
	return true;
}

bool OpenGroundRoutesRelieveStagedLaddersWithoutReversals() {
	const auto roster=BuildRoster(Side::Attackers);
	const auto center=roster[1],west=roster[48],westAlternate=roster[49],east=roster[96];
	CHECK(center.role==Role::Assault && west.role==Role::Assault && east.role==Role::Assault);
	AssaultRoutes routes{{{true,true},true,false},{{false,false},true,false}};
	CHECK(AssignOutsideEntry(east,routes)==Approach::Gate);
	CHECK(AssignOutsideEntry(west,routes)==Approach::Gate);
	CHECK(AssignOutsideEntry(center,routes)==Approach::Gate);
	routes.verified.ladderGear[1]=true;
	CHECK(AssignOutsideEntry(east,routes)==Approach::EastLadder); // fresh order; its own wing is open now
	CHECK(AssignOutsideEntry(east,routes,Approach::Gate)==Approach::Gate);
	CHECK(!AssignOutsideEntry(roster[0],routes,Approach::Gate));
	CHECK(!AssignOutsideEntry(roster[145],routes,Approach::Gate));
	CHECK(!AssignOutsideEntry(roster[37],routes,Approach::Gate)); // stale order cannot dispatch a bow

	routes.verified.gateOpen=false;
	routes.verified.rubbleOpen=true;
	CHECK(AssignOutsideEntry(west,routes,Approach::Gate)==Approach::Rubble); // lost route releases the order
	CHECK(AssignOutsideEntry(east,routes,Approach::Gate)==Approach::EastLadder);
	routes.verified.ladderGear[0]=true;
	CHECK(AssignOutsideEntry(west,routes)==Approach::Rubble);
	CHECK(AssignOutsideEntry(westAlternate,routes)==Approach::WestLadder);
	CHECK(AssignOutsideEntry(westAlternate,routes,Approach::Rubble)==Approach::Rubble);
	CHECK(!IsOpenGroundEntry(Approach::EastLadder,routes.verified));

	routes.verified.rubbleOpen=false;
	const auto before=EntryFactsKey(routes);
	CHECK(AssignOutsideEntry(center,routes)==Approach::EastLadder);
	routes.gateOpeningPending=true;
	CHECK(EntryFactsKey(routes)!=before);
	CHECK(AssignOutsideEntry(center,routes)==Approach::Gate); // same grounded marshal, no path clearance
	CHECK(!IsOpenGroundEntry(Approach::Gate,routes.verified));
	routes.gateOpeningPending=false; // native check failed: leave the sealed gate
	CHECK(AssignOutsideEntry(center,routes,Approach::Gate)==Approach::EastLadder);

	for (unsigned mask=1;mask<4;++mask) for (unsigned ladders=0;ladders<4;++ladders) {
		AssaultRoutes use{{{true,true},bool(mask&1u),bool(mask&2u)},
			{{bool(ladders&1u),bool(ladders&2u)},bool(mask&1u),bool(mask&2u)}};
		for (const auto& slot:roster) {
			const auto order=AssignOutsideEntry(slot,use);
			if (slot.side!=Side::Attackers || slot.player || slot.role!=Role::Assault) { CHECK(!order); continue; }
			CHECK(order);
			if (!IsOpenGroundEntry(*order,use.verified))
				CHECK((*order==Approach::WestLadder && use.verified.ladderGear[0]) ||
					(*order==Approach::EastLadder && use.verified.ladderGear[1]));
		}
	}
	return true;
}

bool StalledLaddersUseOnlyAnEarnedAlternative() {
	const auto roster=BuildRoster(Side::Attackers);
	const auto gate=roster[1], west=roster[48], east=roster[96];
	for (unsigned wing=0;wing<2;++wing) {
		LadderWorkStall timer;
		const auto home=static_cast<Approach>(wing), other=static_cast<Approach>(1u-wing);
		const auto actor=wing==0 ? west : east;
		AssaultRoutes routes{{{true,true},false,false},{},true};
		routes.verified.ladderGear[1u-wing]=true;
		const auto liveKey=EntryFactsKey(routes);
		CHECK(AssignOutsideEntry(actor,routes)==home); // healthy staging stays on its flank
		for (int i=0;i<60;++i) CHECK(!timer.Observe(1.f/60.f,true,false));
		CHECK(!timer.Observe(1.f/60.f,false,false)); // brief recovery clears the elapsed hold
		for (int i=0;i<74;++i) CHECK(!timer.Observe(1.f/60.f,true,false));
		CHECK(timer.Observe(1.f/30.f,true,false));
		routes.stalledLadders[wing]=true;
		CHECK(EntryFactsKey(routes)!=liveKey);
		CHECK(StalledLadderDiversion(actor,routes)==other && AssignOutsideEntry(actor,routes)==other);
		CHECK(AssignOutsideEntry(gate,routes)==Approach::Gate); // active centre plan stays put
		CHECK(!StalledLadderDiversion(roster[0],routes));
		CHECK(!StalledLadderDiversion(roster[145],routes));
		auto crew=actor; crew.role=Role::EngineCrew;
		CHECK(!StalledLadderDiversion(crew,routes) && !AssignOutsideEntry(crew,routes,{},other));
		auto archer=actor; archer.role=Role::Archer;
		CHECK(!StalledLadderDiversion(archer,routes) && !AssignOutsideEntry(archer,routes,{},other));

		routes.verified.ladderGear[1u-wing]=false;
		CHECK(!StalledLadderDiversion(actor,routes) && AssignOutsideEntry(actor,routes,{},other)==home);
		routes.verified.ladderGear[1u-wing]=true;
		routes.planned.ladderGear[1u-wing]=false;
		CHECK(!StalledLadderDiversion(actor,routes) && AssignOutsideEntry(actor,routes,{},other)==home);
		routes.planned.ladderGear[1u-wing]=true;

		CHECK(!timer.Observe(1.f/60.f,true,true)); // an occupied route remains open, not stalled machinery
		routes.verified.ladderGear[wing]=true;
		CHECK(!StalledLadderDiversion(actor,routes)); // ignore stale hold on an actually open ladder
		routes.stalledLadders[wing]=false;
		CHECK(AssignOutsideEntry(actor,routes)==home);
		CHECK(AssignOutsideEntry(actor,routes,{},other)==other); // already diverted: no reverse march
		routes.verified.ladderGear[1u-wing]=false;
		CHECK(AssignOutsideEntry(actor,routes,{},other)==home);
		routes.verified.ladderGear[1u-wing]=true;
		routes.verified.ladderGear[wing]=false;
		routes.verified.gateOpen=true;
		CHECK(AssignOutsideEntry(actor,routes,{},other)==Approach::Gate); // native ground priority returns
		CHECK(AssignOutsideEntry(actor,routes,Approach::Gate,other)==Approach::Gate);
		CHECK(!timer.Observe(std::numeric_limits<float>::quiet_NaN(),true,false));
	}
	return true;
}

bool CompletedWorkSendsOnlyItsEngineersThroughEarnedRoutes() {
	const auto roster=BuildRoster(Side::Attackers);
	const auto member=[&](Side side,Zone zone,Role role) {
		for (const auto& slot:roster)
			if (!slot.player && slot.side==side && slot.zone==zone && slot.role==role) return slot;
		return Slot{};
	};
	const auto gate=member(Side::Attackers,Zone::Gate,Role::EngineCrew);
	const auto west=member(Side::Attackers,Zone::West,Role::EngineCrew);
	const auto east=member(Side::Attackers,Zone::East,Role::EngineCrew);
	const auto defender=member(Side::Defenders,Zone::Gate,Role::EngineCrew);
	const auto bow=member(Side::Attackers,Zone::Gate,Role::Archer);
	CHECK(gate.role==Role::EngineCrew && west.role==Role::EngineCrew && east.role==Role::EngineCrew &&
		defender.role==Role::EngineCrew && bow.role==Role::Archer);
	AssaultRoutes routes{{{true,true},true,false},{{false,false},true,false}};
	const unsigned freshKey=EntryFactsKey(routes);
	CHECK(!AssignOutsideEntry(gate,routes));
	CHECK(!AssignOutsideEntry(west,routes));
	routes.engineering.ram=false; // Broken door or lost ram: the Arc still has work.
	const unsigned onlyArc=EntryFactsKey(routes);
	CHECK(onlyArc!=freshKey && !AssignOutsideEntry(gate,routes));
	routes.engineering.arc=false;
	CHECK(EntryFactsKey(routes)!=onlyArc);
	CHECK(AssignOutsideEntry(gate,routes)==Approach::Gate);
	CHECK(!AssignOutsideEntry(west,routes) && !AssignOutsideEntry(east,routes));
	routes.verified.gateOpen=false; // A plan, stowed ladder or a closed gate is no passage.
	CHECK(!AssignOutsideEntry(gate,routes));
	routes.verified.ladderGear[1]=true;
	CHECK(AssignOutsideEntry(gate,routes)==Approach::EastLadder);
	CHECK(!AssignOutsideEntry(east,routes)); // Pending work/relief never inferred from the route bits.
	routes.engineering.ladders[1]=false;
	CHECK(AssignOutsideEntry(east,routes)==Approach::EastLadder); // Verified docking finishes the work.
	routes.planned.ladderGear[1]=false;
	CHECK(!AssignOutsideEntry(east,routes)); // Retired/destroyed link cannot be used even if publish bit was stale.
	routes.planned.ladderGear[0]=false;
	routes.engineering.ladders[0]=false;
	routes.verified.rubbleOpen=true;
	CHECK(AssignOutsideEntry(west,routes)==Approach::Rubble);
	CHECK(AssignOutsideEntry(east,routes)==Approach::Rubble);
	CHECK(!AssignOutsideEntry(defender,routes) && !AssignOutsideEntry(bow,routes));
	auto human=gate; human.player=true;
	CHECK(!AssignOutsideEntry(human,routes));
	routes.supportDispatched=true;
	CHECK(AssignOutsideEntry(bow,routes)==Approach::Rubble && !AssignOutsideEntry(defender,routes));

	std::array<bool,4096> keys{};
	for (unsigned mask=0;mask<16;++mask) {
		const AssaultRoutes facts{{{},true,false},{{},true,false},false,false,
			{bool(mask&1u),bool(mask&2u),{bool(mask&4u),bool(mask&8u)}}};
		const auto key=EntryFactsKey(facts);
		CHECK(key<keys.size() && !keys[key]); keys[key]=true;
		CHECK((AssignOutsideEntry(gate,facts)==Approach::Gate)==((mask&3u)==0));
		CHECK((AssignOutsideEntry(west,facts)==Approach::Gate)==((mask&4u)==0));
		CHECK((AssignOutsideEntry(east,facts)==Approach::Gate)==((mask&8u)==0));
	}
	return true;
}

bool SolidRoomWallDoesNotReleaseDefensivePost() {
	using namespace IsekaiCastleRoomArchitecture;
	const auto store=Describe(1);
	const auto clear=[&](Point self,Point enemy) {
		const float contactY=self.y+1.05f;
		for (std::size_t i=0;i<store.count;++i) {
			const auto& part=store.parts[i];
			const auto box=At(store.anchor,part.bounds);
			if (part.solid && contactY>=box.lower.y && contactY<=box.upper.y && GatePathHits(self,enemy,box,0.f))
				return false;
		}
		return true;
	};
	for (const auto z:{6.f,9.f}) {
		const Point guard{18.f,kCourtY,z},intruder{20.f,kCourtY,z};
		for (const bool reversed:{false,true}) {
			const auto from=reversed ? intruder : guard, to=reversed ? guard : intruder;
			CHECK(CourtGuardContact(from,to)); // the old proximity-only handoff was true along both lines
			FrontContact contact;
			const auto score=[](std::size_t) { return 4.f; };
			contact.Refresh(4,5,score,[&](std::size_t) { return clear(from,to); });
			CHECK(contact.Current(score)==(z==9.f ? 4u : FrontContact::None));
		}
	}
	return true;
}

bool FrontContactsStayBoundedAndDoNotStarve() {
	FrontContact contact;
	using State=FrontContact;
	const float excluded=(std::numeric_limits<float>::infinity)();
	std::array<float,6> scores{1.f,4.f,9.f,16.f,-1.f,excluded};
	const auto score=[&](std::size_t i) { return scores[i]; };
	unsigned rays=0;
	const auto allBlocked=[&](std::size_t) { ++rays; return false; };
	const auto fartherVisible=[&](std::size_t i) { ++rays; return i==3; };
	contact.Refresh(0,scores.size(),score,allBlocked); // no world or no clear contact
	CHECK(rays==1 && contact.Current(score)==State::None);
	for (unsigned poll=0;poll<scores.size() && contact.Current(score)==State::None;++poll) {
		rays=0;
		contact.Refresh(0,scores.size(),score,fartherVisible);
		CHECK(rays<=2);
	}
	CHECK(contact.Current(score)==3); // the permanently occluded nearest target did not starve it
	rays=0;
	contact.Refresh(0,scores.size(),score,fartherVisible);
	CHECK(rays==1 && contact.Current(score)==3);
	scores[3]=excluded; // wounded out, dead, moved out of band or gone: never reuse the last sample
	CHECK(contact.Current(score)==State::None);
	scores[3]=16.f;
	rays=0;
	contact.Refresh(0,scores.size(),score,allBlocked);
	CHECK(rays<=3 && contact.Current(score)==State::None);
	rays=0;
	contact.Refresh(4,5,score,fartherVisible);
	CHECK(rays==0 && contact.Current(score)==State::None);
	contact.Refresh(0,scores.size(),score,[](std::size_t i) { return i==0; });
	CHECK(contact.Current(score)==0);
	contact={}; // new round
	CHECK(contact.Current(score)==State::None);
	return true;
}

bool AllCompaniesHaveSeparateSupportedQueues() {
	const auto roster=BuildRoster(Side::Defenders);
	for (unsigned wing=0;wing<2;++wing) {
		std::array<bool,kAttackerCount> ranks{};
		const auto local=wing ? Zone::East : Zone::West;
		for (std::size_t i=0;i<kAttackerCount;++i) {
			const auto rank=LadderQueueRank(roster[i],wing);
			CHECK(rank<ranks.size() && !ranks[rank]);
			CHECK(rank/48u==(roster[i].zone==local ? 0u : roster[i].zone==Zone::Gate ? 1u : 2u));
			ranks[rank]=true;
			const auto& route=kClimbingRoutes[wing];
			for (const bool open:{true,false}) {
				const auto target=LadderQueueTarget(LadderQueueAnchor(route,open),rank,0.f,open);
				CHECK(InField(target.x,target.z) && std::isfinite(SampleTerrainTriangle(target.x,target.z)));
				CHECK(target.z<route.foot.z-4.f);
				if (!open) CHECK(std::fabs(target.x-route.foot.x)>kLadderCrewX+.90f);
				if (rank%6u) {
					const auto adjacent=LadderQueueTarget(LadderQueueAnchor(route,open),rank-1,0.f,open);
					CHECK(std::fabs(target.x-adjacent.x)>1.2f);
				}
			}
		}
	}
	return true;
}

bool NativeBreachLanesAndDetoursAreConsistent() {
	constexpr float pad=.34f+.035f;
	for (unsigned i=0;i<kVerifiedBreachLanes.size();++i) {
		CHECK(BreachLaneX(i)==kBreachX+kVerifiedBreachLanes[i]);
		CHECK(std::fabs(kVerifiedBreachLanes[i])+pad<kBreachWidth*.5f);
		if (i) CHECK(BreachLaneX(i)-BreachLaneX(i-1)>2.f*pad);
	}
	const auto roster=BuildRoster(Side::Defenders);
	const auto verify=[&](unsigned rank,Point p,std::array<CarriageOnApproach,2> carts) {
		for (unsigned step=0;step<20;++step) {
			const auto goal=BreachTarget(rank,p,pad);
			const auto next=BypassCarriages(p,goal,carts,pad);
			if (std::fabs(p.x-BreachLaneX(rank))<.18f && p.z>=kBreachInsideExitZ-.18f) return true;
			if (next.x==p.x && next.z==p.z) return false;
			if (!InField(next.x,next.z)) return false;
			if (GatePathHits(p,next,kGateArc.Footprint(),pad) || GatePathHits(p,next,kGateRam.Footprint(),pad)) return false;
			for (const auto& wall:kCurtainSolids) {
				if (wall.lower.y > p.y+1.80f) continue; // high deck above this actor
				if (GatePathHits(p,next,wall,pad)) return false;
			}
			for (const auto& cart:carts) if (cart.blocking) {
				const auto feet=cart.feet;
				const Bounds w{{feet.x-kLadderCarryHalfX,kCourtY,feet.z+kLadderCarryCenterZ-kLadderCarryHalfZ},
					{feet.x+kLadderCarryHalfX,kCourtY+kLadderCarryHalfY*2,feet.z+kLadderCarryCenterZ+kLadderCarryHalfZ}};
				if (GatePathHits(p,next,w,pad)) return false;
			}
			p=next;
		}
		return false;
	};
	for (std::size_t i=0;i<kAttackerCount;++i) CHECK(verify(static_cast<unsigned>(i),SpawnFeet(roster[i]),{}));
	CHECK(verify(2,{.8f,kCourtY,-6.5f},{})); // already in front of the live ram, not allowed to cut its flank
	CHECK(verify(1,{22.f,kCourtY,-21.f},{{{},{{19.f,kCourtY,-17.f},true}}}));
	CHECK(verify(2,{-23.f,kCourtY,-21.f},{{{{-19.f,kCourtY,-17.f},true},{}}}));
	return true;
}

bool LadderMarchReservationKeepsApproachOutOfMovingNose() {
	constexpr float pad=LadderApronRoute::Clearance;
	for (std::size_t wing=0;wing<kClimbingRoutes.size();++wing) {
		const auto& route=kClimbingRoutes[wing];
		const float axis=route.foot.x;
		const Point cart{axis,kCourtY,-29.587f};
		const auto hull=GateApproachWork{cart,{0,kLadderCarryHalfY,kLadderCarryCenterZ},
			{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ}}.Footprint();
		const auto old=KeepLadderCrewLanes(hull,cart);
		const auto reserve=ReserveLadderMarchLane(hull,cart,route.foot);
		CHECK(reserve.lower.z==hull.lower.z && reserve.upper.z>old.upper.z);
		const Point atNearNose{axis+.368f,kCourtY,-28.921f};
		const Point obsoleteCorner{axis-2.955f,kCourtY,-28.547f};
		CHECK(!GatePathHits(atNearNose,obsoleteCorner,old,pad));
		CHECK(GatePathHits(atNearNose,obsoleteCorner,reserve,pad));
		LadderApronRoute foot(LadderApronRoute::Obstacles{{reserve}});
		const auto detour=foot.Next(atNearNose,obsoleteCorner);
		CHECK(detour && detour->x>axis && detour->z==atNearNose.z);
		// A closed-ladder queue's assigned rows remain independently reachable
		// on both sides; the first leg from the opposite side stays out of
		// the strip, rather than stepping around the live vehicle's nose.
		for (unsigned rank=0;rank<36u;++rank) {
			const auto queue=LadderQueueTarget(LadderQueueAnchor(route,false),rank,0.f,false);
			const auto sign=queue.x<axis ? -1.f : 1.f;
			const Point peer{axis-sign*4.f,kCourtY,-26.f};
			CHECK(!GatePathHits(queue,queue,reserve,pad));
			const auto first=foot.Next(peer,queue);
			CHECK(first && !GatePathHits(peer,*first,reserve,pad));
			CHECK(first->z<reserve.lower.z || (first->x-axis)*sign<0.f);
		}
	}
	return true;
}

bool GroundDivertsAroundPublishedWorks() {
	constexpr float pad=LadderApronRoute::Clearance;
	const auto point=[](float x,float z){ return Point{x,SampleTerrainTriangle(x,z),z}; };
	const auto originalBrace=GateApproachWork{kClimbingRoutes[0].foot,{-1.42f,.58f,-.12f},{.17f,.58f,.51f}}.Footprint();
	const auto east=point(kClimbingRoutes[1].foot.x,-17.f);
	const auto carried=KeepLadderCrewLanes(GateApproachWork{east,{0,kLadderCarryHalfY,kLadderCarryCenterZ},
		{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ}}.Footprint(),east);
	const LadderApronRoute::Obstacles boxes{{originalBrace,carried,kGateArc.Footprint(),kGateRam.Footprint()}};
	const auto roster=BuildRoster(Side::Defenders);
	const auto west=roster[48];
	const auto stuck=point(-24.f,kGateMergeZ);
	const auto old=BypassCarriages(stuck,GateTarget(west.formationIndex,stuck,true,pad),{{{}, {east,true}}},pad);
	CHECK(!GatePathHits(stuck,stuck,originalBrace,pad));
	CHECK(GatePathHits(stuck,old,originalBrace,pad)); // Raised brace survived the removed carriage hull.
	const auto clear=[&](Point a,Point b,const LadderApronRoute::Obstacles& solids,bool gate,bool rubble) {
		for (const auto& box:solids) if (box && GatePathHits(a,b,*box,pad)) return false;
		for (const auto& wall:kCurtainSolids)
			if (wall.lower.y < a.y+kPlayerMeters && GatePathHits(a,b,wall,pad)) return false;
		if (!rubble && GatePathHits(a,b,kBreachBay,pad)) return false;
		if (!gate && GatePathHits(a,b,kGateOpening,pad)) return false;
		return true;
	};
	const auto follow=[&](Approach entry,const Slot& slot,Point start,const LadderApronRoute::Obstacles& live) {
		const bool gate=entry==Approach::Gate;
		const float lane=gate ? kGateApproachLanes[slot.formationIndex%kGateApproachLanes.size()] : BreachLaneX(slot.sideIndex);
		const float exit=gate ? kGateCourtExitZ : kBreachInsideExitZ;
		LadderApronRoute apron(live);
		GroundAssaultIntent intent;
		Point feet=start;
		for (unsigned tick=0;tick<350;++tick) {
			if (feet.z>=exit-.145f && std::fabs(feet.x-lane)<.18f) return true;
			const auto step=GuideGroundAssault(entry,slot,feet,gate,!gate,live,apron,intent);
			if (!step || step->y!=feet.y || !clear(feet,*step,live,gate,!gate)) break;
			const auto distance=std::hypot(feet.x-step->x,feet.z-step->z);
			if (distance<=.14f) break;
			const float t=(std::min)(distance-.14f,.28f)/distance;
			feet=point(Blend(feet.x,step->x,t),Blend(feet.z,step->z,t));
		}
		std::printf("Unfinished ground plan: entry=%d slot=%u start=(%.2f,%.2f) feet=(%.2f,%.2f)\n",
			static_cast<int>(entry),static_cast<unsigned>(slot.sideIndex),start.x,start.z,feet.x,feet.z);
		return false;
	};
	CHECK(follow(Approach::Gate,west,stuck,boxes));
	auto docked=boxes;
	const auto dock=kClimbingRoutes[0].foot;
	docked[0]=KeepLadderCrewLanes(GateApproachWork{dock,{0,kLadderCarryHalfY,kLadderCarryCenterZ},
		{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ}}.Footprint(),dock);
	CHECK(follow(Approach::Gate,west,point(-24.f,kGateMergeZ+.10f),docked)); // nearest detour passes in front of the merge line
	for (const auto i:{1u,5u,48u,51u,96u,99u,120u,143u}) for (const auto entry:{Approach::Gate,Approach::Rubble})
		CHECK(follow(entry,roster[i],SpawnFeet(roster[i]),boxes));
	CHECK(follow(Approach::Rubble,roster[98],point(22.f,-21.f),boxes));
	CHECK(follow(Approach::Gate,roster[96],point(4.2f,-4.20f),boxes));

	LadderApronRoute apron(boxes);
	GroundAssaultIntent intent;
	const auto diverted=GuideGroundAssault(Approach::Gate,west,stuck,true,false,boxes,apron,intent);
	CHECK(diverted && clear(stuck,*diverted,boxes,true,false) && diverted->z!=old.z);
	const auto repeated=GuideGroundAssault(Approach::Gate,west,stuck,true,false,boxes,apron,intent);
	CHECK(repeated && repeated->x==diverted->x && repeated->z==diverted->z);
	auto retired=boxes;
	retired[0].reset();
	LadderApronRoute reopened(retired);
	const auto afterRemoval=GuideGroundAssault(Approach::Gate,west,stuck,true,false,retired,reopened,intent);
	CHECK(afterRemoval && afterRemoval->x==old.x && afterRemoval->z==old.z);
	CHECK(!GuideGroundAssault(Approach::Rubble,west,stuck,true,false,boxes,apron,intent));
	CHECK(!GuideGroundAssault(Approach::EastLadder,west,stuck,true,false,boxes,apron,intent));
	const auto lane=kGateApproachLanes[west.formationIndex%kGateApproachLanes.size()];
	const auto waiting=point(lane,kGateMergeZ);
	const auto closed=GuideGroundAssault(Approach::Gate,west,waiting,false,false,boxes,apron,intent);
	CHECK(closed && closed->z<kFrontOuterZ && clear(waiting,*closed,boxes,false,false));
	auto blocked=boxes;
	blocked[0]=GateApproachWork{point(lane,-2.f),{0,.3f,0},{.28f,.3f,.28f}}.Footprint();
	LadderApronRoute blockedLane(blocked);
	CHECK(!GuideGroundAssault(Approach::Gate,west,waiting,true,false,blocked,blockedLane,intent));
	return true;
}

bool LadderDiversionAvoidsLiveApronWorks() {
	constexpr float pad=LadderApronRoute::Clearance;
	const auto cartBody=[](unsigned lane,float z,bool raised) {
		const Point at{kClimbingRoutes[lane].foot.x,kCourtY,z};
		if (raised) return GateApproachWork{at,{lane ? 1.42f : -1.42f,.58f,-.12f},{.17f,.58f,.51f}}.Footprint();
		const auto body=GateApproachWork{at,{0,kLadderCarryHalfY,kLadderCarryCenterZ},
			{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ}}.Footprint();
		return KeepLadderCrewLanes(body,at);
	};
	const auto boxesAt=[&](float west,float east,bool eastRaised) -> LadderApronRoute::Obstacles {
		return {cartBody(0,west,false),cartBody(1,east,eastRaised),kGateArc.Footprint(),kGateRam.Footprint()};
	};
	const auto point=[](float x,float z){ return Point{x,SampleTerrainTriangle(x,z),z}; };
	const auto same=[](Point a,Point b){ return a.x==b.x && a.z==b.z; };
	const auto clear=[&](Point p,Point q,const LadderApronRoute::Obstacles& boxes) {
		for (const auto& hull:boxes) if (hull && GatePathHits(p,q,*hull,pad)) return false;
		return true;
	};
	// Recompute from the motor's actual arrival tolerance instead of placing
	// the model exactly on every ideal waypoint corner.
	const auto follow=[&](Point p,Point goal,const LadderApronRoute::Obstacles& boxes) {
		LadderApronRoute route(boxes);
		LadderApronIntent intent;
		for (unsigned n=0;n<12;++n) {
			const auto next=intent.Step(route,p,goal);
			if (!next || !LadderApronRoute::OnApron(*next) || next->y!=p.y || !clear(p,*next,boxes)) return false;
			for (const auto& wall:kCurtainSolids) if (wall.lower.y<p.y+1.80f && GatePathHits(p,*next,wall,pad)) return false;
			if (same(*next,goal)) return true;
			const auto leg=std::hypot(next->x-p.x,next->z-p.z);
			if (leg<=LadderApronRoute::Reached) return false;
			const auto arrival=(leg-.14f)/leg;
			p=point(p.x+(next->x-p.x)*arrival,p.z+(next->z-p.z)*arrival);
		}
		return false;
	};
	const auto field=boxesAt(-17.f,-6.4f,true);
	const auto westFlank=point(-22.f,-20.f), eastQueue=point(19.f,-35.08f);
	CHECK(GatePathHits(westFlank,eastQueue,*field[0],pad)); // The other end of the route owns this cart.
	CHECK(follow(westFlank,eastQueue,field));
	const auto arcLine=point(22.37f,-39.64f), westMouth=point(-18.50f,-7.20f);
	CHECK(GatePathHits(arcLine,westMouth,*field[2],pad)); // Previous head issued this unbroken line.
	CHECK(follow(arcLine,westMouth,field));
	const auto shorter=boxesAt(-19.f,-6.4f,true);
	LadderApronRoute planned(field), moved(shorter);
	LadderApronIntent intent;
	const auto corner=intent.Step(planned,westFlank,eastQueue);
	CHECK(corner && !same(*corner,eastQueue));
	const auto unchanged=intent.Step(planned,westFlank,eastQueue);
	CHECK(unchanged && same(*unchanged,*corner));
	auto interrupted=field;
	const Point rollingCartCorner{corner->x,kCourtY,corner->z};
	interrupted[2]=GateApproachWork{rollingCartCorner,{0,.4f,0},{.4f,.4f,.4f}}.Footprint();
	CHECK(!clear(westFlank,*corner,interrupted));
	LadderApronRoute closedCorner(interrupted);
	const auto corrected=intent.Step(closedCorner,westFlank,eastQueue);
	CHECK(corrected && !same(*corrected,*corner) && clear(westFlank,*corrected,interrupted));
	CHECK(follow(westFlank,eastQueue,interrupted));
	const auto live=intent.Step(moved,westFlank,eastQueue);
	CHECK(live && clear(westFlank,*live,shorter));
	LadderApronRoute clearField(LadderApronRoute::Obstacles{});
	const auto afterRemoval=intent.Step(clearField,westFlank,eastQueue);
	CHECK(afterRemoval && same(*afterRemoval,eastQueue));
	CHECK(!planned.Next(westFlank,kGateArc.origin)); // Cannot admit a goal inside a live machine.
	CHECK(!planned.Next(westFlank,point(0.f,kFrontInnerZ))); // Not a portal solver.
	const auto byRam=point(4.22f,-4.20f), crossRam=point(-18.5f,-7.20f);
	CHECK(GatePathHits(byRam,crossRam,*field[3],pad));
	CHECK(follow(byRam,crossRam,field));
	const auto brushing=point(kClimbingRoutes[0].foot.x-kLadderCrewX-.45f,-20.f);
	CHECK(GatePathHits(brushing,brushing,*field[0],pad));
	const auto escape=planned.Next(brushing,eastQueue);
	CHECK(escape && clear(*escape,*escape,field) && escape->x<brushing.x && escape->z==brushing.z);
	CHECK(escape && follow(*escape,eastQueue,field));

	for (unsigned lane=0;lane<2;++lane) for (const auto side:{Side::Attackers,Side::Defenders}) {
		const auto roster=BuildRoster(side);
		for (const float cartZ:{kLadderStagingZ,-18.f,-9.f}) {
			const float facingZ=kClimbingRoutes[lane].foot.z;
			const auto open=[&] {
				auto boxes=boxesAt(cartZ,cartZ,false);
				boxes[lane]=cartBody(lane,facingZ,true);
				return boxes;
			}();
			const auto staged=boxesAt(cartZ,cartZ,false);
			for (std::size_t i=0;i<kAttackerCount;++i) {
				const auto start=SpawnFeet(roster[i]);
				const auto rank=LadderQueueRank(roster[i],lane);
				for (const bool ready:{true,false}) {
					const auto goal=LadderQueueTarget(LadderQueueAnchor(kClimbingRoutes[lane],ready),rank,0.f,ready);
					const auto& boxes=ready ? open : staged;
					if (clear(start,start,boxes)) CHECK(follow(start,goal,boxes));
				}
				const auto target=point(kClimbingRoutes[lane].foot.x+(i%2 ? .48f : -.48f),facingZ-kLadderLowerLandingSetback);
				if (clear(start,start,open)) CHECK(follow(start,target,open));
			}
		}
	}
	return true;
}

bool CounterFirePrioritizesOnlyMeaningfulAlternatives() {
	using T=CounterTarget;
	CHECK(CounterTargetOrder(Side::Attackers,{{},false,true})[0]==T::Bolt);
	CHECK(CounterTargetOrder(Side::Attackers,{{},false,false})[0]==T::WestWall);
	CHECK(CounterTargetOrder(Side::Attackers,{{},true,false})[0]==T::Bolt);
	CHECK(CounterTargetOrder(Side::Defenders,{{LadderThreat::Staged,LadderThreat::Staged},false,true})[0]==T::Arc);
	CHECK(CounterTargetOrder(Side::Defenders,{{LadderThreat::Ready,LadderThreat::Moving},false,true})[0]==T::WestLadder);
	CHECK(CounterTargetOrder(Side::Defenders,{{LadderThreat::Staged,LadderThreat::Moving},false,true})[0]==T::EastLadder);
	CHECK(CounterTargetOrder(Side::Defenders,{{LadderThreat::Ready,LadderThreat::Ready},false,true})[1]==T::WestLadder);
	return true;
}

bool LostRamCrewAndCrossedVanguardUseTheRealRoutes() {
	for (const auto playerSide:{Side::Attackers,Side::Defenders}) {
		const auto roster=BuildRoster(playerSide);
		const auto center=roster[1], bow=roster[36], engineer=roster[46];
		// The ram and gate survive but neither the attacking player nor an
		// unassigned body can supply the ram's native work order.
		const bool unattended=CanAwaitGateRam(true,true,true,false);
		CHECK(!unattended);
		AssaultRoutes routes{{{true,true},false,false},{{false,true},false,false},unattended,false};
		CHECK(AssignOutsideEntry(center,routes)==Approach::EastLadder);
		CHECK(!AssignOutsideEntry(bow,routes));
		CHECK(!AssignOutsideEntry(engineer,routes));
		for (unsigned mask=0;mask<16;++mask)
			CHECK(CanAwaitGateRam(mask&1,mask&2,mask&4,mask&8)==(mask==15));
		routes.ramCanKeepGateOrder=CanAwaitGateRam(true,true,true,true);
		CHECK(AssignOutsideEntry(center,routes)==Approach::Gate); // replacement belongs to the ram again
		CHECK(!routes.verified.gateOpen); // an assignment does not open collision

		// Many assault actors are alive in the yard/on the wall, but none
		// remains in front of the outside support line. No quiet timer needed.
		const FrontPopulation crossed{124,82,29,0,63,32,24,58};
		const auto closing=SelectClosingOrders(crossed,0.f);
		CHECK(closing.marchSupport && !closing.sendDeckToCourt && !closing.sendReserveOntoWall);
		routes.supportDispatched=closing.marchSupport;
		CHECK(AssignOutsideEntry(bow,routes)==Approach::EastLadder);
		CHECK(AssignOutsideEntry(engineer,routes)==Approach::EastLadder);
		routes.planned.ladderGear[1]=false; // destroyed; old open bit is not authorization
		CHECK(!AssignOutsideEntry(bow,routes));
		CHECK(!AssignOutsideEntry(engineer,routes));
		routes.verified.rubbleOpen=true;
		CHECK(AssignOutsideEntry(bow,routes)==Approach::Rubble);
		CHECK(AssignOutsideEntry(engineer,routes)==Approach::Rubble);
		CHECK(!SelectClosingOrders(FrontPopulation{124,82,29,1,63,32,24,58},0.f).marchSupport);
	}
	return true;
}
}

int main() {
	if (!AvoidClosedOrdersAndPreserveNormalPush() || !OpenGroundRoutesRelieveStagedLaddersWithoutReversals() ||
		!StalledLaddersUseOnlyAnEarnedAlternative() ||
		!CompletedWorkSendsOnlyItsEngineersThroughEarnedRoutes() ||
		!SolidRoomWallDoesNotReleaseDefensivePost() || !FrontContactsStayBoundedAndDoNotStarve() ||
		!AllCompaniesHaveSeparateSupportedQueues() ||
		!LadderMarchReservationKeepsApproachOutOfMovingNose() || !GroundDivertsAroundPublishedWorks() ||
		!NativeBreachLanesAndDetoursAreConsistent() || !LadderDiversionAvoidsLiveApronWorks() || !CounterFirePrioritizesOnlyMeaningfulAlternatives() ||
		!LostRamCrewAndCrossedVanguardUseTheRealRoutes()) return 1;
	std::printf("Cloudbreak assault orders: %u author-rule checks. No runtime or combat started.\n",checks);
}
