#include "../../WayfarerSwordMotionHandoff.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

using namespace DirectX;
using namespace isekai::adventurer;

namespace {
void Require(bool ok,const char* text) {
	if (!ok) { std::fprintf(stderr,"Sword motion handoff: %s\n",text); std::abort(); }
}

SwordPoseJoints Pose(float shoulder) {
	SwordPoseJoints out;
	XMMATRIX parent=XMMatrixRotationY(.3f)*XMMatrixTranslation(.3f,1.4f,.1f);
	const char* keys[]={"Chest","RightClavicle","RightShoulder","RightElbow","RightWrist",
		"RightHandSocket","WeaponGrip","WeaponTip"};
	for (size_t i=0;i<std::size(keys);++i) {
		if (i>0) {
			auto rel=XMMatrixTranslation(.18f,0.f,0.f);
			if (i==2) rel=XMMatrixRotationY(shoulder)*rel;
			parent=rel*parent;
		}
		out.emplace_back(keys[i],XMFLOAT4X4{});
		XMStoreFloat4x4(&out.back().second,parent);
	}
	out.emplace_back("ShieldGrip",XMFLOAT4X4{});
	XMStoreFloat4x4(&out.back().second,XMMatrixTranslation(-.35f,1.2f,.22f));
	out.emplace_back("LeftFootSocket",XMFLOAT4X4{});
	XMStoreFloat4x4(&out.back().second,XMMatrixTranslation(-.2f,.05f,.25f));
	return out;
}
float ModelDistance(const XMFLOAT4X4& a,const XMFLOAT4X4& b) {
	float sum=0.f;
	for (size_t r=0;r<4;++r) for (size_t c=0;c<4;++c)
		sum+=(a.m[r][c]-b.m[r][c])*(a.m[r][c]-b.m[r][c]);
	return std::sqrt(sum);
}
}

int main() {
	constexpr float startup=.30f, active=.11f, duration=.88f, dt=1.f/60.f;
	Require(SwordRecoveryHistoryStep(100,101,.46f,.46f+dt)>.016f,"positive adjacent native clocks");
	Require(SwordRecoveryHistoryStep(100,102,.46f,.46f+2.f*dt)==0.f,"do not bridge skipped render frame");
	Require(SwordRecoveryHistoryStep(100,100,.46f,.46f+dt)==0.f,"no duplicated submission");
	Require(SwordRecoveryHistoryStep(100,101,.46f,.46f)==0.f,"freeze does not fabricate velocity");
	Require(SwordRecoveryHistoryStep(100,101,.46f,.57f)==0.f,"stalled render cannot make a speed sample");
	Require(SwordRecoveryHistoryStep(100,101,.46f,.30f)==0.f,"clock reset rejected");
	const auto weight=[&](float t){return SwordArmCarryFraction(t,duration,startup,active,dt);};
	Require(weight(0.f)==0.f && weight(.008f)>0.f,"position unchanged on first instant, carry on next");
	Require(std::abs(weight(1e-6f)/(1e-6f/dt)-1.f)<1e-3f,"initial derivative inherits old rotation rate");
	Require(weight(.10f)==0.f && weight(startup)==0.f && weight(duration)==0.f,"no carry beyond entry or into contact");
	Require(SwordArmCarryFraction(.01f,duration,startup,active,0.f)==0.f,"no history uses original shape");
	Require(SwordArmCarryFraction(.01f,duration,startup,active,std::numeric_limits<float>::quiet_NaN())==0.f,"failed clock uses original shape");
	for (int s=0;s<=1200;++s) {
		const float t=s/1200.f, w=weight(t);
		Require(w>=0.f && w<=1.f && (t<.10f || w==0.f),"bounded and zero across all combat phases");
	}
	auto prev=Pose(.15f), next=Pose(.35f), expected=Pose(.45f), tested=Pose(0.f);
	Require(ExtendWayfarerSwordArm(prev,next,.5f,tested),"finite parented arm extrapolates");
	for (size_t i=0;i<tested.size();++i)
		Require(ModelDistance(tested[i].second,expected[i].second)<3e-5f,"same rigid limb lengths and prop chain");
	for (const auto i : {0u,8u,9u})
		Require(std::memcmp(&tested[i].second,&next[i].second,sizeof(XMFLOAT4X4))==0,"chest, shield, support foot byte-identical");
	const auto held=tested;
	Require(!ExtendWayfarerSwordArm(Pose(-1.2f),next,.5f,tested),"abrupt pose flip does not make a velocity");
	auto wrong=prev;
	wrong[4].first="WrongWrist";
	Require(!ExtendWayfarerSwordArm(wrong,next,.5f,tested),"mismatched rig rejected");
	Require(!ExtendWayfarerSwordArm(prev,next,1.1f,tested),"extension no larger than one observed step");
	for (size_t i=0;i<tested.size();++i)
		Require(ModelDistance(tested[i].second,held[i].second)==0.f,"invalid input never leaks partial modification");
	std::puts("Wayfarer sword carry: native-clock gaps, 1201 phases, bounded rigid arm, unchanged shield and support foot passed");
}
