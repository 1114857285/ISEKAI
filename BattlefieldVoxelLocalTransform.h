#pragma once

#include <DirectXMath.h>
#include <cmath>
#include <limits>

// Presentation only: row-vector local scale, rotation, then translation.
// Keep parent/bone/root multiplies in the caller's original order.
namespace BattlefieldVoxelLocalTransform {
inline DirectX::XMMATRIX Compose(const DirectX::XMFLOAT3& scale,const DirectX::XMFLOAT3& rotation,
	const DirectX::XMFLOAT3& offset) noexcept {
	using namespace DirectX;
	const auto finite=[](const XMFLOAT3& v) {
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	};
	// The legacy path keeps its failure propagation for invalid values and
	// unusual inputs outside an authored part's working range.
	constexpr float scaleLimit=(std::numeric_limits<float>::max)()*.25f;
	constexpr float rotationLimit=XM_2PI*8.f;
	if (!finite(scale) || !finite(rotation) || !finite(offset) ||
		std::fabs(scale.x)>scaleLimit || std::fabs(scale.y)>scaleLimit || std::fabs(scale.z)>scaleLimit ||
		std::fabs(rotation.x)>rotationLimit || std::fabs(rotation.y)>rotationLimit || std::fabs(rotation.z)>rotationLimit) {
		return XMMatrixScaling(scale.x,scale.y,scale.z) *
			XMMatrixRotationRollPitchYaw(rotation.x,rotation.y,rotation.z) *
			XMMatrixTranslation(offset.x,offset.y,offset.z);
	}
	if (rotation.x==0.f && rotation.y==0.f && rotation.z==0.f) {
		return XMMATRIX(scale.x,0.f,0.f,0.f, 0.f,scale.y,0.f,0.f, 0.f,0.f,scale.z,0.f,
			offset.x,offset.y,offset.z,1.f);
	}
	auto result=XMMatrixRotationRollPitchYaw(rotation.x,rotation.y,rotation.z);
	result.r[0]=XMVectorScale(result.r[0],scale.x);
	result.r[1]=XMVectorScale(result.r[1],scale.y);
	result.r[2]=XMVectorScale(result.r[2],scale.z);
	result.r[3]=XMVectorSet(offset.x,offset.y,offset.z,1.f);
	return result;
}
}
