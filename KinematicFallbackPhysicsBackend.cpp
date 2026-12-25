/*
Interview Review Notes / 面接レビュー注釈
JP: Gameplay、ECS、物理のデータ層です。AI は視覚結果だけでなく、状態・接地・行動チェーンも確認します。
EN: Gameplay, ECS, and physics data layer. AI validation uses state, grounding, and action chains in addition to visuals.
Focus: gameplay / ECS / physics subsystem.
*/

#include "KinematicFallbackPhysicsBackend.h"
#include "LegionResidentMotion.h"
#include "LegionResidentProjectileWorldAbi.h"

#include <cstring>

#include "DebugDrawSystem.h"
#include "RuntimeEnvironment.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>

namespace {
	struct OrderedQueryProfile {
		using Index=FallbackSpatialQueryWork::OrderedBodyBlocks;
		uint64_t samples=0,oldLeaves=0,newLeaves=0,parents=0,candidates=0,narrow=0,disagreements=0;
		static bool Enabled() {
			static const bool enabled=GetEnvironmentFlag(L"DX12_ISEKAI_CLOUDBREAK_AI_PROFILE",false);
			return enabled;
		}
		void Record(const char* kind,const Index& index,const FallbackSpatialQueryWork::Query& query,
			size_t size,uint32_t mask,const Index::Work& grouped,uint64_t groupedOrder,size_t narrowCount) {
			Index::Work plain;
			uint64_t plainOrder=0;
			index.ForEach(query,size,mask,[&](size_t ordinal) { Append(plainOrder,ordinal); },&plain,false);
			const bool mismatch=plainOrder!=groupedOrder || plain.candidates!=grouped.candidates;
			if (mismatch) ++disagreements;
			oldLeaves+=plain.leafTests;
			newLeaves+=grouped.leafTests;
			parents+=grouped.groupTests;
			candidates+=grouped.candidates;
			narrow+=narrowCount;
			// Only a bounded number of receipts across a full diagnostic run.
			if (++samples%128u==0u || (mismatch && disagreements<=4u)) {
				const auto u=[](uint64_t value) { return static_cast<unsigned long long>(value); };
				std::printf("[FallbackOrderedQuery] kind=%s samples=%llu oldLeaves=%llu newLeaves=%llu parents=%llu candidates=%llu narrow=%llu disagreements=%llu\n",
					kind,u(samples),u(oldLeaves),u(newLeaves),u(parents),u(candidates),u(narrow),u(disagreements));
			}
		}
		static void Append(uint64_t& order,size_t ordinal) { order=order*1099511628211ull+ordinal+1u; }
	};
	float ClampDt(float deltaTime) {
		if (!std::isfinite(deltaTime)) {
			return 0.0f;
		}
		return (std::max)(0.0f, (std::min)(deltaTime, 0.05f));
	}

	bool VerticalRangesOverlap(float minA, float maxA, float minB, float maxB) {
		return maxA >= minB && maxB >= minA;
	}

	bool IsTriggerRole(const PhysicsBodyDesc& body) {
		return body.isTrigger || body.role == PhysicsColliderRole::Trigger;
	}

	bool IsBlockingRole(const PhysicsBodyDesc& body) {
		return !IsTriggerRole(body) &&
			body.role != PhysicsColliderRole::Ground &&
			body.role != PhysicsColliderRole::Character;
	}

	bool IsSupportRole(const PhysicsBodyDesc& body) {
		return !IsTriggerRole(body) && body.role == PhysicsColliderRole::Ground;
	}

	bool IsGroundSupportRole(PhysicsColliderRole role) {
		return role == PhysicsColliderRole::Ground;
	}

	bool IsNonGroundTopContact(const PhysicsSweepHit& hit) {
		return hit.hit && !IsGroundSupportRole(hit.role) && hit.normal.y > 0.45f;
	}

	DirectX::XMFLOAT3 NormalizeOrDefault(const DirectX::XMFLOAT3& value, const DirectX::XMFLOAT3& fallback);
	DirectX::XMFLOAT3 GroundRayDirection(const DirectX::XMFLOAT3& value) {
		return FallbackSpatialQueryWork::IsExactDownwardUnit({value.x,value.y,value.z}) ? value :
			NormalizeOrDefault(value,{0.f,-1.f,0.f});
	}
	DirectX::XMFLOAT3 Add(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b);
	DirectX::XMFLOAT3 Scale(const DirectX::XMFLOAT3& value, float scale);

	uint32_t RoleMaskBit(PhysicsColliderRole role) {
		const uint32_t index = static_cast<uint32_t>(role);
		return index < 31u ? (1u << index) : 0u;
	}

	uint32_t BroadphaseQueryRoles(const PhysicsQueryFilter& filter) {
		auto roles=filter.roleMask;
		if (!filter.includeCharacters) roles&=~RoleMaskBit(PhysicsColliderRole::Character);
		if (!filter.includeTriggers) roles&=~RoleMaskBit(PhysicsColliderRole::Trigger);
		return roles;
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

	PhysicsQueryFilter ProjectileWorldPublicationFilter() {
		PhysicsQueryFilter filter{};
		filter.roleMask = RoleMaskBit(PhysicsColliderRole::Ground) | RoleMaskBit(PhysicsColliderRole::Wall) |
			RoleMaskBit(PhysicsColliderRole::Kinematic) | RoleMaskBit(PhysicsColliderRole::DynamicPlaceholder);
		filter.includeTriggers = filter.includeCharacters = false;
		return filter;
	}

	bool IsValidTerrainDesc(const PhysicsTerrainDesc& terrain) {
		const size_t sampleCount = static_cast<size_t>(terrain.sampleCount);
		return terrain.sampleCount >= 3 &&
			terrain.spacing > 0.0001f &&
			terrain.heights.size() >= sampleCount * sampleCount;
	}

	bool ShouldIncludeTerrainForQuery(const PhysicsTerrainDesc& terrain, const PhysicsQueryFilter& filter) {
		if (filter.onlyOwnerKey != 0 && terrain.ownerKey != filter.onlyOwnerKey) {
			return false;
		}
		if (!IsValidTerrainDesc(terrain)) {
			return false;
		}
		if ((filter.ignoreOwnerKey != 0 && terrain.ownerKey == filter.ignoreOwnerKey) ||
			(filter.secondaryIgnoreOwnerKey != 0 && terrain.ownerKey == filter.secondaryIgnoreOwnerKey)) {
			return false;
		}
		return (filter.roleMask & RoleMaskBit(PhysicsColliderRole::Ground)) != 0 &&
			(filter.layerMask & PhysicsCollisionLayerBit(terrain.collisionLayer)) != 0;
	}

	bool SampleTerrainHeight(const PhysicsTerrainDesc& terrain, float worldX, float worldZ, float& outHeight) {
		if (!IsValidTerrainDesc(terrain)) {
			return false;
		}
		const float gx = (worldX - terrain.origin.x) / terrain.spacing;
		const float gz = (worldZ - terrain.origin.z) / terrain.spacing;
		if (gx < 0.0f || gz < 0.0f ||
			gx > static_cast<float>(terrain.sampleCount - 1) ||
			gz > static_cast<float>(terrain.sampleCount - 1)) {
			return false;
		}
		const uint32_t x0 = (std::min)(static_cast<uint32_t>(std::floor(gx)), terrain.sampleCount - 1);
		const uint32_t z0 = (std::min)(static_cast<uint32_t>(std::floor(gz)), terrain.sampleCount - 1);
		const uint32_t x1 = (std::min)(x0 + 1, terrain.sampleCount - 1);
		const uint32_t z1 = (std::min)(z0 + 1, terrain.sampleCount - 1);
		const float tx = gx - static_cast<float>(x0);
		const float tz = gz - static_cast<float>(z0);
		auto sample = [&](uint32_t x, uint32_t z) {
			return terrain.heights[static_cast<size_t>(z) * terrain.sampleCount + x];
		};
		const float h00 = sample(x0, z0);
		const float h10 = sample(x1, z0);
		const float h01 = sample(x0, z1);
		const float h11 = sample(x1, z1);
		if (terrain.supportsFallbackCharacters) {
			// Follow the same diagonal as the native heightfield and the snow DS.
			outHeight = terrain.origin.y + WalkableHeightfieldTriangle(h00,h10,h01,h11,tx,tz);
			return true;
		}
		const float hx0 = h00 + (h10 - h00) * tx;
		const float hx1 = h01 + (h11 - h01) * tx;
		outHeight = terrain.origin.y + hx0 + (hx1 - hx0) * tz;
		return true;
	}

	DirectX::XMFLOAT3 SampleTerrainNormal(const PhysicsTerrainDesc& terrain, float worldX, float worldZ) {
		const float delta = (std::max)(terrain.spacing, 0.001f);
		if (terrain.supportsFallbackCharacters) {
			// At the local patch boundary use one-sided differences rather than
			// treating the missing neighbour as a height at world Y=0.
			const float span = static_cast<float>(terrain.sampleCount - 1) * terrain.spacing;
			const float x0 = (std::max)(terrain.origin.x, worldX - delta);
			const float x1 = (std::min)(terrain.origin.x + span, worldX + delta);
			const float z0 = (std::max)(terrain.origin.z, worldZ - delta);
			const float z1 = (std::min)(terrain.origin.z + span, worldZ + delta);
			float left = 0.0f, right = 0.0f, near = 0.0f, far = 0.0f;
			if (x1 > x0 && z1 > z0 && SampleTerrainHeight(terrain, x0, worldZ, left) &&
				SampleTerrainHeight(terrain, x1, worldZ, right) && SampleTerrainHeight(terrain, worldX, z0, near) &&
				SampleTerrainHeight(terrain, worldX, z1, far)) {
				return NormalizeOrDefault({ -(right - left) / (x1 - x0), 1.0f, -(far - near) / (z1 - z0) },
					{ 0.0f, 1.0f, 0.0f });
			}
			return { 0.0f, 1.0f, 0.0f };
		}
		float hL = 0.0f;
		float hR = 0.0f;
		float hD = 0.0f;
		float hU = 0.0f;
		SampleTerrainHeight(terrain, worldX - delta, worldZ, hL);
		SampleTerrainHeight(terrain, worldX + delta, worldZ, hR);
		SampleTerrainHeight(terrain, worldX, worldZ - delta, hD);
		SampleTerrainHeight(terrain, worldX, worldZ + delta, hU);
		return NormalizeOrDefault({ -(hR - hL), 2.0f * delta, -(hU - hD) }, { 0.0f, 1.0f, 0.0f });
	}

	bool RaycastTerrain(
		const PhysicsTerrainDesc& terrain,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT3& direction,
		float maxDistance,
		PhysicsRaycastHit& outHit) {
		if (!IsValidTerrainDesc(terrain) || maxDistance <= 0.0f) {
			return false;
		}
		const DirectX::XMFLOAT3 dir = GroundRayDirection(direction);
		FallbackSpatialQueryWork::HeightColumn column(dir.x,dir.z,terrain.orientedStaticGround);
		const auto sample=[&](float x,float z,float& height) {
			return SampleTerrainHeight(terrain,x,z,height);
		};
		const uint32_t steps = (std::min)(uint32_t(256), (std::max)(uint32_t(16), static_cast<uint32_t>(maxDistance / (std::max)(terrain.spacing, 0.25f)) + 1u));
		float previousT = 0.0f;
		float previousDiff = 0.0f;
		bool previousValid = false;
		for (uint32_t i = 0; i <= steps; ++i) {
			const float t = maxDistance * static_cast<float>(i) / static_cast<float>(steps);
			const DirectX::XMFLOAT3 p = Add(origin, Scale(dir, t));
			float terrainY = 0.0f;
			if (!column.Sample(sample,p.x,p.z,terrainY)) {
				previousValid = false;
				continue;
			}
			const float diff = p.y - terrainY;
			if (std::fabs(diff) <= 0.002f || (previousValid && previousDiff > 0.0f && diff <= 0.0f)) {
				float lo = previousValid ? previousT : t;
				float hi = t;
				for (int refine = 0; refine < 8; ++refine) {
					const float mid = (lo + hi) * 0.5f;
					const DirectX::XMFLOAT3 mp = Add(origin, Scale(dir, mid));
					float mh = 0.0f;
					if (!column.Sample(sample,mp.x,mp.z,mh) || mp.y > mh) {
						lo = mid;
					}
					else {
						hi = mid;
					}
				}
				const float finalT = (lo + hi) * 0.5f;
				outHit.hit = true;
				outHit.ownerKey = terrain.ownerKey;
				outHit.shape = PhysicsShapeType::HeightField;
				outHit.role = PhysicsColliderRole::Ground;
				outHit.distance = finalT;
				outHit.position = Add(origin, Scale(dir, finalT));
				column.Sample(sample,outHit.position.x,outHit.position.z,outHit.position.y);
				outHit.normal = SampleTerrainNormal(terrain, outHit.position.x, outHit.position.z);
				outHit.debugName = terrain.debugName;
				return true;
			}
			previousT = t;
			previousDiff = diff;
			previousValid = true;
		}
		return false;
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

	DirectX::XMFLOAT4 NormalizeQuaternionOrIdentity(const DirectX::XMFLOAT4& value) {
		const float normSq = value.x * value.x + value.y * value.y + value.z * value.z + value.w * value.w;
		if (!std::isfinite(normSq) || normSq <= 1.0e-8f) {
			return { 0.0f, 0.0f, 0.0f, 1.0f };
		}
		const float invNorm = 1.0f / std::sqrt(normSq);
		return { value.x * invNorm, value.y * invNorm, value.z * invNorm, value.w * invNorm };
	}

	DirectX::XMFLOAT3 RotateVectorByQuaternion(const DirectX::XMFLOAT3& value, const DirectX::XMFLOAT4& rotation) {
		const DirectX::XMFLOAT4 q = NormalizeQuaternionOrIdentity(rotation);
		const float tx = 2.0f * (q.y * value.z - q.z * value.y);
		const float ty = 2.0f * (q.z * value.x - q.x * value.z);
		const float tz = 2.0f * (q.x * value.y - q.y * value.x);
		return {
			value.x + q.w * tx + (q.y * tz - q.z * ty),
			value.y + q.w * ty + (q.z * tx - q.x * tz),
			value.z + q.w * tz + (q.x * ty - q.y * tx)
		};
	}

	DirectX::XMFLOAT3 OrientedBoxAabbHalfExtents(const DirectX::XMFLOAT3& halfExtents, const DirectX::XMFLOAT4& rotation) {
		const DirectX::XMFLOAT3 h = { std::fabs(halfExtents.x), std::fabs(halfExtents.y), std::fabs(halfExtents.z) };
		const DirectX::XMFLOAT3 axisX = RotateVectorByQuaternion({ 1.0f, 0.0f, 0.0f }, rotation);
		const DirectX::XMFLOAT3 axisY = RotateVectorByQuaternion({ 0.0f, 1.0f, 0.0f }, rotation);
		const DirectX::XMFLOAT3 axisZ = RotateVectorByQuaternion({ 0.0f, 0.0f, 1.0f }, rotation);
		return {
			std::fabs(axisX.x) * h.x + std::fabs(axisY.x) * h.y + std::fabs(axisZ.x) * h.z,
			std::fabs(axisX.y) * h.x + std::fabs(axisY.y) * h.y + std::fabs(axisZ.y) * h.z,
			std::fabs(axisX.z) * h.x + std::fabs(axisY.z) * h.y + std::fabs(axisZ.z) * h.z
		};
	}

	DirectX::XMFLOAT3 BodyHalfExtentsApprox(const PhysicsBodyDesc& body) {
		switch (body.shape) {
		case PhysicsShapeType::Sphere:
			return { body.radius, body.radius, body.radius };
		case PhysicsShapeType::Capsule:
			return { body.radius, body.height * 0.5f, body.radius };
		case PhysicsShapeType::Box:
		default:
			return OrientedBoxAabbHalfExtents(body.halfExtents, body.rotation);
		}
	}

	DirectX::XMFLOAT3 QueryHalfExtentsApprox(const PhysicsOverlapRequest& request) {
		switch (request.shape) {
		case PhysicsShapeType::Sphere:
			return { request.radius, request.radius, request.radius };
		case PhysicsShapeType::Capsule:
			return { request.radius, request.height * 0.5f, request.radius };
		case PhysicsShapeType::Box:
		default:
			return OrientedBoxAabbHalfExtents(request.halfExtents, request.rotation);
		}
	}

	DirectX::XMFLOAT3 QueryHalfExtentsApprox(const PhysicsSweepRequest& request) {
		switch (request.shape) {
		case PhysicsShapeType::Sphere:
			return { request.radius, request.radius, request.radius };
		case PhysicsShapeType::Capsule:
			return { request.radius, request.height * 0.5f, request.radius };
		case PhysicsShapeType::Box:
		default:
			return OrientedBoxAabbHalfExtents(request.halfExtents, request.rotation);
		}
	}

	DirectX::XMFLOAT3 NormalizeOrDefault(const DirectX::XMFLOAT3& value, const DirectX::XMFLOAT3& fallback) {
		const float lengthSq = value.x * value.x + value.y * value.y + value.z * value.z;
		if (lengthSq <= 1e-8f || !std::isfinite(lengthSq)) {
			return fallback;
		}
		const float invLength = 1.0f / std::sqrt(lengthSq);
		return { value.x * invLength, value.y * invLength, value.z * invLength };
	}

	bool RaycastAabb(
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT3& direction,
		const DirectX::XMFLOAT3& center,
		const DirectX::XMFLOAT3& halfExtents,
		float maxDistance,
		float* outDistance,
		DirectX::XMFLOAT3* outNormal) {
		const float o[3] = { origin.x, origin.y, origin.z };
		const float d[3] = { direction.x, direction.y, direction.z };
		const float minV[3] = {
			center.x - halfExtents.x,
			center.y - halfExtents.y,
			center.z - halfExtents.z
		};
		const float maxV[3] = {
			center.x + halfExtents.x,
			center.y + halfExtents.y,
			center.z + halfExtents.z
		};

		float tMin = 0.0f;
		float tMax = maxDistance;
		DirectX::XMFLOAT3 hitNormal = { 0.0f, 0.0f, 0.0f };
		for (int axis = 0; axis < 3; ++axis) {
			if (std::fabs(d[axis]) < 1e-6f) {
				if (o[axis] < minV[axis] || o[axis] > maxV[axis]) {
					return false;
				}
				continue;
			}
			const float inv = 1.0f / d[axis];
			float nearT = (minV[axis] - o[axis]) * inv;
			float farT = (maxV[axis] - o[axis]) * inv;
			float normalSign = inv >= 0.0f ? -1.0f : 1.0f;
			if (nearT > farT) {
				std::swap(nearT, farT);
				// normalSign already selects the entry face from ray direction.
				// Sorting slab distances must not reverse that face a second time.
			}
			if (nearT > tMin) {
				tMin = nearT;
				hitNormal = { 0.0f, 0.0f, 0.0f };
				if (axis == 0) hitNormal.x = normalSign;
				if (axis == 1) hitNormal.y = normalSign;
				if (axis == 2) hitNormal.z = normalSign;
			}
			tMax = (std::min)(tMax, farT);
			if (tMin > tMax) {
				return false;
			}
		}
		if (tMin < 0.0f || tMin > maxDistance) {
			return false;
		}
		if (hitNormal.x == 0.0f && hitNormal.y == 0.0f && hitNormal.z == 0.0f) {
			hitNormal = NormalizeOrDefault({ -direction.x, -direction.y, -direction.z }, { 0.0f, 1.0f, 0.0f });
		}
		if (outDistance) {
			*outDistance = tMin;
		}
		if (outNormal) {
			*outNormal = hitNormal;
		}
		return true;
	}

	bool UsesOrientedTop(const PhysicsBodyDesc& b) {
		return b.bodyType == PhysicsBodyType::Static && b.shape == PhysicsShapeType::Box &&
			b.role == PhysicsColliderRole::Ground && !b.isTrigger &&
			(std::fabs(b.rotation.x)+std::fabs(b.rotation.y)+std::fabs(b.rotation.z) > 1.0e-6f);
	}

	bool RaycastGroundBox(const PhysicsBodyDesc& b, const DirectX::XMFLOAT3& start,
		const DirectX::XMFLOAT3& dir, float range, float* t, DirectX::XMFLOAT3* normal) {
		const DirectX::XMFLOAT4 inv{-b.rotation.x,-b.rotation.y,-b.rotation.z,b.rotation.w};
		const auto local = RotateVectorByQuaternion({start.x-b.center.x,start.y-b.center.y,start.z-b.center.z},inv);
		DirectX::XMFLOAT3 face{};
		if (!RaycastAabb(local,RotateVectorByQuaternion(dir,inv),{},b.halfExtents,range,t,&face)) return false;
		*normal = RotateVectorByQuaternion(face,b.rotation);
		return true;
	}

	DirectX::XMFLOAT3 NearestAabbSurfaceNormal(
		const DirectX::XMFLOAT3& point,
		const DirectX::XMFLOAT3& center,
		const DirectX::XMFLOAT3& halfExtents) {
		const float minX = center.x - halfExtents.x;
		const float maxX = center.x + halfExtents.x;
		const float minY = center.y - halfExtents.y;
		const float maxY = center.y + halfExtents.y;
		const float minZ = center.z - halfExtents.z;
		const float maxZ = center.z + halfExtents.z;

		float best = std::fabs(point.x - minX);
		DirectX::XMFLOAT3 normal = { -1.0f, 0.0f, 0.0f };
		auto consider = [&](float distance, const DirectX::XMFLOAT3& candidate) {
			if (distance < best) {
				best = distance;
				normal = candidate;
			}
		};
		consider(std::fabs(maxX - point.x), { 1.0f, 0.0f, 0.0f });
		consider(std::fabs(point.y - minY), { 0.0f, -1.0f, 0.0f });
		consider(std::fabs(maxY - point.y), { 0.0f, 1.0f, 0.0f });
		consider(std::fabs(point.z - minZ), { 0.0f, 0.0f, -1.0f });
		consider(std::fabs(maxZ - point.z), { 0.0f, 0.0f, 1.0f });
		return normal;
	}

	bool AabbOverlaps(
		const DirectX::XMFLOAT3& centerA,
		const DirectX::XMFLOAT3& halfA,
		const DirectX::XMFLOAT3& centerB,
		const DirectX::XMFLOAT3& halfB) {
		return std::fabs(centerA.x - centerB.x) <= halfA.x + halfB.x &&
			std::fabs(centerA.y - centerB.y) <= halfA.y + halfB.y &&
			std::fabs(centerA.z - centerB.z) <= halfA.z + halfB.z;
	}

	using ConservativeSweepBounds=FallbackSpatialQueryWork::Query;

	ConservativeSweepBounds BuildConservativeSweepBounds(
		const DirectX::XMFLOAT3& start,
		const DirectX::XMFLOAT3& end,
		const DirectX::XMFLOAT3& queryHalf) {
		return FallbackSpatialQueryWork::Bounds({start.x,start.y,start.z},{end.x,end.y,end.z},
			{queryHalf.x,queryHalf.y,queryHalf.z});
	}

	bool AabbPenetration(
		const DirectX::XMFLOAT3& centerA,
		const DirectX::XMFLOAT3& halfA,
		const DirectX::XMFLOAT3& centerB,
		const DirectX::XMFLOAT3& halfB,
		DirectX::XMFLOAT3* outNormal,
		float* outDepth) {
		const float dx = centerA.x - centerB.x;
		const float dy = centerA.y - centerB.y;
		const float dz = centerA.z - centerB.z;
		const float overlapX = halfA.x + halfB.x - std::fabs(dx);
		const float overlapY = halfA.y + halfB.y - std::fabs(dy);
		const float overlapZ = halfA.z + halfB.z - std::fabs(dz);
		if (overlapX <= 0.0f || overlapY <= 0.0f || overlapZ <= 0.0f) {
			return false;
		}

		DirectX::XMFLOAT3 normal = { dx >= 0.0f ? 1.0f : -1.0f, 0.0f, 0.0f };
		float depth = overlapX;
		if (overlapY < depth) {
			depth = overlapY;
			normal = { 0.0f, dy >= 0.0f ? 1.0f : -1.0f, 0.0f };
		}
		if (overlapZ < depth) {
			depth = overlapZ;
			normal = { 0.0f, 0.0f, dz >= 0.0f ? 1.0f : -1.0f };
		}
		if (outNormal) {
			*outNormal = normal;
		}
		if (outDepth) {
			*outDepth = depth;
		}
		return true;
	}

	DirectX::XMFLOAT3 Add(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		return { a.x + b.x, a.y + b.y, a.z + b.z };
	}

	DirectX::XMFLOAT3 Sub(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		return { a.x - b.x, a.y - b.y, a.z - b.z };
	}

	DirectX::XMFLOAT3 Scale(const DirectX::XMFLOAT3& value, float scale) {
		return { value.x * scale, value.y * scale, value.z * scale };
	}

	float Dot(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	float Length(const DirectX::XMFLOAT3& value) {
		return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
	}

	uint32_t RoleMask(std::initializer_list<PhysicsColliderRole> roles) {
		uint32_t mask = 0;
		for (PhysicsColliderRole role : roles) {
			mask |= RoleMaskBit(role);
		}
		return mask;
	}

	float BodyHorizontalRadius(const PhysicsBodyDesc& body) {
		switch (body.shape) {
		case PhysicsShapeType::Sphere:
		case PhysicsShapeType::Capsule:
			return (std::max)(0.01f, body.radius);
		case PhysicsShapeType::Box:
		default:
			{
				const DirectX::XMFLOAT3 half = BodyHalfExtentsApprox(body);
				return (std::max)(half.x, half.z);
			}
		}
	}

	bool XzOverlapsBox(const DirectX::XMFLOAT3& point, float radius, const PhysicsBodyDesc& body) {
		const DirectX::XMFLOAT3 half = BodyHalfExtentsApprox(body);
		const float minX = body.center.x - half.x - radius;
		const float maxX = body.center.x + half.x + radius;
		const float minZ = body.center.z - half.z - radius;
		const float maxZ = body.center.z + half.z + radius;
		return point.x >= minX && point.x <= maxX && point.z >= minZ && point.z <= maxZ;
	}

	bool XzOverlapsCircle(const DirectX::XMFLOAT3& point, float radius, const PhysicsBodyDesc& body, float* outDistance = nullptr) {
		const float combined = radius + BodyHorizontalRadius(body);
		const float dx = point.x - body.center.x;
		const float dz = point.z - body.center.z;
		const float distanceSq = dx * dx + dz * dz;
		if (outDistance) {
			*outDistance = std::sqrt((std::max)(0.0f, distanceSq));
		}
		return distanceSq <= combined * combined;
	}

	bool XzOverlapsBody(const DirectX::XMFLOAT3& point, float radius, const PhysicsBodyDesc& body) {
		return body.shape == PhysicsShapeType::Box
			? XzOverlapsBox(point, radius, body)
			: XzOverlapsCircle(point, radius, body);
	}

	bool XzInsideStableTop(const DirectX::XMFLOAT3& point, float radius, const PhysicsBodyDesc& body) {
		if (body.shape != PhysicsShapeType::Box) {
			return false;
		}
		const DirectX::XMFLOAT3 half = BodyHalfExtentsApprox(body);
		const float insetX = (std::min)(radius * 0.35f, half.x * 0.75f);
		const float insetZ = (std::min)(radius * 0.35f, half.z * 0.75f);
		return point.x >= body.center.x - half.x + insetX &&
			point.x <= body.center.x + half.x - insetX &&
			point.z >= body.center.z - half.z + insetZ &&
			point.z <= body.center.z + half.z - insetZ;
	}

	DirectX::XMFLOAT4 RoleColor(PhysicsColliderRole role, bool groundedCharacter) {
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
}

void KinematicFallbackPhysicsBackend::Initialize() {
	mInitialized = true;
}

void KinematicFallbackPhysicsBackend::Shutdown() {
	mInitialized = false;
	mNextCharacterId = 1;
	mSimulationSteps = 0;
	mCharacterMoves = 0;
	mCharacterContacts = 0;
	mRaycastQueries = 0;
	mOverlapQueries = 0;
	mSweepQueries = 0;
	mSweepHits = 0;
	mPenetrationResolves = 0;
	mSceneQueryHits = 0;
	mLastFrameContacts = 0;
	mLastFrameQueryHits = 0;
	mLastSweep = {};
	mLastBlockingSweep = {};
	mLastSweepSkinWidth = 0.0f;
	mLastCharacterY = 0.0f;
	mLastCharacterVelocityY = 0.0f;
	mLastCharacterGroundY = 0.0f;
	mLastCharacterStepHeight = 0.0f;
	mLastCharacterGrounded = false;
	mLastCharacterSteppedUp = false;
	mLastCollisionValid = false;
	mLastCollisionRole = PhysicsColliderRole::Wall;
	mCharacters.clear();
	mBodies.clear();
	mSweepBodyBounds.clear();
	mBodyQueryBlocks.Clear();
	mTerrain = {};
	mTerrainSubmitted = false;
	mProjectileWorldPublished = false;
}

void KinematicFallbackPhysicsBackend::BeginFrame(float deltaTime) {
	if (!mInitialized) {
		Initialize();
	}
	if (ClampDt(deltaTime) > 0.0f) {
		++mSimulationSteps;
	}
	mLastFrameContacts = 0;
	mLastFrameQueryHits = 0;
	mLastCollisionValid = false;
	mLastCharacterSteppedUp = false;
	ClearBodies();
}

void KinematicFallbackPhysicsBackend::SetAuthoringDeltaTime(float) {
}

void KinematicFallbackPhysicsBackend::StepFixed(float) {
}

void KinematicFallbackPhysicsBackend::ClearBodies() {
	mProjectileWorldPublished = false;
	mBodies.clear();
	mSweepBodyBounds.clear();
	mBodyQueryBlocks.Clear();
	// A revisioned field can keep its samples for reuse, but it is not an
	// active/queryable collider until SetTerrain renews it in this generation.
	if (!mTerrain.sampleRevision) mTerrain = {};
	mTerrainSubmitted = false;
}

void KinematicFallbackPhysicsBackend::FinalizeBodies() {
	if (!mTerrainSubmitted && mTerrain.sampleRevision) mTerrain = {};
	if (mInitialized && !mProjectileWorldPublished) {
		if (++mProjectileWorldRevision == 0u) ++mProjectileWorldRevision;
		mProjectileWorldPublished = true;
	}
}

void KinematicFallbackPhysicsBackend::AddBody(const PhysicsBodyDesc& desc) {
	if (!mInitialized) {
		Initialize();
	}
	PhysicsBodyDesc body = desc;
	if (body.shape == PhysicsShapeType::HeightField) {
		return;
	}
	if (body.isTrigger) {
		body.role = PhysicsColliderRole::Trigger;
	}
	if (body.materialId != PhysicsMaterialId::Default) {
		ApplyPhysicsMaterialPreset(body);
	}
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

	if (body.shape == PhysicsShapeType::Box) {
		body.rotation = NormalizeQuaternionOrIdentity(body.rotation);
		body.halfExtents.x = std::fabs(body.halfExtents.x);
		body.halfExtents.y = std::fabs(body.halfExtents.y);
		body.halfExtents.z = std::fabs(body.halfExtents.z);
		if (body.halfExtents.x <= 0.0f || body.halfExtents.y <= 0.0f || body.halfExtents.z <= 0.0f) {
			return;
		}
	}
	else if (body.shape == PhysicsShapeType::Sphere) {
		body.radius = std::fabs(body.radius);
		if (body.radius <= 0.0f) {
			return;
		}
		body.height = body.radius * 2.0f;
	}
	else {
		body.radius = std::fabs(body.radius);
		body.height = (std::max)(std::fabs(body.height), body.radius * 2.0f);
		if (body.radius <= 0.0f) {
			return;
		}
	}
	ApplyPhysicsMaterialDensityMass(body);
	// MoveCharacter appends its capsule after FinalizeBodies. Neither the
	// original shaft ray nor target world access sees that character proxy.
	if (ShouldIncludeBodyForQuery(body, ProjectileWorldPublicationFilter())) mProjectileWorldPublished = false;
	mBodies.push_back(body);
	const DirectX::XMFLOAT3 sweepHalf = BodyHalfExtentsApprox(body);
	mSweepBodyBounds.push_back({ sweepHalf, FallbackSpatialQueryWork::SweepBodyBroadBounds::Prepare(
		{body.center.x,body.center.y,body.center.z},{sweepHalf.x,sweepHalf.y,sweepHalf.z}) });
	mBodyQueryBlocks.Add({body.center.x,body.center.y,body.center.z},{sweepHalf.x,sweepHalf.y,sweepHalf.z},RoleMaskBit(body.role));
}

void KinematicFallbackPhysicsBackend::SetTerrain(const PhysicsTerrainDesc& desc) {
	mProjectileWorldPublished = false;
	if (SamePhysicsTerrainSnapshot(mTerrain, desc) && IsValidTerrainDesc(mTerrain)) {
		mTerrainSubmitted = true;
		return;
	}
	mTerrain = desc;
	if (mTerrain.collisionMask == 0) {
		mTerrain.collisionMask = DefaultPhysicsCollisionMask(mTerrain.collisionLayer);
	}
	mTerrainSubmitted = IsValidTerrainDesc(mTerrain);
}

void KinematicFallbackPhysicsBackend::ClearTerrain() {
	mProjectileWorldPublished = false;
	mTerrain = {};
	mTerrainSubmitted = false;
}

size_t KinematicFallbackPhysicsBackend::ReadBodyStates(PhysicsBodyState* outStates, size_t maxStates) const {
	if (!outStates || maxStates == 0) {
		return 0;
	}
	size_t written = 0;
	for (const PhysicsBodyDesc& body : mBodies) {
		if (body.bodyType != PhysicsBodyType::Dynamic || IsTriggerRole(body)) {
			continue;
		}
		PhysicsBodyState& state = outStates[written++];
		state.ownerKey = body.ownerKey;
		state.bodyType = body.bodyType;
		state.role = body.role;
		state.position = body.center;
		state.rotation = body.rotation;
		state.linearVelocity = body.linearVelocity;
		state.angularVelocity = body.angularVelocity;
		state.active = false;
		if (written >= maxStates) {
			break;
		}
	}
	return written;
}

size_t KinematicFallbackPhysicsBackend::DrainEvents(PhysicsContactEvent* outEvents, size_t maxEvents) {
	(void)outEvents;
	(void)maxEvents;
	return 0;
}

PhysicsImpulseResult KinematicFallbackPhysicsBackend::ApplyImpulse(const PhysicsImpulseRequest& request) {
	++mImpulseRequests;
	mLastImpulseOwnerKey = request.ownerKey;
	mLastImpulse = request.impulse;
	mLastAngularImpulse = request.angularImpulse;

	PhysicsImpulseResult result = {};
	result.ownerKey = request.ownerKey;
	for (const PhysicsBodyDesc& body : mBodies) {
		if (body.ownerKey != request.ownerKey) {
			continue;
		}
		result.foundBody = true;
		result.dynamicBody = body.bodyType == PhysicsBodyType::Dynamic && !IsTriggerRole(body);
		if (result.dynamicBody) {
			result.status = "FallbackNoDynamicSolve";
		}
		else {
			result.status = "NotDynamicBody";
		}
		++mImpulseMisses;
		mLastImpulseStatus = result.status;
		return result;
	}

	result.status = "BodyNotFound";
	++mImpulseMisses;
	mLastImpulseStatus = result.status;
	return result;
}

PhysicsForceResult KinematicFallbackPhysicsBackend::ApplyForce(const PhysicsForceRequest& request) {
	++mForceRequests;
	mLastForceOwnerKey = request.ownerKey;
	mLastForce = request.force;
	mLastTorque = request.torque;

	PhysicsForceResult result = {};
	result.ownerKey = request.ownerKey;
	for (const PhysicsBodyDesc& body : mBodies) {
		if (body.ownerKey != request.ownerKey) {
			continue;
		}
		result.foundBody = true;
		result.dynamicBody = body.bodyType == PhysicsBodyType::Dynamic && !IsTriggerRole(body);
		result.status = result.dynamicBody ? "FallbackNoDynamicSolve" : "NotDynamicBody";
		++mForceMisses;
		mLastForceStatus = result.status;
		return result;
	}

	result.status = "BodyNotFound";
	++mForceMisses;
	mLastForceStatus = result.status;
	return result;
}

DirectX::XMFLOAT3 KinematicFallbackPhysicsBackend::ResolveCameraPosition(const DirectX::XMFLOAT3& focus, const DirectX::XMFLOAT3& desiredPosition, float radius, bool* outBlocked) const {
	DirectX::XMFLOAT3 result = desiredPosition;
	const float safeRadius = (std::max)(0.05f, radius);
	bool blocked = false;
	for (const PhysicsBodyDesc& body : mBodies) {
		if (!IsBlockingRole(body)) {
			continue;
		}
		const DirectX::XMFLOAT3 half = BodyHalfExtentsApprox(body);
		const float minX = body.center.x - half.x - safeRadius;
		const float maxX = body.center.x + half.x + safeRadius;
		const float minY = body.center.y - half.y - safeRadius;
		const float maxY = body.center.y + half.y + safeRadius;
		const float minZ = body.center.z - half.z - safeRadius;
		const float maxZ = body.center.z + half.z + safeRadius;
		if (result.x >= minX && result.x <= maxX &&
			result.y >= minY && result.y <= maxY &&
			result.z >= minZ && result.z <= maxZ) {
			DirectX::XMFLOAT3 away = {
				result.x - body.center.x,
				result.y - body.center.y,
				result.z - body.center.z
			};
			const float lenSq = away.x * away.x + away.y * away.y + away.z * away.z;
			if (lenSq <= 1e-5f) {
				away = { 0.0f, 0.0f, 1.0f };
			}
			const float len = std::sqrt((std::max)(1e-5f, lenSq));
			away.x /= len;
			away.y /= len;
			away.z /= len;
			result.x = body.center.x + away.x * (half.x + safeRadius);
			result.y = body.center.y + away.y * (half.y + safeRadius);
			result.z = body.center.z + away.z * (half.z + safeRadius);
			blocked = true;
		}
	}
	if (outBlocked) {
		*outBlocked = blocked;
	}
	(void)focus;
	return result;
}

void KinematicFallbackPhysicsBackend::PruneCharacterControllers(const void* domain, PhysicsCharacterKeepPredicate keep) {
	if (!domain || !keep) return;
	mCharacters.erase(std::remove_if(mCharacters.begin(), mCharacters.end(), [&](const CharacterRecord& record) {
		return record.lifetime.domain == domain && !keep(record.lifetime);
	}), mCharacters.end());
}

PhysicsCharacterHandle KinematicFallbackPhysicsBackend::ResolveCharacterHandle(PhysicsCharacterHandle current, const PhysicsCharacterDesc& desc) {
	const uint64_t ownerKey = desc.ownerKey;
	if (current.IsValid()) {
		for (const CharacterRecord& record : mCharacters) {
			if (record.handle.id == current.id && record.handle.generation == current.generation &&
				record.ownerKey == ownerKey && record.lifetime == desc.lifetime) {
				return current;
			}
		}
	}
	if (ownerKey != 0) {
		for (const CharacterRecord& record : mCharacters) {
			if (record.ownerKey == ownerKey && record.lifetime == desc.lifetime) {
				return record.handle;
			}
		}
	}

	CharacterRecord record = {};
	record.handle.id = mNextCharacterId++;
	record.handle.generation = record.generation;
	record.ownerKey = ownerKey;
	record.lifetime = desc.lifetime;
	mCharacters.push_back(record);
	return record.handle;
}

PhysicsCharacterMoveResult KinematicFallbackPhysicsBackend::MoveCharacter(const PhysicsCharacterMoveRequest& request) {
	if (!mInitialized) {
		Initialize();
	}

	PhysicsCharacterMoveResult result = {};
	result.handle = ResolveCharacterHandle(request.handle, request.desc);
	const float dt = ClampDt(request.deltaTime);
	result.position = request.desc.position;
	result.velocity = request.currentVelocity;
	result.groundNormal = { 0.0f, 1.0f, 0.0f };
	if (dt <= 0.0f) {
		return result;
	}

	const float radius = (std::max)(0.01f, request.desc.radius);
	const float height = (std::max)(radius * 2.0f, request.desc.height);
	const float stepHeight = (std::max)(0.0f, (std::min)(request.desc.stepHeight, 1.2f));
	const float groundSnapDistance = (std::max)(0.0f, (std::min)(request.desc.groundSnapDistance, 1.2f));
	const float skinWidth = (std::max)(0.0f, (std::max)(request.desc.skinWidth, radius * 0.02f));
	const float minMoveDistance = (std::max)(0.0001f, request.desc.minMoveDistance);
	const int maxSlideIterations = (std::max)(1, (std::min)(request.desc.maxSlideIterations, 6));
	const uint64_t ownerKey = request.desc.ownerKey;

	const uint32_t supportMask = RoleMask({
		PhysicsColliderRole::Ground
	});
	const uint32_t wallMask = RoleMask({
		PhysicsColliderRole::Wall,
		PhysicsColliderRole::Kinematic,
		PhysicsColliderRole::DynamicPlaceholder
	});
	const uint32_t solidMask = supportMask | wallMask;

	auto makeFilter = [&](uint32_t roleMask) {
		PhysicsQueryFilter filter = {};
		filter.ignoreOwnerKey = ownerKey;
		filter.roleMask = roleMask;
		filter.includeTriggers = false;
		filter.includeCharacters = false;
		return filter;
	};
	const PhysicsQueryFilter supportFilter = makeFilter(supportMask);
	const PhysicsQueryFilter wallFilter = makeFilter(wallMask);
	const PhysicsQueryFilter solidFilter = makeFilter(solidMask);
	const bool useTerrainSupport = mTerrainSubmitted && mTerrain.supportsFallbackCharacters &&
		ShouldIncludeTerrainForQuery(mTerrain, supportFilter);
	const float maxSlope = std::isfinite(request.desc.maxSlopeAngleDeg)
		? std::clamp(request.desc.maxSlopeAngleDeg, 0.0f, 89.9f) : 50.0f;
	const float minTerrainNormalY = useTerrainSupport ? std::cos(maxSlope * 0.01745329252f) : 1.0f;

	auto contactSkinForRole = [&](PhysicsColliderRole role) {
		return role == PhysicsColliderRole::DynamicPlaceholder
			? (std::min)(skinWidth, 0.006f)
			: skinWidth;
	};

	auto capsuleCenter = [&](const DirectX::XMFLOAT3& bottom) {
		return DirectX::XMFLOAT3{ bottom.x, bottom.y + height * 0.5f, bottom.z };
	};

	auto sweepFromBottom = [&](const DirectX::XMFLOAT3& bottom, const DirectX::XMFLOAT3& delta, const PhysicsQueryFilter& filter) {
		PhysicsSweepRequest sweep = {};
		sweep.shape = PhysicsShapeType::Capsule;
		sweep.origin = capsuleCenter(bottom);
		sweep.target = Add(sweep.origin, delta);
		sweep.direction = delta;
		sweep.maxDistance = Length(delta);
		sweep.radius = radius;
		sweep.height = height;
		sweep.skinWidth = skinWidth;
		sweep.filter = filter;
		return Sweep(sweep);
	};

	struct SupportInfo {
		bool supported = false;
		bool terrain = false;
		float groundY = 0.0f;
		PhysicsColliderRole role = PhysicsColliderRole::Ground;
		DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
		DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f };
	};
	auto sampleTerrainSupport = [&](const DirectX::XMFLOAT3& footPosition) {
		SupportInfo info = {};
		if (useTerrainSupport && std::isfinite(footPosition.x) && std::isfinite(footPosition.z) &&
			SampleTerrainHeight(mTerrain, footPosition.x, footPosition.z, info.groundY) && std::isfinite(info.groundY)) {
			info.normal = SampleTerrainNormal(mTerrain, footPosition.x, footPosition.z);
			info.terrain = info.supported = info.normal.y >= minTerrainNormalY;
		}
		return info;
	};
	auto findSupport = [&](const DirectX::XMFLOAT3& footPosition, float toleranceAbove, float toleranceBelow, bool includeBlockingTops) {
		SupportInfo info = {};
		// The persisted ground value records the last resolved bottom; it is
		// not another floor above a newly compressed snow cell or beyond its rim.
		info.groundY = useTerrainSupport ? -1000.0f : request.desc.groundY;
		if (!useTerrainSupport && footPosition.y >= request.desc.groundY - toleranceBelow &&
			footPosition.y <= request.desc.groundY + toleranceAbove) {
			info.supported = true;
		}
		const SupportInfo terrain = sampleTerrainSupport(footPosition);
		if (terrain.supported && footPosition.y >= terrain.groundY - toleranceBelow &&
			footPosition.y <= terrain.groundY + toleranceAbove) {
			info = terrain;
		}
		for (const PhysicsBodyDesc& body : mBodies) {
			const bool stableGround = IsSupportRole(body);
			const bool provisionalBlockingTop = includeBlockingTops && IsBlockingRole(body) && XzInsideStableTop(footPosition, radius, body);
			if (!stableGround && !provisionalBlockingTop) {
				continue;
			}
			const DirectX::XMFLOAT3 half = BodyHalfExtentsApprox(body);
			float topY = body.center.y + half.y;
			DirectX::XMFLOAT3 topNormal{0.0f, 1.0f, 0.0f};
			if (stableGround && !XzOverlapsBody(footPosition, radius, body)) {
				continue;
			}
			if (stableGround && useTerrainSupport && mTerrain.orientedStaticGround && UsesOrientedTop(body)) {
				const DirectX::XMFLOAT3 from{footPosition.x,topY+0.02f,footPosition.z};
				float d=0.0f;
				if (!RaycastGroundBox(body,from,{0,-1,0},2*half.y+0.04f,&d,&topNormal) ||
					topNormal.y < minTerrainNormalY) continue;
				topY=from.y-d;
			}
			if (footPosition.y >= topY - toleranceBelow && footPosition.y <= topY + toleranceAbove && topY >= info.groundY - 0.001f) {
				info.supported = true;
				info.terrain = false;
				info.groundY = topY;
				info.role = body.role;
				info.normal = topNormal;
				info.velocity = body.linearVelocity;
			}
		}
		return info;
	};

	auto resolveInitialPenetration = [&](DirectX::XMFLOAT3& position) {
		for (int i = 0; i < 4; ++i) {
			const PhysicsSweepHit hit = sweepFromBottom(position, { 0.0f, 0.0f, 0.0f }, solidFilter);
			if (!hit.hit || !hit.startPenetrating) {
				return;
			}
			if (IsNonGroundTopContact(hit) && hit.penetrationDepth <= skinWidth + 0.025f) {
				// Non-ground tops are handled by the vertical sweep contact below. Adding a
				// skin-width depenetration here makes the controller bounce every frame.
				mLastCollisionValid = true;
				mLastCollisionRole = hit.role;
				return;
			}
			const float push = hit.penetrationDepth + skinWidth + 0.001f;
			position = Add(position, Scale(hit.normal, push));
			++mPenetrationResolves;
			++result.collisionCount;
			mLastCollisionValid = true;
			mLastCollisionRole = hit.role;
		}
	};

	auto safeMove = [&](DirectX::XMFLOAT3& position, DirectX::XMFLOAT3 delta, const PhysicsQueryFilter& filter, bool verticalMove) {
		for (int iter = 0; iter < maxSlideIterations; ++iter) {
			const float moveLength = Length(delta);
			if (moveLength <= minMoveDistance) {
				return;
			}
			const PhysicsSweepHit hit = sweepFromBottom(position, delta, filter);
			if (!hit.hit) {
				position = Add(position, delta);
				return;
			}
			++result.collisionCount;
			mLastCollisionValid = true;
			mLastCollisionRole = hit.role;
			if (hit.startPenetrating) {
				if (IsNonGroundTopContact(hit) && hit.penetrationDepth <= skinWidth + 0.025f) {
					if (verticalMove && delta.y < 0.0f) {
						result.grounded = true;
						result.groundNormal = hit.normal;
						result.velocity.y = 0.0f;
						return;
					}
					if (!verticalMove) {
						position = Add(position, delta);
						return;
					}
				}
				position = Add(position, Scale(hit.normal, hit.penetrationDepth + skinWidth + 0.001f));
				++mPenetrationResolves;
				const float inward = Dot(delta, hit.normal);
				if (inward < 0.0f) {
					delta = Sub(delta, Scale(hit.normal, inward));
				}
				continue;
			}

			const DirectX::XMFLOAT3 direction = Scale(delta, 1.0f / moveLength);
			const float incoming = Dot(delta, hit.normal);
			const float contactSkin = contactSkinForRole(hit.role);
			if (hit.distance <= contactSkin + 0.001f && incoming >= -0.0001f) {
				position = Add(position, delta);
				return;
			}
			const float safeDistance = (std::max)(0.0f, hit.distance - contactSkin);
			position = Add(position, Scale(direction, safeDistance));

			if (verticalMove) {
				if (hit.normal.y > 0.45f && delta.y < 0.0f) {
					result.grounded = true;
					result.groundNormal = hit.normal;
					result.velocity.y = 0.0f;
					return;
				}
				if (hit.normal.y < -0.45f && delta.y > 0.0f) {
					result.velocity.y = 0.0f;
					return;
				}
			}

			DirectX::XMFLOAT3 consumed = Scale(direction, hit.distance);
			delta = Sub(delta, consumed);
			const float inward = Dot(delta, hit.normal);
			if (inward < 0.0f) {
				delta = Sub(delta, Scale(hit.normal, inward));
			}
			if (hit.distance <= contactSkin + 0.001f && Length(delta) <= moveLength * 0.25f) {
				return;
			}
		}
	};

	auto tryStepMove = [&](DirectX::XMFLOAT3& position, const DirectX::XMFLOAT3& horizontalDelta) {
		if (!result.grounded || stepHeight <= 0.001f || Length(horizontalDelta) <= minMoveDistance) {
			return false;
		}
		const PhysicsSweepHit wallHit = sweepFromBottom(position, horizontalDelta, wallFilter);
		if (!wallHit.hit || wallHit.startPenetrating || wallHit.normal.y > 0.35f) {
			return false;
		}
		if (wallHit.role == PhysicsColliderRole::DynamicPlaceholder || wallHit.role == PhysicsColliderRole::Kinematic) {
			return false;
		}
		if (wallHit.distance <= skinWidth + 0.001f && Dot(horizontalDelta, wallHit.normal) >= -0.0001f) {
			return false;
		}

		DirectX::XMFLOAT3 raised = position;
		raised.y += stepHeight;
		const PhysicsSweepHit raisedOverlap = sweepFromBottom(raised, { 0.0f, 0.0f, 0.0f }, wallFilter);
		if (raisedOverlap.hit && raisedOverlap.startPenetrating) {
			return false;
		}

		DirectX::XMFLOAT3 candidate = raised;
		const PhysicsSweepHit raisedHit = sweepFromBottom(raised, horizontalDelta, wallFilter);
		if (raisedHit.hit && raisedHit.startPenetrating) {
			return false;
		}
		if (raisedHit.hit) {
			const float horizontalLength = Length(horizontalDelta);
			if (horizontalLength <= minMoveDistance) {
				return false;
			}
			const float safeDistance = (std::max)(0.0f, raisedHit.distance - skinWidth);
			candidate = Add(candidate, Scale(Scale(horizontalDelta, 1.0f / horizontalLength), safeDistance));
		}
		else {
			candidate = Add(candidate, horizontalDelta);
		}

		SupportInfo support = findSupport(candidate, 0.05f, stepHeight + groundSnapDistance + skinWidth, false);
		if (!support.supported) {
			const PhysicsSweepHit downHit = sweepFromBottom(candidate, { 0.0f, -(stepHeight + groundSnapDistance + skinWidth), 0.0f }, supportFilter);
			if (!downHit.hit || downHit.normal.y < 0.45f) {
				return false;
			}
			support.supported = true;
			support.groundY = downHit.position.y - height * 0.5f;
			support.role = downHit.role;
			support.normal = downHit.normal;
		}
		if (support.groundY < position.y - 0.05f || support.groundY > position.y + stepHeight + 0.05f) {
			return false;
		}
		position.x = candidate.x;
		position.z = candidate.z;
		position.y = support.groundY;
		result.grounded = true;
		result.groundNormal = support.normal;
		result.velocity.y = 0.0f;
		++result.collisionCount;
		mLastCharacterSteppedUp = true;
		mLastCollisionValid = true;
		mLastCollisionRole = support.role;
		return true;
	};

	resolveInitialPenetration(result.position);

	SupportInfo currentSupport = findSupport(result.position, 0.10f, 0.10f, true);
	result.grounded = currentSupport.supported && result.velocity.y <= 0.0f;
	if (result.grounded && std::fabs(result.position.y - currentSupport.groundY) <= 0.10f) {
		result.position.y = currentSupport.groundY;
		result.groundNormal = currentSupport.normal;
		mLastCollisionValid = true;
		mLastCollisionRole = currentSupport.role;
	}

	const bool verticalVelocityOverride =
		request.overrideVerticalVelocity &&
		std::isfinite(request.desiredVerticalVelocity);

	if (result.grounded && !request.jumpPressed && !verticalVelocityOverride) {
		const DirectX::XMFLOAT3 supportDelta = {
			currentSupport.velocity.x * dt,
			0.0f,
			currentSupport.velocity.z * dt
		};
		if (Length(supportDelta) > minMoveDistance) {
			safeMove(result.position, supportDelta, wallFilter, false);
		}
	}

	result.velocity.x = request.desiredHorizontalVelocity.x;
	result.velocity.z = request.desiredHorizontalVelocity.z;
	if (verticalVelocityOverride) {
		result.velocity.y = request.desiredVerticalVelocity;
		if (result.velocity.y > 0.05f) {
			result.grounded = false;
		}
	}
	else if (request.jumpPressed) {
		result.velocity.y = (std::max)(0.0f, request.jumpSpeed);
		result.grounded = false;
	}
	else if (result.grounded) {
		result.velocity.y = 0.0f;
	}
	else {
		result.velocity.y += request.gravity * dt;
	}
	if (request.maxFallSpeed > 0.0f) {
		result.velocity.y = (std::max)(result.velocity.y, -request.maxFallSpeed);
	}

	DirectX::XMFLOAT3 horizontalDelta = { result.velocity.x * dt, 0.0f, result.velocity.z * dt };
	if (Length(horizontalDelta) > minMoveDistance) {
		if (!tryStepMove(result.position, horizontalDelta)) {
			safeMove(result.position, horizontalDelta, wallFilter, false);
		}
	}

	if (result.grounded && !request.jumpPressed && !verticalVelocityOverride) {
		SupportInfo stepSupport = findSupport(result.position, stepHeight + 0.05f, groundSnapDistance + skinWidth, false);
		if (stepSupport.supported && stepSupport.groundY >= result.position.y - groundSnapDistance && stepSupport.groundY <= result.position.y + stepHeight + 0.05f) {
			if (stepSupport.groundY > result.position.y + 0.01f) {
				mLastCharacterSteppedUp = true;
			}
			result.position.y = stepSupport.groundY;
			result.velocity.y = 0.0f;
			result.grounded = true;
			result.groundNormal = stepSupport.normal;
			mLastCollisionValid = true;
			mLastCollisionRole = stepSupport.role;
		}
		else if (currentSupport.terrain) {
			// Leaving the physical patch without reaching another support must
			// restore falling on this step, not continue on the last height.
			result.grounded = false;
			result.velocity.y += request.gravity * dt;
			if (request.maxFallSpeed > 0.0f) {
				result.velocity.y = (std::max)(result.velocity.y, -request.maxFallSpeed);
			}
		}
	}

	DirectX::XMFLOAT3 verticalDelta = { 0.0f, result.velocity.y * dt, 0.0f };
	if (std::fabs(verticalDelta.y) > minMoveDistance) {
		const SupportInfo terrain = sampleTerrainSupport(result.position);
		const bool landsOnTerrain = terrain.supported && !request.jumpPressed && verticalDelta.y < 0.0f &&
			result.position.y >= terrain.groundY && result.position.y + verticalDelta.y <= terrain.groundY;
		if (landsOnTerrain) {
			// Limit the fall to the crossing, but keep the existing box sweep:
			// a bridge or higher ground collider still wins before the snow.
			verticalDelta.y = terrain.groundY - result.position.y;
		}
		result.grounded = false;
		safeMove(result.position, verticalDelta, solidFilter, true);
		if (landsOnTerrain && result.position.y - terrain.groundY <= minMoveDistance) {
			result.position.y = terrain.groundY;
			result.velocity.y = 0.0f;
			result.grounded = true;
			result.groundNormal = terrain.normal;
			++result.collisionCount;
			mLastCollisionValid = true;
			mLastCollisionRole = terrain.role;
		}
	}

	float bestGroundY = request.desc.groundY;
	if (result.velocity.y <= 0.0f && !request.jumpPressed) {
		SupportInfo snapSupport = findSupport(result.position, 0.06f, groundSnapDistance + skinWidth, false);
		if (snapSupport.supported && snapSupport.groundY <= result.position.y + 0.06f && result.position.y - snapSupport.groundY <= groundSnapDistance + skinWidth) {
			result.position.y = snapSupport.groundY;
			result.velocity.y = 0.0f;
			result.grounded = true;
			result.groundNormal = snapSupport.normal;
			bestGroundY = snapSupport.groundY;
			mLastCollisionValid = true;
			mLastCollisionRole = snapSupport.role;
		}
		else {
			bestGroundY = snapSupport.groundY;
		}
	}
	else {
		SupportInfo support = findSupport(result.position, 0.02f, groundSnapDistance + skinWidth, false);
		bestGroundY = support.groundY;
	}

	mLastCharacterGrounded = result.grounded;
	mLastFrameContacts = result.collisionCount;
	mLastCharacterY = result.position.y;
	mLastCharacterVelocityY = result.velocity.y;
	mLastCharacterGroundY = result.grounded ? result.position.y : bestGroundY;
	mLastCharacterStepHeight = stepHeight;
	++mCharacterMoves;
	mCharacterContacts += result.collisionCount;

	PhysicsBodyDesc characterBody = {};
	characterBody.ownerKey = request.desc.ownerKey;
	characterBody.shape = PhysicsShapeType::Capsule;
	characterBody.bodyType = PhysicsBodyType::Kinematic;
	characterBody.role = PhysicsColliderRole::Character;
	characterBody.center = { result.position.x, result.position.y + height * 0.5f, result.position.z };
	characterBody.radius = radius;
	characterBody.height = height;
	characterBody.debugName = request.desc.debugName;
	AddBody(characterBody);
	return result;
}

PhysicsRaycastHit KinematicFallbackPhysicsBackend::Raycast(const PhysicsRaycastRequest& request) const {
	++mRaycastQueries;
	PhysicsRaycastHit bestHit = {};
	const float maxDistance = (std::max)(0.0f, request.maxDistance);
	if (maxDistance <= 0.0f) {
		return bestHit;
	}
	const DirectX::XMFLOAT3 direction = GroundRayDirection(request.direction);
	const auto rayBox=BuildConservativeSweepBounds(request.origin,Add(request.origin,Scale(direction,maxDistance)),{});
	float bestDistance = (std::numeric_limits<float>::max)();
	const auto roles=BroadphaseQueryRoles(request.filter);
	const bool sample=(mRaycastQueries&1023u)==0 && roles==RoleMaskBit(PhysicsColliderRole::Ground) && OrderedQueryProfile::Enabled();
	FallbackSpatialQueryWork::OrderedBodyBlocks::Work work{};
	uint64_t order=0;
	size_t narrow=0;
	mBodyQueryBlocks.ForEach(rayBox,mBodies.size(),roles,[&](size_t index) {
		if (sample) OrderedQueryProfile::Append(order,index);
		const auto& body=mBodies[index];
		if (!ShouldIncludeBodyForQuery(body, request.filter)) {
			return;
		}
		const DirectX::XMFLOAT3 half = mSweepBodyBounds[index].halfExtents;
		if (sample) ++narrow;
		float distance = 0.0f;
		DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
		const bool didHit = mTerrainSubmitted && mTerrain.orientedStaticGround && UsesOrientedTop(body)
			? RaycastGroundBox(body, request.origin, direction, maxDistance, &distance, &normal)
			: RaycastAabb(request.origin, direction, body.center, half, maxDistance, &distance, &normal);
		if (!didHit) {
			return;
		}
		if (distance < bestDistance) {
			bestDistance = distance;
			bestHit.hit = true;
			bestHit.ownerKey = body.ownerKey;
			bestHit.shape = body.shape;
			bestHit.role = body.role;
			bestHit.distance = distance;
			bestHit.normal = normal;
			bestHit.position = {
				request.origin.x + direction.x * distance,
				request.origin.y + direction.y * distance,
				request.origin.z + direction.z * distance
			};
			bestHit.debugName = body.debugName;
		}
	},sample ? &work : nullptr);
	if (sample) {
		static OrderedQueryProfile profile;
		profile.Record("ground",mBodyQueryBlocks,rayBox,mBodies.size(),roles,work,order,narrow);
	}
	if (mTerrainSubmitted && ShouldIncludeTerrainForQuery(mTerrain, request.filter)) {
		PhysicsRaycastHit terrainHit = {};
		if (RaycastTerrain(mTerrain, request.origin, direction, maxDistance, terrainHit) &&
			terrainHit.distance < bestDistance) {
			bestDistance = terrainHit.distance;
			bestHit = terrainHit;
		}
	}
	if (bestHit.hit) {
		++mSceneQueryHits;
		++mLastFrameQueryHits;
	}
	return bestHit;
}

size_t KinematicFallbackPhysicsBackend::Overlap(const PhysicsOverlapRequest& request, PhysicsOverlapHit* outHits, size_t maxHits) const {
	++mOverlapQueries;
	if (!outHits || maxHits == 0) {
		return 0;
	}
	const DirectX::XMFLOAT3 queryHalf = QueryHalfExtentsApprox(request);
	size_t written = 0;
	for (const PhysicsBodyDesc& body : mBodies) {
		if (!ShouldIncludeBodyForQuery(body, request.filter)) {
			continue;
		}
		if (!AabbOverlaps(request.center, queryHalf, body.center, BodyHalfExtentsApprox(body))) {
			continue;
		}
		PhysicsOverlapHit& hit = outHits[written++];
		hit.ownerKey = body.ownerKey;
		hit.shape = body.shape;
		hit.role = body.role;
		hit.center = body.center;
		hit.debugName = body.debugName;
		if (written >= maxHits) {
			break;
		}
	}
	if (written > 0) {
		mSceneQueryHits += written;
		mLastFrameQueryHits += static_cast<uint32_t>((std::min<size_t>)(written, (std::numeric_limits<uint32_t>::max)()));
	}
	return written;
}

bool KinematicFallbackPhysicsBackend::ExportLegionResidentMotionBodies(
	std::vector<LegionResidentMotion::MotionBody>& out) const {
	using LegionResidentMotion::MotionBody;
	out.clear();
	constexpr std::size_t limit = 512;
	if (!mInitialized || mSweepBodyBounds.size() != mBodies.size()) return false;
	auto filter = PhysicsQueryFilter{};
	filter.roleMask = RoleMask({PhysicsColliderRole::Ground, PhysicsColliderRole::Wall,
		PhysicsColliderRole::Kinematic, PhysicsColliderRole::DynamicPlaceholder});
	filter.includeCharacters = filter.includeTriggers = false;
	const auto append = [&](const DirectX::XMFLOAT3& center, const DirectX::XMFLOAT3& half, uint32_t role, uint64_t owner) {
		if (out.size() >= limit || !std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z) ||
			!std::isfinite(half.x) || !std::isfinite(half.y) || !std::isfinite(half.z)) return false;
		out.push_back(MotionBody{{center.x, center.y, center.z}, role, {half.x, half.y, half.z},
			static_cast<uint32_t>(owner), static_cast<uint32_t>(owner >> 32), 0, 0, 0});
		return true;
	};
	for (size_t i = 0; i < mBodies.size(); ++i) {
		const auto& body = mBodies[i];
		if (!ShouldIncludeBodyForQuery(body, filter)) continue;
		const bool support = body.role == PhysicsColliderRole::Ground;
		if (support && mTerrainSubmitted && mTerrain.orientedStaticGround && UsesOrientedTop(body)) return false;
		if (!append(body.center, mSweepBodyBounds[i].halfExtents, support ? 0u : 1u, body.ownerKey)) return false;
	}
	if (mTerrainSubmitted && ShouldIncludeTerrainForQuery(mTerrain, filter)) {
		// Only admit an actually flat native heightfield; never substitute a
		// hard-coded floor for arbitrary terrain. Solids retain precedence.
		const size_t count = static_cast<size_t>(mTerrain.sampleCount) * mTerrain.sampleCount;
		const float height = mTerrain.heights[0];
		if (!std::isfinite(height) || mTerrain.orientedStaticGround ||
			!std::all_of(mTerrain.heights.begin(), mTerrain.heights.begin() + count, [height](float h){ return h == height; })) return false;
		const float extent = static_cast<float>(mTerrain.sampleCount - 1) * mTerrain.spacing * .5f;
		if (!append({mTerrain.origin.x + extent, mTerrain.origin.y + height, mTerrain.origin.z + extent},
			{extent, 0.0f, extent}, 2u, mTerrain.ownerKey)) return false;
		auto& terrainRow = out.back();
		std::memcpy(&terrainRow.pad0, &mTerrain.spacing, sizeof(float));
		// The ordinary ground motor still reads center, half.xz and spacing. The
		// airborne ray's stricter zero-grid proof needs the native origin/count
		// (reconstructing them from center+extent changes the footprint at edges).
		// Otherwise leave half.y zero: this terrain is not proven for airborne use.
		const auto positiveZero = [](float f) { return f == 0.0f && !std::signbit(f); };
		if (mTerrain.sampleCount <= 4096u && !mTerrain.supportsFallbackCharacters &&
			positiveZero(mTerrain.origin.y) && std::isfinite(mTerrain.spacing * 2.0f) &&
			std::all_of(mTerrain.heights.begin(), mTerrain.heights.begin() + count, positiveZero)) {
			terrainRow.half[1] = static_cast<float>(mTerrain.sampleCount);
			std::memcpy(&terrainRow.pad1, &mTerrain.origin.x, sizeof(float));
			std::memcpy(&terrainRow.pad2, &mTerrain.origin.z, sizeof(float));
		}
	}
	return !out.empty();
}

// AI_NAV_LEGION_SIEGE_WORLD. The only source of collision data is the same
// finalized publication used by Sweep/Raycast. Keep the dense native order in
// each cell (first-hit ties); this is a broadphase, never a floor rasterizer.
// Packing counterpart: Res/legion_device_siege_world.hlsli.
bool KinematicFallbackPhysicsBackend::ExportLegionSiegeSnapshot(
	std::vector<LegionResidentMotion::MotionBody>& packed,uint32_t* firstChanged,uint32_t* changedRows) const {
	using Row = LegionResidentMotion::MotionBody;
	constexpr auto limit = LegionResidentMotion::MaxSiegeWorldRows;
	constexpr float width = 8.f, apron = 1.f;
	const auto finite = [](const DirectX::XMFLOAT3& v) {
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	};
	if (firstChanged) *firstChanged=0;
	if (changedRows) *changedRows=0;
	const auto reject = [&](const char* reason) {
		std::printf("[LegionSiegeWorld] rejected=%s bodies=%zu rows=%zu terrain=%u revision=%u\n",
			reason, mBodies.size(), packed.size(), mTerrain.sampleCount, mProjectileWorldRevision);
		packed.clear();
		return false;
	};
	if (!mInitialized || !mProjectileWorldPublished || !mProjectileWorldRevision || mSweepBodyBounds.size()!=mBodies.size())
		return reject("publication");
	const auto filter = ProjectileWorldPublicationFilter(); // no characters or triggers, includes kinematic works
	const auto& field = mTerrain;
	if (!mTerrainSubmitted || !ShouldIncludeTerrainForQuery(field, filter) || !field.ownerKey ||
		!field.supportsFallbackCharacters || !field.orientedStaticGround || !finite(field.origin) ||
		!std::isfinite(field.spacing) || field.sampleCount>4096u) return reject("terrain");
	const size_t samples = size_t(field.sampleCount)*field.sampleCount;
	const auto heightRows = static_cast<uint32_t>((samples+11u)/12u);
	const float span = (field.sampleCount-1u)*field.spacing;
	if (heightRows>=limit || !std::isfinite(span) || span>width*255.f) return reject("terrain_capacity");
	const auto side = static_cast<uint32_t>(std::ceil(span/width));
	const uint32_t heightStart=2u, firstCell=heightStart+heightRows, firstBody=firstCell+side*side;
	if (firstBody>=limit) return reject("grid_capacity");
	const Row header{{field.origin.x,field.origin.y,field.origin.z},0x53494745u,
		{field.spacing,width,float(side)},static_cast<uint32_t>(field.ownerKey),static_cast<uint32_t>(field.ownerKey>>32),
		field.sampleCount,firstCell,heightStart};
	const auto version=field.sampleRevision;
	const bool sameField=firstChanged && changedRows && version && packed.size()>firstBody &&
		packed.size()<=limit && !std::memcmp(&packed[0],&header,sizeof(header)) &&
		packed[1].ownerLo==static_cast<uint32_t>(version) && packed[1].ownerHi==static_cast<uint32_t>(version>>32);
	const auto cell = [side,width](float meters) {
		return static_cast<uint32_t>(std::clamp(meters/width, 0.f, float(side-1u)));
	};
	const auto visit = [side,firstCell](uint32_t lo,uint32_t hi,auto&& add) {
		for (auto z=lo>>16; z<=(hi>>16); ++z)
			for (auto x=lo&65535u; x<=(hi&65535u); ++x) add(firstCell+z*side+x);
	};
	// Keep the revisioned terrain before the entire mutable section. Even a
	// removed gate or a new breach cannot move its data on the device.
	if (!sameField) {
		if (!std::all_of(field.heights.begin(),field.heights.begin()+samples,[](float h){return std::isfinite(h);}))
			return reject("invalid_height");
		packed.clear();
		packed.resize(firstBody);
		packed[0]=header;
		packed[1].ownerLo=static_cast<uint32_t>(version);
		packed[1].ownerHi=static_cast<uint32_t>(version>>32);
		std::memcpy(packed.data()+heightStart,field.heights.data(),samples*sizeof(float));
	}
	const auto oldEnd=packed[firstCell].pad1;
	bool indexed=sameField && oldEnd>firstBody && oldEnd<=packed.size() && packed[firstCell].pad2==packed.size();
	uint32_t bodyEnd=firstBody, firstDirty=limit, lastDirty=0;
	for (size_t i=0; i<mBodies.size(); ++i) {
		const auto& b=mBodies[i];
		if (!ShouldIncludeBodyForQuery(b,filter)) continue;
		const auto& bound=mSweepBodyBounds[i].halfExtents;
		const bool rotated=UsesOrientedTop(b);
		const auto& h=rotated ? b.halfExtents : bound;
		if (!finite(b.center) || !finite(bound) || !finite(h) || h.x<0 || h.y<0 || h.z<0)
			return reject("body");
		const auto row=bodyEnd;
		bodyEnd+=1u+unsigned(rotated);
		if (bodyEnd>limit) return reject("body_capacity");
		Row shape{{b.center.x,b.center.y,b.center.z},b.role==PhysicsColliderRole::Ground ? 0u : 1u,
			{h.x,h.y,h.z},static_cast<uint32_t>(b.ownerKey),static_cast<uint32_t>(b.ownerKey>>32),rotated ? row+1u : 0u,0,0};
		Row rotation{};
		if (rotated) {
			const auto q=NormalizeQuaternionOrIdentity(b.rotation);
			rotation=Row{{q.x,q.y,q.z},3u,{q.w,0.f,0.f},0,0,0,0,0};
		}
		// Compare against the just-published native shape, not its owner
		// alone. The same moving work keeps its identity across many steps.
		if (indexed && bodyEnd<=oldEnd && shape.role==packed[row].role && shape.pad0==packed[row].pad0) {
			shape.pad1=packed[row].pad1;
			shape.pad2=packed[row].pad2;
			if (!std::memcmp(&packed[row],&shape,sizeof(shape)) &&
				(!rotated || !std::memcmp(&packed[row+1u],&rotation,sizeof(rotation)))) continue;
		} else indexed=false;
		// The apron contains short sweeps without visiting neighbouring cells.
		// Pad the broadphase only, including cancellation at large world X.
		const float pad=apron+32.f*std::numeric_limits<float>::epsilon()*
			(std::fabs(b.center.x)+std::fabs(b.center.z)+std::fabs(field.origin.x)+std::fabs(field.origin.z)+bound.x+bound.z+1.f);
		const float x=b.center.x-field.origin.x, z=b.center.z-field.origin.z;
		if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(pad)) return reject("bounds");
		const uint32_t lo=cell(x-bound.x-pad) | (cell(z-bound.z-pad)<<16);
		const uint32_t hi=cell(x+bound.x+pad) | (cell(z+bound.z+pad)<<16);
		if (shape.pad1!=lo || shape.pad2!=hi) indexed=false;
		shape.pad1=lo;
		shape.pad2=hi;
		if (bodyEnd>packed.size()) packed.resize(bodyEnd);
		packed[row]=shape;
		if (rotated) packed[row+1u]=rotation;
		firstDirty=(std::min)(firstDirty,row);
		lastDirty=bodyEnd;
	}
	if (bodyEnd==firstBody) return reject("empty_structure");
	if (indexed && bodyEnd==oldEnd) {
		if (lastDirty) {
			*firstChanged=firstDirty;
			*changedRows=lastDirty-firstDirty;
		}
		return true;
	}
	// Prefix-sum native-order support and blocker lists separately. A wall
	// ray needs both; the hot foot rays can skip every non-support.
	std::fill(packed.begin()+firstCell,packed.begin()+firstBody,Row{});
	packed.resize(bodyEnd);
	uint32_t references=0;
	for (uint32_t row=firstBody; row<bodyEnd; ++row) {
		const auto& b=packed[row];
		if (b.role>1u) continue;
		visit(b.pad1,b.pad2,[&](uint32_t at){
			++packed[at].ownerHi;
			if (!b.role) ++packed[at].pad0;
			++references;
		});
		if (references>limit*4u) return reject("reference_capacity");
	}
	const auto total=bodyEnd+(references+3u)/4u;
	if (total>limit) return reject("world_capacity");
	// Reserve counts <=512 exclusively for the unmodified field ABI.
	packed.resize((std::max)(513u,total));
	packed[firstCell].pad1=bodyEnd;
	packed[firstCell].pad2=static_cast<uint32_t>(packed.size());
	uint32_t cursor=bodyEnd*4u;
	for (uint32_t i=firstCell;i<firstBody;++i) {
		auto& bucket=packed[i];
		bucket.ownerLo=cursor;
		cursor+=bucket.ownerHi;
		bucket.ownerHi=bucket.ownerLo+bucket.pad0;
		bucket.pad0=bucket.ownerLo;
	}
	for (uint32_t row=firstBody; row<bodyEnd; ++row) {
		const auto& b=packed[row];
		if (b.role>1u) continue;
		visit(b.pad1,b.pad2,[&](uint32_t at) {
			const auto n=b.role ? packed[at].ownerHi++ : packed[at].pad0++;
			auto& target=packed[n/4u];
			switch (n&3u) {
			case 0: target.ownerHi=row; break;
			case 1: target.pad0=row; break;
			case 2: target.pad1=row; break;
			default: target.pad2=row; break;
			}
		});
	}
	if (firstChanged && changedRows) {
		*firstChanged=sameField ? firstCell : 0u;
		*changedRows=static_cast<uint32_t>(packed.size())-*firstChanged;
	}
	return true;
}

bool KinematicFallbackPhysicsBackend::ExportLegionResidentProjectileWorld(
	std::vector<LegionResidentProjectileWorldAbi::Body>& bodies,
	LegionResidentProjectileWorldAbi::Terrain& terrain, LegionResidentProjectileWorldAbi::Catalog& catalog) const {
	using namespace LegionResidentProjectileWorldAbi;
	static_assert(static_cast<unsigned>(PhysicsBackendKind::KinematicFallback) == KinematicFallback);
	static_assert(static_cast<unsigned>(PhysicsShapeType::Box) == 0 && static_cast<unsigned>(PhysicsShapeType::HeightField) == 3);
	static_assert(static_cast<unsigned>(PhysicsBodyType::Static) == 0 && static_cast<unsigned>(PhysicsCollisionLayer::WorldStatic) == 0 &&
		static_cast<unsigned>(PhysicsCollisionLayer::WorldDynamic) == 1 && static_cast<unsigned>(PhysicsCollisionLayer::Count) == 8);
	static_assert(static_cast<unsigned>(PhysicsColliderRole::Ground) == 0 && static_cast<unsigned>(PhysicsColliderRole::Wall) == 1 &&
		static_cast<unsigned>(PhysicsColliderRole::Kinematic) == 4 && static_cast<unsigned>(PhysicsColliderRole::DynamicPlaceholder) == 5);
	bodies.clear();
	terrain = {};
	catalog = {};
	const auto refuse = [&](uint32_t code, const char* reason) {
		// Report each distinct unsupported class once, not per arrow/frame.
		static uint32_t reported = 0u;
		if (!(reported & code)) {
			reported |= code;
			std::printf("[LegionProjectileWorldSnapshotRejected] reason=%s bodies=%zu terrain=%u revision=%u\n",
				reason, mBodies.size(), static_cast<unsigned>(mTerrainSubmitted), mProjectileWorldRevision);
		}
		bodies.clear();
		return false;
	};
	if (!mInitialized || !mProjectileWorldPublished || !mProjectileWorldRevision || mSweepBodyBounds.size() != mBodies.size())
		return refuse(1u, "no_finalized_query_domain");
	const auto finite = [](const DirectX::XMFLOAT3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
	const auto positiveZero = [](float value) { return value == 0.f && !std::signbit(value); };

	// The visible arena's actual submitted zero-grid (not a floor guessed from
	// rendering) has its own ray contract. Keep absent terrain distinct.
	if (mTerrainSubmitted) {
		const auto& native = mTerrain;
		if (!IsValidTerrainDesc(native) || native.sampleCount > 4096 || !finite(native.origin) || !positiveZero(native.origin.y) ||
			native.supportsFallbackCharacters || native.orientedStaticGround || !std::isfinite(native.spacing) ||
			!std::isfinite(native.spacing * 2.f) || native.collisionLayer != PhysicsCollisionLayer::WorldStatic)
			return refuse(2u, "unsupported_terrain");
		const size_t count = size_t(native.sampleCount) * native.sampleCount;
		if (!std::all_of(native.heights.begin(), native.heights.begin() + count, positiveZero))
			return refuse(4u, "nonzero_terrain_samples");
	}

	const auto shaftFilter = ProjectileWorldPublicationFilter();
	// Compact only rows that neither native ray could ever read. Preserve
	// relative insertion order, including equal-distance ties; all geometry
	// and raw role/type/shape tags still come from the actual cached ray data.
	bodies.reserve((std::min)(mBodies.size(), size_t(MaxDenseBodies)));
	for (size_t i = 0; i < mBodies.size(); ++i) {
		const auto& body = mBodies[i];
		if (!ShouldIncludeBodyForQuery(body, shaftFilter)) continue;
		const auto& half = mSweepBodyBounds[i].halfExtents;
		// KinematicFallback::Raycast uses this very AABB for Box, Sphere
		// and Capsule when oriented terrain tops are not enabled. The raw
		// shape still belongs in the hit receipt; it does not select math.
		if (static_cast<unsigned>(body.collisionLayer) >= static_cast<unsigned>(PhysicsCollisionLayer::Count) ||
			static_cast<unsigned>(body.bodyType) > static_cast<unsigned>(PhysicsBodyType::Dynamic) ||
			static_cast<unsigned>(body.shape) > static_cast<unsigned>(PhysicsShapeType::Capsule) ||
			!finite(body.center) || !finite(half) || half.x <= 0.f || half.y <= 0.f || half.z <= 0.f ||
			!finite(Sub(body.center, half)) || !finite(Add(body.center, half)))
			return refuse(8u, "unsupported_native_bound");
		if (bodies.size() == MaxDenseBodies) return refuse(16u, "projectile_domain_capacity");
		bodies.push_back({{body.center.x, body.center.y, body.center.z}, static_cast<uint32_t>(body.role),
			{half.x, half.y, half.z}, static_cast<uint32_t>(body.collisionLayer),
			static_cast<uint32_t>(body.ownerKey), static_cast<uint32_t>(body.ownerKey >> 32),
			static_cast<uint32_t>(body.bodyType), static_cast<uint32_t>(body.shape),
			static_cast<uint32_t>(bodies.size()), 0u, mProjectileWorldRevision, 0u});
	}
	if (mTerrainSubmitted) {
		const auto& native = mTerrain;
		terrain = {{native.origin.x, native.origin.y, native.origin.z}, native.sampleCount, native.spacing,
			static_cast<uint32_t>(native.ownerKey), static_cast<uint32_t>(native.ownerKey >> 32),
			static_cast<uint32_t>(native.collisionLayer), 0.0f, mProjectileWorldRevision, 0u, 0u};
	}
	catalog.revision = mProjectileWorldRevision;
	catalog.bodyCount = static_cast<uint32_t>(bodies.size());
	catalog.terrainMode = mTerrainSubmitted ? TerrainFlatZero : TerrainAbsent;
	catalog.backend = KinematicFallback;
	catalog.complete = 1u;
	// The consumer stamps current step, phase, visit and epoch before dispatch.
	return true;
}

PhysicsSweepHit KinematicFallbackPhysicsBackend::Sweep(const PhysicsSweepRequest& request) const {
	++mSweepQueries;
	PhysicsSweepHit bestHit = {};
	const DirectX::XMFLOAT3 queryHalf = QueryHalfExtentsApprox(request);
	DirectX::XMFLOAT3 delta = Sub(request.target, request.origin);
	float maxDistance = request.maxDistance;
	if (maxDistance <= 0.0f) {
		maxDistance = Length(delta);
	}
	DirectX::XMFLOAT3 direction = {};
	if (maxDistance > 1e-6f) {
		if (Length(request.direction) > 1e-6f) {
			direction = NormalizeOrDefault(request.direction, { 0.0f, 0.0f, 1.0f });
		}
		else {
			direction = Scale(delta, 1.0f / maxDistance);
		}
	}
	const DirectX::XMFLOAT3 sweepEnd = maxDistance > 1e-6f ? Add(request.origin, Scale(direction, maxDistance)) : request.origin;
	const ConservativeSweepBounds sweepBounds = BuildConservativeSweepBounds(request.origin, sweepEnd, queryHalf);

	mLastSweep.valid = true;
	mLastSweep.start = request.origin;
	mLastSweep.end = sweepEnd;
	mLastSweep.radius = request.radius;
	mLastSweep.height = request.height;
	mLastSweep.hit = {};
	mLastSweepSkinWidth = (std::max)(0.0f, request.skinWidth);

	FallbackSpatialQueryWork::SweepFirstContact first;
	std::size_t bestBody=mBodies.size();
	DirectX::XMFLOAT3 bestNormal{};
	const auto roles=BroadphaseQueryRoles(request.filter);
	const auto blockers=RoleMask({PhysicsColliderRole::Wall,PhysicsColliderRole::Kinematic,PhysicsColliderRole::DynamicPlaceholder});
	const bool sample=(mSweepQueries&1023u)==0 && roles==blockers && OrderedQueryProfile::Enabled();
	FallbackSpatialQueryWork::OrderedBodyBlocks::Work work{};
	uint64_t order=0;
	size_t narrow=0;
	mBodyQueryBlocks.ForEach(sweepBounds,mBodies.size(),roles,[&](size_t bodyIndex) {
		if (sample) OrderedQueryProfile::Append(order,bodyIndex);
		const PhysicsBodyDesc& body = mBodies[bodyIndex];
		if (!ShouldIncludeBodyForQuery(body, request.filter)) {
			return;
		}
		const SweepBodyBounds& cachedBounds = mSweepBodyBounds[bodyIndex];
		const DirectX::XMFLOAT3 bodyHalf = cachedBounds.halfExtents;
		if (!cachedBounds.broad.MayTouch(sweepBounds,{body.center.x,body.center.y,body.center.z},
			{bodyHalf.x,bodyHalf.y,bodyHalf.z})) {
			return;
		}
		DirectX::XMFLOAT3 normal = {};
		if (sample) ++narrow;
		float depth = 0.0f;
		if (AabbPenetration(request.origin, queryHalf, body.center, bodyHalf, &normal, &depth) && first.TryInitial(depth)) {
			bestBody=bodyIndex;
			bestNormal=normal;
			return;
		}
		if (first.HasInitial() || !(maxDistance>1e-6f)) return;
		const DirectX::XMFLOAT3 expandedHalf=Add(bodyHalf,queryHalf);
		float distance=0.0f;
		normal={0.0f,1.0f,0.0f};
		if (!RaycastAabb(request.origin,direction,body.center,expandedHalf,maxDistance,&distance,&normal)) return;
		if (distance <= 1e-5f) {
			// A zero-depth boundary touch must not trap an actor moving away
			// or along the face. Reject this candidate, not the whole sweep:
			// another wall may still block the remaining segment. At a corner,
			// leaving any touched slab means this convex box is not entered.
			if ((request.origin.x <= body.center.x - expandedHalf.x && direction.x <= 0.0f) ||
				(request.origin.x >= body.center.x + expandedHalf.x && direction.x >= 0.0f) ||
				(request.origin.y <= body.center.y - expandedHalf.y && direction.y <= 0.0f) ||
				(request.origin.y >= body.center.y + expandedHalf.y && direction.y >= 0.0f) ||
				(request.origin.z <= body.center.z - expandedHalf.z && direction.z <= 0.0f) ||
				(request.origin.z >= body.center.z + expandedHalf.z && direction.z >= 0.0f)) {
				return;
			}
			normal=NearestAabbSurfaceNormal(request.origin,body.center,expandedHalf);
		}
		if (first.TryTravel(distance)) { bestBody=bodyIndex; bestNormal=normal; }
	},sample ? &work : nullptr);
	if (sample) {
		static OrderedQueryProfile profile;
		profile.Record("blockers",mBodyQueryBlocks,sweepBounds,mBodies.size(),roles,work,order,narrow);
	}

	if (bestBody<mBodies.size()) {
		const auto& body=mBodies[bestBody];
		bestHit.hit=true;
		bestHit.startPenetrating=first.HasInitial();
		bestHit.ownerKey=body.ownerKey;
		bestHit.shape=body.shape;
		bestHit.role=body.role;
		bestHit.normal=bestNormal;
		bestHit.debugName=body.debugName;
		if (first.HasInitial()) {
			bestHit.position=request.origin;
			bestHit.penetrationDepth=first.InitialDepth();
		} else {
			bestHit.distance=first.TravelDistance();
			bestHit.fraction=bestHit.distance/maxDistance;
			bestHit.position=Add(request.origin,Scale(direction,bestHit.distance));
		}
		++mSweepHits;
		++mSceneQueryHits;
		++mLastFrameQueryHits;
		mLastSweep.hit = bestHit;
		if (bestHit.role != PhysicsColliderRole::Ground) {
			mLastBlockingSweep = mLastSweep;
		}
	}
	return bestHit;
}

void KinematicFallbackPhysicsBackend::BuildDebugDraw(DebugDrawSystem& debugDraw, const DebugDrawSettings& settings) const {
	if (!settings.enabled || !settings.IsCategoryEnabled(DebugDrawCategory::Physics)) {
		return;
	}
	const DebugDrawDepthMode depthMode = settings.depthTest ? DebugDrawDepthMode::DepthTest : DebugDrawDepthMode::XRay;
	const DebugDrawDepthMode helperDepthMode = settings.xray ? DebugDrawDepthMode::XRay : depthMode;
	for (const PhysicsBodyDesc& body : mBodies) {
		const DirectX::XMFLOAT4 color = RoleColor(body.role, mLastCharacterGrounded);
		const uint32_t owner = static_cast<uint32_t>(body.ownerKey & 0xffffffffu);
		const DebugDrawDepthMode mode = body.role == PhysicsColliderRole::Trigger || body.role == PhysicsColliderRole::Character
			? helperDepthMode
			: depthMode;
		switch (body.shape) {
		case PhysicsShapeType::Sphere:
			debugDraw.DrawSphere(body.center, body.radius, color, DebugDrawCategory::Physics, mode, owner, 0.0f, 48);
			break;
		case PhysicsShapeType::Capsule:
			debugDraw.DrawCapsule(body.center, body.radius, body.height, color, DebugDrawCategory::Physics, mode, owner, 0.0f, 32);
			break;
		case PhysicsShapeType::Box:
		default:
			debugDraw.DrawOrientedBox(body.center, body.halfExtents, body.rotation, color, DebugDrawCategory::Physics, mode, owner);
			break;
		}
	}
	if (mTerrainSubmitted && IsValidTerrainDesc(mTerrain)) {
		const DirectX::XMFLOAT4 terrainColor = { 0.22f, 1.0f, 0.42f, 0.70f };
		const uint32_t owner = static_cast<uint32_t>(mTerrain.ownerKey & 0xffffffffu);
		const uint32_t stride = (std::max)(uint32_t(1), mTerrain.sampleCount / 48u);
		auto pointAt = [&](uint32_t x, uint32_t z) {
			const uint32_t sx = (std::min)(x, mTerrain.sampleCount - 1);
			const uint32_t sz = (std::min)(z, mTerrain.sampleCount - 1);
			return DirectX::XMFLOAT3{
				mTerrain.origin.x + static_cast<float>(sx) * mTerrain.spacing,
				mTerrain.origin.y + mTerrain.heights[static_cast<size_t>(sz) * mTerrain.sampleCount + sx],
				mTerrain.origin.z + static_cast<float>(sz) * mTerrain.spacing
			};
		};
		for (uint32_t z = 0; z < mTerrain.sampleCount; z += stride) {
			for (uint32_t x = 0; x + stride < mTerrain.sampleCount; x += stride) {
				debugDraw.DrawLine(pointAt(x, z), pointAt(x + stride, z), terrainColor, DebugDrawCategory::Physics, depthMode, owner);
			}
		}
		for (uint32_t x = 0; x < mTerrain.sampleCount; x += stride) {
			for (uint32_t z = 0; z + stride < mTerrain.sampleCount; z += stride) {
				debugDraw.DrawLine(pointAt(x, z), pointAt(x, z + stride), terrainColor, DebugDrawCategory::Physics, depthMode, owner);
			}
		}
	}
	if (mLastSweep.valid) {
		const DirectX::XMFLOAT4 pathColor = mLastSweep.hit.hit
			? DirectX::XMFLOAT4{ 1.0f, 0.92f, 0.18f, 0.96f }
			: DirectX::XMFLOAT4{ 0.52f, 0.72f, 1.0f, 0.80f };
		debugDraw.DrawLine(mLastSweep.start,
			mLastSweep.end,
			pathColor,
			DebugDrawCategory::Physics,
			helperDepthMode,
			0);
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
			const DirectX::XMFLOAT3 normalEnd = Add(mLastSweep.hit.position, Scale(mLastSweep.hit.normal, 0.65f));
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
}

PhysicsWorldStats KinematicFallbackPhysicsBackend::GetStats() const {
	PhysicsWorldStats stats = {};
	stats.characters = mCharacters.size();
	stats.bodies = mBodies.size();
	stats.simulationSteps = mSimulationSteps;
	stats.characterMoves = mCharacterMoves;
	stats.characterContacts = mCharacterContacts;
	stats.raycastQueries = mRaycastQueries;
	stats.overlapQueries = mOverlapQueries;
	stats.sweepQueries = mSweepQueries;
	stats.sweepHits = mSweepHits;
	stats.penetrationResolves = mPenetrationResolves;
	stats.sceneQueryHits = mSceneQueryHits;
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
	stats.lastFrameContacts = mLastFrameContacts;
	stats.lastFrameQueryHits = mLastFrameQueryHits;
	const PhysicsSweepDebugState& reportedSweep = mLastBlockingSweep.valid
		? mLastBlockingSweep
		: mLastSweep;
	stats.lastSweepStartPenetrating = reportedSweep.hit.startPenetrating;
	stats.lastSweepDistance = reportedSweep.hit.distance;
	stats.lastSweepSkinWidth = mLastSweepSkinWidth;
	stats.lastSweepNormal = reportedSweep.hit.normal;
	stats.lastSweepPosition = reportedSweep.hit.position;
	stats.lastSweepOwnerKey = reportedSweep.hit.ownerKey;
	stats.lastSweepRole = reportedSweep.hit.hit ? RoleName(reportedSweep.hit.role) : "None";
	stats.lastSweepDebugName = reportedSweep.hit.hit && reportedSweep.hit.debugName
		? reportedSweep.hit.debugName
		: "None";
	stats.lastCharacterY = mLastCharacterY;
	stats.lastCharacterVelocityY = mLastCharacterVelocityY;
	stats.lastCharacterGroundY = mLastCharacterGroundY;
	stats.lastCharacterStepHeight = mLastCharacterStepHeight;
	stats.lastCharacterGrounded = mLastCharacterGrounded;
	stats.lastCharacterSteppedUp = mLastCharacterSteppedUp;
	stats.lastCollisionRole = mLastCollisionValid ? RoleName(mLastCollisionRole) : "None";
	stats.backendName = mInitialized ? "KinematicFallback" : "None";
	stats.backendStatus = mInitialized ? "Ready" : "NotInitialized";
	stats.backendKind = mInitialized ? PhysicsBackendKind::KinematicFallback : PhysicsBackendKind::None;
	stats.realBackend = false;
	stats.fallbackActive = true;
	stats.terrainSubmitted = mTerrainSubmitted;
	stats.terrainBodies = mTerrainSubmitted ? 1 : 0;
	stats.terrainSampleCount = mTerrainSubmitted ? mTerrain.sampleCount : 0;
	stats.terrainSpacing = mTerrainSubmitted ? mTerrain.spacing : 0.0f;
	for (const PhysicsBodyDesc& body : mBodies) {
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
		case PhysicsColliderRole::Ground:
			++stats.groundBodies;
			break;
		case PhysicsColliderRole::Wall:
			++stats.wallBodies;
			break;
		case PhysicsColliderRole::Trigger:
			++stats.triggerBodies;
			break;
		case PhysicsColliderRole::Character:
			++stats.characterCapsules;
			break;
		case PhysicsColliderRole::Kinematic:
			++stats.kinematicBodies;
			break;
		case PhysicsColliderRole::DynamicPlaceholder:
			++stats.dynamicPlaceholderBodies;
			if (body.bodyType == PhysicsBodyType::Dynamic) {
				++stats.dynamicSleepingBodies;
			}
			break;
		default:
			break;
		}
	}
	return stats;
}
