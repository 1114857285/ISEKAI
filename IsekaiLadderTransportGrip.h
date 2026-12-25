#pragma once

#include "IsekaiRamTransportHandle.h"

namespace IsekaiLadderTransportGrip {
using IsekaiCastleMap::Point;
using DirectX::XMFLOAT3;
using DirectX::XMFLOAT4X4;

// Art-only grips on the city carrying rack. They disappear with the rack
// after raising; neither the ladder collider nor the crew seats read them.
inline constexpr float kRailX=1.11f, kRailY=.17f;
inline constexpr float kBarY=1.31f, kBarZ=IsekaiCastleMap::kLadderCrewZ+.40f;
inline constexpr float kBarHalf=.32f, kPalmHalf=.23f, kBarDiameter=.071f;
using Palms=std::array<XMFLOAT4X4,2>;
struct Grip { XMFLOAT3 anchor,stanchionTop; std::array<XMFLOAT3,2> ends; Palms palms; };

inline Grip At(Point origin,float pitch,std::size_t seat) {
	using namespace DirectX;
	const float side=seat==0 ? -1.f : 1.f;
	const float x=side*IsekaiCastleMap::kLadderCrewX;
	const auto rack=XMMatrixRotationX(pitch)*XMMatrixTranslation(origin.x,origin.y,origin.z);
	const auto toWorld=[&](float x,float y,float z) {
		XMFLOAT3 out{};
		XMStoreFloat3(&out,XMVector3TransformCoord(XMVectorSet(x,y,z,1.f),rack));
		return out;
	};
	Grip frame{};
	frame.anchor=toWorld(side*kRailX,kRailY,kBarZ);
	frame.stanchionTop=toWorld(x,kBarY,kBarZ);
	for (std::size_t hand=0;hand<2;++hand) {
		const float offset=hand==0 ? -1.f : 1.f;
		frame.ends[hand]=toWorld(x+offset*kBarHalf,kBarY,kBarZ);
		XMStoreFloat4x4(&frame.palms[hand],XMMatrixRotationZ(-XM_PIDIV2)*
			XMMatrixTranslation(x+offset*kPalmHalf,kBarY,kBarZ)*rack);
	}
	return frame;
}

// This is per fixed-step evidence, not a cue inferred from a planned pose.
struct AdvanceWitness {
	bool active=false;
	void BeginStep() { active=false; }
	void Published(float before,float after) { active=std::isfinite(before) && std::isfinite(after) && after>before; }
	bool Allows(bool advancing,bool intact,bool twoCrewOnPost,float raise) const {
		return active && advancing && intact && twoCrewOnPost && raise==0.f;
	}
};
}
