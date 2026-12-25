#pragma once

#include <DirectXMath.h>
#include <cmath>
#include <cstdint>
#include "CombatRosterEquipment.h"
#include "CharacterLonghaftWeapons.h"
#include "CharacterCloseArms.h"
#include "CharacterHeavyArms.h"

// Presentation selection does not mutate the player's saved equipment. The
// established second combat slot supplies its real bow while selected/shooting.
inline bool CombatShouldPresentBow(bool shooting, bool attacking, bool bowSelected) {
	return shooting || (!attacking && bowSelected);
}

enum class CombatRangedPoseFamily { Preserve, Archer, Mage };

inline constexpr uint32_t kCombatHeldEquipmentMask=0x7DFFu | kCombatHandAxe | kCombatBareHusk | isekai::character::longhaft::Mask |
	isekai::character::closearms::Mask | isekai::character::heavyarms::Selector;
inline constexpr bool CombatHasFreeHandWithSword(uint32_t presentedMask) {
	return isekai::character::closearms::ReadFamily(presentedMask & kCombatHeldEquipmentMask) == isekai::character::closearms::Family::FreeSword;
}

// Used only for a committed shooting/casting action. Loadout wins over the
// actor's original profession (e.g. a ranger reassigned as a field medic).
inline CombatRangedPoseFamily ResolveCombatRangedPoseFamily(uint32_t equipmentMask) {
	if ((equipmentMask & (0x8u | 0x40u | 0x80u)) != 0u) return CombatRangedPoseFamily::Mage;
	if ((equipmentMask & (0x4u | 0x20u)) != 0u) return CombatRangedPoseFamily::Archer;
	return CombatRangedPoseFamily::Preserve;
}

inline uint32_t CombatPresentedEquipmentMask(uint32_t savedMask, bool playerBowActive) {
	if (!playerBowActive) return savedMask;
	return (savedMask & ~kCombatHeldEquipmentMask) | ((savedMask & 0x20u) ? 0x20u : 0x4u);
}

inline bool CombatHasTwoHandedGreatSwordGrip(uint32_t presentedMask) {
	// A shield, offhand dagger, bow or staff already owns one of the hands.
	return (presentedMask & kCombatHeldEquipmentMask) == 0x10u;
}

struct CombatGreatSwordHandle {
	DirectX::XMFLOAT3 center = { 0.0f, -0.19f, 0.0f };
	DirectX::XMFLOAT3 size = { 0.16f, 0.48f, 0.16f };
	DirectX::XMFLOAT3 supportPalm = { 0.0f, -0.27f, 0.0f };
};

inline const CombatGreatSwordHandle& CombatGreatSwordHandleGeometry() {
	static const CombatGreatSwordHandle handle = {};
	return handle;
}

// Parts authored in character-root rest axes follow the same animated bone
// rotation delta in rendering and gameplay sampling (DirectX row vectors).
inline bool TryBuildCombatRootAuthoredAttachmentWorld(
	const DirectX::XMFLOAT4X4& currentModel,
	const DirectX::XMFLOAT4X4& referenceModel,
	float rigScale,
	DirectX::FXMMATRIX actorRoot,
	DirectX::XMMATRIX& output) {
	using namespace DirectX;
	output = XMMatrixIdentity();
	const XMMATRIX current = XMLoadFloat4x4(&currentModel);
	const XMMATRIX reference = XMLoadFloat4x4(&referenceModel);
	if (!std::isfinite(rigScale) || rigScale <= 0.0f || XMMatrixIsNaN(current) ||
		XMMatrixIsInfinite(current) || XMMatrixIsNaN(reference) || XMMatrixIsInfinite(reference) ||
		XMMatrixIsNaN(actorRoot) || XMMatrixIsInfinite(actorRoot)) return false;
	XMVECTOR scale, rotation, translation, referenceScale, referenceRotation, referenceTranslation;
	if (!XMMatrixDecompose(&scale, &rotation, &translation, current) ||
		!XMMatrixDecompose(&referenceScale, &referenceRotation, &referenceTranslation, reference)) return false;
	const XMMATRIX delta = XMMatrixRotationQuaternion(XMQuaternionInverse(XMQuaternionNormalize(referenceRotation))) *
		XMMatrixRotationQuaternion(XMQuaternionNormalize(rotation));
	output = delta * XMMatrixTranslation(currentModel._41, currentModel._42, currentModel._43) *
		XMMatrixScaling(rigScale, rigScale, rigScale) * actorRoot;
	return !XMMatrixIsNaN(output) && !XMMatrixIsInfinite(output);
}

struct CombatArrowGeometry {
	DirectX::XMFLOAT3 shaftCenter = { 0.0f, 0.0f, -0.02f };
	DirectX::XMFLOAT3 shaftSize = { 0.050f, 0.050f, 0.72f };
	DirectX::XMFLOAT3 tipCenter = { 0.0f, 0.0f, 0.42f };
	DirectX::XMFLOAT3 tipSize = { 0.090f, 0.090f, 0.16f };
	DirectX::XMFLOAT3 featherCenter = { 0.10f, 0.0f, -0.34f };
	DirectX::XMFLOAT3 featherSize = { 0.18f, 0.035f, 0.16f };
	// Arrow root is measured from the animated right wrist, in authored rest axes.
	DirectX::XMFLOAT3 nockedRoot = { 0.0f, 0.0f, 0.52f };
};

inline const CombatArrowGeometry& CombatArrowModelGeometry() {
	static const CombatArrowGeometry value = {};
	return value;
}

// Shape only: preserve the exact axial lengths and nock used by the animated
// hand, launch socket and sticking depth. Siege bolts and legacy units keep
// their existing silhouettes; this is the named adventurers' light arrow.
inline const CombatArrowGeometry& AdventurerArrowModelGeometry() {
	static const CombatArrowGeometry value = [] {
		CombatArrowGeometry shape = CombatArrowModelGeometry();
		shape.shaftSize.x = shape.shaftSize.y = .012f;
		shape.tipSize.x = shape.tipSize.y = .034f;
		shape.featherCenter.x = .026f;
		shape.featherSize.x = .046f;
		shape.featherSize.y = .006f;
		return shape;
	}();
	return value;
}

inline float CombatBowModelScale(uint32_t mask, bool eliteArcher) {
	return eliteArcher || (mask & 0x20u) != 0u ? 1.32f : 1.0f;
}

struct CombatStaffGeometry {
	float scale = 1.0f;
	DirectX::XMFLOAT3 emissionCenter = {};
};

inline CombatStaffGeometry CombatStaffModelGeometry(uint32_t mask) {
	const bool medical = (mask & (0x40u | 0x80u)) != 0u;
	const float scale = medical && (mask & 0x80u) != 0u ? 1.18f : 1.0f;
	return { scale, { 0.0f, medical ? 1.68f * scale : 1.62f, 0.02f } };
}

// Shared attachment frame for the held GLB, head sweep and emitter. The rear
// hand fixes translation. The lead hand fixes direction, never the asset scale.
// The returned residual lets visual QA reject a pose whose lead grip floats.
inline bool TryBuildHeavyWeaponWorld(const isekai::character::heavyarms::Gear& gear,
	const DirectX::XMFLOAT3& mainHand, const DirectX::XMFLOAT3& supportHand,
	const DirectX::XMFLOAT3& rollX, DirectX::XMFLOAT4X4& out) {
	using namespace DirectX;
	const auto main = XMLoadFloat3(&mainHand), support = XMLoadFloat3(&supportHand);
	const auto span = main-support;
	const float separation = XMVectorGetX(XMVector3Length(span));
	if (!std::isfinite(separation) || separation < .10f ||
		std::abs(separation-(gear.mainGrip-gear.supportGrip)) > .048f) return false;
	const auto y = span/separation;
	const auto gripX = XMLoadFloat3(&rollX);
	const auto projected = gripX-y*XMVectorGetX(XMVector3Dot(gripX,y));
	const float rollLength = XMVectorGetX(XMVector3LengthSq(projected));
	if (!std::isfinite(rollLength) || rollLength < .50f) return false;
	const auto x = XMVector3Normalize(projected), z = XMVector3Cross(x,y);
	const auto origin = main-y*gear.mainGrip;
	const XMMATRIX frame(XMVectorSetW(x,0.f), XMVectorSetW(y,0.f), XMVectorSetW(z,0.f), XMVectorSetW(origin,1.f));
	if (XMMatrixIsNaN(frame) || XMMatrixIsInfinite(frame)) return false;
	XMStoreFloat4x4(&out,frame);
	return true;
}

inline bool TryBuildLonghaftWeaponWorld(const isekai::character::longhaft::RigidAsset& asset,
	const DirectX::XMFLOAT3& rearPalm, const DirectX::XMFLOAT3& leadPalm,
	const DirectX::XMFLOAT3& upReference, DirectX::XMFLOAT4X4& output, float& leadResidual) {
	using namespace DirectX;
	const auto rear = XMLoadFloat3(&rearPalm), lead = XMLoadFloat3(&leadPalm);
	const auto axis = XMVectorSubtract(lead, rear);
	const float separation = XMVectorGetX(XMVector3Length(axis));
	if (!std::isfinite(separation) || separation < .10f) return false;
	const auto y = axis / separation;
	auto side = XMVector3Cross(y, XMLoadFloat3(&upReference));
	float sideSq = XMVectorGetX(XMVector3LengthSq(side));
	if (!std::isfinite(sideSq)) return false;
	if (sideSq < .001f) {
		// A planted upright staff must still have a stable rigid frame.
		const auto fallback = std::abs(XMVectorGetZ(y)) < .80f ? XMVectorSet(0,0,1,0) : XMVectorSet(1,0,0,0);
		side = XMVector3Cross(y, fallback);
	}
	const auto x = XMVector3Normalize(side), z = XMVector3Cross(x, y);
	const auto origin = rear - y * asset.rearGripY;
	const XMMATRIX frame(XMVectorSetW(x,0.f), XMVectorSetW(y,0.f), XMVectorSetW(z,0.f), XMVectorSetW(origin,1.f));
	if (XMMatrixIsNaN(frame) || XMMatrixIsInfinite(frame)) return false;
	leadResidual = std::abs(separation - (asset.leadGripY - asset.rearGripY));
	XMStoreFloat4x4(&output, frame);
	return true;
}

// Meter-space blade geometry shared by the visible compound weapon and its
// combat/VFX sockets. Endpoints are derived from these same mesh extents.
struct CombatWeaponBladeGeometry {
	DirectX::XMFLOAT3 lowerCenter;
	DirectX::XMFLOAT3 lowerSize;
	DirectX::XMFLOAT3 upperCenter;
	DirectX::XMFLOAT3 upperSize;
	DirectX::XMFLOAT3 tipCenter;
	DirectX::XMFLOAT3 tipSize;
	float sweepRadius;

	DirectX::XMFLOAT3 Base() const {
		return { lowerCenter.x, lowerCenter.y - lowerSize.y * 0.5f, lowerCenter.z };
	}
	DirectX::XMFLOAT3 Tip() const {
		return { tipCenter.x, tipCenter.y + tipSize.y * 0.5f, tipCenter.z };
	}
};

inline const CombatWeaponBladeGeometry& CombatSwordBladeGeometry() {
	static const CombatWeaponBladeGeometry value = {
		{ 0.0f, 0.42f, 0.0f }, { 0.15f, 0.70f, 0.10f },
		{ 0.0f, 0.91f, 0.0f }, { 0.12f, 0.56f, 0.09f },
		{ 0.0f, 1.23f, 0.0f }, { 0.18f, 0.30f, 0.11f }, 0.09f
	};
	return value;
}

// Only the crescent edge deals damage. Do not treat the wooden haft as a
// metre-long sword collider. These three connected masses are drawn verbatim.
inline const CombatWeaponBladeGeometry& CombatAxeEdgeGeometry() {
	static const CombatWeaponBladeGeometry edge = {
		{ .24f,.68f,0.f }, { .13f,.30f,.13f },
		{ .12f,.80f,0.f }, { .30f,.20f,.17f },
		{ .25f,.90f,0.f }, { .12f,.19f,.13f }, .105f
	};
	return edge;
}

inline CombatWeaponBladeGeometry CombatRelicBladeGeometry(bool scarred) {
	return {
		{ scarred ? 0.04f : 0.0f, 0.58f, 0.0f }, { 0.20f, 0.78f, 0.12f },
		{ scarred ? -0.035f : 0.0f, 1.21f, 0.0f }, { 0.16f, 0.55f, 0.10f },
		{ scarred ? 0.025f : 0.0f, 1.55f, 0.0f }, { 0.24f, 0.34f, 0.13f }, 0.12f
	};
}

inline const CombatWeaponBladeGeometry& CombatGreatSwordBladeGeometry() {
	static const CombatWeaponBladeGeometry value = {
		{ 0.0f, 0.50f, 0.0f }, { 0.20f, 0.86f, 0.13f },
		{ 0.0f, 1.29f, 0.0f }, { 0.16f, 0.82f, 0.11f },
		{ 0.0f, 1.77f, 0.0f }, { 0.24f, 0.36f, 0.13f }, 0.12f
	};
	return value;
}

inline CombatWeaponBladeGeometry CombatDaggerBladeGeometry(float scale) {
	return {
		{ 0.0f, 0.34f * scale, 0.0f }, { 0.10f * scale, 0.56f * scale, 0.07f * scale },
		{}, {},
		{ 0.0f, 0.66f * scale, 0.0f }, { 0.14f * scale, 0.20f * scale, 0.08f * scale }, 0.07f * scale
	};
}
