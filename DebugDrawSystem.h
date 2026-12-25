/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#pragma once

#include <DirectXMath.h>
#include <cstddef>
#include <cstdint>
#include <vector>

enum class DebugDrawCategory {
	Collision = 0,
	Trigger,
	Interaction,
	Gameplay,
	Camera,
	Animation,
	IK,
	Grid,
	Physics,
	SpatialSemantics,
	Count
};

enum class DebugDrawDepthMode {
	DepthTest,
	XRay
};

struct DebugDrawSettings {
	bool enabled = false;
	bool depthTest = true;
	bool xray = true;
	bool selectedOnly = false;
	uint32_t categoryMask = 0;

	bool IsCategoryEnabled(DebugDrawCategory category) const {
		const uint32_t index = static_cast<uint32_t>(category);
		return index < static_cast<uint32_t>(DebugDrawCategory::Count) &&
			(categoryMask & (1u << index)) != 0;
	}

	static uint32_t CategoryBit(DebugDrawCategory category) {
		return 1u << static_cast<uint32_t>(category);
	}
};

struct DebugDrawLineVertex {
	DirectX::XMFLOAT3 position = {};
	DirectX::XMFLOAT4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
};

struct DebugDrawLine {
	DebugDrawLineVertex a = {};
	DebugDrawLineVertex b = {};
	DebugDrawCategory category = DebugDrawCategory::Gameplay;
	DebugDrawDepthMode depthMode = DebugDrawDepthMode::DepthTest;
	uint32_t ownerEntity = 0;
	float thickness = 1.0f;
	float lifetime = 0.0f;
	bool transient = true;
};

struct DebugDrawStats {
	size_t submittedVertexCount = 0;
	size_t submittedSpatialSemanticLineCount = 0;
	bool enabled = false;
	size_t commandCount = 0;
	size_t lineCount = 0;
	size_t vertexCount = 0;
	size_t vertexBufferBytes = 0;
	uint32_t categoryMask = 0;
	bool bufferGrew = false;
	bool overflowed = false;
};

class DebugDrawSystem {
public:
	void BeginFrame(float deltaTime);
	void Clear();

	void DrawLine(const DirectX::XMFLOAT3& a,
		const DirectX::XMFLOAT3& b,
		const DirectX::XMFLOAT4& color,
		DebugDrawCategory category,
		DebugDrawDepthMode depthMode = DebugDrawDepthMode::DepthTest,
		uint32_t ownerEntity = 0,
		float thickness = 1.0f,
		float lifetime = 0.0f);

	void DrawBox(const DirectX::XMFLOAT3& center,
		const DirectX::XMFLOAT3& halfExtents,
		const DirectX::XMFLOAT4& color,
		DebugDrawCategory category,
		DebugDrawDepthMode depthMode = DebugDrawDepthMode::DepthTest,
		uint32_t ownerEntity = 0,
		float lifetime = 0.0f);

	void DrawOrientedBox(const DirectX::XMFLOAT3& center,
		const DirectX::XMFLOAT3& halfExtents,
		const DirectX::XMFLOAT4& rotation,
		const DirectX::XMFLOAT4& color,
		DebugDrawCategory category,
		DebugDrawDepthMode depthMode = DebugDrawDepthMode::DepthTest,
		uint32_t ownerEntity = 0,
		float lifetime = 0.0f);

	void DrawSphere(const DirectX::XMFLOAT3& center,
		float radius,
		const DirectX::XMFLOAT4& color,
		DebugDrawCategory category,
		DebugDrawDepthMode depthMode = DebugDrawDepthMode::DepthTest,
		uint32_t ownerEntity = 0,
		float lifetime = 0.0f,
		int segments = 48);

	void DrawCapsule(const DirectX::XMFLOAT3& center,
		float radius,
		float height,
		const DirectX::XMFLOAT4& color,
		DebugDrawCategory category,
		DebugDrawDepthMode depthMode = DebugDrawDepthMode::DepthTest,
		uint32_t ownerEntity = 0,
		float lifetime = 0.0f,
		int segments = 32);

	void DrawOrientedCapsule(const DirectX::XMFLOAT3& center,
		float radius,
		float height,
		const DirectX::XMFLOAT4& rotation,
		const DirectX::XMFLOAT4& color,
		DebugDrawCategory category,
		DebugDrawDepthMode depthMode = DebugDrawDepthMode::DepthTest,
		uint32_t ownerEntity = 0,
		float lifetime = 0.0f,
		int segments = 32);

	void DrawCylinder(const DirectX::XMFLOAT3& center,
		float radius,
		float height,
		const DirectX::XMFLOAT4& color,
		DebugDrawCategory category,
		DebugDrawDepthMode depthMode = DebugDrawDepthMode::DepthTest,
		uint32_t ownerEntity = 0,
		float lifetime = 0.0f,
		int segments = 48);

	void DrawCone(const DirectX::XMFLOAT3& baseCenter,
		const DirectX::XMFLOAT3& tip,
		float radius,
		const DirectX::XMFLOAT4& color,
		DebugDrawCategory category,
		DebugDrawDepthMode depthMode = DebugDrawDepthMode::DepthTest,
		uint32_t ownerEntity = 0,
		float lifetime = 0.0f,
		int segments = 32);

	void DrawArrow(const DirectX::XMFLOAT3& start,
		const DirectX::XMFLOAT3& end,
		const DirectX::XMFLOAT4& color,
		DebugDrawCategory category,
		DebugDrawDepthMode depthMode = DebugDrawDepthMode::DepthTest,
		uint32_t ownerEntity = 0,
		float lifetime = 0.0f);

	void DrawAxis(const DirectX::XMFLOAT3& origin,
		float length,
		DebugDrawCategory category,
		DebugDrawDepthMode depthMode = DebugDrawDepthMode::DepthTest,
		uint32_t ownerEntity = 0,
		float lifetime = 0.0f);

	void DrawGrid(float halfSize,
		float spacing,
		const DirectX::XMFLOAT4& color,
		DebugDrawCategory category = DebugDrawCategory::Grid,
		DebugDrawDepthMode depthMode = DebugDrawDepthMode::XRay);

	void DrawFrustum(const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& forward,
		const DirectX::XMFLOAT3& up,
		float fovYRadians,
		float aspect,
		float nearPlane,
		float farPlane,
		const DirectX::XMFLOAT4& color,
		DebugDrawCategory category = DebugDrawCategory::Camera,
		DebugDrawDepthMode depthMode = DebugDrawDepthMode::XRay,
		uint32_t ownerEntity = 0,
		float lifetime = 0.0f);

	const std::vector<DebugDrawLine>& GetLines() const { return mLines; }
	size_t GetLineCount() const { return mLines.size(); }
	size_t GetCommandCount() const { return mCommandCount; }

private:
	void AddLineRaw(const DirectX::XMFLOAT3& a,
		const DirectX::XMFLOAT3& b,
		const DirectX::XMFLOAT4& color,
		DebugDrawCategory category,
		DebugDrawDepthMode depthMode,
		uint32_t ownerEntity,
		float thickness,
		float lifetime);

	void AddCircleRaw(const DirectX::XMFLOAT3& center,
		const DirectX::XMFLOAT3& axisU,
		const DirectX::XMFLOAT3& axisV,
		float radius,
		const DirectX::XMFLOAT4& color,
		DebugDrawCategory category,
		DebugDrawDepthMode depthMode,
		uint32_t ownerEntity,
		float thickness,
		float lifetime,
		int segments);

	std::vector<DebugDrawLine> mLines;
	size_t mCommandCount = 0;
};
