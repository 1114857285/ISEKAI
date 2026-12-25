#include "../../AdventurerActionTransition.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
void check(bool value, const char* name) {
	if (value) return;
	std::fprintf(stderr,"WayfarerSwordHandoff: %s\n",name);
	std::abort();
}
}

int main() {
	using namespace isekai::adventurer;
	constexpr float duration=.88f, startup=.30f, active=.11f;
	check(ChainedSwordEntryWeight(0.f,duration,startup,active)==1.f,"retain the actual outgoing pose at the switch");
	check(std::abs(ChainedSwordEntryWeight(.15f,duration,startup,active)-.5f)<1e-6f,"smooth prep only");
	float previous=1.f;
	for (unsigned i=0; i<=1200; ++i) {
		float t=i/1200.f;
		const float w=ChainedSwordEntryWeight(t,duration,startup,active);
		check(w >= 0.f && w <= previous,"bounded monotonically decreasing weight");
		check(t<startup || w==0.f,"contact and subsequent phases are exact");
		previous=w;
	}
	check(ChainedSwordEntryWeight(startup,duration,startup,active)==0.f,"first contact sample is exact");
	check(ChainedSwordEntryWeight(-.001f,duration,startup,active)==0.f,"negative time rejected");
	check(ChainedSwordEntryWeight(.01f,duration,startup,.72f)==0.f,"invalid action window rejected");
	check(ChainedSwordEntryWeight(.01f,duration,0.f,active)==0.f,"no startup is not a new delay");
	check(ChainedSwordEntryWeight(std::numeric_limits<float>::quiet_NaN(),duration,startup,active)==0.f,"nonfinite time rejected");
	check(IsDirectSwordPoseHandoff(21,0,22,false,100,101),"direct confirmed next action accepts preceding frame");
	check(IsDirectSwordPoseHandoff(21,22,22,false,101,102),"same incoming action may continue blending");
	check(!IsDirectSwordPoseHandoff(21,22,23,false,101,102),"a consumed source cannot leak into a new action");
	check(!IsDirectSwordPoseHandoff(21,0,23,false,100,101),"intervening action excludes link");
	check(!IsDirectSwordPoseHandoff(21,0,22,false,100,102),"stale frame excludes link");
	check(!IsDirectSwordPoseHandoff(21,0,22,false,101,100),"reset frame excludes link");
	check(IsDirectSwordPoseHandoff(0,0,1,true,100,100),"the ordinary raised guard remains its own source");
	check(!IsDirectSwordPoseHandoff(0,0,1,false,100,100),"without a real source there is no link");
	std::puts("WayfarerSwordHandoff: boundary cases and 1201 weight steps passed");
}
