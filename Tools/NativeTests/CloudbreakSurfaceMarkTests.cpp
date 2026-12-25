#include "../../SurfaceMarkSystem.h"
#include "../../SurfaceMarkVisit.h"

#include <cstdio>
#include <cstdlib>

static void Require(bool pass, const char* description) {
	if (pass) return;
	std::fprintf(stderr,"FAIL: %s\n",description);
	std::exit(1);
}

int main() {
	using Domain = EcsGameplayEventDomain;
	SurfaceMarkSystem regular;
	SurfaceMarkSystem castle;
	std::uint64_t active = 0;
	constexpr std::uint32_t actor = 29;
	constexpr std::uint32_t arm = 36;
	const auto post = [&](Domain domain,std::uint64_t visit,GroundSurfaceMarkKind kind) {
		const auto destination=ResolveSurfaceMarkDestination(domain,visit,active);
		if (destination==SurfaceMarkDestination::Discard) return false;
		auto& out = destination==SurfaceMarkDestination::Cloudbreak ? castle : regular;
		GroundSurfaceMarkDesc mark;
		mark.kind=kind;
		out.AddGroundMark(mark);
		out.AccumulateBodyBlood(actor,.3f);
		out.AccumulateWeaponBlood(actor,.2f);
		out.BindEntityStainOwner(arm,actor);
		return true;
	};
	Require(post(Domain::Campaign,0,GroundSurfaceMarkKind::Blood), "campaign stores its visible traces");
	const float preBody = regular.BuildBodyStainParams(arm).x;
	const float preWeapon = regular.BuildWeaponStainParams(arm).x;
	Require(preBody>0.f && preWeapon>0.f, "real cache binds CubeRig child");
	active=81;
	Require(castle.BuildBodyStainParams(arm).x==0.f, "battle starts without earlier campaign stains");
	Require(!post(Domain::CloudbreakPractice,0,GroundSurfaceMarkKind::Scorch), "unsigned battle mark is refused");
	Require(post(Domain::CloudbreakPractice,81,GroundSurfaceMarkKind::Blood), "current battle bleed");
	Require(post(Domain::CloudbreakPractice,81,GroundSurfaceMarkKind::ArcaneScorch), "current battle scorch");
	Require(castle.GetActiveGroundMarkCount()==2, "two distinct in-battle ground marks");
	Require(castle.BuildBodyStainParams(arm).x>0.f && castle.BuildWeaponStainParams(arm).x>0.f,
		"battle both body and weapon use their own owner state");
	active=0;
	castle.Reset();
	Require(!post(Domain::CloudbreakPractice,81,GroundSurfaceMarkKind::Blood), "late hit after return is not campaign");
	Require(regular.GetActiveGroundMarkCount()==1 && regular.BuildBodyStainParams(arm).x==preBody &&
		regular.BuildWeaponStainParams(arm).x==preWeapon, "return leaves original campaign stains intact");
	Require(castle.GetActiveGroundMarkCount()==0 && !castle.FindEntityStain(arm), "ground and aliases clear together");
	active=82;
	Require(!post(Domain::CloudbreakPractice,81,GroundSurfaceMarkKind::Blood), "old visit cannot draw in new round");
	Require(castle.GetActiveGroundMarkCount()==0 && castle.BuildBodyStainParams(arm).x==0.f, "rematch has no old stain");
	Require(post(Domain::CloudbreakPractice,82,GroundSurfaceMarkKind::Scorch), "rematch can create its own scorch");
	Require(castle.GetActiveGroundMarkCount()==1 && regular.GetActiveGroundMarkCount()==1, "stores stay independent");
	SurfaceMarkHistoryCursors cursors{14,99,203};
	Require(!cursors.Rebind(14) && cursors.blood==99 && cursors.presentation==203, "visits do not rewind the same world history");
	Require(cursors.Rebind(15) && cursors.blood==0 && cursors.presentation==0, "world rebind clears both cursors");
	std::puts("Cloudbreak surface stores: entry, return, duplicate actor IDs, delayed events and rematch passed (offline).");
}
