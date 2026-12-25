#pragma once

#include "CombatWeaponGeometry.h"
#include "CubeRigProfessionContact.h"

#include <string_view>

// Private bridge between a sampled high-detail armature and native combat.
// Matrices are the same canonical equipment frames submitted for rendering.
// This does not play animations, move an actor, or decide combat outcomes.
namespace isekai::adventurer {
inline constexpr const char* kSwordJoint = "WeaponGrip";
inline constexpr const char* kSwordPalm = "RightHandSocket";
inline constexpr const char* kShieldJoint = "ShieldGrip";
inline constexpr const char* kShieldPalm = "LeftHandSocket";
inline constexpr const char* kBowGripJoint = "LeftHandSocket";
inline constexpr const char* kBowDrawJoint = "RightHandSocket";

inline bool FinitePoint(const DirectX::XMFLOAT3& p) {
	return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

inline bool FiniteFrame(DirectX::FXMMATRIX frame) {
	return !DirectX::XMMatrixIsNaN(frame) && !DirectX::XMMatrixIsInfinite(frame);
}

inline bool SwordEdge(DirectX::FXMMATRIX swordWorld, float roleScale,
	DirectX::XMFLOAT3& base, DirectX::XMFLOAT3& tip, float& radius) {
	using namespace DirectX;
	if (!FiniteFrame(swordWorld) || !std::isfinite(roleScale) || roleScale <= 0.f) return false;
	const auto& blade = CombatSwordBladeGeometry();
	const auto localBase = blade.Base(), localTip = blade.Tip();
	XMStoreFloat3(&base, XMVector3TransformCoord(XMLoadFloat3(&localBase), swordWorld));
	XMStoreFloat3(&tip, XMVector3TransformCoord(XMLoadFloat3(&localTip), swordWorld));
	radius = blade.sweepRadius * roleScale;
	return FinitePoint(base) && FinitePoint(tip) &&
		XMVectorGetX(XMVector3LengthSq(XMLoadFloat3(&tip)-XMLoadFloat3(&base))) > 1.e-5f;
}

// The authoring marker controls orientation; the centre of the rigid hilt
// follows the named palm. Never reposition a limb to reach prop mesh origin.
inline void CenterHiltAtPalm(DirectX::XMMATRIX& frame, DirectX::FXMVECTOR palm, float localHiltY) {
	using namespace DirectX;
	frame.r[3] = XMVectorSetW(palm - frame.r[1] * localHiltY,1.f);
}

inline bool SeatShieldOnPalm(DirectX::XMMATRIX& plate, DirectX::FXMVECTOR palm,
	DirectX::FXMMATRIX actor, float gripDepth, bool raised, float preparingGuardWeight = 0.f) {
	using namespace DirectX;
	if (!FiniteFrame(plate) || !FiniteFrame(actor) || !std::isfinite(gripDepth)) return false;
	const auto heading = XMVectorSet(XMVectorGetX(actor.r[2]),0.f,XMVectorGetZ(actor.r[2]),0.f);
	if (XMVectorGetX(XMVector3LengthSq(heading)) < 1.e-5f) return false;
	const auto forward = XMVector3Normalize(heading);
	const auto right = XMVector3Cross(g_XMIdentityR1,forward);
	auto normal = forward;
	if (!raised) {
		// At rest the carried shield may sway with a moving arm but is still
		// hanging beside the body. The deform socket supplies only small yaw
		// and pitch cues, never the shield's up/forward axes or a flip.
		const auto authored = XMVector3Normalize(plate.r[2]);
		const float carried = 1.f - std::clamp(preparingGuardWeight,0.f,1.f);
		const float yaw = .32f * XMVectorGetX(XMVector3Dot(authored,right)) * carried;
		const float pitch = .14f * XMVectorGetY(authored) * carried;
		normal = XMVector3Normalize(forward + right*yaw + g_XMIdentityR1*pitch);
	}
	plate.r[2] = normal;
	plate.r[0] = XMVector3Normalize(XMVector3Cross(g_XMIdentityR1,normal));
	plate.r[1] = XMVector3Cross(normal,plate.r[0]);
	plate.r[3] = XMVectorSetW(palm - plate.r[2] * gripDepth,1.f);
	return FiniteFrame(plate);
}

// BowAimWalk is also the uncommitted walk stance on this rig. The moving
// free hand is not a sighting anchor until a shooting clip owns it.
inline constexpr bool BowDrawClipHoldsArrow(std::string_view clip) {
	return clip == "BowDraw" || clip == "BowOverdraw";
}
inline constexpr bool BowUsesHandAim(std::string_view clip) {
	return BowDrawClipHoldsArrow(clip) || clip == "BowRelease";
}

// The lowest audited BowRun grip is about .68 m; a vertical .74 m lower
// limb would graze the floor. A fixed forward pitch keeps that limb clear
// without the free hand or a per-frame ground clamp driving the weapon.
inline constexpr float BowCarryPitch(std::string_view clip) {
	return clip == "BowRun" ? DirectX::XM_PI/9.f : 0.f;
}

// Wrist twist and arrow aim are separate. A committed shot can use both
// authored hands; the carried bow uses actor forward instead. The equipment
// frame's translation remains exactly on the bow-hand socket in both cases.
inline bool BuildUprightBowGrip(DirectX::XMMATRIX& bow, DirectX::FXMVECTOR nock,
	DirectX::FXMMATRIX actor, bool useHandAim = true, float carryPitch = 0.f) {
	using namespace DirectX;
	if (!FiniteFrame(bow) || !FiniteFrame(actor)) return false;
	const auto actorForward = XMVector3Normalize(actor.r[2]);
	XMVECTOR z = actorForward;
	if (useHandAim) {
		const auto aim = XMVectorSetW(bow.r[3] - nock,0.f);
		const float aimLength = XMVectorGetX(XMVector3LengthSq(aim));
		if (!std::isfinite(aimLength)) return false;
		if (aimLength > 1.e-5f && XMVectorGetX(XMVector3Dot(aim,actorForward)) > 0.f)
			z = XMVector3Normalize(aim);
	}
	const auto side = XMVector3Cross(actor.r[1],z);
	const auto x = XMVectorGetX(XMVector3LengthSq(side)) > 1.e-6f
		? XMVector3Normalize(side) : XMVector3Normalize(actor.r[0]);
	if (XMVectorGetX(XMVector3LengthSq(z)) < .9f || XMVectorGetX(XMVector3LengthSq(x)) < .9f) return false;
	const auto up = XMVector3Normalize(XMVector3Cross(z,x));
	bow.r[0] = XMVectorSetW(x,0.f);
	bow.r[1] = XMVectorSetW(up,0.f);
	bow.r[2] = XMVectorSetW(z,0.f);
	if (!useHandAim && carryPitch != 0.f) {
		if (!std::isfinite(carryPitch)) return false;
		float sine = 0.f, cosine = 1.f;
		XMScalarSinCos(&sine,&cosine,carryPitch);
		bow.r[1] = XMVectorSetW(up*cosine+z*sine,0.f);
		bow.r[2] = XMVectorSetW(z*cosine-up*sine,0.f);
	}
	return FiniteFrame(bow);
}

// Reaching for an arrow is not the same as seating it. The rigid shaft must
// bridge the hand-to-shelf gap with the head clear; keep an unseated string
// relaxed on the bow rather than pulling the player's other hand to it.
inline float BowStringSeatWeight(float handToShelf, float arrowScale, float requested) {
	if (!std::isfinite(handToShelf) || !std::isfinite(arrowScale) || !std::isfinite(requested) ||
		handToShelf < 0.f || arrowScale <= 0.f) return 0.f;
	const auto& arrow = CombatArrowModelGeometry();
	const float shaftRear = arrow.shaftCenter.z - .5f * arrow.shaftSize.z;
	const float usableSpan = (arrow.tipCenter.z - shaftRear) * arrowScale;
	const float clearance = arrow.tipSize.z * arrowScale;
	return std::clamp(requested,0.f,1.f) * std::clamp((usableSpan - handToShelf) / clearance,0.f,1.f);
}

inline bool BowShelfAndDirection(DirectX::FXMMATRIX bowWorld, DirectX::CXMMATRIX drawWorld,
	DirectX::CXMMATRIX actorWorld, float bowScale, DirectX::XMFLOAT3& shelf, DirectX::XMFLOAT3& forward) {
	using namespace DirectX;
	if (!FiniteFrame(bowWorld) || !FiniteFrame(drawWorld) || !FiniteFrame(actorWorld) ||
		!std::isfinite(bowScale) || bowScale <= 0.f ||
		XMVectorGetX(XMVector3LengthSq(bowWorld.r[0])) <= 1.e-5f ||
		XMVectorGetX(XMVector3LengthSq(bowWorld.r[1])) <= 1.e-5f) return false;
	const auto opening = CubeMesh::Contact::BowWindow(bowWorld.r[3], bowWorld, bowScale);
	const auto actorForward = XMVector3Normalize(actorWorld.r[2]);
	if (XMVectorGetX(XMVector3LengthSq(actorForward)) <= 1.e-5f) return false;
	const auto stringToShelf = opening - drawWorld.r[3];
	const float spanSquared = XMVectorGetX(XMVector3LengthSq(stringToShelf));
	const auto ray = spanSquared > 1.e-4f ? XMVector3Normalize(stringToShelf) : actorForward;
	// Aim uses the actual nock and shelf when their ray is outward. If the hands
	// momentarily coincide during recovery, don't point the projectile back
	// through the archer; aiming itself is still owned by the native action.
	const auto axis = XMVectorGetX(XMVector3Dot(ray, actorForward)) > 0.f ? ray : actorForward;
	XMStoreFloat3(&shelf, opening);
	XMStoreFloat3(&forward, axis);
	return FinitePoint(shelf) && FinitePoint(forward);
}
} // namespace isekai::adventurer
