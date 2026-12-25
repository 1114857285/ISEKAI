#include "../../CombatScopedProjectileOrder.h"

#include <cstdio>
#include <limits>

using namespace CombatScopedProjectileOrder;

int main() {
	int checks=0;
	const auto check=[&](bool correct,const char* name) {
		++checks;
		if (!correct) std::fprintf(stderr,"case %d failed: %s\n",checks,name);
		return correct;
	};
	constexpr VisitStamp live{10,4};
	constexpr ReleaseStamp released{live,8}; // Round and visit numbers need not coincide.
	constexpr ReleaseStamp ordinary{};
	if (!check(FlightBelongsToVisit(ordinary,{}),"ordinary projectile survives campaign") ||
		!check(FlightBelongsToVisit(ordinary,live),"ordinary projectile survives in siege") ||
		!check(FlightBelongsToVisit(released,live),"correct visit preserves normal flight") ||
		!check(!FlightBelongsToVisit(released,{10,5}),"new visit rejects old released projectile") ||
		!check(!FlightBelongsToVisit(released,{11,4}),"new world rejects reused visit ID") ||
		!check(!FlightBelongsToVisit(released,{10,0}),"return to campaign retires old projectile") ||
		!check(!FlightBelongsToVisit({live,0},live),"incomplete release is not ordinary") ||
		!check(!FlightBelongsToVisit({{0,4},8},live),"release needs an owner world") ||
		!check(!FlightBelongsToVisit({{10,0},8},live),"release needs an owner visit") ||
		!check(AuthorizesWorldCommit(released,live,8,true),"same owner and confirmed round permit native commit") ||
		!check(!AuthorizesWorldCommit(released,{10,5},8,true),"same round alone cannot permit commit") ||
		!check(!AuthorizesWorldCommit(ordinary,live,8,true),"ordinary release cannot borrow a siege permit") ||
		!check(!AuthorizesWorldCommit(released,live,4,true),"visit number is not a round authorization") ||
		!check(!AuthorizesWorldCommit(released,live,8,false),"unpublished or wrong physics cannot commit") ||
		!check(SelectSplash(false,false)==Splash::Legacy,"ordinary effects unaffected") ||
		!check(SelectSplash(true,false)==Splash::None,"rejected siege hit never falls through to normal splash") ||
		!check(SelectSplash(true,true)==Splash::VisitOnly,"confirmed siege ground burst restricted to visit") ||
		!check(!ExtraIsFirst(4.999f,6.f,true,5.f),"native collision wins ties") ||
		!check(!ExtraIsFirst(6.1f,6.f,false,0.f),"scoped collision cannot go beyond the segment") ||
		!check(!ExtraIsFirst(std::numeric_limits<float>::quiet_NaN(),6.f,false,0.f),"invalid hit cannot win") ||
		!check(ExtraIsFirst(4.9f,6.f,true,5.f),"valid ladder timber can be hit first"))
		return 1;
	std::printf("%d deterministic projectile visit/order cases passed (no runtime scene).\n",checks);
}
