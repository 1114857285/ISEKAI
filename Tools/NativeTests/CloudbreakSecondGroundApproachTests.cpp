#include "../../IsekaiCastleBattleDirector.h"
#include "../../IsekaiCastleGroundAssaultApproach.h"

#include <cstdio>

// Author-policy test only. No game, controllers, meshes, or native collisions.
int main() {
	using namespace IsekaiCastleBattle;
	using namespace IsekaiCastleMap;
	unsigned checks=0, failures=0;
	const auto check=[&](bool pass,const char* description) {
		++checks;
		if (!pass) { ++failures; std::fprintf(stderr,"late opening: %s\n",description); }
	};
	const Approaches both{{false,false},true,true};
	const auto director=ReadBattleDirector({},AssaultRoutes{both,both},{});
	const Slot centre{Side::Attackers,Role::Assault,Zone::Gate,Formation::CoverLine,0,0,false};
	const Slot west{Side::Attackers,Role::Assault,Zone::West,Formation::CoverLine,0,48,false};
	for (const auto prior : {Approach::Gate,Approach::Rubble}) {
		const auto front=prior==Approach::Gate ? CourtFront::Gate : CourtFront::WestBreach;
		const Point atMouth{CourtFrontX(front),kCourtY,kFrontOuterZ+.10f};
		const Point staging{atMouth.x,atMouth.y,kAssaultApronAlignmentZ};
		const auto& file=prior==Approach::Gate ? west : centre;
		const auto alternate=prior==Approach::Gate ? Approach::Rubble : Approach::Gate;
		check(!MayRefreshGroundAssaultOrder(prior,false,true,staging),"other opening not newly verified");
		check(!MayRefreshGroundAssaultOrder(prior,true,false,staging),"airborne or interior actor is not eligible");
		check(!MayRefreshGroundAssaultOrder(prior,true,true,atMouth),"keep the occupied approach throat");
		check(MayRefreshGroundAssaultOrder(prior,true,true,staging),"refresh uncommitted exterior actor");
		check(director.EntryFor(file,prior,{})==prior,"preserving the token preserves its route");
		check(director.EntryFor(file,{},{})==alternate,"release lets the existing company routing use the alternate");
	}
	check(!MayRefreshGroundAssaultOrder(Approach::WestLadder,true,true,{kBreachX,kCourtY,kAssaultApronAlignmentZ}),
		"do not alter a ladder order");
	std::printf("Cloudbreak late opening policy: %u/%u. No engine scenario ran.\n",checks-failures,checks);
	return failures ? 1 : 0;
}
