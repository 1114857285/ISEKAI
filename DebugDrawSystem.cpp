/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#include "DebugDrawSystem.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace {
	constexpr float kPi = 3.14159265358979323846f;
	constexpr int kDebugDrawMinCircleSegments = 16;
	constexpr int kDebugDrawMaxCircleSegments = 128;

	XMFLOAT3 Add(const XMFLOAT3& a, const XMFLOAT3& b) {
		return { a.x + b.x, a.y + b.y, a.z + b.z };
	}

	XMFLOAT3 Sub(const XMFLOAT3& a, const XMFLOAT3& b) {
		return { a.x - b.x, a.y - b.y, a.z - b.z };
	}

	XMFLOAT3 Scale(const XMFLOAT3& v, float s) {
		return { v.x * s, v.y * s, v.z * s };
	}

	XMFLOAT4 FadeAlpha(const XMFLOAT4& color, float alphaScale) {
		return { color.x, color.y, color.z, color.w * alphaScale };
	}

	XMFLOAT3 NormalizeOr(const XMFLOAT3& v, const XMFLOAT3& fallback) {
		XMVECTOR vector = XMLoadFloat3(&v);
		const float lenSq = XMVectorGetX(XMVector3LengthSq(vector));
		if (lenSq <= 1.0e-8f) {
			return fallback;
		}
		XMFLOAT3 out = {};
		XMStoreFloat3(&out, XMVector3Normalize(vector));
		return out;
	}

	XMVECTOR LoadSafeQuaternion(const XMFLOAT4& rotation) {
		XMVECTOR q = XMLoadFloat4(&rotation);
		const float lenSq = XMVectorGetX(XMVector4LengthSq(q));
		if (!std::isfinite(lenSq) || lenSq <= 1.0e-8f) {
			return XMQuaternionIdentity();
		}
		return XMQuaternionNormalize(q);
	}

	XMFLOAT3 TransformPoint(const XMFLOAT3& point, const XMMATRIX& transform) {
		XMFLOAT3 out = {};
		XMStoreFloat3(&out, XMVector3Transform(XMLoadFloat3(&point), transform));
		return out;
	}

	XMFLOAT3 RotateVector(const XMFLOAT3& vector, FXMVECTOR rotation) {
		XMFLOAT3 out = {};
		XMStoreFloat3(&out, XMVector3Rotate(XMLoadFloat3(&vector), rotation));
		return out;
	}

	void BuildBasis(const XMFLOAT3& forward, XMFLOAT3& outRight, XMFLOAT3& outUp) {
		const XMFLOAT3 f = NormalizeOr(forward, { 0.0f, 0.0f, 1.0f });
		XMVECTOR fv = XMLoadFloat3(&f);
		XMVECTOR worldUp = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
		if (std::fabs(XMVectorGetX(XMVector3Dot(fv, worldUp))) > 0.96f) {
			worldUp = XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f);
		}
		XMVECTOR right = XMVector3Normalize(XMVector3Cross(worldUp, fv));
		XMVECTOR up = XMVector3Normalize(XMVector3Cross(fv, right));
		XMStoreFloat3(&outRight, right);
		XMStoreFloat3(&outUp, up);
	}

	int ClampCircleSegments(int segments) {
		return (std::min)(kDebugDrawMaxCircleSegments, (std::max)(kDebugDrawMinCircleSegments, segments));
	}
}

void DebugDrawSystem::BeginFrame(float deltaTime) {
	mCommandCount = 0;
	const float dt = (std::max)(0.0f, deltaTime);
	mLines.erase(std::remove_if(mLines.begin(), mLines.end(),
		[dt](DebugDrawLine& line) {
			if (line.transient) {
				return true;
			}
			line.lifetime -= dt;
			return line.lifetime <= 0.0f;
		}), mLines.end());
}

void DebugDrawSystem::Clear() {
	mLines.clear();
	mCommandCount = 0;
}

void DebugDrawSystem::DrawLine(const XMFLOAT3& a,
	const XMFLOAT3& b,
	const XMFLOAT4& color,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode,
	uint32_t ownerEntity,
	float thickness,
	float lifetime) {
	++mCommandCount;
	AddLineRaw(a, b, color, category, depthMode, ownerEntity, thickness, lifetime);
}

void DebugDrawSystem::DrawBox(const XMFLOAT3& center,
	const XMFLOAT3& halfExtents,
	const XMFLOAT4& color,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode,
	uint32_t ownerEntity,
	float lifetime) {
	++mCommandCount;
	const XMFLOAT3 h = { std::fabs(halfExtents.x), std::fabs(halfExtents.y), std::fabs(halfExtents.z) };
	const XMFLOAT3 corners[8] = {
		{ center.x - h.x, center.y - h.y, center.z - h.z },
		{ center.x + h.x, center.y - h.y, center.z - h.z },
		{ center.x + h.x, center.y + h.y, center.z - h.z },
		{ center.x - h.x, center.y + h.y, center.z - h.z },
		{ center.x - h.x, center.y - h.y, center.z + h.z },
		{ center.x + h.x, center.y - h.y, center.z + h.z },
		{ center.x + h.x, center.y + h.y, center.z + h.z },
		{ center.x - h.x, center.y + h.y, center.z + h.z }
	};
	const int edges[12][2] = {
		{0, 1}, {1, 2}, {2, 3}, {3, 0},
		{4, 5}, {5, 6}, {6, 7}, {7, 4},
		{0, 4}, {1, 5}, {2, 6}, {3, 7}
	};
	for (const auto& edge : edges) {
		AddLineRaw(corners[edge[0]], corners[edge[1]], color, category, depthMode, ownerEntity, 1.0f, lifetime);
	}

	const XMFLOAT4 helperColor = FadeAlpha(color, 0.58f);
	const XMFLOAT3 xy[4] = {
		{ center.x - h.x, center.y - h.y, center.z },
		{ center.x + h.x, center.y - h.y, center.z },
		{ center.x + h.x, center.y + h.y, center.z },
		{ center.x - h.x, center.y + h.y, center.z }
	};
	const XMFLOAT3 xz[4] = {
		{ center.x - h.x, center.y, center.z - h.z },
		{ center.x + h.x, center.y, center.z - h.z },
		{ center.x + h.x, center.y, center.z + h.z },
		{ center.x - h.x, center.y, center.z + h.z }
	};
	const XMFLOAT3 yz[4] = {
		{ center.x, center.y - h.y, center.z - h.z },
		{ center.x, center.y + h.y, center.z - h.z },
		{ center.x, center.y + h.y, center.z + h.z },
		{ center.x, center.y - h.y, center.z + h.z }
	};
	const XMFLOAT3* crossSections[3] = { xy, xz, yz };
	for (const XMFLOAT3* rect : crossSections) {
		for (int i = 0; i < 4; ++i) {
			AddLineRaw(rect[i], rect[(i + 1) & 3], helperColor, category, depthMode, ownerEntity, 1.0f, lifetime);
		}
	}
	AddLineRaw({ center.x - h.x, center.y, center.z }, { center.x + h.x, center.y, center.z }, helperColor, category, depthMode, ownerEntity, 1.0f, lifetime);
	AddLineRaw({ center.x, center.y - h.y, center.z }, { center.x, center.y + h.y, center.z }, helperColor, category, depthMode, ownerEntity, 1.0f, lifetime);
	AddLineRaw({ center.x, center.y, center.z - h.z }, { center.x, center.y, center.z + h.z }, helperColor, category, depthMode, ownerEntity, 1.0f, lifetime);
}

void DebugDrawSystem::DrawOrientedBox(const XMFLOAT3& center,
	const XMFLOAT3& halfExtents,
	const XMFLOAT4& rotation,
	const XMFLOAT4& color,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode,
	uint32_t ownerEntity,
	float lifetime) {
	++mCommandCount;
	const XMFLOAT3 h = { std::fabs(halfExtents.x), std::fabs(halfExtents.y), std::fabs(halfExtents.z) };
	const XMMATRIX transform = XMMatrixRotationQuaternion(LoadSafeQuaternion(rotation)) * XMMatrixTranslation(center.x, center.y, center.z);
	const XMFLOAT3 localCorners[8] = {
		{ -h.x, -h.y, -h.z },
		{ h.x, -h.y, -h.z },
		{ h.x, h.y, -h.z },
		{ -h.x, h.y, -h.z },
		{ -h.x, -h.y, h.z },
		{ h.x, -h.y, h.z },
		{ h.x, h.y, h.z },
		{ -h.x, h.y, h.z }
	};
	XMFLOAT3 corners[8] = {};
	for (int i = 0; i < 8; ++i) {
		corners[i] = TransformPoint(localCorners[i], transform);
	}
	const int edges[12][2] = {
		{0, 1}, {1, 2}, {2, 3}, {3, 0},
		{4, 5}, {5, 6}, {6, 7}, {7, 4},
		{0, 4}, {1, 5}, {2, 6}, {3, 7}
	};
	for (const auto& edge : edges) {
		AddLineRaw(corners[edge[0]], corners[edge[1]], color, category, depthMode, ownerEntity, 1.0f, lifetime);
	}

	const XMFLOAT4 helperColor = FadeAlpha(color, 0.58f);
	const XMFLOAT3 localCrossSections[3][4] = {
		{
			{ -h.x, -h.y, 0.0f },
			{ h.x, -h.y, 0.0f },
			{ h.x, h.y, 0.0f },
			{ -h.x, h.y, 0.0f }
		},
		{
			{ -h.x, 0.0f, -h.z },
			{ h.x, 0.0f, -h.z },
			{ h.x, 0.0f, h.z },
			{ -h.x, 0.0f, h.z }
		},
		{
			{ 0.0f, -h.y, -h.z },
			{ 0.0f, h.y, -h.z },
			{ 0.0f, h.y, h.z },
			{ 0.0f, -h.y, h.z }
		}
	};
	for (const auto& localRect : localCrossSections) {
		XMFLOAT3 rect[4] = {};
		for (int i = 0; i < 4; ++i) {
			rect[i] = TransformPoint(localRect[i], transform);
		}
		for (int i = 0; i < 4; ++i) {
			AddLineRaw(rect[i], rect[(i + 1) & 3], helperColor, category, depthMode, ownerEntity, 1.0f, lifetime);
		}
	}
	AddLineRaw(TransformPoint({ -h.x, 0.0f, 0.0f }, transform), TransformPoint({ h.x, 0.0f, 0.0f }, transform), helperColor, category, depthMode, ownerEntity, 1.0f, lifetime);
	AddLineRaw(TransformPoint({ 0.0f, -h.y, 0.0f }, transform), TransformPoint({ 0.0f, h.y, 0.0f }, transform), helperColor, category, depthMode, ownerEntity, 1.0f, lifetime);
	AddLineRaw(TransformPoint({ 0.0f, 0.0f, -h.z }, transform), TransformPoint({ 0.0f, 0.0f, h.z }, transform), helperColor, category, depthMode, ownerEntity, 1.0f, lifetime);
}

void DebugDrawSystem::DrawSphere(const XMFLOAT3& center,
	float radius,
	const XMFLOAT4& color,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode,
	uint32_t ownerEntity,
	float lifetime,
	int segments) {
	++mCommandCount;
	const int seg = ClampCircleSegments(segments);
	const float r = (std::max)(0.001f, radius);

	AddCircleRaw(center, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, r, color, category, depthMode, ownerEntity, 1.0f, lifetime, seg);
	AddCircleRaw(center, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, r, color, category, depthMode, ownerEntity, 1.0f, lifetime, seg);
	AddCircleRaw(center, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, r, color, category, depthMode, ownerEntity, 1.0f, lifetime, seg);

	const XMFLOAT4 helperColor = FadeAlpha(color, 0.55f);
	const float latitudeScales[] = { -0.75f, -0.50f, -0.25f, 0.25f, 0.50f, 0.75f };
	for (float yScale : latitudeScales) {
		const float y = center.y + yScale * r;
		const float ringRadius = r * std::sqrt((std::max)(0.0f, 1.0f - yScale * yScale));
		AddCircleRaw({ center.x, y, center.z },
			{ 1.0f, 0.0f, 0.0f },
			{ 0.0f, 0.0f, 1.0f },
			ringRadius,
			helperColor,
			category,
			depthMode,
			ownerEntity,
			1.0f,
			lifetime,
			seg);
	}
	const int meridians = (std::max)(8, seg / 4);
	for (int i = 0; i < meridians; ++i) {
		const float angle = (static_cast<float>(i) / static_cast<float>(meridians)) * kPi;
		const XMFLOAT3 horizontalAxis = { std::cos(angle), 0.0f, std::sin(angle) };
		AddCircleRaw(center,
			horizontalAxis,
			{ 0.0f, 1.0f, 0.0f },
			r,
			helperColor,
			category,
			depthMode,
			ownerEntity,
			1.0f,
			lifetime,
			seg);
	}
}

void DebugDrawSystem::DrawCapsule(const XMFLOAT3& center,
	float radius,
	float height,
	const XMFLOAT4& color,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode,
	uint32_t ownerEntity,
	float lifetime,
	int segments) {
	++mCommandCount;
	const float r = (std::max)(0.001f, radius);
	const float cylinderHeight = (std::max)(0.0f, height - 2.0f * r);
	const float halfCylinder = cylinderHeight * 0.5f;
	const XMFLOAT3 bottom = { center.x, center.y - halfCylinder, center.z };
	const XMFLOAT3 top = { center.x, center.y + halfCylinder, center.z };
	const int seg = ClampCircleSegments(segments);
	const int sideStride = (std::max)(1, seg / 8);
	for (int i = 0; i < seg; ++i) {
		const float a0 = (static_cast<float>(i) / static_cast<float>(seg)) * 2.0f * kPi;
		const float a1 = (static_cast<float>(i + 1) / static_cast<float>(seg)) * 2.0f * kPi;
		const XMFLOAT3 b0 = { bottom.x + std::cos(a0) * r, bottom.y, bottom.z + std::sin(a0) * r };
		const XMFLOAT3 b1 = { bottom.x + std::cos(a1) * r, bottom.y, bottom.z + std::sin(a1) * r };
		const XMFLOAT3 t0 = { top.x + std::cos(a0) * r, top.y, top.z + std::sin(a0) * r };
		const XMFLOAT3 t1 = { top.x + std::cos(a1) * r, top.y, top.z + std::sin(a1) * r };
		AddLineRaw(b0, b1, color, category, depthMode, ownerEntity, 1.0f, lifetime);
		AddLineRaw(t0, t1, color, category, depthMode, ownerEntity, 1.0f, lifetime);
		if (i % sideStride == 0) {
			AddLineRaw(b0, t0, color, category, depthMode, ownerEntity, 1.0f, lifetime);
		}
	}
	const XMFLOAT4 helperColor = FadeAlpha(color, 0.55f);
	AddCircleRaw(center, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, r, helperColor, category, depthMode, ownerEntity, 1.0f, lifetime, seg);
	DrawSphere(bottom, r, helperColor, category, depthMode, ownerEntity, lifetime, seg);
	DrawSphere(top, r, helperColor, category, depthMode, ownerEntity, lifetime, seg);
}

void DebugDrawSystem::DrawOrientedCapsule(const XMFLOAT3& center,
	float radius,
	float height,
	const XMFLOAT4& rotation,
	const XMFLOAT4& color,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode,
	uint32_t ownerEntity,
	float lifetime,
	int segments) {
	++mCommandCount;
	const float r = (std::max)(0.001f, radius);
	const float cylinderHeight = (std::max)(0.0f, height - 2.0f * r);
	const float halfCylinder = cylinderHeight * 0.5f;
	const XMVECTOR q = LoadSafeQuaternion(rotation);
	const XMFLOAT3 right = RotateVector({ 1.0f, 0.0f, 0.0f }, q);
	const XMFLOAT3 up = RotateVector({ 0.0f, 1.0f, 0.0f }, q);
	const XMFLOAT3 forward = RotateVector({ 0.0f, 0.0f, 1.0f }, q);
	const XMFLOAT3 bottom = Sub(center, Scale(up, halfCylinder));
	const XMFLOAT3 top = Add(center, Scale(up, halfCylinder));
	const int seg = ClampCircleSegments(segments);
	const int sideStride = (std::max)(1, seg / 8);
	for (int i = 0; i < seg; ++i) {
		const float a0 = (static_cast<float>(i) / static_cast<float>(seg)) * 2.0f * kPi;
		const float a1 = (static_cast<float>(i + 1) / static_cast<float>(seg)) * 2.0f * kPi;
		const XMFLOAT3 radial0 = Add(Scale(right, std::cos(a0) * r), Scale(forward, std::sin(a0) * r));
		const XMFLOAT3 radial1 = Add(Scale(right, std::cos(a1) * r), Scale(forward, std::sin(a1) * r));
		const XMFLOAT3 b0 = Add(bottom, radial0);
		const XMFLOAT3 b1 = Add(bottom, radial1);
		const XMFLOAT3 t0 = Add(top, radial0);
		const XMFLOAT3 t1 = Add(top, radial1);
		AddLineRaw(b0, b1, color, category, depthMode, ownerEntity, 1.0f, lifetime);
		AddLineRaw(t0, t1, color, category, depthMode, ownerEntity, 1.0f, lifetime);
		if (i % sideStride == 0) {
			AddLineRaw(b0, t0, color, category, depthMode, ownerEntity, 1.0f, lifetime);
		}
	}
	const XMFLOAT4 helperColor = FadeAlpha(color, 0.55f);
	AddCircleRaw(center, right, forward, r, helperColor, category, depthMode, ownerEntity, 1.0f, lifetime, seg);
	DrawSphere(bottom, r, helperColor, category, depthMode, ownerEntity, lifetime, seg);
	DrawSphere(top, r, helperColor, category, depthMode, ownerEntity, lifetime, seg);
}

void DebugDrawSystem::DrawCylinder(const XMFLOAT3& center,
	float radius,
	float height,
	const XMFLOAT4& color,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode,
	uint32_t ownerEntity,
	float lifetime,
	int segments) {
	++mCommandCount;
	const float r = (std::max)(0.001f, radius);
	const float hh = (std::max)(0.001f, height) * 0.5f;
	const int seg = ClampCircleSegments(segments);
	const int sideStride = (std::max)(1, seg / 8);
	for (int i = 0; i < seg; ++i) {
		const float a0 = (static_cast<float>(i) / static_cast<float>(seg)) * 2.0f * kPi;
		const float a1 = (static_cast<float>(i + 1) / static_cast<float>(seg)) * 2.0f * kPi;
		const XMFLOAT3 b0 = { center.x + std::cos(a0) * r, center.y - hh, center.z + std::sin(a0) * r };
		const XMFLOAT3 b1 = { center.x + std::cos(a1) * r, center.y - hh, center.z + std::sin(a1) * r };
		const XMFLOAT3 t0 = { b0.x, center.y + hh, b0.z };
		const XMFLOAT3 t1 = { b1.x, center.y + hh, b1.z };
		AddLineRaw(b0, b1, color, category, depthMode, ownerEntity, 1.0f, lifetime);
		AddLineRaw(t0, t1, color, category, depthMode, ownerEntity, 1.0f, lifetime);
		if (i % sideStride == 0) {
			AddLineRaw(b0, t0, color, category, depthMode, ownerEntity, 1.0f, lifetime);
		}
	}
	AddCircleRaw(center, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, r, FadeAlpha(color, 0.55f), category, depthMode, ownerEntity, 1.0f, lifetime, seg);
}

void DebugDrawSystem::DrawCone(const XMFLOAT3& baseCenter,
	const XMFLOAT3& tip,
	float radius,
	const XMFLOAT4& color,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode,
	uint32_t ownerEntity,
	float lifetime,
	int segments) {
	++mCommandCount;
	const XMFLOAT3 axis = Sub(tip, baseCenter);
	XMFLOAT3 right = {};
	XMFLOAT3 up = {};
	BuildBasis(axis, right, up);
	const int seg = ClampCircleSegments(segments);
	const float r = (std::max)(0.001f, radius);
	const int sideStride = (std::max)(1, seg / 8);
	for (int i = 0; i < seg; ++i) {
		const float a0 = (static_cast<float>(i) / static_cast<float>(seg)) * 2.0f * kPi;
		const float a1 = (static_cast<float>(i + 1) / static_cast<float>(seg)) * 2.0f * kPi;
		const XMFLOAT3 p0 = Add(baseCenter, Add(Scale(right, std::cos(a0) * r), Scale(up, std::sin(a0) * r)));
		const XMFLOAT3 p1 = Add(baseCenter, Add(Scale(right, std::cos(a1) * r), Scale(up, std::sin(a1) * r)));
		AddLineRaw(p0, p1, color, category, depthMode, ownerEntity, 1.0f, lifetime);
		if (i % sideStride == 0) {
			AddLineRaw(p0, tip, color, category, depthMode, ownerEntity, 1.0f, lifetime);
		}
	}
	AddCircleRaw(Add(baseCenter, Scale(axis, 0.35f)),
		right,
		up,
		r * 0.65f,
		FadeAlpha(color, 0.55f),
		category,
		depthMode,
		ownerEntity,
		1.0f,
		lifetime,
		seg);
}

void DebugDrawSystem::DrawArrow(const XMFLOAT3& start,
	const XMFLOAT3& end,
	const XMFLOAT4& color,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode,
	uint32_t ownerEntity,
	float lifetime) {
	++mCommandCount;
	AddLineRaw(start, end, color, category, depthMode, ownerEntity, 1.0f, lifetime);
	const XMFLOAT3 direction = Sub(end, start);
	const float length = XMVectorGetX(XMVector3Length(XMLoadFloat3(&direction)));
	if (length <= 0.001f) {
		return;
	}
	const XMFLOAT3 back = Add(end, Scale(NormalizeOr(direction, { 0.0f, 1.0f, 0.0f }), -0.18f * (std::min)(length, 2.0f)));
	DrawCone(back, end, 0.07f * (std::min)(length, 2.0f), color, category, depthMode, ownerEntity, lifetime, 12);
}

void DebugDrawSystem::DrawAxis(const XMFLOAT3& origin,
	float length,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode,
	uint32_t ownerEntity,
	float lifetime) {
	++mCommandCount;
	const float l = (std::max)(0.01f, length);
	AddLineRaw(origin, Add(origin, { l, 0.0f, 0.0f }), { 1.0f, 0.15f, 0.12f, 1.0f }, category, depthMode, ownerEntity, 1.0f, lifetime);
	AddLineRaw(origin, Add(origin, { 0.0f, l, 0.0f }), { 0.20f, 1.0f, 0.20f, 1.0f }, category, depthMode, ownerEntity, 1.0f, lifetime);
	AddLineRaw(origin, Add(origin, { 0.0f, 0.0f, l }), { 0.20f, 0.40f, 1.0f, 1.0f }, category, depthMode, ownerEntity, 1.0f, lifetime);
}

void DebugDrawSystem::DrawGrid(float halfSize,
	float spacing,
	const XMFLOAT4& color,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode) {
	++mCommandCount;
	const float size = (std::max)(spacing, halfSize);
	const float step = (std::max)(0.05f, spacing);
	const int lineCount = (std::min)(200, static_cast<int>(std::floor(size / step)));
	for (int i = -lineCount; i <= lineCount; ++i) {
		const float p = static_cast<float>(i) * step;
		const XMFLOAT4 axisColor = (i == 0) ? XMFLOAT4{ color.x * 1.8f, color.y * 1.8f, color.z * 1.8f, color.w } : color;
		AddLineRaw({ -size, 0.0f, p }, { size, 0.0f, p }, axisColor, category, depthMode, 0, 1.0f, 0.0f);
		AddLineRaw({ p, 0.0f, -size }, { p, 0.0f, size }, axisColor, category, depthMode, 0, 1.0f, 0.0f);
	}
}

void DebugDrawSystem::DrawFrustum(const XMFLOAT3& position,
	const XMFLOAT3& forward,
	const XMFLOAT3& up,
	float fovYRadians,
	float aspect,
	float nearPlane,
	float farPlane,
	const XMFLOAT4& color,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode,
	uint32_t ownerEntity,
	float lifetime) {
	++mCommandCount;
	const XMFLOAT3 f = NormalizeOr(forward, { 0.0f, 0.0f, 1.0f });
	const XMFLOAT3 u = NormalizeOr(up, { 0.0f, 1.0f, 0.0f });
	XMVECTOR fv = XMLoadFloat3(&f);
	XMVECTOR uv = XMLoadFloat3(&u);
	XMVECTOR rv = XMVector3Normalize(XMVector3Cross(uv, fv));
	uv = XMVector3Normalize(XMVector3Cross(fv, rv));
	const float tanHalf = std::tan((std::max)(0.05f, fovYRadians) * 0.5f);
	const float np = (std::max)(0.01f, nearPlane);
	const float fp = (std::max)(np + 0.01f, farPlane);
	auto corner = [&](float distance, float sx, float sy) {
		const float h = tanHalf * distance;
		const float w = h * (std::max)(0.1f, aspect);
		XMVECTOR p = XMLoadFloat3(&position) + fv * distance + rv * (sx * w) + uv * (sy * h);
		XMFLOAT3 out = {};
		XMStoreFloat3(&out, p);
		return out;
	};
	const XMFLOAT3 n[4] = {
		corner(np, -1.0f, -1.0f), corner(np, 1.0f, -1.0f), corner(np, 1.0f, 1.0f), corner(np, -1.0f, 1.0f)
	};
	const XMFLOAT3 fcs[4] = {
		corner(fp, -1.0f, -1.0f), corner(fp, 1.0f, -1.0f), corner(fp, 1.0f, 1.0f), corner(fp, -1.0f, 1.0f)
	};
	for (int i = 0; i < 4; ++i) {
		AddLineRaw(n[i], n[(i + 1) & 3], color, category, depthMode, ownerEntity, 1.0f, lifetime);
		AddLineRaw(fcs[i], fcs[(i + 1) & 3], color, category, depthMode, ownerEntity, 1.0f, lifetime);
		AddLineRaw(n[i], fcs[i], color, category, depthMode, ownerEntity, 1.0f, lifetime);
	}
}

void DebugDrawSystem::AddLineRaw(const XMFLOAT3& a,
	const XMFLOAT3& b,
	const XMFLOAT4& color,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode,
	uint32_t ownerEntity,
	float thickness,
	float lifetime) {
	DebugDrawLine line = {};
	line.a.position = a;
	line.a.color = color;
	line.b.position = b;
	line.b.color = color;
	line.category = category;
	line.depthMode = depthMode;
	line.ownerEntity = ownerEntity;
	line.thickness = (std::max)(1.0f, thickness);
	line.lifetime = lifetime;
	line.transient = lifetime <= 0.0f;
	mLines.push_back(line);
}

void DebugDrawSystem::AddCircleRaw(const XMFLOAT3& center,
	const XMFLOAT3& axisU,
	const XMFLOAT3& axisV,
	float radius,
	const XMFLOAT4& color,
	DebugDrawCategory category,
	DebugDrawDepthMode depthMode,
	uint32_t ownerEntity,
	float thickness,
	float lifetime,
	int segments) {
	const int seg = ClampCircleSegments(segments);
	const float r = (std::max)(0.001f, radius);
	for (int i = 0; i < seg; ++i) {
		const float a0 = (static_cast<float>(i) / static_cast<float>(seg)) * 2.0f * kPi;
		const float a1 = (static_cast<float>(i + 1) / static_cast<float>(seg)) * 2.0f * kPi;
		const XMFLOAT3 p0 = Add(center, Add(Scale(axisU, std::cos(a0) * r), Scale(axisV, std::sin(a0) * r)));
		const XMFLOAT3 p1 = Add(center, Add(Scale(axisU, std::cos(a1) * r), Scale(axisV, std::sin(a1) * r)));
		AddLineRaw(p0, p1, color, category, depthMode, ownerEntity, thickness, lifetime);
	}
}
