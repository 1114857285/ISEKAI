#include "../../IsekaiCastleWallArcherSidearm.h"
#include "../../IsekaiCastleFrontContact.h"

#include <cstdio>

using namespace IsekaiCastleMap;

int main() {
	int failed=0, cases=0;
	const auto check=[&](bool result,const char* name) {
		++cases;
		if (!result) { ++failed; std::fprintf(stderr,"wall archer: %s\n",name); }
	};
	const float missing=(std::numeric_limits<float>::infinity)();
	const float nan=(std::numeric_limits<float>::quiet_NaN)();
	check(std::isfinite(WallArcherThreatScore(true,.40f,4.f)),"same deck at limit");
	check(!std::isfinite(WallArcherThreatScore(false,0.f,0.f)),"other floor, stair or airborne rejected");
	check(!std::isfinite(WallArcherThreatScore(true,-.41f,.1f)),"other floor despite xz proximity");
	check(!std::isfinite(WallArcherThreatScore(true,.41f,.1f)),"upper separation rejected");
	check(!std::isfinite(WallArcherThreatScore(true,nan,0.f)),"nonfinite height rejected");
	check(!std::isfinite(WallArcherThreatScore(true,0.f,nan)),"nonfinite distance rejected");
	check(!std::isfinite(WallArcherThreatScore(true,0.f,-.1f)),"negative squared distance rejected");
	check(!std::isfinite(WallArcherThreatScore(true,0.f,9.f)),"no pressure from outside keep range");
	constexpr float dt=1.f/60.f;
	WallArcherSidearmDecision archer;
	check(archer.Advance(true,4.f,false,dt)==WallArcherSwap::None && !archer.sword,"finish committed bow action");
	check(archer.Advance(false,4.f,true,dt)==WallArcherSwap::None,"not a wall post");
	check(archer.Advance(true,4.5f,true,dt)==WallArcherSwap::None,"no drawing in hysteresis band");
	check(archer.Advance(true,4.f,true,nan)==WallArcherSwap::None,"invalid step cannot swap");
	check(archer.Advance(true,4.f,true,dt)==WallArcherSwap::DrawSword && archer.sword,"actual close threat draws");
	check(archer.Advance(true,4.f,true,dt)==WallArcherSwap::None,"does not redraw in contact");
	for (int i=0;i<60;++i)
		check(archer.Advance(true,6.f,true,dt)==WallArcherSwap::None && archer.sword,"holds sword inside wider range");
	for (int i=0;i<47;++i)
		check(archer.Advance(true,missing,true,dt)==WallArcherSwap::None && archer.sword,"no immediate switch on loss");
	check(archer.Advance(true,7.f,false,dt)==WallArcherSwap::None && archer.clearTime==0.f,"returning threat resets clear timer");
	for (int i=0;i<61;++i)
		check(archer.Advance(true,missing,false,dt)==WallArcherSwap::None && archer.sword,"do not interrupt sword recovery");
	check(archer.Advance(true,missing,true,dt)==WallArcherSwap::ReadyBow && !archer.sword,"restore after clear and free");
	check(archer.Advance(true,0.f,true,dt)==WallArcherSwap::DrawSword,"repeat contact");
	check(archer.Advance(false,missing,false,dt)==WallArcherSwap::None && archer.sword,"forced movement keeps current action");
	check(archer.Advance(false,missing,true,dt)==WallArcherSwap::ReadyBow,"restore after leaving the post");
	check(archer.Advance(true,missing,true,dt)==WallArcherSwap::None,"new posture is ranged");
	using IsekaiCastleBattle::FrontPlace;
	check(AssaultBowSharesDefenseSurface(FrontPlace::Outside,FrontPlace::Outside,false),"same exterior approach");
	check(AssaultBowSharesDefenseSurface(FrontPlace::Court,FrontPlace::Court,false),"same court level");
	check(AssaultBowSharesDefenseSurface(FrontPlace::Wall,FrontPlace::Wall,true),"connected deck");
	check(!AssaultBowSharesDefenseSurface(FrontPlace::Wall,FrontPlace::Wall,false),"broken deck is not shared");
	check(!AssaultBowSharesDefenseSurface(FrontPlace::Court,FrontPlace::Wall,true),"no local threat from another floor");
	check(!AssaultBowSharesDefenseSurface(FrontPlace::Outside,FrontPlace::Court,false),"no local threat across the curtain");
	check(!AssaultBowSharesDefenseSurface(FrontPlace::Transit,FrontPlace::Transit,true),"transit is not an attack surface");
	check(!AssaultBowCanDefend(FrontPlace::Outside,false,false),"airborne cover archer waits for support");
	check(!AssaultBowCanDefend(FrontPlace::Transit,true,false),"unconfirmed treads have no cover defense order");
	check(!AssaultBowCanDefend(FrontPlace::Court,true,true),"gate, stair and ladder owners do not yield movement");
	WallArcherSidearmDecision coverArcher;
	const auto close=AssaultBowThreatScore(false,AssaultBowSharesDefenseSurface(FrontPlace::Outside,FrontPlace::Outside,false),.15f,2.25f);
	IsekaiCastleBattle::FrontContact contact;
	const auto clear=[](std::size_t) { return true; };
	contact.Refresh(0,1,[&](std::size_t){ return close; },clear);
	const auto pressure=[](std::size_t i) { return AssaultBowThreatScore(false,true,0.f,i==0 ? 6.f : 3.f); };
	contact.Refresh(0,2,pressure,clear);
	check(contact.Current(pressure)==1,"withdrawn opponent in keep band cannot hide a closer enemy while holding bow");
	contact.Refresh(0,2,pressure,[](std::size_t){ return false; });
	check(contact.Current(pressure)==IsekaiCastleBattle::FrontContact::None,"opaque cover leaves no candidate");
	check(std::isfinite(AssaultBowThreatScore(true,true,0.f,6.f)),"wider threat band retains already drawn sword");
	check(coverArcher.Advance(AssaultBowCanDefend(FrontPlace::Outside,true,false),missing,true,dt)==WallArcherSwap::None,
		"no accepted native contact: keep covering with the bow");
	check(coverArcher.Advance(AssaultBowCanDefend(FrontPlace::Outside,true,false),close,true,dt)==WallArcherSwap::DrawSword,
		"same support with a real close threat reuses the sidearm transition");
	check(coverArcher.Advance(AssaultBowCanDefend(FrontPlace::Outside,true,true),close,false,dt)==WallArcherSwap::None,
		"movement priority does not cancel a committed strike");
	check(coverArcher.Advance(AssaultBowCanDefend(FrontPlace::Outside,true,true),close,true,dt)==WallArcherSwap::ReadyBow,
		"movement priority restores bow when free even with an enemy near");
	{
		using IsekaiCastleBattle::FrontContact;
		FrontContact guard;
		const auto initial=[](std::size_t) { return WallArcherThreatScore(true,0.f,3.f); };
		guard.Refresh(0,1,initial,clear);
		auto twoNear=guard;
		// The first enemy steps back into the retention band. The second
		// appears at the same guard's feet; a third is close on another floor.
		const auto updated=[](std::size_t i) { return WallArcherThreatScore(i!=2,0.f,i==0 ? 6.25f : 1.44f); };
		auto legacy=guard;
		legacy.Refresh(0,3,updated,clear);
		check(legacy.Current(updated)==0,"baseline cached pressure hides real immediate defender threat");
		WallArcherSidearmDecision defender;
		check(defender.Advance(true,updated(0),true,dt)==WallArcherSwap::None && !defender.sword,
			"the retained farther enemy cannot by itself trigger a sidearm");

		unsigned probes=0;
		guard.Refresh(0,3,updated,[&](std::size_t i) { ++probes; return i!=1; },kWallArcherDrawDistanceSq);
		check(guard.Current(updated)==0 && probes==2,"occluded close target cannot remove outer supply pressure");
		probes=0;
		guard.Refresh(0,3,updated,[&](std::size_t) { ++probes; return true; },kWallArcherDrawDistanceSq);
		check(guard.Current(updated)==1 && probes==2,"visible close target supplants outer pressure; other floor never probed");
		const auto bothImmediate=[](std::size_t i) { return WallArcherThreatScore(true,0.f,i==0 ? 6.25f : i==1 ? 1.44f : .81f); };
		probes=0;
		twoNear.Refresh(0,3,bothImmediate,[&](std::size_t i) { ++probes; return i!=2; },kWallArcherDrawDistanceSq);
		check(twoNear.Current(bothImmediate)==1 && probes==3,"occluded closest can yield to second immediate candidate within the existing budget");
		const auto active=updated(guard.Current(updated));
		check(defender.Advance(true,active,false,dt)==WallArcherSwap::None && !defender.sword,"no swap during committed bow action");
		check(defender.Advance(true,active,true,dt)==WallArcherSwap::DrawSword && defender.sword,"draw on the next available transition");

		const auto afterDraw=[](std::size_t i) { return WallArcherThreatScore(true,0.f,i==1 ? 6.25f : 1.f); };
		guard.Refresh(0,2,afterDraw,clear); // sword drawn or other roles keep ordinary stable targeting
		check(guard.Current(afterDraw)==1 && defender.Advance(true,afterDraw(1),true,dt)==WallArcherSwap::None && defender.sword,
			"normal sword retention prevents needless retargeting and switching");
		guard.Refresh(0,2,afterDraw,[](std::size_t){ return false; });
		check(guard.Current(afterDraw)==FrontContact::None,"no same-surface clear enemy remains");
		check(defender.Advance(true,missing,false,kWallArcherClearTime)==WallArcherSwap::None && defender.sword,
			"the sword strike may finish even after defense clears");
		check(defender.Advance(true,missing,true,dt)==WallArcherSwap::ReadyBow && !defender.sword,
			"resume the ordinary bow and supply duties once free");
	}
	std::printf("Siege archer sidearm pure rules: %d/%d passed\n",cases-failed,cases);
	return failed!=0;
}
