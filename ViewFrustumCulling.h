/*
Shared conservative main-camera frustum culling for CPU submission paths.
The test intentionally keeps a guard band; GPU-side clipping/culling remains
the final authority for objects near the edge of the screen.
*/
#pragma once

#include <DirectXMath.h>

#include <algorithm>
#include <cmath>

struct ViewFrustumCullData {
	DirectX::XMFLOAT4X4 viewProjection = {
		1.0f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};
	float projectionScale = 1.0f;
	float guardBand = 0.12f;
	bool valid = false;
};

inline ViewFrustumCullData BuildViewFrustumCullData(
	const DirectX::XMMATRIX& view,
	const DirectX::XMMATRIX& projection,
	float guardBand = 0.12f) {
	ViewFrustumCullData result = {};
	DirectX::XMStoreFloat4x4(&result.viewProjection, view * projection);
	result.projectionScale = (std::max)(
		std::fabs(DirectX::XMVectorGetX(projection.r[0])),
		std::fabs(DirectX::XMVectorGetY(projection.r[1])));
	result.guardBand = (std::max)(0.0f, guardBand);
	result.valid = std::isfinite(result.projectionScale) && result.projectionScale > 0.0001f;
	return result;
}

inline bool ViewFrustumIntersectsSphere(
	const ViewFrustumCullData& frustum,
	const DirectX::XMFLOAT3& center,
	float radius) {
	if (!frustum.valid) {
		return true;
	}
	const DirectX::XMVECTOR clip = DirectX::XMVector4Transform(
		DirectX::XMVectorSet(center.x, center.y, center.z, 1.0f),
		DirectX::XMLoadFloat4x4(&frustum.viewProjection));
	const float x = DirectX::XMVectorGetX(clip);
	const float y = DirectX::XMVectorGetY(clip);
	const float z = DirectX::XMVectorGetZ(clip);
	const float w = DirectX::XMVectorGetW(clip);
	if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || !std::isfinite(w)) {
		return true;
	}
	const float safeRadius = (std::max)(0.0f, radius);
	const float clipPadding = safeRadius * frustum.projectionScale +
		(std::max)(0.0f, w) * frustum.guardBand;
	if (w + clipPadding <= 0.0f) {
		return false;
	}
	return std::fabs(x) <= w + clipPadding &&
		std::fabs(y) <= w + clipPadding &&
		z >= -clipPadding &&
		z <= w + clipPadding;
}

inline bool ViewFrustumIntersectsAabb(
	const ViewFrustumCullData& frustum,
	const DirectX::XMFLOAT3& minimum,
	const DirectX::XMFLOAT3& maximum) {
	const DirectX::XMFLOAT3 center = {
		(minimum.x + maximum.x) * 0.5f,
		(minimum.y + maximum.y) * 0.5f,
		(minimum.z + maximum.z) * 0.5f
	};
	const float ex = (maximum.x - minimum.x) * 0.5f;
	const float ey = (maximum.y - minimum.y) * 0.5f;
	const float ez = (maximum.z - minimum.z) * 0.5f;
	return ViewFrustumIntersectsSphere(frustum, center, std::sqrt(ex * ex + ey * ey + ez * ez));
}

// Main-pass bounds only. Form a world AABB from the actual local mesh bounds;
// skinned/deformed bounds must be supplied by the caller or left visible.
struct MainViewDrawBounds {
	DirectX::XMVECTOR minimum{};
	DirectX::XMVECTOR maximum{};
	bool valid = false;

	bool Include(const DirectX::XMFLOAT3& center, const DirectX::XMFLOAT3& extent,
		const DirectX::XMFLOAT4X4& world) {
		using namespace DirectX;
		if (world._14 != 0.f || world._24 != 0.f || world._34 != 0.f || world._44 != 1.f ||
			extent.x < 0.f || extent.y < 0.f || extent.z < 0.f) return false;
		const auto matrix = XMLoadFloat4x4(&world);
		const auto c = XMVector3TransformCoord(XMLoadFloat3(&center), matrix);
		const auto e = XMVectorAdd(XMVectorAdd(XMVectorScale(XMVectorAbs(matrix.r[0]), extent.x),
			XMVectorScale(XMVectorAbs(matrix.r[1]), extent.y)), XMVectorScale(XMVectorAbs(matrix.r[2]), extent.z));
		const auto lo = XMVectorSubtract(c, e), hi = XMVectorAdd(c, e);
		if (XMVector3IsNaN(lo) || XMVector3IsNaN(hi) || XMVector3IsInfinite(lo) || XMVector3IsInfinite(hi)) return false;
		minimum = valid ? XMVectorMin(minimum, lo) : lo;
		maximum = valid ? XMVectorMax(maximum, hi) : hi;
		valid = true;
		return true;
	}
};

struct MainViewVisibility {
	DirectX::XMVECTOR side[4]{};
	DirectX::XMVECTOR absoluteSide[4]{};
	bool valid = false;

	static MainViewVisibility Build(const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& projection) {
		using namespace DirectX;
		MainViewVisibility result;
		const auto columns = XMMatrixTranspose(view * projection);
		// Small guard for jitter, silhouettes and finite precision. A near-plane
		// straddler stays unless one side provably excludes its entire bounds.
		const auto w = XMVectorScale(columns.r[3], 1.02f);
		result.side[0] = XMVectorAdd(w, columns.r[0]);
		result.side[1] = XMVectorSubtract(w, columns.r[0]);
		result.side[2] = XMVectorAdd(w, columns.r[1]);
		result.side[3] = XMVectorSubtract(w, columns.r[1]);
		for (unsigned i = 0; i < 4; ++i) {
			const auto p = result.side[i];
			if (XMVector4IsNaN(p) || XMVector4IsInfinite(p) || !(XMVectorGetX(XMVector3LengthSq(p)) > 1.e-8f))
				return result;
			result.absoluteSide[i] = XMVectorAbs(p);
		}
		result.valid = true;
		return result;
	}

	bool Rejects(const MainViewDrawBounds& box) const {
		using namespace DirectX;
		if (!valid || !box.valid) return false;
		const auto center = XMVectorScale(XMVectorAdd(box.minimum, box.maximum), .5f);
		const auto extent = XMVectorScale(XMVectorSubtract(box.maximum, box.minimum), .5f);
		for (unsigned i = 0; i < 4; ++i) {
			const auto p = side[i], absP = absoluteSide[i];
			const float offset = XMVectorGetW(p);
			const float support = XMVectorGetX(XMVector3Dot(center, p)) + offset +
				XMVectorGetX(XMVector3Dot(extent, absP));
			// Round outward even when a large world translation cancels plane.w.
			const float scale = XMVectorGetX(XMVector3Dot(XMVectorAdd(XMVectorAbs(center), extent), absP)) + std::fabs(offset);
			if (support < -(0.0001f + 0.00001f * scale)) return true;
		}
		return false;
	}
};
