#pragma once

#include "CubeRigFootPlant.h"
#include "IsekaiCastleLadderArt.h"

namespace isekai::character {

struct CubeRigLadderArtFrame {
	unsigned lane = 0;
	IsekaiCastleMap::Point deviceFoot{};
	float devicePitch = 0.f;
	float routeFootY = 0.f, routeCrestY = 0.f;
};
struct CubeRigLadderContacts {
	// Left hand, right hand, left boot, right boot. Values are world metres.
	std::array<DirectX::XMFLOAT3, 4> points{};
	float weight = 0.f;
};

inline float LadderEase(float t) {
	t = std::clamp(t, 0.f, 1.f);
	return t * t * (3.f - 2.f * t);
}

// Each pair rests on a rung, then transfers. Reversing actual travel also
// reverses the cycle; a blocked actor's hands/boots do not shuffle on a clock.
inline float LadderContactRung(float coordinate) {
	coordinate = std::clamp(coordinate, 0.f, 14.f);
	const float rung = std::floor(coordinate);
	return rung + LadderEase((coordinate - rung - .52f) / .48f);
}

inline CubeRigLadderContacts SampleCubeRigLadderContacts(const CubeRigLadderArtFrame& frame,
	DirectX::XMFLOAT3 feet, float bodyScale) {
	using namespace IsekaiCastleMap;
	if (frame.lane >= kClimbingRoutes.size() || !FiniteLadderArt(frame.deviceFoot) ||
		!FiniteLadderArt({feet.x, feet.y, feet.z}) || !std::isfinite(frame.devicePitch) ||
		!std::isfinite(bodyScale) || bodyScale <= 0.f ||
		!std::isfinite(frame.routeFootY) || !std::isfinite(frame.routeCrestY) || frame.routeCrestY <= frame.routeFootY) return {};
	std::array<Point, 15> rungs{};
	std::size_t count = 0;
	const float s = std::sin(frame.devicePitch), c = std::cos(frame.devicePitch);
	VisitLadderTimber(frame.lane, frame.deviceFoot, 1.f, [&](const LadderBeam& b) {
		if (b.rail || count == rungs.size()) return;
		const auto at = LadderArtScale(LadderArtAdd(b.a, b.b), .5f);
		const auto delta = LadderArtDelta(at, frame.deviceFoot);
		rungs[count++] = LadderArtAdd(frame.deviceFoot, {delta.x, delta.y*c - delta.z*s, delta.y*s + delta.z*c});
	});
	if (count != rungs.size() || std::abs(feet.x - frame.deviceFoot.x) > 1.f) return {};
	const float rise = (rungs.back().y - rungs.front().y) / 14.f;
	if (!std::isfinite(rise) || rise <= .01f) return {};
	const float weight = LadderEase((std::min)(feet.y - frame.routeFootY, frame.routeCrestY - feet.y) / (.70f*rise));
	if (weight <= 0.f) return {};
	const float sample = (feet.y - rungs.front().y) / rise;
	const float facing = rungs.back().z >= rungs.front().z ? 1.f : -1.f;
	CubeRigLadderContacts out{};
	out.weight = weight;
	for (std::size_t i = 0; i < out.points.size(); ++i) {
		const bool hand = i < 2;
		const bool right = (i & 1u) != 0u;
		const float station = LadderContactRung(sample + (hand ? 1.20f*bodyScale/rise : .09f) +
			((right == hand) ? .50f : 0.f));
		const auto bottom = static_cast<std::size_t>(station);
		const auto top = (std::min)(bottom + 1, rungs.size() - 1);
		const auto p = LadderArtAdd(rungs[bottom], LadderArtScale(LadderArtDelta(rungs[top], rungs[bottom]),
			station - static_cast<float>(bottom)));
		// Palm and sole touch the approach face/top rather than the beam centre.
		out.points[i] = {std::clamp(feet.x + (right ? 1.f : -1.f) * (hand ? .24f : .16f)*bodyScale,
			frame.deviceFoot.x-1.04f, frame.deviceFoot.x+1.04f), p.y + (hand ? 0.f : .085f*bodyScale),
			p.z - facing * (hand ? .08f : .13f*bodyScale)};
	}
	return out;
}

inline bool SolveCubeRigLadderLimb(DirectX::XMFLOAT4X4& root, DirectX::XMFLOAT4X4& joint,
	DirectX::XMFLOAT4X4& tip, DirectX::XMFLOAT3 target, float weight) {
	using namespace DirectX;
	const XMFLOAT3 start{root._41,root._42,root._43}, mid{joint._41,joint._42,joint._43}, end{tip._41,tip._42,tip._43};
	XMFLOAT3 nextMid{}, nextEnd{};
	XMFLOAT4X4 nextRoot{}, nextJoint{};
	if (!TrySolveFootPlantLeg(start, mid, end, target, weight, nextMid, nextEnd) ||
		!RotateFootPlantBone(root, mid, start, nextMid, nextRoot) ||
		!RotateFootPlantBone(joint, end, nextMid, nextEnd, nextJoint)) return false;
	root = nextRoot;
	joint = nextJoint;
	tip._41 = nextEnd.x; tip._42 = nextEnd.y; tip._43 = nextEnd.z;
	return true;
}

} // namespace isekai::character
