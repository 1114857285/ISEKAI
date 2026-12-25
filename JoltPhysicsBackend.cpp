/*
Interview Review Notes / 面接レビュー注釈
JP: Gameplay、ECS、物理のデータ層です。AI は視覚結果だけでなく、状態・接地・行動チェーンも確認します。
EN: Gameplay, ECS, and physics data layer. AI validation uses state, grounding, and action chains in addition to visuals.
Focus: gameplay / ECS / physics subsystem.
*/

#include "JoltPhysicsBackend.h"

#include "DebugDrawSystem.h"
#include "DebugRuntimeSettings.h"

#if defined(DX12_ENABLE_JOLT_BACKEND) && __has_include(<Jolt/Jolt.h>)
#define DX12_JOLT_BACKEND_AVAILABLE 1
#else
#define DX12_JOLT_BACKEND_AVAILABLE 0
#endif

#if DX12_JOLT_BACKEND_AVAILABLE
#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/Memory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>
#endif

namespace {
#if DX12_JOLT_BACKEND_AVAILABLE
	namespace JoltObjectLayers {
		static constexpr JPH::ObjectLayer NonMoving = 0;
		static constexpr JPH::ObjectLayer Moving = 1;
		static constexpr JPH::ObjectLayer Sensor = 2;
		static constexpr JPH::ObjectLayer Character = 3;
		static constexpr JPH::ObjectLayer NumLayers = 4;
	}

	namespace JoltBroadPhaseLayers {
		static const JPH::BroadPhaseLayer NonMoving(0);
		static const JPH::BroadPhaseLayer Moving(1);
		static const JPH::BroadPhaseLayer Sensor(2);
		static const JPH::BroadPhaseLayer Character(3);
		static constexpr JPH::uint NumLayers = 4;
	}

	class JoltBroadPhaseLayerInterface final : public JPH::BroadPhaseLayerInterface {
	public:
		JoltBroadPhaseLayerInterface() {
			mObjectToBroadPhase[JoltObjectLayers::NonMoving] = JoltBroadPhaseLayers::NonMoving;
			mObjectToBroadPhase[JoltObjectLayers::Moving] = JoltBroadPhaseLayers::Moving;
			mObjectToBroadPhase[JoltObjectLayers::Sensor] = JoltBroadPhaseLayers::Sensor;
			mObjectToBroadPhase[JoltObjectLayers::Character] = JoltBroadPhaseLayers::Character;
		}

		JPH::uint GetNumBroadPhaseLayers() const override {
			return JoltBroadPhaseLayers::NumLayers;
		}

		JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const override {
			if (inLayer >= JoltObjectLayers::NumLayers) {
				return JoltBroadPhaseLayers::Moving;
			}
			return mObjectToBroadPhase[inLayer];
		}

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
		const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer inLayer) const override {
			if (inLayer == JoltBroadPhaseLayers::NonMoving) return "NonMoving";
			if (inLayer == JoltBroadPhaseLayers::Moving) return "Moving";
			if (inLayer == JoltBroadPhaseLayers::Sensor) return "Sensor";
			if (inLayer == JoltBroadPhaseLayers::Character) return "Character";
			return "Unknown";
		}
#endif

	private:
		JPH::BroadPhaseLayer mObjectToBroadPhase[JoltObjectLayers::NumLayers] = {};
	};

	class JoltObjectVsBroadPhaseLayerFilter final : public JPH::ObjectVsBroadPhaseLayerFilter {
	public:
		bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const override {
			return PhysicsCollisionLayersShouldCollide(ToPhysicsLayer(inLayer1), ToPhysicsLayer(inLayer2));
		}

	private:
		static PhysicsCollisionLayer ToPhysicsLayer(JPH::ObjectLayer layer) {
			if (layer == JoltObjectLayers::NonMoving) return PhysicsCollisionLayer::WorldStatic;
			if (layer == JoltObjectLayers::Moving) return PhysicsCollisionLayer::WorldDynamic;
			if (layer == JoltObjectLayers::Sensor) return PhysicsCollisionLayer::Trigger;
			if (layer == JoltObjectLayers::Character) return PhysicsCollisionLayer::Character;
			return PhysicsCollisionLayer::WorldDynamic;
		}

		static PhysicsCollisionLayer ToPhysicsLayer(JPH::BroadPhaseLayer layer) {
			if (layer == JoltBroadPhaseLayers::NonMoving) return PhysicsCollisionLayer::WorldStatic;
			if (layer == JoltBroadPhaseLayers::Moving) return PhysicsCollisionLayer::WorldDynamic;
			if (layer == JoltBroadPhaseLayers::Sensor) return PhysicsCollisionLayer::Trigger;
			if (layer == JoltBroadPhaseLayers::Character) return PhysicsCollisionLayer::Character;
			return PhysicsCollisionLayer::WorldDynamic;
		}
	};

	class JoltObjectLayerPairFilter final : public JPH::ObjectLayerPairFilter {
	public:
		bool ShouldCollide(JPH::ObjectLayer inObject1, JPH::ObjectLayer inObject2) const override {
			return PhysicsCollisionLayersShouldCollide(ToPhysicsLayer(inObject1), ToPhysicsLayer(inObject2));
		}

	private:
		static PhysicsCollisionLayer ToPhysicsLayer(JPH::ObjectLayer layer) {
			if (layer == JoltObjectLayers::NonMoving) return PhysicsCollisionLayer::WorldStatic;
			if (layer == JoltObjectLayers::Moving) return PhysicsCollisionLayer::WorldDynamic;
			if (layer == JoltObjectLayers::Sensor) return PhysicsCollisionLayer::Trigger;
			if (layer == JoltObjectLayers::Character) return PhysicsCollisionLayer::Character;
			return PhysicsCollisionLayer::WorldDynamic;
		}
	};

	std::mutex gJoltInitMutex;
	int gJoltInitRefCount = 0;

	void AddJoltGlobalRef() {
		std::lock_guard<std::mutex> lock(gJoltInitMutex);
		if (gJoltInitRefCount++ == 0) {
			JPH::RegisterDefaultAllocator();
			JPH::Factory::sInstance = new JPH::Factory();
			JPH::RegisterTypes();
		}
	}

	void ReleaseJoltGlobalRef() {
		std::lock_guard<std::mutex> lock(gJoltInitMutex);
		if (gJoltInitRefCount <= 0) {
			return;
		}
		if (--gJoltInitRefCount == 0) {
			JPH::UnregisterTypes();
			delete JPH::Factory::sInstance;
			JPH::Factory::sInstance = nullptr;
		}
	}

	JPH::Vec3 ToJoltVec3(const DirectX::XMFLOAT3& value) {
		return JPH::Vec3(value.x, value.y, value.z);
	}

	JPH::RVec3 ToJoltRVec3(const DirectX::XMFLOAT3& value) {
		return JPH::RVec3(value.x, value.y, value.z);
	}

	DirectX::XMFLOAT3 FromJoltVec3(JPH::Vec3Arg value) {
		return { value.GetX(), value.GetY(), value.GetZ() };
	}

	DirectX::XMFLOAT4 FromJoltQuat(JPH::QuatArg value) {
		return { value.GetX(), value.GetY(), value.GetZ(), value.GetW() };
	}

	JPH::Quat ToJoltQuat(const DirectX::XMFLOAT4& value) {
		const float normSq = value.x * value.x + value.y * value.y + value.z * value.z + value.w * value.w;
		if (!std::isfinite(normSq) || normSq <= 1.0e-8f) {
			return JPH::Quat::sIdentity();
		}
		const float invNorm = 1.0f / std::sqrt(normSq);
		return JPH::Quat(value.x * invNorm, value.y * invNorm, value.z * invNorm, value.w * invNorm);
	}

	DirectX::XMFLOAT3 FromJoltRVec3(JPH::RVec3Arg value) {
		return { static_cast<float>(value.GetX()), static_cast<float>(value.GetY()), static_cast<float>(value.GetZ()) };
	}

	float LengthSq(const DirectX::XMFLOAT3& value) {
		return value.x * value.x + value.y * value.y + value.z * value.z;
	}

	float Length(const DirectX::XMFLOAT3& value) {
		const float lengthSq = LengthSq(value);
		return lengthSq > 0.0f && std::isfinite(lengthSq) ? std::sqrt(lengthSq) : 0.0f;
	}

	float SanitizeFloat(float value, float fallback = 0.0f) {
		return std::isfinite(value) ? value : fallback;
	}

	float DegreesToRadians(float degrees) {
		return degrees * 0.017453292519943295f;
	}

	DirectX::XMFLOAT3 SanitizeFloat3(const DirectX::XMFLOAT3& value) {
		return {
			SanitizeFloat(value.x),
			SanitizeFloat(value.y),
			SanitizeFloat(value.z)
		};
	}

	DirectX::XMFLOAT3 ClampLength(const DirectX::XMFLOAT3& value, float maxLength) {
		const DirectX::XMFLOAT3 safe = SanitizeFloat3(value);
		const float length = Length(safe);
		if (length <= maxLength || length <= 1.0e-6f) {
			return safe;
		}
		const float scale = maxLength / length;
		return { safe.x * scale, safe.y * scale, safe.z * scale };
	}

	DirectX::XMFLOAT4 SanitizeQuat(const DirectX::XMFLOAT4& value) {
		const float x = SanitizeFloat(value.x);
		const float y = SanitizeFloat(value.y);
		const float z = SanitizeFloat(value.z);
		const float w = SanitizeFloat(value.w, 1.0f);
		const float normSq = x * x + y * y + z * z + w * w;
		if (!std::isfinite(normSq) || normSq <= 1.0e-8f) {
			return { 0.0f, 0.0f, 0.0f, 1.0f };
		}
		const float invNorm = 1.0f / std::sqrt(normSq);
		return { x * invNorm, y * invNorm, z * invNorm, w * invNorm };
	}

	DirectX::XMFLOAT3 NormalizeOrDefault(const DirectX::XMFLOAT3& value, const DirectX::XMFLOAT3& fallback) {
		const float length = Length(value);
		if (length <= 1.0e-6f) {
			return fallback;
		}
		const float invLength = 1.0f / length;
		return { value.x * invLength, value.y * invLength, value.z * invLength };
	}

	JPH::EMotionType ToJoltMotionType(PhysicsBodyType type) {
		switch (type) {
		case PhysicsBodyType::Dynamic:
			return JPH::EMotionType::Dynamic;
		case PhysicsBodyType::Kinematic:
			return JPH::EMotionType::Kinematic;
		case PhysicsBodyType::Static:
		default:
			return JPH::EMotionType::Static;
		}
	}

	JPH::ObjectLayer ToJoltObjectLayer(const PhysicsBodyDesc& body) {
		switch (body.collisionLayer) {
		case PhysicsCollisionLayer::WorldStatic:
			return JoltObjectLayers::NonMoving;
		case PhysicsCollisionLayer::WorldDynamic:
			return JoltObjectLayers::Moving;
		case PhysicsCollisionLayer::Character:
			return JoltObjectLayers::Character;
		case PhysicsCollisionLayer::Trigger:
			return JoltObjectLayers::Sensor;
		default:
			break;
		}
		if (body.role == PhysicsColliderRole::Trigger || body.isTrigger) {
			return JoltObjectLayers::Sensor;
		}
		if (body.role == PhysicsColliderRole::Character) {
			return JoltObjectLayers::Character;
		}
		if (body.bodyType == PhysicsBodyType::Static) {
			return JoltObjectLayers::NonMoving;
		}
		return JoltObjectLayers::Moving;
	}

	bool IsTriggerRole(const PhysicsBodyDesc& body) {
		return body.isTrigger || body.role == PhysicsColliderRole::Trigger;
	}

	PhysicsBodyDesc NormalizeBodyDesc(PhysicsBodyDesc body) {
		if (body.isTrigger) {
			body.role = PhysicsColliderRole::Trigger;
		}
		if (body.materialId != PhysicsMaterialId::Default) {
			ApplyPhysicsMaterialPreset(body);
		}
		body.linearVelocity = ClampLength(body.linearVelocity, 240.0f);
		body.angularVelocity = ClampLength(body.angularVelocity, 80.0f);
		body.rotation = SanitizeQuat(body.rotation);
		if (body.bodyType == PhysicsBodyType::Static || IsTriggerRole(body)) {
			body.linearVelocity = { 0.0f, 0.0f, 0.0f };
			body.angularVelocity = { 0.0f, 0.0f, 0.0f };
		}
		body.mass = (std::max)(0.001f, SanitizeFloat(body.mass, 1.0f));
		body.gravityFactor = SanitizeFloat(body.gravityFactor, 1.0f);
		body.friction = (std::max)(0.0f, (std::min)(SanitizeFloat(body.friction, 0.55f), 4.0f));
		body.restitution = (std::max)(0.0f, (std::min)(SanitizeFloat(body.restitution, 0.08f), 1.0f));
		body.linearDamping = (std::max)(0.0f, (std::min)(SanitizeFloat(body.linearDamping, 0.05f), 20.0f));
		body.angularDamping = (std::max)(0.0f, (std::min)(SanitizeFloat(body.angularDamping, 0.05f), 20.0f));
		switch (body.bodyType) {
		case PhysicsBodyType::Kinematic:
			if (body.role == PhysicsColliderRole::Wall) {
				body.role = PhysicsColliderRole::Kinematic;
			}
			break;
		case PhysicsBodyType::Dynamic:
			if (body.role == PhysicsColliderRole::Wall) {
				body.role = PhysicsColliderRole::DynamicPlaceholder;
			}
			break;
		default:
			break;
		}
		body.collisionLayer = body.collisionMask == 0
			? DefaultPhysicsCollisionLayer(body.role, body.bodyType, IsTriggerRole(body))
			: body.collisionLayer;
		if (body.collisionMask == 0) {
			body.collisionMask = DefaultPhysicsCollisionMask(body.collisionLayer);
		}
		if (body.shape == PhysicsShapeType::HeightField) {
			body.bodyType = PhysicsBodyType::Static;
			body.role = PhysicsColliderRole::Ground;
			body.collisionLayer = PhysicsCollisionLayer::WorldStatic;
			body.collisionMask = DefaultPhysicsCollisionMask(body.collisionLayer);
		}
		else if (body.shape == PhysicsShapeType::Box) {
			body.halfExtents.x = std::fabs(body.halfExtents.x);
			body.halfExtents.y = std::fabs(body.halfExtents.y);
			body.halfExtents.z = std::fabs(body.halfExtents.z);
		}
		else {
			body.radius = std::fabs(body.radius);
			body.height = (std::max)(std::fabs(body.height), body.radius * 2.0f);
		}
		ApplyPhysicsMaterialDensityMass(body);
		return body;
	}

	bool IsValidBodyDesc(const PhysicsBodyDesc& body) {
		if (body.shape == PhysicsShapeType::HeightField) {
			return true;
		}
		if (body.shape == PhysicsShapeType::Box) {
			return body.halfExtents.x > 0.0f && body.halfExtents.y > 0.0f && body.halfExtents.z > 0.0f;
		}
		return body.radius > 0.0f && body.height >= body.radius * 2.0f;
	}

	bool NearlyEqual(float a, float b, float epsilon = 0.0001f) {
		return std::fabs(a - b) <= epsilon;
	}

	bool ShapeSettingsMatch(const PhysicsBodyDesc& a, const PhysicsBodyDesc& b) {
		return a.shape == b.shape &&
			NearlyEqual(a.halfExtents.x, b.halfExtents.x) &&
			NearlyEqual(a.halfExtents.y, b.halfExtents.y) &&
			NearlyEqual(a.halfExtents.z, b.halfExtents.z) &&
			NearlyEqual(a.radius, b.radius) &&
			NearlyEqual(a.height, b.height);
	}

	bool RequiresBodyRecreate(const PhysicsBodyDesc& previous, const PhysicsBodyDesc& next) {
		return previous.bodyType != next.bodyType ||
			previous.role != next.role ||
			previous.isTrigger != next.isTrigger ||
			previous.collisionLayer != next.collisionLayer ||
			previous.collisionMask != next.collisionMask ||
			previous.materialId != next.materialId ||
			(previous.bodyType == PhysicsBodyType::Dynamic && !NearlyEqual(previous.mass, next.mass, 0.001f)) ||
			(previous.bodyType == PhysicsBodyType::Dynamic && !NearlyEqual(previous.linearDamping, next.linearDamping, 0.001f)) ||
			(previous.bodyType == PhysicsBodyType::Dynamic && !NearlyEqual(previous.angularDamping, next.angularDamping, 0.001f)) ||
			(previous.bodyType == PhysicsBodyType::Dynamic && previous.allowSleeping != next.allowSleeping) ||
			!ShapeSettingsMatch(previous, next);
	}

	uint32_t RoleMaskBit(PhysicsColliderRole role) {
		const uint32_t index = static_cast<uint32_t>(role);
		return index < 31u ? (1u << index) : 0u;
	}

	bool ShouldIncludeBodyForQuery(const PhysicsBodyDesc& body, const PhysicsQueryFilter& filter) {
		if (filter.onlyOwnerKey != 0 && body.ownerKey != filter.onlyOwnerKey) {
			return false;
		}
		if ((filter.ignoreOwnerKey != 0 && body.ownerKey == filter.ignoreOwnerKey) ||
			(filter.secondaryIgnoreOwnerKey != 0 && body.ownerKey == filter.secondaryIgnoreOwnerKey)) {
			return false;
		}
		if (!filter.includeTriggers && IsTriggerRole(body)) {
			return false;
		}
		if (!filter.includeCharacters && body.role == PhysicsColliderRole::Character) {
			return false;
		}
		return (filter.roleMask & RoleMaskBit(body.role)) != 0 &&
			(filter.layerMask & PhysicsCollisionLayerBit(body.collisionLayer)) != 0;
	}

	JPH::RefConst<JPH::Shape> CreateJoltShape(PhysicsShapeType shapeType, const DirectX::XMFLOAT3& halfExtents, float radius, float height) {
		switch (shapeType) {
		case PhysicsShapeType::Sphere:
			return new JPH::SphereShape((std::max)(0.01f, radius));
		case PhysicsShapeType::Capsule: {
			const float safeRadius = (std::max)(0.01f, radius);
			const float halfCylinderHeight = (std::max)(0.01f, height * 0.5f - safeRadius);
			return new JPH::CapsuleShape(halfCylinderHeight, safeRadius);
		}
		case PhysicsShapeType::Box:
		default:
			const DirectX::XMFLOAT3 safeHalfExtents = {
				(std::max)(0.01f, halfExtents.x),
				(std::max)(0.01f, halfExtents.y),
				(std::max)(0.01f, halfExtents.z)
			};
			return new JPH::BoxShape(ToJoltVec3(safeHalfExtents));
		}
	}

	JPH::RefConst<JPH::Shape> CreateJoltShape(const PhysicsBodyDesc& body) {
		return CreateJoltShape(body.shape, body.halfExtents, body.radius, body.height);
	}

	JPH::RefConst<JPH::Shape> CreateJoltShape(const PhysicsOverlapRequest& request) {
		return CreateJoltShape(request.shape, request.halfExtents, request.radius, request.height);
	}

	JPH::RefConst<JPH::Shape> CreateJoltShape(const PhysicsSweepRequest& request) {
		return CreateJoltShape(request.shape, request.halfExtents, request.radius, request.height);
	}

	bool IsValidTerrainDesc(const PhysicsTerrainDesc& terrain) {
		const size_t sampleCount = static_cast<size_t>(terrain.sampleCount);
		return terrain.sampleCount >= 3 &&
			terrain.spacing > 0.0001f &&
			terrain.heights.size() >= sampleCount * sampleCount;
	}

	JPH::RefConst<JPH::Shape> CreateJoltHeightFieldShape(const PhysicsTerrainDesc& terrain) {
		if (!IsValidTerrainDesc(terrain)) {
			return nullptr;
		}
		JPH::HeightFieldShapeSettings settings(
			terrain.heights.data(),
			ToJoltVec3(terrain.origin),
			JPH::Vec3(terrain.spacing, 1.0f, terrain.spacing),
			terrain.sampleCount);
		settings.mBlockSize = 2;
		settings.mBitsPerSample = 16;
		JPH::ShapeSettings::ShapeResult result = settings.Create();
		if (result.HasError()) {
			std::printf("[JoltTerrain] HeightField create failed: %s\n", result.GetError().c_str());
			return nullptr;
		}
		return result.Get();
	}

	void DrawPhysicsTerrainHeightField(
		DebugDrawSystem& debugDraw,
		const PhysicsTerrainDesc& terrain,
		const DirectX::XMFLOAT4& color,
		DebugDrawDepthMode depthMode) {
		if (!IsValidTerrainDesc(terrain)) {
			return;
		}
		const uint32_t owner = static_cast<uint32_t>(terrain.ownerKey & 0xffffffffu);
		const uint32_t count = terrain.sampleCount;
		const uint32_t stride = (std::max)(1u, count / 32u);
		auto pointAt = [&](uint32_t x, uint32_t z) {
			const size_t index = static_cast<size_t>(z) * count + x;
			return DirectX::XMFLOAT3{
				terrain.origin.x + static_cast<float>(x) * terrain.spacing,
				terrain.origin.y + terrain.heights[index],
				terrain.origin.z + static_cast<float>(z) * terrain.spacing
			};
		};
		for (uint32_t z = 0; z < count; z += stride) {
			for (uint32_t x = 0; x + stride < count; x += stride) {
				debugDraw.DrawLine(pointAt(x, z), pointAt(x + stride, z), color, DebugDrawCategory::Physics, depthMode, owner, 1.0f);
			}
		}
		for (uint32_t x = 0; x < count; x += stride) {
			for (uint32_t z = 0; z + stride < count; z += stride) {
				debugDraw.DrawLine(pointAt(x, z), pointAt(x, z + stride), color, DebugDrawCategory::Physics, depthMode, owner, 1.0f);
			}
		}
		const DirectX::XMFLOAT3 minCorner = pointAt(0, 0);
		const DirectX::XMFLOAT3 maxX = pointAt(count - 1, 0);
		const DirectX::XMFLOAT3 maxZ = pointAt(0, count - 1);
		const DirectX::XMFLOAT3 maxCorner = pointAt(count - 1, count - 1);
		debugDraw.DrawLine(minCorner, maxX, { color.x, color.y, color.z, 1.0f }, DebugDrawCategory::Physics, depthMode, owner, 1.5f);
		debugDraw.DrawLine(minCorner, maxZ, { color.x, color.y, color.z, 1.0f }, DebugDrawCategory::Physics, depthMode, owner, 1.5f);
		debugDraw.DrawLine(maxX, maxCorner, { color.x, color.y, color.z, 1.0f }, DebugDrawCategory::Physics, depthMode, owner, 1.5f);
		debugDraw.DrawLine(maxZ, maxCorner, { color.x, color.y, color.z, 1.0f }, DebugDrawCategory::Physics, depthMode, owner, 1.5f);
	}

	const char* RoleName(PhysicsColliderRole role) {
		switch (role) {
		case PhysicsColliderRole::Ground: return "Ground";
		case PhysicsColliderRole::Wall: return "Wall";
		case PhysicsColliderRole::Trigger: return "Trigger";
		case PhysicsColliderRole::Character: return "Character";
		case PhysicsColliderRole::Kinematic: return "Kinematic";
		case PhysicsColliderRole::DynamicPlaceholder: return "DynamicPlaceholder";
		default: return "Unknown";
		}
	}

	DirectX::XMFLOAT4 JoltRoleColor(PhysicsColliderRole role, bool groundedCharacter) {
		switch (role) {
		case PhysicsColliderRole::Ground:
			return { 0.22f, 1.0f, 0.42f, 0.86f };
		case PhysicsColliderRole::Wall:
			return { 0.18f, 0.82f, 1.0f, 0.86f };
		case PhysicsColliderRole::Trigger:
			return { 1.0f, 0.66f, 0.10f, 0.88f };
		case PhysicsColliderRole::Character:
			return groundedCharacter ? DirectX::XMFLOAT4{ 0.12f, 1.0f, 0.30f, 0.90f } : DirectX::XMFLOAT4{ 1.0f, 0.20f, 0.18f, 0.90f };
		case PhysicsColliderRole::Kinematic:
			return { 0.64f, 0.55f, 1.0f, 0.90f };
		case PhysicsColliderRole::DynamicPlaceholder:
			return { 1.0f, 0.90f, 0.28f, 0.90f };
		default:
			return { 1.0f, 1.0f, 1.0f, 0.80f };
		}
	}

	uint64_t MakeContactPairKey(JPH::BodyID bodyA, JPH::BodyID bodyB) {
		const uint32_t a = bodyA.GetIndexAndSequenceNumber();
		const uint32_t b = bodyB.GetIndexAndSequenceNumber();
		const uint32_t lo = (std::min)(a, b);
		const uint32_t hi = (std::max)(a, b);
		return (static_cast<uint64_t>(hi) << 32) | static_cast<uint64_t>(lo);
	}

	std::string BuildContactLabel(const char* prefix, const PhysicsBodyDesc* bodyA, const PhysicsBodyDesc* bodyB) {
		char buffer[192] = {};
		const char* nameA = bodyA && bodyA->debugName ? bodyA->debugName : "BodyA";
		const char* nameB = bodyB && bodyB->debugName ? bodyB->debugName : "BodyB";
		std::snprintf(buffer, sizeof(buffer), "%s:%s->%s", prefix ? prefix : "JoltContact", nameA, nameB);
		return buffer;
	}

	struct JoltBodyRecord {
		JPH::BodyID id = {};
		PhysicsBodyDesc desc = {};
		uint64_t syncGeneration = 0;
		PhysicsCharacterLifetime fallbackController = {};
	};

	struct JoltCharacterRecord {
		PhysicsCharacterHandle handle = {};
		uint64_t ownerKey = 0;
		PhysicsCharacterDesc desc = {};
		JPH::RefConst<JPH::Shape> shape;
		std::unique_ptr<JPH::CharacterVirtual> character;
		PhysicsCharacterMoveResult lastResult = {};
		DirectX::XMFLOAT3 groundVelocity = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 lastContactNormal = { 0.0f, 1.0f, 0.0f };
		uint64_t groundOwnerKey = 0;
		const char* groundStateName = "None";
		float groundSupportMemorySeconds = 0.0f;
		uint32_t activeContactCount = 0;
		bool maxHitsExceeded = false;
		bool innerBody = false;
	};

	struct JoltContactPairRecord {
		uint64_t ownerA = 0;
		uint64_t ownerB = 0;
		PhysicsColliderRole roleA = PhysicsColliderRole::Wall;
		PhysicsColliderRole roleB = PhysicsColliderRole::Wall;
		DirectX::XMFLOAT3 point = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
		bool sensor = false;
		std::string label;
	};

	const PhysicsBodyDesc* FindBodyDesc(const std::vector<JoltBodyRecord>& bodies, JPH::BodyID bodyId) {
		for (const JoltBodyRecord& body : bodies) {
			if (body.id == bodyId) {
				return &body.desc;
			}
		}
		return nullptr;
	}

	class JoltQueryBodyFilter final : public JPH::BodyFilter {
	public:
		JoltQueryBodyFilter(const std::vector<JoltBodyRecord>& bodies, const PhysicsQueryFilter& filter)
			: mBodies(bodies)
			, mFilter(filter) {
		}

		bool ShouldCollide(const JPH::BodyID& bodyId) const override {
			const PhysicsBodyDesc* body = FindBodyDesc(mBodies, bodyId);
			return body && ShouldIncludeBodyForQuery(*body, mFilter);
		}

		bool ShouldCollideLocked(const JPH::Body& body) const override {
			const PhysicsBodyDesc* bodyDesc = FindBodyDesc(mBodies, body.GetID());
			return bodyDesc && ShouldIncludeBodyForQuery(*bodyDesc, mFilter);
		}

	private:
		const std::vector<JoltBodyRecord>& mBodies;
		PhysicsQueryFilter mFilter = {};
	};

	class JoltCharacterBodyFilter final : public JPH::BodyFilter {
	public:
		JoltCharacterBodyFilter(const std::vector<JoltBodyRecord>& bodies, uint64_t ownerKey)
			: mBodies(bodies)
			, mOwnerKey(ownerKey) {
		}

		bool ShouldCollide(const JPH::BodyID& bodyId) const override {
			const PhysicsBodyDesc* body = FindBodyDesc(mBodies, bodyId);
			if (!body) {
				return false;
			}
			return ShouldCollideDesc(*body);
		}

		bool ShouldCollideLocked(const JPH::Body& body) const override {
			if (body.GetUserData() == mOwnerKey) {
				return false;
			}
			const PhysicsBodyDesc* bodyDesc = FindBodyDesc(mBodies, body.GetID());
			if (!bodyDesc) {
				return false;
			}
			return ShouldCollideDesc(*bodyDesc);
		}

	private:
		bool ShouldCollideDesc(const PhysicsBodyDesc& body) const {
			if (body.ownerKey == mOwnerKey || IsTriggerRole(body) || body.role == PhysicsColliderRole::Character) {
				return false;
			}
			if (!PhysicsCollisionLayerMaskAllows(PhysicsCollisionLayer::Character, DefaultPhysicsCollisionMask(PhysicsCollisionLayer::Character), body.collisionLayer) ||
				!PhysicsCollisionLayerMaskAllows(body.collisionLayer, body.collisionMask, PhysicsCollisionLayer::Character)) {
				return false;
			}
			switch (body.role) {
			case PhysicsColliderRole::Ground:
			case PhysicsColliderRole::Wall:
			case PhysicsColliderRole::Kinematic:
			case PhysicsColliderRole::DynamicPlaceholder:
				return true;
			default:
				return false;
			}
		}

		const std::vector<JoltBodyRecord>& mBodies;
		uint64_t mOwnerKey = 0;
	};

	class JoltCharacterContactListener final : public JPH::CharacterContactListener {
	public:
		explicit JoltCharacterContactListener(const std::vector<JoltBodyRecord>& bodies)
			: mBodies(bodies) {
		}

		bool OnContactValidate(const JPH::CharacterVirtual*, const JPH::BodyID& bodyId, const JPH::SubShapeID&) override {
			const PhysicsBodyDesc* body = FindBodyDesc(mBodies, bodyId);
			return body &&
				!IsTriggerRole(*body) &&
				body->role != PhysicsColliderRole::Character &&
				PhysicsCollisionLayerMaskAllows(PhysicsCollisionLayer::Character, DefaultPhysicsCollisionMask(PhysicsCollisionLayer::Character), body->collisionLayer) &&
				PhysicsCollisionLayerMaskAllows(body->collisionLayer, body->collisionMask, PhysicsCollisionLayer::Character);
		}

		void OnContactAdded(
			const JPH::CharacterVirtual*,
			const JPH::BodyID& bodyId,
			const JPH::SubShapeID&,
			JPH::RVec3Arg,
			JPH::Vec3Arg,
			JPH::CharacterContactSettings& settings) override {
			Configure(bodyId, settings);
		}

		void OnContactPersisted(
			const JPH::CharacterVirtual*,
			const JPH::BodyID& bodyId,
			const JPH::SubShapeID&,
			JPH::RVec3Arg,
			JPH::Vec3Arg,
			JPH::CharacterContactSettings& settings) override {
			Configure(bodyId, settings);
		}

	private:
		void Configure(const JPH::BodyID& bodyId, JPH::CharacterContactSettings& settings) const {
			const PhysicsBodyDesc* body = FindBodyDesc(mBodies, bodyId);
			if (!body || IsTriggerRole(*body) || body->role == PhysicsColliderRole::Character) {
				settings.mCanPushCharacter = false;
				settings.mCanReceiveImpulses = false;
				return;
			}

			switch (body->role) {
			case PhysicsColliderRole::DynamicPlaceholder:
				// Dynamic props should receive impulses from the player, but they should
				// not become "moving ground" that controls jump/landing state.
				settings.mCanPushCharacter = false;
				settings.mCanReceiveImpulses = true;
				break;
			case PhysicsColliderRole::Ground:
			case PhysicsColliderRole::Wall:
			case PhysicsColliderRole::Kinematic:
				settings.mCanPushCharacter = true;
				settings.mCanReceiveImpulses = false;
				break;
			default:
				settings.mCanPushCharacter = false;
				settings.mCanReceiveImpulses = false;
				break;
			}
		}

		const std::vector<JoltBodyRecord>& mBodies;
	};

	class JoltPhysicsBackend final : public IPhysicsBackend {
	private:
		class ContactBridge final : public JPH::ContactListener {
		public:
			explicit ContactBridge(JoltPhysicsBackend& owner)
				: mOwner(owner) {
			}

			JPH::ValidateResult OnContactValidate(
				const JPH::Body& bodyA,
				const JPH::Body& bodyB,
				JPH::RVec3Arg,
				const JPH::CollideShapeResult&) override {
				const PhysicsBodyDesc* descA = FindBodyDesc(mOwner.mBodies, bodyA.GetID());
				const PhysicsBodyDesc* descB = FindBodyDesc(mOwner.mBodies, bodyB.GetID());
				if (descA && descB &&
					(!PhysicsCollisionLayerMaskAllows(descA->collisionLayer, descA->collisionMask, descB->collisionLayer) ||
						!PhysicsCollisionLayerMaskAllows(descB->collisionLayer, descB->collisionMask, descA->collisionLayer))) {
					return JPH::ValidateResult::RejectAllContactsForThisBodyPair;
				}
				return JPH::ValidateResult::AcceptAllContactsForThisBodyPair;
			}

			void OnContactAdded(
				const JPH::Body& bodyA,
				const JPH::Body& bodyB,
				const JPH::ContactManifold& manifold,
				JPH::ContactSettings&) override {
				mOwner.RecordJoltContact(bodyA, bodyB, manifold, false);
			}

			void OnContactPersisted(
				const JPH::Body& bodyA,
				const JPH::Body& bodyB,
				const JPH::ContactManifold& manifold,
				JPH::ContactSettings&) override {
				mOwner.RecordJoltContact(bodyA, bodyB, manifold, true);
			}

			void OnContactRemoved(const JPH::SubShapeIDPair& pair) override {
				mOwner.RecordJoltContactRemoved(pair);
			}

		private:
			JoltPhysicsBackend& mOwner;
		};

	public:
		JoltPhysicsBackend()
			: mContactBridge(*this)
			, mCharacterContactListener(mBodies) {
		}

		void Initialize() override {
			if (mInitialized) {
				return;
			}
			AddJoltGlobalRef();
			mFallback.Initialize();
			mTempAllocator = std::make_unique<JPH::TempAllocatorImpl>(16 * 1024 * 1024);
			const uint32_t workerCount = (std::max)(1u, std::thread::hardware_concurrency() > 1 ? std::thread::hardware_concurrency() - 1 : 1u);
			mJobSystem = std::make_unique<JPH::JobSystemThreadPool>(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, workerCount);
			mPhysicsSystem.Init(4096, 0, 8192, 4096, mBroadPhaseLayerInterface, mObjectVsBroadPhaseLayerFilter, mObjectLayerPairFilter);
			mPhysicsSystem.SetContactListener(&mContactBridge);
			mInitialized = true;
		}

		void Shutdown() override {
			if (mInitialized) {
				mPhysicsSystem.SetContactListener(nullptr);
				DestroyAllCharacters();
				DestroyAllBodies();
			}
			mJobSystem.reset();
			mTempAllocator.reset();
			if (mInitialized) {
				ReleaseJoltGlobalRef();
			}
			mInitialized = false;
			mFallback.Shutdown();
			mSimulationSteps = 0;
			mCharacterMoves = 0;
			mCharacterContacts = 0;
			mTerrainDesc = {};
			mTerrainSubmitted = false;
			mSyncGeneration = 0;
			mNextCharacterId = 1;
			mLastDeltaTime = 0.0f;
			{
				std::lock_guard<std::mutex> lock(mContactMutex);
				mContactEvents.clear();
				mContactPairCache.clear();
			}
		}

		void BeginFrame(float deltaTime) override {
			if (!mInitialized) {
				Initialize();
			}
			mLastFrameQueryHits = 0;
			mLastFrameBackendEvents = 0;
			const float dt = (std::max)(0.0f, (std::min)(deltaTime, 0.05f));
			mLastDeltaTime = dt;
			mLastCharacterVirtualActive = DebugSetting_PhysicsCharacterVirtual() && !mCharacters.empty();
			mLastCharacterGroundState = "None";
			mLastCharacterGroundOwnerKey = 0;
			mLastCharacterGroundVelocity = { 0.0f, 0.0f, 0.0f };
			mLastCharacterMaxHitsExceeded = false;
			{
				std::lock_guard<std::mutex> lock(mContactMutex);
				mContactEvents.clear();
			}
			{
				std::lock_guard<std::mutex> lock(mContactMutex);
				mLastFrameBackendEvents = static_cast<uint32_t>((std::min<size_t>)(mContactEvents.size(), (std::numeric_limits<uint32_t>::max)()));
			}
			ClearBodies();
			mFallback.BeginFrame(deltaTime);
		}

		void SetAuthoringDeltaTime(float deltaTime) override {
			mLastDeltaTime = (std::max)(0.0f, (std::min)(deltaTime, 0.05f));
		}

		void StepFixed(float fixedDeltaTime) override {
			if (!mInitialized) {
				Initialize();
			}
			const float dt = (std::max)(0.0f, (std::min)(fixedDeltaTime, 0.05f));
			if (dt > 0.0f && mTempAllocator && mJobSystem) {
				mPhysicsSystem.Update(dt, 1, mTempAllocator.get(), mJobSystem.get());
				RefreshDynamicBodyRecordsFromJolt();
				++mSimulationSteps;
			}
			std::lock_guard<std::mutex> lock(mContactMutex);
			mLastFrameBackendEvents = static_cast<uint32_t>((std::min<size_t>)(mContactEvents.size(), (std::numeric_limits<uint32_t>::max)()));
		}

		void ClearBodies() override {
			++mSyncGeneration;
			mFallback.ClearBodies();
		}

		void FinalizeBodies() override {
			if (mInitialized) {
				for (size_t i = 0; i < mBodies.size();) {
					if (mBodies[i].syncGeneration == mSyncGeneration) {
						++i;
						continue;
					}
					DestroyBodyAt(i);
				}
				mTerrainSubmitted = false;
				for (const JoltBodyRecord& record : mBodies) {
					if (record.desc.shape == PhysicsShapeType::HeightField) {
						mTerrainSubmitted = true;
						break;
					}
				}
				if (!mTerrainSubmitted) {
					mTerrainDesc = {};
				}
			}
			mFallback.FinalizeBodies();
		}

		void AddBody(const PhysicsBodyDesc& desc) override {
			if (!mInitialized) {
				Initialize();
			}
			if (desc.shape == PhysicsShapeType::HeightField) {
				return;
			}
			mFallback.AddBody(desc);
			UpsertJoltBody(desc);
		}

		void SetTerrain(const PhysicsTerrainDesc& desc) override {
			if (!mInitialized) {
				Initialize();
			}
			mFallback.SetTerrain(desc);
			UpsertJoltTerrain(desc);
		}

		void ClearTerrain() override {
			mFallback.ClearTerrain();
			for (size_t i = 0; i < mBodies.size();) {
				if (mBodies[i].desc.shape == PhysicsShapeType::HeightField) {
					DestroyBodyAt(i);
					continue;
				}
				++i;
			}
			mTerrainDesc = {};
			mTerrainSubmitted = false;
		}

		size_t ReadBodyStates(PhysicsBodyState* outStates, size_t maxStates) const override {
			if (!mInitialized || !outStates || maxStates == 0) {
				return 0;
			}
			const JPH::BodyInterface& bodyInterface = mPhysicsSystem.GetBodyInterface();
			size_t written = 0;
			for (const JoltBodyRecord& record : mBodies) {
				if (record.desc.bodyType != PhysicsBodyType::Dynamic || IsTriggerRole(record.desc)) {
					continue;
				}
				JPH::RVec3 position = JPH::RVec3::sZero();
				JPH::Quat rotation = JPH::Quat::sIdentity();
				JPH::Vec3 linearVelocity = JPH::Vec3::sZero();
				JPH::Vec3 angularVelocity = JPH::Vec3::sZero();
				bodyInterface.GetPositionAndRotation(record.id, position, rotation);
				bodyInterface.GetLinearAndAngularVelocity(record.id, linearVelocity, angularVelocity);

				PhysicsBodyState& state = outStates[written++];
				state.ownerKey = record.desc.ownerKey;
				state.bodyType = record.desc.bodyType;
				state.role = record.desc.role;
				state.position = FromJoltRVec3(position);
				state.rotation = FromJoltQuat(rotation);
				state.linearVelocity = FromJoltVec3(linearVelocity);
				state.angularVelocity = FromJoltVec3(angularVelocity);
				state.active = bodyInterface.IsActive(record.id);
				if (written >= maxStates) {
					break;
				}
			}
			return written;
		}

		size_t DrainEvents(PhysicsContactEvent* outEvents, size_t maxEvents) override {
			if (!outEvents || maxEvents == 0) {
				return 0;
			}
			std::lock_guard<std::mutex> lock(mContactMutex);
			const size_t count = (std::min)(maxEvents, mContactEvents.size());
			for (size_t i = 0; i < count; ++i) {
				outEvents[i] = mContactEvents[i];
			}
			if (count > 0) {
				mContactEvents.erase(mContactEvents.begin(), mContactEvents.begin() + count);
			}
			return count;
		}

		PhysicsImpulseResult ApplyImpulse(const PhysicsImpulseRequest& request) override {
			++mImpulseRequests;
			mLastImpulseOwnerKey = request.ownerKey;
			mLastImpulse = request.impulse;
			mLastAngularImpulse = request.angularImpulse;

			PhysicsImpulseResult result = {};
			result.ownerKey = request.ownerKey;
			if (!mInitialized) {
				result.status = "BackendNotInitialized";
				++mImpulseMisses;
				mLastImpulseStatus = result.status;
				return result;
			}

			JoltBodyRecord* target = nullptr;
			for (JoltBodyRecord& record : mBodies) {
				if (record.desc.ownerKey == request.ownerKey) {
					target = &record;
					break;
				}
			}
			if (!target) {
				result.status = "BodyNotFound";
				++mImpulseMisses;
				mLastImpulseStatus = result.status;
				return result;
			}

			result.foundBody = true;
			result.dynamicBody = target->desc.bodyType == PhysicsBodyType::Dynamic && !IsTriggerRole(target->desc);
			if (!result.dynamicBody) {
				result.status = "NotDynamicBody";
				++mImpulseMisses;
				mLastImpulseStatus = result.status;
				return result;
			}

			const bool hasLinear = LengthSq(request.impulse) > 1.0e-8f;
			const bool hasAngular = LengthSq(request.angularImpulse) > 1.0e-8f;
			if (!hasLinear && !hasAngular) {
				result.status = "ZeroImpulse";
				++mImpulseMisses;
				mLastImpulseStatus = result.status;
				return result;
			}

			JPH::BodyInterface& bodyInterface = mPhysicsSystem.GetBodyInterface();
			if (request.wake) {
				bodyInterface.ActivateBody(target->id);
			}
			if (hasLinear) {
				const JPH::Vec3 impulse = ToJoltVec3(ClampLength(request.impulse, 1000.0f));
				if (request.useWorldPoint) {
					bodyInterface.AddImpulse(target->id, impulse, ToJoltRVec3(request.worldPoint));
				}
				else {
					bodyInterface.AddImpulse(target->id, impulse);
				}
			}
			if (hasAngular) {
				bodyInterface.AddAngularImpulse(target->id, ToJoltVec3(ClampLength(request.angularImpulse, 1000.0f)));
			}
			JPH::Vec3 linearVelocity = JPH::Vec3::sZero();
			JPH::Vec3 angularVelocity = JPH::Vec3::sZero();
			bodyInterface.GetLinearAndAngularVelocity(target->id, linearVelocity, angularVelocity);
			target->desc.linearVelocity = FromJoltVec3(linearVelocity);
			target->desc.angularVelocity = FromJoltVec3(angularVelocity);

			result.applied = true;
			result.status = "Applied";
			++mImpulseApplied;
			mLastImpulseStatus = result.status;
			return result;
		}

		PhysicsForceResult ApplyForce(const PhysicsForceRequest& request) override {
			++mForceRequests;
			mLastForceOwnerKey = request.ownerKey;
			mLastForce = request.force;
			mLastTorque = request.torque;

			PhysicsForceResult result = {};
			result.ownerKey = request.ownerKey;
			if (!mInitialized) {
				result.status = "BackendNotInitialized";
				++mForceMisses;
				mLastForceStatus = result.status;
				return result;
			}

			JoltBodyRecord* target = nullptr;
			for (JoltBodyRecord& record : mBodies) {
				if (record.desc.ownerKey == request.ownerKey) {
					target = &record;
					break;
				}
			}
			if (!target) {
				result.status = "BodyNotFound";
				++mForceMisses;
				mLastForceStatus = result.status;
				return result;
			}

			result.foundBody = true;
			result.dynamicBody = target->desc.bodyType == PhysicsBodyType::Dynamic && !IsTriggerRole(target->desc);
			if (!result.dynamicBody) {
				result.status = "NotDynamicBody";
				++mForceMisses;
				mLastForceStatus = result.status;
				return result;
			}

			const bool hasForce = LengthSq(request.force) > 1.0e-8f;
			const bool hasTorque = LengthSq(request.torque) > 1.0e-8f;
			if (!hasForce && !hasTorque) {
				result.status = "ZeroForce";
				++mForceMisses;
				mLastForceStatus = result.status;
				return result;
			}

			JPH::BodyInterface& bodyInterface = mPhysicsSystem.GetBodyInterface();
			const JPH::EActivation activation = request.wake ? JPH::EActivation::Activate : JPH::EActivation::DontActivate;
			if (hasForce) {
				const JPH::Vec3 force = ToJoltVec3(ClampLength(request.force, 5000.0f));
				if (request.useWorldPoint) {
					bodyInterface.AddForce(target->id, force, ToJoltRVec3(request.worldPoint), activation);
				}
				else {
					bodyInterface.AddForce(target->id, force, activation);
				}
			}
			if (hasTorque) {
				bodyInterface.AddTorque(target->id, ToJoltVec3(ClampLength(request.torque, 5000.0f)), activation);
			}

			result.applied = true;
			result.status = "Applied";
			++mForceApplied;
			mLastForceStatus = result.status;
			return result;
		}

		PhysicsCharacterMoveResult MoveCharacter(const PhysicsCharacterMoveRequest& request) override {
			if (!DebugSetting_PhysicsCharacterVirtual()) {
				return MoveCharacterFallback(request);
			}
			return MoveCharacterVirtual(request);
		}

		void PruneCharacterControllers(const void* domain, PhysicsCharacterKeepPredicate keep) override {
			if (!domain || !keep) return;
			const size_t fallbackCount = mFallback.CharacterControllerCount();
			mFallback.PruneCharacterControllers(domain, keep);
			// When virtual characters are disabled a move installs a native kinematic
			// proxy. Its frame stamp can still be current between fixed substeps.
			if (mFallback.CharacterControllerCount() != fallbackCount) {
				for (size_t i = 0; i < mBodies.size();) {
					const auto& binding = mBodies[i].fallbackController;
					if (binding.domain == domain && !keep(binding)) DestroyBodyAt(i);
					else ++i;
				}
			}
			mCharacters.erase(std::remove_if(mCharacters.begin(), mCharacters.end(), [&](JoltCharacterRecord& record) {
				if (record.desc.lifetime.domain != domain || keep(record.desc.lifetime)) return false;
				ReleaseVirtualCharacter(record);
				return true;
			}), mCharacters.end());
		}

		PhysicsRaycastHit Raycast(const PhysicsRaycastRequest& request) const override {
			++mRaycastQueries;
			if (!mInitialized || request.maxDistance <= 0.0f) {
				return {};
			}
			const DirectX::XMFLOAT3 direction = NormalizeOrDefault(request.direction, { 0.0f, -1.0f, 0.0f });
			const JPH::RRayCast ray(ToJoltRVec3(request.origin), ToJoltVec3({
				direction.x * request.maxDistance,
				direction.y * request.maxDistance,
				direction.z * request.maxDistance
			}));
			JPH::RayCastResult result;
			JoltQueryBodyFilter bodyFilter(mBodies, request.filter);
			if (!mPhysicsSystem.GetNarrowPhaseQuery().CastRay(ray, result, {}, {}, bodyFilter)) {
				return {};
			}
			const PhysicsBodyDesc* body = FindBodyDesc(mBodies, result.mBodyID);
			if (!body) {
				return {};
			}
			++mSceneQueryHits;
			++mLastFrameQueryHits;
			const float distance = (std::max)(0.0f, result.mFraction * request.maxDistance);
			const JPH::RVec3 hitPoint = ray.GetPointOnRay(result.mFraction);
			DirectX::XMFLOAT3 normal = { -direction.x, -direction.y, -direction.z };
			JPH::BodyLockRead bodyLock(mPhysicsSystem.GetBodyLockInterface(), result.mBodyID);
			if (bodyLock.Succeeded()) {
				normal = FromJoltVec3(bodyLock.GetBody().GetWorldSpaceSurfaceNormal(result.mSubShapeID2, hitPoint));
			}
			PhysicsRaycastHit hit = {};
			hit.hit = true;
			hit.ownerKey = body->ownerKey;
			hit.shape = body->shape;
			hit.role = body->role;
			hit.position = FromJoltRVec3(hitPoint);
			hit.normal = NormalizeOrDefault(normal, { -direction.x, -direction.y, -direction.z });
			hit.distance = distance;
			hit.debugName = body->debugName;
			return hit;
		}

		size_t Overlap(const PhysicsOverlapRequest& request, PhysicsOverlapHit* outHits, size_t maxHits) const override {
			++mOverlapQueries;
			if (!mInitialized || !outHits || maxHits == 0) {
				return 0;
			}
			JPH::RefConst<JPH::Shape> shape = CreateJoltShape(request);
			JPH::CollideShapeSettings settings;
			settings.mMaxSeparationDistance = 0.0f;
			JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
			JoltQueryBodyFilter bodyFilter(mBodies, request.filter);
			const JPH::RMat44 transform = JPH::RMat44::sRotationTranslation(ToJoltQuat(request.rotation), ToJoltRVec3(request.center));
			mPhysicsSystem.GetNarrowPhaseQuery().CollideShape(
				shape,
				JPH::Vec3::sOne(),
				transform,
				settings,
				ToJoltRVec3(request.center),
				collector,
				{},
				{},
				bodyFilter);
			collector.Sort();
			size_t written = 0;
			for (const JPH::CollideShapeResult& result : collector.mHits) {
				const PhysicsBodyDesc* body = FindBodyDesc(mBodies, result.mBodyID2);
				if (!body) {
					continue;
				}
				bool duplicate = false;
				for (size_t i = 0; i < written; ++i) {
					if (outHits[i].ownerKey == body->ownerKey) {
						duplicate = true;
						break;
					}
				}
				if (duplicate) {
					continue;
				}
				PhysicsOverlapHit& hit = outHits[written++];
				hit.ownerKey = body->ownerKey;
				hit.shape = body->shape;
				hit.role = body->role;
				hit.center = body->center;
				hit.debugName = body->debugName;
				if (written >= maxHits) {
					break;
				}
			}
			if (written > 0) {
				mSceneQueryHits += written;
				mLastFrameQueryHits += static_cast<uint32_t>(written);
			}
			return written;
		}

		PhysicsSweepHit Sweep(const PhysicsSweepRequest& request) const override {
			++mSweepQueries;
			if (!mInitialized) {
				return {};
			}
			DirectX::XMFLOAT3 delta = {
				request.target.x - request.origin.x,
				request.target.y - request.origin.y,
				request.target.z - request.origin.z
			};
			if (LengthSq(delta) <= 1.0e-8f) {
				delta = request.direction;
			}
			const float distance = Length(delta);
			mLastSweep.valid = true;
			mLastSweep.start = request.origin;
			mLastSweep.end = {
				request.origin.x + delta.x,
				request.origin.y + delta.y,
				request.origin.z + delta.z
			};
			mLastSweep.radius = request.radius;
			mLastSweep.height = request.height;
			mLastSweepSkinWidth = request.skinWidth;
			if (distance <= 1.0e-5f) {
				mLastSweep.hit = {};
				return {};
			}
			JPH::RefConst<JPH::Shape> shape = CreateJoltShape(request);
			const JPH::RMat44 startTransform = JPH::RMat44::sRotationTranslation(ToJoltQuat(request.rotation), ToJoltRVec3(request.origin));
			const JPH::RShapeCast shapeCast(
				shape,
				JPH::Vec3::sOne(),
				startTransform,
				ToJoltVec3(delta));
			JPH::ShapeCastSettings settings;
			settings.mReturnDeepestPoint = true;
			settings.mUseShrunkenShapeAndConvexRadius = false;
			JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
			JoltQueryBodyFilter bodyFilter(mBodies, request.filter);
			mPhysicsSystem.GetNarrowPhaseQuery().CastShape(
				shapeCast,
				settings,
				ToJoltRVec3(request.origin),
				collector,
				{},
				{},
				bodyFilter);
			if (!collector.HadHit()) {
				mLastSweep.hit = {};
				return {};
			}
			const JPH::ShapeCastResult& result = collector.mHit;
			const PhysicsBodyDesc* body = FindBodyDesc(mBodies, result.mBodyID2);
			if (!body) {
				mLastSweep.hit = {};
				return {};
			}
			++mSweepHits;
			++mSceneQueryHits;
			++mLastFrameQueryHits;
			const float fraction = (std::max)(0.0f, (std::min)(result.mFraction, 1.0f));
			PhysicsSweepHit hit = {};
			hit.hit = true;
			hit.startPenetrating = result.mFraction <= 0.0f && result.mPenetrationDepth > 0.0f;
			hit.ownerKey = body->ownerKey;
			hit.shape = body->shape;
			hit.role = body->role;
			hit.position = {
				request.origin.x + delta.x * fraction,
				request.origin.y + delta.y * fraction,
				request.origin.z + delta.z * fraction
			};
			const DirectX::XMFLOAT3 penetrationAxis = FromJoltVec3(result.mPenetrationAxis);
			hit.normal = NormalizeOrDefault({ -penetrationAxis.x, -penetrationAxis.y, -penetrationAxis.z }, NormalizeOrDefault({ -delta.x, -delta.y, -delta.z }, { 0.0f, 1.0f, 0.0f }));
			hit.distance = fraction * distance;
			hit.fraction = fraction;
			hit.penetrationDepth = (std::max)(0.0f, result.mPenetrationDepth);
			hit.debugName = body->debugName;
			mLastSweep.hit = hit;
			return hit;
		}

		DirectX::XMFLOAT3 ResolveCameraPosition(const DirectX::XMFLOAT3& focus, const DirectX::XMFLOAT3& desiredPosition, float radius, bool* outBlocked) const override {
			return mFallback.ResolveCameraPosition(focus, desiredPosition, radius, outBlocked);
		}

		void BuildDebugDraw(DebugDrawSystem& debugDraw, const DebugDrawSettings& settings) const override {
			if (!settings.enabled || !settings.IsCategoryEnabled(DebugDrawCategory::Physics)) {
				return;
			}
			const DebugDrawDepthMode depthMode = settings.depthTest ? DebugDrawDepthMode::DepthTest : DebugDrawDepthMode::XRay;
			const DebugDrawDepthMode helperDepthMode = settings.xray ? DebugDrawDepthMode::XRay : depthMode;
			for (const JoltBodyRecord& record : mBodies) {
				const PhysicsBodyDesc& body = record.desc;
				const DirectX::XMFLOAT4 color = JoltRoleColor(body.role, mLastCharacterVirtualActive);
				const uint32_t owner = static_cast<uint32_t>(body.ownerKey & 0xffffffffu);
				const DebugDrawDepthMode mode = body.role == PhysicsColliderRole::Trigger || body.role == PhysicsColliderRole::Character
					? helperDepthMode
					: depthMode;
				switch (body.shape) {
				case PhysicsShapeType::HeightField:
					break;
				case PhysicsShapeType::Sphere:
					debugDraw.DrawSphere(body.center, body.radius, color, DebugDrawCategory::Physics, mode, owner, 0.0f, 48);
					break;
				case PhysicsShapeType::Capsule:
					debugDraw.DrawOrientedCapsule(body.center, body.radius, body.height, body.rotation, color, DebugDrawCategory::Physics, mode, owner, 0.0f, 32);
					break;
				case PhysicsShapeType::Box:
				default:
					debugDraw.DrawOrientedBox(body.center, body.halfExtents, body.rotation, color, DebugDrawCategory::Physics, mode, owner);
					break;
				}
			}
			if (mTerrainSubmitted) {
				DrawPhysicsTerrainHeightField(debugDraw,
					mTerrainDesc,
					{ 0.18f, 0.95f, 0.38f, 0.65f },
					helperDepthMode);
			}
			if (mLastSweep.valid) {
				const DirectX::XMFLOAT4 pathColor = mLastSweep.hit.hit
					? DirectX::XMFLOAT4{ 1.0f, 0.92f, 0.18f, 0.96f }
					: DirectX::XMFLOAT4{ 0.52f, 0.72f, 1.0f, 0.80f };
				debugDraw.DrawLine(mLastSweep.start, mLastSweep.end, pathColor, DebugDrawCategory::Physics, helperDepthMode);
				debugDraw.DrawCapsule(mLastSweep.start,
					(std::max)(0.01f, mLastSweep.radius),
					(std::max)(mLastSweep.radius * 2.0f, mLastSweep.height),
					{ 0.45f, 0.80f, 1.0f, 0.35f },
					DebugDrawCategory::Physics,
					helperDepthMode,
					0,
					0.0f,
					12);
				debugDraw.DrawCapsule(mLastSweep.end,
					(std::max)(0.01f, mLastSweep.radius),
					(std::max)(mLastSweep.radius * 2.0f, mLastSweep.height),
					{ 1.0f, 0.85f, 0.25f, 0.42f },
					DebugDrawCategory::Physics,
					helperDepthMode,
					0,
					0.0f,
					12);
				if (mLastSweep.hit.hit) {
					const DirectX::XMFLOAT3 normalEnd = {
						mLastSweep.hit.position.x + mLastSweep.hit.normal.x * 0.65f,
						mLastSweep.hit.position.y + mLastSweep.hit.normal.y * 0.65f,
						mLastSweep.hit.position.z + mLastSweep.hit.normal.z * 0.65f
					};
					debugDraw.DrawSphere(mLastSweep.hit.position,
						0.08f,
						{ 1.0f, 0.35f, 0.15f, 0.95f },
						DebugDrawCategory::Physics,
						helperDepthMode,
						static_cast<uint32_t>(mLastSweep.hit.ownerKey & 0xffffffffu),
						0.0f,
						12);
					debugDraw.DrawArrow(mLastSweep.hit.position,
						normalEnd,
						{ 1.0f, 0.22f, 0.15f, 0.95f },
						DebugDrawCategory::Physics,
						helperDepthMode,
						static_cast<uint32_t>(mLastSweep.hit.ownerKey & 0xffffffffu));
				}
			}
			for (const JoltCharacterRecord& record : mCharacters) {
				if (!record.character) {
					continue;
				}
				const DirectX::XMFLOAT3 bottom = FromJoltRVec3(record.character->GetPosition());
				const DirectX::XMFLOAT3 center = {
					bottom.x,
					bottom.y + record.desc.height * 0.5f,
					bottom.z
				};
				const DirectX::XMFLOAT4 color = record.lastResult.grounded
					? DirectX::XMFLOAT4{ 0.15f, 1.0f, 0.35f, 0.95f }
					: DirectX::XMFLOAT4{ 1.0f, 0.18f, 0.12f, 0.95f };
				debugDraw.DrawCapsule(center, record.desc.radius, record.desc.height, color, DebugDrawCategory::Physics, depthMode, 0, 0.0f, 32);
				const DirectX::XMFLOAT3 groundNormalEnd = {
					bottom.x + record.lastResult.groundNormal.x * 0.65f,
					bottom.y + 0.05f + record.lastResult.groundNormal.y * 0.65f,
					bottom.z + record.lastResult.groundNormal.z * 0.65f
				};
				debugDraw.DrawLine({ bottom.x, bottom.y + 0.05f, bottom.z }, groundNormalEnd, { 0.25f, 0.85f, 1.0f, 0.9f }, DebugDrawCategory::Physics, depthMode);
				if (Length(record.groundVelocity) > 0.01f) {
					debugDraw.DrawArrow({ bottom.x, bottom.y + 0.2f, bottom.z },
						{ bottom.x + record.groundVelocity.x * 0.4f, bottom.y + 0.2f + record.groundVelocity.y * 0.4f, bottom.z + record.groundVelocity.z * 0.4f },
						{ 1.0f, 0.8f, 0.2f, 0.9f },
						DebugDrawCategory::Physics,
						depthMode);
				}
			}
		}

		PhysicsWorldStats GetStats() const override {
			PhysicsWorldStats stats = mFallback.GetStats();
			stats.backendName = "Jolt";
			stats.backendStatus = mLastCharacterVirtualActive
				? "Jolt rigid body world active; CharacterVirtual controller active."
				: "Jolt rigid body world active; CharacterVirtual available, waiting for character move.";
			stats.backendKind = PhysicsBackendKind::Jolt;
			stats.realBackend = true;
			stats.fallbackActive = !mLastCharacterVirtualActive;
			stats.bodies = mBodies.size();
			stats.terrainSubmitted = mTerrainSubmitted;
			stats.terrainBodies = mTerrainSubmitted ? 1u : 0u;
			stats.terrainSampleCount = mTerrainDesc.sampleCount;
			stats.terrainSpacing = mTerrainDesc.spacing;
			stats.simulationSteps = mSimulationSteps;
			stats.characters = mCharacters.size();
			stats.characterVirtualCount = mCharacters.size();
			stats.characterVirtualActive = mLastCharacterVirtualActive;
			stats.characterMoves = mCharacterMoves;
			stats.characterContacts = mCharacterContacts;
			stats.characterGroundState = mLastCharacterGroundState;
			stats.groundOwnerKey = mLastCharacterGroundOwnerKey;
			stats.groundVelocity = mLastCharacterGroundVelocity;
			stats.maxHitsExceeded = mLastCharacterMaxHitsExceeded;
			if (!mCharacters.empty()) {
				const JoltCharacterRecord& character = mCharacters.back();
				stats.lastCharacterGrounded = character.lastResult.grounded;
				stats.lastCharacterY = character.lastResult.position.y;
				stats.lastCharacterVelocityY = character.lastResult.velocity.y;
				stats.lastCharacterGroundY = character.lastResult.grounded ? character.lastResult.position.y : 0.0f;
				stats.lastFrameContacts = character.activeContactCount;
				stats.lastCharacterStepHeight = character.desc.stepHeight;
				stats.lastCollisionRole = character.activeContactCount > 0 ? "CharacterVirtual" : "None";
			}
			stats.raycastQueries = mRaycastQueries;
			stats.overlapQueries = mOverlapQueries;
			stats.sweepQueries = mSweepQueries;
			stats.sweepHits = mSweepHits;
			stats.sceneQueryHits = mSceneQueryHits;
			stats.backendContactEvents = mBackendContactEvents;
			stats.backendTriggerEvents = mBackendTriggerEvents;
			stats.impulseRequests = mImpulseRequests;
			stats.impulseApplied = mImpulseApplied;
			stats.impulseMisses = mImpulseMisses;
			stats.lastImpulseOwnerKey = mLastImpulseOwnerKey;
			stats.lastImpulse = mLastImpulse;
			stats.lastAngularImpulse = mLastAngularImpulse;
			stats.lastImpulseStatus = mLastImpulseStatus;
			stats.forceRequests = mForceRequests;
			stats.forceApplied = mForceApplied;
			stats.forceMisses = mForceMisses;
			stats.lastForceOwnerKey = mLastForceOwnerKey;
			stats.lastForce = mLastForce;
			stats.lastTorque = mLastTorque;
			stats.lastForceStatus = mLastForceStatus;
			stats.lastFrameBackendEvents = mLastFrameBackendEvents;
			stats.lastFrameQueryHits = mLastFrameQueryHits;
			stats.lastSweepStartPenetrating = mLastSweep.hit.startPenetrating;
			stats.lastSweepDistance = mLastSweep.hit.distance;
			stats.lastSweepSkinWidth = mLastSweepSkinWidth;
			stats.lastSweepNormal = mLastSweep.hit.normal;
			stats.lastSweepRole = mLastSweep.hit.hit ? RoleName(mLastSweep.hit.role) : "None";
			stats.staticBoxes = 0;
			stats.groundBodies = 0;
			stats.wallBodies = 0;
			stats.triggerBodies = 0;
			stats.kinematicBodies = 0;
			stats.dynamicPlaceholderBodies = 0;
			stats.dynamicActiveBodies = 0;
			stats.dynamicSleepingBodies = 0;
			const JPH::BodyInterface& bodyInterface = mPhysicsSystem.GetBodyInterface();
			for (const JoltBodyRecord& record : mBodies) {
				const PhysicsBodyDesc& body = record.desc;
				const size_t materialIndex = static_cast<size_t>(body.materialId);
				if (materialIndex < stats.materialBodyCounts.size()) {
					++stats.materialBodyCounts[materialIndex];
				}
				const size_t layerIndex = static_cast<size_t>(body.collisionLayer);
				if (layerIndex < stats.collisionLayerBodyCounts.size()) {
					++stats.collisionLayerBodyCounts[layerIndex];
				}
				if (body.shape == PhysicsShapeType::Box && body.bodyType == PhysicsBodyType::Static) {
					++stats.staticBoxes;
				}
				switch (body.role) {
				case PhysicsColliderRole::Ground: ++stats.groundBodies; break;
				case PhysicsColliderRole::Wall: ++stats.wallBodies; break;
				case PhysicsColliderRole::Trigger: ++stats.triggerBodies; break;
				case PhysicsColliderRole::Character: ++stats.characterCapsules; break;
				case PhysicsColliderRole::Kinematic: ++stats.kinematicBodies; break;
				case PhysicsColliderRole::DynamicPlaceholder:
					++stats.dynamicPlaceholderBodies;
					if (body.bodyType == PhysicsBodyType::Dynamic && !IsTriggerRole(body)) {
						if (bodyInterface.IsActive(record.id)) {
							++stats.dynamicActiveBodies;
						}
						else {
							++stats.dynamicSleepingBodies;
						}
					}
					break;
				default: break;
				}
			}
			stats.lastCollisionRole = stats.lastCollisionRole ? stats.lastCollisionRole : RoleName(PhysicsColliderRole::Wall);
			return stats;
		}

	private:
		PhysicsCharacterMoveResult MoveCharacterFallback(const PhysicsCharacterMoveRequest& request) {
			PhysicsCharacterMoveResult result = mFallback.MoveCharacter(request);
			PhysicsBodyDesc characterBody = {};
			characterBody.ownerKey = request.desc.ownerKey;
			characterBody.shape = PhysicsShapeType::Capsule;
			characterBody.bodyType = PhysicsBodyType::Kinematic;
			characterBody.role = PhysicsColliderRole::Character;
			characterBody.materialId = PhysicsMaterialId::Character;
			characterBody.collisionLayer = PhysicsCollisionLayer::Character;
			characterBody.collisionMask = DefaultPhysicsCollisionMask(characterBody.collisionLayer);
			characterBody.center = {
				result.position.x,
				result.position.y + (std::max)(request.desc.radius * 2.0f, request.desc.height) * 0.5f,
				result.position.z
			};
			characterBody.radius = request.desc.radius;
			characterBody.height = request.desc.height;
			characterBody.linearVelocity = result.velocity;
			characterBody.gravityFactor = 0.0f;
			characterBody.debugName = request.desc.debugName;
			ApplyPhysicsMaterialPreset(characterBody);
			UpsertJoltBody(characterBody, request.desc.lifetime);
			return result;
		}

		bool CharacterDescMatches(const JoltCharacterRecord& record, const PhysicsCharacterDesc& desc, bool innerBody) const {
			return NearlyEqual(record.desc.radius, desc.radius, 0.001f) &&
				NearlyEqual(record.desc.height, desc.height, 0.001f) &&
				NearlyEqual(record.desc.skinWidth, desc.skinWidth, 0.001f) &&
				NearlyEqual(record.desc.maxSlopeAngleDeg, desc.maxSlopeAngleDeg, 0.01f) &&
				NearlyEqual(record.desc.mass, desc.mass, 0.01f) &&
				NearlyEqual(record.desc.maxStrength, desc.maxStrength, 0.01f) &&
				NearlyEqual(record.desc.predictiveContactDistance, desc.predictiveContactDistance, 0.001f) &&
				record.innerBody == innerBody;
		}

		const PhysicsBodyDesc* FindBodyDescByOwnerKey(uint64_t ownerKey) const {
			for (const JoltBodyRecord& body : mBodies) {
				if (body.desc.ownerKey == ownerKey) {
					return &body.desc;
				}
			}
			return nullptr;
		}

		const PhysicsBodyDesc* GetCharacterGroundBodyDesc(const JPH::CharacterVirtual& character) const {
			return FindBodyDescByOwnerKey(character.GetGroundUserData());
		}

		bool IsStableCharacterGround(const JPH::CharacterVirtual& character) const {
			if (character.GetGroundState() != JPH::CharacterBase::EGroundState::OnGround) {
				return false;
			}
			const PhysicsBodyDesc* ground = GetCharacterGroundBodyDesc(character);
			return ground && ground->role == PhysicsColliderRole::Ground;
		}

		bool IsCharacterJumpSupport(const JPH::CharacterVirtual& character) const {
			if (character.GetGroundState() != JPH::CharacterBase::EGroundState::OnGround) {
				return false;
			}
			const PhysicsBodyDesc* ground = GetCharacterGroundBodyDesc(character);
			if (!ground || IsTriggerRole(*ground) || ground->role == PhysicsColliderRole::Character) {
				return false;
			}
			return ground->role == PhysicsColliderRole::Ground ||
				ground->role == PhysicsColliderRole::Wall ||
				ground->role == PhysicsColliderRole::Kinematic ||
				ground->role == PhysicsColliderRole::DynamicPlaceholder;
		}

		void DestroyTerrainBody() {
			for (size_t i = 0; i < mBodies.size();) {
				if (mBodies[i].desc.shape == PhysicsShapeType::HeightField) {
					DestroyBodyAt(i);
				}
				else {
					++i;
				}
			}
			mTerrainDesc = {};
			mTerrainSubmitted = false;
		}

		void UpsertJoltTerrain(const PhysicsTerrainDesc& desc) {
			if (!IsValidTerrainDesc(desc)) {
				DestroyTerrainBody();
				return;
			}
			if (mTerrainSubmitted && SamePhysicsTerrainSnapshot(mTerrainDesc, desc)) {
				for (JoltBodyRecord& record : mBodies) {
					if (record.desc.shape == PhysicsShapeType::HeightField && record.desc.ownerKey == desc.ownerKey) {
						record.syncGeneration = mSyncGeneration;
						return;
					}
				}
			}
			const size_t sampleTotal = static_cast<size_t>(desc.sampleCount) * desc.sampleCount;
			const bool recreate =
				!mTerrainSubmitted ||
				mTerrainDesc.ownerKey != desc.ownerKey ||
				mTerrainDesc.sampleCount != desc.sampleCount ||
				!NearlyEqual(mTerrainDesc.spacing, desc.spacing, 0.0001f) ||
				!NearlyEqual(mTerrainDesc.origin.x, desc.origin.x, 0.0001f) ||
				!NearlyEqual(mTerrainDesc.origin.y, desc.origin.y, 0.0001f) ||
				!NearlyEqual(mTerrainDesc.origin.z, desc.origin.z, 0.0001f) ||
				mTerrainDesc.heights.size() < sampleTotal ||
				mTerrainDesc.heights != desc.heights;
			if (recreate) {
				DestroyTerrainBody();
				JPH::RefConst<JPH::Shape> shape = CreateJoltHeightFieldShape(desc);
				if (!shape) {
					return;
				}
				const PhysicsMaterialPreset& preset = GetPhysicsMaterialPreset(desc.materialId);
				JPH::BodyCreationSettings settings(
					shape,
					JPH::RVec3::sZero(),
					JPH::Quat::sIdentity(),
					JPH::EMotionType::Static,
					JoltObjectLayers::NonMoving);
				settings.mIsSensor = false;
				settings.mCollideKinematicVsNonDynamic = true;
				settings.mFriction = preset.friction;
				settings.mRestitution = preset.restitution;
				settings.mUserData = desc.ownerKey;
				JPH::BodyID id = mPhysicsSystem.GetBodyInterface().CreateAndAddBody(settings, JPH::EActivation::DontActivate);
				if (id.IsInvalid()) {
					return;
				}
				float minHeight = (std::numeric_limits<float>::max)();
				float maxHeight = -(std::numeric_limits<float>::max)();
				for (size_t i = 0; i < sampleTotal; ++i) {
					minHeight = (std::min)(minHeight, desc.heights[i]);
					maxHeight = (std::max)(maxHeight, desc.heights[i]);
				}
				PhysicsBodyDesc body = {};
				body.ownerKey = desc.ownerKey;
				body.shape = PhysicsShapeType::HeightField;
				body.bodyType = PhysicsBodyType::Static;
				body.role = PhysicsColliderRole::Ground;
				body.materialId = desc.materialId;
				body.collisionLayer = desc.collisionLayer;
				body.collisionMask = desc.collisionMask != 0 ? desc.collisionMask : DefaultPhysicsCollisionMask(body.collisionLayer);
				body.center = {
					desc.origin.x + static_cast<float>(desc.sampleCount - 1) * desc.spacing * 0.5f,
					desc.origin.y + (minHeight + maxHeight) * 0.5f,
					desc.origin.z + static_cast<float>(desc.sampleCount - 1) * desc.spacing * 0.5f
				};
				body.halfExtents = {
					static_cast<float>(desc.sampleCount - 1) * desc.spacing * 0.5f,
					(std::max)(0.05f, (maxHeight - minHeight) * 0.5f),
					static_cast<float>(desc.sampleCount - 1) * desc.spacing * 0.5f
				};
				body.debugName = desc.debugName;
				mBodies.push_back({ id, body, mSyncGeneration });
			}
			else {
				for (JoltBodyRecord& record : mBodies) {
					if (record.desc.shape == PhysicsShapeType::HeightField) {
						record.syncGeneration = mSyncGeneration;
						break;
					}
				}
			}
			mTerrainDesc = desc;
			mTerrainSubmitted = true;
		}

		bool TryWalkGroundStairs(const PhysicsCharacterMoveRequest& request,
			JPH::CharacterVirtual& character, JPH::RVec3Arg startPosition,
			JPH::Vec3Arg horizontal, float dt) {
			const float desired = horizontal.Length() * dt;
			if (desired <= 1.0e-6f || request.desc.stepHeight <= 0.0f || !character.CanWalkStairs(horizontal)) return false;
			const JPH::Vec3 forward = horizontal.Normalized();
			const float achieved = (std::max)(0.0f, JPH::Vec3(character.GetPosition() - startPosition).Dot(forward));
			if (achieved + 1.0e-4f >= desired) return false;

			// Real world support, not character padding or a stale grounded flag,
			// defines the height datum. Skin must not increase the allowed step.
			PhysicsRaycastRequest supportQuery;
			supportQuery.origin = FromJoltRVec3(startPosition);
			supportQuery.origin.y += request.desc.skinWidth;
			supportQuery.maxDistance = request.desc.stepHeight + request.desc.skinWidth * 2.0f;
			supportQuery.filter.ignoreOwnerKey = request.desc.ownerKey;
			supportQuery.filter.includeTriggers = false;
			const auto support = Raycast(supportQuery);
			if (!support.hit || support.role != PhysicsColliderRole::Ground || support.normal.y < 0.99f) return false;

			bool hasStep = false;
			for (const auto& contact : character.GetActiveContacts()) {
				if (!contact.mHadCollision || contact.mWasDiscarded ||
					contact.mSurfaceNormal.Dot(horizontal - contact.mLinearVelocity) >= 0.0f ||
					!character.IsSlopeTooSteep(contact.mSurfaceNormal)) continue;
				const auto* body = FindBodyDesc(mBodies, contact.mBodyB);
				if (!body || body->role != PhysicsColliderRole::Ground || body->shape != PhysicsShapeType::Box ||
					body->bodyType != PhysicsBodyType::Static || IsTriggerRole(*body)) return false;
				constexpr float epsilon = 1.0e-4f;
				if (std::abs(body->rotation.x) > epsilon || std::abs(body->rotation.y) > epsilon ||
					std::abs(body->rotation.z) > epsilon || std::abs(std::abs(body->rotation.w) - 1.0f) > epsilon) return false;
				const float rise = body->center.y + body->halfExtents.y - support.position.y;
				if (rise <= 0.0f || rise > request.desc.stepHeight + epsilon) return false;
				hasStep = true;
			}
			if (!hasStep) return false;
			// Up, forward and down are all solved by Jolt against the full world.
			// The forward-test distance validates landing normal; it is not a teleport.
			return character.WalkStairs(dt, JPH::Vec3(0.0f, request.desc.stepHeight, 0.0f),
				forward * (std::max)(0.02f, desired - achieved), forward * 0.15f, JPH::Vec3::sZero(),
				{}, JPH::DefaultObjectLayerFilter(mObjectLayerPairFilter, JoltObjectLayers::Character),
				JoltCharacterBodyFilter(mBodies, request.desc.ownerKey), {}, *mTempAllocator);
		}

		JPH::Vec3 ClampJoltLength(JPH::Vec3Arg value, float maxLength) const {
			const float lengthSq = value.LengthSq();
			if (lengthSq <= maxLength * maxLength || lengthSq <= 1.0e-8f) {
				return value;
			}
			return value * (maxLength / std::sqrt(lengthSq));
		}

		JoltCharacterRecord* FindCharacterRecord(const PhysicsCharacterDesc& desc) {
			for (JoltCharacterRecord& record : mCharacters) {
				if (record.ownerKey == desc.ownerKey && record.desc.lifetime == desc.lifetime) {
					return &record;
				}
			}
			return nullptr;
		}

		JoltCharacterRecord& ResolveCharacterRecord(const PhysicsCharacterMoveRequest& request) {
			const uint64_t ownerKey = request.desc.ownerKey;
			const bool innerBody = DebugSetting_PhysicsCharacterInnerBody();
			JoltCharacterRecord* slot = FindCharacterRecord(request.desc);
			if (JoltCharacterRecord* existing = slot) {
				if (CharacterDescMatches(*existing, request.desc, innerBody)) {
					return *existing;
				}
				ReleaseVirtualCharacter(*existing);
				existing->shape = JPH::RefConst<JPH::Shape>();
				existing->lastResult = {};
				existing->groundVelocity = { 0.0f, 0.0f, 0.0f };
				existing->lastContactNormal = { 0.0f, 1.0f, 0.0f };
				existing->groundOwnerKey = 0;
				existing->groundStateName = "None";
				existing->activeContactCount = 0;
				existing->maxHitsExceeded = false;
			}

			if (!slot) {
				mCharacters.emplace_back();
				slot = &mCharacters.back();
			}

			PhysicsCharacterDesc desc = request.desc;
			desc.radius = (std::max)(0.05f, desc.radius);
			desc.height = (std::max)(desc.radius * 2.0f, desc.height);
			desc.skinWidth = (std::max)(0.005f, desc.skinWidth);
			desc.maxSlopeAngleDeg = (std::max)(0.0f, (std::min)(desc.maxSlopeAngleDeg, 89.0f));
			desc.mass = (std::max)(1.0f, desc.mass);
			desc.maxStrength = (std::max)(0.0f, desc.maxStrength);
			desc.predictiveContactDistance = (std::max)(0.02f, desc.predictiveContactDistance);

			// Only the live registry can prove that a supplied handle still belongs
			// to this visit. Never resurrect a retired CharacterID from ECS storage.
			PhysicsCharacterHandle handle = slot->handle;
			if (!handle.IsValid()) {
				handle.id = mNextCharacterId++;
				handle.generation = 1;
			}
			slot->handle = handle;
			slot->ownerKey = ownerKey;
			slot->desc = desc;
			slot->innerBody = innerBody;
			slot->shape = CreateJoltShape(PhysicsShapeType::Capsule, { 0.0f, 0.0f, 0.0f }, desc.radius, desc.height);

			JPH::CharacterVirtualSettings settings;
			settings.mID = JPH::CharacterID(static_cast<JPH::uint32>(handle.id));
			settings.mUp = JPH::Vec3::sAxisY();
			settings.mShape = slot->shape;
			settings.mShapeOffset = JPH::Vec3(0.0f, desc.height * 0.5f, 0.0f);
			settings.mMass = desc.mass;
			settings.mMaxStrength = desc.maxStrength;
			settings.mMaxSlopeAngle = DegreesToRadians(desc.maxSlopeAngleDeg);
			const float supportHeight = (std::min)(
				desc.height * 0.45f,
				(std::max)(desc.radius, desc.stepHeight + desc.skinWidth));
			settings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -supportHeight);
			settings.mCharacterPadding = (std::max)(0.02f, desc.skinWidth * 0.5f);
			settings.mPredictiveContactDistance = (std::max)(0.08f, desc.predictiveContactDistance);
			settings.mPenetrationRecoverySpeed = 1.0f;
			settings.mEnhancedInternalEdgeRemoval = true;
			settings.mInnerBodyLayer = JoltObjectLayers::Character;
			if (innerBody) {
				settings.mInnerBodyShape = slot->shape;
			}

			slot->character = std::make_unique<JPH::CharacterVirtual>(
				&settings,
				ToJoltRVec3(desc.position),
				JPH::Quat::sIdentity(),
				ownerKey,
				&mPhysicsSystem);
			slot->character->SetListener(&mCharacterContactListener);
			slot->character->SetCharacterVsCharacterCollision(&mCharacterVsCharacterCollision);
			mCharacterVsCharacterCollision.Add(slot->character.get());
			return *slot;
		}

		PhysicsCharacterMoveResult MoveCharacterVirtual(const PhysicsCharacterMoveRequest& request) {
			if (!mInitialized) {
				Initialize();
			}
			++mCharacterMoves;
			JoltCharacterRecord& record = ResolveCharacterRecord(request);
			JPH::CharacterVirtual* character = record.character.get();
			if (!character || !mTempAllocator) {
				return MoveCharacterFallback(request);
			}

			const float dt = (std::max)(0.0f, (std::min)(request.deltaTime, 0.05f));
			character->SetPosition(ToJoltRVec3(request.desc.position));
			character->SetRotation(JPH::Quat::sIdentity());
			character->RefreshContacts(
				{},
				JPH::DefaultObjectLayerFilter(mObjectLayerPairFilter, JoltObjectLayers::Character),
				JoltCharacterBodyFilter(mBodies, request.desc.ownerKey),
				{},
				*mTempAllocator);

			const bool verticalVelocityOverride =
				request.overrideVerticalVelocity &&
				std::isfinite(request.desiredVerticalVelocity);
			const bool stableGroundBefore = IsStableCharacterGround(*character);
			const bool jumpSupportBefore = IsCharacterJumpSupport(*character);
			const bool canJump = jumpSupportBefore || record.lastResult.grounded;
			JPH::Vec3 horizontal = ToJoltVec3(request.desiredHorizontalVelocity);
			horizontal.SetY(0.0f);
			JPH::Vec3 current = ToJoltVec3(request.currentVelocity);
			JPH::Vec3 groundVelocity = stableGroundBefore ? ClampJoltLength(character->GetGroundVelocity(), 8.0f) : JPH::Vec3::sZero();
			const bool appliedGroundVelocity = stableGroundBefore && !request.jumpPressed && !verticalVelocityOverride;
			float verticalVelocity = current.GetY();
			if (verticalVelocityOverride) {
				verticalVelocity = request.desiredVerticalVelocity;
			}
			else if (request.jumpPressed) {
				verticalVelocity = request.jumpSpeed;
			}
			else if (canJump) {
				verticalVelocity = stableGroundBefore || record.lastResult.grounded
					? 0.0f
					: (std::min)(0.0f, verticalVelocity);
			}
			else {
				verticalVelocity += request.gravity * dt;
			}
			const float maxFallSpeed = (std::max)(0.0f, request.maxFallSpeed);
			if (maxFallSpeed > 0.0f) {
				verticalVelocity = (std::max)(verticalVelocity, -maxFallSpeed);
			}

			JPH::Vec3 velocity = horizontal + JPH::Vec3(0.0f, verticalVelocity, 0.0f);
			if (appliedGroundVelocity) {
				velocity += groundVelocity;
			}
			character->SetLinearVelocity(velocity);

			const bool priorGroundSupport = record.lastResult.grounded && current.GetY() <= 0.05f;
			const bool allowGroundAssists = (stableGroundBefore || priorGroundSupport) && !request.jumpPressed && !verticalVelocityOverride;
			const JPH::RVec3 movementStart = character->GetPosition();
			bool nativeGroundStep = false;

			JPH::CharacterVirtual::ExtendedUpdateSettings updateSettings;
			updateSettings.mStickToFloorStepDown = allowGroundAssists
				? JPH::Vec3(0.0f, -(std::max)(0.0f, request.desc.groundSnapDistance), 0.0f)
				: JPH::Vec3::sZero();
			updateSettings.mWalkStairsStepUp = JPH::Vec3::sZero();
			updateSettings.mWalkStairsStepDownExtra = JPH::Vec3::sZero();
			const JPH::Vec3 characterGravity = allowGroundAssists
				? JPH::Vec3::sZero()
				: JPH::Vec3(0.0f, request.gravity, 0.0f);

			{
				character->ExtendedUpdate(
					dt,
					characterGravity,
					updateSettings,
					{},
					JPH::DefaultObjectLayerFilter(mObjectLayerPairFilter, JoltObjectLayers::Character),
					JoltCharacterBodyFilter(mBodies, request.desc.ownerKey),
					{},
					*mTempAllocator);
				if (allowGroundAssists) {
					nativeGroundStep = TryWalkGroundStairs(request, *character, movementStart, horizontal, dt);
				}
				// Match the source integration: ECS position refresh can bypass the
				// transition-only stick pass. Accept only Jolt's real world contact.
				if (allowGroundAssists && !IsStableCharacterGround(*character) && request.desc.groundSnapDistance > 0.0f) {
					character->StickToFloor(
						JPH::Vec3(0.0f, -request.desc.groundSnapDistance, 0.0f),
						{},
						JPH::DefaultObjectLayerFilter(mObjectLayerPairFilter, JoltObjectLayers::Character),
						JoltCharacterBodyFilter(mBodies, request.desc.ownerKey),
						{},
						*mTempAllocator);
				}
			}

			const PhysicsBodyDesc* rawGroundBody = GetCharacterGroundBodyDesc(*character);
			const bool rawGroundIsNonStableProp = rawGroundBody &&
				rawGroundBody->role != PhysicsColliderRole::Ground &&
				character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
			const float nonGroundClimbTolerance = (std::max)(0.025f, request.desc.skinWidth * 2.0f);
			if (rawGroundIsNonStableProp &&
				!request.jumpPressed &&
				!verticalVelocityOverride &&
				character->GetPosition().GetY() > request.desc.position.y + nonGroundClimbTolerance) {
				JPH::RVec3 corrected = character->GetPosition();
				corrected.SetY(request.desc.position.y);
				character->SetPosition(corrected);
				character->SetLinearVelocity(JPH::Vec3(horizontal.GetX(), (std::min)(0.0f, verticalVelocity), horizontal.GetZ()));
				character->RefreshContacts(
					{},
					JPH::DefaultObjectLayerFilter(mObjectLayerPairFilter, JoltObjectLayers::Character),
					JoltCharacterBodyFilter(mBodies, request.desc.ownerKey),
					{},
					*mTempAllocator);
			}
			const bool finalStableGround = IsStableCharacterGround(*character);
			const bool rawJumpSupport = !request.jumpPressed && IsCharacterJumpSupport(*character);
			constexpr float kCharacterSlopeGroundMemorySeconds = 0.12f;
			if (request.jumpPressed || (verticalVelocityOverride && verticalVelocity > 0.05f)) {
				record.groundSupportMemorySeconds = 0.0f;
			}
			else if (rawJumpSupport) {
				record.groundSupportMemorySeconds = kCharacterSlopeGroundMemorySeconds;
			}
			else {
				record.groundSupportMemorySeconds = (std::max)(0.0f, record.groundSupportMemorySeconds - dt);
			}
			const bool memoryJumpSupport =
				!request.jumpPressed &&
				record.lastResult.grounded &&
				record.groundSupportMemorySeconds > 0.0f &&
				verticalVelocity <= 0.05f;
			const bool finalJumpSupport = rawJumpSupport || memoryJumpSupport;

			PhysicsCharacterMoveResult result = {};
			result.handle = record.handle;
			result.position = FromJoltRVec3(character->GetPosition());
			JPH::Vec3 returnedVelocity = character->GetLinearVelocity();
			if (appliedGroundVelocity) {
				returnedVelocity -= groundVelocity;
			}
			result.velocity = FromJoltVec3(returnedVelocity);
			result.groundNormal = rawJumpSupport
				? FromJoltVec3(character->GetGroundNormal())
				: memoryJumpSupport
				? record.lastResult.groundNormal
				: DirectX::XMFLOAT3{ 0.0f, 1.0f, 0.0f };
			result.grounded = finalJumpSupport;

			uint32_t activeContacts = 0;
			DirectX::XMFLOAT3 lastNormal = { 0.0f, 1.0f, 0.0f };
			for (const JPH::CharacterVirtual::Contact& contact : character->GetActiveContacts()) {
				if (!contact.mHadCollision || contact.mWasDiscarded) {
					continue;
				}
				++activeContacts;
				lastNormal = FromJoltVec3(contact.mContactNormal);
			}
			result.collisionCount = activeContacts;

			record.lastResult = result;
			record.groundVelocity = finalStableGround ? FromJoltVec3(character->GetGroundVelocity()) : DirectX::XMFLOAT3{ 0.0f, 0.0f, 0.0f };
			record.groundOwnerKey = character->GetGroundUserData();
			record.groundStateName = nativeGroundStep && finalStableGround && rawJumpSupport
				? "NativeStepGround"
				: rawGroundIsNonStableProp
				? "JumpSupportNonGround"
				: rawJumpSupport
				? JPH::CharacterBase::sToString(character->GetGroundState())
				: memoryJumpSupport
				? "GroundMemory"
				: JPH::CharacterBase::sToString(character->GetGroundState());
			record.activeContactCount = activeContacts;
			record.lastContactNormal = lastNormal;
			record.maxHitsExceeded = character->GetMaxHitsExceeded();

			mCharacterContacts += activeContacts;
			mLastCharacterVirtualActive = true;
			mLastCharacterGroundState = record.groundStateName;
			mLastCharacterGroundOwnerKey = record.groundOwnerKey;
			mLastCharacterGroundVelocity = record.groundVelocity;
			mLastCharacterMaxHitsExceeded = record.maxHitsExceeded;
			return result;
		}

		void UpsertJoltBody(const PhysicsBodyDesc& desc, PhysicsCharacterLifetime fallbackController = {}) {
			PhysicsBodyDesc body = NormalizeBodyDesc(desc);
			if (!IsValidBodyDesc(body)) {
				return;
			}
			for (size_t i = 0; i < mBodies.size(); ++i) {
				JoltBodyRecord& record = mBodies[i];
				if (record.desc.ownerKey != body.ownerKey || body.ownerKey == 0) {
					continue;
				}
				if (RequiresBodyRecreate(record.desc, body)) {
					DestroyBodyAt(i);
					break;
				}
				UpdateExistingBody(record, body);
				record.fallbackController = fallbackController;
				return;
			}
			JPH::RefConst<JPH::Shape> shape = CreateJoltShape(body);
			JPH::BodyCreationSettings settings(shape, ToJoltRVec3(body.center), ToJoltQuat(body.rotation), ToJoltMotionType(body.bodyType), ToJoltObjectLayer(body));
			settings.mIsSensor = IsTriggerRole(body);
			settings.mCollideKinematicVsNonDynamic = body.bodyType == PhysicsBodyType::Kinematic || body.role == PhysicsColliderRole::Character;
			settings.mLinearVelocity = JPH::Vec3::sZero();
			settings.mAngularVelocity = JPH::Vec3::sZero();
			settings.mGravityFactor = body.gravityFactor;
			settings.mFriction = body.friction;
			settings.mRestitution = body.restitution;
			settings.mLinearDamping = body.linearDamping;
			settings.mAngularDamping = body.angularDamping;
			settings.mAllowSleeping = body.allowSleeping;
			settings.mMotionQuality = body.bodyType == PhysicsBodyType::Dynamic ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
			settings.mMaxLinearVelocity = 300.0f;
			settings.mMaxAngularVelocity = 100.0f;
			if (body.bodyType == PhysicsBodyType::Dynamic) {
				settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
				settings.mMassPropertiesOverride.mMass = (std::max)(0.05f, body.mass);
			}
			settings.mUserData = body.ownerKey;
			const JPH::EActivation activation = body.bodyType == PhysicsBodyType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate;
			JPH::BodyID id = mPhysicsSystem.GetBodyInterface().CreateAndAddBody(settings, activation);
			if (!id.IsInvalid()) {
				if (body.bodyType != PhysicsBodyType::Static && !IsTriggerRole(body)) {
					mPhysicsSystem.GetBodyInterface().SetLinearAndAngularVelocity(id, ToJoltVec3(body.linearVelocity), ToJoltVec3(body.angularVelocity));
				}
				mBodies.push_back({ id, body, mSyncGeneration, fallbackController });
			}
		}

		void UpdateExistingBody(JoltBodyRecord& record, const PhysicsBodyDesc& body) {
			JPH::BodyInterface& bodyInterface = mPhysicsSystem.GetBodyInterface();
			const JPH::EActivation activation = body.bodyType == PhysicsBodyType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate;
			bodyInterface.SetObjectLayer(record.id, ToJoltObjectLayer(body));
			bodyInterface.SetIsSensor(record.id, IsTriggerRole(body));
			bodyInterface.SetMotionQuality(record.id, body.bodyType == PhysicsBodyType::Dynamic ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete);
			bodyInterface.SetFriction(record.id, body.friction);
			bodyInterface.SetRestitution(record.id, body.restitution);
			if (body.bodyType == PhysicsBodyType::Dynamic) {
				PhysicsBodyDesc updated = body;
				JPH::RVec3 position = JPH::RVec3::sZero();
				JPH::Quat rotation = JPH::Quat::sIdentity();
				JPH::Vec3 linearVelocity = JPH::Vec3::sZero();
				JPH::Vec3 angularVelocity = JPH::Vec3::sZero();
				bodyInterface.GetPositionAndRotation(record.id, position, rotation);
				bodyInterface.GetLinearAndAngularVelocity(record.id, linearVelocity, angularVelocity);
				bodyInterface.SetGravityFactor(record.id, body.gravityFactor);
				updated.center = FromJoltRVec3(position);
				updated.rotation = FromJoltQuat(rotation);
				updated.linearVelocity = FromJoltVec3(linearVelocity);
				updated.angularVelocity = FromJoltVec3(angularVelocity);
				record.desc = updated;
				record.syncGeneration = mSyncGeneration;
				return;
			}
			if (body.bodyType == PhysicsBodyType::Kinematic && mLastDeltaTime > 0.0f) {
				bodyInterface.MoveKinematic(record.id, ToJoltRVec3(body.center), ToJoltQuat(body.rotation), mLastDeltaTime);
			}
			else {
				bodyInterface.SetPositionAndRotationWhenChanged(record.id, ToJoltRVec3(body.center), ToJoltQuat(body.rotation), activation);
				bodyInterface.SetLinearAndAngularVelocity(record.id, ToJoltVec3(body.linearVelocity), ToJoltVec3(body.angularVelocity));
			}
			record.desc = body;
			record.syncGeneration = mSyncGeneration;
		}

		void RefreshDynamicBodyRecordsFromJolt() {
			JPH::BodyInterface& bodyInterface = mPhysicsSystem.GetBodyInterface();
			for (JoltBodyRecord& record : mBodies) {
				if (record.desc.bodyType != PhysicsBodyType::Dynamic || IsTriggerRole(record.desc)) {
					continue;
				}
				JPH::RVec3 position = JPH::RVec3::sZero();
				JPH::Quat rotation = JPH::Quat::sIdentity();
				JPH::Vec3 linearVelocity = JPH::Vec3::sZero();
				JPH::Vec3 angularVelocity = JPH::Vec3::sZero();
				bodyInterface.GetPositionAndRotation(record.id, position, rotation);
				bodyInterface.GetLinearAndAngularVelocity(record.id, linearVelocity, angularVelocity);
				record.desc.center = FromJoltRVec3(position);
				record.desc.rotation = FromJoltQuat(rotation);
				record.desc.linearVelocity = FromJoltVec3(linearVelocity);
				record.desc.angularVelocity = FromJoltVec3(angularVelocity);
			}
		}

		void EraseCachedPairsForBody(JPH::BodyID bodyId) {
			const uint32_t packedId = bodyId.GetIndexAndSequenceNumber();
			std::lock_guard<std::mutex> lock(mContactMutex);
			for (auto it = mContactPairCache.begin(); it != mContactPairCache.end();) {
				const uint32_t lo = static_cast<uint32_t>(it->first & 0xffffffffu);
				const uint32_t hi = static_cast<uint32_t>(it->first >> 32);
				if (lo == packedId || hi == packedId) {
					it = mContactPairCache.erase(it);
				}
				else {
					++it;
				}
			}
		}

		void DestroyBodyAt(size_t index) {
			if (index >= mBodies.size()) {
				return;
			}
			const JPH::BodyID id = mBodies[index].id;
			EraseCachedPairsForBody(id);
			JPH::BodyInterface& bodyInterface = mPhysicsSystem.GetBodyInterface();
			bodyInterface.RemoveBody(id);
			bodyInterface.DestroyBody(id);
			mBodies[index] = mBodies.back();
			mBodies.pop_back();
		}

		void DestroyAllBodies() {
			if (!mInitialized) {
				mBodies.clear();
				return;
			}
			JPH::BodyInterface& bodyInterface = mPhysicsSystem.GetBodyInterface();
			for (const JoltBodyRecord& body : mBodies) {
				bodyInterface.RemoveBody(body.id);
				bodyInterface.DestroyBody(body.id);
			}
			mBodies.clear();
			std::lock_guard<std::mutex> lock(mContactMutex);
			mContactPairCache.clear();
			mContactEvents.clear();
		}

		void ReleaseVirtualCharacter(JoltCharacterRecord& record) {
			if (!record.character) return;
			mCharacterVsCharacterCollision.Remove(record.character.get());
			record.character.reset(); // CharacterVirtual destructor removes and destroys its optional inner body.
		}

		void DestroyAllCharacters() {
			for (JoltCharacterRecord& record : mCharacters) ReleaseVirtualCharacter(record);
			mCharacters.clear();
		}

		void RecordJoltContact(const JPH::Body& bodyA, const JPH::Body& bodyB, const JPH::ContactManifold& manifold, bool persisted) {
			const PhysicsBodyDesc* descA = FindBodyDesc(mBodies, bodyA.GetID());
			const PhysicsBodyDesc* descB = FindBodyDesc(mBodies, bodyB.GetID());
			const bool sensor = bodyA.IsSensor() || bodyB.IsSensor() ||
				(descA && IsTriggerRole(*descA)) ||
				(descB && IsTriggerRole(*descB));
			JoltContactPairRecord cached = {};
			cached.ownerA = descA ? descA->ownerKey : bodyA.GetUserData();
			cached.ownerB = descB ? descB->ownerKey : bodyB.GetUserData();
			cached.roleA = descA ? descA->role : (bodyA.IsSensor() ? PhysicsColliderRole::Trigger : PhysicsColliderRole::Wall);
			cached.roleB = descB ? descB->role : (bodyB.IsSensor() ? PhysicsColliderRole::Trigger : PhysicsColliderRole::Wall);
			cached.sensor = sensor;
			cached.normal = NormalizeOrDefault(FromJoltVec3(manifold.mWorldSpaceNormal), { 0.0f, 1.0f, 0.0f });
			cached.point = manifold.mRelativeContactPointsOn1.empty()
				? FromJoltRVec3(manifold.mBaseOffset)
				: FromJoltRVec3(manifold.GetWorldSpaceContactPointOn1(0));
			cached.label = BuildContactLabel(sensor ? "JoltTrigger" : "JoltContact", descA, descB);

			std::lock_guard<std::mutex> lock(mContactMutex);
			mContactPairCache[MakeContactPairKey(bodyA.GetID(), bodyB.GetID())] = cached;
			if (!sensor && persisted) {
				return;
			}
			PhysicsContactEvent event = {};
			event.type = sensor
				? (persisted ? PhysicsContactEvent::Type::TriggerStay : PhysicsContactEvent::Type::TriggerEnter)
				: PhysicsContactEvent::Type::ContactBegin;
			event.ownerA = cached.ownerA;
			event.ownerB = cached.ownerB;
			event.roleA = cached.roleA;
			event.roleB = cached.roleB;
			event.point = cached.point;
			event.normal = cached.normal;
			event.sensor = cached.sensor;
			event.label = cached.label;
			if (event.sensor) {
				++mBackendTriggerEvents;
			}
			else {
				++mBackendContactEvents;
			}
			if (mContactEvents.size() < 256) {
				mContactEvents.push_back(std::move(event));
			}
		}

		void RecordJoltContactRemoved(const JPH::SubShapeIDPair& pair) {
			const uint64_t key = MakeContactPairKey(pair.GetBody1ID(), pair.GetBody2ID());
			std::lock_guard<std::mutex> lock(mContactMutex);
			auto it = mContactPairCache.find(key);
			if (it == mContactPairCache.end()) {
				return;
			}
			const JoltContactPairRecord cached = it->second;
			mContactPairCache.erase(it);
			PhysicsContactEvent event = {};
			event.type = cached.sensor ? PhysicsContactEvent::Type::TriggerExit : PhysicsContactEvent::Type::ContactEnd;
			event.ownerA = cached.ownerA;
			event.ownerB = cached.ownerB;
			event.roleA = cached.roleA;
			event.roleB = cached.roleB;
			event.point = cached.point;
			event.normal = cached.normal;
			event.sensor = cached.sensor;
			event.label = cached.label;
			if (event.sensor) {
				++mBackendTriggerEvents;
			}
			else {
				++mBackendContactEvents;
			}
			if (mContactEvents.size() < 256) {
				mContactEvents.push_back(std::move(event));
			}
		}

		bool mInitialized = false;
		uint64_t mSimulationSteps = 0;
		uint64_t mCharacterMoves = 0;
		uint64_t mCharacterContacts = 0;
		uint64_t mSyncGeneration = 0;
		uint32_t mNextCharacterId = 1;
		float mLastDeltaTime = 0.0f;
		JoltBroadPhaseLayerInterface mBroadPhaseLayerInterface;
		JoltObjectVsBroadPhaseLayerFilter mObjectVsBroadPhaseLayerFilter;
		JoltObjectLayerPairFilter mObjectLayerPairFilter;
		JPH::PhysicsSystem mPhysicsSystem;
		std::unique_ptr<JPH::TempAllocatorImpl> mTempAllocator;
		std::unique_ptr<JPH::JobSystemThreadPool> mJobSystem;
		ContactBridge mContactBridge;
		std::vector<JoltBodyRecord> mBodies;
		JoltCharacterContactListener mCharacterContactListener;
		std::vector<JoltCharacterRecord> mCharacters;
		JPH::CharacterVsCharacterCollisionSimple mCharacterVsCharacterCollision;
		PhysicsTerrainDesc mTerrainDesc = {};
		bool mTerrainSubmitted = false;
		std::mutex mContactMutex;
		std::vector<PhysicsContactEvent> mContactEvents;
		std::unordered_map<uint64_t, JoltContactPairRecord> mContactPairCache;
		mutable uint64_t mRaycastQueries = 0;
		mutable uint64_t mOverlapQueries = 0;
		mutable uint64_t mSweepQueries = 0;
		mutable uint64_t mSweepHits = 0;
		mutable uint64_t mSceneQueryHits = 0;
		uint64_t mBackendContactEvents = 0;
		uint64_t mBackendTriggerEvents = 0;
		uint64_t mImpulseRequests = 0;
		uint64_t mImpulseApplied = 0;
		uint64_t mImpulseMisses = 0;
		uint64_t mLastImpulseOwnerKey = 0;
		DirectX::XMFLOAT3 mLastImpulse = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 mLastAngularImpulse = { 0.0f, 0.0f, 0.0f };
		const char* mLastImpulseStatus = "None";
		uint64_t mForceRequests = 0;
		uint64_t mForceApplied = 0;
		uint64_t mForceMisses = 0;
		uint64_t mLastForceOwnerKey = 0;
		DirectX::XMFLOAT3 mLastForce = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 mLastTorque = { 0.0f, 0.0f, 0.0f };
		const char* mLastForceStatus = "None";
		mutable uint32_t mLastFrameQueryHits = 0;
		uint32_t mLastFrameBackendEvents = 0;
		mutable PhysicsSweepDebugState mLastSweep = {};
		mutable float mLastSweepSkinWidth = 0.0f;
		bool mLastCharacterVirtualActive = false;
		const char* mLastCharacterGroundState = "None";
		uint64_t mLastCharacterGroundOwnerKey = 0;
		DirectX::XMFLOAT3 mLastCharacterGroundVelocity = { 0.0f, 0.0f, 0.0f };
		bool mLastCharacterMaxHitsExceeded = false;
		KinematicFallbackPhysicsBackend mFallback;
	};
#endif
}

JoltPhysicsBackendStub::JoltPhysicsBackendStub(const char* status)
	: mStatus(status ? status : "Jolt not linked; using KinematicFallback semantics") {
}

void JoltPhysicsBackendStub::Initialize() {
	mFallback.Initialize();
}

void JoltPhysicsBackendStub::Shutdown() {
	mFallback.Shutdown();
}

void JoltPhysicsBackendStub::BeginFrame(float deltaTime) {
	mFallback.BeginFrame(deltaTime);
}

void JoltPhysicsBackendStub::SetAuthoringDeltaTime(float deltaTime) {
	mFallback.SetAuthoringDeltaTime(deltaTime);
}

void JoltPhysicsBackendStub::StepFixed(float fixedDeltaTime) {
	mFallback.StepFixed(fixedDeltaTime);
}

void JoltPhysicsBackendStub::ClearBodies() {
	mFallback.ClearBodies();
}

void JoltPhysicsBackendStub::FinalizeBodies() {
	mFallback.FinalizeBodies();
}

void JoltPhysicsBackendStub::AddBody(const PhysicsBodyDesc& desc) {
	mFallback.AddBody(desc);
}

void JoltPhysicsBackendStub::SetTerrain(const PhysicsTerrainDesc& desc) {
	mFallback.SetTerrain(desc);
}

void JoltPhysicsBackendStub::ClearTerrain() {
	mFallback.ClearTerrain();
}

size_t JoltPhysicsBackendStub::ReadBodyStates(PhysicsBodyState* outStates, size_t maxStates) const {
	return mFallback.ReadBodyStates(outStates, maxStates);
}

size_t JoltPhysicsBackendStub::DrainEvents(PhysicsContactEvent* outEvents, size_t maxEvents) {
	return mFallback.DrainEvents(outEvents, maxEvents);
}

PhysicsImpulseResult JoltPhysicsBackendStub::ApplyImpulse(const PhysicsImpulseRequest& request) {
	return mFallback.ApplyImpulse(request);
}

PhysicsForceResult JoltPhysicsBackendStub::ApplyForce(const PhysicsForceRequest& request) {
	return mFallback.ApplyForce(request);
}

PhysicsCharacterMoveResult JoltPhysicsBackendStub::MoveCharacter(const PhysicsCharacterMoveRequest& request) {
	return mFallback.MoveCharacter(request);
}

void JoltPhysicsBackendStub::PruneCharacterControllers(const void* domain, PhysicsCharacterKeepPredicate keep) {
	mFallback.PruneCharacterControllers(domain, keep);
}

PhysicsRaycastHit JoltPhysicsBackendStub::Raycast(const PhysicsRaycastRequest& request) const {
	return mFallback.Raycast(request);
}

size_t JoltPhysicsBackendStub::Overlap(const PhysicsOverlapRequest& request, PhysicsOverlapHit* outHits, size_t maxHits) const {
	return mFallback.Overlap(request, outHits, maxHits);
}

PhysicsSweepHit JoltPhysicsBackendStub::Sweep(const PhysicsSweepRequest& request) const {
	return mFallback.Sweep(request);
}

DirectX::XMFLOAT3 JoltPhysicsBackendStub::ResolveCameraPosition(const DirectX::XMFLOAT3& focus, const DirectX::XMFLOAT3& desiredPosition, float radius, bool* outBlocked) const {
	return mFallback.ResolveCameraPosition(focus, desiredPosition, radius, outBlocked);
}

void JoltPhysicsBackendStub::BuildDebugDraw(DebugDrawSystem& debugDraw, const DebugDrawSettings& settings) const {
	mFallback.BuildDebugDraw(debugDraw, settings);
}

PhysicsWorldStats JoltPhysicsBackendStub::GetStats() const {
	PhysicsWorldStats stats = mFallback.GetStats();
	stats.backendName = "JoltStub(UnlinkedFallback)";
	stats.backendStatus = mStatus;
	stats.backendKind = PhysicsBackendKind::JoltStub;
	stats.realBackend = false;
	stats.fallbackActive = true;
	return stats;
}

bool IsRealJoltPhysicsBackendCompiled() {
#if DX12_JOLT_BACKEND_AVAILABLE
	return true;
#else
	return false;
#endif
}

const char* GetRealJoltPhysicsBackendStatus() {
#if DX12_JOLT_BACKEND_AVAILABLE
	return "DX12_ENABLE_JOLT_BACKEND is defined and Jolt headers are available.";
#elif defined(DX12_ENABLE_JOLT_BACKEND)
	return "DX12_ENABLE_JOLT_BACKEND is defined, but <Jolt/Jolt.h> was not found in include paths.";
#else
	return "DX12_ENABLE_JOLT_BACKEND is not defined. Install/link Jolt and enable the macro to activate the real backend.";
#endif
}

std::unique_ptr<IPhysicsBackend> CreateRealJoltPhysicsBackend() {
#if DX12_JOLT_BACKEND_AVAILABLE
	return std::make_unique<JoltPhysicsBackend>();
#else
	return nullptr;
#endif
}

#if DX12_JOLT_BACKEND_AVAILABLE
// Dedicated scenes may own a different PhysicsSystem. Jolt's global factory,
// allocator and type registry still have a single process lifetime.
void AcquireJoltPhysicsLibrary() { AddJoltGlobalRef(); }
void ReleaseJoltPhysicsLibrary() { ReleaseJoltGlobalRef(); }
#endif
