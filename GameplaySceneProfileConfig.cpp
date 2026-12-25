/*
Interview Review Notes / 面接レビュー注記
JP: Clean Boss combat scene の default-off profile 設定です。保存や asset 変更は行わず、runtime fixture の値だけを準備します。
EN: Default-off Clean Boss combat scene profile settings. This code prepares runtime fixture values only; it does not save or mutate source assets.
*/

#include "GameplaySceneProfileConfig.h"
#include "IsekaiSandboxRuntime.h"
#include "IsekaiSandboxScale.h"
#include "RuntimeEnvironment.h"
#include "SnowfallSnowField.h"
#include "GreenfallTerrain.h"
#include "IsekaiRegionalSettlementContent.h"
#include "IsekaiRegionalSettlementPortals.h"
#include "IsekaiNorthRoadWatchContent.h"
#include "IsekaiSnowfallWarmShedService.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>

namespace {
	DirectX::XMFLOAT4 HexColorOrFallback(const std::string& hex, const DirectX::XMFLOAT4& fallback) {
		if (hex.size() != 7 || hex[0] != '#') {
			return fallback;
		}
		auto hexValue = [](char ch) -> int {
			if (ch >= '0' && ch <= '9') {
				return ch - '0';
			}
			if (ch >= 'a' && ch <= 'f') {
				return 10 + (ch - 'a');
			}
			if (ch >= 'A' && ch <= 'F') {
				return 10 + (ch - 'A');
			}
			return -1;
		};
		int values[6] = {};
		for (size_t i = 0; i < 6; ++i) {
			values[i] = hexValue(hex[i + 1]);
			if (values[i] < 0) {
				return fallback;
			}
		}
		const int r = values[0] * 16 + values[1];
		const int g = values[2] * 16 + values[3];
		const int b = values[4] * 16 + values[5];
		return {
			static_cast<float>(r) / 255.0f,
			static_cast<float>(g) / 255.0f,
			static_cast<float>(b) / 255.0f,
			fallback.w
		};
	}

	DirectX::XMFLOAT4 FindBlockColor(
		const IsekaiSandboxState& sandbox,
		const char* blockId,
		const DirectX::XMFLOAT4& fallback) {
		for (const IsekaiBlockDesc& block : sandbox.blocks) {
			if (block.id == blockId) {
				return HexColorOrFallback(block.colorHex, fallback);
			}
		}
		return fallback;
	}

	const IsekaiPointOfInterestDesc* FindIsekaiSandboxPointOfInterestById(
		const IsekaiSandboxState& sandbox,
		const char* poiId) {
		if (!poiId) {
			return nullptr;
		}
		for (const IsekaiPointOfInterestDesc& poi : sandbox.pointsOfInterest) {
			if (poi.id == poiId) {
				return &poi;
			}
		}
		return nullptr;
	}

	DirectX::XMFLOAT3 WildForestEntryPosition() {
		return IsekaiSandboxScale::WildForestGrid(-2.0f, 0.0f, 0.85f);
	}

	DirectX::XMFLOAT3 WildForestReturnPortalPosition() {
		return IsekaiSandboxScale::WildForestGrid(-2.35f, 0.20f, 0.0f);
	}

	DirectX::XMFLOAT3 OldRuinsEntryPosition() {
		// Spawn far enough inside the entry court that the third-person camera stays
		// in front of the broken south wall and immediately frames the warning route.
		// Character positions use a bottom origin, so arrive on the authored 0.35 m
		// floor top instead of relying on penetration recovery or a visual drop.
		return IsekaiSandboxScale::OldRuinsMeters(0.0f, 0.35f, 0.80f);
	}

	DirectX::XMFLOAT3 OldRuinsReturnPortalPosition() {
		// Keep the portal a full character radius plus navigation tolerance inside
		// the entry-court floor. At -4.05 m its centre looked valid, but the player's
		// capsule could leave the -4.50 m floor edge while waiting for interaction.
		return IsekaiSandboxScale::OldRuinsMeters(0.0f, 0.20f, -3.10f);
	}

	GameplayLevelPrimitiveDesc MakeIsekaiPrimitive(
		const char* name,
		PrimitiveMeshKind kind,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& scale,
		const DirectX::XMFLOAT4& color,
		PhysicsColliderRole role = PhysicsColliderRole::Wall,
		bool hasCollider = true,
		bool hasRenderable = true) {
		GameplayLevelPrimitiveDesc primitive = {};
		primitive.name = name ? name : "Isekai.Primitive";
		primitive.kind = kind;
		primitive.position = position;
		primitive.scale = scale;
		primitive.color = color;
		primitive.colliderShape = EcsColliderShape::Box;
		primitive.colliderRole = role;
		primitive.hasCollider = hasCollider;
		primitive.hasRenderable = hasRenderable;
		return primitive;
	}

	GameplayLevelPrimitiveDesc MakeIsekaiEmissivePrimitive(
		const char* name,
		PrimitiveMeshKind kind,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& scale,
		const DirectX::XMFLOAT4& color,
		const wchar_t* emissiveTexturePath) {
		GameplayLevelPrimitiveDesc primitive = MakeIsekaiPrimitive(
			name,
			kind,
			position,
			scale,
			color,
			PhysicsColliderRole::Kinematic,
			false,
			true);
		if (emissiveTexturePath && emissiveTexturePath[0] != L'\0') {
			primitive.emissiveTexturePath = emissiveTexturePath;
		}
		return primitive;
	}

	void AddIsekaiPointLight(
		GameplayTestLevelDesc& desc,
		const char* name,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& color,
		float radius,
		float intensity) {
		GameplayLevelPointLightDesc light = {};
		light.name = name ? name : "Isekai.PointLight";
		light.position = position;
		light.color = color;
		light.radius = radius;
		light.intensity = intensity;
		light.enabled = true;
		light.castShadows = false;
		desc.pointLights.push_back(light);
	}

	void AddIsekaiStaticVisual(
		GameplayTestLevelDesc& desc,
		const char* name,
		PrimitiveMeshKind kind,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& scale,
		const DirectX::XMFLOAT4& color,
		bool terrainSurface = false) {
		GameplayStaticVisualDesc visual = {};
		visual.name = name ? name : "Isekai.StaticVisual";
		visual.kind = kind;
		visual.position = position;
		visual.scale = scale;
		visual.color = color;
		visual.terrainSurface = terrainSurface;
		desc.staticVisuals.push_back(visual);
	}

	void AddIsekaiColliderProxy(
		GameplayTestLevelDesc& desc,
		const char* name,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& scale,
		PhysicsColliderRole role) {
		desc.primitives.push_back(MakeIsekaiPrimitive(
			name,
			PrimitiveMeshKind::Cube,
			position,
			scale,
			{ 0.0f, 0.0f, 0.0f, 0.0f },
			role,
			true,
			false));
	}

	void AddIsekaiMapTile(
		GameplayTestLevelDesc& desc,
		const char* name,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT4& color,
		float height = 0.12f,
		float tileSize = IsekaiSandboxScale::SceneAnchorGridSpacingMeters) {
		AddIsekaiStaticVisual(
			desc,
			name,
			PrimitiveMeshKind::Cube,
			{ position.x, position.y + height * 0.5f, position.z },
			{ tileSize, height, tileSize },
			color,
			true);
	}

	void AddIsekaiBox(
		GameplayTestLevelDesc& desc,
		const char* name,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& scale,
		const DirectX::XMFLOAT4& color,
		PhysicsColliderRole role = PhysicsColliderRole::Wall) {
		AddIsekaiStaticVisual(desc, name, PrimitiveMeshKind::Cube, position, scale, color);
		AddIsekaiColliderProxy(
			desc,
			name,
			position,
			scale,
			role);
	}

	void AddIsekaiGroundCollision(
		GameplayTestLevelDesc& desc,
		const char* name,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& scale) {
		AddIsekaiColliderProxy(desc, name, position, scale, PhysicsColliderRole::Ground);
	}

	void AddIsekaiVisualPrimitive(
		GameplayTestLevelDesc& desc,
		const char* name,
		PrimitiveMeshKind kind,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& scale,
		const DirectX::XMFLOAT4& color) {
		AddIsekaiStaticVisual(desc, name, kind, position, scale, color);
	}

	void AddIsekaiVisualPrimitiveRotated(
		GameplayTestLevelDesc& desc,
		const char* name,
		PrimitiveMeshKind kind,
		const DirectX::XMFLOAT3& position,
		const DirectX::XMFLOAT3& scale,
		const DirectX::XMFLOAT3& rotationEulerRadians,
		const DirectX::XMFLOAT4& color) {
		GameplayStaticVisualDesc visual = {};
		visual.name = name ? name : "Isekai.RotatedStaticVisual";
		visual.kind = kind;
		visual.position = position;
		visual.scale = scale;
		visual.rotationEulerRadians = rotationEulerRadians;
		visual.color = color;
		desc.staticVisuals.push_back(visual);
	}

	struct IsekaiTownVoxelAssetPalette {
		DirectX::XMFLOAT4 wood = { 0.56f, 0.35f, 0.18f, 1.0f };
		DirectX::XMFLOAT4 darkWood = { 0.34f, 0.20f, 0.10f, 1.0f };
		DirectX::XMFLOAT4 roof = { 0.72f, 0.18f, 0.12f, 1.0f };
		DirectX::XMFLOAT4 stone = { 0.55f, 0.55f, 0.52f, 1.0f };
		DirectX::XMFLOAT4 guildStone = { 0.42f, 0.43f, 0.46f, 1.0f };
		DirectX::XMFLOAT4 guildTrim = { 0.30f, 0.32f, 0.40f, 1.0f };
		DirectX::XMFLOAT4 board = { 0.44f, 0.27f, 0.13f, 1.0f };
		DirectX::XMFLOAT4 tavernDeck = { 0.46f, 0.28f, 0.13f, 1.0f };
		DirectX::XMFLOAT4 cloth = { 0.86f, 0.82f, 0.58f, 1.0f };
		DirectX::XMFLOAT4 parchment = { 0.88f, 0.82f, 0.62f, 1.0f };
		DirectX::XMFLOAT4 blueBanner = { 0.20f, 0.30f, 0.68f, 1.0f };
		DirectX::XMFLOAT4 redBanner = { 0.64f, 0.16f, 0.10f, 1.0f };
		DirectX::XMFLOAT4 warmLight = { 0.96f, 0.62f, 0.24f, 1.0f };
		DirectX::XMFLOAT4 metal = { 0.75f, 0.78f, 0.80f, 1.0f };
		DirectX::XMFLOAT4 leather = { 0.42f, 0.24f, 0.12f, 1.0f };
		DirectX::XMFLOAT4 herb = { 0.18f, 0.72f, 0.36f, 1.0f };
		DirectX::XMFLOAT4 grain = { 0.86f, 0.76f, 0.34f, 1.0f };
	};

	std::string MakeIsekaiTownAssetPartName(const char* prefix, const char* suffix) {
		std::string name = prefix && prefix[0] ? prefix : "Isekai.Greenfall.Asset";
		name += ".";
		name += suffix && suffix[0] ? suffix : "Part";
		return name;
	}

	DirectX::XMFLOAT3 IsekaiGreenfallAssetPoint(
		float originAnchorGridX,
		float originAnchorGridZ,
		float localMetersX,
		float localMetersY,
		float localMetersZ) {
		const DirectX::XMFLOAT3 anchor = IsekaiSandboxScale::GreenfallGrid(
			originAnchorGridX,
			0.0f,
			originAnchorGridZ);
		return IsekaiWorldUnits::OffsetMeters(
			anchor,
			{ localMetersX, localMetersY, localMetersZ });
	}

	void AddIsekaiTownVoxelAssetPart(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const char* suffix,
		PrimitiveMeshKind kind,
		float originGridX,
		float originGridZ,
		const DirectX::XMFLOAT3& localPositionMeters,
		const DirectX::XMFLOAT3& dimensionsMeters,
		const DirectX::XMFLOAT4& color) {
		const std::string name = MakeIsekaiTownAssetPartName(prefix, suffix);
		AddIsekaiStaticVisual(
			desc,
			name.c_str(),
			kind,
			IsekaiGreenfallAssetPoint(originGridX, originGridZ, localPositionMeters.x, localPositionMeters.y, localPositionMeters.z),
			IsekaiWorldUnits::DimensionsMeters(dimensionsMeters.x, dimensionsMeters.y, dimensionsMeters.z),
			color);
	}

	void AddIsekaiTownVoxelAssetBox(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const char* suffix,
		float originGridX,
		float originGridZ,
		const DirectX::XMFLOAT3& localPositionMeters,
		const DirectX::XMFLOAT3& dimensionsMeters,
		const DirectX::XMFLOAT4& color) {
		AddIsekaiTownVoxelAssetPart(
			desc,
			prefix,
			suffix,
			PrimitiveMeshKind::Cube,
			originGridX,
			originGridZ,
			localPositionMeters,
			dimensionsMeters,
			color);
	}

	void AddIsekaiTownVoxelAssetSolidBox(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const char* suffix,
		float originGridX,
		float originGridZ,
		const DirectX::XMFLOAT3& localPositionMeters,
		const DirectX::XMFLOAT3& dimensionsMeters,
		const DirectX::XMFLOAT4& color,
		PhysicsColliderRole role = PhysicsColliderRole::Wall) {
		const std::string name = MakeIsekaiTownAssetPartName(prefix, suffix);
		AddIsekaiBox(
			desc,
			name.c_str(),
			IsekaiGreenfallAssetPoint(originGridX, originGridZ, localPositionMeters.x, localPositionMeters.y, localPositionMeters.z),
			IsekaiWorldUnits::DimensionsMeters(dimensionsMeters.x, dimensionsMeters.y, dimensionsMeters.z),
			color,
			role);
	}

	DirectX::XMFLOAT4 IsekaiTownVoxelTint(const DirectX::XMFLOAT4& color, float multiplier) {
		return {
			(std::max)(0.0f, (std::min)(color.x * multiplier, 1.0f)),
			(std::max)(0.0f, (std::min)(color.y * multiplier, 1.0f)),
			(std::max)(0.0f, (std::min)(color.z * multiplier, 1.0f)),
			color.w
		};
	}

	void AddIsekaiTownGabledRoofAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		float originGridX,
		float originGridZ,
		float centerY,
		float width,
		float depth,
		float height,
		const DirectX::XMFLOAT4& roofColor,
		const DirectX::XMFLOAT4& ridgeColor) {
		const DirectX::XMFLOAT3 origin = IsekaiGreenfallAssetPoint(originGridX, originGridZ, 0.0f, 0.0f, 0.0f);
		const std::string collisionName = MakeIsekaiTownAssetPartName(prefix, "Roof.Collision");
		AddIsekaiColliderProxy(desc, collisionName.c_str(), { origin.x, centerY, origin.z }, { width, height, depth }, PhysicsColliderRole::Wall);
		const std::string leftName = MakeIsekaiTownAssetPartName(prefix, "Roof.LeftSlope");
		AddIsekaiVisualPrimitiveRotated(desc, leftName.c_str(), PrimitiveMeshKind::Wedge,
			{ origin.x - width * 0.25f, centerY, origin.z }, { width * 0.52f, height, depth },
			{ 0.0f, 3.14159265f, 0.0f }, roofColor);
		const std::string rightName = MakeIsekaiTownAssetPartName(prefix, "Roof.RightSlope");
		AddIsekaiVisualPrimitiveRotated(desc, rightName.c_str(), PrimitiveMeshKind::Wedge,
			{ origin.x + width * 0.25f, centerY, origin.z }, { width * 0.52f, height, depth },
			{ 0.0f, 0.0f, 0.0f }, roofColor);
		const std::string ridgeName = MakeIsekaiTownAssetPartName(prefix, "Roof.RidgeBeam");
		AddIsekaiVisualPrimitiveRotated(desc, ridgeName.c_str(), PrimitiveMeshKind::Cylinder,
			{ origin.x, centerY + height * 0.48f, origin.z }, { 0.36f, depth + 0.18f, 0.36f },
			{ 1.57079633f, 0.0f, 0.0f }, ridgeColor);
	}

	void AddGreenfallCargoClusterVoxelAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		float originGridX,
		float originGridZ,
		const IsekaiTownVoxelAssetPalette& p,
		const DirectX::XMFLOAT4& accentColor) {
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Crate.Large", originGridX, originGridZ, { -0.28f, 0.34f, 0.00f }, { 0.70f, 0.50f, 0.56f }, p.leather);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Crate.Large.SlatA", originGridX, originGridZ, { -0.28f, 0.56f, 0.30f }, { 0.74f, 0.08f, 0.08f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Crate.Large.SlatB", originGridX, originGridZ, { -0.28f, 0.30f, 0.30f }, { 0.74f, 0.08f, 0.08f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Crate.Small", originGridX, originGridZ, { 0.34f, 0.30f, 0.10f }, { 0.54f, 0.38f, 0.46f }, { 0.50f, 0.32f, 0.16f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Crate.Small.Band", originGridX, originGridZ, { 0.34f, 0.51f, 0.36f }, { 0.58f, 0.08f, 0.08f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "TopParcel", originGridX, originGridZ, { 0.02f, 0.78f, 0.04f }, { 0.52f, 0.34f, 0.42f }, accentColor);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "TopParcel.RopeX", originGridX, originGridZ, { 0.02f, 0.97f, 0.04f }, { 0.58f, 0.06f, 0.08f }, p.parchment);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "TopParcel.RopeZ", originGridX, originGridZ, { 0.02f, 0.98f, 0.04f }, { 0.08f, 0.06f, 0.48f }, p.parchment);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Barrel.Body", originGridX, originGridZ, { -0.72f, 0.40f, -0.45f }, { 0.42f, 0.70f, 0.42f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Barrel.BandTop", originGridX, originGridZ, { -0.72f, 0.65f, -0.18f }, { 0.46f, 0.08f, 0.08f }, p.metal);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Barrel.BandLow", originGridX, originGridZ, { -0.72f, 0.30f, -0.18f }, { 0.46f, 0.08f, 0.08f }, p.metal);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Sack.Base", originGridX, originGridZ, { 0.74f, 0.24f, -0.34f }, { 0.42f, 0.34f, 0.36f }, accentColor);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Sack.Tie", originGridX, originGridZ, { 0.74f, 0.48f, -0.20f }, { 0.22f, 0.10f, 0.08f }, p.parchment);
	}

	void AddGreenfallStreetLanternVoxelAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		float originGridX,
		float originGridZ,
		const IsekaiTownVoxelAssetPalette& p) {
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Base.Stone", originGridX, originGridZ, { 0.0f, 0.18f, 0.0f }, { 0.38f, 0.22f, 0.38f }, p.stone);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Post", originGridX, originGridZ, { 0.0f, 0.94f, 0.0f }, { 0.16f, 1.46f, 0.16f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Arm", originGridX, originGridZ, { 0.30f, 1.54f, 0.0f }, { 0.64f, 0.12f, 0.12f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "BraceA", originGridX, originGridZ, { 0.20f, 1.34f, 0.0f }, { 0.10f, 0.40f, 0.10f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Cage.Top", originGridX, originGridZ, { 0.64f, 1.46f, 0.0f }, { 0.30f, 0.08f, 0.30f }, p.metal);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Cage.Bottom", originGridX, originGridZ, { 0.64f, 1.14f, 0.0f }, { 0.30f, 0.08f, 0.30f }, p.metal);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Glow", originGridX, originGridZ, { 0.64f, 1.30f, 0.0f }, { 0.22f, 0.30f, 0.22f }, p.warmLight);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Hood", originGridX, originGridZ, { 0.64f, 1.64f, 0.0f }, { 0.38f, 0.10f, 0.38f }, p.darkWood);
	}

	void AddGreenfallNoticeBoardVoxelAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		float originGridX,
		float originGridZ,
		const IsekaiTownVoxelAssetPalette& p,
		const DirectX::XMFLOAT4& pinA,
		const DirectX::XMFLOAT4& pinB) {
		AddIsekaiTownVoxelAssetSolidBox(desc, prefix, "Post.Left", originGridX, originGridZ, { -0.42f, 1.10f, 0.0f }, { 0.20f, 2.20f, 0.20f }, p.darkWood);
		AddIsekaiTownVoxelAssetSolidBox(desc, prefix, "Post.Right", originGridX, originGridZ, { 0.42f, 1.10f, 0.0f }, { 0.20f, 2.20f, 0.20f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Panel.Back", originGridX, originGridZ, { 0.0f, 1.54f, 0.0f }, { 1.80f, 1.10f, 0.16f }, p.board);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Panel.TopRail", originGridX, originGridZ, { 0.0f, 2.14f, 0.02f }, { 1.96f, 0.14f, 0.20f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Panel.BottomRail", originGridX, originGridZ, { 0.0f, 0.94f, 0.02f }, { 1.96f, 0.14f, 0.20f }, p.darkWood);
		AddIsekaiTownVoxelAssetPart(desc, prefix, "MiniRoof", PrimitiveMeshKind::Pyramid, originGridX, originGridZ, { 0.0f, 2.34f, 0.0f }, { 2.10f, 0.44f, 0.64f }, p.roof);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Paper.Big", originGridX, originGridZ, { -0.40f, 1.66f, 0.12f }, { 0.38f, 0.46f, 0.06f }, p.parchment);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Paper.Route", originGridX, originGridZ, { 0.08f, 1.48f, 0.12f }, { 0.34f, 0.40f, 0.06f }, { 0.82f, 0.76f, 0.56f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Paper.Small", originGridX, originGridZ, { 0.50f, 1.76f, 0.12f }, { 0.28f, 0.32f, 0.06f }, p.parchment);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Pin.A", originGridX, originGridZ, { -0.40f, 1.96f, 0.16f }, { 0.12f, 0.10f, 0.06f }, pinA);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Pin.B", originGridX, originGridZ, { 0.50f, 1.96f, 0.16f }, { 0.12f, 0.10f, 0.06f }, pinB);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "String.Route", originGridX, originGridZ, { 0.08f, 1.64f, 0.17f }, { 0.74f, 0.04f, 0.04f }, p.darkWood);
	}

	void AddGreenfallMarketStallVoxelAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		float originGridX,
		float originGridZ,
		const IsekaiTownVoxelAssetPalette& p,
		const DirectX::XMFLOAT4& clothColor,
		const DirectX::XMFLOAT4& goodsColor) {
		AddIsekaiTownVoxelAssetSolidBox(desc, prefix, "Counter.Body", originGridX, originGridZ, { 0.0f, 0.43f, 0.0f }, { 1.76f, 0.62f, 0.84f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Counter.Top", originGridX, originGridZ, { 0.0f, 0.80f, 0.0f }, { 1.92f, 0.12f, 0.96f }, { 0.62f, 0.38f, 0.18f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Post.FL", originGridX, originGridZ, { -0.82f, 1.10f, 0.42f }, { 0.12f, 1.28f, 0.12f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Post.FR", originGridX, originGridZ, { 0.82f, 1.10f, 0.42f }, { 0.12f, 1.28f, 0.12f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Post.BL", originGridX, originGridZ, { -0.82f, 1.10f, -0.42f }, { 0.12f, 1.28f, 0.12f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Post.BR", originGridX, originGridZ, { 0.82f, 1.10f, -0.42f }, { 0.12f, 1.28f, 0.12f }, p.darkWood);
		AddIsekaiTownVoxelAssetPart(desc, prefix, "Awning.Main", PrimitiveMeshKind::Pyramid, originGridX, originGridZ, { 0.0f, 1.82f, 0.0f }, { 2.24f, 0.46f, 1.36f }, clothColor);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Awning.FrontTrim", originGridX, originGridZ, { 0.0f, 1.58f, 0.66f }, { 2.26f, 0.18f, 0.12f }, p.redBanner);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Shelf.Back", originGridX, originGridZ, { 0.0f, 1.05f, -0.50f }, { 1.42f, 0.14f, 0.16f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Goods.A", originGridX, originGridZ, { -0.48f, 0.98f, -0.22f }, { 0.34f, 0.24f, 0.30f }, goodsColor);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Goods.B", originGridX, originGridZ, { 0.04f, 0.96f, -0.20f }, { 0.30f, 0.22f, 0.28f }, p.grain);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Goods.C", originGridX, originGridZ, { 0.52f, 0.98f, -0.18f }, { 0.28f, 0.24f, 0.28f }, p.herb);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Sign.Hanger", originGridX, originGridZ, { 0.0f, 1.38f, 0.60f }, { 0.82f, 0.08f, 0.06f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Sign.Panel", originGridX, originGridZ, { 0.0f, 1.18f, 0.64f }, { 0.58f, 0.28f, 0.06f }, p.board);
		AddGreenfallCargoClusterVoxelAsset(desc, MakeIsekaiTownAssetPartName(prefix, "Cargo").c_str(),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridX, -0.96f),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridZ, 0.78f), p, goodsColor);
	}

	void AddGreenfallWellVoxelAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		float originGridX,
		float originGridZ,
		const IsekaiTownVoxelAssetPalette& p) {
		AddIsekaiTownVoxelAssetSolidBox(desc, prefix, "Ring.Base", originGridX, originGridZ, { 0.0f, 0.40f, 0.0f }, { 1.28f, 0.52f, 1.28f }, { 0.30f, 0.42f, 0.48f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Ring.InnerShadow", originGridX, originGridZ, { 0.0f, 0.72f, 0.0f }, { 0.70f, 0.16f, 0.70f }, { 0.08f, 0.12f, 0.14f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Stone.North", originGridX, originGridZ, { 0.0f, 0.84f, -0.64f }, { 1.18f, 0.20f, 0.22f }, p.stone);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Stone.South", originGridX, originGridZ, { 0.0f, 0.84f, 0.64f }, { 1.18f, 0.20f, 0.22f }, p.stone);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Stone.West", originGridX, originGridZ, { -0.64f, 0.84f, 0.0f }, { 0.22f, 0.20f, 1.18f }, p.stone);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Stone.East", originGridX, originGridZ, { 0.64f, 0.84f, 0.0f }, { 0.22f, 0.20f, 1.18f }, p.stone);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Post.Left", originGridX, originGridZ, { -0.72f, 1.62f, 0.0f }, { 0.16f, 1.62f, 0.16f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Post.Right", originGridX, originGridZ, { 0.72f, 1.62f, 0.0f }, { 0.16f, 1.62f, 0.16f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Roof.Beam", originGridX, originGridZ, { 0.0f, 2.34f, 0.0f }, { 1.70f, 0.16f, 0.18f }, p.darkWood);
		AddIsekaiTownVoxelAssetPart(desc, prefix, "Roof.Cap", PrimitiveMeshKind::Pyramid, originGridX, originGridZ, { 0.0f, 2.58f, 0.0f }, { 1.86f, 0.56f, 1.18f }, p.roof);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Rope", originGridX, originGridZ, { 0.0f, 1.66f, 0.0f }, { 0.08f, 1.04f, 0.08f }, p.parchment);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Bucket", originGridX, originGridZ, { 0.0f, 0.98f, 0.22f }, { 0.34f, 0.32f, 0.28f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Bucket.Band", originGridX, originGridZ, { 0.0f, 1.12f, 0.38f }, { 0.38f, 0.06f, 0.06f }, p.metal);
	}

	void AddGreenfallGateVoxelAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		float originGridX,
		float originGridZ,
		const IsekaiTownVoxelAssetPalette& p) {
		AddIsekaiTownVoxelAssetSolidBox(desc, prefix, "Post.Left", originGridX, originGridZ, { -4.10f, 1.15f, 0.0f }, { 0.38f, 2.30f, 0.38f }, p.wood);
		AddIsekaiTownVoxelAssetSolidBox(desc, prefix, "Post.Right", originGridX, originGridZ, { 4.10f, 1.15f, 0.0f }, { 0.38f, 2.30f, 0.38f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "StoneFoot.Left", originGridX, originGridZ, { -4.10f, 0.22f, 0.10f }, { 0.70f, 0.32f, 0.70f }, p.stone);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "StoneFoot.Right", originGridX, originGridZ, { 4.10f, 0.22f, 0.10f }, { 0.70f, 0.32f, 0.70f }, p.stone);
		AddIsekaiTownVoxelAssetSolidBox(desc, prefix, "Beam.Main", originGridX, originGridZ, { 0.0f, 2.45f, 0.0f }, { 8.80f, 0.24f, 0.44f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Beam.TopTrim", originGridX, originGridZ, { 0.0f, 2.70f, 0.0f }, { 9.12f, 0.18f, 0.36f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Brace.Left", originGridX, originGridZ, { -3.42f, 1.84f, 0.18f }, { 0.18f, 1.16f, 0.18f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Brace.Right", originGridX, originGridZ, { 3.42f, 1.84f, 0.18f }, { 0.18f, 1.16f, 0.18f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Banner.Cloth", originGridX, originGridZ, { 0.0f, 1.95f, 0.34f }, { 5.80f, 0.64f, 0.22f }, p.cloth);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Banner.Crest", originGridX, originGridZ, { 0.0f, 1.96f, 0.48f }, { 0.56f, 0.42f, 0.08f }, p.redBanner);
		AddGreenfallStreetLanternVoxelAsset(desc, MakeIsekaiTownAssetPartName(prefix, "Torch.Left").c_str(),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridX, -4.62f),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridZ, 0.28f), p);
		AddGreenfallStreetLanternVoxelAsset(desc, MakeIsekaiTownAssetPartName(prefix, "Torch.Right").c_str(),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridX, 3.98f),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridZ, 0.28f), p);
	}

	void AddGreenfallCottageVoxelAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		float originGridX,
		float originGridZ,
		const IsekaiTownVoxelAssetPalette& p,
		float width,
		float depth,
		const DirectX::XMFLOAT4& accentColor) {
		const float halfW = width * 0.50f;
		const float halfD = depth * 0.50f;
		AddIsekaiTownVoxelAssetSolidBox(desc, prefix, "Body", originGridX, originGridZ, { 0.0f, 1.36f, 0.0f }, { width, 2.58f, depth }, p.wood);
		AddIsekaiTownGabledRoofAsset(desc, prefix, originGridX, originGridZ, 3.02f, width + 0.72f, depth + 0.66f, 1.12f, p.roof, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Roof.Ridge", originGridX, originGridZ, { 0.0f, 3.40f, 0.0f }, { width * 0.56f, 0.22f, depth + 0.38f }, { 0.58f, 0.12f, 0.08f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Roof.FrontEave", originGridX, originGridZ, { 0.0f, 2.78f, halfD + 0.22f }, { width + 0.82f, 0.18f, 0.26f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Roof.BackEave", originGridX, originGridZ, { 0.0f, 2.78f, -halfD - 0.22f }, { width + 0.82f, 0.18f, 0.26f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Door", originGridX, originGridZ, { 0.0f, 1.10f, halfD + 0.06f },
			{ IsekaiWorldUnits::MinimumDoorClearWidthMeters, IsekaiWorldUnits::MinimumDoorClearHeightMeters, 0.10f },
			{ 0.22f, 0.12f, 0.07f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Door.Handle", originGridX, originGridZ, { 0.34f, 1.08f, halfD + 0.14f }, { 0.07f, 0.07f, 0.05f }, p.warmLight);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Window.Left", originGridX, originGridZ, { -halfW * 0.48f, 1.52f, halfD + 0.08f }, { 0.44f, 0.42f, 0.10f }, { 0.74f, 0.86f, 0.92f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Window.Right", originGridX, originGridZ, { halfW * 0.48f, 1.52f, halfD + 0.08f }, { 0.44f, 0.42f, 0.10f }, { 0.74f, 0.86f, 0.92f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Window.LeftCross", originGridX, originGridZ, { -halfW * 0.48f, 1.52f, halfD + 0.15f }, { 0.50f, 0.06f, 0.05f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Window.RightCross", originGridX, originGridZ, { halfW * 0.48f, 1.52f, halfD + 0.15f }, { 0.50f, 0.06f, 0.05f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Chimney", originGridX, originGridZ, { -halfW * 0.45f, 3.58f, -halfD * 0.30f }, { 0.38f, 0.78f, 0.38f }, { 0.34f, 0.24f, 0.18f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "FlowerBox.Left", originGridX, originGridZ, { -halfW * 0.48f, 1.10f, halfD + 0.18f }, { 0.52f, 0.14f, 0.16f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "FlowerBox.Right", originGridX, originGridZ, { halfW * 0.48f, 1.10f, halfD + 0.18f }, { 0.52f, 0.14f, 0.16f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Flower.Left", originGridX, originGridZ, { -halfW * 0.48f, 1.24f, halfD + 0.22f }, { 0.26f, 0.18f, 0.12f }, accentColor);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Flower.Right", originGridX, originGridZ, { halfW * 0.48f, 1.24f, halfD + 0.22f }, { 0.26f, 0.18f, 0.12f }, accentColor);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "SideCrate", originGridX, originGridZ, { halfW + 0.34f, 0.32f, halfD * 0.35f }, { 0.46f, 0.42f, 0.38f }, p.leather);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "SideLantern", originGridX, originGridZ, { -halfW - 0.18f, 1.16f, halfD + 0.04f }, { 0.18f, 0.30f, 0.18f }, p.warmLight);
	}

	void AddGreenfallMoonleafApothecaryVoxelAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		float originGridX,
		float originGridZ,
		const IsekaiTownVoxelAssetPalette& p) {
		// The workshop faces the east-side lane (-Z).  Its full dimensions are in
		// metres; the 3 m Greenfall grid is used only for the root anchor.
		const DirectX::XMFLOAT4 plaster = { 0.58f, 0.66f, 0.48f, 1.0f };
		const DirectX::XMFLOAT4 moonleaf = { 0.34f, 0.86f, 0.54f, 1.0f };
		const DirectX::XMFLOAT4 tonicBlue = { 0.28f, 0.72f, 0.84f, 1.0f };
		const DirectX::XMFLOAT4 tonicViolet = { 0.62f, 0.38f, 0.82f, 1.0f };
		const DirectX::XMFLOAT4 copper = { 0.72f, 0.42f, 0.18f, 1.0f };

		AddIsekaiTownVoxelAssetSolidBox(desc, prefix, "Body", originGridX, originGridZ,
			{ 0.0f, 1.55f, 0.0f }, { 4.80f, 3.00f, 3.60f }, plaster);
		AddIsekaiTownGabledRoofAsset(desc, prefix, originGridX, originGridZ,
			3.48f, 5.54f, 4.34f, 1.36f, { 0.24f, 0.48f, 0.28f, 1.0f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Foundation", originGridX, originGridZ,
			{ 0.0f, 0.22f, 0.0f }, { 5.08f, 0.34f, 3.86f }, p.stone);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Door", originGridX, originGridZ,
			{ -1.30f, 1.10f, -1.86f },
			{ IsekaiWorldUnits::MinimumDoorClearWidthMeters, IsekaiWorldUnits::MinimumDoorClearHeightMeters, 0.12f },
			p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Door.Handle", originGridX, originGridZ,
			{ -0.98f, 1.06f, -1.95f }, { 0.08f, 0.08f, 0.06f }, p.warmLight);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Window", originGridX, originGridZ,
			{ 1.02f, 1.62f, -1.86f }, { 1.10f, 0.78f, 0.12f }, { 0.66f, 0.84f, 0.82f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Window.Cross.Horizontal", originGridX, originGridZ,
			{ 1.02f, 1.62f, -1.95f }, { 1.16f, 0.08f, 0.06f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Window.Cross.Vertical", originGridX, originGridZ,
			{ 1.02f, 1.62f, -1.95f }, { 0.08f, 0.84f, 0.06f }, p.darkWood);

		// A supported porch and counter make the interaction source readable from
		// the lane.  Bottles sit on the counter instead of floating as icon props.
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Porch.Floor", originGridX, originGridZ,
			{ 0.0f, 0.18f, -2.70f }, { 5.20f, 0.18f, 1.70f }, p.tavernDeck);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Porch.Step", originGridX, originGridZ,
			{ 0.0f, 0.10f, -3.68f }, { 3.90f, 0.16f, 0.36f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Awning.Post.Left", originGridX, originGridZ,
			{ -2.18f, 1.32f, -3.34f }, { 0.18f, 2.34f, 0.18f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Awning.Post.Right", originGridX, originGridZ,
			{ 2.18f, 1.32f, -3.34f }, { 0.18f, 2.34f, 0.18f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Awning.Roof", originGridX, originGridZ,
			{ 0.0f, 2.54f, -2.74f }, { 5.08f, 0.26f, 1.66f }, { 0.28f, 0.58f, 0.34f, 1.0f });
		AddIsekaiTownVoxelAssetSolidBox(desc, prefix, "Workbench.Body", originGridX, originGridZ,
			{ 0.88f, 0.55f, -2.72f }, { 2.42f, 0.78f, 0.74f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Workbench.Top", originGridX, originGridZ,
			{ 0.88f, 0.98f, -2.72f }, { 2.58f, 0.14f, 0.88f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Bottle.Blue.Body", originGridX, originGridZ,
			{ 0.34f, 1.22f, -2.72f }, { 0.24f, 0.34f, 0.24f }, tonicBlue);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Bottle.Blue.Stopper", originGridX, originGridZ,
			{ 0.34f, 1.44f, -2.72f }, { 0.12f, 0.12f, 0.12f }, p.parchment);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Bottle.Violet.Body", originGridX, originGridZ,
			{ 0.82f, 1.24f, -2.72f }, { 0.28f, 0.38f, 0.28f }, tonicViolet);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Bottle.Violet.Stopper", originGridX, originGridZ,
			{ 0.82f, 1.48f, -2.72f }, { 0.12f, 0.12f, 0.12f }, p.parchment);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Mortar.Bowl", originGridX, originGridZ,
			{ 1.44f, 1.16f, -2.72f }, { 0.44f, 0.24f, 0.40f }, p.stone);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Mortar.Pestle", originGridX, originGridZ,
			{ 1.58f, 1.42f, -2.72f }, { 0.12f, 0.48f, 0.12f }, p.wood);

		AddIsekaiTownVoxelAssetPart(desc, prefix, "Cauldron.Body", PrimitiveMeshKind::Cylinder,
			originGridX, originGridZ, { -1.72f, 0.62f, -2.72f }, { 0.72f, 0.70f, 0.72f }, copper);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Cauldron.Rim", originGridX, originGridZ,
			{ -1.72f, 0.98f, -2.72f }, { 0.88f, 0.12f, 0.88f }, p.metal);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Cauldron.FireBase", originGridX, originGridZ,
			{ -1.72f, 0.30f, -2.72f }, { 0.92f, 0.18f, 0.82f }, p.stone);

		// R22 clarification rack: one supported, readable third station attached to
		// the same porch workshop. It is a vessel with a low tap and bottle cradle,
		// not another floating icon or a separate activity cluster.
		AddIsekaiTownVoxelAssetBox(desc, prefix, "ClarifyRack.Leg.Left", originGridX, originGridZ,
			{ 2.24f, 0.54f, -2.72f }, { 0.12f, 0.74f, 0.12f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "ClarifyRack.Leg.Right", originGridX, originGridZ,
			{ 2.54f, 0.54f, -2.72f }, { 0.12f, 0.74f, 0.12f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "ClarifyRack.Shelf", originGridX, originGridZ,
			{ 2.39f, 0.90f, -2.72f }, { 0.56f, 0.12f, 0.54f }, p.darkWood);
		AddIsekaiTownVoxelAssetPart(desc, prefix, "ClarifyRack.Vessel", PrimitiveMeshKind::Cylinder,
			originGridX, originGridZ, { 2.39f, 1.26f, -2.72f }, { 0.42f, 0.56f, 0.42f }, tonicBlue);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "ClarifyRack.Vessel.Rim", originGridX, originGridZ,
			{ 2.39f, 1.56f, -2.72f }, { 0.52f, 0.08f, 0.52f }, p.metal);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "ClarifyRack.LowTap", originGridX, originGridZ,
			{ 2.39f, 1.10f, -3.00f }, { 0.10f, 0.10f, 0.30f }, copper);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "ClarifyRack.BottleCradle", originGridX, originGridZ,
			{ 2.39f, 0.72f, -3.02f }, { 0.30f, 0.16f, 0.34f }, p.wood);

		AddIsekaiTownVoxelAssetBox(desc, prefix, "Sign.Hanger", originGridX, originGridZ,
			{ 0.62f, 2.18f, -1.98f }, { 1.72f, 0.12f, 0.10f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Sign.Panel", originGridX, originGridZ,
			{ 0.62f, 1.86f, -2.04f }, { 1.34f, 0.54f, 0.12f }, p.board);
		AddIsekaiTownVoxelAssetPart(desc, prefix, "Sign.Moonleaf", PrimitiveMeshKind::Octahedron,
			originGridX, originGridZ, { 0.62f, 1.88f, -2.14f }, { 0.36f, 0.46f, 0.12f }, moonleaf);

		// Two grounded herb beds explain the facility's material identity without
		// adding unrelated labels or extra interaction triggers.
		AddIsekaiTownVoxelAssetBox(desc, prefix, "HerbBed.Left.Soil", originGridX, originGridZ,
			{ -3.02f, 0.18f, -1.02f }, { 1.02f, 0.28f, 2.10f }, p.leather);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "HerbBed.Right.Soil", originGridX, originGridZ,
			{ 3.02f, 0.18f, -1.02f }, { 1.02f, 0.28f, 2.10f }, p.leather);
		for (int row = 0; row < 3; ++row) {
			const float z = -1.72f + static_cast<float>(row) * 0.68f;
			AddIsekaiTownVoxelAssetBox(desc, prefix, ("HerbBed.Left.Leaf" + std::to_string(row)).c_str(),
				originGridX, originGridZ, { -3.02f, 0.50f, z }, { 0.48f, 0.46f, 0.48f }, moonleaf);
			AddIsekaiTownVoxelAssetBox(desc, prefix, ("HerbBed.Right.Leaf" + std::to_string(row)).c_str(),
				originGridX, originGridZ, { 3.02f, 0.50f, z }, { 0.48f, 0.46f, 0.48f }, p.herb);
		}

		const IsekaiSandboxCraftingFeedback manualWorkshop =
			BuildIsekaiSandboxCraftingFeedback("greenfall_apothecary_manual_mortar");
		if (manualWorkshop.manualFirstClearRecognitionGranted) {
			// The first clear batch leaves a persistent, labelled public consequence
			// on the original facade. Every part is supported by the shelf or bottle.
			AddIsekaiTownVoxelAssetBox(desc, prefix, "RecognitionShelf.Brace", originGridX, originGridZ,
				{ 0.00f, 1.48f, -1.98f }, { 0.62f, 0.24f, 0.14f }, p.darkWood);
			AddIsekaiTownVoxelAssetBox(desc, prefix, "RecognitionShelf.Plank", originGridX, originGridZ,
				{ 0.00f, 1.62f, -2.04f }, { 0.90f, 0.10f, 0.32f }, p.wood);
			AddIsekaiTownVoxelAssetPart(desc, prefix, "RecognitionBottle.Body", PrimitiveMeshKind::Cylinder,
				originGridX, originGridZ, { 0.00f, 1.94f, -2.08f }, { 0.30f, 0.46f, 0.30f }, tonicBlue);
			AddIsekaiTownVoxelAssetBox(desc, prefix, "RecognitionBottle.Neck", originGridX, originGridZ,
				{ 0.00f, 2.22f, -2.08f }, { 0.14f, 0.16f, 0.14f }, tonicBlue);
			AddIsekaiTownVoxelAssetBox(desc, prefix, "RecognitionBottle.Cork", originGridX, originGridZ,
				{ 0.00f, 2.34f, -2.08f }, { 0.16f, 0.10f, 0.16f }, p.wood);
			AddIsekaiTownVoxelAssetBox(desc, prefix, "RecognitionBottle.Label", originGridX, originGridZ,
				{ 0.00f, 1.94f, -2.25f }, { 0.22f, 0.18f, 0.04f }, p.parchment);
		}
	}

	void AddGreenfallGranaryVoxelAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		float originGridX,
		float originGridZ,
		const IsekaiTownVoxelAssetPalette& p,
		const DirectX::XMFLOAT4& grainColor) {
		AddIsekaiTownVoxelAssetSolidBox(desc, prefix, "Body", originGridX, originGridZ, { 0.0f, 1.05f, 0.0f }, { 2.18f, 1.90f, 1.92f }, grainColor);
		AddIsekaiTownGabledRoofAsset(desc, prefix, originGridX, originGridZ, 2.24f, 2.70f, 2.34f, 0.92f, p.roof, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "RaisedLeg.FL", originGridX, originGridZ, { -0.78f, 0.34f, 0.62f }, { 0.18f, 0.60f, 0.18f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "RaisedLeg.FR", originGridX, originGridZ, { 0.78f, 0.34f, 0.62f }, { 0.18f, 0.60f, 0.18f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "RaisedLeg.BL", originGridX, originGridZ, { -0.78f, 0.34f, -0.62f }, { 0.18f, 0.60f, 0.18f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "RaisedLeg.BR", originGridX, originGridZ, { 0.78f, 0.34f, -0.62f }, { 0.18f, 0.60f, 0.18f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Door.Hatch", originGridX, originGridZ, { 0.0f, 0.92f, 1.00f }, { 0.76f, 0.78f, 0.10f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Vent.Left", originGridX, originGridZ, { -0.48f, 1.54f, 1.02f }, { 0.22f, 0.18f, 0.08f }, p.parchment);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Vent.Right", originGridX, originGridZ, { 0.48f, 1.54f, 1.02f }, { 0.22f, 0.18f, 0.08f }, p.parchment);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Sign.Grain", originGridX, originGridZ, { 0.0f, 1.68f, 1.10f }, { 0.54f, 0.12f, 0.06f }, p.grain);
		AddGreenfallCargoClusterVoxelAsset(desc, MakeIsekaiTownAssetPartName(prefix, "StoredBags").c_str(),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridX, -0.60f),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridZ, 1.40f), p, grainColor);
	}

	void AddGreenfallRestPointVoxelAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		float originGridX,
		float originGridZ,
		const IsekaiTownVoxelAssetPalette& p) {
		AddIsekaiTownVoxelAssetBox(desc, prefix, "StonePad", originGridX, originGridZ, { 0.0f, 0.14f, 0.0f }, { 2.10f, 0.08f, 1.20f }, p.stone);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Bench.Seat", originGridX, originGridZ, { 0.0f, 0.38f, 0.0f }, { 1.54f, 0.22f, 0.46f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Bench.Back", originGridX, originGridZ, { 0.0f, 0.80f, 0.28f }, { 1.62f, 0.72f, 0.16f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Bench.Leg.Left", originGridX, originGridZ, { -0.56f, 0.22f, -0.06f }, { 0.16f, 0.30f, 0.16f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Bench.Leg.Right", originGridX, originGridZ, { 0.56f, 0.22f, -0.06f }, { 0.16f, 0.30f, 0.16f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "SmallTable", originGridX, originGridZ, { 0.98f, 0.38f, -0.18f }, { 0.46f, 0.16f, 0.38f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Cup", originGridX, originGridZ, { 0.98f, 0.54f, -0.18f }, { 0.12f, 0.14f, 0.12f }, p.warmLight);
		AddGreenfallStreetLanternVoxelAsset(desc, MakeIsekaiTownAssetPartName(prefix, "Lantern").c_str(),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridX, -0.92f),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridZ, -0.04f), p);
	}

	void AddGreenfallTavernVoxelModelAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		float originGridX,
		float originGridZ,
		const IsekaiTownVoxelAssetPalette& p) {
		AddIsekaiTownVoxelAssetSolidBox(desc, prefix, "Body.MainHall", originGridX, originGridZ, { 0.0f, 1.45f, 0.0f }, { 4.20f, 2.90f, 3.20f }, p.wood);
		AddIsekaiTownGabledRoofAsset(desc, prefix, originGridX, originGridZ, 3.34f, 5.02f, 4.02f, 1.48f, p.roof, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Roof.FrontEave", originGridX, originGridZ, { 0.0f, 3.04f, 1.95f }, { 5.20f, 0.22f, 0.32f }, { 0.56f, 0.12f, 0.08f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Roof.LeftTrim", originGridX, originGridZ, { -2.54f, 3.10f, 0.0f }, { 0.16f, 0.30f, 3.84f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Roof.RightTrim", originGridX, originGridZ, { 2.54f, 3.10f, 0.0f }, { 0.16f, 0.30f, 3.84f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Chimney.Stack", originGridX, originGridZ, { -1.58f, 4.00f, -0.78f }, { 0.48f, 0.98f, 0.48f }, { 0.36f, 0.26f, 0.20f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Chimney.Cap", originGridX, originGridZ, { -1.58f, 4.54f, -0.78f }, { 0.66f, 0.16f, 0.66f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Door", originGridX, originGridZ, { 0.0f, 1.10f, 1.66f },
			{ IsekaiWorldUnits::MinimumDoorClearWidthMeters, IsekaiWorldUnits::MinimumDoorClearHeightMeters, 0.10f },
			{ 0.22f, 0.12f, 0.07f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Door.Handle", originGridX, originGridZ, { 0.34f, 1.08f, 1.74f }, { 0.08f, 0.08f, 0.06f }, p.warmLight);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Window.Left", originGridX, originGridZ, { -0.85f, 1.62f, 1.66f }, { 0.48f, 0.44f, 0.11f }, { 0.74f, 0.86f, 0.92f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Window.Right", originGridX, originGridZ, { 0.92f, 1.62f, 1.66f }, { 0.48f, 0.44f, 0.11f }, { 0.74f, 0.86f, 0.92f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Window.LeftFrame", originGridX, originGridZ, { -0.85f, 1.62f, 1.73f }, { 0.58f, 0.08f, 0.06f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Deck.Floor", originGridX, originGridZ, { 0.0f, 0.17f, 2.63f }, { 5.70f, 0.12f, 2.85f }, p.tavernDeck);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Deck.Step", originGridX, originGridZ, { 0.0f, 0.12f, 4.30f }, { 4.60f, 0.12f, 0.42f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Porch.Post.BackLeft", originGridX, originGridZ, { -2.58f, 1.35f, 2.03f }, { 0.24f, 2.40f, 0.24f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Porch.Post.BackRight", originGridX, originGridZ, { 2.58f, 1.35f, 2.03f }, { 0.24f, 2.40f, 0.24f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Porch.Post.FrontLeft", originGridX, originGridZ, { -2.58f, 1.20f, 4.21f }, { 0.22f, 2.10f, 0.22f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Porch.Post.FrontRight", originGridX, originGridZ, { 2.58f, 1.20f, 4.21f }, { 0.22f, 2.10f, 0.22f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Porch.Beam.Back", originGridX, originGridZ, { 0.0f, 2.48f, 2.03f }, { 5.45f, 0.20f, 0.24f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Porch.Beam.Front", originGridX, originGridZ, { 0.0f, 2.20f, 4.21f }, { 5.45f, 0.20f, 0.24f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Porch.Roof", originGridX, originGridZ, { 0.0f, 2.62f, 3.15f }, { 5.95f, 0.28f, 2.55f }, { 0.64f, 0.16f, 0.10f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Railing.Left", originGridX, originGridZ, { -2.60f, 0.78f, 3.25f }, { 0.18f, 0.56f, 1.52f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Railing.Right", originGridX, originGridZ, { 2.60f, 0.78f, 3.25f }, { 0.18f, 0.56f, 1.52f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Railing.FrontLeft", originGridX, originGridZ, { -1.48f, 0.78f, 4.25f }, { 1.56f, 0.52f, 0.18f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Railing.FrontRight", originGridX, originGridZ, { 1.52f, 0.78f, 4.25f }, { 1.56f, 0.52f, 0.18f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Sign.Panel", originGridX, originGridZ, { 0.0f, 2.36f, 1.87f }, { 2.15f, 0.58f, 0.16f }, { 0.50f, 0.22f, 0.10f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Sign.Mug.Body", originGridX, originGridZ, { -0.32f, 2.40f, 1.99f }, { 0.30f, 0.32f, 0.08f }, { 0.98f, 0.78f, 0.38f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Sign.Mug.Foam", originGridX, originGridZ, { -0.32f, 2.60f, 2.00f }, { 0.38f, 0.12f, 0.08f }, { 0.96f, 0.90f, 0.70f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Counter.Body", originGridX, originGridZ, { 0.0f, 0.46f, 2.19f }, { 2.45f, 0.72f, 0.66f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Counter.Top", originGridX, originGridZ, { 0.0f, 0.86f, 2.19f }, { 2.58f, 0.12f, 0.78f }, { 0.60f, 0.35f, 0.18f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "BackShelf", originGridX, originGridZ, { 1.45f, 1.28f, 1.47f }, { 0.82f, 1.20f, 0.20f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "BackShelf.BottleA", originGridX, originGridZ, { 1.26f, 1.92f, 1.63f }, { 0.16f, 0.34f, 0.12f }, { 0.24f, 0.62f, 0.42f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "BackShelf.BottleB", originGridX, originGridZ, { 1.58f, 1.86f, 1.63f }, { 0.14f, 0.28f, 0.12f }, { 0.58f, 0.36f, 0.78f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Floor.Rug", originGridX, originGridZ, { 0.0f, 0.26f, 3.87f }, { 2.30f, 0.04f, 0.78f }, { 0.62f, 0.18f, 0.12f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Table.Roadside", originGridX, originGridZ, { -1.65f, 0.50f, 3.30f }, { 1.10f, 0.22f, 0.82f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Table.Adventurer", originGridX, originGridZ, { 1.50f, 0.50f, 3.37f }, { 1.10f, 0.22f, 0.82f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Chair.Roadside.A", originGridX, originGridZ, { -2.28f, 0.30f, 3.30f }, { 0.36f, 0.40f, 0.36f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Chair.Roadside.B", originGridX, originGridZ, { -1.02f, 0.30f, 3.30f }, { 0.36f, 0.40f, 0.36f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Chair.Adventurer.A", originGridX, originGridZ, { 0.88f, 0.30f, 3.37f }, { 0.36f, 0.40f, 0.36f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Chair.Adventurer.B", originGridX, originGridZ, { 2.12f, 0.30f, 3.37f }, { 0.36f, 0.40f, 0.36f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Cup.Roadside", originGridX, originGridZ, { -1.58f, 0.72f, 3.39f }, { 0.16f, 0.20f, 0.16f }, { 0.98f, 0.78f, 0.38f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Cup.Adventurer", originGridX, originGridZ, { 1.58f, 0.72f, 3.47f }, { 0.16f, 0.20f, 0.16f }, { 0.98f, 0.78f, 0.38f, 1.0f });
		AddGreenfallCargoClusterVoxelAsset(desc, MakeIsekaiTownAssetPartName(prefix, "KegStack").c_str(),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridX, -2.15f),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridZ, 1.45f), p, p.leather);
		AddGreenfallStreetLanternVoxelAsset(desc, MakeIsekaiTownAssetPartName(prefix, "Lantern.Left").c_str(),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridX, -2.12f),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridZ, 4.02f), p);
		AddGreenfallStreetLanternVoxelAsset(desc, MakeIsekaiTownAssetPartName(prefix, "Lantern.Right").c_str(),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridX, 1.92f),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridZ, 4.02f), p);
	}

	void AddGreenfallGuildVoxelModelAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		float originGridX,
		float originGridZ,
		const IsekaiTownVoxelAssetPalette& p) {
		AddIsekaiTownVoxelAssetSolidBox(desc, prefix, "Body.Hall", originGridX, originGridZ, { 0.0f, 1.70f, 0.0f }, { 5.80f, 3.40f, 4.20f }, { 0.45f, 0.42f, 0.38f, 1.0f });
		AddIsekaiTownGabledRoofAsset(desc, prefix, originGridX, originGridZ, 3.86f, 6.58f, 5.04f, 1.62f, { 0.34f, 0.18f, 0.14f, 1.0f }, p.guildTrim);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Door", originGridX, originGridZ, { 0.0f, 1.10f, 2.16f },
			{ IsekaiWorldUnits::MinimumDoorClearWidthMeters, IsekaiWorldUnits::MinimumDoorClearHeightMeters, 0.12f },
			{ 0.20f, 0.12f, 0.07f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Courtyard.StoneFloor", originGridX, originGridZ, { -0.05f, 0.18f, 3.71f }, { 6.00f, 0.12f, 2.65f }, p.guildStone);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Courtyard.Step", originGridX, originGridZ, { -0.05f, 0.14f, 5.19f }, { 4.80f, 0.12f, 0.38f }, p.guildTrim);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Entry.Pillar.Left", originGridX, originGridZ, { -2.75f, 1.36f, 3.03f }, { 0.36f, 2.40f, 0.36f }, p.guildTrim);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Entry.Pillar.Right", originGridX, originGridZ, { 2.65f, 1.36f, 3.03f }, { 0.36f, 2.40f, 0.36f }, p.guildTrim);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Entry.Header", originGridX, originGridZ, { -0.05f, 2.48f, 3.05f }, { 5.76f, 0.28f, 0.30f }, p.guildTrim);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Entry.Awning", originGridX, originGridZ, { -0.05f, 2.70f, 3.95f }, { 6.18f, 0.24f, 1.95f }, { 0.36f, 0.24f, 0.18f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Banner.Left", originGridX, originGridZ, { -2.36f, 1.62f, 3.63f }, { 0.18f, 1.36f, 0.10f }, p.blueBanner);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Banner.Right", originGridX, originGridZ, { 2.26f, 1.62f, 3.63f }, { 0.18f, 1.36f, 0.10f }, p.blueBanner);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Banner.Left.Trim", originGridX, originGridZ, { -2.36f, 2.34f, 3.65f }, { 0.28f, 0.12f, 0.12f }, { 0.78f, 0.72f, 0.38f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Banner.Right.Trim", originGridX, originGridZ, { 2.26f, 2.34f, 3.65f }, { 0.28f, 0.12f, 0.12f }, { 0.78f, 0.72f, 0.38f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Sign.Panel", originGridX, originGridZ, { 0.0f, 2.64f, 3.01f }, { 2.55f, 0.58f, 0.16f }, { 0.26f, 0.28f, 0.38f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Sign.Emblem.Center", originGridX, originGridZ, { 0.0f, 2.66f, 3.13f }, { 0.22f, 0.46f, 0.08f }, { 0.74f, 0.82f, 0.95f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Sign.Emblem.Cross", originGridX, originGridZ, { 0.0f, 2.66f, 3.14f }, { 0.56f, 0.12f, 0.08f }, { 0.74f, 0.82f, 0.95f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Seal.CrestBase", originGridX, originGridZ, { -0.04f, 1.58f, 3.49f }, { 0.42f, 0.46f, 0.08f }, { 0.72f, 0.68f, 0.42f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "ReceptionCounter", originGridX, originGridZ, { -0.05f, 0.48f, 3.33f }, { 2.50f, 0.74f, 0.70f }, { 0.42f, 0.35f, 0.29f, 1.0f });
		AddGreenfallNoticeBoardVoxelAsset(desc, MakeIsekaiTownAssetPartName(prefix, "ReportBoard").c_str(),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridX, 1.75f),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridZ, 3.13f), p,
			{ 0.85f, 0.45f, 0.24f, 1.0f }, { 0.34f, 0.62f, 0.92f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Map.Table", originGridX, originGridZ, { -1.90f, 0.48f, 3.41f }, { 1.28f, 0.22f, 0.92f }, p.wood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Map.Paper", originGridX, originGridZ, { -1.90f, 0.64f, 3.41f }, { 0.96f, 0.05f, 0.64f }, p.parchment);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Map.Marker.Road", originGridX, originGridZ, { -1.72f, 0.72f, 3.47f }, { 0.14f, 0.08f, 0.38f }, { 0.86f, 0.32f, 0.20f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Map.Marker.Forest", originGridX, originGridZ, { -2.08f, 0.72f, 3.33f }, { 0.32f, 0.08f, 0.16f }, { 0.22f, 0.62f, 0.30f, 1.0f });
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Papers.StackA", originGridX, originGridZ, { 0.68f, 0.88f, 3.33f }, { 0.42f, 0.08f, 0.30f }, p.parchment);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "Papers.StackB", originGridX, originGridZ, { -0.62f, 0.88f, 3.33f }, { 0.36f, 0.08f, 0.28f }, p.parchment);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "WeaponRack.Post", originGridX, originGridZ, { 2.68f, 0.82f, 4.73f }, { 0.14f, 1.18f, 0.14f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "WeaponRack.Cross", originGridX, originGridZ, { 2.68f, 1.20f, 4.73f }, { 0.82f, 0.10f, 0.10f }, p.darkWood);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "WeaponRack.SwordA", originGridX, originGridZ, { 2.46f, 0.96f, 4.89f }, { 0.08f, 0.84f, 0.08f }, p.metal);
		AddIsekaiTownVoxelAssetBox(desc, prefix, "WeaponRack.SwordB", originGridX, originGridZ, { 2.86f, 0.96f, 4.89f }, { 0.08f, 0.84f, 0.08f }, p.metal);
		AddGreenfallStreetLanternVoxelAsset(desc, MakeIsekaiTownAssetPartName(prefix, "Lantern.Left").c_str(),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridX, -3.36f),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridZ, 4.92f), p);
		AddGreenfallStreetLanternVoxelAsset(desc, MakeIsekaiTownAssetPartName(prefix, "Lantern.Right").c_str(),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridX, 2.74f),
			IsekaiSandboxScale::OffsetAnchorGridByMeters(originGridZ, 4.92f), p);
	}

	// AI_NAV_MODULAR_ENVIRONMENT_ASSET_KIT
	// Scene dressing stays in the static world layer. These helpers build reusable,
	// named silhouettes from the runtime primitive library while collision remains a
	// small set of explicit proxies. The kit is shared by Greenfall, Wild Forest,
	// Old Ruins, Encounter Test and the model inspection gallery.
	constexpr float kIsekaiPi = 3.14159265f;

	DirectX::XMFLOAT3 IsekaiEnvironmentOffset(
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT3& localPosition) {
		return {
			origin.x + localPosition.x,
			origin.y + localPosition.y,
			origin.z + localPosition.z
		};
	}

	std::string MakeIsekaiEnvironmentPartName(const char* prefix, const char* suffix) {
		std::string name = prefix && prefix[0] ? prefix : "Isekai.Environment.Asset";
		name += ".";
		name += suffix && suffix[0] ? suffix : "Part";
		return name;
	}

	void AddIsekaiEnvironmentPart(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const char* suffix,
		PrimitiveMeshKind kind,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT3& localPosition,
		const DirectX::XMFLOAT3& scale,
		const DirectX::XMFLOAT3& rotation,
		const DirectX::XMFLOAT4& color) {
		const std::string name = MakeIsekaiEnvironmentPartName(prefix, suffix);
		AddIsekaiVisualPrimitiveRotated(
			desc,
			name.c_str(),
			kind,
			IsekaiEnvironmentOffset(origin, localPosition),
			scale,
			rotation,
			color);
	}

	void AddIsekaiEnvironmentPart(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const char* suffix,
		PrimitiveMeshKind kind,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT3& localPosition,
		const DirectX::XMFLOAT3& scale,
		const DirectX::XMFLOAT4& color) {
		AddIsekaiEnvironmentPart(
			desc, prefix, suffix, kind, origin, localPosition, scale,
			{ 0.0f, 0.0f, 0.0f }, color);
	}

	void AddIsekaiEnvironmentCylinderBetween(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const char* suffix,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT3& localStart,
		const DirectX::XMFLOAT3& localEnd,
		float diameter,
		const DirectX::XMFLOAT4& color) {
		const float dx = localEnd.x - localStart.x;
		const float dy = localEnd.y - localStart.y;
		const float dz = localEnd.z - localStart.z;
		const float length = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (length <= 0.0001f) {
			return;
		}
		const float horizontalLength = std::sqrt(dx * dx + dz * dz);
		const float normalizedY = (std::max)(-1.0f, (std::min)(dy / length, 1.0f));
		const float tiltFromUp = std::acos(normalizedY);
		// DirectXMath uses a left-handed global roll -> pitch -> yaw sequence.
		// With pitch=0, local +Y maps to
		// (-sin(roll)*cos(yaw), cos(roll), sin(roll)*sin(yaw)).
		const float yaw = horizontalLength > 0.0001f ? std::atan2(-dz, dx) : 0.0f;
		const DirectX::XMFLOAT3 midpoint = {
			(localStart.x + localEnd.x) * 0.5f,
			(localStart.y + localEnd.y) * 0.5f,
			(localStart.z + localEnd.z) * 0.5f
		};
		AddIsekaiEnvironmentPart(
			desc, prefix, suffix, PrimitiveMeshKind::Cylinder, origin, midpoint,
			{ diameter, length, diameter }, { 0.0f, yaw, -tiltFromUp }, color);
	}

	void AddIsekaiEnvironmentCollider(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT3& localPosition,
		const DirectX::XMFLOAT3& scale,
		PhysicsColliderRole role = PhysicsColliderRole::Wall) {
		const std::string name = MakeIsekaiEnvironmentPartName(prefix, "Collision");
		AddIsekaiColliderProxy(desc, name.c_str(), IsekaiEnvironmentOffset(origin, localPosition), scale, role);
	}

	void AddIsekaiGabledRoofAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		float centerY,
		float width,
		float depth,
		float height,
		const DirectX::XMFLOAT4& roofColor,
		const DirectX::XMFLOAT4& ridgeColor) {
		const float halfWidth = width * 0.25f;
		AddIsekaiEnvironmentPart(desc, prefix, "Roof.LeftSlope", PrimitiveMeshKind::Wedge,
			origin, { -halfWidth, centerY, 0.0f }, { width * 0.52f, height, depth },
			{ 0.0f, kIsekaiPi, 0.0f }, roofColor);
		AddIsekaiEnvironmentPart(desc, prefix, "Roof.RightSlope", PrimitiveMeshKind::Wedge,
			origin, { halfWidth, centerY, 0.0f }, { width * 0.52f, height, depth }, roofColor);
		AddIsekaiEnvironmentPart(desc, prefix, "Roof.Ridge", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, centerY + height * 0.48f, 0.0f }, { 0.18f, depth + 0.18f, 0.18f },
			{ kIsekaiPi * 0.5f, 0.0f, 0.0f }, ridgeColor);
	}

	void AddIsekaiVillageHouseAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT4& wallColor,
		const DirectX::XMFLOAT4& timberColor,
		const DirectX::XMFLOAT4& roofColor,
		const DirectX::XMFLOAT4& accentColor,
		bool sideDoor) {
		const DirectX::XMFLOAT4 stone = { 0.44f, 0.45f, 0.43f, 1.0f };
		const DirectX::XMFLOAT4 glass = { 0.58f, 0.82f, 0.90f, 1.0f };
		const DirectX::XMFLOAT4 warm = { 1.0f, 0.68f, 0.24f, 1.0f };
		AddIsekaiEnvironmentCollider(desc, prefix, origin, { 0.0f, 1.75f, 0.0f }, { 6.80f, 3.50f, 5.40f });
		AddIsekaiEnvironmentPart(desc, prefix, "Foundation", PrimitiveMeshKind::Cube,
			origin, { 0.0f, 0.28f, 0.0f }, { 7.30f, 0.56f, 5.90f }, stone);
		AddIsekaiEnvironmentPart(desc, prefix, "Wall.Core", PrimitiveMeshKind::Cube,
			origin, { 0.0f, 1.92f, 0.0f }, { 6.80f, 3.28f, 5.40f }, wallColor);
		for (int side = -1; side <= 1; side += 2) {
			const float x = 3.18f * static_cast<float>(side);
			const std::string post = std::string("Frame.Post.") + (side < 0 ? "Left" : "Right");
			AddIsekaiEnvironmentPart(desc, prefix, post.c_str(), PrimitiveMeshKind::Cube,
				origin, { x, 1.96f, 2.74f }, { 0.24f, 3.42f, 0.22f }, timberColor);
			const std::string window = std::string("Window.") + (side < 0 ? "Left" : "Right");
			AddIsekaiEnvironmentPart(desc, prefix, window.c_str(), PrimitiveMeshKind::Cube,
				origin, { 1.68f * static_cast<float>(side), 2.10f, 2.74f }, { 1.00f, 0.86f, 0.10f }, glass);
			AddIsekaiEnvironmentPart(desc, prefix, (window + ".CrossV").c_str(), PrimitiveMeshKind::Cube,
				origin, { 1.68f * static_cast<float>(side), 2.10f, 2.81f }, { 0.10f, 0.96f, 0.08f }, timberColor);
			AddIsekaiEnvironmentPart(desc, prefix, (window + ".CrossH").c_str(), PrimitiveMeshKind::Cube,
				origin, { 1.68f * static_cast<float>(side), 2.10f, 2.82f }, { 1.08f, 0.10f, 0.08f }, timberColor);
			AddIsekaiEnvironmentPart(desc, prefix, (window + ".Glow").c_str(), PrimitiveMeshKind::Octahedron,
				origin, { 1.68f * static_cast<float>(side), 2.10f, 2.88f }, { 0.18f, 0.18f, 0.08f }, warm);
		}
		AddIsekaiEnvironmentPart(desc, prefix, "Frame.CrossLow", PrimitiveMeshKind::Cube,
			origin, { 0.0f, 0.92f, 2.76f }, { 6.54f, 0.20f, 0.18f }, timberColor);
		AddIsekaiEnvironmentPart(desc, prefix, "Frame.CrossHigh", PrimitiveMeshKind::Cube,
			origin, { 0.0f, 3.18f, 2.76f }, { 6.54f, 0.22f, 0.18f }, timberColor);
		AddIsekaiEnvironmentPart(desc, prefix, "Frame.CenterLeft", PrimitiveMeshKind::Cube,
			origin, { -0.78f, 2.02f, 2.77f }, { 0.20f, 2.18f, 0.18f }, timberColor);
		AddIsekaiEnvironmentPart(desc, prefix, "Frame.CenterRight", PrimitiveMeshKind::Cube,
			origin, { 0.78f, 2.02f, 2.77f }, { 0.20f, 2.18f, 0.18f }, timberColor);
		AddIsekaiEnvironmentPart(desc, prefix, "Frame.BraceLeft", PrimitiveMeshKind::Cube,
			origin, { -2.35f, 2.08f, 2.80f }, { 0.18f, 2.20f, 0.16f }, { 0.0f, 0.0f, -0.72f }, timberColor);
		AddIsekaiEnvironmentPart(desc, prefix, "Frame.BraceRight", PrimitiveMeshKind::Cube,
			origin, { 2.35f, 2.08f, 2.80f }, { 0.18f, 2.20f, 0.16f }, { 0.0f, 0.0f, 0.72f }, timberColor);
		const float doorX = sideDoor ? 2.36f : 0.0f;
		AddIsekaiEnvironmentPart(desc, prefix, "Door", PrimitiveMeshKind::Cube,
			origin, { doorX, 1.15f, 2.79f }, { 1.15f, 2.12f, 0.18f }, timberColor);
		AddIsekaiEnvironmentPart(desc, prefix, "Door.Arch", PrimitiveMeshKind::Cylinder,
			origin, { doorX, 2.20f, 2.79f }, { 1.16f, 0.20f, 0.18f },
			{ kIsekaiPi * 0.5f, 0.0f, 0.0f }, accentColor);
		AddIsekaiEnvironmentPart(desc, prefix, "Door.Handle", PrimitiveMeshKind::Octahedron,
			origin, { doorX + 0.36f, 1.20f, 2.94f }, { 0.14f, 0.14f, 0.10f }, warm);
		AddIsekaiGabledRoofAsset(desc, prefix, origin, 4.22f, 7.70f, 6.45f, 1.72f, roofColor, timberColor);
		AddIsekaiEnvironmentPart(desc, prefix, "Chimney", PrimitiveMeshKind::Cube,
			origin, { -2.18f, 4.72f, -1.14f }, { 0.60f, 2.20f, 0.62f }, stone);
		AddIsekaiEnvironmentPart(desc, prefix, "Chimney.Cap", PrimitiveMeshKind::Cube,
			origin, { -2.18f, 5.88f, -1.14f }, { 0.82f, 0.18f, 0.84f }, timberColor);
		AddIsekaiEnvironmentPart(desc, prefix, "FlowerBox", PrimitiveMeshKind::Cube,
			origin, { -1.68f, 1.48f, 2.94f }, { 1.20f, 0.24f, 0.34f }, timberColor);
		for (int flower = -1; flower <= 1; ++flower) {
			char suffix[64] = {};
			std::snprintf(suffix, sizeof(suffix), "Flower.%02d", flower + 1);
			AddIsekaiEnvironmentPart(desc, prefix, suffix, PrimitiveMeshKind::Octahedron,
				origin, { -1.68f + 0.34f * static_cast<float>(flower), 1.72f, 2.98f }, { 0.22f, 0.28f, 0.20f }, accentColor);
		}
	}

	void AddIsekaiTreeAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT4& bark,
		const DirectX::XMFLOAT4& leaf,
		const DirectX::XMFLOAT4& leafShade,
		int variant = 0) {
		const float sway = variant % 2 == 0 ? 0.08f : -0.10f;
		AddIsekaiEnvironmentCollider(desc, prefix, origin, { 0.0f, 1.38f, 0.0f }, { 0.70f, 2.76f, 0.70f });
		AddIsekaiEnvironmentPart(desc, prefix, "Trunk", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, 1.48f, 0.0f }, { 0.68f, 2.96f, 0.68f }, { 0.0f, 0.0f, sway }, bark);
		AddIsekaiEnvironmentPart(desc, prefix, "Trunk.Base", PrimitiveMeshKind::Cylinder,
			origin, { -0.04f, 0.35f, 0.0f }, { 0.92f, 0.70f, 0.92f }, bark);
		for (int root = 0; root < 4; ++root) {
			const float angle = static_cast<float>(root) * kIsekaiPi * 0.5f + 0.22f * static_cast<float>(variant);
			char suffix[48] = {};
			std::snprintf(suffix, sizeof(suffix), "Root.%02d", root);
			AddIsekaiEnvironmentPart(desc, prefix, suffix, PrimitiveMeshKind::Wedge,
				origin, { std::cos(angle) * 0.48f, 0.18f, std::sin(angle) * 0.48f }, { 0.86f, 0.28f, 0.34f },
				{ 0.0f, -angle, 0.0f }, bark);
		}
		AddIsekaiEnvironmentCylinderBetween(desc, prefix, "Branch.Left", origin,
			{ -0.10f, 2.26f, 0.02f }, { -1.24f, 3.42f, 0.24f }, 0.30f, bark);
		AddIsekaiEnvironmentCylinderBetween(desc, prefix, "Branch.Right", origin,
			{ 0.12f, 2.52f, -0.04f }, { 1.28f, 3.78f, -0.30f }, 0.28f, bark);
		AddIsekaiEnvironmentCylinderBetween(desc, prefix, "Branch.Back", origin,
			{ 0.02f, 2.70f, -0.08f }, { 0.32f, 3.84f, -1.08f }, 0.24f, bark);
		AddIsekaiEnvironmentPart(desc, prefix, "Crown.Core", PrimitiveMeshKind::Sphere,
			origin, { 0.0f, 3.62f, 0.0f }, { 2.32f, 1.62f, 2.10f }, leaf);
		AddIsekaiEnvironmentPart(desc, prefix, "Crown.Left", PrimitiveMeshKind::Sphere,
			origin, { -0.98f, 3.58f, 0.22f }, { 1.52f, 1.28f, 1.48f }, leafShade);
		AddIsekaiEnvironmentPart(desc, prefix, "Crown.Right", PrimitiveMeshKind::Sphere,
			origin, { 0.96f, 3.76f, -0.14f }, { 1.58f, 1.34f, 1.46f }, leaf);
		AddIsekaiEnvironmentPart(desc, prefix, "Crown.Back", PrimitiveMeshKind::Sphere,
			origin, { 0.18f, 3.72f, -0.88f }, { 1.56f, 1.32f, 1.42f }, leafShade);
		AddIsekaiEnvironmentPart(desc, prefix, "Crown.Top", PrimitiveMeshKind::Sphere,
			origin, { 0.08f, 4.42f, 0.02f }, { 1.44f, 1.26f, 1.40f }, leafShade);
	}

	void AddIsekaiRockClusterAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT4& stone,
		const DirectX::XMFLOAT4& moss,
		float scaleMultiplier = 1.0f) {
		AddIsekaiEnvironmentPart(desc, prefix, "Boulder.Main", PrimitiveMeshKind::Octahedron,
			origin, { 0.0f, 0.42f * scaleMultiplier, 0.0f }, { 1.30f, 0.86f, 1.06f },
			{ 0.12f, 0.34f, -0.08f }, stone);
		AddIsekaiEnvironmentPart(desc, prefix, "Boulder.Side", PrimitiveMeshKind::Octahedron,
			origin, { 0.62f * scaleMultiplier, 0.25f * scaleMultiplier, 0.22f * scaleMultiplier }, { 0.72f, 0.52f, 0.64f },
			{ -0.16f, -0.22f, 0.10f }, IsekaiTownVoxelTint(stone, 0.78f));
		AddIsekaiEnvironmentPart(desc, prefix, "Moss", PrimitiveMeshKind::Wedge,
			origin, { -0.16f * scaleMultiplier, 0.76f * scaleMultiplier, -0.10f * scaleMultiplier }, { 0.88f, 0.16f, 0.74f },
			{ 0.0f, 0.36f, 0.08f }, moss);
	}

	void AddIsekaiSupplyCrateAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT4& wood,
		const DirectX::XMFLOAT4& trim,
		bool collision = true,
		bool includeLidAndLock = true) {
		if (collision) {
			AddIsekaiEnvironmentCollider(desc, prefix, origin, { 0.0f, 0.56f, 0.0f }, { 1.32f, 1.12f, 1.12f });
		}
		AddIsekaiEnvironmentPart(desc, prefix, "Body", PrimitiveMeshKind::Cube,
			origin, { 0.0f, 0.56f, 0.0f }, { 1.24f, 1.02f, 1.02f }, wood);
		if (includeLidAndLock) {
			AddIsekaiEnvironmentPart(desc, prefix, "Lid", PrimitiveMeshKind::Cube,
				origin, { 0.0f, 1.12f, 0.0f }, { 1.38f, 0.14f, 1.16f }, IsekaiTownVoxelTint(wood, 1.15f));
		}
		AddIsekaiEnvironmentPart(desc, prefix, "Band.Low", PrimitiveMeshKind::Cube,
			origin, { 0.0f, 0.22f, -0.55f }, { 1.38f, 0.14f, 0.10f }, trim);
		AddIsekaiEnvironmentPart(desc, prefix, "Band.High", PrimitiveMeshKind::Cube,
			origin, { 0.0f, 0.92f, -0.55f }, { 1.38f, 0.14f, 0.10f }, trim);
		AddIsekaiEnvironmentPart(desc, prefix, "Brace.A", PrimitiveMeshKind::Cube,
			origin, { 0.0f, 0.57f, -0.62f }, { 0.12f, 1.02f, 0.08f }, { 0.0f, 0.0f, 0.78f }, trim);
		AddIsekaiEnvironmentPart(desc, prefix, "Brace.B", PrimitiveMeshKind::Cube,
			origin, { 0.0f, 0.57f, -0.63f }, { 0.12f, 1.02f, 0.08f }, { 0.0f, 0.0f, -0.78f }, trim);
		if (includeLidAndLock) {
			AddIsekaiEnvironmentPart(desc, prefix, "Lock", PrimitiveMeshKind::Octahedron,
				origin, { 0.0f, 0.57f, -0.69f }, { 0.24f, 0.28f, 0.10f }, { 0.78f, 0.66f, 0.28f, 1.0f });
		}
	}

	void AddIsekaiCampfireAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT4& stone,
		const DirectX::XMFLOAT4& wood,
		const DirectX::XMFLOAT4& flame) {
		for (int i = 0; i < 8; ++i) {
			const float angle = static_cast<float>(i) * kIsekaiPi * 0.25f;
			char suffix[48] = {};
			std::snprintf(suffix, sizeof(suffix), "Stone.%02d", i);
			AddIsekaiEnvironmentPart(desc, prefix, suffix, PrimitiveMeshKind::Octahedron,
				origin, { std::cos(angle) * 0.64f, 0.18f, std::sin(angle) * 0.64f }, { 0.42f, 0.28f, 0.36f },
				{ 0.0f, angle, 0.0f }, (i & 1) ? stone : IsekaiTownVoxelTint(stone, 0.78f));
		}
		AddIsekaiEnvironmentPart(desc, prefix, "Log.A", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, 0.34f, 0.0f }, { 0.24f, 1.52f, 0.24f }, { 0.0f, 0.0f, kIsekaiPi * 0.5f }, wood);
		AddIsekaiEnvironmentPart(desc, prefix, "Log.B", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, 0.38f, 0.0f }, { 0.24f, 1.52f, 0.24f }, { kIsekaiPi * 0.5f, 0.0f, 0.0f }, wood);
		AddIsekaiEnvironmentPart(desc, prefix, "Ember", PrimitiveMeshKind::Octahedron,
			origin, { 0.0f, 0.54f, 0.0f }, { 0.62f, 0.48f, 0.60f }, { 1.0f, 0.22f, 0.04f, 1.0f });
		AddIsekaiEnvironmentPart(desc, prefix, "Flame.Outer", PrimitiveMeshKind::Cone,
			origin, { 0.0f, 0.92f, 0.0f }, { 0.72f, 1.24f, 0.72f }, flame);
		AddIsekaiEnvironmentPart(desc, prefix, "Flame.Inner", PrimitiveMeshKind::Octahedron,
			origin, { -0.08f, 0.90f, -0.08f }, { 0.34f, 0.76f, 0.34f }, { 1.0f, 0.82f, 0.24f, 1.0f });
	}

	void AddIsekaiTrailKitchenAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT4& wood,
		const DirectX::XMFLOAT4& iron,
		const DirectX::XMFLOAT4& herb) {
		// A connected, metre-scale Y-up silhouette: all three tripod feet meet the
		// ground and converge above the hanging pot; the chain reaches the rim.
		AddIsekaiEnvironmentCylinderBetween(desc, prefix, "Tripod.Left", origin,
			{ -0.72f, 0.04f, 0.28f }, { 0.0f, 2.15f, 0.0f }, 0.13f, wood);
		AddIsekaiEnvironmentCylinderBetween(desc, prefix, "Tripod.Right", origin,
			{ 0.72f, 0.04f, 0.28f }, { 0.0f, 2.15f, 0.0f }, 0.13f, wood);
		AddIsekaiEnvironmentCylinderBetween(desc, prefix, "Tripod.Back", origin,
			{ 0.0f, 0.04f, -0.72f }, { 0.0f, 2.15f, 0.0f }, 0.13f, wood);
		AddIsekaiEnvironmentPart(desc, prefix, "Tripod.Lashing", PrimitiveMeshKind::Octahedron,
			origin, { 0.0f, 2.13f, 0.0f }, { 0.28f, 0.22f, 0.28f }, { 0.70f, 0.52f, 0.25f, 1.0f });
		AddIsekaiEnvironmentPart(desc, prefix, "Chain", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, 1.65f, 0.0f }, { 0.07f, 0.86f, 0.07f }, iron);
		AddIsekaiEnvironmentPart(desc, prefix, "Pot.Body", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, 1.02f, 0.0f }, { 0.90f, 0.54f, 0.90f }, iron);
		AddIsekaiEnvironmentPart(desc, prefix, "Pot.Rim", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, 1.32f, 0.0f }, { 1.02f, 0.12f, 1.02f }, IsekaiTownVoxelTint(iron, 1.22f));
		AddIsekaiEnvironmentPart(desc, prefix, "Pot.Stew", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, 1.40f, 0.0f }, { 0.82f, 0.06f, 0.82f }, { 0.52f, 0.30f, 0.12f, 1.0f });
		AddIsekaiEnvironmentPart(desc, prefix, "Pot.HerbA", PrimitiveMeshKind::Wedge,
			origin, { -0.22f, 1.46f, 0.10f }, { 0.24f, 0.07f, 0.12f }, herb);
		AddIsekaiEnvironmentPart(desc, prefix, "Pot.HerbB", PrimitiveMeshKind::Wedge,
			origin, { 0.26f, 1.46f, -0.12f }, { 0.20f, 0.07f, 0.10f }, IsekaiTownVoxelTint(herb, 1.18f));
		for (int i = 0; i < 6; ++i) {
			const float angle = static_cast<float>(i) * kIsekaiPi / 3.0f;
			char suffix[48] = {};
			std::snprintf(suffix, sizeof(suffix), "Hearth.Stone.%02d", i);
			AddIsekaiEnvironmentPart(desc, prefix, suffix, PrimitiveMeshKind::Octahedron,
				origin, { std::cos(angle) * 0.43f, 0.14f, std::sin(angle) * 0.43f },
				{ 0.30f, 0.22f, 0.26f }, (i & 1) ? iron : IsekaiTownVoxelTint(iron, 0.76f));
		}
		AddIsekaiEnvironmentPart(desc, prefix, "Hearth.LogA", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, 0.23f, 0.0f }, { 0.14f, 0.86f, 0.14f },
			{ 0.0f, 0.0f, kIsekaiPi * 0.5f }, wood);
		AddIsekaiEnvironmentPart(desc, prefix, "Hearth.LogB", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, 0.25f, 0.0f }, { 0.14f, 0.86f, 0.14f },
			{ kIsekaiPi * 0.5f, 0.0f, 0.0f }, IsekaiTownVoxelTint(wood, 0.82f));
		AddIsekaiEnvironmentPart(desc, prefix, "Hearth.Ember", PrimitiveMeshKind::Octahedron,
			origin, { 0.0f, 0.34f, 0.0f }, { 0.44f, 0.28f, 0.42f }, { 1.0f, 0.24f, 0.04f, 1.0f });
		AddIsekaiEnvironmentPart(desc, prefix, "Hearth.Flame", PrimitiveMeshKind::Cone,
			origin, { 0.0f, 0.52f, 0.0f }, { 0.42f, 0.52f, 0.42f }, { 1.0f, 0.62f, 0.10f, 1.0f });
		AddIsekaiEnvironmentPart(desc, prefix, "Table.Top", PrimitiveMeshKind::Cube,
			origin, { 1.35f, 0.92f, 0.05f }, { 1.45f, 0.16f, 0.78f }, IsekaiTownVoxelTint(wood, 1.12f));
		for (int x = -1; x <= 1; x += 2) {
			for (int z = -1; z <= 1; z += 2) {
				char suffix[48] = {};
				std::snprintf(suffix, sizeof(suffix), "Table.Leg.%d.%d", x, z);
				AddIsekaiEnvironmentPart(desc, prefix, suffix, PrimitiveMeshKind::Cube,
					origin, { 1.35f + x * 0.56f, 0.44f, 0.05f + z * 0.25f },
					{ 0.16f, 0.88f, 0.16f }, wood);
			}
		}
		AddIsekaiEnvironmentPart(desc, prefix, "Table.Board", PrimitiveMeshKind::Cube,
			origin, { 1.34f, 1.04f, 0.05f }, { 0.70f, 0.06f, 0.52f }, { 0.76f, 0.60f, 0.34f, 1.0f });
		AddIsekaiEnvironmentPart(desc, prefix, "Table.HerbBundle", PrimitiveMeshKind::Wedge,
			origin, { 1.72f, 1.13f, 0.02f }, { 0.42f, 0.14f, 0.24f }, herb);
	}

	void AddIsekaiFenceRunAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		float length,
		bool alongX,
		const DirectX::XMFLOAT4& wood,
		bool collision) {
		const int segmentCount = (std::max)(2, static_cast<int>(std::ceil(length / 2.60f)));
		const float step = length / static_cast<float>(segmentCount);
		if (collision) {
			AddIsekaiEnvironmentCollider(desc, prefix, origin, { 0.0f, 0.78f, 0.0f },
				alongX ? DirectX::XMFLOAT3{ length, 1.56f, 0.34f } : DirectX::XMFLOAT3{ 0.34f, 1.56f, length });
		}
		for (int i = 0; i <= segmentCount; ++i) {
			const float offset = -length * 0.5f + step * static_cast<float>(i);
			char post[64] = {};
			std::snprintf(post, sizeof(post), "Post.%03d", i);
			AddIsekaiEnvironmentPart(desc, prefix, post, PrimitiveMeshKind::Cylinder, origin,
				alongX ? DirectX::XMFLOAT3{ offset, 0.78f, 0.0f } : DirectX::XMFLOAT3{ 0.0f, 0.78f, offset },
				{ 0.24f, 1.56f, 0.24f }, wood);
			char cap[64] = {};
			std::snprintf(cap, sizeof(cap), "PostCap.%03d", i);
			AddIsekaiEnvironmentPart(desc, prefix, cap, PrimitiveMeshKind::Pyramid, origin,
				alongX ? DirectX::XMFLOAT3{ offset, 1.68f, 0.0f } : DirectX::XMFLOAT3{ 0.0f, 1.68f, offset },
				{ 0.34f, 0.34f, 0.34f }, IsekaiTownVoxelTint(wood, 0.72f));
			if (i == segmentCount) {
				continue;
			}
			for (int rail = 0; rail < 2; ++rail) {
				char suffix[64] = {};
				std::snprintf(suffix, sizeof(suffix), "Rail.%02d.%03d", rail, i);
				const float railOffset = offset + step * 0.5f;
				AddIsekaiEnvironmentPart(desc, prefix, suffix, PrimitiveMeshKind::Cube, origin,
					alongX ? DirectX::XMFLOAT3{ railOffset, 0.62f + rail * 0.58f, 0.0f } : DirectX::XMFLOAT3{ 0.0f, 0.62f + rail * 0.58f, railOffset },
					alongX ? DirectX::XMFLOAT3{ step + 0.08f, 0.16f, 0.16f } : DirectX::XMFLOAT3{ 0.16f, 0.16f, step + 0.08f },
					{ 0.0f, 0.0f, (rail == 0 ? 0.04f : -0.035f) }, IsekaiTownVoxelTint(wood, rail == 0 ? 0.86f : 1.08f));
			}
		}
	}

	void AddIsekaiCropRowAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT4& soil,
		const DirectX::XMFLOAT4& leaf,
		const DirectX::XMFLOAT4& grain) {
		AddIsekaiEnvironmentPart(desc, prefix, "Soil", PrimitiveMeshKind::Wedge,
			origin, { 0.0f, 0.12f, 0.0f }, { 0.72f, 0.22f, 3.20f }, soil);
		for (int i = 0; i < 7; ++i) {
			const float z = -1.36f + static_cast<float>(i) * 0.45f;
			char stem[64] = {};
			std::snprintf(stem, sizeof(stem), "Crop.%02d.Stem", i);
			AddIsekaiEnvironmentPart(desc, prefix, stem, PrimitiveMeshKind::Cylinder,
				origin, { 0.0f, 0.48f, z }, { 0.07f, 0.68f, 0.07f }, leaf);
			char head[64] = {};
			std::snprintf(head, sizeof(head), "Crop.%02d.Head", i);
			AddIsekaiEnvironmentPart(desc, prefix, head, PrimitiveMeshKind::Octahedron,
				origin, { 0.0f, 0.88f, z }, { 0.22f, 0.34f, 0.18f }, grain);
		}
	}

	void AddIsekaiHerbPatchAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT4& leaf,
		const DirectX::XMFLOAT4& bloom) {
		for (int i = 0; i < 5; ++i) {
			const float angle = static_cast<float>(i) * 1.31f;
			const float radius = i == 0 ? 0.0f : 0.24f + 0.06f * static_cast<float>(i & 1);
			const DirectX::XMFLOAT3 plant = { std::cos(angle) * radius, 0.0f, std::sin(angle) * radius };
			char stem[64] = {};
			std::snprintf(stem, sizeof(stem), "Plant.%02d.Stem", i);
			AddIsekaiEnvironmentPart(desc, prefix, stem, PrimitiveMeshKind::Cylinder,
				origin, { plant.x, 0.20f + 0.035f * static_cast<float>(i), plant.z }, { 0.045f, 0.36f, 0.045f }, leaf);
			for (int side = -1; side <= 1; side += 2) {
				char leafName[64] = {};
				std::snprintf(leafName, sizeof(leafName), "Plant.%02d.Leaf.%s", i, side < 0 ? "L" : "R");
				AddIsekaiEnvironmentPart(desc, prefix, leafName, PrimitiveMeshKind::Wedge,
					origin, { plant.x + 0.10f * static_cast<float>(side), 0.18f, plant.z }, { 0.22f, 0.10f, 0.14f },
					{ 0.0f, angle, side < 0 ? -0.28f : 0.28f }, leaf);
			}
			char flower[64] = {};
			std::snprintf(flower, sizeof(flower), "Plant.%02d.Bloom", i);
			AddIsekaiEnvironmentPart(desc, prefix, flower, PrimitiveMeshKind::Octahedron,
				origin, { plant.x, 0.43f + 0.04f * static_cast<float>(i), plant.z }, { 0.16f, 0.18f, 0.16f },
				(i & 1) ? bloom : IsekaiTownVoxelTint(bloom, 1.14f));
		}
	}

	void AddIsekaiFallenLogAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		float yaw,
		float length,
		const DirectX::XMFLOAT4& bark,
		const DirectX::XMFLOAT4& cutWood,
		const DirectX::XMFLOAT4& moss) {
		const bool mostlyX = std::abs(std::cos(yaw)) >= std::abs(std::sin(yaw));
		AddIsekaiEnvironmentCollider(desc, prefix, origin, { 0.0f, 0.42f, 0.0f },
			mostlyX ? DirectX::XMFLOAT3{ length, 0.82f, 0.78f } : DirectX::XMFLOAT3{ 0.78f, 0.82f, length });
		AddIsekaiEnvironmentPart(desc, prefix, "Trunk", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, 0.46f, 0.0f }, { 0.78f, length, 0.78f },
			{ 0.0f, yaw, kIsekaiPi * 0.5f }, bark);
		for (int side = -1; side <= 1; side += 2) {
			const float along = length * 0.50f * static_cast<float>(side);
			const float x = std::cos(yaw) * along;
			const float z = std::sin(yaw) * along;
			char suffix[48] = {};
			std::snprintf(suffix, sizeof(suffix), "Cut.%s", side < 0 ? "A" : "B");
			AddIsekaiEnvironmentPart(desc, prefix, suffix, PrimitiveMeshKind::Cylinder,
				origin, { x, 0.46f, z }, { 0.66f, 0.08f, 0.66f },
				{ 0.0f, yaw, kIsekaiPi * 0.5f }, cutWood);
		}
		AddIsekaiEnvironmentPart(desc, prefix, "Bark.RidgeA", PrimitiveMeshKind::Wedge,
			origin, { -0.30f, 0.78f, 0.0f }, { 0.18f, 0.14f, length * 0.72f }, { 0.0f, yaw + kIsekaiPi * 0.5f, 0.10f }, IsekaiTownVoxelTint(bark, 0.70f));
		AddIsekaiEnvironmentPart(desc, prefix, "Moss", PrimitiveMeshKind::Wedge,
			origin, { 0.10f, 0.84f, 0.0f }, { 0.46f, 0.12f, length * 0.56f }, { 0.0f, yaw + kIsekaiPi * 0.5f, -0.06f }, moss);
	}

	void AddIsekaiGoblinLeanToAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT4& wood,
		const DirectX::XMFLOAT4& hide,
		const DirectX::XMFLOAT4& paint) {
		for (int side = -1; side <= 1; side += 2) {
			char pole[48] = {};
			std::snprintf(pole, sizeof(pole), "Pole.%s", side < 0 ? "Left" : "Right");
			AddIsekaiEnvironmentPart(desc, prefix, pole, PrimitiveMeshKind::Cylinder,
				origin, { 1.48f * static_cast<float>(side), 1.05f, 0.92f }, { 0.16f, 2.10f, 0.16f },
				{ 0.0f, 0.0f, 0.12f * static_cast<float>(side) }, wood);
		}
		AddIsekaiEnvironmentPart(desc, prefix, "Ridge", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, 2.05f, -0.18f }, { 0.16f, 3.70f, 0.16f }, { kIsekaiPi * 0.5f, 0.0f, 0.0f }, wood);
		AddIsekaiEnvironmentPart(desc, prefix, "Hide.Left", PrimitiveMeshKind::Wedge,
			origin, { -0.82f, 1.36f, -0.18f }, { 1.78f, 1.56f, 3.54f }, { 0.0f, kIsekaiPi, 0.0f }, hide);
		AddIsekaiEnvironmentPart(desc, prefix, "Hide.Right", PrimitiveMeshKind::Wedge,
			origin, { 0.82f, 1.36f, -0.18f }, { 1.78f, 1.56f, 3.54f }, hide);
		AddIsekaiEnvironmentPart(desc, prefix, "Paint.Mark", PrimitiveMeshKind::Octahedron,
			origin, { 0.0f, 1.52f, -2.03f }, { 0.48f, 0.62f, 0.12f }, paint);
		AddIsekaiEnvironmentPart(desc, prefix, "Bedroll", PrimitiveMeshKind::Capsule,
			origin, { 0.0f, 0.32f, -0.20f }, { 0.76f, 1.72f, 0.46f }, { kIsekaiPi * 0.5f, 0.0f, 0.0f }, IsekaiTownVoxelTint(hide, 0.72f));
	}

	void AddIsekaiRuinPillarAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		float height,
		const DirectX::XMFLOAT4& stone,
		const DirectX::XMFLOAT4& moss,
		bool broken) {
		AddIsekaiEnvironmentCollider(desc, prefix, origin, { 0.0f, height * 0.50f, 0.0f }, { 1.05f, height, 1.05f });
		AddIsekaiEnvironmentPart(desc, prefix, "Base.Low", PrimitiveMeshKind::Cube,
			origin, { 0.0f, 0.18f, 0.0f }, { 1.42f, 0.36f, 1.42f }, IsekaiTownVoxelTint(stone, 0.72f));
		AddIsekaiEnvironmentPart(desc, prefix, "Base.High", PrimitiveMeshKind::Cube,
			origin, { 0.0f, 0.44f, 0.0f }, { 1.20f, 0.22f, 1.20f }, stone);
		AddIsekaiEnvironmentPart(desc, prefix, "Shaft", broken ? PrimitiveMeshKind::Wedge : PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, height * 0.54f, 0.0f }, { 0.82f, height - 0.70f, 0.82f },
			{ 0.0f, broken ? 0.24f : 0.0f, broken ? -0.08f : 0.0f }, stone);
		AddIsekaiEnvironmentPart(desc, prefix, "MossBand", PrimitiveMeshKind::Wedge,
			origin, { -0.34f, height * 0.62f, -0.18f }, { 0.18f, 0.82f, 0.56f },
			{ 0.0f, 0.32f, 0.12f }, moss);
		if (!broken) {
			AddIsekaiEnvironmentPart(desc, prefix, "Capital", PrimitiveMeshKind::Cube,
				origin, { 0.0f, height - 0.12f, 0.0f }, { 1.38f, 0.30f, 1.38f }, IsekaiTownVoxelTint(stone, 1.12f));
		}
	}

	void AddIsekaiCastleTowerAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		float height,
		const DirectX::XMFLOAT4& stone,
		const DirectX::XMFLOAT4& trim,
		const DirectX::XMFLOAT4& banner) {
		AddIsekaiEnvironmentCollider(desc, prefix, origin, { 0.0f, height * 0.48f, 0.0f }, { 3.20f, height, 3.20f });
		AddIsekaiEnvironmentPart(desc, prefix, "Foundation", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, 0.38f, 0.0f }, { 3.80f, 0.76f, 3.80f }, trim);
		AddIsekaiEnvironmentPart(desc, prefix, "Tower.Body", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, height * 0.49f, 0.0f }, { 3.30f, height - 0.52f, 3.30f }, stone);
		AddIsekaiEnvironmentPart(desc, prefix, "Tower.Rim", PrimitiveMeshKind::Cylinder,
			origin, { 0.0f, height - 0.18f, 0.0f }, { 3.72f, 0.34f, 3.72f }, trim);
		for (int i = 0; i < 6; ++i) {
			const float angle = static_cast<float>(i) * kIsekaiPi / 3.0f;
			char suffix[48] = {};
			std::snprintf(suffix, sizeof(suffix), "Merlon.%02d", i);
			AddIsekaiEnvironmentPart(desc, prefix, suffix, PrimitiveMeshKind::Cube,
				origin, { std::cos(angle) * 1.50f, height + 0.22f, std::sin(angle) * 1.50f }, { 0.58f, 0.72f, 0.58f },
				{ 0.0f, -angle, 0.0f }, stone);
		}
		AddIsekaiEnvironmentPart(desc, prefix, "ArrowSlit", PrimitiveMeshKind::Wedge,
			origin, { 0.0f, height * 0.58f, -1.67f }, { 0.30f, 0.82f, 0.12f }, trim);
		AddIsekaiEnvironmentPart(desc, prefix, "Banner", PrimitiveMeshKind::Wedge,
			origin, { 0.0f, height * 0.70f, -1.80f }, { 0.92f, 1.36f, 0.12f }, banner);
	}

	void AddIsekaiCastleWallRunAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		float length,
		bool alongX,
		const DirectX::XMFLOAT4& stone,
		const DirectX::XMFLOAT4& trim,
		bool collision,
		bool ruined,
		float targetSegmentLength = 5.60f) {
		const int segmentCount = (std::max)(2, static_cast<int>(std::ceil(length / targetSegmentLength)));
		const float step = length / static_cast<float>(segmentCount);
		if (collision) {
			AddIsekaiEnvironmentCollider(desc, prefix, origin, { 0.0f, 2.05f, 0.0f },
				alongX ? DirectX::XMFLOAT3{ length, 4.10f, 0.92f } : DirectX::XMFLOAT3{ 0.92f, 4.10f, length });
		}
		for (int i = 0; i < segmentCount; ++i) {
			const float offset = -length * 0.5f + step * (static_cast<float>(i) + 0.5f);
			const float missingTop = ruined && (i % 5 == 1 || i % 7 == 4) ? 0.70f : 0.0f;
			const DirectX::XMFLOAT3 local = alongX
				? DirectX::XMFLOAT3{ offset, 1.90f - missingTop * 0.25f, 0.0f }
				: DirectX::XMFLOAT3{ 0.0f, 1.90f - missingTop * 0.25f, offset };
			char body[64] = {};
			std::snprintf(body, sizeof(body), "Section.%03d.Body", i);
			AddIsekaiEnvironmentPart(desc, prefix, body, PrimitiveMeshKind::Cube, origin, local,
				alongX ? DirectX::XMFLOAT3{ step - 0.12f, 3.40f - missingTop, 0.82f } : DirectX::XMFLOAT3{ 0.82f, 3.40f - missingTop, step - 0.12f },
				(i & 1) ? stone : IsekaiTownVoxelTint(stone, 0.88f));
			char foundation[64] = {};
			std::snprintf(foundation, sizeof(foundation), "Section.%03d.Foundation", i);
			AddIsekaiEnvironmentPart(desc, prefix, foundation, PrimitiveMeshKind::Cube, origin,
				alongX ? DirectX::XMFLOAT3{ offset, 0.32f, 0.0f } : DirectX::XMFLOAT3{ 0.0f, 0.32f, offset },
				alongX ? DirectX::XMFLOAT3{ step + 0.10f, 0.64f, 1.06f } : DirectX::XMFLOAT3{ 1.06f, 0.64f, step + 0.10f }, trim);
			if (missingTop > 0.0f) {
				continue;
			}
			for (int merlon = 0; merlon < 2; ++merlon) {
				char suffix[64] = {};
				std::snprintf(suffix, sizeof(suffix), "Section.%03d.Merlon.%02d", i, merlon);
				const float merlonOffset = offset + (merlon == 0 ? -step * 0.27f : step * 0.27f);
				AddIsekaiEnvironmentPart(desc, prefix, suffix, PrimitiveMeshKind::Cube, origin,
					alongX ? DirectX::XMFLOAT3{ merlonOffset, 4.02f, 0.0f } : DirectX::XMFLOAT3{ 0.0f, 4.02f, merlonOffset },
					alongX ? DirectX::XMFLOAT3{ step * 0.28f, 0.86f, 1.00f } : DirectX::XMFLOAT3{ 1.00f, 0.86f, step * 0.28f }, stone);
			}
		}
	}

	void AddIsekaiRelicAltarAsset(
		GameplayTestLevelDesc& desc,
		const char* prefix,
		const DirectX::XMFLOAT3& origin,
		const DirectX::XMFLOAT4& stone,
		const DirectX::XMFLOAT4& rune) {
		AddIsekaiEnvironmentCollider(desc, prefix, origin, { 0.0f, 0.52f, 0.0f }, { 2.60f, 1.04f, 1.70f });
		AddIsekaiEnvironmentPart(desc, prefix, "Step.Low", PrimitiveMeshKind::Cube,
			origin, { 0.0f, 0.14f, -0.82f }, { 3.60f, 0.28f, 1.00f }, IsekaiTownVoxelTint(stone, 0.72f));
		AddIsekaiEnvironmentPart(desc, prefix, "Base", PrimitiveMeshKind::Cube,
			origin, { 0.0f, 0.48f, 0.0f }, { 2.60f, 0.68f, 1.70f }, stone);
		AddIsekaiEnvironmentPart(desc, prefix, "Table", PrimitiveMeshKind::Wedge,
			origin, { 0.0f, 0.96f, 0.0f }, { 2.82f, 0.38f, 1.86f }, IsekaiTownVoxelTint(stone, 1.10f));
		AddIsekaiEnvironmentPart(desc, prefix, "Relic", PrimitiveMeshKind::Octahedron,
			origin, { 0.0f, 1.58f, 0.0f }, { 0.72f, 1.08f, 0.68f }, rune);
		AddIsekaiEnvironmentPart(desc, prefix, "Relic.Glint", PrimitiveMeshKind::Octahedron,
			origin, { -0.12f, 1.78f, -0.18f }, { 0.20f, 0.30f, 0.16f }, { 0.72f, 1.0f, 0.92f, 1.0f });
		for (int side = -1; side <= 1; side += 2) {
			char suffix[48] = {};
			std::snprintf(suffix, sizeof(suffix), "Rune.%s", side < 0 ? "Left" : "Right");
			AddIsekaiEnvironmentPart(desc, prefix, suffix, PrimitiveMeshKind::Wedge,
				origin, { 0.82f * static_cast<float>(side), 1.05f, -0.78f }, { 0.24f, 0.46f, 0.10f },
				{ 0.0f, 0.0f, side < 0 ? -0.22f : 0.22f }, rune);
		}
	}

	void AddIsekaiStaticInteractable(
		GameplayTestLevelDesc& desc,
		const char* name,
		const char* label,
		EcsInteractableKind kind,
		const DirectX::XMFLOAT3& position,
		float yaw = 0.0f,
		float scaleMultiplier = 0.62f,
		float rangeMultiplier = 0.58f,
		bool oneShot = false,
		bool hasRenderable = true) {
		GameplayLevelStaticPropDesc prop = {};
		prop.name = name ? name : "Isekai.Greenfall.Interactable";
		prop.label = label ? label : prop.name;
		prop.kind = kind;
		prop.position = position;
		prop.yaw = yaw;
		prop.scaleMultiplier = scaleMultiplier;
		prop.interactableRangeMultiplier = (std::max)(
			IsekaiWorldUnits::SceneGridToMeters(rangeMultiplier),
			1.35f);
		prop.oneShot = oneShot;
		prop.idleMotion = false;
		prop.hasRenderable = hasRenderable;
		desc.staticProps.push_back(prop);
	}

	void AddIsekaiVoxelActor(
		GameplayTestLevelDesc& desc,
		const char* name,
		const char* label,
		GameplayVoxelActorRole role,
		const DirectX::XMFLOAT3& position,
		float yaw,
		bool interactable,
		bool enemy = false,
		bool enemyAiEnabled = false,
		EcsVoxelSpecies species = EcsVoxelSpecies::Unspecified,
		EcsVoxelProfession profession = EcsVoxelProfession::Unspecified) {
		GameplayVoxelActorDesc actor = {};
		actor.name = name ? name : "Isekai.Greenfall.VoxelActor";
		actor.label = label ? label : actor.name;
		actor.role = role;
		actor.species = species;
		actor.profession = profession;
		actor.position = position;
		actor.yaw = yaw;
		actor.interactable = interactable;
		actor.enemy = enemy;
		actor.enemyAiEnabled = enemyAiEnabled;
		// Humanoids and established non-humanoids use the current direct-instance
		// visual path. Creature is an authored quadruped hierarchy; the direct path
		// currently clamps unknown roles to its humanoid/slime set and would silently
		// turn the moonhorn patient into a person. Keep this role on its metre-authored
		// child-part model until the direct renderer gains a real quadruped producer.
		actor.battlefieldUnifiedVisual = role != GameplayVoxelActorRole::Creature;
		const bool greenfallLocalLifeNpc =
			actor.name.rfind("Isekai.Greenfall.Npc.", 0) == 0 ||
			actor.name.rfind("Isekai.Greenfall.Tavern.Npc.", 0) == 0 ||
			actor.name.rfind("Isekai.Road.GreenfallToForest.", 0) == 0;
		actor.ambientNpcEnabled = greenfallLocalLifeNpc && !enemy;
		if (actor.ambientNpcEnabled) {
			actor.ambientNpcWanderRadius = interactable
				? 1.15f
				: role == GameplayVoxelActorRole::Guard ? 4.4f : 3.5f;
			if (actor.name.find("Tavern.Npc.Traveler") != std::string::npos) {
				actor.ambientNpcLocomotionStyle = EcsAmbientNpcLocomotionStyle::Drunk;
			}
			else if (actor.name.find("PackMule") != std::string::npos) {
				actor.ambientNpcLocomotionStyle = EcsAmbientNpcLocomotionStyle::CarryCase;
			}
			else if (profession == EcsVoxelProfession::Farmer || profession == EcsVoxelProfession::Alchemist) {
				actor.ambientNpcLocomotionStyle = EcsAmbientNpcLocomotionStyle::Holding;
			}
		}
		desc.voxelActors.push_back(actor);
	}

	void AddD18GreenfallVisibleActors(GameplayTestLevelDesc& desc) {
		// Keep readable work/life clusters along Greenfall's normal player route.
		// The positions are macro-grid anchors; actor bodies remain meter-authored.
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Npc.Villager.Miller", "Greenfall Human Farmer Miller - working the west fields", GameplayVoxelActorRole::Villager, IsekaiSandboxScale::GreenfallGrid(-9.85f, 0.0f, 6.95f), 0.72f, false, false, false, EcsVoxelSpecies::Human, EcsVoxelProfession::Farmer);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Npc.Villager.Herbalist", "Greenfall Beastfolk Alchemist - tending herb baskets", GameplayVoxelActorRole::Villager, IsekaiSandboxScale::GreenfallGrid(-8.45f, 0.0f, 8.55f), -0.35f, false, false, false, EcsVoxelSpecies::Beastfolk, EcsVoxelProfession::Alchemist);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Npc.Villager.Wellkeeper", "Greenfall Halfling Wellkeeper - watching the well", GameplayVoxelActorRole::Villager, IsekaiSandboxScale::GreenfallGrid(0.65f, 0.0f, 2.55f), 2.35f, true, false, false, EcsVoxelSpecies::Halfling, EcsVoxelProfession::Civilian);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Npc.Villager.GateCaller", "Greenfall Human Gate Caller - listening for road news", GameplayVoxelActorRole::Villager, IsekaiSandboxScale::GreenfallGrid(1.45f, 0.0f, -10.55f), -1.85f, false, false, false, EcsVoxelSpecies::Human, EcsVoxelProfession::Civilian);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Npc.Guard.NorthGate", "Greenfall Beastfolk Guard - patrols the defense edge", GameplayVoxelActorRole::Guard, IsekaiSandboxScale::GreenfallGrid(-1.35f, 0.0f, -11.15f), 3.14159265f, true, false, false, EcsVoxelSpecies::Beastfolk, EcsVoxelProfession::Guard);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Npc.Guard.Market", "Greenfall Human Guard - watches the market approach", GameplayVoxelActorRole::Guard, IsekaiSandboxScale::GreenfallGrid(2.20f, 0.0f, 0.05f), -0.55f, true, false, false, EcsVoxelSpecies::Human, EcsVoxelProfession::Guard);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Npc.Scout.LocalAdventurer", "Greenfall Halfling Ranger - checking guild routes", GameplayVoxelActorRole::Adventurer, IsekaiSandboxScale::GreenfallGrid(7.10f, 0.0f, -4.05f), 2.15f, false, false, false, EcsVoxelSpecies::Halfling, EcsVoxelProfession::Ranger);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Npc.Traveler.Resting", "Greenfall Beastfolk Adventurer - resting inside the north gate", GameplayVoxelActorRole::Villager, IsekaiSandboxScale::GreenfallGrid(-2.35f, 0.0f, -12.05f), -1.45f, false, false, false, EcsVoxelSpecies::Beastfolk, EcsVoxelProfession::Adventurer);

		AddIsekaiVoxelActor(desc, "Isekai.Road.GreenfallToForest.Traveler.Eastbound", "Human Adventurer Eastbound - moving between Greenfall and forest", GameplayVoxelActorRole::Villager, IsekaiSandboxScale::GreenfallGrid(16.20f, 0.0f, -1.35f), 1.35f, false, false, false, EcsVoxelSpecies::Human, EcsVoxelProfession::Adventurer);
		AddIsekaiVoxelActor(desc, "Isekai.Road.GreenfallToForest.Traveler.PackMule", "Halfling Merchant Caravaner - cautious on the road", GameplayVoxelActorRole::Merchant, IsekaiSandboxScale::GreenfallGrid(19.50f, 0.0f, 1.20f), -1.65f, false, false, false, EcsVoxelSpecies::Halfling, EcsVoxelProfession::Merchant);
		AddIsekaiVoxelActor(desc, "Isekai.Road.GreenfallToForest.Guard.Patrol", "Human Road Guard - watching the forest road", GameplayVoxelActorRole::Guard, IsekaiSandboxScale::GreenfallGrid(17.80f, 0.0f, -3.10f), 0.80f, false, false, false, EcsVoxelSpecies::Human, EcsVoxelProfession::Guard);

	}

	void AddD18ForestVisibleActors(GameplayTestLevelDesc& desc) {
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.Creature.CritterDeer", "Wild Forest Critter - flees from the player", GameplayVoxelActorRole::Villager, IsekaiSandboxScale::WildForestGrid(-1.25f, 0.0f, 3.35f), -0.80f, false);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.Creature.GlowbugSwarm", "Wild Forest Glowbug Swarm - living light creature", GameplayVoxelActorRole::Slime, IsekaiSandboxScale::WildForestGrid(-3.35f, 0.0f, 5.35f), 0.30f, false);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.Creature.SlimeWanderer", "Wild Forest Slime - slow curious threat", GameplayVoxelActorRole::Slime, IsekaiSandboxScale::WildForestGrid(1.60f, 0.0f, -1.20f), 3.14159265f, false);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.Creature.SmallMonster", "Wild Forest Small Monster - prowls near the trees", GameplayVoxelActorRole::GoblinPlaceholder, IsekaiSandboxScale::WildForestGrid(3.25f, 0.0f, 2.35f), -2.40f, false);
	}

	float Distance2D(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		const float dx = a.x - b.x;
		const float dz = a.z - b.z;
		return std::sqrt(dx * dx + dz * dz);
	}

	float DistanceToSegment2D(
		const DirectX::XMFLOAT3& point,
		const DirectX::XMFLOAT3& start,
		const DirectX::XMFLOAT3& end) {
		const float segX = end.x - start.x;
		const float segZ = end.z - start.z;
		const float lenSq = segX * segX + segZ * segZ;
		if (lenSq <= 0.0001f) {
			return Distance2D(point, start);
		}
		float t = ((point.x - start.x) * segX + (point.z - start.z) * segZ) / lenSq;
		t = (std::max)(0.0f, (std::min)(1.0f, t));
		const DirectX::XMFLOAT3 closest = {
			start.x + segX * t,
			0.0f,
			start.z + segZ * t
		};
		return Distance2D(point, closest);
	}

	void AddIsekaiOverworld(GameplayTestLevelDesc& desc, const IsekaiSandboxState& sandbox) {
		const DirectX::XMFLOAT4 grass = FindBlockColor(sandbox, "grass_plain", { 0.31f, 0.64f, 0.36f, 1.0f });
		const DirectX::XMFLOAT4 townStone = FindBlockColor(sandbox, "town_stone", { 0.55f, 0.55f, 0.52f, 1.0f });
		const DirectX::XMFLOAT4 dungeon = FindBlockColor(sandbox, "dungeon_dark", { 0.20f, 0.20f, 0.23f, 1.0f });
		const DirectX::XMFLOAT4 forest = { 0.18f, 0.46f, 0.25f, 1.0f };
		const DirectX::XMFLOAT4 water = { 0.18f, 0.44f, 0.70f, 1.0f };
		const DirectX::XMFLOAT4 field = { 0.50f, 0.58f, 0.30f, 1.0f };
		const DirectX::XMFLOAT4 mountain = { 0.38f, 0.40f, 0.44f, 1.0f };
		const DirectX::XMFLOAT4 market = { 0.64f, 0.54f, 0.30f, 1.0f };
		const DirectX::XMFLOAT4 ruinStone = { 0.28f, 0.30f, 0.34f, 1.0f };
		const DirectX::XMFLOAT4 ironStone = { 0.34f, 0.35f, 0.40f, 1.0f };
		const DirectX::XMFLOAT4 sunCloth = { 0.82f, 0.71f, 0.32f, 1.0f };
		const DirectX::XMFLOAT4 greenLeaf = { 0.18f, 0.55f, 0.24f, 1.0f };
		const DirectX::XMFLOAT4 relicGlow = { 0.28f, 0.58f, 0.52f, 1.0f };

		const IsekaiTownDesc* greenfallTown = FindIsekaiSandboxTownById(sandbox, "town_greenfall");
		const IsekaiTownDesc* ironfordTown = FindIsekaiSandboxTownById(sandbox, "town_ironford");
		const IsekaiTownDesc* sunmarketTown = FindIsekaiSandboxTownById(sandbox, "town_sunmarket");
		const IsekaiPointOfInterestDesc* wildForestPoi = FindIsekaiSandboxPointOfInterestById(sandbox, "resource_wild_forest");
		const IsekaiPointOfInterestDesc* oldRuinsPoi = FindIsekaiSandboxPointOfInterestById(sandbox, "dungeon_old_ruins");

		const DirectX::XMFLOAT3 greenfallPos = IsekaiSandboxOverworldPosition(sandbox, greenfallTown ? greenfallTown->position : DirectX::XMFLOAT2{ 0.0f, 0.0f }, 0.0f);
		const DirectX::XMFLOAT3 ironfordPos = IsekaiSandboxOverworldPosition(sandbox, ironfordTown ? ironfordTown->position : DirectX::XMFLOAT2{ 12.0f, -4.0f }, 0.0f);
		const DirectX::XMFLOAT3 sunmarketPos = IsekaiSandboxOverworldPosition(sandbox, sunmarketTown ? sunmarketTown->position : DirectX::XMFLOAT2{ -8.0f, 7.0f }, 0.0f);
		const DirectX::XMFLOAT3 wildForestPos = IsekaiSandboxOverworldPosition(sandbox, wildForestPoi ? wildForestPoi->position : DirectX::XMFLOAT2{ -10.0f, -5.0f }, 0.0f);
		const DirectX::XMFLOAT3 oldRuinsPos = IsekaiSandboxOverworldPosition(sandbox, oldRuinsPoi ? oldRuinsPoi->position : DirectX::XMFLOAT2{ 6.0f, 8.0f }, 0.0f);
		const DirectX::XMFLOAT3 moonwellPos = IsekaiSandboxOverworldPosition(sandbox, { 72.0f, 54.0f }, 0.0f);
		const DirectX::XMFLOAT3 windbreakPassPos = IsekaiSandboxOverworldPosition(sandbox, { 94.0f, -62.0f }, 0.0f);
		const DirectX::XMFLOAT3 ashenCampPos = IsekaiSandboxOverworldPosition(sandbox, { 128.0f, 24.0f }, 0.0f);
		const DirectX::XMFLOAT3 ashenJackalFortPos = IsekaiSandboxOverworldPosition(sandbox, { 112.0f, -12.0f }, 0.0f);
		const DirectX::XMFLOAT3 moonwellChimeraNestPos = IsekaiSandboxOverworldPosition(sandbox, { 90.0f, 48.0f }, 0.0f);
		const DirectX::XMFLOAT3 redcapGateholdPos = IsekaiSandboxOverworldPosition(sandbox, { 104.0f, -56.0f }, 0.0f);
		const DirectX::XMFLOAT3 duskwoodPos = IsekaiSandboxOverworldPosition(sandbox, { -118.0f, -54.0f }, 0.0f);
		const DirectX::XMFLOAT3 frostmerePos = IsekaiSandboxOverworldPosition(sandbox, { -130.0f, 62.0f }, 0.0f);
		const IsekaiTownDesc* snowfallTown = FindIsekaiSandboxTownById(sandbox, "town_snowfall");
		const DirectX::XMFLOAT3 snowfallPos = IsekaiSandboxOverworldPosition(sandbox,
			snowfallTown ? snowfallTown->position : IsekaiSandboxScale::SnowfallOverworldAuthoredPosition, 0.0f);
		const DirectX::XMFLOAT3 duskwoodGrottoPos = IsekaiSandboxOverworldPosition(sandbox, { -121.0f, -64.0f }, 0.0f);
		const DirectX::XMFLOAT3 duskwoodWarrenPos = IsekaiSandboxOverworldPosition(sandbox, { -136.0f, -60.0f }, 0.0f);
		const DirectX::XMFLOAT3 duskwoodManorPos = IsekaiSandboxOverworldPosition(sandbox, { -146.0f, -44.0f }, 0.0f);
		const DirectX::XMFLOAT3 duskwoodInnPos = IsekaiSandboxOverworldPosition(sandbox, { -110.0f, -43.0f }, 0.0f);
		const DirectX::XMFLOAT3 duskwoodWardstonePos = IsekaiSandboxOverworldPosition(sandbox, { -124.0f, -46.0f }, 0.0f);
		const DirectX::XMFLOAT3 frostmereReedsPos = IsekaiSandboxOverworldPosition(sandbox, { -142.0f, 69.0f }, 0.0f);
		const DirectX::XMFLOAT3 frostmereCryptPos = IsekaiSandboxOverworldPosition(sandbox, { -151.0f, 53.0f }, 0.0f);
		const DirectX::XMFLOAT3 frostmereShrinePos = IsekaiSandboxOverworldPosition(sandbox, { -139.0f, 51.0f }, 0.0f);
		const DirectX::XMFLOAT3 frostmereWatchPos = IsekaiSandboxOverworldPosition(sandbox, { -119.0f, 72.0f }, 0.0f);
		const DirectX::XMFLOAT3 frostmereSpringPos = IsekaiSandboxOverworldPosition(sandbox, { -121.0f, 51.0f }, 0.0f);
		const DirectX::XMFLOAT3 sunglassOasisPos = IsekaiSandboxOverworldPosition(sandbox, { 224.0f, -132.0f }, 0.0f);
		const DirectX::XMFLOAT3 sunglassDunesPos = IsekaiSandboxOverworldPosition(sandbox, { 244.0f, -146.0f }, 0.0f);
		const DirectX::XMFLOAT3 sunglassLabyrinthPos = IsekaiSandboxOverworldPosition(sandbox, { 258.0f, -126.0f }, 0.0f);
		const DirectX::XMFLOAT3 sunglassCaravanseraiPos = IsekaiSandboxOverworldPosition(sandbox, { 207.0f, -118.0f }, 0.0f);
		const DirectX::XMFLOAT3 sunglassObeliskPos = IsekaiSandboxOverworldPosition(sandbox, { 235.0f, -116.0f }, 0.0f);
		const DirectX::XMFLOAT3 sunglassCouncilPos = IsekaiSandboxOverworldPosition(sandbox, { 220.0f, -139.0f }, 0.0f);
		const DirectX::XMFLOAT3 sunglassScorpionCampPos = IsekaiSandboxOverworldPosition(sandbox, { 252.0f, -150.0f }, 0.0f);
		const float coordinateScale = IsekaiSandboxOverworldCoordinateScale(sandbox);
		const float moonwellLandRadius = (std::max)(14.0f, 18.0f * coordinateScale);
		const float windbreakLandRadius = (std::max)(14.0f, 20.0f * coordinateScale);
		const float ashenLandRadius = (std::max)(18.0f, 28.0f * coordinateScale);
		const float duskwoodLandRadius = (std::max)(22.0f, 42.0f * coordinateScale);
		const float frostmereLandRadius = (std::max)(20.0f, 36.0f * coordinateScale);
		const float sunglassLandRadius = (std::max)(24.0f, 44.0f * coordinateScale);
		const float regionalRoadLandHalfWidth = (std::max)(4.0f, 2.4f * coordinateScale);

		auto roadDistance = [&](const DirectX::XMFLOAT3& point) {
			const float roadGFIron = DistanceToSegment2D(point, greenfallPos, ironfordPos);
			const float roadGFSun = DistanceToSegment2D(point, greenfallPos, sunmarketPos);
			const float roadGFWild = DistanceToSegment2D(point, greenfallPos, wildForestPos);
			const float roadGFOld = DistanceToSegment2D(point, greenfallPos, oldRuinsPos);
			const float roadIronOld = DistanceToSegment2D(point, ironfordPos, oldRuinsPos);
			const float roadSunWild = DistanceToSegment2D(point, sunmarketPos, wildForestPos);
			const float roadIronPass = DistanceToSegment2D(point, ironfordPos, windbreakPassPos);
			const float roadPassCamp = DistanceToSegment2D(point, windbreakPassPos, ashenCampPos);
			const float roadMoonCamp = DistanceToSegment2D(point, moonwellPos, ashenCampPos);
			const float roadSunDusk = DistanceToSegment2D(point, sunmarketPos, duskwoodPos);
			const float roadSunFrost = DistanceToSegment2D(point, sunmarketPos, frostmerePos);
			const float roadAshenSunglass = DistanceToSegment2D(point, ashenCampPos, sunglassOasisPos);
			float nearestRoad = (std::min)(roadGFIron, roadGFSun);
			nearestRoad = (std::min)(nearestRoad, roadGFWild);
			nearestRoad = (std::min)(nearestRoad, roadGFOld);
			nearestRoad = (std::min)(nearestRoad, roadIronOld);
			nearestRoad = (std::min)(nearestRoad, roadSunWild);
			nearestRoad = (std::min)(nearestRoad, roadIronPass);
			nearestRoad = (std::min)(nearestRoad, roadPassCamp);
			nearestRoad = (std::min)(nearestRoad, roadMoonCamp);
			nearestRoad = (std::min)(nearestRoad, roadSunDusk);
			nearestRoad = (std::min)(nearestRoad, roadSunFrost);
			return (std::min)(nearestRoad, roadAshenSunglass);
		};

		float terrainMinX = -104.0f;
		float terrainMaxX = 104.0f;
		float terrainMinZ = -88.0f;
		float terrainMaxZ = 88.0f;
		auto expandTerrainBounds = [&](const DirectX::XMFLOAT3& center, float radius) {
			terrainMinX = (std::min)(terrainMinX, center.x - radius);
			terrainMaxX = (std::max)(terrainMaxX, center.x + radius);
			terrainMinZ = (std::min)(terrainMinZ, center.z - radius);
			terrainMaxZ = (std::max)(terrainMaxZ, center.z + radius);
		};
		expandTerrainBounds(moonwellPos, moonwellLandRadius);
		expandTerrainBounds(windbreakPassPos, windbreakLandRadius);
		expandTerrainBounds(ashenCampPos, ashenLandRadius);
		expandTerrainBounds(duskwoodPos, duskwoodLandRadius);
		expandTerrainBounds(frostmerePos, frostmereLandRadius);
		expandTerrainBounds(sunglassOasisPos, sunglassLandRadius);
		expandTerrainBounds(sunglassScorpionCampPos, regionalRoadLandHalfWidth * 2.0f);
		const int minTileX = static_cast<int>(std::floor(terrainMinX / IsekaiSandboxScale::OverworldTileSize)) - 1;
		const int maxTileX = static_cast<int>(std::ceil(terrainMaxX / IsekaiSandboxScale::OverworldTileSize)) + 1;
		const int minTileZ = static_cast<int>(std::floor(terrainMinZ / IsekaiSandboxScale::OverworldTileSize)) - 1;
		const int maxTileZ = static_cast<int>(std::ceil(terrainMaxZ / IsekaiSandboxScale::OverworldTileSize)) + 1;

		int tileIndex = 0;
		// Keep the dense starter continent, then grow only authored regional land
		// masses and road corridors.  A full rectangle covering Sunglass would add
		// hundreds of thousands of meaningless tiles and make the world feel empty.
		// Terrain remains in StaticWorldLayer and is merged into bounded chunks.
		for (int z = minTileZ; z <= maxTileZ; ++z) {
			for (int x = minTileX; x <= maxTileX; ++x) {
				const float wx = static_cast<float>(x) * IsekaiSandboxScale::OverworldTileSize;
				const float wz = static_cast<float>(z) * IsekaiSandboxScale::OverworldTileSize;
				const DirectX::XMFLOAT3 tileCenter = { wx, 0.0f, wz };
				const float greenfallDist = Distance2D(tileCenter, greenfallPos);
				const float ironfordDist = Distance2D(tileCenter, ironfordPos);
				const float sunmarketDist = Distance2D(tileCenter, sunmarketPos);
				const float wildForestDist = Distance2D(tileCenter, wildForestPos);
				const float oldRuinsDist = Distance2D(tileCenter, oldRuinsPos);
				const float roadDist = roadDistance(tileCenter);

				DirectX::XMFLOAT4 color = grass;
				float height = 0.10f;
				const float moonwellDist = Distance2D(tileCenter, moonwellPos);
				const float windbreakDist = Distance2D(tileCenter, windbreakPassPos);
				const float ashenCampDist = Distance2D(tileCenter, ashenCampPos);
				const float duskwoodDist = Distance2D(tileCenter, duskwoodPos);
				const float frostmereDist = Distance2D(tileCenter, frostmerePos);
				const float sunglassDist = Distance2D(tileCenter, sunglassOasisPos);
				const bool inCentralContinent = std::abs(wx) <= 104.0f && std::abs(wz) <= 88.0f;
				const bool inRegionalLand =
					moonwellDist <= moonwellLandRadius ||
					windbreakDist <= windbreakLandRadius ||
					ashenCampDist <= ashenLandRadius ||
					duskwoodDist <= duskwoodLandRadius ||
					frostmereDist <= frostmereLandRadius ||
					sunglassDist <= sunglassLandRadius;
				if (!inCentralContinent && !inRegionalLand &&
					roadDist > regionalRoadLandHalfWidth + IsekaiSandboxScale::OverworldTileSize) {
					continue;
				}
				const float edgeMask = inCentralContinent
					? (std::max)(std::abs(wx) / 104.0f, std::abs(wz) / 88.0f)
					: 0.0f;
				// Runtime route geometry owns the actual road surface. Repainting every
				// intersected terrain tile created pale, stair-stepped halos beside the
				// road and read as arbitrary grass/skin-coloured patches from map view.
				// Terrain tiles now communicate only continent/regional biome boundaries;
				// routes communicate traversal and the authored node models communicate
				// settlements. The former seven-metre colour circles around every starter
				// node looked like unrelated grass decals and had no gameplay meaning.
				if (inCentralContinent && edgeMask > 0.985f) {
					color = water;
					height = 0.06f;
				}
				else if (inCentralContinent) {
					// Biomes are bounded material regions inside a shared grassland, not a
					// five-way Voronoi gradient. Low-frequency geographic jitter breaks the
					// circle without dissolving a whole region into pastel colour bands.
					const float geographicJitter =
						std::sin(wx * 0.086f + wz * 0.047f) * 2.4f +
						std::cos(wz * 0.071f - wx * 0.033f) * 1.6f;
					const std::array<float, 4> regionScores = {
						sunmarketDist / (13.5f + geographicJitter * 0.42f),
						wildForestDist / (15.5f - geographicJitter * 0.22f),
						oldRuinsDist / (6.8f + geographicJitter * 0.18f),
						ironfordDist / (8.0f - geographicJitter * 0.12f)
					};
					size_t selectedRegion = 0;
					for (size_t regionIndex = 1; regionIndex < regionScores.size(); ++regionIndex) {
						if (regionScores[regionIndex] < regionScores[selectedRegion]) {
							selectedRegion = regionIndex;
						}
					}
					color = { 0.23f, 0.45f, 0.22f, 1.0f };
					if (regionScores[selectedRegion] < 1.0f) {
						switch (selectedRegion) {
						case 0: color = { 0.44f, 0.38f, 0.20f, 1.0f }; break;
						case 1: color = { 0.11f, 0.30f, 0.14f, 1.0f }; break;
						// Ruins and Ironford still sit in natural terrain.  Stone paving belongs
						// only to the node footprint and the last short road approach; using
						// grey regional ground made the map read as an oversized paved plaza.
						case 2: color = { 0.22f, 0.42f, 0.20f, 1.0f }; break;
						case 3: color = { 0.20f, 0.40f, 0.20f, 1.0f }; break;
						default: break;
						}
					}
					height = 0.10f;
				}
				else if (!inCentralContinent && moonwellDist < moonwellLandRadius) {
					color = { 0.24f, 0.50f, 0.52f, 1.0f };
					height = 0.12f;
				}
				else if (!inCentralContinent && windbreakDist < windbreakLandRadius) {
					color = mountain;
					height = 0.22f;
				}
				else if (!inCentralContinent && ashenCampDist < ashenLandRadius) {
					color = { 0.48f, 0.34f, 0.25f, 1.0f };
					height = 0.16f;
				}
				else if (!inCentralContinent && duskwoodDist < duskwoodLandRadius) {
					color = { 0.12f, 0.34f, 0.24f, 1.0f };
					height = 0.18f;
				}
				else if (!inCentralContinent && frostmereDist < frostmereLandRadius) {
					color = { 0.58f, 0.68f, 0.70f, 1.0f };
					height = 0.15f;
				}
				else if (!inCentralContinent && sunglassDist < sunglassLandRadius) {
					color = { 0.72f, 0.54f, 0.26f, 1.0f };
					height = 0.14f;
				}
				// A bounded foothill snow line, not a circle painted around a node.
				// The paver and earth approach is the shared runtime route visual.
				const float snowX = (wx - snowfallPos.x) / 12.0f;
				const float snowZ = (wz - snowfallPos.z) / 10.0f;
				const float snowEdge = snowX * snowX + snowZ * snowZ +
					0.10f * std::sin(wx * 0.32f + wz * 0.19f) + 0.07f * std::cos(wz * 0.47f);
				if (inCentralContinent && snowEdge < 1.08f && edgeMask <= 0.985f) {
					const float cover = (std::clamp)((1.08f - snowEdge) * 2.3f, 0.0f, 1.0f);
					const float shade = 0.035f * std::sin(wx * 0.92f + wz * 0.70f);
					color.x += (0.61f + shade - color.x) * cover;
					color.y += (0.71f + shade - color.y) * cover;
					color.z += (0.77f + shade - color.z) * cover;
					height += 0.04f * cover;
				}

				char name[64] = {};
				std::snprintf(name, sizeof(name), "Isekai.Overworld.Tile.%05d", tileIndex++);
				AddIsekaiMapTile(
					desc,
					name,
					// All strategic tiles share ground Y=0. Their different thicknesses
					// extend downward so the player, parties, routes and nodes cannot
					// appear to float or sink when crossing biome colors.
					{ wx, -height, wz },
					color,
					height,
					IsekaiSandboxScale::OverworldTileSize);
			}
		}

		// Strategic terrain is rendered as many small colour blocks but collides as
		// a bounded set of authored land masses. This keeps the visible continent
		// grounded without creating one ECS collider per display tile or restoring a
		// world-sized invisible fallback plane.
		AddIsekaiGroundCollision(
			desc,
			"Isekai.Overworld.Ground.CentralContinent",
			{ 0.0f, -0.10f, 0.0f },
			{ 208.0f + IsekaiSandboxScale::OverworldTileSize, 0.20f, 176.0f + IsekaiSandboxScale::OverworldTileSize });
		auto addRegionalGround = [&](const char* name, const DirectX::XMFLOAT3& center, float radius) {
			AddIsekaiGroundCollision(
				desc,
				name,
				{ center.x, -0.10f, center.z },
				{ radius * 2.0f, 0.20f, radius * 2.0f });
		};
		addRegionalGround("Isekai.Overworld.Ground.Moonwell", moonwellPos, moonwellLandRadius);
		addRegionalGround("Isekai.Overworld.Ground.WindbreakPass", windbreakPassPos, windbreakLandRadius);
		addRegionalGround("Isekai.Overworld.Ground.AshenCamp", ashenCampPos, ashenLandRadius);
		addRegionalGround("Isekai.Overworld.Ground.Duskwood", duskwoodPos, duskwoodLandRadius);
		addRegionalGround("Isekai.Overworld.Ground.Frostmere", frostmerePos, frostmereLandRadius);
		addRegionalGround("Isekai.Overworld.Ground.Sunglass", sunglassOasisPos, sunglassLandRadius);

		if (greenfallTown) {
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.Greenfall.Base",
				PrimitiveMeshKind::Cube,
				{ greenfallPos.x, 0.42f, greenfallPos.z },
				{ 1.42f, 0.84f, 1.42f },
				townStone);
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.Greenfall.Roof",
				PrimitiveMeshKind::Cube,
				{ greenfallPos.x, 1.18f, greenfallPos.z },
				{ 1.82f, 0.62f, 1.82f },
				greenLeaf);
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.Greenfall.Flag",
				PrimitiveMeshKind::Cube,
				{ greenfallPos.x + 0.34f, 1.72f, greenfallPos.z - 0.12f },
				{ 0.16f, 0.92f, 0.16f },
				sunCloth);
		}
		if (ironfordTown) {
			// Quiet southwest market approach: keep its talk radius clear of the
			// north-gate waystation, forge bell and expedition supply interaction.
			AddIsekaiVoxelActor(desc, "Isekai.Overworld.Npc.Ironford.MarketTrader",
				"Ironford Market Trader", GameplayVoxelActorRole::Merchant,
				{ ironfordPos.x - 6.00f, 0.0f, ironfordPos.z - 6.00f },
				0.65f, true, false, false, EcsVoxelSpecies::Human, EcsVoxelProfession::Merchant);
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.Ironford.Base",
				PrimitiveMeshKind::Cube,
				{ ironfordPos.x, 0.42f, ironfordPos.z },
				{ 1.24f, 0.90f, 1.24f },
				ironStone);
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.Ironford.Tower",
				PrimitiveMeshKind::Cylinder,
				{ ironfordPos.x, 1.25f, ironfordPos.z },
				{ 0.82f, 1.65f, 0.82f },
				dungeon);
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.Ironford.Forge",
				PrimitiveMeshKind::Cube,
				{ ironfordPos.x - 0.28f, 0.98f, ironfordPos.z + 0.18f },
				{ 0.44f, 0.34f, 0.44f },
				{ 0.62f, 0.28f, 0.18f, 1.0f });
			AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Facility.IronfordGuild.Board",
				PrimitiveMeshKind::Cube, { ironfordPos.x + 1.58f, 0.82f, ironfordPos.z + 0.54f },
				{ 1.15f, 1.18f, 0.18f }, { 0.34f, 0.22f, 0.12f, 1.0f });
			AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Facility.IronfordGuild.Banner",
				PrimitiveMeshKind::Cube, { ironfordPos.x + 1.58f, 1.48f, ironfordPos.z + 0.56f },
				{ 0.54f, 0.36f, 0.08f }, { 0.24f, 0.36f, 0.72f, 1.0f });
			AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Facility.IronfordGuild.Interact",
				"Ironford Adventurer Guild Notice Board - regional contracts and reports", EcsInteractableKind::Pickup,
				{ ironfordPos.x + 1.58f, 0.0f, ironfordPos.z + 0.62f }, 0.0f, 0.46f, 0.48f, false);
		}
		if (sunmarketTown) {
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.Sunmarket.Base",
				PrimitiveMeshKind::Cube,
				{ sunmarketPos.x, 0.38f, sunmarketPos.z },
				{ 1.16f, 0.74f, 1.16f },
				market);
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.Sunmarket.Awning",
				PrimitiveMeshKind::Cube,
				{ sunmarketPos.x, 1.10f, sunmarketPos.z },
				{ 1.66f, 0.26f, 1.66f },
				sunCloth);
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.Sunmarket.Crates",
				PrimitiveMeshKind::Cube,
				{ sunmarketPos.x - 0.28f, 0.72f, sunmarketPos.z + 0.28f },
				{ 0.34f, 0.32f, 0.34f },
				{ 0.58f, 0.40f, 0.18f, 1.0f });
			AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Facility.SunmarketCaravan.Counter",
				PrimitiveMeshKind::Cube, { sunmarketPos.x + 1.48f, 0.48f, sunmarketPos.z - 0.28f },
				{ 1.56f, 0.72f, 0.82f }, { 0.54f, 0.32f, 0.14f, 1.0f });
			AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Facility.SunmarketCaravan.Awning",
				PrimitiveMeshKind::Cube, { sunmarketPos.x + 1.48f, 1.44f, sunmarketPos.z - 0.28f },
				{ 1.92f, 0.22f, 1.14f }, sunCloth);
			AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Facility.SunmarketCaravan.Sign",
				PrimitiveMeshKind::Cube, { sunmarketPos.x + 1.48f, 1.02f, sunmarketPos.z + 0.28f },
				{ 0.72f, 0.34f, 0.10f }, { 0.30f, 0.20f, 0.10f, 1.0f });
			AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Facility.SunmarketCaravan.Interact",
				"Sunmarket Caravan Office - hire a regional escort company", EcsInteractableKind::Pickup,
				{ sunmarketPos.x + 1.48f, 0.0f, sunmarketPos.z - 0.18f }, 0.0f, 0.48f, 0.50f, false);
			AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Facility.SunmarketBoard.Interact",
				"Sunmarket Notice Board - trade road and forest contracts", EcsInteractableKind::Pickup,
				{ sunmarketPos.x - 1.32f, 0.0f, sunmarketPos.z + 0.52f }, 0.0f, 0.44f, 0.48f, false);
		}
		if (wildForestPoi) {
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.WildForest.Trunk",
				PrimitiveMeshKind::Cube,
				{ wildForestPos.x, 0.82f, wildForestPos.z },
				{ 0.46f, 1.60f, 0.46f },
				{ 0.40f, 0.25f, 0.13f, 1.0f });
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.WildForest.Crown",
				PrimitiveMeshKind::Sphere,
				{ wildForestPos.x, 1.95f, wildForestPos.z },
				{ 1.55f, 1.05f, 1.55f },
				greenLeaf);
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.WildForest.Canopy",
				PrimitiveMeshKind::Cone,
				{ wildForestPos.x - 0.10f, 2.55f, wildForestPos.z + 0.05f },
				{ 0.92f, 1.22f, 0.92f },
				forest);
		}
		if (oldRuinsPoi) {
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.OldRuins.Base",
				PrimitiveMeshKind::Cube,
				{ oldRuinsPos.x, 0.40f, oldRuinsPos.z },
				{ 1.10f, 0.80f, 1.10f },
				ruinStone);
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.OldRuins.Tower",
				PrimitiveMeshKind::Cylinder,
				{ oldRuinsPos.x, 1.24f, oldRuinsPos.z },
				{ 0.70f, 1.68f, 0.70f },
				dungeon);
			AddIsekaiVisualPrimitive(
				desc,
				"Isekai.Overworld.Marker.OldRuins.Relic",
				PrimitiveMeshKind::Sphere,
				{ oldRuinsPos.x + 0.05f, 1.78f, oldRuinsPos.z },
				{ 0.42f, 0.42f, 0.42f },
				relicGlow);
		}

		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Frontier.Moonwell.Basin", PrimitiveMeshKind::Cylinder,
			{ moonwellPos.x, 0.28f, moonwellPos.z }, { 1.55f, 0.30f, 1.55f }, { 0.34f, 0.48f, 0.54f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Frontier.Moonwell.Water", PrimitiveMeshKind::Cylinder,
			{ moonwellPos.x, 0.48f, moonwellPos.z }, { 1.12f, 0.10f, 1.12f }, { 0.24f, 0.68f, 0.78f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Frontier.Moonwell.Interact",
			"Frontier Survey Site - Moonwell Ley Spring", EcsInteractableKind::Pickup,
			{ moonwellPos.x, 0.0f, moonwellPos.z }, 0.0f, 0.46f, 0.52f, false);

		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Frontier.Windbreak.Cairn", PrimitiveMeshKind::Cone,
			{ windbreakPassPos.x, 0.92f, windbreakPassPos.z }, { 1.08f, 1.82f, 1.08f }, { 0.48f, 0.50f, 0.54f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Frontier.Windbreak.Banner", PrimitiveMeshKind::Cube,
			{ windbreakPassPos.x + 0.44f, 1.62f, windbreakPassPos.z }, { 0.68f, 0.42f, 0.10f }, { 0.28f, 0.42f, 0.72f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Frontier.Windbreak.Interact",
			"Frontier Survey Site - Windbreak Pass", EcsInteractableKind::Pickup,
			{ windbreakPassPos.x, 0.0f, windbreakPassPos.z }, 0.0f, 0.46f, 0.52f, false);

		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Frontier.AshenCamp.Fire", PrimitiveMeshKind::Cube,
			{ ashenCampPos.x, 0.56f, ashenCampPos.z }, { 0.38f, 0.84f, 0.38f }, { 0.94f, 0.34f, 0.10f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Frontier.AshenCamp.TentA", PrimitiveMeshKind::Cone,
			{ ashenCampPos.x - 0.92f, 0.66f, ashenCampPos.z + 0.38f }, { 1.25f, 1.24f, 1.25f }, { 0.58f, 0.48f, 0.30f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Frontier.AshenCamp.TentB", PrimitiveMeshKind::Cone,
			{ ashenCampPos.x + 0.96f, 0.62f, ashenCampPos.z - 0.42f }, { 1.18f, 1.16f, 1.18f }, { 0.38f, 0.44f, 0.56f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Frontier.AshenCamp.Interact",
			"Frontier Expedition Camp Site - Ashen Ridge", EcsInteractableKind::Pickup,
			{ ashenCampPos.x, 0.0f, ashenCampPos.z }, 0.0f, 0.52f, 0.58f, false);

		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Frontier.IronfordQuartermaster.Crates", PrimitiveMeshKind::Cube,
			{ ironfordPos.x - 1.48f, 0.42f, ironfordPos.z + 0.82f }, { 1.46f, 0.76f, 0.94f }, { 0.46f, 0.30f, 0.16f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Frontier.IronfordQuartermaster.Interact",
			"Ironford Expedition Quartermaster - buy 3 provisions for 8 gold", EcsInteractableKind::Pickup,
			{ ironfordPos.x - 1.48f, 0.0f, ironfordPos.z + 0.82f }, 0.0f, 0.48f, 0.52f, false);

		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Frontier.Resource.MoonwellAetherBloom.Petals",
			PrimitiveMeshKind::Sphere, { moonwellPos.x + 1.82f, 0.46f, moonwellPos.z + 0.42f },
			{ 0.72f, 0.38f, 0.72f }, { 0.46f, 0.78f, 0.92f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Frontier.Resource.MoonwellAetherBloom.Interact",
			"Frontier Resource Site - Moonwell Aether Bloom", EcsInteractableKind::Pickup,
			{ moonwellPos.x + 1.82f, 0.0f, moonwellPos.z + 0.42f }, 0.0f, 0.44f, 0.50f, false);

		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Frontier.Resource.WindbreakSkyIron.Seam",
			PrimitiveMeshKind::Cube, { windbreakPassPos.x - 1.44f, 0.58f, windbreakPassPos.z + 0.52f },
			{ 1.28f, 0.92f, 0.62f }, { 0.38f, 0.54f, 0.66f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Frontier.Resource.WindbreakSkyIron.Interact",
			"Frontier Resource Site - Windbreak Sky-Iron Seam", EcsInteractableKind::Pickup,
			{ windbreakPassPos.x - 1.44f, 0.0f, windbreakPassPos.z + 0.52f }, 0.0f, 0.46f, 0.52f, false);

		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Frontier.Resource.AshenWyvernMolt.Scales",
			PrimitiveMeshKind::Cone, { ashenCampPos.x + 1.92f, 0.52f, ashenCampPos.z + 0.80f },
			{ 0.92f, 0.94f, 0.92f }, { 0.62f, 0.34f, 0.24f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Frontier.Resource.AshenWyvernMolt.Interact",
			"Frontier Resource Site - Ashen Wyvern Molt Grounds", EcsInteractableKind::Pickup,
			{ ashenCampPos.x + 1.92f, 0.0f, ashenCampPos.z + 0.80f }, 0.0f, 0.46f, 0.52f, false);

		auto addDeepLairEntrance = [&](const char* name, const char* label, const DirectX::XMFLOAT3& position,
			const DirectX::XMFLOAT4& color) {
			AddIsekaiVisualPrimitive(desc, name, PrimitiveMeshKind::Cylinder,
				{ position.x, 0.34f, position.z }, { 1.22f, 0.30f, 1.22f }, color);
			AddIsekaiVisualPrimitive(desc, (std::string(name) + ".Seal").c_str(), PrimitiveMeshKind::Sphere,
				{ position.x, 0.68f, position.z }, { 0.54f, 0.54f, 0.54f }, { color.x * 1.2f, color.y * 1.2f, color.z * 1.2f, 1.0f });
			AddIsekaiStaticInteractable(desc, (std::string(name) + ".Interact").c_str(), label,
				EcsInteractableKind::Pickup, position, 0.0f, 0.50f, 0.54f, false);
		};
		addDeepLairEntrance("Isekai.Overworld.Frontier.DeepLair.JackalVault",
			"Deep Lair Entrance - Jackal King's Smuggler Vault",
			{ ashenJackalFortPos.x + 1.45f, 0.0f, ashenJackalFortPos.z - 0.35f }, { 0.42f, 0.26f, 0.16f, 1.0f });
		addDeepLairEntrance("Isekai.Overworld.Frontier.DeepLair.ChimeraBrood",
			"Deep Lair Entrance - Moonwell Chimera Brood Depths",
			{ moonwellChimeraNestPos.x - 1.35f, 0.0f, moonwellChimeraNestPos.z + 0.55f }, { 0.28f, 0.52f, 0.62f, 1.0f });
		addDeepLairEntrance("Isekai.Overworld.Frontier.DeepLair.RedcapForge",
			"Deep Lair Entrance - Redcap Ember Forge Cavern",
			{ redcapGateholdPos.x + 1.30f, 0.0f, redcapGateholdPos.z + 0.45f }, { 0.68f, 0.24f, 0.12f, 1.0f });

		auto addSettlementIndustry = [&](const char* baseName, const char* label,
			const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& color) {
			AddIsekaiVisualPrimitive(desc, (std::string(baseName) + ".Workshop").c_str(), PrimitiveMeshKind::Cube,
				{ position.x, 0.58f, position.z }, { 1.42f, 1.04f, 1.08f }, color);
			AddIsekaiVisualPrimitive(desc, (std::string(baseName) + ".Chimney").c_str(), PrimitiveMeshKind::Cylinder,
				{ position.x + 0.42f, 1.38f, position.z - 0.24f }, { 0.28f, 0.92f, 0.28f }, { 0.28f, 0.25f, 0.22f, 1.0f });
			AddIsekaiStaticInteractable(desc, (std::string(baseName) + ".Interact").c_str(), label,
				EcsInteractableKind::Pickup, position, 0.0f, 0.48f, 0.52f, false);
		};
		addSettlementIndustry("Isekai.Overworld.Industry.GreenfallApothecary",
			"Settlement Industry - Greenfall Moonleaf Apothecary",
			{ greenfallPos.x - 1.86f, 0.0f, greenfallPos.z - 0.76f }, { 0.28f, 0.52f, 0.34f, 1.0f });
		addSettlementIndustry("Isekai.Overworld.Industry.IronfordSkyforge",
			"Settlement Industry - Ironford Skyforge Cooperative",
			{ ironfordPos.x + 1.92f, 0.0f, ironfordPos.z - 0.78f }, { 0.40f, 0.46f, 0.54f, 1.0f });
		// R23 Ironford forge-cant contexts. These are three metre-scale work
		// situations, not floating glyph collectibles: each mark is learned from a
		// supported tool station placed 6-9 m from the existing Skyforge registry.
		const DirectX::XMFLOAT3 cantHammer = { ironfordPos.x + 7.20f, 0.0f, ironfordPos.z - 0.78f };
		const DirectX::XMFLOAT3 cantScale = { ironfordPos.x + 1.92f, 0.0f, ironfordPos.z - 7.20f };
		const DirectX::XMFLOAT3 cantBell = { ironfordPos.x - 4.60f, 0.0f, ironfordPos.z - 0.78f };
		// Hammer floor: stone pad, connected anvil, and a hammer resting across it.
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Hammer.Pad", PrimitiveMeshKind::Cube,
			{ cantHammer.x, 0.12f, cantHammer.z }, { 1.55f, 0.18f, 1.28f }, { 0.30f, 0.31f, 0.33f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Hammer.AnvilFoot", PrimitiveMeshKind::Cube,
			{ cantHammer.x, 0.46f, cantHammer.z }, { 0.54f, 0.56f, 0.48f }, { 0.24f, 0.28f, 0.31f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Hammer.AnvilTop", PrimitiveMeshKind::Cube,
			{ cantHammer.x, 0.80f, cantHammer.z }, { 1.02f, 0.22f, 0.52f }, { 0.38f, 0.43f, 0.47f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Hammer.Handle", PrimitiveMeshKind::Cube,
			{ cantHammer.x + 0.16f, 1.03f, cantHammer.z }, { 0.90f, 0.14f, 0.14f }, { 0.42f, 0.25f, 0.12f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Hammer.Head", PrimitiveMeshKind::Cube,
			{ cantHammer.x - 0.31f, 1.03f, cantHammer.z }, { 0.32f, 0.48f, 0.32f }, { 0.30f, 0.34f, 0.37f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.IronfordCant.Hammer.Interact",
			"Ironford Forge Cant Context - Hammer Mark - observe striking work",
			EcsInteractableKind::Pickup, cantHammer, 0.0f, 0.48f, 0.55f, false);
		// Cargo scale: a grounded column, beam, fulcrum, and two pans hanging from
		// short attached supports. The silhouette reads as measurement at a glance.
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Scale.Pad", PrimitiveMeshKind::Cube,
			{ cantScale.x, 0.12f, cantScale.z }, { 1.70f, 0.18f, 1.24f }, { 0.35f, 0.30f, 0.24f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Scale.Post", PrimitiveMeshKind::Cube,
			{ cantScale.x, 0.78f, cantScale.z }, { 0.22f, 1.20f, 0.22f }, { 0.33f, 0.36f, 0.38f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Scale.Beam", PrimitiveMeshKind::Cube,
			{ cantScale.x, 1.34f, cantScale.z }, { 1.58f, 0.16f, 0.20f }, { 0.46f, 0.38f, 0.24f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Scale.Fulcrum", PrimitiveMeshKind::Octahedron,
			{ cantScale.x, 1.34f, cantScale.z }, { 0.30f, 0.36f, 0.30f }, { 0.76f, 0.56f, 0.20f, 1.0f });
		for (int side = -1; side <= 1; side += 2) {
			const float x = cantScale.x + static_cast<float>(side) * 0.64f;
			AddIsekaiVisualPrimitive(desc, side < 0 ? "Isekai.Overworld.IronfordCant.Scale.Hanger.Left" : "Isekai.Overworld.IronfordCant.Scale.Hanger.Right", PrimitiveMeshKind::Cube,
				{ x, 1.02f, cantScale.z }, { 0.08f, 0.56f, 0.08f }, { 0.58f, 0.45f, 0.25f, 1.0f });
			AddIsekaiVisualPrimitive(desc, side < 0 ? "Isekai.Overworld.IronfordCant.Scale.Pan.Left" : "Isekai.Overworld.IronfordCant.Scale.Pan.Right", PrimitiveMeshKind::Cylinder,
				{ x, 0.72f, cantScale.z }, { 0.58f, 0.10f, 0.58f }, { 0.48f, 0.50f, 0.51f, 1.0f });
		}
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.IronfordCant.Scale.Interact",
			"Ironford Forge Cant Context - Scale Mark - observe declared weight",
			EcsInteractableKind::Pickup, cantScale, 0.0f, 0.48f, 0.55f, false);
		// Stop-bell: high-contrast red frame, hanging bronze bell, and a low safety
		// rail. Nothing hovers; every part meets the frame or pad.
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Bell.Pad", PrimitiveMeshKind::Cube,
			{ cantBell.x, 0.12f, cantBell.z }, { 1.46f, 0.18f, 1.28f }, { 0.31f, 0.29f, 0.27f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Bell.Post", PrimitiveMeshKind::Cube,
			{ cantBell.x, 1.08f, cantBell.z }, { 0.22f, 1.88f, 0.22f }, { 0.55f, 0.17f, 0.12f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Bell.Arm", PrimitiveMeshKind::Cube,
			{ cantBell.x + 0.48f, 1.88f, cantBell.z }, { 0.96f, 0.18f, 0.22f }, { 0.55f, 0.17f, 0.12f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Bell.Body", PrimitiveMeshKind::Cone,
			{ cantBell.x + 0.78f, 1.46f, cantBell.z }, { 0.58f, 0.72f, 0.58f }, { 0.78f, 0.51f, 0.16f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Bell.Clapper", PrimitiveMeshKind::Sphere,
			{ cantBell.x + 0.78f, 1.08f, cantBell.z }, { 0.18f, 0.18f, 0.18f }, { 0.35f, 0.30f, 0.24f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.IronfordCant.Bell.Interact",
			"Ironford Forge Cant Context - Bell Mark - observe stop-hammer safety",
			EcsInteractableKind::Pickup, cantBell, 0.0f, 0.48f, 0.55f, false);
		const IsekaiSandboxIronfordCantFeedback cantRegistry =
			BuildIsekaiSandboxIronfordCantFeedback();
		if (cantRegistry.completed) {
			const DirectX::XMFLOAT4 plateColor = cantRegistry.licensed
				? DirectX::XMFLOAT4{ 0.20f, 0.64f, 0.42f, 1.0f }
				: cantRegistry.outcome == IsekaiSandboxIronfordCantOutcome::Provisional
				? DirectX::XMFLOAT4{ 0.24f, 0.48f, 0.72f, 1.0f }
				: DirectX::XMFLOAT4{ 0.74f, 0.22f, 0.14f, 1.0f };
			AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Registry.Plate", PrimitiveMeshKind::Cube,
				{ ironfordPos.x + 1.92f, 1.38f, ironfordPos.z - 1.36f },
				{ 0.92f, 0.42f, 0.10f }, plateColor);
			AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.IronfordCant.Registry.Stamp", PrimitiveMeshKind::Octahedron,
				{ ironfordPos.x + 1.92f, 1.38f, ironfordPos.z - 1.48f },
				{ 0.28f, 0.28f, 0.12f }, { 0.92f, 0.72f, 0.24f, 1.0f });
		}
		addSettlementIndustry("Isekai.Overworld.Industry.SunmarketScaleweaver",
			"Settlement Industry - Sunmarket Scaleweaver Row",
			{ sunmarketPos.x - 1.84f, 0.0f, sunmarketPos.z - 0.72f }, { 0.62f, 0.36f, 0.24f, 1.0f });
		addSettlementIndustry("Isekai.Overworld.Industry.DuskwoodMooncapFermentary",
			"Settlement Industry - Duskwood Mooncap Fermentary",
			{ duskwoodManorPos.x + 1.76f, 0.0f, duskwoodManorPos.z - 0.72f }, { 0.30f, 0.50f, 0.38f, 1.0f });
		addSettlementIndustry("Isekai.Overworld.Industry.FrostmereFrostwardLodge",
			"Settlement Industry - Frostmere Frostward Lodge",
			{ frostmerePos.x + 1.76f, 0.0f, frostmerePos.z - 0.72f }, { 0.44f, 0.62f, 0.70f, 1.0f });
		addSettlementIndustry("Isekai.Overworld.Industry.SunglassMirageLanternWorks",
			"Settlement Industry - Sunglass Mirage Lantern Works",
			{ sunglassOasisPos.x + 1.82f, 0.0f, sunglassOasisPos.z - 0.74f }, { 0.78f, 0.48f, 0.18f, 1.0f });

		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Region.Duskwood.Resource.MooncapSpores",
			PrimitiveMeshKind::Sphere, { duskwoodGrottoPos.x + 1.20f, 0.48f, duskwoodGrottoPos.z + 0.34f },
			{ 0.78f, 0.42f, 0.78f }, { 0.44f, 0.76f, 0.58f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Region.Duskwood.Resource.MooncapSpores.Interact",
			"Frontier Resource Site - Duskwood Mooncap Grotto", EcsInteractableKind::Pickup,
			{ duskwoodGrottoPos.x + 1.20f, 0.0f, duskwoodGrottoPos.z + 0.34f }, 0.0f, 0.46f, 0.52f, false);
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Region.Frostmere.Resource.SpiritSalt",
			PrimitiveMeshKind::Cone, { frostmereReedsPos.x, 0.54f, frostmereReedsPos.z },
			{ 0.88f, 0.92f, 0.88f }, { 0.64f, 0.82f, 0.90f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Region.Frostmere.Resource.SpiritSalt.Interact",
			"Frontier Resource Site - Frostmere Spirit-Salt Reeds", EcsInteractableKind::Pickup,
			frostmereReedsPos, 0.0f, 0.46f, 0.52f, false);
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Region.Sunglass.Resource.SunshardSand",
			PrimitiveMeshKind::Sphere, { sunglassDunesPos.x, 0.48f, sunglassDunesPos.z },
			{ 0.92f, 0.36f, 0.92f }, { 0.96f, 0.68f, 0.22f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Region.Sunglass.Resource.SunshardSand.Interact",
			"Frontier Resource Site - Sunglass Sunshard Dunes", EcsInteractableKind::Pickup,
			sunglassDunesPos, 0.0f, 0.46f, 0.52f, false);
		addDeepLairEntrance("Isekai.Overworld.Region.Duskwood.DeepLair.BlackAntlerWarren",
			"Deep Lair Entrance - Black Antler Root Warren", duskwoodWarrenPos, { 0.24f, 0.38f, 0.22f, 1.0f });
		addDeepLairEntrance("Isekai.Overworld.Region.Frostmere.DeepLair.DrownedBellCrypt",
			"Deep Lair Entrance - Drowned Bell Ice Crypt", frostmereCryptPos, { 0.40f, 0.60f, 0.70f, 1.0f });
		addDeepLairEntrance("Isekai.Overworld.Region.Sunglass.DeepLair.GlassLabyrinth",
			"Deep Lair Entrance - Mirage Serpent Glass Labyrinth", sunglassLabyrinthPos, { 0.78f, 0.52f, 0.18f, 1.0f });

		auto addRegionalService = [&](const char* baseName, const char* label,
			const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& color) {
			AddIsekaiVisualPrimitive(desc, (std::string(baseName) + ".Marker").c_str(), PrimitiveMeshKind::Cylinder,
				{ position.x, 0.74f, position.z }, { 0.68f, 1.38f, 0.68f }, color);
			AddIsekaiVisualPrimitive(desc, (std::string(baseName) + ".Crest").c_str(), PrimitiveMeshKind::Sphere,
				{ position.x, 1.54f, position.z }, { 0.38f, 0.38f, 0.38f },
				{ color.x * 1.18f, color.y * 1.18f, color.z * 1.18f, 1.0f });
			AddIsekaiStaticInteractable(desc, (std::string(baseName) + ".Interact").c_str(), label,
				EcsInteractableKind::Pickup, position, 0.0f, 0.48f, 0.52f, false);
		};
		addRegionalService("Isekai.Overworld.Region.Duskwood.Service.BeastfolkInn",
			"Regional Service - Duskwood Moon-Horn Beastfolk Inn", duskwoodInnPos, { 0.52f, 0.34f, 0.18f, 1.0f });
		addRegionalService("Isekai.Overworld.Region.Duskwood.Service.Wardstone",
			"Regional Service - Duskwood Ancient Wardstone", duskwoodWardstonePos, { 0.26f, 0.56f, 0.42f, 1.0f });
		addRegionalService("Isekai.Overworld.Region.Duskwood.Service.ThornLord",
			"Regional Service - Duskwood Thorn Lord Manor", duskwoodManorPos, { 0.38f, 0.46f, 0.20f, 1.0f });
		addRegionalService("Isekai.Overworld.Region.Frostmere.Service.SteamFoxSpring",
			"Regional Service - Frostmere Steam Fox Hot Spring", frostmereSpringPos, { 0.54f, 0.72f, 0.74f, 1.0f });
		addRegionalService("Isekai.Overworld.Region.Frostmere.Service.AuroraShrine",
			"Regional Service - Frostmere Aurora Shrine", frostmereShrinePos, { 0.48f, 0.66f, 0.88f, 1.0f });
		addRegionalService("Isekai.Overworld.Region.Frostmere.Service.WhitePineWatch",
			"Regional Service - Frostmere White Pine Watch", frostmereWatchPos, { 0.66f, 0.72f, 0.74f, 1.0f });
		addRegionalService("Isekai.Overworld.Region.Sunglass.Service.Caravanserai",
			"Regional Service - Sunglass Nine-Tail Caravanserai", sunglassCaravanseraiPos, { 0.76f, 0.42f, 0.16f, 1.0f });
		addRegionalService("Isekai.Overworld.Region.Sunglass.Service.PrismObelisk",
			"Regional Service - Sunglass Prism Obelisk", sunglassObeliskPos, { 0.88f, 0.66f, 0.24f, 1.0f });
		addRegionalService("Isekai.Overworld.Region.Sunglass.Service.OasisCouncil",
			"Regional Service - Sunglass Scale-Sage Oasis Council", sunglassCouncilPos, { 0.36f, 0.58f, 0.42f, 1.0f });
		const DirectX::XMFLOAT3 sunglassBoardPos =
			{ sunglassCouncilPos.x + 1.35f, 0.0f, sunglassCouncilPos.z + 0.62f };
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Region.Sunglass.CompactBoard.PostLeft",
			PrimitiveMeshKind::Cube, { sunglassBoardPos.x - 0.38f, 0.72f, sunglassBoardPos.z },
			{ 0.16f, 1.42f, 0.16f }, { 0.30f, 0.18f, 0.10f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Region.Sunglass.CompactBoard.PostRight",
			PrimitiveMeshKind::Cube, { sunglassBoardPos.x + 0.38f, 0.72f, sunglassBoardPos.z },
			{ 0.16f, 1.42f, 0.16f }, { 0.30f, 0.18f, 0.10f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Region.Sunglass.CompactBoard.Panel",
			PrimitiveMeshKind::Cube, { sunglassBoardPos.x, 1.10f, sunglassBoardPos.z },
			{ 1.12f, 0.72f, 0.14f }, { 0.62f, 0.36f, 0.16f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Overworld.Region.Sunglass.CompactBoard.Crest",
			PrimitiveMeshKind::Sphere, { sunglassBoardPos.x, 1.56f, sunglassBoardPos.z },
			{ 0.24f, 0.24f, 0.24f }, { 0.34f, 0.72f, 0.58f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Overworld.Region.Sunglass.CompactBoard.Interact",
			"Sunglass Compact Board - council charters, caravan work and oasis applicants",
			EcsInteractableKind::Pickup,
			sunglassBoardPos,
			0.0f, 0.50f, 0.54f, false);

		auto addWaystation = [&](const char* baseName, const char* label, const DirectX::XMFLOAT3& position) {
			AddIsekaiVisualPrimitive(desc, (std::string(baseName) + ".Post").c_str(), PrimitiveMeshKind::Cylinder,
				{ position.x, 0.92f, position.z }, { 0.22f, 1.78f, 0.22f }, { 0.30f, 0.22f, 0.14f, 1.0f });
			AddIsekaiVisualPrimitive(desc, (std::string(baseName) + ".Sign").c_str(), PrimitiveMeshKind::Cube,
				{ position.x, 1.42f, position.z }, { 0.94f, 0.42f, 0.12f }, { 0.72f, 0.52f, 0.20f, 1.0f });
			AddIsekaiStaticInteractable(desc, (std::string(baseName) + ".Interact").c_str(), label,
				EcsInteractableKind::Pickup, position, 0.0f, 0.44f, 0.50f, false);
		};
		addWaystation("Isekai.Overworld.Waystation.Greenfall", "Regional Waystation - Greenfall Coach Stop",
			{ greenfallPos.x + 2.12f, 0.0f, greenfallPos.z + 0.62f });
		addWaystation("Isekai.Overworld.Waystation.Ironford", "Regional Waystation - Ironford North Gate",
			{ ironfordPos.x - 2.08f, 0.0f, ironfordPos.z - 0.62f });
		addWaystation("Isekai.Overworld.Waystation.Sunmarket", "Regional Waystation - Sunmarket Bell Coach",
			{ sunmarketPos.x + 2.08f, 0.0f, sunmarketPos.z + 0.64f });
		addWaystation("Isekai.Overworld.Waystation.AshenCamp", "Regional Waystation - Ashen Ridge Supply Coach",
			{ ashenCampPos.x - 1.94f, 0.0f, ashenCampPos.z - 0.74f });
		addWaystation("Isekai.Overworld.Waystation.Duskwood", "Regional Waystation - Duskwood Thorn Manor Coach",
			{ duskwoodManorPos.x - 1.84f, 0.0f, duskwoodManorPos.z + 0.72f });
		addWaystation("Isekai.Overworld.Waystation.Frostmere", "Regional Waystation - Frostmere Aurora Sled",
			{ frostmerePos.x - 1.84f, 0.0f, frostmerePos.z + 0.72f });
		addWaystation("Isekai.Overworld.Waystation.Sunglass", "Regional Waystation - Sunglass Sand-Skiff Post",
			{ sunglassOasisPos.x - 1.86f, 0.0f, sunglassOasisPos.z + 0.72f });
	}

	void AddWildForestLocalScene(GameplayTestLevelDesc& desc, const IsekaiSandboxState& sandbox) {
		const DirectX::XMFLOAT4 grass = FindBlockColor(sandbox, "grass_plain", { 0.31f, 0.64f, 0.36f, 1.0f });
		const DirectX::XMFLOAT4 path = { 0.54f, 0.47f, 0.31f, 1.0f };
		const DirectX::XMFLOAT4 leaf = { 0.16f, 0.48f, 0.24f, 1.0f };
		const DirectX::XMFLOAT4 darkLeaf = { 0.10f, 0.34f, 0.18f, 1.0f };
		const DirectX::XMFLOAT4 wood = { 0.42f, 0.26f, 0.13f, 1.0f };
		const DirectX::XMFLOAT4 herb = { 0.18f, 0.72f, 0.36f, 1.0f };
		const DirectX::XMFLOAT4 stone = { 0.38f, 0.42f, 0.42f, 1.0f };
		int tileIndex = 0;
		for (int z = -12; z <= 12; ++z) {
			for (int x = -12; x <= 12; ++x) {
				const bool centerLane = (std::abs(x) <= 1 && std::abs(z) <= 9) || (std::abs(z) <= 1 && std::abs(x) <= 7);
				char name[80] = {};
				std::snprintf(name, sizeof(name), "Isekai.WildForest.Local.Tile.%03d", tileIndex++);
				AddIsekaiMapTile(
					desc,
					name,
					IsekaiSandboxScale::WildForestGrid(static_cast<float>(x), 0.0f, static_cast<float>(z)),
					centerLane ? path : grass,
					centerLane ? 0.13f : 0.12f);
			}
		}

		for (int i = 0; i < 7; ++i) {
			char name[80] = {};
			std::snprintf(name, sizeof(name), "Isekai.WildForest.Local.Path.Tile.%02d", i);
			AddIsekaiMapTile(desc, name, IsekaiSandboxScale::WildForestGrid(-12.0f + static_cast<float>(i), 0.0f, 0.0f), path, 0.13f);
		}
		AddIsekaiGroundCollision(
			desc,
			"Isekai.WildForest.Ground.Clearing",
			IsekaiSandboxScale::WildForestGrid(0.0f, 0.065f, 0.0f),
			{ 75.0f, 0.13f, 75.0f });

		auto forestPoint = [](float x, float z) {
			return IsekaiSandboxScale::WildForestGrid(x, 0.0f, z);
		};
		const DirectX::XMFLOAT4 cutWood = { 0.68f, 0.46f, 0.24f, 1.0f };
		const DirectX::XMFLOAT4 hide = { 0.48f, 0.30f, 0.18f, 1.0f };
		const DirectX::XMFLOAT4 goblinPaint = { 0.56f, 0.14f, 0.10f, 1.0f };
		AddIsekaiTreeAsset(desc, "Isekai.WildForest.Asset.Tree.NW", forestPoint(-8.50f, -8.25f), wood, darkLeaf, leaf, 0);
		AddIsekaiTreeAsset(desc, "Isekai.WildForest.Asset.Tree.NE", forestPoint(8.50f, -8.15f), wood, leaf, darkLeaf, 1);
		AddIsekaiTreeAsset(desc, "Isekai.WildForest.Asset.Tree.SW", forestPoint(-8.65f, 8.20f), wood, leaf, darkLeaf, 2);
		AddIsekaiTreeAsset(desc, "Isekai.WildForest.Asset.Tree.SE", forestPoint(8.60f, 8.25f), wood, darkLeaf, leaf, 3);
		AddIsekaiTreeAsset(desc, "Isekai.WildForest.Asset.Tree.W", forestPoint(-10.25f, 0.15f), wood, leaf, darkLeaf, 4);
		AddIsekaiTreeAsset(desc, "Isekai.WildForest.Asset.Tree.E", forestPoint(10.15f, -0.20f), wood, darkLeaf, leaf, 5);
		AddIsekaiTreeAsset(desc, "Isekai.WildForest.Asset.Tree.N", forestPoint(0.60f, -10.60f), wood, leaf, darkLeaf, 6);
		AddIsekaiTreeAsset(desc, "Isekai.WildForest.Asset.Tree.S", forestPoint(-0.80f, 10.45f), wood, darkLeaf, leaf, 7);
		AddIsekaiTreeAsset(desc, "Isekai.WildForest.Asset.Tree.InnerA", forestPoint(-6.60f, -3.85f), wood, leaf, darkLeaf, 8);
		AddIsekaiTreeAsset(desc, "Isekai.WildForest.Asset.Tree.InnerB", forestPoint(6.80f, 4.70f), wood, darkLeaf, leaf, 9);
		AddIsekaiTreeAsset(desc, "Isekai.WildForest.Asset.Tree.InnerC", forestPoint(4.55f, -6.35f), wood, leaf, darkLeaf, 10);
		AddIsekaiTreeAsset(desc, "Isekai.WildForest.Asset.Tree.InnerD", forestPoint(-6.95f, 6.30f), wood, darkLeaf, leaf, 11);

		AddIsekaiRockClusterAsset(desc, "Isekai.WildForest.Asset.Rock.A", forestPoint(-4.75f, -3.15f), stone, darkLeaf, 1.0f);
		AddIsekaiRockClusterAsset(desc, "Isekai.WildForest.Asset.Rock.B", forestPoint(5.85f, 3.05f), stone, darkLeaf, 0.82f);
		AddIsekaiRockClusterAsset(desc, "Isekai.WildForest.Asset.Rock.C", forestPoint(2.70f, -5.20f), stone, leaf, 0.90f);
		AddIsekaiRockClusterAsset(desc, "Isekai.WildForest.Asset.Rock.D", forestPoint(-6.10f, 3.45f), stone, leaf, 0.76f);
		AddIsekaiFallenLogAsset(desc, "Isekai.WildForest.Asset.FallenLog.A", forestPoint(-1.80f, -5.65f), 0.10f, 3.35f, wood, cutWood, darkLeaf);
		AddIsekaiFallenLogAsset(desc, "Isekai.WildForest.Asset.FallenLog.B", forestPoint(4.95f, 1.05f), kIsekaiPi * 0.48f, 2.95f, wood, cutWood, leaf);
		AddIsekaiHerbPatchAsset(desc, "Isekai.WildForest.Asset.ClearingFlowers", forestPoint(-2.35f, 4.30f), herb, { 0.84f, 0.62f, 0.94f, 1.0f });
		AddIsekaiHerbPatchAsset(desc, "Isekai.WildForest.Asset.HerbPatch", forestPoint(-4.15f, 5.55f), herb, { 0.94f, 0.86f, 0.40f, 1.0f });
		AddIsekaiSupplyCrateAsset(desc, "Isekai.WildForest.Asset.BanditCover.CrateA", forestPoint(3.95f, -2.95f), { 0.42f, 0.28f, 0.15f, 1.0f }, { 0.24f, 0.14f, 0.08f, 1.0f });
		AddIsekaiSupplyCrateAsset(desc, "Isekai.WildForest.Asset.BanditCover.CrateB", forestPoint(4.55f, -2.50f), { 0.38f, 0.24f, 0.12f, 1.0f }, { 0.22f, 0.12f, 0.07f, 1.0f });
		AddIsekaiCampfireAsset(desc, "Isekai.WildForest.Asset.Campfire.RestClearing", forestPoint(-0.40f, 2.95f), stone, wood, { 1.0f, 0.48f, 0.12f, 1.0f });
		const DirectX::XMFLOAT3 trailKitchen = forestPoint(1.35f, 2.95f);
		AddIsekaiTrailKitchenAsset(desc, "Isekai.WildForest.Asset.TrailKitchen", trailKitchen,
			wood, { 0.20f, 0.23f, 0.25f, 1.0f }, herb);
		AddIsekaiCampfireAsset(desc, "Isekai.WildForest.Asset.GoblinCamp.Campfire", forestPoint(5.20f, -4.40f), stone, wood, { 1.0f, 0.34f, 0.08f, 1.0f });
		AddIsekaiSupplyCrateAsset(desc, "Isekai.WildForest.Asset.GoblinCamp.CrateA", forestPoint(6.30f, -4.85f), { 0.38f, 0.24f, 0.12f, 1.0f }, goblinPaint);
		AddIsekaiSupplyCrateAsset(desc, "Isekai.WildForest.Asset.GoblinCamp.CrateB", forestPoint(4.20f, -5.10f), { 0.32f, 0.20f, 0.10f, 1.0f }, goblinPaint);
		AddIsekaiGoblinLeanToAsset(desc, "Isekai.WildForest.Asset.GoblinCamp.LeanTo", forestPoint(5.60f, -6.10f), wood, hide, goblinPaint);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.GoblinCamp.Flag", "Post", PrimitiveMeshKind::Cylinder,
			forestPoint(5.95f, -3.25f), { 0.0f, 1.10f, 0.0f }, { 0.16f, 2.20f, 0.16f }, wood);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.GoblinCamp.Flag", "SpearTip", PrimitiveMeshKind::Pyramid,
			forestPoint(5.95f, -3.25f), { 0.0f, 2.30f, 0.0f }, { 0.34f, 0.42f, 0.34f }, stone);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.GoblinCamp.Flag", "TornCloth", PrimitiveMeshKind::Wedge,
			forestPoint(5.95f, -3.25f), { 0.44f, 1.68f, 0.0f }, { 0.92f, 0.66f, 0.12f }, goblinPaint);
		AddIsekaiFenceRunAsset(desc, "Isekai.WildForest.Asset.GoblinCamp.Fence.North", forestPoint(5.20f, -6.25f), 5.10f, true, wood, false);
		AddIsekaiFenceRunAsset(desc, "Isekai.WildForest.Asset.GoblinCamp.Fence.West", forestPoint(3.30f, -4.55f), 3.80f, false, wood, false);
		// R7 Moonpath landmarks are authored as three distinct silhouettes with
		// generous metre-scale separation. They reuse the forest's existing routes
		// and threat pocket instead of adding another cluster of floating markers.
		const DirectX::XMFLOAT3 westCairn = forestPoint(-6.60f, -0.90f);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.Moonpath.WestCairn", "Base", PrimitiveMeshKind::Cube,
			westCairn, { 0.0f, 0.16f, 0.0f }, { 1.45f, 0.30f, 1.10f }, stone);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.Moonpath.WestCairn", "Stone.Low", PrimitiveMeshKind::Octahedron,
			westCairn, { -0.10f, 0.55f, 0.02f }, { 0.90f, 0.62f, 0.76f }, IsekaiTownVoxelTint(stone, 1.12f));
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.Moonpath.WestCairn", "Stone.High", PrimitiveMeshKind::Octahedron,
			westCairn, { 0.12f, 1.02f, -0.03f }, { 0.58f, 0.48f, 0.52f }, IsekaiTownVoxelTint(stone, 0.88f));
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.Moonpath.WestCairn", "TrailCord", PrimitiveMeshKind::Wedge,
			westCairn, { 0.0f, 0.76f, -0.46f }, { 0.72f, 0.13f, 0.08f }, { 0.22f, 0.70f, 0.48f, 1.0f });

		const DirectX::XMFLOAT3 raiderSignpost = forestPoint(4.20f, -2.20f);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.Moonpath.RaiderSignpost", "Post", PrimitiveMeshKind::Cylinder,
			raiderSignpost, { 0.0f, 1.10f, 0.0f }, { 0.18f, 2.20f, 0.18f }, wood);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.Moonpath.RaiderSignpost", "Board", PrimitiveMeshKind::Cube,
			raiderSignpost, { 0.18f, 1.68f, 0.0f }, { 1.28f, 0.48f, 0.14f }, cutWood);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.Moonpath.RaiderSignpost", "WarningSlashA", PrimitiveMeshKind::Wedge,
			raiderSignpost, { 0.04f, 1.68f, -0.10f }, { 0.16f, 0.54f, 0.08f }, { 0.72f, 0.16f, 0.12f, 1.0f });
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.Moonpath.RaiderSignpost", "WarningSlashB", PrimitiveMeshKind::Wedge,
			raiderSignpost, { 0.34f, 1.68f, -0.10f }, { 0.16f, 0.54f, 0.08f }, { 0.72f, 0.16f, 0.12f, 1.0f });

		const DirectX::XMFLOAT3 shrineOverlook = forestPoint(0.40f, -7.40f);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.Moonpath.ShrineOverlook", "Foundation", PrimitiveMeshKind::Cylinder,
			shrineOverlook, { 0.0f, 0.20f, 0.0f }, { 1.55f, 0.34f, 1.55f }, stone);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.Moonpath.ShrineOverlook", "Pillar.Left", PrimitiveMeshKind::Cube,
			shrineOverlook, { -0.62f, 1.05f, 0.0f }, { 0.30f, 1.72f, 0.34f }, IsekaiTownVoxelTint(stone, 0.92f));
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.Moonpath.ShrineOverlook", "Pillar.Right", PrimitiveMeshKind::Cube,
			shrineOverlook, { 0.62f, 1.05f, 0.0f }, { 0.30f, 1.72f, 0.34f }, IsekaiTownVoxelTint(stone, 0.92f));
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.Moonpath.ShrineOverlook", "Lintel", PrimitiveMeshKind::Wedge,
			shrineOverlook, { 0.0f, 2.00f, 0.0f }, { 1.74f, 0.36f, 0.42f }, IsekaiTownVoxelTint(stone, 1.08f));
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.Asset.Moonpath.ShrineOverlook", "MoonRune", PrimitiveMeshKind::Octahedron,
			shrineOverlook, { 0.0f, 1.22f, -0.28f }, { 0.42f, 0.62f, 0.16f }, { 0.38f, 0.82f, 0.78f, 1.0f });

		// R16 Ley Hollow is the player's first real spell lesson. Every hovering
		// rune is visibly socketed into a stem and plinth, so the silhouettes read
		// as deliberate practice targets rather than unexplained floating blocks.
		const DirectX::XMFLOAT3 leyDais = IsekaiSandboxScale::WildForestLeyDaisPosition();
		const DirectX::XMFLOAT3 leyLecturer = IsekaiSandboxScale::WildForestLeyLecturerPosition();
		const DirectX::XMFLOAT4 leyStone = { 0.27f, 0.31f, 0.39f, 1.0f };
		const DirectX::XMFLOAT4 leyCyan = { 0.18f, 0.78f, 0.86f, 1.0f };
		const DirectX::XMFLOAT4 leyViolet = { 0.60f, 0.34f, 0.88f, 1.0f };
		const DirectX::XMFLOAT4 leyGold = { 0.92f, 0.68f, 0.18f, 1.0f };
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.ArcanePrimer.Dais", "Foundation", PrimitiveMeshKind::Cylinder,
			leyDais, { 0.0f, 0.18f, 0.0f }, { 2.70f, 0.34f, 2.70f }, leyStone);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.ArcanePrimer.Dais", "Inlay", PrimitiveMeshKind::Cylinder,
			leyDais, { 0.0f, 0.37f, 0.0f }, { 2.16f, 0.07f, 2.16f }, leyViolet);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.ArcanePrimer.Dais", "LecternPost", PrimitiveMeshKind::Cube,
			leyDais, { -0.78f, 0.92f, 0.0f }, { 0.20f, 1.14f, 0.20f }, wood);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.ArcanePrimer.Dais", "LecternBook", PrimitiveMeshKind::Wedge,
			leyDais, { -0.78f, 1.49f, -0.04f }, { 0.92f, 0.16f, 0.68f }, { 0.76f, 0.64f, 0.42f, 1.0f });
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.ArcanePrimer.Dais", "SafetyBell", PrimitiveMeshKind::Octahedron,
			leyDais, { 0.78f, 0.62f, 0.0f }, { 0.38f, 0.54f, 0.38f }, leyGold);

		const DirectX::XMFLOAT4 leyTargetColors[3] = { leyCyan, leyViolet, leyGold };
		for (int targetIndex = 0; targetIndex < 3; ++targetIndex) {
			const DirectX::XMFLOAT3 target = IsekaiSandboxScale::WildForestLeyTargetPosition(targetIndex);
			const DirectX::XMFLOAT3 targetBase = { target.x, 0.0f, target.z };
			char targetName[96] = {};
			std::snprintf(targetName, sizeof(targetName), "Isekai.WildForest.ArcanePrimer.Target.%d", targetIndex + 1);
			AddIsekaiEnvironmentPart(desc, targetName, "Plinth", PrimitiveMeshKind::Cylinder,
				targetBase, { 0.0f, 0.16f, 0.0f }, { 1.30f, 0.28f, 1.30f }, leyStone);
			AddIsekaiEnvironmentPart(desc, targetName, "Stem", PrimitiveMeshKind::Cylinder,
				targetBase, { 0.0f, target.y * 0.50f, 0.0f }, { 0.15f, target.y, 0.15f }, IsekaiTownVoxelTint(leyStone, 1.18f));
			AddIsekaiEnvironmentPart(desc, targetName, "RuneSocket", PrimitiveMeshKind::Cylinder,
				targetBase, { 0.0f, target.y - 0.20f, 0.0f }, { 0.62f, 0.16f, 0.62f }, leyTargetColors[targetIndex]);
			AddIsekaiEnvironmentPart(desc, targetName, "Rune", PrimitiveMeshKind::Octahedron,
				targetBase, { 0.0f, target.y, 0.0f }, { 0.68f, 0.88f, 0.32f }, leyTargetColors[targetIndex]);
			AddIsekaiEnvironmentPart(desc, targetName, "OrderTab", PrimitiveMeshKind::Cube,
				targetBase, { 0.0f, 0.48f, -0.55f }, { 0.36f + 0.14f * static_cast<float>(targetIndex), 0.18f, 0.10f }, leyTargetColors[targetIndex]);
		}
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.ArcanePrimer.Lecturer",
			"Wild Forest Ley Lecturer Nib Quillspark - first spell certification",
			GameplayVoxelActorRole::Adventurer, leyLecturer, 3.14159265f, true, false, false,
			EcsVoxelSpecies::Goblin, EcsVoxelProfession::Arcanist);

		// R15 Beast Clinic is an origin-specific west-edge route. Its four destinations
		// are separated in metres and deliberately have no map pins or timer triggers.
		const DirectX::XMFLOAT3 clinicScout = forestPoint(-11.0f, 5.0f);
		const DirectX::XMFLOAT3 moonhornPatient = forestPoint(-10.15f, 5.10f);
		const DirectX::XMFLOAT3 clinicSpring = forestPoint(-10.60f, -1.05f);
		const DirectX::XMFLOAT3 clinicPen = forestPoint(-5.85f, 7.55f);
		const DirectX::XMFLOAT3 moonhornDen = forestPoint(-10.25f, 10.25f);
		const DirectX::XMFLOAT3 hunterBoundary = forestPoint(-6.25f, 0.45f);
		const DirectX::XMFLOAT4 clinicTeal = { 0.24f, 0.76f, 0.66f, 1.0f };
		const DirectX::XMFLOAT4 clinicCloth = { 0.88f, 0.84f, 0.70f, 1.0f };
		const DirectX::XMFLOAT4 hunterRed = { 0.66f, 0.18f, 0.14f, 1.0f };
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.BeastClinic.Spring", "Basin", PrimitiveMeshKind::Cylinder,
			clinicSpring, { 0.0f, 0.18f, 0.0f }, { 1.80f, 0.30f, 1.80f }, stone);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.BeastClinic.Spring", "Water", PrimitiveMeshKind::Cylinder,
			clinicSpring, { 0.0f, 0.35f, 0.0f }, { 1.48f, 0.10f, 1.48f }, { 0.24f, 0.70f, 0.82f, 0.84f });
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.BeastClinic.Spring", "ClinicRibbon", PrimitiveMeshKind::Wedge,
			clinicSpring, { 0.0f, 0.60f, -0.72f }, { 0.72f, 0.18f, 0.12f }, clinicTeal);
		AddIsekaiFenceRunAsset(desc, "Isekai.WildForest.BeastClinic.Pen.North", { clinicPen.x, clinicPen.y, clinicPen.z + 1.15f }, 3.80f, true, cutWood, false);
		AddIsekaiFenceRunAsset(desc, "Isekai.WildForest.BeastClinic.Pen.West", { clinicPen.x - 1.70f, clinicPen.y, clinicPen.z }, 2.80f, false, cutWood, false);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.BeastClinic.Pen", "TriageCloth", PrimitiveMeshKind::Wedge,
			clinicPen, { 0.0f, 1.05f, 1.02f }, { 1.12f, 0.68f, 0.10f }, clinicCloth);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.BeastClinic.Pen", "ClinicSeal", PrimitiveMeshKind::Octahedron,
			clinicPen, { 0.0f, 1.10f, 0.94f }, { 0.26f, 0.26f, 0.12f }, clinicTeal);
		AddIsekaiRockClusterAsset(desc, "Isekai.WildForest.BeastClinic.Den.Rock", moonhornDen, stone, darkLeaf, 1.16f);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.BeastClinic.Den", "Nest", PrimitiveMeshKind::Cylinder,
			moonhornDen, { 0.0f, 0.18f, 0.0f }, { 1.72f, 0.24f, 1.72f }, hide);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.BeastClinic.Den", "SnareRope", PrimitiveMeshKind::Wedge,
			moonhornDen, { 0.0f, 0.34f, -0.58f }, { 1.16f, 0.12f, 0.14f }, { 0.72f, 0.54f, 0.30f, 1.0f });
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.BeastClinic.Boundary", "Post", PrimitiveMeshKind::Cylinder,
			hunterBoundary, { 0.0f, 1.08f, 0.0f }, { 0.20f, 2.16f, 0.20f }, cutWood);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.BeastClinic.Boundary", "ClinicMark", PrimitiveMeshKind::Wedge,
			hunterBoundary, { -0.30f, 1.54f, -0.10f }, { 0.58f, 0.38f, 0.10f }, clinicTeal);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.BeastClinic.Boundary", "HunterMark", PrimitiveMeshKind::Wedge,
			hunterBoundary, { 0.30f, 1.54f, -0.10f }, { 0.58f, 0.38f, 0.10f }, hunterRed);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.BeastClinic.Scout",
			"Wild Forest Beastfolk Scout Vessa Reedstep - moonhorn patient handover",
			GameplayVoxelActorRole::Adventurer, clinicScout, 1.55f, true, false, false,
			EcsVoxelSpecies::Beastfolk, EcsVoxelProfession::Ranger);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.BeastClinic.Patient",
			"Wild Forest Moonhorn Patient - diagnose, treat, or earn trust",
			GameplayVoxelActorRole::Creature, moonhornPatient, -1.55f, true, false, false,
			EcsVoxelSpecies::Unspecified, EcsVoxelProfession::Civilian);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.BeastClinic.HunterLeader",
			"Wild Forest Boundary Hunter Oren Pike - negotiate the hunting line",
			GameplayVoxelActorRole::Guard, hunterBoundary, 2.45f, true, false, false,
			EcsVoxelSpecies::Human, EcsVoxelProfession::Ranger);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.BeastClinic.HunterShadow",
			"Wild Forest Boundary Hunter - closing on the wounded tracks",
			GameplayVoxelActorRole::Guard, { hunterBoundary.x + 1.65f, hunterBoundary.y, hunterBoundary.z - 1.10f },
			2.45f, false, false, false, EcsVoxelSpecies::Human, EcsVoxelProfession::Ranger);
		AddIsekaiStaticInteractable(desc, "Isekai.WildForest.BeastClinic.Interact.Spring",
			"Wild Forest Clinic Spring - collect clean treatment water", EcsInteractableKind::Pickup,
			clinicSpring, 0.0f, 0.52f, 0.56f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.WildForest.BeastClinic.Interact.Pen",
			"Wild Forest Clinic Pen - admit a following moonhorn patient", EcsInteractableKind::Pickup,
			clinicPen, 0.0f, 0.52f, 0.56f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.WildForest.BeastClinic.Interact.Den",
			"Wild Forest Moonhorn Den - clear snare or return patient", EcsInteractableKind::Pickup,
			moonhornDen, 0.0f, 0.52f, 0.56f, false);

		// AI_NAV_WILD_FOREST_MOONHORN_ACCORD_R25
		// This is a separate southeast field route, not another interaction in the
		// clinic or campfire cluster. Static staging stays out of ECS; the juvenile
		// and four close-range decision proxies are the only dynamic participants.
		const DirectX::XMFLOAT3 accordShelter = forestPoint(9.10f, 2.40f);
		const DirectX::XMFLOAT3 accordWind = forestPoint(9.05f, 5.15f);
		const DirectX::XMFLOAT3 accordLog = forestPoint(6.25f, 6.55f);
		const DirectX::XMFLOAT3 accordScent = forestPoint(3.15f, 8.55f);
		const DirectX::XMFLOAT4 moonCyan = { 0.30f, 0.82f, 0.84f, 1.0f };
		const DirectX::XMFLOAT4 careAmber = { 0.94f, 0.62f, 0.24f, 1.0f };
		const DirectX::XMFLOAT4 warningRed = { 0.72f, 0.18f, 0.14f, 1.0f };
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Shelter", "GroundMat",
			PrimitiveMeshKind::Cylinder, accordShelter, { 0.0f, 0.10f, 0.0f }, { 3.60f, 0.18f, 3.60f }, {}, darkLeaf);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Shelter", "Post.Left",
			PrimitiveMeshKind::Cylinder, accordShelter, { -1.35f, 1.18f, 0.55f }, { 0.18f, 2.36f, 0.18f }, {}, wood);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Shelter", "Post.Right",
			PrimitiveMeshKind::Cylinder, accordShelter, { 1.35f, 1.18f, 0.55f }, { 0.18f, 2.36f, 0.18f }, {}, wood);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Shelter", "Canopy",
			PrimitiveMeshKind::Wedge, accordShelter, { 0.0f, 2.35f, 0.52f }, { 3.35f, 0.36f, 2.10f }, { 0.0f, 0.0f, 0.0f }, hide);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Shelter", "ResonanceKnot",
			PrimitiveMeshKind::Octahedron, accordShelter, { 0.0f, 1.80f, 0.34f }, { 0.36f, 0.50f, 0.22f }, {}, moonCyan);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Shelter", "FeedTrough",
			PrimitiveMeshKind::Cube, accordShelter, { 0.0f, 0.42f, -1.05f }, { 1.65f, 0.42f, 0.55f }, {}, cutWood);

		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Wind", "Post.Left",
			PrimitiveMeshKind::Cylinder, accordWind, { -0.90f, 1.35f, 0.0f }, { 0.16f, 2.70f, 0.16f }, {}, wood);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Wind", "Post.Right",
			PrimitiveMeshKind::Cylinder, accordWind, { 0.90f, 1.35f, 0.0f }, { 0.16f, 2.70f, 0.16f }, {}, wood);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Wind", "Crossbar",
			PrimitiveMeshKind::Cube, accordWind, { 0.0f, 2.62f, 0.0f }, { 2.10f, 0.18f, 0.18f }, {}, cutWood);
		for (int reed = -2; reed <= 2; ++reed) {
			const std::string reedName = "Reed." + std::to_string(reed + 2);
			AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Wind",
				reedName.c_str(), PrimitiveMeshKind::Cylinder, accordWind,
				{ static_cast<float>(reed) * 0.30f, 2.12f - std::abs(reed) * 0.08f, 0.0f },
				{ 0.08f, 0.82f, 0.08f }, {}, reed == 0 ? moonCyan : careAmber);
		}
		AddIsekaiFallenLogAsset(desc, "Isekai.WildForest.MoonhornAccord.Crossing.Log",
			accordLog, kIsekaiPi * 0.18f, 4.20f, wood, cutWood, darkLeaf);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Crossing", "LandingMark",
			PrimitiveMeshKind::Wedge, accordLog, { 2.15f, 0.16f, 0.55f }, { 1.10f, 0.08f, 0.70f }, {}, moonCyan);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Scent", "Post",
			PrimitiveMeshKind::Cylinder, accordScent, { 0.0f, 1.25f, 0.0f }, { 0.20f, 2.50f, 0.20f }, {}, wood);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Scent", "RaiderCloth",
			PrimitiveMeshKind::Wedge, accordScent, { 0.58f, 1.66f, 0.0f }, { 1.22f, 0.72f, 0.12f }, { 0.0f, 0.0f, -0.12f }, warningRed);
		AddIsekaiEnvironmentPart(desc, "Isekai.WildForest.MoonhornAccord.Scent", "SafeKnot",
			PrimitiveMeshKind::Octahedron, accordScent, { -0.36f, 1.92f, 0.0f }, { 0.30f, 0.42f, 0.22f }, {}, moonCyan);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.MoonhornAccord.Creature",
			"Wild Forest Moonhorn Accord Shelter - prepare, guide, or establish a field role",
			GameplayVoxelActorRole::Creature, { accordShelter.x, accordShelter.y, accordShelter.z - 0.30f },
			-2.70f, true, false, false, EcsVoxelSpecies::Unspecified, EcsVoxelProfession::Civilian);
		auto& moonhornBody = desc.voxelActors.back();
		moonhornBody.reserveCombatBody = true;
		moonhornBody.enemyMaxHealth = 70.0f;
		moonhornBody.enemyMaxStamina = 60.0f;
		moonhornBody.combatHurtboxLocalCenter = { 0.0f, 0.86f, 0.10f };
		moonhornBody.enemyHurtboxHalfExtents = { 0.46f, 0.74f, 0.76f };
		AddIsekaiStaticInteractable(desc, "Isekai.WildForest.MoonhornAccord.Interact.Wind",
			"Wild Forest Moonhorn Accord Reed-Wind Chime - read the first field reaction",
			EcsInteractableKind::Pickup, accordWind, 0.0f, 0.56f, 0.58f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.WildForest.MoonhornAccord.Interact.Log",
			"Wild Forest Moonhorn Accord Fallen-Log Crossing - read the second field reaction",
			EcsInteractableKind::Pickup, accordLog, 0.0f, 0.56f, 0.58f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.WildForest.MoonhornAccord.Interact.Scent",
			"Wild Forest Moonhorn Accord Raider-Scent Post - read the third field reaction",
			EcsInteractableKind::Pickup, accordScent, 0.0f, 0.56f, 0.58f, false);

		AddIsekaiStaticInteractable(desc, "Isekai.WildForest.Interact.Herbs", "Wild Forest Herb Patch - gather wild herbs", EcsInteractableKind::Pickup, IsekaiSandboxScale::WildForestGrid(-4.15f, 0.0f, 5.55f), 0.0f, 0.54f, 0.45f, true);
		AddIsekaiStaticInteractable(desc, "Isekai.WildForest.Interact.Campfire", "Wild Forest Campfire - rest and recover", EcsInteractableKind::Pickup, IsekaiSandboxScale::WildForestGrid(-0.40f, 0.0f, 2.95f), 0.0f, 0.56f, 0.55f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.WildForest.Interact.TrailKitchen", "Settlement Industry - Wild Forest Trail Kitchen", EcsInteractableKind::Pickup, trailKitchen, 0.0f, 0.58f, 0.60f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.WildForest.Interact.Moonpath.WestCairn", "Wild Forest Moonpath West Cairn - survey with Nia", EcsInteractableKind::Pickup, westCairn, 0.0f, 0.52f, 0.52f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.WildForest.Interact.Moonpath.RaiderSignpost", "Wild Forest Moonpath Raider Signpost - survey with Nia", EcsInteractableKind::Pickup, raiderSignpost, 0.0f, 0.52f, 0.52f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.WildForest.Interact.Moonpath.ShrineOverlook", "Wild Forest Moonpath Shrine Overlook - survey with Nia", EcsInteractableKind::Pickup, shrineOverlook, 0.0f, 0.52f, 0.52f, false);
		const DirectX::XMFLOAT3 hollowBellCourier = {
			shrineOverlook.x + 1.85f, shrineOverlook.y, shrineOverlook.z + 0.65f
		};
		AddIsekaiStaticInteractable(desc, "Isekai.WildForest.Interact.HollowBellCourier.Pell",
			"Wild Forest Hollow Bell Courier Pell Thistlepost - apply licensed rescue",
			EcsInteractableKind::Pickup, hollowBellCourier, 0.0f, 0.56f, 0.60f, false);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.Npc.Courier.PellThistlepost",
			"Pell Thistlepost - injured Hollow Bell courier awaiting licensed aid",
			GameplayVoxelActorRole::Villager, hollowBellCourier, -1.25f, false, false, false,
			EcsVoxelSpecies::Halfling, EcsVoxelProfession::Civilian);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.Npc.Companion.Adventurer", "Nia Rainpaw - Beastfolk Trailguard follows and assists", GameplayVoxelActorRole::Adventurer, IsekaiSandboxScale::WildForestGrid(-2.75f, 0.0f, 1.80f), 2.45f, false, false, false, EcsVoxelSpecies::Beastfolk, EcsVoxelProfession::Ranger);
		auto& companionBody = desc.voxelActors.back();
		companionBody.reserveCombatBody = true;
		companionBody.enemyMaxHealth = IsekaiSandboxCompanionFieldCombatProfile{}.maxHealth;
		companionBody.enemyMaxStamina = 70.0f;
		companionBody.equipmentMaskOverride = IsekaiSandboxCompanionFieldCombatProfile{}.equipmentMask;
		const IsekaiSandboxNiaRosterFeedback roster = BuildIsekaiSandboxNiaRosterFeedback();
		const bool rosterThiefActive = roster.active && !roster.thiefDefeated && !roster.recovered;
		const size_t banditIndex = desc.voxelActors.size();
		AddIsekaiVoxelActor(desc,
			rosterThiefActive ? "Isekai.WildForest.Enemy.RosterThief" : "Isekai.WildForest.Enemy.Bandit",
			rosterThiefActive
				? "Roster Thief - carrying Nia's rain-ruined Trailguard names beside the raider signpost"
				: "Human Wild Forest Bandit - low level enemy preset",
			GameplayVoxelActorRole::Bandit, IsekaiSandboxScale::WildForestGrid(3.50f, 0.0f, -1.80f),
			3.14159265f, false, true, true, EcsVoxelSpecies::Human, EcsVoxelProfession::Bandit);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.GoblinCamp01.Goblin.Guard", "Goblin Camp Guard - watches the broken flag", GameplayVoxelActorRole::GoblinPlaceholder, IsekaiSandboxScale::WildForestGrid(4.55f, 0.0f, -4.10f), 1.80f, false);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.GoblinCamp01.Goblin.Sentry", "Goblin Camp Sentry - patrols the fence", GameplayVoxelActorRole::GoblinPlaceholder, IsekaiSandboxScale::WildForestGrid(6.70f, 0.0f, -4.60f), -1.30f, false);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.GoblinCamp01.Goblin.CampIdle", "Goblin Camp Idle - loiters by the fire", GameplayVoxelActorRole::GoblinPlaceholder, IsekaiSandboxScale::WildForestGrid(5.20f, 0.0f, -3.30f), 3.14159265f, false);
		AddIsekaiVoxelActor(desc, "Isekai.WildForest.GoblinCamp01.Goblin.CratePicker", "Goblin Camp Crate Picker - rummages through camp supplies", GameplayVoxelActorRole::GoblinPlaceholder, IsekaiSandboxScale::WildForestGrid(6.45f, 0.0f, -3.55f), -2.20f, false);
		if (banditIndex < desc.voxelActors.size()) {
			GameplayVoxelActorDesc& bandit = desc.voxelActors[banditIndex];
			// This is the first mandatory real-combat lesson in the school slice. It
			// must teach lock-on, one dodge and a short punish window without draining
			// the player before the later dungeon escalation.
			bandit.enemyMaxHealth = 36.0f;
			bandit.enemyMaxStamina = 36.0f;
			bandit.enemyAggroRadius = 11.5f;
			bandit.enemyLeashRadius = 16.0f;
			bandit.enemyMoveSpeed = 1.16f;
			bandit.enemyAttackRange = 1.25f;
			bandit.enemyPreferredDistance = 1.05f;
			bandit.enemyAttackCooldown = 2.60f;
			bandit.enemyInitialCooldown = 1.20f;
			bandit.enemyAllowSweepAttack = 0;
			bandit.enemyAllowPunchAttack = 0;
			bandit.enemyAllowJumpAttack = 0;
			if (rosterThiefActive) {
				bandit.enemyMaxHealth = 105.0f;
				bandit.enemyAggroRadius = 12.5f;
				bandit.enemyLeashRadius = 18.0f;
				bandit.enemyMoveSpeed = 1.48f;
				bandit.enemyAttackCooldown = 1.58f;
				bandit.enemyAllowSweepAttack = 1;
				bandit.enemyAllowPunchAttack = 1;
			}
		}
	}

	void AddOldRuinsLocalScene(GameplayTestLevelDesc& desc, const IsekaiSandboxState& sandbox) {
		const DirectX::XMFLOAT4 dungeon = FindBlockColor(sandbox, "dungeon_dark", { 0.20f, 0.20f, 0.23f, 1.0f });
		const DirectX::XMFLOAT4 floor = { 0.32f, 0.34f, 0.33f, 1.0f };
		const DirectX::XMFLOAT4 moss = { 0.18f, 0.42f, 0.28f, 1.0f };
		const DirectX::XMFLOAT4 crackedStone = { 0.45f, 0.46f, 0.43f, 1.0f };
		const DirectX::XMFLOAT4 relic = { 0.28f, 0.58f, 0.52f, 1.0f };
		const DirectX::XMFLOAT4 chestWood = { 0.44f, 0.28f, 0.13f, 1.0f };
		auto ruinsPoint = [](float x, float z) {
			return IsekaiSandboxScale::OldRuinsMeters(x, 0.0f, z);
		};
		const DirectX::XMFLOAT4 wallTrim = { 0.24f, 0.25f, 0.27f, 1.0f };
		const DirectX::XMFLOAT4 fadedBanner = { 0.18f, 0.38f, 0.46f, 1.0f };
		const DirectX::XMFLOAT4 metal = { 0.28f, 0.30f, 0.32f, 1.0f };

		// Production adoption of the relation-validated AI Native plan. Each authored
		// value is a real metre offset from the Old Ruins partition origin; the former
		// 19 x 19 macro-grid courtyard is deliberately gone.
		struct OldRuinsFloorPart {
			const char* id;
			float x;
			float z;
			float width;
			float depth;
			int palette;
		};
		const OldRuinsFloorPart floorParts[] = {
			{ "EntryCourt", 0.0f, 0.0f, 12.0f, 9.0f, 0 },
			{ "WarningCorridor", 0.0f, 8.5f, 4.0f, 8.0f, 2 },
			// Keep the accepted Construction Plan's 0.10 m overlap at both ends.
			// A 3.0 m part only touched the neighbouring AABBs exactly and could
			// expose a visible/physics seam in the default Static World build.
			{ "GuardThreshold", 0.0f, 14.0f, 4.0f, 3.2f, 2 },
			{ "GuardHall", 0.0f, 21.0f, 14.0f, 11.0f, 0 },
			{ "MineBranch", -12.0f, 25.0f, 10.0f, 9.0f, 1 },
			{ "RuneGallery", 0.0f, 31.5f, 5.0f, 10.0f, 2 },
			{ "RitualHall", 0.0f, 42.0f, 14.0f, 11.0f, 1 },
			{ "SanctumCorridor", 0.0f, 50.5f, 3.5f, 6.0f, 2 },
			{ "RelicSanctum", 0.0f, 58.0f, 11.0f, 9.0f, 0 },
			{ "ShortcutNorth", 7.0f, 57.0f, 4.0f, 8.0f, 3 },
			{ "ShortcutUpperLink", 7.0f, 52.0f, 4.0f, 3.0f, 3 },
			{ "ShortcutEast", 14.0f, 49.0f, 18.0f, 4.0f, 3 },
			{ "ShortcutLong", 21.0f, 31.0f, 4.0f, 34.0f, 3 },
			{ "ShortcutReturn", 14.0f, 12.0f, 18.0f, 4.0f, 3 },
			{ "ShortcutFinal", 8.0f, 5.0f, 4.0f, 14.0f, 3 }
		};
		// The accepted production fallback is one visible foundation under the entire
		// dungeon. The authored room floors remain 5 cm above it, so their themed
		// colours stay readable while any uncovered space resolves to solid stone.
		// Four tall retaining walls close the foundation perimeter and prevent the
		// broad safety floor from becoming an out-of-bounds route around the dungeon.
		const DirectX::XMFLOAT4 floorUnderlay = IsekaiTownVoxelTint(dungeon, 0.72f);
		const DirectX::XMFLOAT3 foundationPosition = IsekaiSandboxScale::OldRuinsMeters(3.0f, 0.15f, 29.0f);
		const DirectX::XMFLOAT3 foundationDimensions = { 43.0f, 0.30f, 69.0f };
		AddIsekaiStaticVisual(desc, "Isekai.OldRuins.Structure.FloorUnderlay.Foundation",
			PrimitiveMeshKind::Cube, foundationPosition, foundationDimensions, floorUnderlay, true);
		AddIsekaiGroundCollision(desc, "Isekai.OldRuins.Structure.FloorUnderlay.Foundation.Collision",
			foundationPosition, foundationDimensions);
		const DirectX::XMFLOAT4 outerWall = IsekaiTownVoxelTint(dungeon, 0.82f);
		AddIsekaiBox(desc, "Isekai.OldRuins.Structure.OuterShell.West",
			IsekaiSandboxScale::OldRuinsMeters(-18.75f, 3.50f, 29.0f), { 0.50f, 7.0f, 70.0f }, outerWall);
		AddIsekaiBox(desc, "Isekai.OldRuins.Structure.OuterShell.East",
			IsekaiSandboxScale::OldRuinsMeters(24.75f, 3.50f, 29.0f), { 0.50f, 7.0f, 70.0f }, outerWall);
		AddIsekaiBox(desc, "Isekai.OldRuins.Structure.OuterShell.South",
			IsekaiSandboxScale::OldRuinsMeters(3.0f, 3.50f, -5.75f), { 43.5f, 7.0f, 0.50f }, outerWall);
		AddIsekaiBox(desc, "Isekai.OldRuins.Structure.OuterShell.North",
			IsekaiSandboxScale::OldRuinsMeters(3.0f, 3.50f, 63.75f), { 43.5f, 7.0f, 0.50f }, outerWall);
		for (const OldRuinsFloorPart& part : floorParts) {
			const DirectX::XMFLOAT4 color = part.palette == 1
				? moss
				: (part.palette == 2 ? IsekaiTownVoxelTint(relic, 0.72f)
					: (part.palette == 3 ? IsekaiTownVoxelTint(dungeon, 1.18f) : floor));
			const std::string name = std::string("Isekai.OldRuins.Structure.Floor.") + part.id;
			const DirectX::XMFLOAT3 position = IsekaiSandboxScale::OldRuinsMeters(part.x, 0.175f, part.z);
			const DirectX::XMFLOAT3 dimensions = { part.width, 0.35f, part.depth };
			AddIsekaiStaticVisual(desc, name.c_str(), PrimitiveMeshKind::Cube, position, dimensions, color, true);
			AddIsekaiGroundCollision(desc, (name + ".Collision").c_str(), position, dimensions);
		}
		std::printf(
			"[IsekaiMapRevision] oldRuins=floor_continuity_v4 floorParts=%zu foundationParts=1 outerShellWalls=4 guardThresholdDepthMeters=3.20.\n",
			sizeof(floorParts) / sizeof(floorParts[0]));

		struct OldRuinsWallPart {
			const char* id;
			float x;
			float y;
			float z;
			float width;
			float height;
			float depth;
		};
		const OldRuinsWallPart wallParts[] = {
			{ "Entry.BackLeft", -4.0f, 2.2f, -4.75f, 4.0f, 4.0f, 0.5f },
			{ "Entry.BackRight", 4.0f, 2.2f, -4.75f, 4.0f, 4.0f, 0.5f },
			{ "Entry.Left", -6.25f, 2.2f, 0.0f, 0.5f, 4.0f, 9.0f },
			{ "Entry.RightSouth", 6.25f, 2.2f, -2.15f, 0.5f, 4.0f, 4.2f },
			{ "Entry.RightNorth", 6.25f, 2.2f, 3.55f, 0.5f, 4.0f, 1.9f },
			{ "Warning.Left", -2.25f, 2.3f, 8.5f, 0.5f, 4.2f, 8.0f },
			{ "Warning.Right", 2.25f, 2.3f, 8.5f, 0.5f, 4.2f, 8.0f },
			{ "Guard.LeftFront", -7.25f, 2.7f, 18.7f, 0.5f, 5.0f, 6.4f },
			{ "Guard.Right", 7.25f, 2.7f, 21.0f, 0.5f, 5.0f, 11.0f },
			{ "Guard.FrontLeft", -4.5f, 2.7f, 15.25f, 5.0f, 5.0f, 0.5f },
			{ "Guard.FrontRight", 4.5f, 2.7f, 15.25f, 5.0f, 5.0f, 0.5f },
			{ "Guard.BackLeft", -4.5f, 2.7f, 26.75f, 5.0f, 5.0f, 0.5f },
			{ "Guard.BackRight", 4.5f, 2.7f, 26.75f, 5.0f, 5.0f, 0.5f },
			{ "Mine.West", -17.25f, 2.2f, 25.0f, 0.5f, 4.0f, 9.0f },
			{ "Mine.North", -12.0f, 2.2f, 29.75f, 10.0f, 4.0f, 0.5f },
			{ "Mine.South", -12.0f, 2.2f, 20.25f, 10.0f, 4.0f, 0.5f },
			{ "Rune.Left", -2.75f, 2.5f, 31.5f, 0.5f, 4.6f, 10.0f },
			{ "Rune.Right", 2.75f, 2.5f, 31.5f, 0.5f, 4.6f, 10.0f },
			{ "Ritual.Left", -7.25f, 2.8f, 42.0f, 0.5f, 5.2f, 11.0f },
			{ "Ritual.Right", 7.25f, 2.8f, 42.0f, 0.5f, 5.2f, 11.0f },
			{ "Ritual.FrontLeft", -4.5f, 2.8f, 36.25f, 5.0f, 5.2f, 0.5f },
			{ "Ritual.FrontRight", 4.5f, 2.8f, 36.25f, 5.0f, 5.2f, 0.5f },
			{ "Ritual.BackLeft", -4.6f, 2.8f, 47.75f, 4.8f, 5.2f, 0.5f },
			{ "Ritual.BackRight", 4.6f, 2.8f, 47.75f, 4.8f, 5.2f, 0.5f },
			{ "SanctumCorridor.Left", -2.0f, 2.6f, 50.5f, 0.5f, 4.8f, 6.0f },
			{ "SanctumCorridor.Right", 2.0f, 2.6f, 50.5f, 0.5f, 4.8f, 6.0f },
			{ "Sanctum.Left", -5.75f, 2.95f, 58.0f, 0.5f, 5.5f, 9.0f },
			{ "Sanctum.RightSouth", 5.75f, 2.95f, 54.55f, 0.5f, 5.5f, 2.1f },
			{ "Sanctum.RightNorth", 5.75f, 2.95f, 60.25f, 0.5f, 5.5f, 4.5f },
			{ "Sanctum.Back", 0.0f, 2.95f, 62.75f, 11.0f, 5.5f, 0.5f },
			{ "Sanctum.FrontLeft", -3.5f, 2.95f, 53.25f, 4.0f, 5.5f, 0.5f },
			{ "Sanctum.FrontRight", 3.5f, 2.95f, 53.25f, 4.0f, 5.5f, 0.5f },
			{ "Shortcut.LongInner", 18.75f, 2.2f, 31.0f, 0.5f, 4.0f, 34.0f },
			{ "Shortcut.LongOuter", 23.25f, 2.2f, 31.0f, 0.5f, 4.0f, 34.0f },
			{ "Shortcut.EastSouth", 12.0f, 2.2f, 46.75f, 14.0f, 4.0f, 0.5f },
			{ "Shortcut.EastNorth", 16.0f, 2.2f, 51.25f, 14.0f, 4.0f, 0.5f },
			{ "Shortcut.ReturnNorth", 12.0f, 2.2f, 14.25f, 14.0f, 4.0f, 0.5f },
			{ "Shortcut.ReturnSouth", 16.5f, 2.2f, 9.75f, 13.0f, 4.0f, 0.5f },
			{ "Shortcut.FinalOuter", 10.25f, 2.2f, 5.0f, 0.5f, 4.0f, 14.0f }
		};
		for (size_t index = 0; index < sizeof(wallParts) / sizeof(wallParts[0]); ++index) {
			const OldRuinsWallPart& part = wallParts[index];
			const std::string name = std::string("Isekai.OldRuins.Structure.Wall.") + part.id;
			const DirectX::XMFLOAT4 color = (index % 4 == 0)
				? crackedStone
				: IsekaiTownVoxelTint(dungeon, 0.88f + 0.05f * static_cast<float>(index % 3));
			AddIsekaiBox(
				desc,
				name.c_str(),
				IsekaiSandboxScale::OldRuinsMeters(part.x, part.y, part.z),
				{ part.width, part.height, part.depth },
				color);
		}

		AddIsekaiBox(desc, "Isekai.OldRuins.Structure.Entry.BrokenArch",
			IsekaiSandboxScale::OldRuinsMeters(0.0f, 4.60f, -4.70f), { 4.0f, 0.70f, 0.80f }, crackedStone);
		// This strip communicates the first-combat threshold but must not behave like a
		// knee-high wall. The kinematic controller has no stair-step solver, so even a
		// 0.125 m protrusion could stop an otherwise valid retry route.
		AddIsekaiStaticVisual(desc, "Isekai.OldRuins.Structure.Warning.Threshold",
			PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::OldRuinsMeters(0.0f, 0.35f, 12.10f),
			{ 4.0f, 0.25f, 1.0f }, relic);

		AddIsekaiRuinPillarAsset(desc, "Isekai.OldRuins.Asset.Entry.LeftPillar", ruinsPoint(-2.30f, -4.10f), 4.40f, crackedStone, moss, false);
		AddIsekaiRuinPillarAsset(desc, "Isekai.OldRuins.Asset.Entry.RightPillar", ruinsPoint(2.30f, -4.10f), 4.05f, crackedStone, moss, true);
		AddIsekaiEnvironmentPart(desc, "Isekai.OldRuins.Asset.Entry.Arch", "Lintel.Left", PrimitiveMeshKind::Wedge,
			ruinsPoint(0.0f, -4.10f), { -1.18f, 4.12f, 0.0f }, { 2.52f, 0.72f, 0.86f }, { 0.0f, kIsekaiPi, 0.08f }, crackedStone);
		AddIsekaiEnvironmentPart(desc, "Isekai.OldRuins.Asset.Entry.Arch", "Lintel.Right", PrimitiveMeshKind::Wedge,
			ruinsPoint(0.0f, -4.10f), { 1.12f, 3.96f, 0.0f }, { 2.42f, 0.68f, 0.86f }, { 0.0f, 0.0f, -0.14f }, IsekaiTownVoxelTint(crackedStone, 0.84f));
		AddIsekaiEnvironmentPart(desc, "Isekai.OldRuins.Asset.Entry.Arch", "BlueRune", PrimitiveMeshKind::Octahedron,
			ruinsPoint(0.0f, -4.10f), { 0.0f, 2.54f, -0.52f }, { 0.48f, 0.72f, 0.18f }, relic);

		AddIsekaiRuinPillarAsset(desc, "Isekai.OldRuins.Asset.GuardHall.Statue", ruinsPoint(0.0f, 22.0f), 3.80f, crackedStone, moss, false);
		AddIsekaiSupplyCrateAsset(desc, "Isekai.OldRuins.Asset.GuardHall.CoverLeft", ruinsPoint(-3.60f, 21.50f), chestWood, metal);
		AddIsekaiSupplyCrateAsset(desc, "Isekai.OldRuins.Asset.GuardHall.CoverRight", ruinsPoint(3.60f, 22.40f), chestWood, metal);
		AddIsekaiRockClusterAsset(desc, "Isekai.OldRuins.Asset.Rubble.Entry", ruinsPoint(3.80f, -1.70f), crackedStone, moss, 0.88f);
		AddIsekaiRockClusterAsset(desc, "Isekai.OldRuins.Asset.Rubble.Guard", ruinsPoint(-5.60f, 17.60f), crackedStone, moss, 0.74f);
		AddIsekaiEnvironmentPart(desc, "Isekai.OldRuins.Asset.FallenLintel", "StoneBeam", PrimitiveMeshKind::Cube,
			ruinsPoint(-3.60f, -1.20f), { 0.0f, 0.48f, 0.0f }, { 3.40f, 0.56f, 0.78f }, { 0.0f, 0.24f, -0.10f }, crackedStone);
		AddIsekaiRockClusterAsset(desc, "Isekai.OldRuins.Asset.FallenLintel.Rubble", ruinsPoint(-3.20f, -0.90f), crackedStone, moss, 0.62f);
		AddIsekaiStaticInteractable(desc, "Isekai.OldRuins.Interact.DutyRoster",
			"Old Ruins Duty Roster - the next shift name has weathered away",
			EcsInteractableKind::Pickup, IsekaiSandboxScale::OldRuinsMeters(-3.60f, 0.0f, -1.20f),
			0.24f, 0.78f, 0.58f, false);
		const DirectX::XMFLOAT3 pellaRestPoint = ruinsPoint(3.45f, -1.45f);
		AddIsekaiCampfireAsset(desc, "Isekai.OldRuins.Asset.PellaRestPoint", pellaRestPoint,
			crackedStone, chestWood, { 0.96f, 0.46f, 0.16f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.OldRuins.Interact.PellaRestPoint",
			"Old Ruins Rest Point - Pella's field kit recovers health and stamina",
			EcsInteractableKind::Pickup, pellaRestPoint,
			0.0f, 0.72f, 0.70f, false, false);
		for (int runeIndex = 0; runeIndex < 3; ++runeIndex) {
			char runeName[80] = {};
			std::snprintf(runeName, sizeof(runeName), "Isekai.OldRuins.Asset.RuneGallery.Strip.%02d", runeIndex);
			const float runeSide = (runeIndex % 2 == 0) ? -2.46f : 2.46f;
			AddIsekaiStaticVisual(desc, runeName, PrimitiveMeshKind::Cube,
				IsekaiSandboxScale::OldRuinsMeters(runeSide, 1.45f, 29.0f + 2.5f * static_cast<float>(runeIndex)),
				{ 0.12f, 1.55f, 0.72f }, relic);
		}
		for (int side = -1; side <= 1; side += 2) {
			const std::string name = std::string("Isekai.OldRuins.Asset.Ritual.Obelisk.") + (side < 0 ? "Left" : "Right");
			AddIsekaiBox(desc, name.c_str(), IsekaiSandboxScale::OldRuinsMeters(4.2f * static_cast<float>(side), 2.2f, 43.5f),
				{ 1.2f, 4.0f, 1.2f }, IsekaiTownVoxelTint(relic, side < 0 ? 0.78f : 1.12f));
			AddIsekaiEnvironmentPart(desc, name.c_str(), "Rune", PrimitiveMeshKind::Octahedron,
				ruinsPoint(4.2f * static_cast<float>(side), 43.5f), { 0.0f, 3.15f, -0.66f }, { 0.52f, 0.78f, 0.20f }, relic);
		}
		AddIsekaiStaticVisual(desc, "Isekai.OldRuins.Asset.Sanctum.Backdrop", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::OldRuinsMeters(0.0f, 2.30f, 62.10f), { 5.20f, 4.20f, 0.70f }, fadedBanner);
		AddIsekaiBox(desc, "Isekai.OldRuins.Asset.Shortcut.SealedGate",
			IsekaiSandboxScale::OldRuinsMeters(6.25f, 1.80f, 1.80f), { 0.55f, 3.20f, 2.30f }, metal);
		AddIsekaiEnvironmentPart(desc, "Isekai.OldRuins.Asset.Shortcut.SealedGate", "Rune", PrimitiveMeshKind::Octahedron,
			ruinsPoint(6.25f, 1.80f), { -0.34f, 1.85f, 0.0f }, { 0.16f, 0.82f, 0.68f }, relic);
		// This moving-state leaf is both the visible seal and the real obstacle.
		// It fills the 55.60–58.00 m side opening with overlap at both jambs.
		// The separate solid South Court grate never admits a reverse crossing.
		desc.primitives.push_back(MakeIsekaiPrimitive(IsekaiOldRuins::SanctumGateEntity,
			PrimitiveMeshKind::Cube, IsekaiSandboxScale::OldRuinsMeters(5.75f, 2.95f, 56.80f),
			{ 0.48f, 5.50f, 2.64f }, relic, PhysicsColliderRole::Wall, true, true));

		// R24 occupies the optional west mine branch rather than adding another
		// service to the critical path. Three metre-authored faces have embedded
		// ore silhouettes and connected roof supports; only their close interaction
		// proxies enter ECS. A collapsed saved result replaces the faces with grounded
		// rubble on the next scene build.
		const IsekaiSandboxResonantMiningFeedback mining =
			BuildIsekaiSandboxResonantMiningFeedback({}, false);
		const DirectX::XMFLOAT4 mineRock = { 0.20f, 0.22f, 0.25f, 1.0f };
		const DirectX::XMFLOAT4 mineTimber = { 0.34f, 0.22f, 0.11f, 1.0f };
		const DirectX::XMFLOAT4 ringOre = { 0.28f, 0.78f, 0.92f, 1.0f };
		const DirectX::XMFLOAT4 denseOre = { 0.86f, 0.50f, 0.18f, 1.0f };
		const DirectX::XMFLOAT4 loadOre = { 0.60f, 0.48f, 0.86f, 1.0f };
		const DirectX::XMFLOAT3 galleryGate = ruinsPoint(-7.15f, 25.0f);
		AddIsekaiEnvironmentPart(desc, "Isekai.OldRuins.Mining.Gallery", "GatePost.Left", PrimitiveMeshKind::Cube,
			galleryGate, { 0.0f, 1.35f, -1.32f }, { 0.28f, 2.70f, 0.24f }, mineTimber);
		AddIsekaiEnvironmentPart(desc, "Isekai.OldRuins.Mining.Gallery", "GatePost.Right", PrimitiveMeshKind::Cube,
			galleryGate, { 0.0f, 1.35f, 1.32f }, { 0.28f, 2.70f, 0.24f }, mineTimber);
		AddIsekaiEnvironmentPart(desc, "Isekai.OldRuins.Mining.Gallery", "GateBeam", PrimitiveMeshKind::Cube,
			galleryGate, { 0.0f, 2.62f, 0.0f }, { 0.34f, 0.28f, 2.88f }, mineTimber);
		if (mining.closed && mining.collapsed) {
			AddIsekaiRockClusterAsset(desc, "Isekai.OldRuins.Mining.Collapse.GroundedA",
				ruinsPoint(-8.10f, 24.20f), crackedStone, dungeon, 1.36f);
			AddIsekaiRockClusterAsset(desc, "Isekai.OldRuins.Mining.Collapse.GroundedB",
				ruinsPoint(-8.85f, 25.30f), mineRock, dungeon, 1.02f);
			AddIsekaiEnvironmentPart(desc, "Isekai.OldRuins.Mining.Collapse", "BrokenBrace", PrimitiveMeshKind::Cube,
				galleryGate, { 0.12f, 0.72f, 1.05f }, { 2.10f, 0.24f, 0.28f }, { 0.0f, 0.18f, -0.56f }, mineTimber);
		}
		else {
			const DirectX::XMFLOAT3 seamOrigins[3] = {
				ruinsPoint(-16.30f, 22.50f), ruinsPoint(-16.30f, 25.00f), ruinsPoint(-16.30f, 27.50f)
			};
			const DirectX::XMFLOAT4 seamColors[3] = { ringOre, denseOre, loadOre };
			const char* seamNames[3] = { "Ringing", "Dense", "Load" };
			const char* seamLabels[3] = {
				"Old Ruins Ringing Vein - careful cuts follow its forked song",
				"Old Ruins Dense Heart - overstrikes free the thick core",
				"Old Ruins Load-Bearing Seam - brace before separating the pillar"
			};
			for (int index = 0; index < 3; ++index) {
				const std::string prefix = std::string("Isekai.OldRuins.Mining.") + seamNames[index];
				const bool depleted = (mining.minedMask & (1u << index)) != 0u || mining.closed;
				AddIsekaiEnvironmentPart(desc, prefix.c_str(), "RockFace", PrimitiveMeshKind::Wedge,
					seamOrigins[index], { 0.0f, 1.32f, 0.0f }, { 0.96f, 2.64f, 2.82f },
					{ 0.0f, -kIsekaiPi * 0.50f, 0.0f }, mineRock);
				AddIsekaiEnvironmentPart(desc, prefix.c_str(), "Brace.Left", PrimitiveMeshKind::Cube,
					seamOrigins[index], { -0.76f, 1.35f, -1.26f }, { 0.22f, 2.70f, 0.22f }, mineTimber);
				AddIsekaiEnvironmentPart(desc, prefix.c_str(), "Brace.Right", PrimitiveMeshKind::Cube,
					seamOrigins[index], { -0.76f, 1.35f, 1.26f }, { 0.22f, 2.70f, 0.22f }, mineTimber);
				AddIsekaiEnvironmentPart(desc, prefix.c_str(), "Brace.Top", PrimitiveMeshKind::Cube,
					seamOrigins[index], { -0.76f, 2.60f, 0.0f }, { 0.26f, 0.24f, 2.78f }, mineTimber);
				if (!depleted) {
					if (index == 0) {
						AddIsekaiEnvironmentPart(desc, prefix.c_str(), "Ore.ForkA", PrimitiveMeshKind::Wedge,
							seamOrigins[index], { -0.55f, 1.42f, -0.34f }, { 0.22f, 1.72f, 0.38f }, { 0.0f, 0.0f, -0.30f }, seamColors[index]);
						AddIsekaiEnvironmentPart(desc, prefix.c_str(), "Ore.ForkB", PrimitiveMeshKind::Wedge,
							seamOrigins[index], { -0.56f, 1.28f, 0.38f }, { 0.22f, 1.46f, 0.34f }, { 0.0f, 0.0f, 0.36f }, seamColors[index]);
					}
					else if (index == 1) {
						AddIsekaiEnvironmentPart(desc, prefix.c_str(), "Ore.DenseCore", PrimitiveMeshKind::Octahedron,
							seamOrigins[index], { -0.62f, 1.34f, 0.0f }, { 0.48f, 1.34f, 1.36f }, seamColors[index]);
						AddIsekaiEnvironmentPart(desc, prefix.c_str(), "Ore.DenseBand", PrimitiveMeshKind::Cube,
							seamOrigins[index], { -0.53f, 1.32f, 0.0f }, { 0.16f, 0.36f, 2.08f }, seamColors[index]);
					}
					else {
						AddIsekaiEnvironmentPart(desc, prefix.c_str(), "Ore.LoadPillar", PrimitiveMeshKind::Wedge,
							seamOrigins[index], { -0.58f, 1.36f, 0.0f }, { 0.30f, 2.48f, 0.78f }, seamColors[index]);
						AddIsekaiEnvironmentPart(desc, prefix.c_str(), "Ore.LoadFoot", PrimitiveMeshKind::Cube,
							seamOrigins[index], { -0.53f, 0.25f, 0.0f }, { 0.20f, 0.34f, 1.42f }, seamColors[index]);
					}
					const std::string interactName = prefix + ".Interact";
					AddIsekaiStaticInteractable(desc, interactName.c_str(), seamLabels[index],
						EcsInteractableKind::Pickup,
						{ seamOrigins[index].x + 1.20f, 0.0f, seamOrigins[index].z },
						kIsekaiPi * 0.50f, 0.72f, 0.72f, false);
				}
			}
		}
		AddIsekaiBox(desc, "Isekai.OldRuins.Asset.Ritual.Dais",
			IsekaiSandboxScale::OldRuinsMeters(0.0f, 0.57f, 42.80f), { 5.0f, 0.80f, 5.0f }, IsekaiTownVoxelTint(relic, 0.62f));
		const DirectX::XMFLOAT3 ritualAltarOrigin = IsekaiSandboxScale::OldRuinsMeters(0.0f, 0.97f, 42.80f);
		AddIsekaiRelicAltarAsset(desc, "Isekai.OldRuins.Asset.Altar", ritualAltarOrigin, crackedStone, relic);
		AddIsekaiStaticInteractable(desc, "Isekai.OldRuins.Interact.DutyAltar",
			"Old Ruins Duty Altar - compare the maintenance seal",
			EcsInteractableKind::Pickup, ritualAltarOrigin,
			0.0f, 0.84f, 0.64f, false);

		// One authored S1 contact beside the safe preparation court.
		// She stays outside the enemy leash and gives the ruins a readable causal source
		// without adding a map label, automatic trigger, or Greenfall screen clutter.
		AddIsekaiVoxelActor(desc, "Isekai.OldRuins.Npc.Seeker.PellaSlate",
			"Old Ruins Seeker Pella Slate - refusing another unpaid relic shift",
			GameplayVoxelActorRole::Villager,
			IsekaiSandboxScale::OldRuinsMeters(-3.30f, 0.0f, 1.10f),
			1.35f, true, false, false, EcsVoxelSpecies::Human, EcsVoxelProfession::Scholar);
		auto& pellaBody = desc.voxelActors.back();
		pellaBody.reserveCombatBody = true;
		pellaBody.enemyMaxHealth = 68.0f;

		AddIsekaiBox(desc, "Isekai.OldRuins.Asset.Sanctum.RelicDais",
			IsekaiSandboxScale::OldRuinsMeters(0.0f, 0.68f, 59.60f), { 4.0f, 1.0f, 3.20f }, IsekaiTownVoxelTint(crackedStone, 0.86f));
		const DirectX::XMFLOAT3 chestOrigin = IsekaiSandboxScale::OldRuinsMeters(0.0f, 1.18f, 59.60f);
		// The body and braces remain in StaticWorldLayer, while the lid, seal and
		// short-lived reward proxy are ECS-owned presentation parts. This keeps the
		// dungeon architecture static but lets the authoritative quest state drive a
		// real hinge animation and effect sequence instead of swapping text only.
		AddIsekaiSupplyCrateAsset(desc, "Isekai.OldRuins.Asset.SealedChest", chestOrigin, chestWood, metal, false, false);
		desc.primitives.push_back(MakeIsekaiPrimitive(
			"Isekai.OldRuins.Chest.OpenLid",
			PrimitiveMeshKind::Cube,
			{ chestOrigin.x, chestOrigin.y + 1.12f, chestOrigin.z },
			{ 1.38f, 0.14f, 1.16f },
			IsekaiTownVoxelTint(chestWood, 1.15f),
			PhysicsColliderRole::Wall,
			false,
			true));
		desc.primitives.push_back(MakeIsekaiPrimitive(
			"Isekai.OldRuins.Chest.LockCore",
			PrimitiveMeshKind::Octahedron,
			{ chestOrigin.x, chestOrigin.y + 0.57f, chestOrigin.z - 0.69f },
			{ 0.24f, 0.28f, 0.10f },
			{ 0.78f, 0.66f, 0.28f, 1.0f },
			PhysicsColliderRole::Wall,
			false,
			true));
		desc.primitives.push_back(MakeIsekaiPrimitive(
			"Isekai.OldRuins.Chest.LockGlow",
			PrimitiveMeshKind::Octahedron,
			{ chestOrigin.x, chestOrigin.y + 0.60f, chestOrigin.z - 0.72f },
			{ 0.30f, 0.34f, 0.12f },
			relic,
			PhysicsColliderRole::Wall,
			false,
			true));
		desc.primitives.push_back(MakeIsekaiPrimitive(
			"Isekai.OldRuins.Chest.RelicShard",
			PrimitiveMeshKind::Octahedron,
			{ chestOrigin.x, chestOrigin.y + 1.72f, chestOrigin.z - 0.02f },
			{ 0.24f, 0.46f, 0.18f },
			relic,
			PhysicsColliderRole::Wall,
			false,
			true));
		// Transient seal fragments are authored as ECS presentation parts so the
		// accepted chest interaction has a deterministic, capturable visual arc even
		// when a short GPU-particle burst lands between two automation screenshots.
		// They never own collision or quest state and are hidden outside the opening.
		for (int fragmentIndex = 0; fragmentIndex < 6; ++fragmentIndex) {
			const std::string fragmentName =
				"Isekai.OldRuins.Chest.SealFragment." + std::to_string(fragmentIndex);
			desc.primitives.push_back(MakeIsekaiPrimitive(
				fragmentName.c_str(),
				PrimitiveMeshKind::Octahedron,
				{ chestOrigin.x, chestOrigin.y + 1.42f, chestOrigin.z - 0.04f },
				{ 0.11f, 0.18f, 0.08f },
				(fragmentIndex % 2) == 0
					? DirectX::XMFLOAT4{ 0.32f, 0.94f, 0.88f, 1.0f }
					: DirectX::XMFLOAT4{ 0.94f, 0.78f, 0.30f, 1.0f },
				PhysicsColliderRole::Wall,
				false,
				true));
		}
		AddIsekaiStaticInteractable(desc, IsekaiOldRuins::ChestEntity, "Old Ruins Chest - defeat Bandit Scout to unlock relic", EcsInteractableKind::Pickup, chestOrigin, 0.0f, 0.56f, 0.52f, false);

		// The return route is physically reachable only from the sanctum loop. Its
		// final interaction moves the player through the sealed entrance-side grate,
		// so a first-time visitor cannot reverse-use the shortcut.
		GameplayLevelPortalDesc shortcutExit = {};
		shortcutExit.name = IsekaiOldRuins::ShortcutPortalEntity;
		shortcutExit.label = "Push open the Old Ruins return grate";
		shortcutExit.position = IsekaiSandboxScale::OldRuinsMeters(7.35f, 0.20f, 1.80f);
		// Character transforms use a bottom origin.  The entry-court floor is authored
		// with a 0.35 m top, so the shortcut must arrive there—not at the retired
		// 1.20 m diagnostic height that visibly suspended the actor until gravity ran.
		shortcutExit.destination = IsekaiSandboxScale::OldRuinsMeters(5.05f, 0.35f, 1.80f);
		shortcutExit.destinationYaw = -kIsekaiPi * 0.50f;
		shortcutExit.scaleMultiplier = 0.78f;
		shortcutExit.interactableRangeMultiplier = 0.72f;
		shortcutExit.cooldownSeconds = 0.85f;
		desc.portals.push_back(shortcutExit);

		if (!GetIsekaiOldRuinsFacts().scoutDefeated) {
			AddIsekaiVoxelActor(desc, IsekaiOldRuins::ScoutEntity, "Old Ruins Bandit Scout - first dungeon guard", GameplayVoxelActorRole::Bandit, IsekaiSandboxScale::OldRuinsMeters(2.40f, 0.0f, 21.00f), 3.14159265f, false, true, true);
			GameplayVoxelActorDesc& banditScout = desc.voxelActors.back();
			banditScout.enemyMaxHealth = 22.0f;
			banditScout.enemyMaxStamina = 40.0f;
			banditScout.enemyAggroRadius = 8.5f;
			banditScout.enemyAttackRange = 1.18f;
			banditScout.enemyPreferredDistance = 1.00f;
			banditScout.enemyLeashRadius = 11.0f;
			banditScout.enemyMoveSpeed = 1.10f;
			banditScout.enemyAttackCooldown = 2.10f;
			banditScout.enemyInitialCooldown = 0.75f;
			banditScout.enemyHurtboxHalfExtents = { 0.55f, 1.05f, 0.55f };
			banditScout.enemyAllowSweepAttack = 0;
			banditScout.enemyAllowPunchAttack = 0;
			banditScout.enemyAllowJumpAttack = 0;
		}
		// The slime is an optional mine-branch risk/reward guardian. Keeping it out of
		// the critical ritual route prevents two unrelated combat beats from stacking
		// before the relic payoff while still making the richer ore branch dangerous.
		AddIsekaiVoxelActor(desc, "Isekai.OldRuins.Enemy.Slime", "Old Ruins Mine Slime - optional ore guardian", GameplayVoxelActorRole::Slime, IsekaiSandboxScale::OldRuinsMeters(-13.00f, 0.0f, 25.00f), -1.25f, false, true, true);
		if (!desc.voxelActors.empty()) {
			GameplayVoxelActorDesc& slime = desc.voxelActors.back();
			slime.enemyMaxHealth = 18.0f;
			slime.enemyAggroRadius = 6.5f;
			slime.enemyAttackRange = 1.05f;
			slime.enemyPreferredDistance = 0.90f;
			slime.enemyLeashRadius = 10.0f;
			slime.enemyMoveSpeed = 0.92f;
			slime.enemyAttackCooldown = 2.45f;
			slime.enemyInitialCooldown = 1.20f;
			slime.enemyTargetRefreshInterval = 0.22f;
			slime.enemyAllowSweepAttack = 1;
			slime.enemyAllowPunchAttack = 1;
		}
	}

	void AddEncounterTestMapScene(GameplayTestLevelDesc& desc) {
		const DirectX::XMFLOAT4 dirt = { 0.42f, 0.38f, 0.26f, 1.0f };
		const DirectX::XMFLOAT4 grass = { 0.24f, 0.48f, 0.28f, 1.0f };
		const DirectX::XMFLOAT4 stone = { 0.36f, 0.38f, 0.38f, 1.0f };
		const DirectX::XMFLOAT4 wood = { 0.42f, 0.27f, 0.13f, 1.0f };
		const DirectX::XMFLOAT4 battlefieldDirt = { 0.34f, 0.31f, 0.22f, 1.0f };
		const DirectX::XMFLOAT4 stagingBlue = { 0.22f, 0.36f, 0.70f, 1.0f };
		const DirectX::XMFLOAT4 stagingRed = { 0.70f, 0.22f, 0.18f, 1.0f };
		// The dirt skins share the collision surface; their paint layers are
		// millimetres apart, never another step on top of the actor's feet.
		constexpr float floorCenter = .02f, thickness = .08f, support = floorCenter + thickness * .5f;
#ifndef ISEKAI_GY31_ARENA
		const auto floorPaint = [&](const char* label, float spanX, float spanZ, float z, float inset,
			const DirectX::XMFLOAT4& color) {
			AddIsekaiVisualPrimitive(desc,label,PrimitiveMeshKind::Cube,
				IsekaiSandboxScale::EncounterTestGrid(0.f,support - thickness * .5f - inset,z),
				IsekaiSandboxScale::SceneGridFootprint(spanX,thickness,spanZ),color);
		};
		floorPaint("Isekai.EncounterTestMap.Ground.Grass",150.f,210.f,0.f,.012f,grass);
		floorPaint("Isekai.EncounterTestMap.BattleLane.Dirt",92.f,148.f,0.f,.006f,battlefieldDirt);
		floorPaint("Isekai.EncounterTestMap.CenterDirt",44.f,34.f,0.f,0.f,dirt);
		floorPaint("Isekai.EncounterTestMap.Staging.Blue",72.f,24.f,-72.f,0.f,stagingBlue);
		floorPaint("Isekai.EncounterTestMap.Staging.Red",72.f,24.f,72.f,0.f,stagingRed);
#endif
		// In the portable arena TrialValley owns the visible surface. Both
		// builds keep the single original support for movement and impacts.
		AddIsekaiGroundCollision(desc, "Isekai.EncounterTestMap.Ground.Collision",
			IsekaiSandboxScale::EncounterTestGrid(0.0f, floorCenter, 0.0f),
			IsekaiSandboxScale::SceneGridFootprint(IsekaiSandboxScale::EncounterFloorWidthGrid,
				thickness, IsekaiSandboxScale::EncounterFloorDepthGrid));
		auto encounterPoint = [](float x, float z) {
			return IsekaiSandboxScale::EncounterTestGrid(x, 0.0f, z);
		};
		const DirectX::XMFLOAT4 wallTrim = { 0.22f, 0.24f, 0.25f, 1.0f };
		const DirectX::XMFLOAT4 gold = { 0.82f, 0.66f, 0.28f, 1.0f };
		AddIsekaiCastleWallRunAsset(desc, "Isekai.EncounterTestMap.Asset.Wall.North", encounterPoint(0.0f, 106.65f), 455.40f, true, stone, wallTrim, true, false, 18.0f);
		AddIsekaiCastleWallRunAsset(desc, "Isekai.EncounterTestMap.Asset.Wall.South", encounterPoint(0.0f, -106.65f), 455.40f, true, stone, wallTrim, true, false, 18.0f);
		AddIsekaiCastleWallRunAsset(desc, "Isekai.EncounterTestMap.Asset.Wall.West", encounterPoint(-76.65f, 0.0f), 641.40f, false, stone, wallTrim, true, false, 18.0f);
		AddIsekaiCastleWallRunAsset(desc, "Isekai.EncounterTestMap.Asset.Wall.East", encounterPoint(76.65f, 0.0f), 641.40f, false, stone, wallTrim, true, false, 18.0f);
		AddIsekaiCastleTowerAsset(desc, "Isekai.EncounterTestMap.Asset.Gate.Blue.LeftTower", encounterPoint(-3.25f, -96.0f), 7.20f, stone, wallTrim, stagingBlue);
		AddIsekaiCastleTowerAsset(desc, "Isekai.EncounterTestMap.Asset.Gate.Blue.RightTower", encounterPoint(3.25f, -96.0f), 7.20f, stone, wallTrim, stagingBlue);
		AddIsekaiEnvironmentPart(desc, "Isekai.EncounterTestMap.Asset.Gate.Blue", "Header", PrimitiveMeshKind::Cube,
			encounterPoint(0.0f, -96.0f), { 0.0f, 5.52f, 0.0f }, { 16.80f, 1.20f, 1.36f }, stone);
		AddIsekaiEnvironmentPart(desc, "Isekai.EncounterTestMap.Asset.Gate.Blue", "Crest", PrimitiveMeshKind::Octahedron,
			encounterPoint(0.0f, -96.0f), { 0.0f, 5.54f, -0.78f }, { 1.20f, 1.34f, 0.26f }, stagingBlue);
		AddIsekaiCastleTowerAsset(desc, "Isekai.EncounterTestMap.Asset.Gate.Red.LeftTower", encounterPoint(-3.25f, 96.0f), 7.20f, stone, wallTrim, stagingRed);
		AddIsekaiCastleTowerAsset(desc, "Isekai.EncounterTestMap.Asset.Gate.Red.RightTower", encounterPoint(3.25f, 96.0f), 7.20f, stone, wallTrim, stagingRed);
		AddIsekaiEnvironmentPart(desc, "Isekai.EncounterTestMap.Asset.Gate.Red", "Header", PrimitiveMeshKind::Cube,
			encounterPoint(0.0f, 96.0f), { 0.0f, 5.52f, 0.0f }, { 16.80f, 1.20f, 1.36f }, stone);
		AddIsekaiEnvironmentPart(desc, "Isekai.EncounterTestMap.Asset.Gate.Red", "Crest", PrimitiveMeshKind::Octahedron,
			encounterPoint(0.0f, 96.0f), { 0.0f, 5.54f, 0.78f }, { 1.20f, 1.34f, 0.26f }, stagingRed);
#ifndef ISEKAI_GY31_ARENA
		AddIsekaiVisualPrimitive(desc, "Isekai.EncounterTestMap.CenterMark", PrimitiveMeshKind::Cylinder, IsekaiSandboxScale::EncounterTestGrid(0.0f, floorCenter + .002f, 0.0f), { 1.25f, thickness, 1.25f }, { 0.76f, 0.66f, 0.34f, 1.0f });
#endif
		AddIsekaiSupplyCrateAsset(desc, "Isekai.EncounterTestMap.Asset.Cover.CrateA", encounterPoint(-2.85f, 2.10f), wood, wallTrim);
		AddIsekaiSupplyCrateAsset(desc, "Isekai.EncounterTestMap.Asset.Cover.CrateB", encounterPoint(3.05f, -1.85f), wood, wallTrim);
		AddIsekaiSupplyCrateAsset(desc, "Isekai.EncounterTestMap.Asset.Cover.CrateC", encounterPoint(-9.40f, 12.50f), wood, wallTrim);
		AddIsekaiSupplyCrateAsset(desc, "Isekai.EncounterTestMap.Asset.Cover.CrateD", encounterPoint(9.80f, -13.20f), wood, wallTrim);
		for (int side = -1; side <= 1; side += 2) {
			const DirectX::XMFLOAT3 rackOrigin = encounterPoint(6.20f * static_cast<float>(side), -72.0f);
			const std::string rackPrefix = std::string("Isekai.EncounterTestMap.Asset.BlueArmory.") + (side < 0 ? "Left" : "Right");
			AddIsekaiEnvironmentPart(desc, rackPrefix.c_str(), "Rack.Post.Left", PrimitiveMeshKind::Cylinder,
				rackOrigin, { -0.72f, 0.92f, 0.0f }, { 0.14f, 1.84f, 0.14f }, wood);
			AddIsekaiEnvironmentPart(desc, rackPrefix.c_str(), "Rack.Post.Right", PrimitiveMeshKind::Cylinder,
				rackOrigin, { 0.72f, 0.92f, 0.0f }, { 0.14f, 1.84f, 0.14f }, wood);
			AddIsekaiEnvironmentPart(desc, rackPrefix.c_str(), "Rack.Cross", PrimitiveMeshKind::Cube,
				rackOrigin, { 0.0f, 1.20f, 0.0f }, { 1.68f, 0.16f, 0.18f }, wood);
			AddIsekaiEnvironmentPart(desc, rackPrefix.c_str(), "Spear.Left", PrimitiveMeshKind::Cylinder,
				rackOrigin, { -0.34f, 1.18f, -0.16f }, { 0.08f, 2.22f, 0.08f }, { 0.0f, 0.0f, -0.10f }, wallTrim);
			AddIsekaiEnvironmentPart(desc, rackPrefix.c_str(), "Spear.Right", PrimitiveMeshKind::Cylinder,
				rackOrigin, { 0.34f, 1.18f, -0.16f }, { 0.08f, 2.22f, 0.08f }, { 0.0f, 0.0f, 0.10f }, wallTrim);
			AddIsekaiEnvironmentPart(desc, rackPrefix.c_str(), "SpearTip.Left", PrimitiveMeshKind::Pyramid,
				rackOrigin, { -0.45f, 2.32f, -0.16f }, { 0.28f, 0.42f, 0.20f }, wallTrim);
			AddIsekaiEnvironmentPart(desc, rackPrefix.c_str(), "SpearTip.Right", PrimitiveMeshKind::Pyramid,
				rackOrigin, { 0.45f, 2.32f, -0.16f }, { 0.28f, 0.42f, 0.20f }, wallTrim);
		}
		AddIsekaiEnvironmentPart(desc, "Isekai.EncounterTestMap.Asset.EntryStandard", "Post", PrimitiveMeshKind::Cylinder,
			encounterPoint(0.0f, -96.0f), { -1.72f, 1.38f, -1.28f }, { 0.18f, 2.76f, 0.18f }, wood);
		AddIsekaiEnvironmentPart(desc, "Isekai.EncounterTestMap.Asset.EntryStandard", "Banner", PrimitiveMeshKind::Wedge,
			encounterPoint(0.0f, -96.0f), { -1.14f, 2.12f, -1.28f }, { 1.22f, 1.02f, 0.14f }, stagingBlue);
		AddIsekaiEnvironmentPart(desc, "Isekai.EncounterTestMap.Asset.EntryStandard", "Finial", PrimitiveMeshKind::Pyramid,
			encounterPoint(0.0f, -96.0f), { -1.72f, 2.92f, -1.28f }, { 0.34f, 0.46f, 0.34f }, gold);
		AddIsekaiStaticInteractable(desc, "Isekai.EncounterTestMap.Interact.EmergencyReturn", "Encounter Test Map Return - emergency overworld return", EcsInteractableKind::Pickup, IsekaiSandboxScale::EncounterTestGrid(0.0f, 0.0f, -96.35f), 0.0f, 0.54f, 0.45f, false);
	}

	// AI_NAV_MODEL_INSPECTION_GALLERY
	// Runtime-native preview annex. Every entry uses the same gameplay prefab and
	// renderer path as the world version, so a gallery success cannot hide a broken
	// producer-to-pixel integration in Greenfall or an encounter.
	void AddRubberClothDisplay(GameplayTestLevelDesc& desc, const char* name,
		const DirectX::XMFLOAT3& anchor, LightweightCloth::PinMode pins,
		const DirectX::XMFLOAT4& color);

	void AddModelInspectionGalleryScene(GameplayTestLevelDesc& desc) {
		const float galleryX = IsekaiSandboxScale::ModelGalleryOriginX;
		const float galleryZ = IsekaiSandboxScale::ModelGalleryOriginZ + 39.0f;
		AddRubberClothDisplay(desc, "Isekai.ModelGallery.Cloth.RubberString",
			{ galleryX - 8.0f, 2.80f, galleryZ }, LightweightCloth::PinMode::RopeEnds,
			{ 0.30f, 0.82f, 0.42f, 1.0f });
		AddRubberClothDisplay(desc, "Isekai.ModelGallery.Cloth.SidePinnedFlag",
			{ galleryX - 1.40f, 3.65f, galleryZ }, LightweightCloth::PinMode::LeftEdge,
			{ 0.76f, 0.18f, 0.15f, 1.0f });
		AddRubberClothDisplay(desc, "Isekai.ModelGallery.Cloth.TopPinnedFabric",
			{ galleryX + 5.0f, 3.65f, galleryZ }, LightweightCloth::PinMode::TopEdge,
			{ 0.12f, 0.56f, 0.48f, 1.0f });
		const DirectX::XMFLOAT4 floor = { 0.18f, 0.21f, 0.24f, 1.0f };
		const DirectX::XMFLOAT4 characterLane = { 0.16f, 0.32f, 0.38f, 1.0f };
		const DirectX::XMFLOAT4 speciesLane = { 0.18f, 0.42f, 0.34f, 1.0f };
		const DirectX::XMFLOAT4 professionLane = { 0.38f, 0.30f, 0.18f, 1.0f };
		const DirectX::XMFLOAT4 tacticLane = { 0.30f, 0.20f, 0.38f, 1.0f };
		const DirectX::XMFLOAT4 itemLane = { 0.36f, 0.28f, 0.16f, 1.0f };
		const DirectX::XMFLOAT4 environmentLane = { 0.18f, 0.36f, 0.22f, 1.0f };
		const DirectX::XMFLOAT4 ambientLifeLane = { 0.14f, 0.30f, 0.44f, 1.0f };
		const DirectX::XMFLOAT4 pedestal = { 0.42f, 0.46f, 0.50f, 1.0f };
		const DirectX::XMFLOAT4 trim = { 0.18f, 0.82f, 0.76f, 1.0f };
		const DirectX::XMFLOAT4 metal = { 0.76f, 0.82f, 0.88f, 1.0f };
		const DirectX::XMFLOAT4 wood = { 0.40f, 0.24f, 0.11f, 1.0f };

		AddIsekaiStaticVisual(desc, "Isekai.ModelGallery.Ground", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.055f, 2.0f),
			IsekaiSandboxScale::SceneGridFootprint(14.0f, 0.11f, 30.0f), floor, true);
		AddIsekaiGroundCollision(desc, "Isekai.ModelGallery.Ground.Collision",
			IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.02f, 2.0f),
			IsekaiSandboxScale::SceneGridFootprint(14.2f, 0.08f, 30.2f));
		AddIsekaiStaticVisual(desc, "Isekai.ModelGallery.Lane.Species", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.13f, -3.0f),
			IsekaiSandboxScale::SceneGridFootprint(12.0f, 0.05f, 2.0f), speciesLane, true);
		AddIsekaiStaticVisual(desc, "Isekai.ModelGallery.Lane.ProfessionsA", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.13f, -6.0f),
			IsekaiSandboxScale::SceneGridFootprint(12.0f, 0.05f, 2.0f), professionLane, true);
		AddIsekaiStaticVisual(desc, "Isekai.ModelGallery.Lane.ProfessionsB", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.13f, -9.0f),
			IsekaiSandboxScale::SceneGridFootprint(12.0f, 0.05f, 2.0f), professionLane, true);
		AddIsekaiStaticVisual(desc, "Isekai.ModelGallery.Lane.Characters", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.13f, 0.0f),
			IsekaiSandboxScale::SceneGridFootprint(12.0f, 0.05f, 2.0f), characterLane, true);
		AddIsekaiStaticVisual(desc, "Isekai.ModelGallery.Lane.Tactics", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.13f, 3.0f),
			IsekaiSandboxScale::SceneGridFootprint(12.0f, 0.05f, 2.0f), tacticLane, true);
		AddIsekaiStaticVisual(desc, "Isekai.ModelGallery.Lane.Items", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.13f, 6.0f),
			IsekaiSandboxScale::SceneGridFootprint(12.0f, 0.05f, 2.0f), itemLane, true);
		AddIsekaiStaticVisual(desc, "Isekai.ModelGallery.Lane.Environment", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.13f, 9.0f),
			IsekaiSandboxScale::SceneGridFootprint(12.0f, 0.05f, 2.0f), environmentLane, true);
		AddIsekaiStaticVisual(desc, "Isekai.ModelGallery.Lane.AmbientLife", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.13f, -12.0f),
			IsekaiSandboxScale::SceneGridFootprint(12.0f, 0.05f, 2.0f), ambientLifeLane, true);

		auto addPedestal = [&](const char* name, float x, float z, const DirectX::XMFLOAT4& accent) {
			AddIsekaiVisualPrimitive(desc, name, PrimitiveMeshKind::Cube,
				IsekaiSandboxScale::ModelGalleryGrid(x, 0.18f, z), { 1.55f, 0.18f, 1.55f }, pedestal);
			AddIsekaiVisualPrimitive(desc, (std::string(name) + ".Accent").c_str(), PrimitiveMeshKind::Cube,
				IsekaiSandboxScale::ModelGalleryGrid(x, 0.30f, z + 0.24f), { 1.34f, 0.06f, 0.12f }, accent);
		};
		for (int i = -3; i <= 3; ++i) {
			addPedestal((std::string("Isekai.ModelGallery.Pedestal.Character.") + std::to_string(i + 4)).c_str(), static_cast<float>(i), 0.0f, trim);
		}

		AddIsekaiVoxelActor(desc, "Isekai.ModelGallery.Character.Villager", "Model Gallery Villager", GameplayVoxelActorRole::Villager, IsekaiSandboxScale::ModelGalleryGrid(-3.0f, 0.28f, 0.0f), 3.14159265f, true);
		AddIsekaiVoxelActor(desc, "Isekai.ModelGallery.Character.Merchant", "Model Gallery Merchant", GameplayVoxelActorRole::Merchant, IsekaiSandboxScale::ModelGalleryGrid(-2.0f, 0.28f, 0.0f), 3.14159265f, true);
		AddIsekaiVoxelActor(desc, "Isekai.ModelGallery.Character.Guard", "Model Gallery Guard", GameplayVoxelActorRole::Guard, IsekaiSandboxScale::ModelGalleryGrid(-1.0f, 0.28f, 0.0f), 3.14159265f, true);
		AddIsekaiVoxelActor(desc, "Isekai.ModelGallery.Character.Adventurer", "Model Gallery Adventurer", GameplayVoxelActorRole::Adventurer, IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.28f, 0.0f), 3.14159265f, true);
		AddIsekaiVoxelActor(desc, "Isekai.ModelGallery.Character.Bandit", "Model Gallery Bandit", GameplayVoxelActorRole::Bandit, IsekaiSandboxScale::ModelGalleryGrid(1.0f, 0.28f, 0.0f), 3.14159265f, true);
		AddIsekaiVoxelActor(desc, "Isekai.ModelGallery.Character.Goblin", "Model Gallery Goblin", GameplayVoxelActorRole::GoblinPlaceholder, IsekaiSandboxScale::ModelGalleryGrid(2.0f, 0.28f, 0.0f), 3.14159265f, true);
		AddIsekaiVoxelActor(desc, "Isekai.ModelGallery.Character.Slime", "Model Gallery Slime", GameplayVoxelActorRole::Slime, IsekaiSandboxScale::ModelGalleryGrid(3.0f, 0.28f, 0.0f), 3.14159265f, true);

		auto addIdentityActor = [&](const char* name, const char* label, GameplayVoxelActorRole role,
			float x, float z, EcsVoxelSpecies species, EcsVoxelProfession profession,
			const DirectX::XMFLOAT4& laneColor) {
			addPedestal((std::string(name) + ".Pedestal").c_str(), x, z, laneColor);
			AddIsekaiVoxelActor(desc, name, label, role,
				IsekaiSandboxScale::ModelGalleryGrid(x, 0.28f, z), 3.14159265f, true,
				false, false, species, profession);
		};

		// Species row: identical civilian profession and pose isolate anatomy from clothing.
		addIdentityActor("Isekai.ModelGallery.Species.Human", "Species Human - baseline proportions", GameplayVoxelActorRole::Villager, -4.0f, -3.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Civilian, speciesLane);
		addIdentityActor("Isekai.ModelGallery.Species.Halfling", "Species Halfling - compact body and broad feet", GameplayVoxelActorRole::Villager, -3.0f, -3.0f, EcsVoxelSpecies::Halfling, EcsVoxelProfession::Civilian, speciesLane);
		addIdentityActor("Isekai.ModelGallery.Species.Beastfolk", "Species Beastfolk - ears muzzle and tail", GameplayVoxelActorRole::Villager, -2.0f, -3.0f, EcsVoxelSpecies::Beastfolk, EcsVoxelProfession::Civilian, speciesLane);
		addIdentityActor("Isekai.ModelGallery.Species.Foxfolk", "Species Foxfolk - long ears and full tail", GameplayVoxelActorRole::Villager, -1.0f, -3.0f, EcsVoxelSpecies::Foxfolk, EcsVoxelProfession::Civilian, speciesLane);
		addIdentityActor("Isekai.ModelGallery.Species.Lizardfolk", "Species Lizardfolk - snout crest and tail", GameplayVoxelActorRole::Villager, 0.0f, -3.0f, EcsVoxelSpecies::Lizardfolk, EcsVoxelProfession::Civilian, speciesLane);
		addIdentityActor("Isekai.ModelGallery.Species.FrostSpirit", "Species Frost Spirit - crystal crown and shoulders", GameplayVoxelActorRole::Villager, 1.0f, -3.0f, EcsVoxelSpecies::FrostSpirit, EcsVoxelProfession::Civilian, speciesLane);
		addIdentityActor("Isekai.ModelGallery.Species.Demon", "Species Demon - horns and pointed tail", GameplayVoxelActorRole::Villager, 2.0f, -3.0f, EcsVoxelSpecies::Demon, EcsVoxelProfession::Civilian, speciesLane);
		addIdentityActor("Isekai.ModelGallery.Species.Goblin", "Species Goblin - low profile long ears", GameplayVoxelActorRole::Villager, 3.0f, -3.0f, EcsVoxelSpecies::Goblin, EcsVoxelProfession::Civilian, speciesLane);
		addIdentityActor("Isekai.ModelGallery.Species.Orc", "Species Orc - broad frame jaw and tusks", GameplayVoxelActorRole::Villager, 4.0f, -3.0f, EcsVoxelSpecies::Orc, EcsVoxelProfession::Civilian, speciesLane);

		// Profession rows: identical human anatomy isolates costume, tools and combat silhouette.
		addIdentityActor("Isekai.ModelGallery.Profession.Civilian", "Profession Civilian - town clothes", GameplayVoxelActorRole::Villager, -4.5f, -6.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Civilian, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Farmer", "Profession Farmer - straw hat apron and hoe", GameplayVoxelActorRole::Villager, -3.5f, -6.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Farmer, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Merchant", "Profession Merchant - travel hat packs and ledger", GameplayVoxelActorRole::Merchant, -2.5f, -6.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Merchant, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Artisan", "Profession Artisan - leather apron and hammer", GameplayVoxelActorRole::Villager, -1.5f, -6.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Artisan, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Prospector", "Profession Prospector - lamp pack and pick", GameplayVoxelActorRole::Adventurer, -0.5f, -6.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Prospector, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Alchemist", "Profession Alchemist - collar satchel and potions", GameplayVoxelActorRole::Adventurer, 0.5f, -6.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Alchemist, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Scholar", "Profession Scholar - cap book and scroll", GameplayVoxelActorRole::Villager, 1.5f, -6.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Scholar, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Guard", "Profession Guard - helmet tabard sword and shield", GameplayVoxelActorRole::Guard, 2.5f, -6.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Guard, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Vanguard", "Profession Vanguard - heavy armor and shield", GameplayVoxelActorRole::Guard, 3.5f, -6.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Vanguard, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Ranger", "Profession Ranger - hood cape quiver and bow", GameplayVoxelActorRole::Adventurer, 4.5f, -6.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Ranger, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Arcanist", "Profession Arcanist - tall hat mantle and staff", GameplayVoxelActorRole::Adventurer, -4.5f, -9.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Arcanist, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Priest", "Profession Priest - mantle sigil and healing staff", GameplayVoxelActorRole::Adventurer, -3.5f, -9.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Priest, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Adventurer", "Profession Adventurer - scarf pack and bedroll", GameplayVoxelActorRole::Adventurer, -2.5f, -9.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Adventurer, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Mercenary", "Profession Mercenary - asymmetric armor and greatsword", GameplayVoxelActorRole::Adventurer, -1.5f, -9.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Mercenary, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Bandit", "Profession Bandit - hood mask and paired blades", GameplayVoxelActorRole::Bandit, -0.5f, -9.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Bandit, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Noble", "Profession Noble - cape collar and circlet", GameplayVoxelActorRole::Villager, 0.5f, -9.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Noble, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Chieftain", "Profession Chieftain - fur mantle and feather crown", GameplayVoxelActorRole::Villager, 1.5f, -9.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Chieftain, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Warleader", "Profession Warleader - command armor and cape", GameplayVoxelActorRole::Guard, 2.5f, -9.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Warleader, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Hero", "Profession Hero - gold armor cape and greatsword", GameplayVoxelActorRole::Adventurer, 3.5f, -9.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Hero, professionLane);
		addIdentityActor("Isekai.ModelGallery.Profession.Elder", "Profession Elder - shawl beard and walking staff", GameplayVoxelActorRole::Villager, 4.5f, -9.0f, EcsVoxelSpecies::Human, EcsVoxelProfession::Elder, professionLane);

		auto addTacticActor = [&](const char* name, const char* label, GameplayVoxelActorRole role,
			EcsBattlefieldTacticRole tacticRole, float x, uint32_t slotId) {
			addPedestal((std::string(name) + ".Pedestal").c_str(), x, 3.0f, tacticLane);
			AddIsekaiVoxelActor(desc, name, label, role,
				IsekaiSandboxScale::ModelGalleryGrid(x, 0.28f, 3.0f), 3.14159265f, true);
			GameplayVoxelActorDesc& actor = desc.voxelActors.back();
			actor.battlefieldTacticEnabled = true;
			actor.battlefieldTacticRole = tacticRole;
			actor.battlefieldArmyId = 0;
			actor.battlefieldSquadId = 15;
			actor.battlefieldSlotId = slotId;
			actor.battlefieldSlotPosition = actor.position;
		};
		addTacticActor("Isekai.ModelGallery.Tactic.LineShield", "Tactic Line Shield", GameplayVoxelActorRole::Guard, EcsBattlefieldTacticRole::LineShield, -4.5f, 0u);
		addTacticActor("Isekai.ModelGallery.Tactic.LineSword", "Tactic Line Sword", GameplayVoxelActorRole::Guard, EcsBattlefieldTacticRole::LineSword, -3.5f, 1u);
		addTacticActor("Isekai.ModelGallery.Tactic.Archer", "Tactic Archer", GameplayVoxelActorRole::Adventurer, EcsBattlefieldTacticRole::Archer, -2.5f, 2u);
		addTacticActor("Isekai.ModelGallery.Tactic.Mage", "Tactic Mage", GameplayVoxelActorRole::Adventurer, EcsBattlefieldTacticRole::Mage, -1.5f, 3u);
		addTacticActor("Isekai.ModelGallery.Tactic.Support", "Tactic Support", GameplayVoxelActorRole::Adventurer, EcsBattlefieldTacticRole::Support, -0.5f, 4u);
		addTacticActor("Isekai.ModelGallery.Tactic.Skirmisher", "Tactic Skirmisher", GameplayVoxelActorRole::Bandit, EcsBattlefieldTacticRole::Skirmisher, 0.5f, 5u);
		addTacticActor("Isekai.ModelGallery.Tactic.EliteSword", "Tactic Elite Sword", GameplayVoxelActorRole::Adventurer, EcsBattlefieldTacticRole::EliteSword, 1.5f, 6u);
		addTacticActor("Isekai.ModelGallery.Tactic.EliteMage", "Tactic Elite Mage", GameplayVoxelActorRole::Adventurer, EcsBattlefieldTacticRole::EliteMage, 2.5f, 7u);
		addTacticActor("Isekai.ModelGallery.Tactic.EliteArcher", "Tactic Elite Archer", GameplayVoxelActorRole::Adventurer, EcsBattlefieldTacticRole::EliteArcher, 3.5f, 8u);
		addTacticActor("Isekai.ModelGallery.Tactic.EliteSupport", "Tactic Elite Support", GameplayVoxelActorRole::Adventurer, EcsBattlefieldTacticRole::EliteSupport, 4.5f, 9u);

		// Item silhouettes use named multi-part assets on uniform pedestals. Names are
		// searchable and intentionally stable so future catalog tooling can enumerate them.
		for (int i = -3; i <= 3; ++i) {
			addPedestal((std::string("Isekai.ModelGallery.Pedestal.Item.") + std::to_string(i + 4)).c_str(), static_cast<float>(i), 6.0f, itemLane);
		}
		const DirectX::XMFLOAT4 darkMetal = { 0.20f, 0.24f, 0.28f, 1.0f };
		const DirectX::XMFLOAT4 brightMetal = { 0.88f, 0.92f, 0.96f, 1.0f };
		const DirectX::XMFLOAT4 gold = { 0.92f, 0.64f, 0.16f, 1.0f };
		const DirectX::XMFLOAT4 leather = { 0.30f, 0.15f, 0.07f, 1.0f };
		const DirectX::XMFLOAT4 blueSteel = { 0.16f, 0.40f, 0.68f, 1.0f };
		const DirectX::XMFLOAT4 potion = { 0.76f, 0.16f, 0.58f, 1.0f };
		const DirectX::XMFLOAT4 potionLight = { 1.0f, 0.42f, 0.80f, 1.0f };
		const DirectX::XMFLOAT4 fire = { 1.0f, 0.62f, 0.12f, 1.0f };
		auto itemPart = [&](const char* name, PrimitiveMeshKind kind, float slotX,
			const DirectX::XMFLOAT3& localPosition, const DirectX::XMFLOAT3& scale,
			const DirectX::XMFLOAT3& rotation, const DirectX::XMFLOAT4& color) {
			DirectX::XMFLOAT3 position = IsekaiSandboxScale::ModelGalleryGrid(slotX, 0.0f, 6.0f);
			position.x += localPosition.x;
			position.y += localPosition.y;
			position.z += localPosition.z;
			AddIsekaiVisualPrimitiveRotated(desc, name, kind, position, scale, rotation, color);
		};
		auto part = [&](const char* name, PrimitiveMeshKind kind, float slotX,
			const DirectX::XMFLOAT3& localPosition, const DirectX::XMFLOAT3& scale,
			const DirectX::XMFLOAT4& color) {
			itemPart(name, kind, slotX, localPosition, scale, { 0.0f, 0.0f, 0.0f }, color);
		};

		// Knight sword: tapered blade, fuller, wrapped grip, faceted pommel and guard tips.
		part("Isekai.ModelGallery.Item.Sword.Blade", PrimitiveMeshKind::Cube, -3.0f, { 0.0f, 1.20f, -0.04f }, { 0.18f, 0.92f, 0.10f }, brightMetal);
		part("Isekai.ModelGallery.Item.Sword.Blade.Fuller", PrimitiveMeshKind::Cube, -3.0f, { 0.0f, 1.18f, -0.105f }, { 0.045f, 0.72f, 0.025f }, blueSteel);
		part("Isekai.ModelGallery.Item.Sword.Blade.Tip", PrimitiveMeshKind::Pyramid, -3.0f, { 0.0f, 1.84f, -0.04f }, { 0.24f, 0.38f, 0.13f }, brightMetal);
		itemPart("Isekai.ModelGallery.Item.Sword.Guard", PrimitiveMeshKind::Cylinder, -3.0f, { 0.0f, 0.68f, -0.01f }, { 0.62f, 0.075f, 0.075f }, { 0.0f, 0.0f, 1.57079633f }, gold);
		itemPart("Isekai.ModelGallery.Item.Sword.Guard.LeftTip", PrimitiveMeshKind::Pyramid, -3.0f, { -0.38f, 0.68f, -0.01f }, { 0.16f, 0.20f, 0.13f }, { 0.0f, 0.0f, 1.57079633f }, gold);
		itemPart("Isekai.ModelGallery.Item.Sword.Guard.RightTip", PrimitiveMeshKind::Pyramid, -3.0f, { 0.38f, 0.68f, -0.01f }, { 0.16f, 0.20f, 0.13f }, { 0.0f, 0.0f, -1.57079633f }, gold);
		part("Isekai.ModelGallery.Item.Sword.Grip", PrimitiveMeshKind::Cylinder, -3.0f, { 0.0f, 0.45f, 0.0f }, { 0.12f, 0.40f, 0.12f }, leather);
		part("Isekai.ModelGallery.Item.Sword.Grip.BandA", PrimitiveMeshKind::Cylinder, -3.0f, { 0.0f, 0.37f, 0.0f }, { 0.15f, 0.045f, 0.15f }, gold);
		part("Isekai.ModelGallery.Item.Sword.Grip.BandB", PrimitiveMeshKind::Cylinder, -3.0f, { 0.0f, 0.52f, 0.0f }, { 0.15f, 0.045f, 0.15f }, gold);
		part("Isekai.ModelGallery.Item.Sword.Pommel", PrimitiveMeshKind::Octahedron, -3.0f, { 0.0f, 0.20f, 0.0f }, { 0.24f, 0.30f, 0.22f }, gold);

		// Kite shield: separate crown, pointed lower plate, rim, boss and heraldry.
		part("Isekai.ModelGallery.Item.Shield.Body.Upper", PrimitiveMeshKind::Cube, -2.0f, { 0.0f, 1.11f, 0.0f }, { 0.92f, 0.78f, 0.18f }, blueSteel);
		itemPart("Isekai.ModelGallery.Item.Shield.Body.Lower", PrimitiveMeshKind::Pyramid, -2.0f, { 0.0f, 0.59f, 0.0f }, { 0.92f, 0.72f, 0.18f }, { 0.0f, 0.0f, 3.14159265f }, blueSteel);
		part("Isekai.ModelGallery.Item.Shield.Rim.Top", PrimitiveMeshKind::Cube, -2.0f, { 0.0f, 1.52f, -0.12f }, { 1.04f, 0.09f, 0.08f }, gold);
		itemPart("Isekai.ModelGallery.Item.Shield.Rim.Left", PrimitiveMeshKind::Wedge, -2.0f, { -0.48f, 1.03f, -0.12f }, { 0.12f, 0.96f, 0.08f }, { 0.0f, 0.0f, 0.08f }, gold);
		itemPart("Isekai.ModelGallery.Item.Shield.Rim.Right", PrimitiveMeshKind::Wedge, -2.0f, { 0.48f, 1.03f, -0.12f }, { 0.12f, 0.96f, 0.08f }, { 0.0f, 0.0f, 3.06159265f }, gold);
		itemPart("Isekai.ModelGallery.Item.Shield.Boss", PrimitiveMeshKind::Cylinder, -2.0f, { 0.0f, 1.04f, -0.18f }, { 0.34f, 0.16f, 0.34f }, { 1.57079633f, 0.0f, 0.0f }, brightMetal);
		part("Isekai.ModelGallery.Item.Shield.Emblem.Vertical", PrimitiveMeshKind::Cube, -2.0f, { 0.0f, 1.04f, -0.205f }, { 0.11f, 0.72f, 0.035f }, brightMetal);
		part("Isekai.ModelGallery.Item.Shield.Emblem.Horizontal", PrimitiveMeshKind::Cube, -2.0f, { 0.0f, 1.18f, -0.21f }, { 0.50f, 0.10f, 0.035f }, brightMetal);

		// Recurve bow: rotated limb segments, articulated string and a display arrow.
		itemPart("Isekai.ModelGallery.Item.Bow.Limb.UpperInner", PrimitiveMeshKind::Cylinder, -1.0f, { -0.18f, 1.18f, 0.0f }, { 0.095f, 0.62f, 0.095f }, { 0.0f, 0.0f, -0.28f }, wood);
		itemPart("Isekai.ModelGallery.Item.Bow.Limb.UpperOuter", PrimitiveMeshKind::Cylinder, -1.0f, { 0.00f, 1.57f, 0.0f }, { 0.085f, 0.42f, 0.085f }, { 0.0f, 0.0f, -0.48f }, wood);
		itemPart("Isekai.ModelGallery.Item.Bow.Limb.LowerInner", PrimitiveMeshKind::Cylinder, -1.0f, { -0.18f, 0.70f, 0.0f }, { 0.095f, 0.62f, 0.095f }, { 0.0f, 0.0f, 0.28f }, wood);
		itemPart("Isekai.ModelGallery.Item.Bow.Limb.LowerOuter", PrimitiveMeshKind::Cylinder, -1.0f, { 0.00f, 0.31f, 0.0f }, { 0.085f, 0.42f, 0.085f }, { 0.0f, 0.0f, 0.48f }, wood);
		part("Isekai.ModelGallery.Item.Bow.Grip", PrimitiveMeshKind::Cylinder, -1.0f, { -0.26f, 0.94f, 0.0f }, { 0.14f, 0.28f, 0.14f }, leather);
		itemPart("Isekai.ModelGallery.Item.Bow.String.Upper", PrimitiveMeshKind::Cylinder, -1.0f, { 0.19f, 1.31f, -0.02f }, { 0.022f, 0.78f, 0.022f }, { 0.0f, 0.0f, -0.17f }, metal);
		itemPart("Isekai.ModelGallery.Item.Bow.String.Lower", PrimitiveMeshKind::Cylinder, -1.0f, { 0.19f, 0.57f, -0.02f }, { 0.022f, 0.78f, 0.022f }, { 0.0f, 0.0f, 0.17f }, metal);
		part("Isekai.ModelGallery.Item.Bow.Arrow.Shaft", PrimitiveMeshKind::Cylinder, -1.0f, { 0.34f, 0.96f, -0.10f }, { 0.035f, 1.18f, 0.035f }, brightMetal);
		part("Isekai.ModelGallery.Item.Bow.Arrow.Head", PrimitiveMeshKind::Pyramid, -1.0f, { 0.34f, 1.70f, -0.10f }, { 0.16f, 0.28f, 0.12f }, brightMetal);
		part("Isekai.ModelGallery.Item.Bow.Arrow.Fletching", PrimitiveMeshKind::Wedge, -1.0f, { 0.34f, 0.31f, -0.10f }, { 0.18f, 0.24f, 0.08f }, trim);

		// Arcane staff: segmented shaft, metal collars, prongs and a faceted magic core.
		itemPart("Isekai.ModelGallery.Item.Staff.Shaft", PrimitiveMeshKind::Cylinder, 0.0f, { -0.04f, 0.91f, 0.0f }, { 0.10f, 1.55f, 0.10f }, { 0.0f, 0.0f, 0.05f }, wood);
		part("Isekai.ModelGallery.Item.Staff.Base", PrimitiveMeshKind::Pyramid, 0.0f, { -0.08f, 0.17f, 0.0f }, { 0.24f, 0.30f, 0.24f }, darkMetal);
		part("Isekai.ModelGallery.Item.Staff.Collar.Low", PrimitiveMeshKind::Cylinder, 0.0f, { -0.06f, 0.45f, 0.0f }, { 0.17f, 0.08f, 0.17f }, gold);
		part("Isekai.ModelGallery.Item.Staff.Collar.High", PrimitiveMeshKind::Cylinder, 0.0f, { 0.00f, 1.42f, 0.0f }, { 0.20f, 0.10f, 0.20f }, gold);
		itemPart("Isekai.ModelGallery.Item.Staff.Prong.Left", PrimitiveMeshKind::Wedge, 0.0f, { -0.25f, 1.66f, 0.0f }, { 0.14f, 0.52f, 0.14f }, { 0.0f, 0.0f, -0.42f }, gold);
		itemPart("Isekai.ModelGallery.Item.Staff.Prong.Right", PrimitiveMeshKind::Wedge, 0.0f, { 0.25f, 1.66f, 0.0f }, { 0.14f, 0.52f, 0.14f }, { 0.0f, 0.0f, 2.72159265f }, gold);
		part("Isekai.ModelGallery.Item.Staff.Core", PrimitiveMeshKind::Octahedron, 0.0f, { 0.0f, 1.78f, -0.05f }, { 0.52f, 0.70f, 0.42f }, { 0.30f, 0.88f, 1.0f, 1.0f });
		part("Isekai.ModelGallery.Item.Staff.Core.Glint", PrimitiveMeshKind::Octahedron, 0.0f, { -0.08f, 1.93f, -0.17f }, { 0.13f, 0.18f, 0.10f }, brightMetal);

		// Potion: a real bottle silhouette with neck, cork, collar, liquid body and label.
		part("Isekai.ModelGallery.Item.Potion.Bottle.Body", PrimitiveMeshKind::Capsule, 1.0f, { 0.0f, 0.73f, 0.0f }, { 0.58f, 0.50f, 0.48f }, potion);
		part("Isekai.ModelGallery.Item.Potion.Bottle.LiquidCore", PrimitiveMeshKind::Octahedron, 1.0f, { 0.0f, 0.69f, -0.26f }, { 0.30f, 0.42f, 0.08f }, potionLight);
		part("Isekai.ModelGallery.Item.Potion.Bottle.Shoulder", PrimitiveMeshKind::Sphere, 1.0f, { 0.0f, 1.05f, 0.0f }, { 0.45f, 0.30f, 0.40f }, potionLight);
		part("Isekai.ModelGallery.Item.Potion.Neck", PrimitiveMeshKind::Cylinder, 1.0f, { 0.0f, 1.27f, 0.0f }, { 0.20f, 0.34f, 0.20f }, { 0.66f, 0.24f, 0.62f, 1.0f });
		part("Isekai.ModelGallery.Item.Potion.Collar", PrimitiveMeshKind::Cylinder, 1.0f, { 0.0f, 1.39f, 0.0f }, { 0.27f, 0.08f, 0.27f }, gold);
		part("Isekai.ModelGallery.Item.Potion.Stopper", PrimitiveMeshKind::Cylinder, 1.0f, { 0.0f, 1.53f, 0.0f }, { 0.22f, 0.26f, 0.22f }, leather);
		part("Isekai.ModelGallery.Item.Potion.Stopper.Seal", PrimitiveMeshKind::Octahedron, 1.0f, { 0.0f, 1.69f, 0.0f }, { 0.28f, 0.26f, 0.24f }, gold);
		part("Isekai.ModelGallery.Item.Potion.Label", PrimitiveMeshKind::Wedge, 1.0f, { 0.0f, 0.79f, -0.31f }, { 0.34f, 0.26f, 0.045f }, { 0.92f, 0.82f, 0.62f, 1.0f });

		// Lantern: visible frame construction, warm faceted core, roof and raised handle.
		part("Isekai.ModelGallery.Item.Lantern.Base", PrimitiveMeshKind::Cube, 2.0f, { 0.0f, 0.38f, 0.0f }, { 0.76f, 0.14f, 0.66f }, darkMetal);
		part("Isekai.ModelGallery.Item.Lantern.Light", PrimitiveMeshKind::Octahedron, 2.0f, { 0.0f, 0.85f, -0.02f }, { 0.48f, 0.72f, 0.44f }, fire);
		for (int xSign = -1; xSign <= 1; xSign += 2) {
			for (int zSign = -1; zSign <= 1; zSign += 2) {
				const std::string postName = std::string("Isekai.ModelGallery.Item.Lantern.Post.") +
					(xSign < 0 ? "L" : "R") + (zSign < 0 ? "F" : "B");
				part(postName.c_str(), PrimitiveMeshKind::Cylinder, 2.0f,
					{ 0.31f * static_cast<float>(xSign), 0.86f, 0.27f * static_cast<float>(zSign) },
					{ 0.06f, 0.92f, 0.06f }, darkMetal);
			}
		}
		part("Isekai.ModelGallery.Item.Lantern.Top", PrimitiveMeshKind::Cube, 2.0f, { 0.0f, 1.33f, 0.0f }, { 0.76f, 0.14f, 0.66f }, darkMetal);
		part("Isekai.ModelGallery.Item.Lantern.Roof", PrimitiveMeshKind::Pyramid, 2.0f, { 0.0f, 1.54f, 0.0f }, { 0.92f, 0.34f, 0.82f }, gold);
		itemPart("Isekai.ModelGallery.Item.Lantern.Handle.Left", PrimitiveMeshKind::Cylinder, 2.0f, { -0.24f, 1.82f, 0.0f }, { 0.055f, 0.52f, 0.055f }, { 0.0f, 0.0f, -0.42f }, darkMetal);
		itemPart("Isekai.ModelGallery.Item.Lantern.Handle.Right", PrimitiveMeshKind::Cylinder, 2.0f, { 0.24f, 1.82f, 0.0f }, { 0.055f, 0.52f, 0.055f }, { 0.0f, 0.0f, 0.42f }, darkMetal);
		itemPart("Isekai.ModelGallery.Item.Lantern.Handle.Top", PrimitiveMeshKind::Cylinder, 2.0f, { 0.0f, 2.02f, 0.0f }, { 0.055f, 0.42f, 0.055f }, { 0.0f, 0.0f, 1.57079633f }, darkMetal);

		// Supply crate: separate planks, crossed braces, corner caps and visible fasteners.
		part("Isekai.ModelGallery.Item.SupplyCrate.Body", PrimitiveMeshKind::Cube, 3.0f, { 0.0f, 0.73f, 0.0f }, { 1.06f, 0.86f, 0.88f }, wood);
		part("Isekai.ModelGallery.Item.SupplyCrate.Plank.Top", PrimitiveMeshKind::Cube, 3.0f, { 0.0f, 1.19f, 0.0f }, { 1.18f, 0.11f, 0.98f }, { 0.52f, 0.31f, 0.13f, 1.0f });
		part("Isekai.ModelGallery.Item.SupplyCrate.Plank.Low", PrimitiveMeshKind::Cube, 3.0f, { 0.0f, 0.34f, -0.47f }, { 1.16f, 0.11f, 0.08f }, leather);
		part("Isekai.ModelGallery.Item.SupplyCrate.Plank.High", PrimitiveMeshKind::Cube, 3.0f, { 0.0f, 1.10f, -0.47f }, { 1.16f, 0.11f, 0.08f }, leather);
		itemPart("Isekai.ModelGallery.Item.SupplyCrate.Brace.A", PrimitiveMeshKind::Cube, 3.0f, { 0.0f, 0.72f, -0.50f }, { 0.12f, 1.08f, 0.07f }, { 0.0f, 0.0f, 0.72f }, { 0.62f, 0.38f, 0.16f, 1.0f });
		itemPart("Isekai.ModelGallery.Item.SupplyCrate.Brace.B", PrimitiveMeshKind::Cube, 3.0f, { 0.0f, 0.72f, -0.51f }, { 0.12f, 1.08f, 0.07f }, { 0.0f, 0.0f, -0.72f }, { 0.62f, 0.38f, 0.16f, 1.0f });
		for (int xSign = -1; xSign <= 1; xSign += 2) {
			for (int ySign = -1; ySign <= 1; ySign += 2) {
				const std::string capName = std::string("Isekai.ModelGallery.Item.SupplyCrate.Corner.") +
					(xSign < 0 ? "L" : "R") + (ySign < 0 ? "B" : "T");
				part(capName.c_str(), PrimitiveMeshKind::Cube, 3.0f,
					{ 0.52f * static_cast<float>(xSign), 0.72f + 0.38f * static_cast<float>(ySign), -0.52f },
					{ 0.16f, 0.16f, 0.07f }, darkMetal);
			}
		}
		part("Isekai.ModelGallery.Item.SupplyCrate.Lock", PrimitiveMeshKind::Octahedron, 3.0f, { 0.0f, 0.72f, -0.56f }, { 0.20f, 0.24f, 0.08f }, gold);

		// Environment-kit row: these are the same reusable asset constructors placed in
		// the live scenes, not simplified gallery doubles.
		AddIsekaiVillageHouseAsset(desc, "Isekai.ModelGallery.Environment.VillageHouse",
			IsekaiSandboxScale::ModelGalleryGrid(-3.0f, 0.20f, 9.0f),
			{ 0.66f, 0.58f, 0.42f, 1.0f }, wood, { 0.62f, 0.18f, 0.12f, 1.0f }, trim, false);
		AddIsekaiTreeAsset(desc, "Isekai.ModelGallery.Environment.ForestTree",
			IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.20f, 9.0f),
			wood, { 0.18f, 0.54f, 0.24f, 1.0f }, { 0.10f, 0.36f, 0.16f, 1.0f }, 2);
		AddIsekaiCampfireAsset(desc, "Isekai.ModelGallery.Environment.ForestCampfire",
			IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.20f, 8.25f),
			{ 0.42f, 0.44f, 0.44f, 1.0f }, wood, fire);
		AddIsekaiCastleTowerAsset(desc, "Isekai.ModelGallery.Environment.CastleTower",
			IsekaiSandboxScale::ModelGalleryGrid(3.0f, 0.20f, 9.0f), 5.40f,
			{ 0.44f, 0.46f, 0.48f, 1.0f }, darkMetal, tacticLane);

		AddIsekaiStaticInteractable(desc, "Isekai.ModelGallery.Catalog.Terminal",
			"Model Gallery Catalog - nine peoples, twenty professions, ten tactics, ambient life motions, equipment, environment kits and behavior pens",
			EcsInteractableKind::Pickup, IsekaiSandboxScale::ModelGalleryGrid(-5.2f, 0.0f, -11.2f),
			0.0f, 0.64f, 0.80f, false);

		// Ambient-life lane uses the same ECS components and CubeRig clips as town NPCs.
		// The player can walk among them to trigger greetings, dismissals and the guard
		// salute while burden actors expose their authored locomotion and arrival stop.
		auto addAmbientLifeActor = [&](const char* name, const char* label,
			GameplayVoxelActorRole role, EcsVoxelProfession profession, float x,
			EcsAmbientNpcLocomotionStyle locomotionStyle) {
			AddIsekaiVoxelActor(desc, name, label, role,
				IsekaiSandboxScale::ModelGalleryGrid(x, 0.28f, -12.0f), 0.0f, true,
				false, false, EcsVoxelSpecies::Human, profession);
			GameplayVoxelActorDesc& actor = desc.voxelActors.back();
			actor.ambientNpcEnabled = true;
			actor.ambientNpcWanderRadius = 1.85f;
			actor.ambientNpcLocomotionStyle = locomotionStyle;
		};
		addAmbientLifeActor(
			"Isekai.ModelGallery.Ambient.Standard", "Ambient Civilian - standard walk and greeting",
			GameplayVoxelActorRole::Villager, EcsVoxelProfession::Civilian, -4.0f,
			EcsAmbientNpcLocomotionStyle::Standard);
		addAmbientLifeActor(
			"Isekai.ModelGallery.Ambient.Holding", "Ambient Farmer - burden walk",
			GameplayVoxelActorRole::Villager, EcsVoxelProfession::Farmer, -2.0f,
			EcsAmbientNpcLocomotionStyle::Holding);
		addAmbientLifeActor(
			"Isekai.ModelGallery.Ambient.Drunk", "Ambient Tavern Traveler - drunk walk",
			GameplayVoxelActorRole::Villager, EcsVoxelProfession::Adventurer, 0.0f,
			EcsAmbientNpcLocomotionStyle::Drunk);
		addAmbientLifeActor(
			"Isekai.ModelGallery.Ambient.CarryCase", "Ambient Caravaner - case walk and stop",
			GameplayVoxelActorRole::Merchant, EcsVoxelProfession::Merchant, 2.0f,
			EcsAmbientNpcLocomotionStyle::CarryCase);
		addAmbientLifeActor(
			"Isekai.ModelGallery.Ambient.Guard", "Ambient Guard - proximity salute",
			GameplayVoxelActorRole::Guard, EcsVoxelProfession::Guard, 4.0f,
			EcsAmbientNpcLocomotionStyle::Standard);

		// A distant live pen keeps active combat AI out of the static comparison rows.
		// Walking into this end of the annex exercises real aggro, squad slots and attacks.
		AddIsekaiStaticVisual(desc, "Isekai.ModelGallery.BehaviorPen.Ground", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.14f, 16.0f),
			IsekaiSandboxScale::SceneGridFootprint(9.0f, 0.05f, 7.0f), { 0.30f, 0.14f, 0.12f, 1.0f }, true);
		AddIsekaiVoxelActor(desc, "Isekai.ModelGallery.BehaviorPen.Bandit.A", "Live Test Bandit A", GameplayVoxelActorRole::Bandit, IsekaiSandboxScale::ModelGalleryGrid(-1.5f, 0.28f, 16.0f), 3.14159265f, false, true, true);
		AddIsekaiVoxelActor(desc, "Isekai.ModelGallery.BehaviorPen.Bandit.B", "Live Test Bandit B", GameplayVoxelActorRole::Bandit, IsekaiSandboxScale::ModelGalleryGrid(-0.5f, 0.28f, 16.5f), 3.14159265f, false, true, true);
		AddIsekaiVoxelActor(desc, "Isekai.ModelGallery.BehaviorPen.Goblin.A", "Live Test Goblin A", GameplayVoxelActorRole::GoblinPlaceholder, IsekaiSandboxScale::ModelGalleryGrid(0.5f, 0.28f, 16.5f), 3.14159265f, false, true, true);
		AddIsekaiVoxelActor(desc, "Isekai.ModelGallery.BehaviorPen.Goblin.B", "Live Test Goblin B", GameplayVoxelActorRole::GoblinPlaceholder, IsekaiSandboxScale::ModelGalleryGrid(1.5f, 0.28f, 16.0f), 3.14159265f, false, true, true);
		for (size_t i = desc.voxelActors.size() - 4; i < desc.voxelActors.size(); ++i) {
			GameplayVoxelActorDesc& actor = desc.voxelActors[i];
			actor.battlefieldTacticEnabled = true;
			actor.battlefieldTacticRole = actor.role == GameplayVoxelActorRole::GoblinPlaceholder
				? EcsBattlefieldTacticRole::Skirmisher : EcsBattlefieldTacticRole::LineSword;
			actor.battlefieldArmyId = 1;
			actor.battlefieldSquadId = actor.role == GameplayVoxelActorRole::GoblinPlaceholder ? 13u : 12u;
			actor.battlefieldSlotId = static_cast<uint32_t>(i & 1u);
			actor.battlefieldSlotPosition = actor.position;
			actor.battlefieldTargetSquadId = 0;
		}
	}

	// AI_NAV_LIGHTWEIGHT_CLOTH: one anchor/cloth, static supports, metre dimensions.
	void AddRubberClothDisplay(GameplayTestLevelDesc& desc, const char* name,
		const DirectX::XMFLOAT3& anchor, LightweightCloth::PinMode pins,
		const DirectX::XMFLOAT4& color) {
		GameplayClothDesc cloth;
		cloth.name = name;
		cloth.anchorMeters = anchor;
		cloth.color = color;
		cloth.simulation.pins = pins;
		cloth.simulation.widthMeters = 2.8f;
		cloth.simulation.heightMeters = 1.7f;
		if (pins == LightweightCloth::PinMode::RopeEnds) cloth.simulation.rows = 1;
		desc.clothFlags.push_back(cloth);
		const auto support = [&](const char* suffix, float x, float y, float z,
			const DirectX::XMFLOAT3& size) {
			const std::string part = std::string(name) + suffix;
			AddIsekaiStaticVisual(desc, part.c_str(), PrimitiveMeshKind::Cube,
				{ anchor.x + x, y, anchor.z + z }, size, { 0.34f, 0.23f, 0.12f, 1.0f });
		};
		support(".Mast.Left", -0.065f, anchor.y * 0.5f, 0.0f, { 0.16f, anchor.y, 0.16f });
		support(".Foot.Left", -0.065f, 0.16f, 0.0f, { 0.54f, 0.30f, 0.54f });
		if (pins != LightweightCloth::PinMode::LeftEdge) {
			support(".Mast.Right", 2.865f, anchor.y * 0.5f, 0.0f, { 0.16f, anchor.y, 0.16f });
			support(".Foot.Right", 2.865f, 0.16f, 0.0f, { 0.54f, 0.30f, 0.54f });
		}
		if (pins == LightweightCloth::PinMode::TopEdge) {
			support(".Crossbar", 1.40f, anchor.y + 0.065f, 0.0f, { 3.10f, 0.16f, 0.16f });
		}
	}

	// AI_NAV_BLOOM_NIGHT_SHOWCASE
	// A real local scene for the course presentation: the player reaches this
	// node from Greenfall, enters a bounded moonless court, and sees the existing
	// HDR bloom pipeline respond to authored emissive sources plus ECS point
	// lights. Geometry is intentionally sparse so the lighting read is legible.
	void AddBloomNightShowcaseScene(GameplayTestLevelDesc& desc) {
		const DirectX::XMFLOAT4 floor = { 0.025f, 0.035f, 0.060f, 1.0f };
		const DirectX::XMFLOAT4 wall = { 0.045f, 0.060f, 0.105f, 1.0f };
		const DirectX::XMFLOAT4 trim = { 0.10f, 0.14f, 0.22f, 1.0f };
		const DirectX::XMFLOAT4 cyanEmitter = { 0.22f, 0.95f, 1.0f, 1.0f };
		const DirectX::XMFLOAT4 violetEmitter = { 0.72f, 0.26f, 1.0f, 1.0f };
		const DirectX::XMFLOAT4 amberEmitter = { 1.0f, 0.52f, 0.12f, 1.0f };
		const auto at = [](float x, float y, float z) {
			return IsekaiSandboxScale::BloomShowcaseMeters(x, y, z);
		};

		// The full court is a single sealed floor so the presentation does not
		// inherit the strategic map's flat fallback or expose a gap at the edge.
		AddIsekaiStaticVisual(desc, "Isekai.BloomNight.Court.Floor", PrimitiveMeshKind::Cube,
			at(0.0f, 0.06f, 0.0f), { 34.0f, 0.12f, 30.0f }, floor, true);
		AddIsekaiGroundCollision(desc, "Isekai.BloomNight.Court.Floor.Collision",
			at(0.0f, 0.02f, 0.0f), { 34.2f, 0.08f, 30.2f });

		// Low perimeter plinths and four tall pylons frame the sky without making
		// the scene another opaque room. Each support has a matching collider.
		AddIsekaiBox(desc, "Isekai.BloomNight.Perimeter.North", at(0.0f, 0.70f, 14.0f), { 34.0f, 1.4f, 0.55f }, wall);
		AddIsekaiBox(desc, "Isekai.BloomNight.Perimeter.South", at(0.0f, 0.70f, -14.0f), { 34.0f, 1.4f, 0.55f }, wall);
		AddIsekaiBox(desc, "Isekai.BloomNight.Perimeter.West", at(-16.7f, 0.70f, 0.0f), { 0.55f, 1.4f, 27.5f }, wall);
		AddIsekaiBox(desc, "Isekai.BloomNight.Perimeter.East", at(16.7f, 0.70f, 0.0f), { 0.55f, 1.4f, 27.5f }, wall);
		for (int side = -1; side <= 1; side += 2) {
			for (int zSide = -1; zSide <= 1; zSide += 2) {
				const float x = static_cast<float>(side) * 12.0f;
				const float z = static_cast<float>(zSide) * 9.5f;
				const std::string name = std::string("Isekai.BloomNight.Pylon.") +
					(side < 0 ? "West" : "East") + (zSide < 0 ? ".South" : ".North");
				AddIsekaiBox(desc, name.c_str(), at(x, 2.15f, z), { 1.10f, 4.30f, 1.10f }, trim);
			}
		}

		// The three visible sources are mounted on waist-high pedestals rather
		// than floating. Their ECS point lights and emissive primitive share the
		// same authored anchor, making the producer-to-pixel path inspectable.
		const wchar_t* orbTexture = L"Res/Effects/slash/texture/T_Electric_4x4_M.PNG";
		struct Orb {
			const char* id;
			float x;
			float z;
			DirectX::XMFLOAT4 color;
			DirectX::XMFLOAT3 lightColor;
			float intensity;
		};
		const Orb orbs[] = {
			{ "Cyan", -8.0f, 2.5f, cyanEmitter, { 0.18f, 0.82f, 1.0f }, 68.0f },
			{ "Violet", 0.0f, 7.5f, violetEmitter, { 0.68f, 0.20f, 1.0f }, 58.0f },
			{ "Amber", 8.0f, 2.5f, amberEmitter, { 1.0f, 0.38f, 0.08f }, 62.0f }
		};
		for (const Orb& orb : orbs) {
			const std::string pedestalName = std::string("Isekai.BloomNight.Pedestal.") + orb.id;
			AddIsekaiBox(desc, pedestalName.c_str(), at(orb.x, 0.55f, orb.z), { 1.45f, 1.0f, 1.45f }, trim);
			const std::string orbName = std::string("Isekai.BloomNight.Emitter.") + orb.id;
			desc.primitives.push_back(MakeIsekaiEmissivePrimitive(
				orbName.c_str(), PrimitiveMeshKind::Octahedron, at(orb.x, 1.65f, orb.z),
				{ 0.82f, 0.82f, 0.82f }, orb.color, orbTexture));
			const std::string lightName = std::string("Isekai.BloomNight.PointLight.") + orb.id;
			AddIsekaiPointLight(desc, lightName.c_str(), at(orb.x, 1.65f, orb.z), orb.lightColor, 12.0f, orb.intensity);
		}

		// A rear overhead source gives the player-facing silhouette a cool rim,
		// while remaining off the walkable centre so it cannot be mistaken for a
		// fourth interactable.
		AddIsekaiStaticVisual(desc, "Isekai.BloomNight.RimArch", PrimitiveMeshKind::Cube,
			at(0.0f, 4.20f, -10.0f), { 14.0f, 0.35f, 0.45f }, trim);
		AddIsekaiPointLight(desc, "Isekai.BloomNight.PointLight.Rim", at(0.0f, 4.0f, -10.0f),
			{ 0.16f, 0.36f, 1.0f }, 15.0f, 42.0f);

		GameplayLevelPortalDesc returnPortal = {};
		returnPortal.name = "Isekai.Portal.ReturnFromBloomNight";
		returnPortal.label = "Return to Greenfall";
		returnPortal.position = at(0.0f, 0.20f, 12.10f);
		returnPortal.destination = IsekaiSandboxScale::GreenfallGrid(-1.60f, 0.0f, 10.80f);
		GreenfallTerrain::RaiseArrivalToSurface(returnPortal.destination);
		returnPortal.destinationYaw = 3.14159265f;
		returnPortal.scaleMultiplier = 0.95f;
		returnPortal.interactableRangeMultiplier = 1.10f;
		returnPortal.cooldownSeconds = 0.75f;
		desc.portals.push_back(returnPortal);
	}

	// AI_NAV_SNOWFALL_TOWN_STAGING: formal world portal, continuous snow cover,
	// north warming shelter and readable south return. Metre coordinates throughout.
#include "IsekaiRegionalSettlementContent.inl"
#include "IsekaiSnowfallWarmShedA.inl"

	void AddSnowfallLocalScene(GameplayTestLevelDesc& desc, GameplayTestLevelDesc& overworld, const IsekaiSandboxState& sandbox) {
		using namespace IsekaiSandboxScale;
		const auto at = [](float x, float y, float z) { return SnowfallMeters(x, y, z); };
		const DirectX::XMFLOAT4 snowCap{ 0.83f, 0.90f, 0.96f, 1.0f };
		const DirectX::XMFLOAT4 bedrock{ 0.22f, 0.28f, 0.34f, 1.0f };
		const DirectX::XMFLOAT4 slate{ 0.30f, 0.37f, 0.43f, 1.0f };
		const DirectX::XMFLOAT4 timber{ 0.23f, 0.15f, 0.105f, 1.0f };
		const DirectX::XMFLOAT4 cabinWall{ 0.51f, 0.36f, 0.22f, 1.0f };
		const DirectX::XMFLOAT4 warmGlass{ 0.99f, 0.61f, 0.22f, 1.0f };
		const DirectX::XMFLOAT4 pine{ 0.12f, 0.31f, 0.32f, 1.0f };

		constexpr float w = SnowfallTownHalfWidthMeters;
		constexpr float d = SnowfallTownHalfDepthMeters;
		constexpr float bedDepth = 0.38f;
		const DirectX::XMFLOAT3 bedCenter = at(0.0f, SnowfallSafetyBedTopY - bedDepth * 0.5f, 0.0f);
		const DirectX::XMFLOAT3 bedSize{ 2.0f * w, bedDepth, 2.0f * d };
		AddIsekaiStaticVisual(desc, "Isekai.Snowfall.Ground.SafetyBed", PrimitiveMeshKind::Cube,
			bedCenter, bedSize, bedrock);
		AddIsekaiGroundCollision(desc, "Isekai.Snowfall.Ground.SafetyBed.Collision", bedCenter, bedSize);

		// All walkable ground above the safety bed belongs to the snow heightfield.
		// Extend supports to the bed so compacted snow cannot expose floating bases.
		const auto rootedBox = [&](const char* id, float x, float z, float sx, float topY, float sz,
			const DirectX::XMFLOAT4& color) {
			AddIsekaiBox(desc, id, at(x, (topY + SnowfallSafetyBedTopY) * 0.5f, z),
				{ sx, topY - SnowfallSafetyBedTopY, sz }, color);
		};

		// Perimeter collision is visible as continuous stone retaining walls. The
		// return arch and portal stand in front, on the supported side of the wall.
		const auto border = [&](const char* id, float x, float z, float sx, float sz) {
			const std::string name = std::string("Isekai.Snowfall.Border.") + id;
			rootedBox(name.c_str(), x, z, sx, 3.2f, sz, bedrock);
			AddIsekaiStaticVisual(desc, (name + ".SnowCap").c_str(), PrimitiveMeshKind::Cube,
				at(x, 3.23f, z), { sx, 0.10f, sz }, snowCap);
		};
		border("North", 0.0f, -d + 0.4f, 2.0f * w, 0.8f);
		border("South", 0.0f, d - 0.4f, 2.0f * w, 0.8f);
		border("West", -w + 0.4f, 0.0f, 0.8f, 2.0f * d - 1.6f);
		border("East", w - 0.4f, 0.0f, 0.8f, 2.0f * d - 1.6f);

		const auto house = [&](const char* id, float x, float z, bool sideDoor) {
			AddIsekaiVillageHouseAsset(desc, id, at(x, 0.0f, z), cabinWall, timber, snowCap, slate, sideDoor);
			// Preserve the plinth's top and extend its foot down to solid support.
			const std::string foundation = std::string(id) + ".Foundation";
			AddIsekaiStaticVisual(desc, (foundation + ".BuriedBase").c_str(), PrimitiveMeshKind::Cube,
				at(x, SnowfallSafetyBedTopY * 0.5f, z), { 7.30f, -SnowfallSafetyBedTopY, 5.90f }, bedrock);
			AddIsekaiColliderProxy(desc, (foundation + ".Collision").c_str(),
				at(x, (0.56f + SnowfallSafetyBedTopY) * 0.5f, z),
				{ 7.30f, 0.56f - SnowfallSafetyBedTopY, 5.90f }, PhysicsColliderRole::Wall);
		};
		house("Isekai.Snowfall.House.West", -14.5f, 1.0f, false);
		house("Isekai.Snowfall.House.East", 14.5f, -4.0f, true);
		house("Isekai.Snowfall.House.Outfitter", -13.0f, -14.5f, true);

		// A real two-room shelter replaces the previous open north lodge. Its
		// court approach remains the deformable snow (no paved or proxy overlay).
		AddSnowfallWarmShedA(desc);

		// Corner evergreens and a few squared strata outside the retaining wall
		// give the clearing an alpine context without scattering obstacles in its centre.
		const DirectX::XMFLOAT2 trees[] = { { -16.0f, -8.2f }, { 16.0f, 10.4f },
			{ 13.9f, -15.9f }, { -15.9f, 14.6f }, { 17.6f, -9.9f }, { -17.4f, -18.8f } };
		for (size_t index = 0; index < std::size(trees); ++index) {
			const auto& tree = trees[index];
			const std::string stem = "Isekai.Snowfall.Pine." + std::to_string(index);
			const float s = 1.0f + 0.12f * static_cast<float>(index % 3);
			rootedBox((stem + ".Trunk").c_str(), tree.x, tree.y, 0.46f, 2.1f, 0.46f, timber);
			for (int tier = 0; tier < 3; ++tier) {
				const float tierWidth = (3.15f - 0.75f * static_cast<float>(tier)) * s;
				const float y = (2.22f + 0.80f * static_cast<float>(tier)) * s;
				const std::string canopy = stem + ".Canopy." + std::to_string(tier);
				AddIsekaiStaticVisual(desc, canopy.c_str(), PrimitiveMeshKind::Pyramid, at(tree.x, y, tree.y),
					{ tierWidth, 1.75f * s, tierWidth }, pine);
				AddIsekaiStaticVisual(desc, (canopy + ".Frost").c_str(), PrimitiveMeshKind::Pyramid,
					at(tree.x, y + 0.44f * s, tree.y), { tierWidth * 0.58f, 0.89f * s, tierWidth * 0.58f }, snowCap);
			}
		}
		for (float side : { -1.0f, 1.0f }) {
			const std::string stem = side < 0.0f ? "Isekai.Snowfall.Ridge.West" : "Isekai.Snowfall.Ridge.East";
			AddIsekaiStaticVisual(desc, (stem + ".Foot").c_str(), PrimitiveMeshKind::Cube,
				at((w + 8.5f) * side, 1.2f, -17.0f), { 17.0f, 5.2f, 28.0f }, bedrock);
			AddIsekaiStaticVisual(desc, (stem + ".Slope").c_str(), PrimitiveMeshKind::Cube,
				at((w + 10.5f) * side, 4.9f, -21.0f), { 12.0f, 2.3f, 19.0f }, slate);
			AddIsekaiStaticVisual(desc, (stem + ".SnowCap").c_str(), PrimitiveMeshKind::Cube,
				at((w + 10.5f) * side, 6.21f, -21.0f), { 12.0f, 0.34f, 19.0f }, snowCap);
		}
		for (float x : { -3.55f, 3.55f }) {
			const std::string stem = x < 0.0f ? "Isekai.Snowfall.Gate.West" : "Isekai.Snowfall.Gate.East";
			rootedBox((stem + ".Post").c_str(), x, 19.0f, 0.75f, 3.3f, 0.86f, timber);
			AddIsekaiStaticVisual(desc, (stem + ".Lantern").c_str(), PrimitiveMeshKind::Cube,
				at(x, 2.7f, 18.50f), { 0.39f, 0.52f, 0.25f }, warmGlass);
		}
		AddIsekaiBox(desc, "Isekai.Snowfall.Gate.Beam", at(0.0f, 3.30f, 19.0f),
			{ 7.88f, 0.38f, 0.92f }, timber);
		AddIsekaiStaticVisual(desc, "Isekai.Snowfall.Gate.SnowCap", PrimitiveMeshKind::Cube,
			at(0.0f, 3.55f, 19.0f), { 7.94f, 0.14f, 0.98f }, snowCap);

		const IsekaiTownDesc* town = FindIsekaiSandboxTownById(sandbox, "town_snowfall");
		const DirectX::XMFLOAT3 nodePosition = IsekaiSandboxOverworldPosition(sandbox,
			town ? town->position : SnowfallOverworldAuthoredPosition, 0.0f);
		constexpr float entryZMeters = 9.85f;
		constexpr float exitZMeters = 19.0f;
		const auto restingSnowY = [](float x, float z) {
			return SnowfallSnow::Sample(SnowfallSnow::RestingHeights(),
				x + SnowfallTownHalfWidthMeters, z + SnowfallTownHalfDepthMeters);
		};
		GameplayLevelPortalDesc enter = {};
		enter.name = "Isekai.Portal.EnterSnowfall";
		enter.label = "Enter Snowfall";
		enter.position = { nodePosition.x + 1.65f, 0.20f, nodePosition.z - 1.65f };
		enter.destination = at(0.0f, restingSnowY(0.0f, entryZMeters) + 0.035f, entryZMeters);
		enter.destinationYaw = kIsekaiPi;
		enter.scaleMultiplier = 1.15f;
		enter.interactableRangeMultiplier = 1.75f;
		enter.cooldownSeconds = 0.75f;
		overworld.portals.push_back(enter);

		GameplayLevelPortalDesc leave = {};
		leave.name = "Isekai.Portal.ReturnOverworldFromSnowfall";
		leave.label = "Return to Overworld from Snowfall";
		leave.position = at(0.0f, restingSnowY(0.0f, exitZMeters) + 0.20f, exitZMeters);
		leave.destination = { nodePosition.x + 3.8f, 0.0f, nodePosition.z - 3.8f };
		leave.destinationYaw = 2.35f;
		leave.scaleMultiplier = 0.9f;
		leave.interactableRangeMultiplier = 1.10f;
		leave.cooldownSeconds = 0.75f;
		desc.portals.push_back(leave);
	}

	// AI_NAV_NORTH_ROAD_WATCH: ordinary overworld entry and world-space services.
	void AddNorthRoadWatchLocalScene(GameplayTestLevelDesc& desc, GameplayTestLevelDesc& overworld, const IsekaiSandboxState& sandbox) {
		using namespace IsekaiNorthRoadWatch;
		if (!AppendLevelContent(desc)) return;
		const auto at = IsekaiSandboxOverworldPosition(sandbox, StrategicPosition, 0.0f);
		const DirectX::XMFLOAT4 darkWood{.23f,.17f,.12f,1}, trailCloth{.74f,.26f,.13f,1};
		const DirectX::XMFLOAT4 warmOchre{.78f,.55f,.23f,1}, paper{.86f,.78f,.53f,1};
		// One orange banner on each side of the cut signals the actual south opening.
		// All signs stand outside capsule corridors and keep the cooked room and road intact.
		for (const float x : {-3.48f, 1.48f}) {
			const auto stem = std::string(x < 0 ? "Isekai.NorthRoadWatch.Arrival.Left" : "Isekai.NorthRoadWatch.Arrival.Right");
			AddIsekaiStaticVisual(desc, (stem+".Post").c_str(), PrimitiveMeshKind::Cube, World(x, 1.05f, -13.4f), {.15f,2.5f,.15f}, darkWood);
			AddIsekaiStaticVisual(desc, (stem+".Banner").c_str(), PrimitiveMeshKind::Cube, World(x, 1.65f, -13.4f), {.66f,.82f,.065f}, trailCloth);
			AddIsekaiStaticVisual(desc, (stem+".Stripe").c_str(), PrimitiveMeshKind::Cube, World(x, 1.69f, -13.445f), {.54f,.12f,.035f}, warmOchre);
		}
		AddIsekaiStaticVisual(overworld, "Isekai.NorthRoadWatch.Overworld.Post", PrimitiveMeshKind::Cube,
			{at.x, .83f, at.z}, {.19f,1.75f,.19f}, darkWood);
		AddIsekaiStaticVisual(overworld, "Isekai.NorthRoadWatch.Overworld.Banner", PrimitiveMeshKind::Cube,
			{at.x, 1.3f, at.z}, {.82f,.55f,.14f}, trailCloth);
		// Distinct paper bundles stand against the genuine reception desk and the
		// first archive cabinet. Their focus points sit in front of the native boxes.
		AddIsekaiStaticVisual(desc, "Isekai.NorthRoadWatch.SlipOnDesk", PrimitiveMeshKind::Cube,
			World(-20.68f,1.383f,-7.06f), {.34f,.028f,.26f}, paper);
		AddIsekaiStaticVisual(desc, "Isekai.NorthRoadWatch.ArchiveRibbon", PrimitiveMeshKind::Cube,
			World(15.88f,1.31f,11.864f), {.36f,.14f,.026f}, warmOchre);
		AddIsekaiStaticInteractable(desc, DeskEntity, "North Road Patrol Desk", EcsInteractableKind::Pickup,
			World(-20.24f,.90f,-7.0f), 0.0f, .4f, .46f, false, false);
		AddIsekaiStaticInteractable(desc, ArchiveEntity, "North Road Archive", EcsInteractableKind::Pickup,
			World(15.89f,1.00f,11.74f), 0.0f, .4f, .46f, false, false);

		GameplayLevelPortalDesc arrive{};
		arrive.name = EnterPortal;
		arrive.label = "Enter North Road Watch";
		arrive.position = {at.x, .15f, at.z};
		arrive.destination = World(-11.0f, .312f, -25.0f);
		arrive.destinationYaw = .44f;
		arrive.scaleMultiplier = .72f;
		arrive.interactableRangeMultiplier = 1.60f;
		arrive.cooldownSeconds = .75f;
		overworld.portals.push_back(arrive);
		GameplayLevelPortalDesc leave{};
		leave.name = LeavePortal;
		leave.label = "Return to Overworld from North Road Watch";
		leave.position = World(-12.87f, .49f, -25.08f);
		leave.destination = {at.x - 1.8f, 0.0f, at.z + 2.1f};
		leave.destinationYaw = -.71f;
		leave.scaleMultiplier = .72f;
		leave.interactableRangeMultiplier = 1.35f;
		leave.cooldownSeconds = .75f;
		desc.portals.push_back(leave);
	}

	// A project-owned surface paint layer, not a layout generator or a
	// walkability mask. '.' preserves the existing terrain and its support.
	constexpr int kGreenfallGroundRadius = 14;
	using GreenfallFootways = std::array<std::string, 2 * kGreenfallGroundRadius + 1>;

	GreenfallFootways ReadGreenfallFootways(const IsekaiSandboxState& sandbox) {
		const std::string path = sandbox.dataRoot + "/greenfall_public_footways.txt";
		std::ifstream input(path);
		GreenfallFootways rows{};
		bool valid = true;
		for (auto& row : rows) {
			if (!std::getline(input, row)) { valid = false; break; }
			if (!row.empty() && row.back() == '\r') row.pop_back();
			if (row.size() != rows.size() || row.find_first_not_of(".tgf") != std::string::npos) {
				valid = false;
				break;
			}
		}
		std::string extra;
		if (!valid || std::getline(input, extra)) {
			std::printf("[Greenfall] Invalid or missing footway paint: %s; using original ground.\n", path.c_str());
			return {};
		}
		return rows;
	}

	#include "GreenfallLakesideSetPieces.inl"

	void AddGreenfallLocalScene(GameplayTestLevelDesc& desc, const IsekaiSandboxState& sandbox) {
		const bool lakeside = GreenfallTerrain::Ready();
		const DirectX::XMFLOAT4 grass = FindBlockColor(sandbox, "grass_plain", { 0.31f, 0.64f, 0.36f, 1.0f });
		const DirectX::XMFLOAT4 townStone = FindBlockColor(sandbox, "town_stone", { 0.55f, 0.55f, 0.52f, 1.0f });
		const DirectX::XMFLOAT4 wood = { 0.56f, 0.35f, 0.18f, 1.0f };
		const DirectX::XMFLOAT4 roof = { 0.72f, 0.18f, 0.12f, 1.0f };
		const DirectX::XMFLOAT4 field = { 0.74f, 0.68f, 0.34f, 1.0f };
		const DirectX::XMFLOAT4 cloth = { 0.86f, 0.82f, 0.58f, 1.0f };
		const DirectX::XMFLOAT4 board = { 0.44f, 0.27f, 0.13f, 1.0f };
		const DirectX::XMFLOAT4 herb = { 0.18f, 0.72f, 0.36f, 1.0f };
		const DirectX::XMFLOAT4 grain = { 0.86f, 0.76f, 0.34f, 1.0f };
		const DirectX::XMFLOAT4 greenLeaf = { 0.18f, 0.55f, 0.24f, 1.0f };
		const DirectX::XMFLOAT4 riverWater = { 0.10f, 0.43f, 0.58f, 1.0f };
		const DirectX::XMFLOAT4 riverShallow = { 0.18f, 0.58f, 0.62f, 1.0f };
		const DirectX::XMFLOAT4 riverReed = { 0.30f, 0.60f, 0.28f, 1.0f };
		const DirectX::XMFLOAT4 laneDark = { 0.28f, 0.22f, 0.16f, 1.0f };
		const DirectX::XMFLOAT4 darkWood = { 0.34f, 0.20f, 0.10f, 1.0f };
		const DirectX::XMFLOAT4 warmLight = { 0.96f, 0.62f, 0.24f, 1.0f };
		const DirectX::XMFLOAT4 tavernDeck = { 0.46f, 0.28f, 0.13f, 1.0f };
		const DirectX::XMFLOAT4 guildStone = { 0.42f, 0.43f, 0.46f, 1.0f };
		const DirectX::XMFLOAT4 guildTrim = { 0.30f, 0.32f, 0.40f, 1.0f };
		const DirectX::XMFLOAT4 parchment = { 0.88f, 0.82f, 0.62f, 1.0f };
		const DirectX::XMFLOAT4 blueBanner = { 0.20f, 0.30f, 0.68f, 1.0f };
		IsekaiTownVoxelAssetPalette townKit = {};
		townKit.wood = wood;
		townKit.darkWood = darkWood;
		townKit.roof = roof;
		townKit.stone = townStone;
		townKit.guildStone = guildStone;
		townKit.guildTrim = guildTrim;
		townKit.board = board;
		townKit.tavernDeck = tavernDeck;
		townKit.cloth = cloth;
		townKit.parchment = parchment;
		townKit.blueBanner = blueBanner;
		townKit.herb = herb;
		townKit.grain = grain;
		if (!lakeside) {
			const GreenfallFootways footways = ReadGreenfallFootways(sandbox);
			const DirectX::XMFLOAT4 tavernWalk = FindBlockColor(sandbox, "greenfall_tavern_walk", { 0.67f, 0.53f, 0.39f, 1.0f });
			const DirectX::XMFLOAT4 guildWalk = FindBlockColor(sandbox, "greenfall_guild_walk", { 0.54f, 0.60f, 0.62f, 1.0f });
			const DirectX::XMFLOAT4 farmWalk = FindBlockColor(sandbox, "greenfall_farm_walk", { 0.66f, 0.54f, 0.35f, 1.0f });
			int tileIndex = 0;
			for (int z = -kGreenfallGroundRadius; z <= kGreenfallGroundRadius; ++z) {
				const auto& paint = footways[z + kGreenfallGroundRadius];
				for (int x = -kGreenfallGroundRadius; x <= kGreenfallGroundRadius; ++x) {
					DirectX::XMFLOAT4 color = grass;
					float height = 0.11f;
					if ((std::abs(x) <= 1 && std::abs(z) <= 12) || (std::abs(z) <= 1 && std::abs(x) <= 12)) {
						color = townStone;
						height = 0.14f;
					}
					if (x <= -6 && z >= 5) {
						color = field;
						height = 0.12f;
					}
					if (!paint.empty()) {
						switch (paint[x + kGreenfallGroundRadius]) {
						case 't': color = tavernWalk; break;
						case 'g': color = guildWalk; break;
						case 'f': color = farmWalk; break;
						}
					}
					// R21 keeps the fishing verb on a legible destination at the far
					// southwest edge. This authored water footprint replaces field tiles;
					// it is not another marker or timer-driven activity in the square.
					if (x <= -11 && z >= 11) {
						color = ((x + z) & 1) == 0 ? riverWater : riverShallow;
						height = 0.055f;
					}
					char name[64] = {};
					std::snprintf(name, sizeof(name), "Isekai.Greenfall.Tile.%03d", tileIndex++);
					AddIsekaiMapTile(desc, name, IsekaiSandboxScale::GreenfallGrid(static_cast<float>(x), 0.0f, static_cast<float>(z)), color, height);
				}
			}

			// The eastbound road-life actors patrol beyond the original town square.
			// Give that route real Ground geometry instead of relying on an authored
			// spawn/portal Y as an invisible fallback floor. The road is flat-colour
			// block geometry; it deliberately carries no surface texture material.
			for (int z = -8; z <= 8; ++z) {
				for (int x = 15; x <= 23; ++x) {
					const bool roadLane = std::abs(z) <= 1;
					char name[80] = {};
					std::snprintf(name, sizeof(name), "Isekai.Greenfall.EastRoad.Ground.%03d", tileIndex++);
					AddIsekaiMapTile(
						desc,
						name,
						IsekaiSandboxScale::GreenfallGrid(static_cast<float>(x), 0.0f, static_cast<float>(z)),
						roadLane ? townStone : grass,
						roadLane ? 0.14f : 0.11f);
				}
			}
			// Match the visible town footprint with three merged Ground volumes. The
			// southwest river tiles remain a real opening rather than walkable invisible
			// floor, while the east road receives its own bounded support volume.
			AddIsekaiGroundCollision(
				desc,
				"Isekai.Greenfall.Ground.TownEast",
				IsekaiSandboxScale::GreenfallGrid(2.0f, 0.07f, 0.0f),
				{ 75.0f, 0.14f, 87.0f });
			AddIsekaiGroundCollision(
				desc,
				"Isekai.Greenfall.Ground.TownWestWithoutRiver",
				IsekaiSandboxScale::GreenfallGrid(-12.5f, 0.07f, -2.0f),
				{ 12.0f, 0.14f, 75.0f });
			AddIsekaiGroundCollision(
				desc,
				"Isekai.Greenfall.Ground.EastRoad",
				IsekaiSandboxScale::GreenfallGrid(19.0f, 0.07f, 0.0f),
				{ 27.0f, 0.14f, 51.0f });

			AddGreenfallTavernVoxelModelAsset(desc, "Isekai.Greenfall.Asset.Tavern.WarmRumorRoom", -8.60f, -7.25f, townKit);
		}
		AddRubberClothDisplay(desc, "Isekai.Greenfall.Cloth.TownStandard",
			{ IsekaiSandboxScale::GreenfallOriginX + 5.0f, 3.65f, 12.0f },
			LightweightCloth::PinMode::LeftEdge, { 0.12f, 0.43f, 0.70f, 1.0f });

		if (!lakeside) {
			AddIsekaiVillageHouseAsset(desc, "Isekai.Greenfall.Asset.House.MerchantHome",
				IsekaiSandboxScale::GreenfallGrid(8.15f, 0.0f, 7.45f), { 0.72f, 0.62f, 0.43f, 1.0f }, darkWood, roof, townKit.blueBanner, false);
			AddIsekaiVillageHouseAsset(desc, "Isekai.Greenfall.Asset.House.NorthAlley",
				IsekaiSandboxScale::GreenfallGrid(-4.85f, 0.0f, -8.90f), { 0.66f, 0.58f, 0.42f, 1.0f }, darkWood, { 0.54f, 0.18f, 0.12f, 1.0f }, townKit.parchment, true);
		}
		AddIsekaiVillageHouseAsset(desc, "Isekai.Greenfall.Asset.House.GateCaller",
			IsekaiSandboxScale::GreenfallGrid(4.95f, 0.0f, -8.15f), { 0.58f, 0.66f, 0.46f, 1.0f }, darkWood, { 0.48f, 0.20f, 0.13f, 1.0f }, townKit.herb, false);

		// R17 property slice: a metre-authored, enterable half-house at the end of
		// its own south-lane branch. The broken shell stays static scenery; repair
		// anchors are dynamic ECS interaction proxies and repaired parts are spawned
		// by Scene.cpp from the persistent RPG profile.
		const DirectX::XMFLOAT3 halfHouse = IsekaiSandboxScale::GreenfallHalfHousePosition();
		const DirectX::XMFLOAT4 wornPlaster = { 0.70f, 0.64f, 0.52f, 1.0f };
		const DirectX::XMFLOAT4 foundationStone = { 0.36f, 0.38f, 0.40f, 1.0f };
		const DirectX::XMFLOAT4 emberDark = { 0.22f, 0.12f, 0.08f, 1.0f };
		AddIsekaiStaticVisual(desc, "Isekai.Greenfall.Path.SouthLaneHalfHouse.A", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::GreenfallGrid(1.65f, 0.16f, 6.60f), { 1.05f, 0.05f, 9.80f }, laneDark);
		AddIsekaiStaticVisual(desc, "Isekai.Greenfall.Path.SouthLaneHalfHouse.B", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::GreenfallGrid(3.05f, 0.16f, 9.30f), { 7.30f, 0.05f, 1.05f }, laneDark);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Foundation", PrimitiveMeshKind::Cube,
			halfHouse, { 0.0f, 0.16f, 0.0f }, { 7.20f, 0.30f, 5.40f }, foundationStone);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Floor", PrimitiveMeshKind::Cube,
			halfHouse, { 0.0f, 0.34f, 0.0f }, { 6.76f, 0.16f, 4.96f }, { 0.38f, 0.25f, 0.14f, 1.0f });
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Wall.Back", PrimitiveMeshKind::Cube,
			halfHouse, { 0.0f, 1.84f, 2.56f }, { 7.20f, 3.20f, 0.28f }, wornPlaster);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Wall.Left", PrimitiveMeshKind::Cube,
			halfHouse, { -3.46f, 1.84f, 0.0f }, { 0.28f, 3.20f, 5.40f }, wornPlaster);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Wall.Right", PrimitiveMeshKind::Cube,
			halfHouse, { 3.46f, 1.84f, 0.0f }, { 0.28f, 3.20f, 5.40f }, wornPlaster);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Wall.Front.Left", PrimitiveMeshKind::Cube,
			halfHouse, { -2.30f, 1.84f, -2.56f }, { 2.30f, 3.20f, 0.28f }, wornPlaster);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Wall.Front.Right", PrimitiveMeshKind::Cube,
			halfHouse, { 2.40f, 1.84f, -2.56f }, { 2.10f, 3.20f, 0.28f }, wornPlaster);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Door.Lintel", PrimitiveMeshKind::Cube,
			halfHouse, { 0.05f, 2.84f, -2.56f }, { 2.50f, 0.34f, 0.32f }, darkWood);
		for (float x : { -3.22f, -1.08f, 1.08f, 3.22f }) {
			char beamName[48] = {};
			std::snprintf(beamName, sizeof(beamName), "Frame.Vertical.%+.2f", x);
			AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", beamName, PrimitiveMeshKind::Cube,
				halfHouse, { x, 1.86f, 2.39f }, { 0.18f, 3.30f, 0.18f }, darkWood);
		}
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Frame.BackCross", PrimitiveMeshKind::Cube,
			halfHouse, { 0.0f, 1.76f, 2.38f }, { 6.70f, 0.18f, 0.18f }, darkWood);
		for (float z : { -2.18f, 0.0f, 2.18f }) {
			char leftRafterName[48] = {};
			char rightRafterName[48] = {};
			std::snprintf(leftRafterName, sizeof(leftRafterName), "Rafter.Left.%+.2f", z);
			std::snprintf(rightRafterName, sizeof(rightRafterName), "Rafter.Right.%+.2f", z);
			AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", leftRafterName, PrimitiveMeshKind::Cube,
				halfHouse, { -1.74f, 3.72f, z }, { 3.74f, 0.18f, 0.18f }, { 0.0f, 0.0f, 0.29f }, darkWood);
			AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", rightRafterName, PrimitiveMeshKind::Cube,
				halfHouse, { 1.74f, 3.72f, z }, { 3.74f, 0.18f, 0.18f }, { 0.0f, 0.0f, -0.29f }, darkWood);
		}
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Ridge", PrimitiveMeshKind::Cylinder,
			halfHouse, { 0.0f, 4.16f, 0.0f }, { 0.22f, 5.76f, 0.22f }, { 1.5707963f, 0.0f, 0.0f }, darkWood);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Hearth.Base", PrimitiveMeshKind::Cube,
			halfHouse, { 1.70f, 0.52f, 1.04f }, { 1.44f, 0.34f, 1.10f }, foundationStone);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Hearth.ColdAsh", PrimitiveMeshKind::Cylinder,
			halfHouse, { 1.70f, 0.72f, 1.04f }, { 0.78f, 0.08f, 0.78f }, emberDark);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Door.FrameLeft", PrimitiveMeshKind::Cube,
			halfHouse, { -1.18f, 1.68f, -2.72f }, { 0.18f, 2.90f, 0.18f }, darkWood);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.Asset.HalfHouse", "Door.FrameRight", PrimitiveMeshKind::Cube,
			halfHouse, { 1.28f, 1.68f, -2.72f }, { 0.18f, 2.90f, 0.18f }, darkWood);
		AddIsekaiColliderProxy(desc, "Isekai.Greenfall.Asset.HalfHouse.Collision.Back",
			IsekaiEnvironmentOffset(halfHouse, { 0.0f, 1.84f, 2.56f }), { 7.20f, 3.20f, 0.28f }, PhysicsColliderRole::Wall);
		AddIsekaiColliderProxy(desc, "Isekai.Greenfall.Asset.HalfHouse.Collision.Left",
			IsekaiEnvironmentOffset(halfHouse, { -3.46f, 1.84f, 0.0f }), { 0.28f, 3.20f, 5.40f }, PhysicsColliderRole::Wall);
		AddIsekaiColliderProxy(desc, "Isekai.Greenfall.Asset.HalfHouse.Collision.Right",
			IsekaiEnvironmentOffset(halfHouse, { 3.46f, 1.84f, 0.0f }), { 0.28f, 3.20f, 5.40f }, PhysicsColliderRole::Wall);
		AddIsekaiColliderProxy(desc, "Isekai.Greenfall.Asset.HalfHouse.Collision.FrontLeft",
			IsekaiEnvironmentOffset(halfHouse, { -2.30f, 1.84f, -2.56f }), { 2.30f, 3.20f, 0.28f }, PhysicsColliderRole::Wall);
		AddIsekaiColliderProxy(desc, "Isekai.Greenfall.Asset.HalfHouse.Collision.FrontRight",
			IsekaiEnvironmentOffset(halfHouse, { 2.40f, 1.84f, -2.56f }), { 2.10f, 3.20f, 0.28f }, PhysicsColliderRole::Wall);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.HalfHouse.Interact.Roof",
			"South-Lane Half-House Roof Brace - inspect the rain problem", EcsInteractableKind::Pickup,
			IsekaiSandboxScale::GreenfallHalfHouseRepairPosition(0), 0.0f, 0.64f, 0.62f, false, false);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.HalfHouse.Interact.Hearth",
			"South-Lane Half-House Hearth - inspect the smoke problem", EcsInteractableKind::Pickup,
			IsekaiSandboxScale::GreenfallHalfHouseRepairPosition(1), 0.0f, 0.64f, 0.62f, false, false);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.HalfHouse.Interact.Lock",
			"South-Lane Half-House Door Lock - inspect the theft problem", EcsInteractableKind::Pickup,
			IsekaiSandboxScale::GreenfallHalfHouseRepairPosition(2), 0.0f, 0.64f, 0.62f, false, false);

		// A dedicated, low-attention east-lane destination for the first crafting
		// loop.  It is one short branch off the main road, clear of the market,
		// notice board, tavern and guild interaction clusters.
		constexpr float kMoonleafApothecaryGridX = 8.45f;
		constexpr float kMoonleafApothecaryGridZ = 3.90f;
		AddIsekaiStaticVisual(desc, "Isekai.Greenfall.Path.EastLaneToMoonleaf", PrimitiveMeshKind::Cube,
			IsekaiSandboxScale::GreenfallGrid(kMoonleafApothecaryGridX, 0.16f, 1.42f),
			{ 1.28f, 0.05f, 8.60f }, laneDark);
		AddGreenfallMoonleafApothecaryVoxelAsset(desc,
			"Isekai.Greenfall.Asset.Industry.MoonleafApothecary",
			kMoonleafApothecaryGridX, kMoonleafApothecaryGridZ, townKit);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Industry.MoonleafApothecary.Interact.Workbench",
			"Settlement Industry - Greenfall Moonleaf Apothecary", EcsInteractableKind::Pickup,
			IsekaiGreenfallAssetPoint(kMoonleafApothecaryGridX, kMoonleafApothecaryGridZ, 0.88f, 0.0f, -3.42f),
			0.0f, 0.68f, 0.78f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Industry.MoonleafApothecary.Interact.ManualMortar",
			"Settlement Industry - Moonleaf Manual Mortar", EcsInteractableKind::Pickup,
			IsekaiGreenfallAssetPoint(kMoonleafApothecaryGridX, kMoonleafApothecaryGridZ, 1.44f, 0.0f, -3.42f),
			0.0f, 0.44f, 0.58f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Industry.MoonleafApothecary.Interact.ManualCauldron",
			"Settlement Industry - Moonleaf Manual Cauldron", EcsInteractableKind::Pickup,
			IsekaiGreenfallAssetPoint(kMoonleafApothecaryGridX, kMoonleafApothecaryGridZ, -1.72f, 0.0f, -3.42f),
			0.0f, 0.48f, 0.62f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Industry.MoonleafApothecary.Interact.ManualClarification",
			"Settlement Industry - Moonleaf Manual Clarification Rack", EcsInteractableKind::Pickup,
			IsekaiGreenfallAssetPoint(kMoonleafApothecaryGridX, kMoonleafApothecaryGridZ, 2.39f, 0.0f, -3.42f),
			0.0f, 0.44f, 0.58f, false);

		if (!lakeside) {
			AddGreenfallGuildVoxelModelAsset(desc, "Isekai.Greenfall.Asset.Guild.AdventurerHall", 8.90f, -8.25f, townKit);
		}
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Tavern.Interact.Counter", "Greenfall Tavern - ask for rumors", EcsInteractableKind::Pickup, IsekaiSandboxScale::GreenfallGrid(-8.60f, 0.0f, -4.34f), 0.0f, 0.58f, 0.64f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Tavern.Interact.Sign", "Greenfall Tavern Sign - warm rumor room", EcsInteractableKind::Pickup, IsekaiSandboxScale::GreenfallGrid(-8.60f, 0.0f, -5.36f), 0.0f, 0.42f, 0.50f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Guild.Interact.ReportBoard", "Greenfall Adventurer Guild Report Board - view guild reports", EcsInteractableKind::Pickup, IsekaiSandboxScale::GreenfallGrid(10.62f, 0.0f, -4.44f), 0.0f, 0.58f, 0.62f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Guild.Interact.Reception", "Greenfall Adventurer Guild Reception - speak with receptionist", EcsInteractableKind::Pickup, IsekaiSandboxScale::GreenfallGrid(8.85f, 0.0f, -4.16f), 0.0f, 0.58f, 0.64f, false);

		AddGreenfallWellVoxelAsset(desc, "Isekai.Greenfall.Asset.Well.Central", 0.0f, 2.00f, townKit);
		if (!lakeside) {
			AddGreenfallGateVoxelAsset(desc, "Isekai.Greenfall.Asset.Gate.North", 0.0f, -11.10f, townKit);
			AddGreenfallCargoClusterVoxelAsset(desc, "Isekai.Greenfall.Asset.Cargo.ReliefDepot", 0.0f, -9.55f, townKit, grain);
		}
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Relief.Interact.Depot", "Greenfall Relief Depot - collect one priority relief crate", EcsInteractableKind::Pickup, IsekaiSandboxScale::GreenfallGrid(0.0f, 0.0f, -9.55f), 0.0f, 0.62f, 0.72f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Relief.Interact.Watch", "Greenfall Relief Watch Post - deliver priority crate", EcsInteractableKind::Pickup, IsekaiSandboxScale::GreenfallGrid(-2.00f, 0.0f, -8.90f), 0.0f, 0.60f, 0.68f, false);
		AddIsekaiFenceRunAsset(desc, "Isekai.Greenfall.Asset.Fence.North", IsekaiSandboxScale::GreenfallGrid(0.0f, 0.0f, -14.65f), 46.50f, true, darkWood, true);
		AddIsekaiFenceRunAsset(desc, "Isekai.Greenfall.Asset.Fence.South", IsekaiSandboxScale::GreenfallGrid(0.0f, 0.0f, 14.65f), 46.50f, true, darkWood, true);
		if (!lakeside) {
			AddIsekaiFenceRunAsset(desc, "Isekai.Greenfall.Asset.Fence.West", IsekaiSandboxScale::GreenfallGrid(-11.60f, 0.0f, -1.50f), 12.40f, false, wood, false);
		}
		AddIsekaiFenceRunAsset(desc, "Isekai.Greenfall.Asset.Fence.East", IsekaiSandboxScale::GreenfallGrid(11.60f, 0.0f, 1.50f), 12.40f, false, wood, false);
		AddGreenfallCargoClusterVoxelAsset(desc, "Isekai.Greenfall.Asset.Cargo.TavernOutside", -11.18f, -2.38f, townKit, townKit.leather);
		if (!lakeside) {
			AddGreenfallGranaryVoxelAsset(desc, "Isekai.Greenfall.Asset.Granary.WestField", -9.30f, 6.85f, townKit, field);
			AddIsekaiTreeAsset(desc, "Isekai.Greenfall.Asset.Orchard.TreeA", IsekaiSandboxScale::GreenfallGrid(-10.80f, 0.0f, 8.90f), wood, greenLeaf, { 0.12f, 0.42f, 0.18f, 1.0f }, 1);
			AddIsekaiTreeAsset(desc, "Isekai.Greenfall.Asset.Orchard.TreeB", IsekaiSandboxScale::GreenfallGrid(-7.95f, 0.0f, 9.55f), wood, greenLeaf, { 0.12f, 0.42f, 0.18f, 1.0f }, 2);
		}

		// R21 Greenfall southwest riverbank. The pond, bank, dock and loan-rod
		// rack are metre-authored static scenery. Only the rod loan point enters
		// ECS as an interaction proxy, keeping the simulation and attention budget
		// focused on the player-facing fishing decision.
		if (!lakeside) {
			const DirectX::XMFLOAT3 fishingDock = IsekaiSandboxScale::GreenfallGrid(-10.95f, 0.0f, 11.72f);
			const DirectX::XMFLOAT4 wetStone = { 0.32f, 0.39f, 0.38f, 1.0f };
			const DirectX::XMFLOAT4 dockWood = { 0.42f, 0.27f, 0.14f, 1.0f };
			AddIsekaiStaticVisual(desc, "Isekai.Greenfall.River.Bank.East", PrimitiveMeshKind::Cube,
				IsekaiSandboxScale::GreenfallGrid(-10.47f, 0.17f, 12.48f), { 0.46f, 0.34f, 11.35f }, wetStone);
			AddIsekaiStaticVisual(desc, "Isekai.Greenfall.River.Bank.North", PrimitiveMeshKind::Cube,
				IsekaiSandboxScale::GreenfallGrid(-12.48f, 0.17f, 10.47f), { 11.35f, 0.34f, 0.46f }, wetStone);
			AddIsekaiColliderProxy(desc, "Isekai.Greenfall.River.Bank.East.Collision",
				IsekaiSandboxScale::GreenfallGrid(-10.47f, 0.17f, 12.48f), { 0.46f, 0.34f, 11.35f }, PhysicsColliderRole::Wall);
			AddIsekaiColliderProxy(desc, "Isekai.Greenfall.River.Bank.North.Collision",
				IsekaiSandboxScale::GreenfallGrid(-12.48f, 0.17f, 10.47f), { 11.35f, 0.34f, 0.46f }, PhysicsColliderRole::Wall);
			AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.River.Dock", "Deck", PrimitiveMeshKind::Cube,
				fishingDock, { -0.38f, 0.30f, 0.0f }, { 3.70f, 0.26f, 1.52f }, dockWood);
			for (int plank = 0; plank < 6; ++plank) {
				char plankName[48] = {};
				std::snprintf(plankName, sizeof(plankName), "Plank.%02d", plank);
				AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.River.Dock", plankName, PrimitiveMeshKind::Cube,
					fishingDock, { -1.82f + static_cast<float>(plank) * 0.58f, 0.46f, 0.0f },
					{ 0.50f, 0.10f, 1.42f }, ((plank & 1) == 0) ? dockWood : darkWood);
			}
			for (int side = -1; side <= 1; side += 2) {
				char postName[48] = {};
				std::snprintf(postName, sizeof(postName), "Mooring.%s", side < 0 ? "North" : "South");
				AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.River.Dock", postName, PrimitiveMeshKind::Cylinder,
					fishingDock, { -1.82f, 0.56f, 0.58f * static_cast<float>(side) }, { 0.16f, 1.10f, 0.16f }, darkWood);
			}
		}
		const DirectX::XMFLOAT3 rodRack = IsekaiSandboxScale::GreenfallGrid(-10.05f, 0.0f, 11.48f);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.River.RodRack", "Post.Left", PrimitiveMeshKind::Cube,
			rodRack, { 0.0f, 0.74f, -0.66f }, { 0.18f, 1.48f, 0.18f }, darkWood);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.River.RodRack", "Post.Right", PrimitiveMeshKind::Cube,
			rodRack, { 0.0f, 0.74f, 0.66f }, { 0.18f, 1.48f, 0.18f }, darkWood);
		AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.River.RodRack", "Beam", PrimitiveMeshKind::Cube,
			rodRack, { 0.0f, 1.18f, 0.0f }, { 0.22f, 0.18f, 1.52f }, wood);
		for (int rod = -1; rod <= 1; ++rod) {
			char rodName[48] = {};
			std::snprintf(rodName, sizeof(rodName), "LoanRod.%+d", rod);
			AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.River.RodRack", rodName, PrimitiveMeshKind::Cylinder,
				rodRack, { -0.08f, 1.28f, 0.46f * static_cast<float>(rod) }, { 0.055f, 2.22f, 0.055f },
				{ 0.0f, 0.0f, -0.20f }, { 0.58f, 0.36f, 0.16f, 1.0f });
		}
		if (!lakeside) {
			const DirectX::XMFLOAT3 fishingDock = IsekaiSandboxScale::GreenfallGrid(-10.95f, 0.0f, 11.72f);
			for (int reed = 0; reed < 5; ++reed) {
				char reedName[48] = {};
				std::snprintf(reedName, sizeof(reedName), "Reed.%02d", reed);
				AddIsekaiEnvironmentPart(desc, "Isekai.Greenfall.River.BankPlants", reedName, PrimitiveMeshKind::Cylinder,
					fishingDock, { -2.25f - 0.34f * static_cast<float>(reed), 0.40f + 0.07f * static_cast<float>(reed & 1), 1.45f },
					{ 0.055f, 0.72f + 0.12f * static_cast<float>(reed & 1), 0.055f },
					{ 0.0f, 0.0f, (reed - 2) * 0.08f }, riverReed);
			}
		}
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.River.Interact.LoanRod",
			"Greenfall Southwest Riverbank - borrow the public fishing rod", EcsInteractableKind::Pickup,
			IsekaiEnvironmentOffset(rodRack, { 0.32f, 0.0f, 0.0f }), 0.0f, 0.68f, 0.76f, false, false);

		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Npc.Guard", "Greenfall Human Vanguard - ask about nearby threats", GameplayVoxelActorRole::Guard, IsekaiSandboxScale::GreenfallGrid(-2.00f, 0.0f, 2.95f), -0.35f, true, false, false, EcsVoxelSpecies::Human, EcsVoxelProfession::Vanguard);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Npc.Villager", "Greenfall Halfling Farmer - hear local rumors", GameplayVoxelActorRole::Villager, IsekaiSandboxScale::GreenfallGrid(0.65f, 0.0f, 4.25f), 0.45f, true, false, false, EcsVoxelSpecies::Halfling, EcsVoxelProfession::Farmer);
		// Coordinator-origin contact: placed on the annex lawn, one short readable
		// walk from the arrival point and outside the square's merchant/board cluster.
		// The NPC's paper-colored scholar silhouette is the physical source of the
		// three petitions; the choice is never fired by a startup timer.
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Npc.RitualClerk", "Greenfall Human Ritual Clerk - holding three urgent petitions", GameplayVoxelActorRole::Villager, IsekaiSandboxScale::GreenfallGrid(5.75f, 0.0f, 4.80f), -2.35f, true, false, false, EcsVoxelSpecies::Human, EcsVoxelProfession::Scholar);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Npc.Adventurer", "Nia Rainpaw - Greenfall Beastfolk Trailguard looking for party work", GameplayVoxelActorRole::Adventurer, IsekaiSandboxScale::GreenfallGrid(-3.35f, 0.0f, -2.70f), 0.90f, true, false, false, EcsVoxelSpecies::Beastfolk, EcsVoxelProfession::Adventurer);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Tavern.Npc.TavernKeeper", "Greenfall Halfling Tavern Keeper - serving and listening", GameplayVoxelActorRole::Villager, IsekaiSandboxScale::GreenfallGrid(-8.60f, 0.0f, -5.58f), 0.0f, true, false, false, EcsVoxelSpecies::Halfling, EcsVoxelProfession::Civilian);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Tavern.Npc.Traveler", "Greenfall Beastfolk Adventurer - retelling road news", GameplayVoxelActorRole::Villager, IsekaiSandboxScale::GreenfallGrid(-10.92f, 0.0f, -4.44f), 1.20f, true, false, false, EcsVoxelSpecies::Beastfolk, EcsVoxelProfession::Adventurer);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Tavern.Npc.Merchant", "Greenfall Human Merchant - waiting for safer routes", GameplayVoxelActorRole::Merchant, IsekaiSandboxScale::GreenfallGrid(-9.52f, 0.0f, -3.44f), -1.65f, true, false, false, EcsVoxelSpecies::Human, EcsVoxelProfession::Merchant);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Tavern.Npc.Adventurer", "Greenfall Human Mercenary - talking about jobs", GameplayVoxelActorRole::Adventurer, IsekaiSandboxScale::GreenfallGrid(-6.42f, 0.0f, -4.34f), -1.15f, true, false, false, EcsVoxelSpecies::Human, EcsVoxelProfession::Mercenary);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Guild.Npc.Receptionist", "Greenfall Human Scholar - organizing reports", GameplayVoxelActorRole::Villager, IsekaiSandboxScale::GreenfallGrid(8.85f, 0.0f, -4.38f), 3.14159265f, true, false, false, EcsVoxelSpecies::Human, EcsVoxelProfession::Scholar);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Guild.Npc.Adventurer.ReportReader", "Greenfall Halfling Ranger - reviewing the report board", GameplayVoxelActorRole::Adventurer, IsekaiSandboxScale::GreenfallGrid(10.00f, 0.0f, -4.10f), -2.55f, true, false, false, EcsVoxelSpecies::Halfling, EcsVoxelProfession::Ranger);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Guild.Npc.Adventurer.MapReader", "Greenfall Beastfolk Arcanist - checking the route map", GameplayVoxelActorRole::Adventurer, IsekaiSandboxScale::GreenfallGrid(7.10f, 0.0f, -4.06f), 2.45f, true, false, false, EcsVoxelSpecies::Beastfolk, EcsVoxelProfession::Arcanist);

		AddGreenfallMarketStallVoxelAsset(desc, "Isekai.Greenfall.Asset.Market.MainTradeStall", 1.25f, -1.10f, townKit, cloth, herb);
		AddIsekaiVoxelActor(desc, "Isekai.Greenfall.Npc.Merchant", "Greenfall Beastfolk Merchant - trade grain and herbs", GameplayVoxelActorRole::Merchant, IsekaiSandboxScale::GreenfallGrid(1.25f, 0.0f, -1.85f), 3.14159265f, true, false, false, EcsVoxelSpecies::Beastfolk, EcsVoxelProfession::Merchant);

		AddGreenfallMarketStallVoxelAsset(desc, "Isekai.Greenfall.Asset.Market.HerbSideStall", -1.45f, -0.95f, townKit, { 0.62f, 0.72f, 0.46f, 1.0f }, herb);
		if (!lakeside) {
			AddGreenfallMarketStallVoxelAsset(desc, "Isekai.Greenfall.Asset.Market.GrainSideStall", 2.85f, 1.25f, townKit, { 0.88f, 0.76f, 0.36f, 1.0f }, grain);
			// Relief allocation is a separate logistics desk on the market's east edge.
			// Keeping it more than 8 m from the herb merchant prevents an unrelated
			// emergency feature from stealing the mandatory first-quest interaction.
			AddGreenfallCargoClusterVoxelAsset(desc, "Isekai.Greenfall.Asset.Cargo.ReliefMarketDesk", 4.25f, 1.25f, townKit, grain);
		}
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Relief.Interact.Market", "Greenfall Relief Market - deliver priority crate", EcsInteractableKind::Pickup, IsekaiSandboxScale::GreenfallGrid(4.25f, 0.0f, 1.25f), 0.0f, 0.62f, 0.68f, false);
		if (!lakeside) {
			AddIsekaiStaticVisual(desc, "Isekai.Greenfall.Walkway.DarkTile", PrimitiveMeshKind::Cube, IsekaiSandboxScale::GreenfallGrid(0.0f, 0.10f, 0.0f), { 4.40f, 0.06f, 1.00f }, laneDark);
		}

		AddGreenfallNoticeBoardVoxelAsset(desc, "Isekai.Greenfall.Asset.NoticeBoard.TownSquare", 3.525f, -0.65f, townKit, { 0.25f, 0.82f, 0.42f, 1.0f }, { 0.42f, 0.84f, 0.90f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Interact.NoticeBoard", "Greenfall Notice Board - read available work", EcsInteractableKind::Pickup, IsekaiSandboxScale::GreenfallGrid(3.525f, 0.0f, -0.65f), 0.0f, 0.58f, 0.52f);

		AddGreenfallCargoClusterVoxelAsset(desc, "Isekai.Greenfall.Asset.Cargo.FreshHerbSupply", 0.48f, -2.48f, townKit, herb);
		AddIsekaiVisualPrimitive(desc, "Isekai.Greenfall.TownState.Gate.ThreatRune", PrimitiveMeshKind::Octahedron, IsekaiSandboxScale::GreenfallGrid(0.0f, 2.26f, -10.50f), { 0.48f, 0.62f, 0.18f }, { 0.86f, 0.28f, 0.20f, 1.0f });
		AddIsekaiVisualPrimitive(desc, "Isekai.Greenfall.TownState.Gate.SafeRune", PrimitiveMeshKind::Octahedron, IsekaiSandboxScale::GreenfallGrid(0.0f, 2.26f, -10.50f), { 0.48f, 0.62f, 0.18f }, { 0.34f, 0.86f, 0.58f, 1.0f });

		AddIsekaiHerbPatchAsset(desc, "Isekai.Greenfall.Asset.Resource.HerbPatch", IsekaiSandboxScale::GreenfallGrid(-9.55f, 0.0f, 9.55f), herb, { 0.72f, 0.86f, 0.38f, 1.0f });
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Interact.Herbs", "Greenfall Herb Patch - gather wild herbs", EcsInteractableKind::Pickup, IsekaiSandboxScale::GreenfallGrid(-9.55f, 0.0f, 9.55f), 0.0f, 0.54f, 0.45f, true);

		AddGreenfallCargoClusterVoxelAsset(desc, "Isekai.Greenfall.Asset.Cargo.GrainSupplies", -8.65f, 8.60f, townKit, grain);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Relief.Interact.Granary", "Greenfall Relief Granary - deliver priority crate", EcsInteractableKind::Pickup, IsekaiSandboxScale::GreenfallGrid(-9.30f, 0.0f, 6.85f), 0.0f, 0.62f, 0.68f, false);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Interact.GrainSupplies", "Greenfall Grain Supplies - collect field ration and recover", EcsInteractableKind::Pickup, IsekaiSandboxScale::GreenfallGrid(-8.65f, 0.0f, 8.60f), 0.0f, 0.54f, 0.45f, false);
		AddGreenfallRestPointVoxelAsset(desc, "Isekai.Greenfall.Asset.RestPoint.SquareBench", -1.85f, 2.10f, townKit);
		AddIsekaiStaticInteractable(desc, "Isekai.Greenfall.Interact.RestPoint", "Greenfall Rest Point - recover health and stamina", EcsInteractableKind::Pickup, IsekaiSandboxScale::GreenfallGrid(-1.85f, 0.0f, 2.10f), 0.0f, 0.56f, 0.55f, false);
		if (!lakeside) {
			AddIsekaiCropRowAsset(desc, "Isekai.Greenfall.Asset.Field.RowA", IsekaiSandboxScale::GreenfallGrid(-10.85f, 0.0f, 6.35f), laneDark, herb, grain);
			AddIsekaiCropRowAsset(desc, "Isekai.Greenfall.Asset.Field.RowB", IsekaiSandboxScale::GreenfallGrid(-10.10f, 0.0f, 7.15f), laneDark, herb, grain);
			AddIsekaiCropRowAsset(desc, "Isekai.Greenfall.Asset.Field.RowC", IsekaiSandboxScale::GreenfallGrid(-9.35f, 0.0f, 7.95f), laneDark, herb, grain);
			AddIsekaiCropRowAsset(desc, "Isekai.Greenfall.Asset.Field.RowD", IsekaiSandboxScale::GreenfallGrid(-8.60f, 0.0f, 8.75f), laneDark, herb, grain);
		}
		else {
			AddGreenfallLakesideSetPieces(desc, sandbox, townKit);
		}
	}

	bool IsekaiDimensionsFollowMeterContract(const DirectX::XMFLOAT3& dimensions) {
		return std::isfinite(dimensions.x) && std::isfinite(dimensions.y) && std::isfinite(dimensions.z) &&
			dimensions.x > 0.0f && dimensions.y > 0.0f && dimensions.z > 0.0f &&
			dimensions.x <= IsekaiWorldUnits::RecommendedStaticMaxDimensionMeters &&
			dimensions.y <= IsekaiWorldUnits::RecommendedStaticMaxDimensionMeters &&
			dimensions.z <= IsekaiWorldUnits::RecommendedStaticMaxDimensionMeters;
	}

	void AuditIsekaiWorldUnitContract(const GameplayTestLevelDesc& desc) {
		size_t invalidDimensions = 0;
		for (const GameplayStaticVisualDesc& visual : desc.staticVisuals) {
			invalidDimensions += IsekaiDimensionsFollowMeterContract(visual.scale) ? 0u : 1u;
		}
		for (const GameplayLevelPrimitiveDesc& primitive : desc.primitives) {
			invalidDimensions += IsekaiDimensionsFollowMeterContract(primitive.scale) ? 0u : 1u;
		}
		size_t greenfallVillagers = 0;
		size_t invalidActors = 0;
		size_t gallerySpeciesActors = 0;
		size_t galleryProfessionActors = 0;
		size_t galleryTacticActors = 0;
		size_t galleryAmbientActors = 0;
		uint32_t gallerySpeciesMask = 0u;
		uint32_t galleryProfessionMask = 0u;
		for (const GameplayVoxelActorDesc& actor : desc.voxelActors) {
			const bool finitePosition = std::isfinite(actor.position.x) &&
				std::isfinite(actor.position.y) && std::isfinite(actor.position.z);
			const bool hasSupportedVisualPath = actor.battlefieldUnifiedVisual ||
				actor.role == GameplayVoxelActorRole::Creature;
			invalidActors += finitePosition && hasSupportedVisualPath ? 0u : 1u;
			if (actor.name.rfind("Isekai.Greenfall.Npc.", 0) == 0 &&
				actor.role == GameplayVoxelActorRole::Villager) {
				++greenfallVillagers;
			}
			if (actor.name.rfind("Isekai.ModelGallery.Species.", 0) == 0) {
				++gallerySpeciesActors;
				const uint32_t species = static_cast<uint32_t>(actor.species);
				if (species < 32u) {
					gallerySpeciesMask |= 1u << species;
				}
			}
			if (actor.name.rfind("Isekai.ModelGallery.Profession.", 0) == 0) {
				++galleryProfessionActors;
				const uint32_t profession = static_cast<uint32_t>(actor.profession);
				if (profession < 32u) {
					galleryProfessionMask |= 1u << profession;
				}
			}
			if (actor.name.rfind("Isekai.ModelGallery.Tactic.", 0) == 0) {
				++galleryTacticActors;
			}
			if (actor.name.rfind("Isekai.ModelGallery.Ambient.", 0) == 0 && actor.ambientNpcEnabled) {
				++galleryAmbientActors;
			}
		}
		std::printf(
			"[IsekaiUnits] worldUnitsPerMeter=%.1f yUp=1 anchorGridMeters=%.1f fullPrimitiveDimensions=1 staticVisuals=%zu colliders=%zu actors=%zu greenfallVillagers=%zu invalidDimensions=%zu invalidActors=%zu.\n",
			IsekaiWorldUnits::WorldUnitsPerMeter,
			IsekaiWorldUnits::SceneAnchorGridSpacingMeters,
			desc.staticVisuals.size(),
			desc.primitives.size(),
			desc.voxelActors.size(),
			greenfallVillagers,
			invalidDimensions,
			invalidActors);
		std::printf(
			"[IsekaiIdentity] speciesFirstPass=%zu speciesMask=0x%08X professionFirstPass=%zu professionMask=0x%08X tacticFirstPass=%zu ambientLifeFirstPass=%zu expectedSpecies=9 expectedProfessions=20 expectedTactics=10 expectedAmbientLife=5.\n",
			gallerySpeciesActors,
			gallerySpeciesMask,
			galleryProfessionActors,
			galleryProfessionMask,
			galleryTacticActors,
			galleryAmbientActors);
	}
}

bool CleanBossCombatSceneEnabled() {
	return GetEnvironmentFlag(L"DX12_GAMEPLAY_BOSS_SCENE", false);
}

bool IsekaiSandboxSceneEnabled() {
	return IsekaiSandboxProfileEnabled();
}

GameplayTestLevelDesc BuildCleanBossCombatSceneDesc() {
	GameplayTestLevelDesc desc = BuildDefaultGameplayTestLevelDesc();
	desc.name = "AiNative.CleanBossCombatScene";
	desc.playerStart = { 0.0f, 0.0f, -5.0f };
	desc.npcStart = { 0.0f, 0.0f, 5.0f };
	desc.girlDisplayStart = { 0.0f, 0.0f, 0.0f };
	desc.spawnNpc = false;
	desc.spawnGirlDisplay = false;
	desc.spawnDefaultTrainingActors = false;
	desc.spawnDefaultGeometry = false;
	desc.spawnVerticalSliceGeometry = false;
	desc.spawnLevelFlow = false;
	desc.staticProps.clear();
	desc.doors.clear();
	desc.portals.clear();
	desc.triggers.clear();
	return desc;
}

GameplayTestLevelDesc BuildIsekaiSandboxSceneDesc(IsekaiAuthoredScenePair* separated) {
	const IsekaiSandboxState& sandbox = EnsureIsekaiSandboxStateLoaded();
	GameplayTestLevelDesc desc = BuildDefaultGameplayTestLevelDesc();
	const IsekaiTownDesc* entryTown = FindIsekaiSandboxTownById(sandbox, sandbox.overworld.entryTownId);
	if (!entryTown && !sandbox.towns.empty()) {
		entryTown = &sandbox.towns.front();
	}
	const DirectX::XMFLOAT2 entryAuthoredPosition = entryTown ? entryTown->position : DirectX::XMFLOAT2{ 0.0f, 0.0f };
	const DirectX::XMFLOAT3 entryOverworldPosition = IsekaiSandboxOverworldPosition(sandbox, entryAuthoredPosition, 0.20f);
	desc.name = "IsekaiSandbox.MVP";
	desc.playerStart = { entryOverworldPosition.x, 0.0f, entryOverworldPosition.z - 4.0f };
	desc.npcStart = { 0.0f, 0.0f, 0.0f };
	desc.girlDisplayStart = { 0.0f, 0.0f, 0.0f };
	desc.spawnNpc = false;
	desc.spawnGirlDisplay = false;
	desc.spawnDefaultTrainingActors = false;
	desc.spawnDefaultGeometry = false;
	desc.spawnVerticalSliceGeometry = false;
	desc.spawnLevelFlow = false;
	desc.sandboxMinimalPlayer = true;
	desc.voxelSandboxPlayer = true;
	desc.primitives.clear();
	desc.staticProps.clear();
	desc.doors.clear();
	desc.portals.clear();
	desc.triggers.clear();

	if (separated) *separated = {};
	GameplayTestLevelDesc& overworld = separated ? separated->overworld : desc;
	GameplayTestLevelDesc& greenfall = separated ? separated->greenfall : desc;
	if (separated) {
		overworld.name = "OverworldMap";
		greenfall.name = "GreenfallLocalScene";
	}
	AddIsekaiOverworld(overworld, sandbox);
	AddGreenfallLocalScene(greenfall, sandbox);
	AddWildForestLocalScene(desc, sandbox);
	AddOldRuinsLocalScene(desc, sandbox);
	AddEncounterTestMapScene(desc);
	AddModelInspectionGalleryScene(desc);
	AddBloomNightShowcaseScene(desc);
	AddSnowfallLocalScene(desc, overworld, sandbox);
	AddNorthRoadWatchLocalScene(desc, overworld, sandbox);
	AddRegionalSettlementContent(desc, sandbox);
	AddD18GreenfallVisibleActors(greenfall);
	AddD18ForestVisibleActors(desc);
	for (auto& actor : greenfall.voxelActors) {
		if (actor.name.rfind("Isekai.Greenfall.",0)==0)
			GreenfallTerrain::RaiseArrivalToSurface(actor.position);
	}

	const DirectX::XMFLOAT3 greenfallOverworldEntryPosition = {
		entryOverworldPosition.x,
		0.20f,
		entryOverworldPosition.z - IsekaiSandboxScale::OverworldTileSize * 1.75f
	};
	GameplayLevelPortalDesc enterGreenfall = {};
	enterGreenfall.name = "Isekai.Portal.EnterGreenfall";
	enterGreenfall.label = entryTown && !entryTown->name.empty()
		? "Enter " + entryTown->name
		: "Enter Greenfall";
	enterGreenfall.position = greenfallOverworldEntryPosition;
	// The old arrival point overlapped the central well at grid Z=2.0. The
	// character controller correctly resolved onto the well collider, but the
	// result looked like the player was floating in the node scene. Arrive on the
	// clear southbound main road instead, with enough separation from the well,
	// bench, villager and portal for one full humanoid capsule.
	enterGreenfall.destination = IsekaiSandboxScale::GreenfallGrid(0.0f, 0.0f, 5.25f);
	GreenfallTerrain::RaiseArrivalToSurface(enterGreenfall.destination);
	enterGreenfall.destinationYaw = 3.14159265f;
	enterGreenfall.scaleMultiplier = 1.35f;
	enterGreenfall.interactableRangeMultiplier = 1.85f;
	enterGreenfall.cooldownSeconds = 0.75f;
	overworld.portals.push_back(enterGreenfall);

	GameplayLevelPortalDesc returnOverworld = {};
	returnOverworld.name = "Isekai.Portal.ReturnOverworld";
	returnOverworld.label = "Return to Overworld";
	returnOverworld.position = IsekaiSandboxScale::GreenfallGrid(0.0f, 0.20f, 6.10f);
	returnOverworld.destination = greenfallOverworldEntryPosition;
	returnOverworld.destinationYaw = 0.0f;
	returnOverworld.scaleMultiplier = 0.95f;
	returnOverworld.cooldownSeconds = 0.75f;
	greenfall.portals.push_back(returnOverworld);

	GameplayLevelPortalDesc enterModelGallery = {};
	enterModelGallery.name = "Isekai.Portal.EnterModelGallery";
	enterModelGallery.label = "Enter Model Inspection Gallery";
	enterModelGallery.position = IsekaiSandboxScale::GreenfallGrid(1.35f, 0.20f, 2.50f);
	enterModelGallery.destination = IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.0f, -11.80f);
	enterModelGallery.destinationYaw = 0.0f;
	enterModelGallery.scaleMultiplier = 0.95f;
	enterModelGallery.interactableRangeMultiplier = 1.20f;
	enterModelGallery.cooldownSeconds = 0.75f;
	greenfall.portals.push_back(enterModelGallery);

	GameplayLevelPortalDesc returnFromModelGallery = {};
	returnFromModelGallery.name = "Isekai.Portal.ReturnFromModelGallery";
	returnFromModelGallery.label = "Return to Greenfall from Model Gallery";
	returnFromModelGallery.position = IsekaiSandboxScale::ModelGalleryGrid(0.0f, 0.20f, -7.10f);
	returnFromModelGallery.destination = IsekaiSandboxScale::GreenfallGrid(1.35f, 0.0f, 3.35f);
	GreenfallTerrain::RaiseArrivalToSurface(returnFromModelGallery.destination);
	returnFromModelGallery.destinationYaw = 3.14159265f;
	returnFromModelGallery.scaleMultiplier = 0.95f;
	returnFromModelGallery.interactableRangeMultiplier = 1.10f;
	returnFromModelGallery.cooldownSeconds = 0.75f;
	desc.portals.push_back(returnFromModelGallery);

	GameplayLevelPortalDesc enterBloomNight = {};
	enterBloomNight.name = "Isekai.Portal.EnterBloomNight";
	enterBloomNight.label = "Enter Night Bloom Observatory";
	enterBloomNight.position = IsekaiSandboxScale::GreenfallGrid(-1.60f, 0.20f, 10.80f);
	enterBloomNight.destination = IsekaiSandboxScale::BloomShowcaseMeters(0.0f, 0.0f, 9.90f);
	enterBloomNight.destinationYaw = 3.14159265f;
	enterBloomNight.scaleMultiplier = 0.95f;
	enterBloomNight.interactableRangeMultiplier = 1.25f;
	enterBloomNight.cooldownSeconds = 0.75f;
	greenfall.portals.push_back(enterBloomNight);

	const IsekaiPointOfInterestDesc* wildForestPoi = FindIsekaiSandboxPointOfInterestById(sandbox, "resource_wild_forest");
	const DirectX::XMFLOAT2 wildForestAuthoredPosition = wildForestPoi
		? wildForestPoi->position
		: DirectX::XMFLOAT2{ -10.0f, -5.0f };
	const DirectX::XMFLOAT3 wildForestOverworldPosition = IsekaiSandboxOverworldPosition(sandbox, wildForestAuthoredPosition, 0.24f);
	const DirectX::XMFLOAT3 wildForestOverworldEntryPosition = {
		wildForestOverworldPosition.x,
		0.24f,
		wildForestOverworldPosition.z - IsekaiSandboxScale::OverworldTileSize * 1.45f
	};

	GameplayLevelPortalDesc enterWildForest = {};
	enterWildForest.name = "Isekai.Portal.EnterWildForest";
	enterWildForest.label = "Enter Wild Forest";
	enterWildForest.position = wildForestOverworldEntryPosition;
	enterWildForest.destination = WildForestEntryPosition();
	enterWildForest.destinationYaw = 0.45f;
	enterWildForest.scaleMultiplier = 1.35f;
	enterWildForest.interactableRangeMultiplier = 1.75f;
	enterWildForest.cooldownSeconds = 0.75f;
	overworld.portals.push_back(enterWildForest);

	GameplayLevelPortalDesc returnFromWildForest = {};
	returnFromWildForest.name = "Isekai.Portal.ReturnFromWildForest";
	returnFromWildForest.label = "Return to Overworld from Wild Forest";
	returnFromWildForest.position = WildForestReturnPortalPosition();
	returnFromWildForest.destination = wildForestOverworldEntryPosition;
	returnFromWildForest.destinationYaw = 0.0f;
	returnFromWildForest.scaleMultiplier = 0.95f;
	returnFromWildForest.cooldownSeconds = 0.75f;
	desc.portals.push_back(returnFromWildForest);

	const IsekaiPointOfInterestDesc* oldRuinsPoi = FindIsekaiSandboxPointOfInterestById(sandbox, "dungeon_old_ruins");
	const DirectX::XMFLOAT2 oldRuinsAuthoredPosition = oldRuinsPoi
		? oldRuinsPoi->position
		: DirectX::XMFLOAT2{ 6.0f, 8.0f };
	const DirectX::XMFLOAT3 oldRuinsOverworldPosition = IsekaiSandboxOverworldPosition(sandbox, oldRuinsAuthoredPosition, 0.28f);
	const DirectX::XMFLOAT3 oldRuinsOverworldEntryPosition = {
		oldRuinsOverworldPosition.x,
		0.28f,
		oldRuinsOverworldPosition.z - IsekaiSandboxScale::OverworldTileSize * 1.45f
	};

	GameplayLevelPortalDesc enterOldRuins = {};
	enterOldRuins.name = "Isekai.Portal.EnterOldRuins";
	enterOldRuins.label = "Enter Old Ruins";
	enterOldRuins.position = oldRuinsOverworldEntryPosition;
	enterOldRuins.destination = OldRuinsEntryPosition();
	enterOldRuins.destinationYaw = 0.0f;
	enterOldRuins.scaleMultiplier = 1.35f;
	enterOldRuins.interactableRangeMultiplier = 1.75f;
	enterOldRuins.cooldownSeconds = 0.75f;
	overworld.portals.push_back(enterOldRuins);

	GameplayLevelPortalDesc returnFromOldRuins = {};
	returnFromOldRuins.name = "Isekai.Portal.ReturnFromOldRuins";
	returnFromOldRuins.label = "Return to Overworld from Old Ruins";
	returnFromOldRuins.position = OldRuinsReturnPortalPosition();
	returnFromOldRuins.destination = {
		oldRuinsOverworldEntryPosition.x,
		oldRuinsOverworldEntryPosition.y,
		oldRuinsOverworldEntryPosition.z - 0.50f
	};
	returnFromOldRuins.destinationYaw = 0.0f;
	returnFromOldRuins.scaleMultiplier = 0.95f;
	returnFromOldRuins.cooldownSeconds = 0.75f;
	desc.portals.push_back(returnFromOldRuins);

	AuditIsekaiWorldUnitContract(desc);
	if (separated) {
		AuditIsekaiWorldUnitContract(overworld);
		AuditIsekaiWorldUnitContract(greenfall);
	}
	return desc;
}

GameplayTestLevelDesc BuildRuntimeGameplayLevelDesc(const std::string& runtimeLevelName, bool runtimeLevelHasEnemySpawn) {
	GameplayTestLevelDesc desc = BuildDefaultGameplayTestLevelDesc();
	desc.name = runtimeLevelName;
	desc.spawnDefaultGeometry = false;
	desc.spawnDefaultTrainingActors = false;
	desc.spawnLevelFlow = false;
	desc.spawnGirlDisplay = GetEnvironmentFlag(L"DX12_GAMEPLAY_LEVEL_SHOW_GIRL", false);
	desc.spawnNpc = GetEnvironmentFlag(L"DX12_GAMEPLAY_LEVEL_SPAWN_NPC", !runtimeLevelHasEnemySpawn);
	desc.staticProps.clear();
	desc.doors.clear();
	desc.portals.clear();
	desc.triggers.clear();
	return desc;
}

void ApplyCleanBossCombatTuning(EcsWorld& world, EcsEntity boss) {
	if (!boss.IsValid()) {
		return;
	}
	EcsCombatStatsComponent* combat = world.GetCombatStats(boss);
	if (!combat) {
		return;
	}
	const bool weakShowcase = GetEnvironmentFlag(L"DX12_GAMEPLAY_BOSS_SCENE_WEAK_SHOWCASE", false);
	float multiplier = GetEnvironmentFloat(L"DX12_GAMEPLAY_BOSS_SCENE_BOSS_HEALTH_MULTIPLIER", 2.5f);
	const float minMultiplier = weakShowcase ? 0.10f : 1.0f;
	multiplier = (std::max)(minMultiplier, (std::min)(multiplier, 10.0f));
	combat->maxHealth = (std::max)(12.0f, (std::max)(combat->maxHealth, 180.0f) * multiplier);
	combat->health = combat->maxHealth;
	combat->maxStamina = (std::max)(combat->maxStamina, 100.0f);
	combat->stamina = combat->maxStamina;
	EcsSimpleEnemyAiComponent* ai = world.GetSimpleEnemyAi(boss);
	if (weakShowcase && ai) {
		ai->attackRange = (std::min)(ai->attackRange, GetEnvironmentFloat(L"DX12_GAMEPLAY_BOSS_SCENE_BOSS_ATTACK_RANGE", 3.20f));
		ai->preferredDistance = (std::min)(ai->preferredDistance, GetEnvironmentFloat(L"DX12_GAMEPLAY_BOSS_SCENE_BOSS_PREFERRED_DISTANCE", 2.85f));
		ai->moveSpeed = (std::min)(ai->moveSpeed, GetEnvironmentFloat(L"DX12_GAMEPLAY_BOSS_SCENE_BOSS_MOVE_SPEED", 1.15f));
		ai->attackCooldown = (std::max)(ai->attackCooldown, GetEnvironmentFloat(L"DX12_GAMEPLAY_BOSS_SCENE_BOSS_ATTACK_COOLDOWN", 2.30f));
		ai->backoffSpeed = (std::min)(ai->backoffSpeed, GetEnvironmentFloat(L"DX12_GAMEPLAY_BOSS_SCENE_BOSS_BACKOFF_SPEED", 0.35f));
		ai->strafeSpeed = (std::min)(ai->strafeSpeed, GetEnvironmentFloat(L"DX12_GAMEPLAY_BOSS_SCENE_BOSS_STRAFE_SPEED", 0.16f));
	}
	std::printf("[Scene] Clean Boss tuning: weakShowcase=%d bossHealthMultiplier=%.3f maxHealth=%.1f aiAttackRange=%.2f aiCooldown=%.2f noSave=1.\n",
		weakShowcase ? 1 : 0,
		multiplier,
		combat->maxHealth,
		ai ? ai->attackRange : 0.0f,
		ai ? ai->attackCooldown : 0.0f);
}
