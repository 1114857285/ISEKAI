#pragma once

#include "CombatWeaponGeometry.h"
#include "PrimitiveMeshFactory.h"

namespace isekai::adventurer {

// The old root-local visual recipe is centered ahead of the wrist. A socket
// already positioned at the grip center subtracts this offset before placement.
inline constexpr DirectX::XMFLOAT3 kLegacyBowGripCenter = { 0.03f, 0.0f, 0.12f };

enum class BowBendPlane { Legacy, Arrow };

template<class Palette, class Append>
void EmitBowVisual(const Palette& palette, float bowScale, Append&& append,
	BowBendPlane plane = BowBendPlane::Legacy) {
	using DirectX::XMFLOAT3;
	constexpr auto cylinder = PrimitiveMeshKind::Cylinder;
	const float side = -0.13f * bowScale;
	const float rise = 0.36f * bowScale;
	const float forward = kLegacyBowGripCenter.z;
	const XMFLOAT3 limb = { 0.075f, 0.78f * bowScale, 0.075f };
	const XMFLOAT3 inset = { 0.022f, 0.76f * bowScale, 0.022f };
	// The approved bow's local +Z is the shooting lane. Rotate the old
	// limb recipe by -90 degrees about the grip's Y axis so the limb/string
	// bend sits behind the grip, in the same plane as the shot, not across it.
	// The rigid piece lengths, grip point and arrow shelf do not move.
	const bool aligned = plane == BowBendPlane::Arrow;
	const auto position = [&](float y,float accent) -> XMFLOAT3 {
		return aligned ? XMFLOAT3{kLegacyBowGripCenter.x-accent,y,forward+side-kLegacyBowGripCenter.x}
			: XMFLOAT3{side,y,forward+accent};
	};
	const XMFLOAT3 upper = aligned ? XMFLOAT3{-0.30f,0.f,0.f} : XMFLOAT3{0.f,0.f,0.30f};
	const XMFLOAT3 lower = aligned ? XMFLOAT3{0.30f,0.f,0.f} : XMFLOAT3{0.f,0.f,-0.30f};
	append(cylinder, 21u, position(rise,0.f), limb, palette.weapon, 0.24f, upper);
	append(cylinder, 22u, position(-rise,0.f), limb, palette.weapon, 0.24f, lower);
	append(cylinder, 23u, kLegacyBowGripCenter, XMFLOAT3{ 0.10f, 0.26f * bowScale, 0.10f },
		palette.leather, 0.52f, XMFLOAT3{});
	// Metal strips share their limb's axis and remain inset on its outer face.
	append(cylinder, 24u, position(rise,0.033f), inset, palette.metal, 0.18f, upper);
	append(cylinder, 25u, position(-rise,0.033f), inset, palette.metal, 0.18f, lower);
}

template<class Palette, class Append>
void EmitHeldArrowVisual(const Palette& palette, Append&& append) {
	using DirectX::XMFLOAT3;
	const auto& arrow = AdventurerArrowModelGeometry();
	append(26u, arrow.shaftCenter, arrow.shaftSize, palette.leather, 0.72f);
	append(27u, arrow.tipCenter, arrow.tipSize, palette.metal, 0.32f);
	append(26u, arrow.featherCenter, arrow.featherSize, palette.weapon, 0.74f);
	append(26u, XMFLOAT3{ -arrow.featherCenter.x, arrow.featherCenter.y, arrow.featherCenter.z },
		arrow.featherSize, palette.weapon, 0.74f);
	append(26u, XMFLOAT3{ 0.0f, arrow.featherCenter.x, arrow.featherCenter.z },
		XMFLOAT3{ arrow.featherSize.y, arrow.featherSize.x, arrow.featherSize.z }, palette.weapon, 0.74f);
}

} // namespace isekai::adventurer
