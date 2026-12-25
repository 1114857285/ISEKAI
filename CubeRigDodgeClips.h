#pragma once

#include "CubeRigAnimationSet.h"
#include "EcsWorld.h"

namespace isekai::character {

// Four authored takes cover the committed input octants. Diagonals keep the
// forward/back silhouette (as in the existing glTF action bindings); the ECS
// motor still travels the original eight-way vector.
[[nodiscard]] constexpr const char* CubeRigDirectionalDodgeSlot(EcsDodgeDirection8 direction) {
	switch (direction) {
	case EcsDodgeDirection8::Forward:
	case EcsDodgeDirection8::ForwardLeft:
	case EcsDodgeDirection8::ForwardRight: return "Dodge.Forward";
	case EcsDodgeDirection8::Back:
	case EcsDodgeDirection8::BackLeft:
	case EcsDodgeDirection8::BackRight: return "Dodge.Back";
	case EcsDodgeDirection8::Left: return "Dodge.Left";
	case EcsDodgeDirection8::Right: return "Dodge.Right";
	}
	return nullptr;
}

[[nodiscard]] constexpr bool UsesSharedDirectionalDodge(CubeRigV2AnimationSet set) {
	switch (set) {
	case CubeRigV2AnimationSet::SwordShield:
	case CubeRigV2AnimationSet::GreatSword:
	case CubeRigV2AnimationSet::Archer:
	case CubeRigV2AnimationSet::Mage:
	case CubeRigV2AnimationSet::Priest:
	case CubeRigV2AnimationSet::HandAxe:
	case CubeRigV2AnimationSet::FrostInvoker:
	case CubeRigV2AnimationSet::ReedPriest: return true;
	default: return false;
	}
}

} // namespace isekai::character
