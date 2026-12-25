#pragma once

#include "IsekaiCastleWorkMarch.h"

namespace IsekaiMistbankLadderCarry {
using namespace IsekaiCastleMap;

enum class State { Unchecked, Ready, Blocked };
struct Receipt {
	State state=State::Unchecked;
	RamRouteFault fault=RamRouteFault::None;
	float firstZ=kLadderStagingZ;
	std::uint64_t owner=0;
	unsigned supported=0;
};

inline std::optional<WorkTrackPose> CarryPose(std::size_t lane,float z) {
	if (lane>=kClimbingRoutes.size() || !(z>=kLadderStagingZ && z<=kClimbingRoutes[lane].foot.z)) return {};
	const auto foot=kClimbingRoutes[lane].foot;
	const auto result=MarchPose(foot.x,z,kLadderTrack);
	// Raising uses a fixed hinge at the authored wall-foot. Do not carry a
	// mismatched pitch or root height across that change of authority.
	if (result && z==foot.z &&
		(std::fabs(result->feet.y-foot.y)>.022f || std::fabs(result->pitch)>.002f)) return {};
	return result;
}
inline std::optional<WorkTrackPose> NextCarryPose(std::size_t lane,Point current,float dt) {
	if (lane>=kClimbingRoutes.size() || !std::isfinite(current.y) || !std::isfinite(current.x) ||
		!(std::isfinite(dt) && dt>0.f) || std::fabs(current.x-kClimbingRoutes[lane].foot.x)>.002f ||
		!(current.z>=kLadderStagingZ && current.z<kClimbingRoutes[lane].foot.z)) return {};
	return CarryPose(lane,(std::min)(kClimbingRoutes[lane].foot.z,current.z+kLadderMarchMetersPerSecond*(std::min)(dt,.10f)));
}
inline Bounds Hull(const WorkTrackPose& pose) {
	return MarchHull(pose.feet,pose.pitch,{0.f,kLadderCarryHalfY,kLadderCarryCenterZ},
		{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ});
}

// This is an engineering offer, not a published climb. Sample the exact
// carry recipe and sweep from the camp between consecutive supported poses.
template<class Grounded,class FirstSolid>
Receipt Inspect(std::size_t lane,Grounded&& grounded,FirstSolid&& firstSolid) {
	Receipt r{State::Blocked,RamRouteFault::AuthoredPose};
	if (lane>=kClimbingRoutes.size()) return r;
	const float end=kClimbingRoutes[lane].foot.z;
	constexpr float step=kFieldSpacing*.25f;
	std::optional<WorkTrackPose> prior;
	for (float z=kLadderStagingZ;;z=(std::min)(z+step,end)) {
		r.firstZ=z;
		const auto pose=CarryPose(lane,z);
		if (!pose) { r.fault=RamRouteFault::AuthoredPose; return r; }
		if (!grounded(*pose)) { r.fault=RamRouteFault::Ground; return r; }
		++r.supported;
		if (prior && (r.owner=firstSolid(*prior,*pose))) { r.fault=RamRouteFault::Solid; return r; }
		if (z==end) break;
		prior=pose;
	}
	r.state=State::Ready;
	r.fault=RamRouteFault::None;
	return r;
}
}
