#pragma once

#include <DirectXMath.h>

// AI_NAV_WORLD_UNIT_STANDARD
// Authoritative physical-space contract for gameplay, rendering and physics.
// DirectXMath defines transform conventions, but it does not define a length unit;
// ISEKAI therefore owns that decision explicitly here.
namespace IsekaiWorldUnits {
	constexpr float WorldUnitsPerMeter = 1.0f;
	constexpr float SceneAnchorGridSpacingMeters = 3.0f;

	// Character and navigation references. These are shared calibration targets, not
	// automatic scale multipliers. Stylized silhouettes may vary while preserving their
	// physical footprint and interaction reach in meters.
	constexpr float ReferenceAdultHeightMeters = 1.80f;
	constexpr float GameplayHumanoidHeightMeters = 2.00f;
	constexpr float GameplayHumanoidCapsuleRadiusMeters = 0.34f;
	constexpr float GameplayHumanoidCapsuleHeightMeters = 1.80f;
	constexpr float MinimumDoorClearWidthMeters = 0.95f;
	constexpr float MinimumDoorClearHeightMeters = 2.10f;
	constexpr float MinimumInteriorClearHeightMeters = 2.70f;
	constexpr float CounterSurfaceHeightMeters = 0.90f;
	constexpr float TableSurfaceHeightMeters = 0.75f;
	constexpr float ChairSeatHeightMeters = 0.46f;
	constexpr float RailingHeightMeters = 1.00f;
	constexpr float MinimumWalkwayWidthMeters = 1.80f;
	constexpr float MinimumVillageStreetWidthMeters = 4.50f;

	// Jolt's documented stability bands when using SI units. They are audit guidance;
	// exceptional world geometry must be partitioned rather than silently rescaled.
	constexpr float RecommendedDynamicMinDimensionMeters = 0.10f;
	constexpr float RecommendedDynamicMaxDimensionMeters = 10.0f;
	constexpr float RecommendedStaticMaxDimensionMeters = 2000.0f;

	constexpr float Meters(float value) {
		return value * WorldUnitsPerMeter;
	}

	constexpr float SceneGridToMeters(float gridUnits) {
		return Meters(gridUnits * SceneAnchorGridSpacingMeters);
	}

	constexpr float MetersToSceneGrid(float meters) {
		return meters / SceneAnchorGridSpacingMeters;
	}

	inline DirectX::XMFLOAT3 DimensionsMeters(float x, float y, float z) {
		return { Meters(x), Meters(y), Meters(z) };
	}

	inline DirectX::XMFLOAT3 OffsetMeters(
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT3& localMeters) {
		return {
			origin.x + Meters(localMeters.x),
			origin.y + Meters(localMeters.y),
			origin.z + Meters(localMeters.z)
		};
	}

	static_assert(WorldUnitsPerMeter == 1.0f, "ISEKAI gameplay/physics/render space must remain meter based.");
	static_assert(GameplayHumanoidCapsuleHeightMeters >= ReferenceAdultHeightMeters,
		"The gameplay capsule must contain the reference adult silhouette.");
	static_assert(MinimumDoorClearHeightMeters > GameplayHumanoidHeightMeters,
		"Standard doors must clear the gameplay humanoid reference.");
}
