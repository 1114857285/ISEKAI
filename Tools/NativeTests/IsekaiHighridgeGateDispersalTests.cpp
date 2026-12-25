#include "../../IsekaiHighridgeGateDispersal.h"
#include "../../IsekaiCastleGroundAssaultApproach.h"
#include "../../IsekaiCastleBattleDirector.h"
#include "../../IsekaiSiegeHighridgeWardRoute.h"

#include <iostream>

namespace {
using namespace IsekaiCastleMap;
using namespace IsekaiHighridgeGateDispersal;
int checks=0,failed=0;
void Check(bool ok,const char* name) {
	++checks;
	if (!ok) { ++failed; std::cerr<<name<<'\n'; }
}
}

int main() {
	const auto occupied=IsekaiSiegeHighridgeWard::ReadSolids();
	constexpr auto pad=IsekaiSiegeHighridgeWard::Router::Clearance;
	const auto free=[&](Point a,Point b) {
		return std::none_of(occupied.begin(),occupied.end(),[&](const auto& box) {
			return box && GatePathHits(a,b,*box,pad);
		});
	};
	// Read the same solids and same terrain height the ordinary ward uses.
	// Each half gets room to fan out, without steering across the other.
	for (float x=kGateCourtLaneMinX; x<=kGateCourtLaneMaxX+.001f; x+=.10f) {
		for (unsigned rank=0;rank<kLanesPerBranch*2u;++rank) {
			const Point oldThroat{x,kCourtY,kBranchStartZ-.02f};
			Check(GroundEntryCourtExit(oldThroat,CourtFront::Gate,true,true).has_value(),"old throat finish still owns the actor");
			Check(!ContinueInside(oldThroat,true,true,true,rank),"no branching while still clearing throat");
			for (float z:{kBranchStartZ,kGateCourtExitZ,kBranchEndZ-.85f}) {
				const Point feet{x,kCourtY,z};
				const auto goal=ContinueInside(feet,true,true,true,rank);
				Check(goal && goal->z>feet.z && goal->z==kBranchEndZ,"ordinary feet receive a forward discharge leg");
				if (!goal) continue;
				Check((x<=kGateX || goal->x>=x) && (x>=kGateX || goal->x<=x),"no lateral reversal or crossing the other half");
				Check(free(feet,*goal),"full padded leg avoids every floor solid (walls, stairs and props)");
				for (unsigned n=0;n<=8;++n) {
					const float f=n*.125f;
					const Point along{Blend(feet.x,goal->x,f),feet.y,Blend(feet.z,goal->z,f)};
					Check(IsekaiHighridgeCourtyard::Inside(along,pad) && IsekaiHighridgeCourtyard::OnFloor(along),"leg stays on the authored forecourt");
				}
				const Point atMotorStop{goal->x,goal->y,goal->z-.14f};
				Check(!ContinueInside(atMotorStop,true,true,true,rank),"motor stop releases to ordinary ward orders");
			}
		}
	}
	const Point middle{kGateX,kCourtY,kBranchStartZ};
	const Point oldMotorStop{kGateX,kCourtY,kGateCourtExitZ-.14f};
	Check(!GroundEntryCourtExit(oldMotorStop,CourtFront::Gate,true,true) &&
		ContinueInside(oldMotorStop,true,true,true,0).has_value(),"old straight order drops at its motor stop; new ward leg continues");
	const auto west=ContinueInside(middle,true,true,true,0);
	const auto east=ContinueInside(middle,true,true,true,1);
	Check(west && east && west->x==Landing(false,0).x && east->x==Landing(true,0).x,"stable tie gives either real landing");
	for (bool goesEast:{false,true}) for(unsigned lane=0;lane<kLanesPerBranch;++lane) {
		const auto goal=ContinueInside(middle,true,true,true,lane*2u+static_cast<unsigned>(goesEast));
		Check(goal && goal->x==Landing(goesEast,lane).x,"each half publishes four distinct physical landings");
	}
	Check(!ContinueInside(middle,false,true,true,0),"uncommitted actor or another entry cannot take this handoff");
	Check(!ContinueInside(middle,true,false,true,0),"closed or unverified gate cannot take this handoff");
	Check(!ContinueInside(middle,true,true,false,0),"no instruction in the air");
	Check(!ContinueInside({middle.x,kWallWalkY,middle.z},true,true,true,0),"no descent from the wall");
	Check(!ContinueInside({middle.x,kCourtY,kBranchEndZ+.5f},true,true,true,0),"no returning from the greater courtyard");
	const Point outboard{kGateX+kBranchOuterEdge-.01f,kCourtY,kBranchStartZ+.12f};
	const auto next=ContinueInside(outboard,true,true,true,0);
	Check(next && next->x==outboard.x,"body displaced outwards is not sent back across the stream");
	Check(std::isfinite(ContactSq(middle,{middle.x,kCourtY,middle.z+1.20f},1.30f)),"a defender in normal melee reach can interrupt");
	Check(!std::isfinite(ContactSq(middle,{middle.x,kCourtY,middle.z+1.40f},1.30f)),"melee reach has not grown");
	Check(!std::isfinite(ContactSq(middle,{middle.x,kWallWalkY,middle.z+.10f},1.30f)),"no contact with the wall walk above");
	Check(!std::isfinite(ContactSq(middle,{middle.x,kCourtY,.15f},8.f)),"no claim on an opponent outside the ward floor");

	{
		using namespace IsekaiCastleBattle;
		const auto roster=BuildRoster(Side::Defenders);
		const auto gateAttack=std::find_if(roster.begin(),roster.begin()+kAttackerCount,[](const Slot& s) {
			return !s.player && s.role==Role::Assault && s.zone==Zone::Gate;
		});
		Check(gateAttack!=roster.begin()+kAttackerCount,"fixture has a real gate assault soldier");
		if (gateAttack!=roster.begin()+kAttackerCount) {
			const LadderApronRoute::Obstacles clearWorks{};
			LadderApronRoute apron(clearWorks);
			constexpr float clearance=LadderApronRoute::Clearance;
			const Approaches verified{{},true,true};
			const auto atShoulder=Point{kGateOpening.upper.x-clearance-.01f,kCourtY,kGateClearMouthZ};
			for (const float x:{kGateOpening.lower.x+clearance+.01f,kGateOpening.upper.x-clearance-.01f}) {
				for (const float z:{kGateClearMouthZ,Blend(kGateClearMouthZ,kFrontZ,.5f),kFrontZ-.04f}) {
					const Point feet{x,kCourtY,z};
					const Point goal=ClearGateShoulder(feet);
					const auto committed=CommittedGroundAssaultOrder(Approach::Gate,verified,feet,true,false);
					GroundAssaultIntent intent{Approach::Gate,true,Point{kGateX,kCourtY,kGateMergeZ},{}};
					const GroundAssaultGuideContext crossing{true,committed==Approach::Gate};
					const auto step=GuideGroundAssault(Approach::Gate,*gateAttack,feet,true,true,clearWorks,apron,intent,crossing);
					Check(committed==Approach::Gate && InGateShoulder(feet) &&
						step && step->x==goal.x && step->y==feet.y && step->z==feet.z && !intent.resumeWaypoint,
						"settled gate shoulder recovers on the same section instead of returning to the apron");
					Check(step && !GatePathHits(feet,*step,kGateRam.Footprint(),clearance) &&
						std::none_of(kCurtainSolids.begin(),kCurtainSolids.end(),[&](Bounds box) {
							return box.lower.y<kGateOpening.upper.y && GatePathHits(feet,*step,box,clearance);
						}),"correction stays clear of the padded jambs and the parked ram");
					const auto nextLeg=GuideGroundAssault(Approach::Gate,*gateAttack,goal,true,true,clearWorks,apron,intent,crossing);
					Check(nextLeg && nextLeg->z==kGateCourtExitZ,"after lateral correction the ordinary gate exit resumes");
				}
			}
			GroundAssaultIntent intent;
			const auto baseline=GuideGroundAssault(Approach::Gate,*gateAttack,atShoulder,true,true,clearWorks,apron,intent);
			const auto airborne=CommittedGroundAssaultOrder(Approach::Gate,verified,atShoulder,false,false);
			const auto noCommitment=GuideGroundAssault(Approach::Gate,*gateAttack,atShoulder,true,true,clearWorks,apron,intent,
				{true,airborne.has_value()});
			Check(!airborne && baseline && noCommitment && baseline->z==noCommitment->z && baseline->z<atShoulder.z,
				"legacy and unsupported feet do not get the early shoulder correction");
			const auto closed=GuideGroundAssault(Approach::Gate,*gateAttack,atShoulder,false,true,clearWorks,apron,intent,{true,true});
			Check(closed && closed->z<atShoulder.z,"a stale crossing must not override the gate's open state");
			const Point beforeMouth{atShoulder.x,atShoulder.y,kGateClearMouthZ-.01f};
			const auto approach=GuideGroundAssault(Approach::Gate,*gateAttack,beforeMouth,true,true,clearWorks,apron,intent,{true,true});
			Check(approach && approach->z<beforeMouth.z,"no sideways movement across the ram docking side of the mouth");
			auto blocked=clearWorks;
			const auto shoulderGoal=ClearGateShoulder(atShoulder);
			const float center=Blend(atShoulder.x,shoulderGoal.x,.5f);
			blocked[3]=Bounds{{center-.2f,kCourtY,atShoulder.z-.2f},{center+.2f,kCourtY+1.8f,atShoulder.z+.2f}};
			LadderApronRoute blockedApron(blocked);
			Check(!GuideGroundAssault(Approach::Gate,*gateAttack,atShoulder,true,true,blocked,blockedApron,intent,{true,true}),
				"live solid blocks the lateral leg without a retreat across the entrance");
			const auto retry=GuideGroundAssault(Approach::Gate,*gateAttack,atShoulder,true,true,clearWorks,apron,intent,{true,true});
			Check(retry && retry->x==shoulderGoal.x && retry->z==atShoulder.z,"removing the solid restores the same local correction");
		}
	}

	constexpr auto front=CourtFront::WestBreach;
	const auto& branch=kBreachDischarge;
	const float exit=GroundEntryExitZ(front);
	const auto ground=[](float x,float z) {
		Point p{x,0.f,z};
		p.y=IsekaiHighridgeCourtyard::SupportHeight(p);
		return p;
	};
	const auto start=ground(branch.axis,exit-.14f);
	Check(!GroundEntryCourtExit(start,front,true,true) && ContinueInside(start,true,true,true,0,front),
		"breach handoff starts at the real motor stop");
	{
		using namespace IsekaiCastleBattle;
		const auto roster=BuildRoster(Side::Defenders);
		const auto it=std::find_if(roster.begin(),roster.begin()+kAttackerCount,[](const Slot& s) {
			return !s.player && s.role==Role::Assault && BreachLaneX(s.sideIndex)==BreachLaneX(0);
		});
		Check(it!=roster.begin()+kAttackerCount,"fixture has an attacker originally assigned to the west breach column");
		if (it!=roster.begin()+kAttackerCount) {
			const auto& actor=*it;
			const LadderApronRoute::Obstacles empty{};
			LadderApronRoute apron(empty);
			GroundAssaultIntent intent;
			for (const auto offset:kVerifiedBreachLanes) {
				for (float z:{kBreachProbeOutsideZ,kFrontOuterZ,kFrontInnerZ,kBreachInsideExitZ-.20f}) {
					// Rubble support can be slightly above the surrounding floor.
					const Point feet{kBreachX+offset,kCourtY+.045f,z};
					const auto goal=GuideGroundAssault(Approach::Rubble,actor,feet,true,true,empty,apron,intent,{true});
					Check(InBreachMouthColumn(feet) && goal && goal->x==feet.x && goal->z==exit,
						"slot number cannot pull a committed attacker sideways");
					const auto after=goal ? ground(goal->x,goal->z-.14f) : Point{};
					Check(ContinueInside(after,true,true,true,actor.sideIndex,front).has_value(),
						"the held column leads into the previously authored ward discharge");
				}
			}
			const auto eastColumn=ground(BreachLaneX(2),kBreachProbeOutsideZ);
			const auto old=GuideGroundAssault(Approach::Rubble,actor,eastColumn,true,true,empty,apron,intent);
			const auto oldTarget=BreachTarget(actor.sideIndex,eastColumn,pad,false);
			Check(old && old->x==oldTarget.x && old->z==oldTarget.z && old->z<eastColumn.z,
				"legacy approach still returns to its marshal point");
			const auto insideOld=ground(eastColumn.x,kFrontOuterZ);
			const auto oldCrossing=GuideGroundAssault(Approach::Rubble,actor,insideOld,true,true,empty,apron,intent);
			Check(oldCrossing && oldCrossing->x==BreachLaneX(actor.sideIndex) && oldCrossing->x!=insideOld.x,
				"outside Highridge a loaded legacy map retains its old column assignment");
			const auto assemble=ground(kBreachX,kBreachMarshalZ-1.f);
			const auto approach=GuideGroundAssault(Approach::Rubble,actor,assemble,true,true,empty,apron,intent,{true});
			Check(!InBreachMouthColumn(assemble) && approach && approach->x==BreachLaneX(actor.sideIndex) &&
				approach->z==kBreachMarshalZ,"outside the mouth the original approach column is still used");
			Check(!InBreachMouthColumn({eastColumn.x,kWallWalkY,eastColumn.z}),"wall height cannot inherit the rubble route");
			intent={Approach::Rubble,true,assemble,{}};
			const auto straight=GuideGroundAssault(Approach::Rubble,actor,eastColumn,true,true,empty,apron,intent,{true});
			Check(straight && straight->x==eastColumn.x && !intent.resumeWaypoint,"do not reverse into an old apron waypoint");
			auto blocked=empty;
			blocked[0]=Bounds{{eastColumn.x-.3f,kCourtY,-1.0f},{eastColumn.x+.3f,kCourtY+1.f,-.6f}};
			LadderApronRoute obstructed(blocked);
			Check(!GuideGroundAssault(Approach::Rubble,actor,eastColumn,true,true,blocked,obstructed,intent,{true}),
				"new obstacle blocks this route without a forced backwards detour");
			const auto recovered=GuideGroundAssault(Approach::Rubble,actor,eastColumn,true,true,empty,apron,intent,{true});
			Check(recovered && recovered->x==eastColumn.x && recovered->z==exit,"cleared obstruction resumes the actual column");
			Check(!GuideGroundAssault(Approach::Rubble,actor,eastColumn,true,false,empty,apron,intent,{true}) && !intent.route,
				"an unverified breach cannot keep the mouth order");
		}
	}
	for (const auto offset:kVerifiedBreachLanes) {
		const auto before=ground(branch.axis+offset,branch.startZ-.02f);
		Check(GroundEntryCourtExit(before,front,true,true).has_value(),"straight lane still owns feet before exit");
		Check(!ContinueInside(before,true,true,true,0,front),"never turns laterally in the rubble opening");
	}
	for (int sample=-22;sample<=22;++sample) {
		const float x=branch.axis+static_cast<float>(sample)*.10f;
		for (float z:{branch.startZ,exit,branch.endZ-.35f}) for (unsigned rank=0;rank<branch.lanes*2u;++rank) {
			const auto feet=ground(x,z);
			const auto goal=ContinueInside(feet,true,true,true,rank,front);
			Check(goal && goal->z>feet.z && goal->z==branch.endZ,"grounded foot gets a forward breach discharge leg");
			if (!goal) continue;
			Check((x<=branch.axis || goal->x>=x) && (x>=branch.axis || goal->x<=x),"no reversal across the breach centerline");
			Check(free(feet,*goal),"breach leg cannot cut through stair, court wall, or furniture");
			Check(goal->x<=Landing(false,kLanesPerBranch-1u).x-2.f*IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters,
				"normal breach targets leave room for the concurrent gate route");
			for (unsigned step=0;step<=8;++step) {
				const float t=static_cast<float>(step)*.125f;
				const auto p=ground(Blend(feet.x,goal->x,t),Blend(feet.z,goal->z,t));
				Check(IsekaiHighridgeCourtyard::OnFloor(p,pad) && std::fabs(p.y-feet.y)<=.18f &&
					p.z<kCourtStairFront-pad,"breakout stays on the lower apron with stair clearance");
			}
			Check(!ContinueInside(ground(goal->x,goal->z-.14f),true,true,true,rank,front),"ordinary motor completion relinquishes the breach");
		}
	}
	Check(!ContinueInside(start,false,true,true,0,front),"no discharge without original approach");
	Check(!ContinueInside(start,true,false,true,0,front),"no discharge at a destroyed but unverified breach");
	Check(!ContinueInside(start,true,true,false,0,front),"no discharge in the air");
	Check(!ContinueInside({start.x,kWallWalkY,start.z},true,true,true,0,front),"no discharge on wall above rubble");
	Check(!ContinueInside(middle,true,true,true,0,front),"no stealing an actor from the main gate");
	Check(std::isfinite(ContactSq(start,ground(start.x,start.z+1.2f),1.3f)) &&
		!std::isfinite(ContactSq(start,ground(start.x,start.z+1.4f),1.3f)),"breach preserves ordinary same-floor combat reach");
	{
		using namespace IsekaiCastleBattle;
		const auto roster=BuildRoster(Side::Defenders);
		const auto sapper=std::find_if(roster.begin(),roster.begin()+kAttackerCount,[](const Slot& slot) {
			return !slot.player && slot.role==Role::EngineCrew && slot.zone==Zone::West;
		});
		const auto infantry=std::find_if(roster.begin(),roster.begin()+kAttackerCount,[](const Slot& slot) {
			return !slot.player && slot.role==Role::Assault && slot.zone==Zone::West;
		});
		Check(sapper!=roster.begin()+kAttackerCount && infantry!=roster.begin()+kAttackerCount,
			"pull a real sapper and infantry slot from the ordinary signed roster");
		if (sapper!=roster.begin()+kAttackerCount && infantry!=roster.begin()+kAttackerCount) {
			AssaultRoutes routes;
			routes.planned.ladderGear={true,true};
			routes.verified={{true,true},true,true};
			routes.engineering.ladders[0]=false;
			Check(AssignOutsideEntry(*sapper,routes)==Approach::Rubble,"spare siege crew authorized to follow through the west breach");
			routes.engineering.ladders[0]=true;
			const auto director=ReadBattleDirector({},routes,{});
			const auto oldSapper=director.EntryFor(*sapper,Approach::Rubble,{});
			const auto oldInfantry=director.EntryFor(*infantry,Approach::Gate,{},Approach::WestLadder);
			Check(!oldSapper,"restored engineering duty really revokes the ordinary spare march");
			Check(oldInfantry==Approach::WestLadder,"tactics alone really do prefer a new flank reservation");
			for (const auto path:{Approach::Gate,Approach::Rubble}) {
				const auto routeFront=path==Approach::Gate ? CourtFront::Gate : CourtFront::WestBreach;
				const Point approachFeet{CourtFrontX(routeFront),kCourtY,kBreachProbeOutsideZ-.10f};
				const Point mouth{approachFeet.x,approachFeet.y,path==Approach::Gate ? kGateClearMouthZ : kBreachProbeOutsideZ};
				const Point throat{approachFeet.x,approachFeet.y,kFrontOuterZ+.10f};
				const Point inner{throat.x,throat.y,kCourtGuardFront+.03f};
			const Point atExit{throat.x,throat.y,GroundEntryExitZ(routeFront)};
				const auto hasInnerLeg=GroundEntryCourtExit(inner,routeFront,true,true).has_value();
				Check(hasInnerLeg,"fixture is past the throat, not yet at the inner exit");
				Check(!CommittedGroundAssaultOrder(path,routes.verified,approachFeet,true,false),"an apron order is still free to reassign");
			Check(MayRefreshGroundAssaultOrder(path,true,true,approachFeet,true),"a new opening can still redistribute the apron");
				Check(CommittedGroundAssaultOrder(path,routes.verified,mouth,true,false)==path,"keep the existing certified mouth column");
			Check(!MayRefreshGroundAssaultOrder(path,true,true,mouth,true),"do not reassign the certified mouth when the other link opens");
				if (path==Approach::Rubble)
					Check(MayRefreshGroundAssaultOrder(path,true,true,mouth),"legacy refresh would redirect inside the outer rubble probes");
				Check(CommittedGroundAssaultOrder(path,routes.verified,throat,true,false)==path,"hold the grounded crossing despite new tactical orders");
				Check(CommittedGroundAssaultOrder(path,routes.verified,inner,true,hasInnerLeg)==path,"preserve the same approach through the straight inner leg");
			Check(!CommittedGroundAssaultOrder(path,routes.verified,atExit,true,false),"no occupied crossing once feet clear the mouth and no exit leg remains");
				Check(!CommittedGroundAssaultOrder(path,routes.verified,throat,false,false),"no new walking authority while airborne");
				Check(!CommittedGroundAssaultOrder({},routes.verified,throat,true,false),"standing at an opening does not create a route assignment");
				Check(!CommittedGroundAssaultOrder(path,routes.verified,{throat.x,kWallWalkY,throat.z},true,false),"a soldier on the wall does not own the opening below");
				auto closed=routes.verified;
				if (path==Approach::Gate) closed.gateOpen=false;
				else closed.rubbleOpen=false;
				Check(!CommittedGroundAssaultOrder(path,closed,inner,true,hasInnerLeg),"actual route revocation cancels even in the inner leg");
				Check(!CommittedGroundAssaultOrder(Approach::EastLadder,routes.verified,throat,true,false),"a ladder assignment cannot own a ground crossing");
			}
		}
	}
	std::cout<<"Highridge gate and breach dispersal: "<<checks-failed<<'/'<<checks<<" deterministic source checks\n";
	return failed ? 1 : 0;
}
