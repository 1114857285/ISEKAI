#include "../../IsekaiCastleWallSupply.h"
#include "../../IsekaiCastleWallSupplyArt.h"
#include "../../IsekaiCastleBattleHud.h"
#include "../../IsekaiCastleStairs.h"
#include "../../IsekaiMistbankRampart.h"

#include <cstdio>
#include <limits>
#include <string_view>

using namespace IsekaiCastleMap;

int main() {
	int total=0,failed=0;
	const auto check=[&](bool ok,const char* name) {
		++total;
		if (!ok) { ++failed; std::fprintf(stderr,"wall supply: %s\n",name); }
	};
	check(VisibleSupplyBundles(0)==0 && VisibleSupplyBundles(1)==1,"zero visibly empty; last remaining arrow still marked");
	check(VisibleSupplyBundles(24)==1 && VisibleSupplyBundles(25)==2 && VisibleSupplyBundles(48)==2 &&
		VisibleSupplyBundles(49)==3 && VisibleSupplyBundles(72)==3 && VisibleSupplyBundles(73)==4,
		"visible quartiles are stable at their boundaries");
	check(VisibleSupplyBundles(kWallArrowStock)==kSupplyVisualSlots.size() &&
		VisibleSupplyBundles((std::numeric_limits<unsigned>::max)())==kSupplyVisualSlots.size(),"display stays within authored slots");
	{
		using namespace IsekaiMistbankRampart;
		std::array<WallArrowSupply,2> city{WallArrowSupply{0u},WallArrowSupply{25u}};
		const auto plan=[&](std::size_t wing) {
			const auto stock=IsekaiCastleBattle::ReadArrowReserveStock(wing,true,
				[](std::size_t){return kWallArrowStock;},[&](std::size_t i){return city[i].Stock();});
			return PlanSupplyLidArt(CrateBounds(kAccess[wing]),stock);
		};
		check(plan(0).count==0 && plan(1).count==2,"an empty new west crate does not borrow legacy stock or match the east crate");
		CombatArrowQuiver one{1};
		check(one.CommitRelease(false) && city[1].TakeManually(true,true,one)==1 &&
			city[1].Stock()==24 && plan(0).count==0 && plan(1).count==1,
			"a real transfer across the quartile threshold removes only the corresponding east bundle row");
		city={};
		constexpr float halfX=.414f,halfZ=.043f; // rounded outward from the shipped GLB POSITION bounds
		for (std::size_t wing=0;wing<kAccess.size();++wing) {
			const auto crate=CrateBounds(kAccess[wing]);
			const auto full=plan(wing);
			check(full.count==kSupplyArtSlots,"a fresh city visit restores all rows at each crate");
			for (unsigned row=0;row<full.count;++row) {
				const auto p=full.origins[row];
				check(std::fabs(p.y+kSupplyBundleMinimumY-crate.upper.y)<1.e-5f &&
					p.x-halfX>=crate.lower.x && p.x+halfX<=crate.upper.x &&
					p.z-halfZ>=crate.lower.z && p.z+halfZ<=crate.upper.z,
					"unscaled whole bundle fits over the real city's crate lid");
				if (row) check(p.z-full.origins[row-1].z>2.f*halfZ,"rows do not overlap on the lid");
			}
		}
	}
	for (std::size_t wing=0;wing<kWallSupplySites.size();++wing) {
		const auto& site=kWallSupplySites[wing];
		const auto& landing=kCurtainSolids[6+wing];
		const auto body=IsekaiCastleInterior::Footprint(site.bin);
		check(body.lower.y==kWallWalkY && body.lower.x>landing.lower.x && body.upper.x<landing.upper.x &&
			body.lower.z>landing.lower.z && body.upper.z<landing.upper.z,"bin seated on its own platform");
		check(body.lower.z-site.take.z>.34f+.035f,"footprint clearance at pickup");
		check(std::fabs(site.bin.base.x-StairAxisX(static_cast<unsigned>(wing)+1u))>6.f &&
			std::fabs(site.bin.base.x-kClimbingRoutes[wing].clearExit.x)>1.9f,"not in either primary landing route");
		for (unsigned n=0;n<=100;++n) {
			const Point feet{site.take.x,kWallWalkY,Blend(site.mouth.z,site.take.z,n*.01f)};
			check(WallSupplyReachableSide(wing,feet,true),"same-deck leg when curtain breached");
			check(feet.z+.375f<body.lower.z,"swept strip avoids bin");
			for (const float offset:{-.36f,0.f,.36f}) {
				const auto covers=[&](const Bounds& floor) {
					return feet.x+offset>=floor.lower.x && feet.x+offset<=floor.upper.x &&
						feet.z>=floor.lower.z && feet.z<=floor.upper.z && floor.upper.y==kWallWalkY;
				};
				check(covers(landing) || covers(kCurtainSolids[wing]),"same-level authored support throughout");
			}
		}
		check(WallSupplyAt(site.take,site.take),"arrival at rack");
		check(!WallSupplyAt({site.take.x,site.take.y-.15f,site.take.z},site.take),"underneath does not count");
		check(!WallSupplyAt({site.take.x+.33f,site.take.y,site.take.z},site.take),"outside reach does not count");
		check(!WallSupplyReachableSide(1u-wing,site.take,true),"one wing cannot claim from other wing");
		check(WallSupplyInspectionSite(site.take,true)==wing,"reserve readback at actual pickup approach");
		const Point rearPlayer{site.bin.base.x+(wing==0 ? 1.28f : -1.28f),kWallWalkY,4.61f};
		check(WallSupplyInspectionSite(rearPlayer,false)==wing && WallSupplyInspectionSite(rearPlayer,true)==wing,
			"defender can read stock beside crate without entering the carrier line");
		check(WallSupplyInspectionSite({rearPlayer.x,kCourtY,rearPlayer.z},true)==kWallSupplySites.size(),"no label through the floor");
		check(WallSupplyInspectionSite(site.mouth,true)==kWallSupplySites.size(),"no persistent stock HUD on main wall walk");
		const Point beyond{site.mouth.x,kWallWalkY,site.mouth.z-1.f};
		check(!WallSupplyReturnClearsLane(site,site.take,site.fallbackPost,.34f),"loaded actor still on narrow lane");
		check(!WallSupplyReturnClearsLane(site,site.mouth,site.fallbackPost,.34f),"arrival radius at mouth alone cannot release");
		check(WallSupplyReturnClearsLane(site,beyond,site.fallbackPost,.34f),"fully beyond lane and continuing away");
		check(!WallSupplyReturnClearsLane(site,beyond,site.take,.34f),"remaining leg enters the lane again");
		check(!WallSupplyReturnClearsLane(site,beyond,site.fallbackPost,1.05f),"use real outgoing body width");
	}
	check(!WallSupplyReachableSide(0,{kBreachX,kWallWalkY,-1.5f},true),"west cannot cross breached panel");
	check(WallSupplyPreferredWing({-6.f,kWallWalkY,-2.12f},false)==0 &&
		WallSupplyPreferredWing({-6.f,kWallWalkY,-2.12f},true)==1 &&
		WallSupplyReachableSide(1,{-6.f,kWallWalkY,-2.12f},true),"gatehouse west of center uses connected side after breach");
	check(!WallSupplyReachableSide(0,{-6.f,kWallWalkY,-2.12f},true),"gatehouse supply may not cross west breach");
	check(WallSupplyReachableSide(1,{0.f,kWallWalkY,-2.12f},false),"center line is no dead strip");
	check(!WallSupplyReachableSide(2,kWallSupplySites[0].take,false),"invalid rack");
	check(!WallSupplyReachableSide(0,{-21.4f,kCourtY,3.15f},false),"courtyard actor rejected");
	check(!WallSupplyAt({(std::numeric_limits<float>::quiet_NaN)(),8.4f,3.15f},kWallSupplySites[0].take),"NaN rejected");
	const auto safeFeet=kWallSupplySites[0].take;
	check(CanSuspendWallSupplyReturn(true,true,true,0,safeFeet,true),"contact may interrupt a paid return on its own deck");
	check(!CanSuspendWallSupplyReturn(false,true,true,0,safeFeet,true),"unpaid request is preempted normally");
	check(!CanSuspendWallSupplyReturn(true,false,true,0,safeFeet,true),"assigned withdrawal to court preempts return");
	check(!CanSuspendWallSupplyReturn(true,true,false,0,safeFeet,true),"off support cannot preserve a deck order");
	check(!CanSuspendWallSupplyReturn(true,true,true,1,safeFeet,true),"opposite deck or severed approach cannot preserve return");

	CombatArrowQuiver quiver(kWallArrowCapacity);
	WallArrowSupply rack;
	const WallSupplyUser first{7,1}, second{8,1}, recycled{7,2};
	check(!rack.Claim(first,quiver),"full quiver stays at post");
	for (unsigned shots=0;shots<8;++shots) check(quiver.CommitRelease(false),"real release consumes one");
	check(!quiver.CommitRelease(true) && quiver.Remaining()==4,"same release cannot double charge");
	check(!rack.Claim({0,1},quiver) && rack.Claim(first,quiver),"only live identity starts");
	check(!rack.Claim(second,quiver),"one active user");
	check(rack.ReleaseForReturn(first)==0.f && rack.Holder()==first,"unloaded trip cannot release into a return");
	check(!rack.Collect(recycled,true,1.f,quiver),"same ID different generation denied");
	check(!rack.Collect(first,true,.55f,quiver),"wait while collecting");
	check(!rack.Collect(first,false,.10f,quiver),"pressure or leaving cancels dwell");
	check(!rack.Collect(first,true,.18f,quiver),"stale dwell not carried forward");
	check(rack.Collect(first,true,.5f,quiver)==8 && quiver.Remaining()==12 && rack.Stock()==88,"equal debits and credits");
	check(!rack.Collect(first,true,1.f,quiver) && rack.Stock()==88,"same visit cannot transfer twice");
	rack.Release(recycled);
	check(rack.Holder()==first,"stale actor cannot release new actor slot");
	check(rack.Advance(first,2.f) && rack.ReleaseForReturn(recycled)==0.f,"retain ownership across wrong generation");
	check(rack.ReleaseForReturn(first)==kWallArrowVisitSeconds-2.f && !rack.Holder().Valid(),"release carries only the original remaining trip budget");
	CombatArrowQuiver follower(kWallArrowCapacity);
	for (unsigned shots=0;shots<8;++shots) check(follower.CommitRelease(false),"second real archer consumes own quiver");
	check(rack.Claim(second,follower),"next same-wing archer can enter after former carrier clears lane");
	rack.Release(first); // end of first actor's independent return
	check(rack.Holder()==second && rack.Collect(second,true,.7f,follower)==8 && rack.Stock()==80 &&
		follower.Remaining()==12 && quiver.Remaining()==12,"retiring former carrier cannot steal holder or duplicate transfers");
	float detached=kWallArrowVisitSeconds-2.f, unused=0.f;
	check(AdvanceWallSupplyVisit(rack,first,true,detached,3.f) && detached==kWallArrowVisitSeconds-5.f &&
		rack.Holder()==second,"ordinary detached visit ages without consuming the other actor's lease");
	check(!AdvanceWallSupplyVisit(rack,first,true,detached,kWallArrowVisitSeconds) && rack.Holder()==second &&
		rack.Stock()==80 && quiver.Remaining()==12,"expired detached visit does not undo pickup or affect new holder");
	float outerWalk=2.f;
	check(AdvanceWallSupplyVisit(rack,first,true,outerWalk,kWallArrowVisitSeconds+5.f,WallSupplyClock::DetachedOuterCombat) &&
		outerWalk==2.f && rack.Holder()==second && rack.Stock()==80 && quiver.Remaining()==12,
		"released outer return holds its walk time during combat without touching another lease or transferred arrows");
	check(!AdvanceWallSupplyVisit(rack,first,true,outerWalk,0.f,WallSupplyClock::DetachedOuterCombat) &&
		!AdvanceWallSupplyVisit(rack,{},true,outerWalk,1.f,WallSupplyClock::DetachedOuterCombat) && outerWalk==2.f,
		"combat suspension rejects zero steps and invalid actors");
	check(AdvanceWallSupplyVisit(rack,first,true,outerWalk,.75f) && outerWalk==1.25f &&
		!AdvanceWallSupplyVisit(rack,first,true,outerWalk,1.25f),"resumed walking consumes the remaining budget normally");
	check(AdvanceWallSupplyVisit(rack,second,false,unused,2.f,WallSupplyClock::DetachedOuterCombat) &&
		rack.ReleaseForReturn(second)==kWallArrowVisitSeconds-2.f,"a held aisle lease still counts down during combat");
	rack.Release(second);
	for (unsigned visit=2;visit<12;++visit) {
		for (unsigned arrows=0;arrows<8;++arrows) check(quiver.CommitRelease(false),"refilled shots consume stock");
		check(rack.Claim(first,quiver) && rack.Collect(first,true,.7f,quiver)==8,"next finite visit");
		rack.Release(first);
	}
	check(rack.Stock()==0,"all crates deplete");
	for (unsigned i=0;i<kWallArrowCapacity;++i) check(quiver.CommitRelease(false),"empty quiver");
	check(!quiver.CommitRelease(false) && !rack.Claim(first,quiver),"empty rack does not invent arrows");
	check(WallArcherRequestsSupply(quiver) && !rack.CanClaim(first,quiver) && !rack.Holder().Valid(),
		"demand at zero is distinct from a reservation or transfer");
	rack={};
	check(rack.Stock()==kWallArrowStock && !rack.Holder().Valid(),"new round restores finite rack and no holder");
	check(rack.Claim(second,quiver) && !rack.Advance(second,kWallArrowVisitSeconds+.2f) &&
		!rack.Holder().Valid() && rack.Stock()==kWallArrowStock,"walking timeout releases without granting arrows");
	unsigned supply=3;
	check(quiver.TakeFrom(supply,8)==3 && supply==0 && quiver.Remaining()==3,"partial stock transfer");
	CombatArrowQuiver unlimited;
	supply=6;
	check(unlimited.TakeFrom(supply,8)==0 && supply==6,"unchanged unlimited legacy quiver");
	{
		using Cue=ManualWallSupplyCue;
		WallArrowSupply shared;
		CombatArrowQuiver player(kWallArrowCapacity),archer(kWallArrowCapacity);
		check(shared.ManualCue(true,true,player)==Cue::Full && !shared.TakeManually(true,true,player),"manual full quiver keeps all stock");
		for (unsigned i=0;i<9;++i) { player.CommitRelease(false); archer.CommitRelease(false); }
		check(shared.ManualCue(false,true,player)==Cue::Hidden && !shared.TakeManually(false,true,player),
			"no transfer away from the take point");
		check(shared.ManualCue(true,false,player)==Cue::FinishAction && !shared.TakeManually(true,false,player),
			"no manual draw during committed action");
		check(shared.ManualCue(true,true,player,false)==Cue::WrongFooting && shared.Stock()==kWallArrowStock &&
			player.Remaining()==3,"wrong support never offers the pickup action or spends stock");
		check(shared.ManualCue(true,true,player,true)==Cue::Ready,"standing on supported ground restores the actual action");
		check(shared.Claim(first,archer) && shared.ManualCue(true,true,player)==Cue::Reserved &&
			!shared.TakeManually(true,true,player) && player.Remaining()==3 && shared.Stock()==kWallArrowStock,
			"player cannot take another archer's reserved arrows");
		check(shared.Collect(first,true,1.f,archer)==8,"original archer collects first");
		shared.Release(first);
		check(shared.TakeManually(true,true,player)==8 && player.Remaining()==11 && shared.Stock()==80,
			"shared manual and automatic debits match real credits");
		check(shared.TakeManually(true,true,player)==1 && shared.Stock()==79 && player.Remaining()==12 &&
			!shared.TakeManually(true,true,player),"partial final top-up never overfills");
		check(!shared.TakeManually(true,true,unlimited),"unlimited campaign quiver cannot spend wall stock");
	}
	using IsekaiCastleBattle::UseFocus;
	using IsekaiCastleBattle::ArrowReserve;
	using IsekaiCastleBattle::ArrowReserveForRack;
	using IsekaiCastleBattle::ArrowReserveName;
	check(ArrowReserveForRack(0,false)==ArrowReserve::WestWall && ArrowReserveForRack(1,false)==ArrowReserve::EastWall,
		"each wall still uses its own stock label");
	check(ArrowReserveForRack(kWallSupplySites.size(),false)==ArrowReserve::None &&
		ArrowReserveForRack(kWallSupplySites.size()+1,true)==ArrowReserve::None,
		"no-wall inspection and unknown rack cannot fabricate an armoury HUD");
	const auto rear=ArrowReserveForRack(kWallSupplySites.size(),true);
	check(rear==ArrowReserve::Armoury &&
		ArrowReserveName(rear,[](auto,auto en,auto) { return std::string_view(en); })=="ARMOURY ARROW CHEST" &&
		ArrowReserveName(rear,[](auto zh,auto,auto) { return std::string_view(zh); })=="军械库箭箱" &&
		ArrowReserveName(rear,[](auto,auto,auto ja) { return std::string_view(ja); })=="兵器庫の矢箱",
		"armoury uses a dedicated name in each shipped language");
	check(!IsekaiCastleBattle::CanWithdrawAt(UseFocus::CollectArrows,false,true,true) &&
		!IsekaiCastleBattle::CanWithdrawAt(UseFocus::WallSupplyUnavailable,false,true,true) &&
		!IsekaiCastleBattle::UpdateWithdrawArmed(true,true,UseFocus::CollectArrows,false),
		"resupply or unavailable focus does not turn the same key hold into withdrawal");
	std::printf("Cloudbreak wall resupply rules and site envelopes: %d/%d passed\n",total-failed,total);
	return failed!=0;
}
