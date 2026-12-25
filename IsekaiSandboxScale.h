#pragma once

#include "IsekaiWorldUnits.h"
#include "IsekaiRegionalSettlement.h"
#include "IsekaiNorthRoadWatchLocation.h"

#include <DirectXMath.h>

	namespace IsekaiSandboxScale {
	// Macro layout grid only. Asset offsets, primitive dimensions and physics shapes
	// are always authored in meters through IsekaiWorldUnits.
	constexpr float SceneAnchorGridSpacingMeters = IsekaiWorldUnits::SceneAnchorGridSpacingMeters;
	constexpr float OverworldTileSize = 1.6f;

	// Keep local action maps outside the expanded 10.75x strategic overworld.
	constexpr float GreenfallOriginX = 420.0f;
	constexpr float GreenfallOriginZ = 0.0f;
	constexpr float WildForestOriginX = 680.0f;
	constexpr float WildForestOriginZ = 3.35f;
	constexpr float OldRuinsOriginX = -420.0f;
	constexpr float OldRuinsOriginZ = 6.5f;
	constexpr float EncounterTestOriginX = 1040.0f;
	constexpr float EncounterTestOriginZ = 0.0f;
	// EncounterTestMinX partitions unrelated visits. A deployed warfront owns
	// the entire authored collision floor, including the western two squads.
	constexpr float EncounterFloorWidthGrid = 152.f;
	constexpr float EncounterFloorDepthGrid = 212.f;
	constexpr float WarfrontWest = EncounterTestOriginX -
		IsekaiWorldUnits::SceneGridToMeters(EncounterFloorWidthGrid * .5f);
	static_assert(WarfrontWest > 800.f, "The warfront must stay outside Wild Forest");
	// A quiet inspection annex inside the EncounterTestMap partition. Keeping it
	// in the real gameplay world makes previews exercise the same ECS, animation,
	// material and renderer path as shipped characters instead of a fake editor-only path.
	constexpr float ModelGalleryOriginX = 1210.0f;
	constexpr float ModelGalleryOriginZ = -235.0f;
	// Bloom showcase is an isolated local scene beyond the encounter annex. It
	// owns a bounded black-sky presentation space and never overlaps the arena
	// partition, so static-world filtering and UI layer selection agree.
	constexpr float BloomShowcaseOriginX = 1660.0f;
	constexpr float BloomShowcaseOriginZ = 0.0f;
	constexpr float SnowfallOriginX = 1980.0f;
	constexpr float SnowfallOriginZ = 0.0f;
	constexpr float SnowfallSafetyBedTopY = -0.33f;
	constexpr float SnowfallTownHalfWidthMeters = 22.0f;
	constexpr float SnowfallTownHalfDepthMeters = 22.0f;
	constexpr DirectX::XMFLOAT2 SnowfallOverworldAuthoredPosition{ -18.0f, 17.0f };

	constexpr float GreenfallMinX = 280.0f;
	constexpr float WildForestMinX = 560.0f;
	constexpr float OldRuinsMaxX = -280.0f;
	constexpr float EncounterTestMinX = 900.0f;
	constexpr float BloomShowcaseMinX = 1600.0f;
	constexpr float BloomShowcaseMaxX = 1820.0f;
	constexpr float SnowfallMinX = 1900.0f;
	constexpr float SnowfallMaxX = 2070.0f;

	constexpr bool IsSnowfallLocalX(float x) {
		return x >= SnowfallMinX && x <= SnowfallMaxX;
	}
	// Callers that know the strategic mode must pass it: distant overworld
	// regions intentionally overlap old local partitions in X alone.
	inline constexpr const char* LayerAt(float x, float z, bool strategic) {
		if (strategic) return "OverworldMap";
		if (IsekaiNorthRoadWatch::Contains(x, z)) return IsekaiNorthRoadWatch::Layer;
		if (const auto* regional = IsekaiRegionalSettlement::At(x, z)) return regional->layer;
		if (IsSnowfallLocalX(x)) return "SnowfallLocalScene";
		if (x >= BloomShowcaseMinX && x <= BloomShowcaseMaxX) return "BloomShowcaseLocalScene";
		if (x >= EncounterTestMinX) return "EncounterTestMap";
		if (x <= OldRuinsMaxX) return "OldRuinsLocalScene";
		if (x >= WildForestMinX) return "WildForestLocalScene";
		return x > GreenfallMinX ? "GreenfallLocalScene" : "OverworldMap";
	}
	static_assert(std::string_view(LayerAt(SnowfallOriginX, SnowfallOriginZ, false)) == "SnowfallLocalScene");
	static_assert(std::string_view(LayerAt(IsekaiNorthRoadWatch::OriginX, 0.0f, false)) == IsekaiNorthRoadWatch::Layer &&
		std::string_view(LayerAt(IsekaiNorthRoadWatch::OriginX, 0.0f, true)) == "OverworldMap");
	static_assert(std::string_view(LayerAt(EncounterTestOriginX, EncounterTestOriginZ, false)) == "EncounterTestMap");
	static_assert(std::string_view(LayerAt(GreenfallOriginX, GreenfallOriginZ, false)) == "GreenfallLocalScene");
	static_assert(std::string_view(LayerAt(2408.0f, -1419.0f, true)) == "OverworldMap",
		"A distant strategic town must not become an arena on return.");
	constexpr bool RegionalSettlementLayerRolesAgree() {
		for (const auto& place : IsekaiRegionalSettlement::Locations) {
			if (std::string_view(LayerAt(place.originX, place.originZ, false)) != place.layer ||
				std::string_view(LayerAt(place.originX, place.originZ, true)) != "OverworldMap") return false;
		}
		return true;
	}
	static_assert(RegionalSettlementLayerRolesAgree());

	inline DirectX::XMFLOAT3 LocalGridPosition(float originX, float originZ, float gridX, float y, float gridZ) {
		return {
			originX + IsekaiWorldUnits::SceneGridToMeters(gridX),
			y,
			originZ + IsekaiWorldUnits::SceneGridToMeters(gridZ)
		};
	}

	// Character formations, interactables and other local gameplay placements use
	// direct meter offsets from a partition origin. Do not route them through the
	// 3 m macro-layout grid.
	inline DirectX::XMFLOAT3 LocalMetersPosition(
		float originX,
		float originZ,
		float metersX,
		float metersY,
		float metersZ) {
		return { originX + metersX, metersY, originZ + metersZ };
	}

	// Explicitly named for large terrain/floor spans authored in macro-grid cells.
	// Never use this for an asset, character, prop, collider or local part.
	inline DirectX::XMFLOAT3 SceneGridFootprint(float gridSpanX, float heightMeters, float gridSpanZ) {
		return IsekaiWorldUnits::DimensionsMeters(
			gridSpanX * SceneAnchorGridSpacingMeters,
			heightMeters,
			gridSpanZ * SceneAnchorGridSpacingMeters);
	}

	constexpr float OffsetAnchorGridByMeters(float anchorGrid, float offsetMeters) {
		return anchorGrid + IsekaiWorldUnits::MetersToSceneGrid(offsetMeters);
	}

	inline DirectX::XMFLOAT3 GreenfallGrid(float gridX, float y, float gridZ) {
		return LocalGridPosition(GreenfallOriginX, GreenfallOriginZ, gridX, y, gridZ);
	}

	// R17 south-lane half-house: macro placement uses the Greenfall grid once;
	// every physical wall, repair anchor and dynamic consequence is then offset
	// in metres from this shared property origin.
	inline DirectX::XMFLOAT3 GreenfallHalfHousePosition() {
		return GreenfallGrid(3.80f, 0.0f, 11.00f);
	}

	inline DirectX::XMFLOAT3 GreenfallHalfHouseRepairPosition(int repairIndex) {
		const DirectX::XMFLOAT3 origin = GreenfallHalfHousePosition();
		switch (repairIndex) {
		case 0: return { origin.x - 4.10f, 0.0f, origin.z - 0.35f }; // exterior roof brace
		case 1: return { origin.x + 1.70f, 0.0f, origin.z + 0.75f }; // interior hearth
		default: return { origin.x + 0.10f, 0.0f, origin.z - 3.15f }; // front lock
		}
	}

	inline DirectX::XMFLOAT3 WildForestGrid(float gridX, float y, float gridZ) {
		return LocalGridPosition(WildForestOriginX, WildForestOriginZ, gridX, y, gridZ);
	}

	// R16 arcane primer: the ley hollow is deliberately staged in the Wild
	// Forest's south-east quiet pocket. Scene dressing, spell collision and UI
	// focus all consume these shared metre-accurate anchors so the visible
	// targets cannot drift away from their gameplay hit volumes.
	inline DirectX::XMFLOAT3 WildForestLeyLecturerPosition() {
		return WildForestGrid(8.30f, 0.0f, 6.70f);
	}

	inline DirectX::XMFLOAT3 WildForestLeyDaisPosition() {
		return WildForestGrid(8.35f, 0.0f, 5.95f);
	}

	inline DirectX::XMFLOAT3 WildForestLeyTargetPosition(int targetIndex) {
		switch (targetIndex) {
		case 0: return WildForestGrid(8.70f, 1.28f, 4.50f);
		case 1: return WildForestGrid(9.80f, 1.48f, 2.90f);
		default: return WildForestGrid(10.60f, 1.68f, 1.10f);
		}
	}

	inline DirectX::XMFLOAT3 OldRuinsGrid(float gridX, float y, float gridZ) {
		return LocalGridPosition(OldRuinsOriginX, OldRuinsOriginZ, gridX, y, gridZ);
	}

	// Mature dungeon rooms, corridors, actors and interaction anchors are authored
	// directly in metres from the Old Ruins partition origin. The 3 m macro grid is
	// only for choosing that partition origin and must not distort interior scale.
	inline DirectX::XMFLOAT3 OldRuinsMeters(float metersX, float metersY, float metersZ) {
		return LocalMetersPosition(OldRuinsOriginX, OldRuinsOriginZ, metersX, metersY, metersZ);
	}

	inline DirectX::XMFLOAT3 EncounterTestGrid(float gridX, float y, float gridZ) {
		return LocalGridPosition(EncounterTestOriginX, EncounterTestOriginZ, gridX, y, gridZ);
	}

	inline DirectX::XMFLOAT3 EncounterTestMeters(float metersX, float metersY, float metersZ) {
		return LocalMetersPosition(EncounterTestOriginX, EncounterTestOriginZ, metersX, metersY, metersZ);
	}

	inline DirectX::XMFLOAT3 ModelGalleryGrid(float gridX, float y, float gridZ) {
		return LocalGridPosition(ModelGalleryOriginX, ModelGalleryOriginZ, gridX, y, gridZ);
	}

	inline DirectX::XMFLOAT3 BloomShowcaseMeters(float metersX, float metersY, float metersZ) {
		return LocalMetersPosition(BloomShowcaseOriginX, BloomShowcaseOriginZ, metersX, metersY, metersZ);
	}

	inline DirectX::XMFLOAT3 SnowfallMeters(float metersX, float metersY, float metersZ) {
		return LocalMetersPosition(SnowfallOriginX, SnowfallOriginZ, metersX, metersY, metersZ);
	}
}
