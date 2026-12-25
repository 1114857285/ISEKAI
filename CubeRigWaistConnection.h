#pragma once

#include <DirectXMath.h>

namespace isekai::character {

// These are the full rigid-box dimensions used by the visible CubeMesh. The
// waist's centerline begins and ends inside those same posed boxes.
inline constexpr DirectX::XMFLOAT3 kCubeRigPelvisBoxCenter{0.0f, -0.03f, 0.0f};
inline constexpr DirectX::XMFLOAT3 kCubeRigPelvisBoxSize{0.48f, 0.22f, 0.32f};
inline constexpr DirectX::XMFLOAT3 kCubeRigChestBoxCenter{0.0f, -0.12f, 0.0f};
inline constexpr DirectX::XMFLOAT3 kCubeRigWaistHipMount{0.0f, 0.053f, 0.0f};
inline constexpr float kCubeRigWaistWidth = 0.34f;
inline constexpr float kCubeRigWaistOverlap = 0.015f;

constexpr DirectX::XMFLOAT3 CubeRigWaistChestMount(float chestHeight) noexcept {
	return {0.0f, kCubeRigChestBoxCenter.y - 0.5f * chestHeight + 0.05f, 0.0f};
}

constexpr float CubeRigWaistDepth(float chestDepth) noexcept {
	return (chestDepth < kCubeRigPelvisBoxSize.z ? chestDepth : kCubeRigPelvisBoxSize.z) * 0.84f;
}

} // namespace isekai::character
