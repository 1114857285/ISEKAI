#include "../../CubeRigLadderPose.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace DirectX;
using namespace isekai::character;

namespace {
unsigned checks = 0;
void Check(bool condition, const char* message) {
	++checks;
	if (!condition) { std::fprintf(stderr,"FAIL: %s\n",message); std::exit(1); }
}
float Distance(XMFLOAT3 a,XMFLOAT3 b) {
	return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z);
}
XMFLOAT3 Position(const XMFLOAT4X4& m) { return {m._41,m._42,m._43}; }
}

int main() {
	using namespace IsekaiCastleMap;
	for (unsigned lane=0;lane<kClimbingRoutes.size();++lane) {
		const auto& route=kClimbingRoutes[lane];
		const Point renderedOrigin{route.foot.x+730.f,route.foot.y,route.foot.z-480.f};
		for (const float channel : {-.55f,.55f}) {
			const auto delta = LadderArtTipDelta(lane,1.f);
			const CubeRigLadderArtFrame frame{lane,renderedOrigin,0.f,renderedOrigin.y,renderedOrigin.y+delta.y};
			const float rungRise=delta.y/16.f;
			const XMFLOAT3 feet{renderedOrigin.x+channel,renderedOrigin.y+.17f+6.f*rungRise,renderedOrigin.z+2.f};
			const auto held=SampleCubeRigLadderContacts(frame,feet,1.f);
			Check(held.weight==1.f,"both real channels have a sustained interior climb phase");
			Check(held.points[0].x<feet.x && held.points[1].x>feet.x,"hands remain inside the real channel");
			Check(held.points[0].y>held.points[2].y&&held.points[1].y>held.points[3].y,"hands above boots, same actor");
			Check(Distance(held.points[0],SampleCubeRigLadderContacts(frame,feet,1.f).points[0])==0.f,
				"a blocked actor must not cycle away from the rung");
			const auto other=SampleCubeRigLadderContacts(frame,{feet.x+2.f,feet.y,feet.z},1.f);
			Check(other.weight==0.f,"never sample a nearby unit outside the lane");
			const auto start=SampleCubeRigLadderContacts(frame,{feet.x,renderedOrigin.y,feet.z},1.f);
			const auto exit=SampleCubeRigLadderContacts(frame,{feet.x,frame.routeCrestY,feet.z},1.f);
			const auto nearExit=SampleCubeRigLadderContacts(frame,{feet.x,frame.routeCrestY-.15f*rungRise,feet.z},1.f);
			Check(start.weight==0.f&&exit.weight==0.f&&nearExit.weight>0.f&&nearExit.weight<.25f,
				"ease directly out to the authoritative crest, not beyond the transition");
			const auto samples=[&](float t) {
				return SampleCubeRigLadderContacts(frame,{feet.x,feet.y+t*rungRise,feet.z},1.f);
			};
			const auto low=samples(.05f),mid=samples(.30f),high=samples(.88f);
			Check(std::abs(mid.points[2].y-low.points[2].y)>1.e-4f&&mid.points[3].y==low.points[3].y,
				"diagonal hand/boot pairs alternate instead of moving in lockstep");
			for(unsigned i=0;i<4;++i) Check(high.points[i].y>=low.points[i].y,
				"ascending and descending traverse the same monotonic rung path in reverse");
			const auto a=samples(.99999f),b=samples(1.00001f);
			for(unsigned i=0;i<4;++i) Check(Distance(a.points[i],b.points[i])<.001f,
				"passing a rung boundary does not teleport a limb");
		}
	}
	const auto invalid=SampleCubeRigLadderContacts({99,{0,0,0},0.f,0.f,6.f},{0,2,0},1.f);
	const auto poison=SampleCubeRigLadderContacts({0,{0,0,0},0.f,0.f,6.f},{0,2,0},std::numeric_limits<float>::quiet_NaN());
	Check(invalid.weight==0.f&&poison.weight==0.f,"invalid ladder and rig data reject before IK");
	for (const XMFLOAT3 target : {XMFLOAT3{.2f,1.6f,.3f}, XMFLOAT3{.7f,2.2f,.9f}}) {
		XMFLOAT4X4 bone{},mid{},end{};
		XMStoreFloat4x4(&bone,XMMatrixTranslation(.22f,1.34f,0));
		XMStoreFloat4x4(&mid,XMMatrixTranslation(.24f,.99f,.04f));
		XMStoreFloat4x4(&end,XMMatrixTranslation(.26f,.66f,.08f));
		const float upper=Distance(Position(bone),Position(mid)), lower=Distance(Position(mid),Position(end));
		Check(SolveCubeRigLadderLimb(bone,mid,end,target,1.f),"solve authored rigid limb using the shared two-bone solver");
		Check(std::abs(Distance(Position(bone),Position(mid))-upper)<.00001f&&
			std::abs(Distance(Position(mid),Position(end))-lower)<.00001f,"no stretching, including unreachable visual contacts");
		if (Distance(Position(bone),target)<upper+lower)
			Check(Distance(Position(end),target)<.00001f,"a reachable contact must be pinned");
	}
	std::printf("%u ladder art and rigid-limb checks passed; no gameplay scene ran.\n",checks);
}
