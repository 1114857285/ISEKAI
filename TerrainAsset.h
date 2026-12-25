/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include <DirectXMath.h>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct TerrainLayerDesc {
	std::string name;
	DirectX::XMFLOAT4 baseColor = { 0.25f, 0.45f, 0.22f, 1.0f };
	float roughness = 0.82f;
	float metallic = 0.0f;
	std::string baseColorTexturePath = "builtin:terrain";
	std::string normalTexturePath = "builtin:flat-normal";
	std::string roughnessTexturePath = "builtin:roughness";
	std::string metallicTexturePath = "builtin:metallic";
	std::string aoTexturePath = "builtin:ao";
	std::string heightTexturePath = "builtin:height-flat";
	float textureTiling = 24.0f;
	float textureStrength = 1.0f;
	float normalStrength = 1.0f;
	float roughnessTextureStrength = 0.0f;
	float metallicTextureStrength = 0.0f;
	float aoStrength = 1.0f;
	float heightStrength = 0.0f;
};

struct TerrainSourceData {
	uint32_t width = 0;
	uint32_t height = 0;
	float spacing = 1.0f;
	float heightScale = 1.0f;
	// Asset-local opt-in for a real deep ravine. Ordinary terrain retains -32 m.
	bool deepGorgeHeightProfile = false;
	std::vector<float> heights;
	std::vector<DirectX::XMFLOAT4> layerWeights;
	std::vector<float> foliageDensity;
};

struct TerrainCookSettings {
	uint32_t renderDownsample = 2;
	uint32_t collisionDownsample = 1;
	// Asset-local opt-in: full-resolution render facets use the collision diagonal.
	// Missing/false preserves the legacy render mesh and serialized asset bytes.
	bool renderMatchesCollision = false;
};

struct TerrainCookedMesh {
	struct Vertex {
		DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
		DirectX::XMFLOAT2 texcoord = { 0.0f, 0.0f };
		DirectX::XMFLOAT4 layerWeights = { 1.0f, 0.0f, 0.0f, 0.0f };
	};

	uint32_t width = 0;
	uint32_t height = 0;
	float spacing = 1.0f;
	std::vector<Vertex> vertices;
	std::vector<uint32_t> indices;
};

struct TerrainCollisionHeightfield {
	uint32_t width = 0;
	uint32_t height = 0;
	float spacing = 1.0f;
	DirectX::XMFLOAT3 origin = { 0.0f, 0.0f, 0.0f };
	std::vector<float> heights;
};

struct TerrainQueryHit {
	bool hit = false;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
	float distance = 0.0f;
};

enum class TerrainBrushOperation {
	Raise,
	Lower,
	Smooth,
	Flatten,
	Paint,
	Foliage
};

enum class TerrainBrushFalloff {
	Smooth,
	Hard
};

struct TerrainBrushDesc {
	TerrainBrushOperation operation = TerrainBrushOperation::Raise;
	TerrainBrushFalloff falloff = TerrainBrushFalloff::Smooth;
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	float radius = 3.0f;
	float strength = 1.0f;
	float flattenHeight = 0.0f;
	uint32_t paintLayer = 0;
	bool foliageErase = false;
};

struct TerrainBrushResult {
	bool changed = false;
	uint32_t samplesAffected = 0;
	float minHeight = 0.0f;
	float maxHeight = 0.0f;
};

struct TerrainAsset {
	std::string debugName = "DefaultTerrain";
	TerrainSourceData source = {};
	TerrainCookSettings cookSettings = {};
	TerrainLayerDesc layers[4] = {};
	bool procedural = true;
	bool loadedFromFile = false;
	bool manualLayerWeights = false;
	bool manualFoliageDensity = false;

	bool SampleHeight(float worldX, float worldZ, float& outHeight) const;
	bool SampleNormal(float worldX, float worldZ, DirectX::XMFLOAT3& outNormal) const;
	TerrainQueryHit Raycast(const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& direction, float maxDistance) const;
};

struct TerrainAssetStats {
	bool valid = false;
	bool loadedFromFile = false;
	bool manualLayerWeights = false;
	bool manualFoliageDensity = false;
	uint32_t sourceWidth = 0;
	uint32_t sourceHeight = 0;
	uint32_t cookedWidth = 0;
	uint32_t cookedHeight = 0;
	uint32_t collisionWidth = 0;
	uint32_t collisionHeight = 0;
	uint32_t renderDownsample = 1;
	uint32_t collisionDownsample = 1;
	size_t sourceHeightBytes = 0;
	size_t sourceWeightBytes = 0;
	size_t sourceFoliageBytes = 0;
	size_t foliageSampleCount = 0;
	float averageFoliageDensity = 0.0f;
	size_t cookedVertexBytes = 0;
	size_t cookedIndexBytes = 0;
	size_t collisionHeightBytes = 0;
	DirectX::XMFLOAT4 averageLayerWeights = { 1.0f, 0.0f, 0.0f, 0.0f };
};

TerrainAsset CreateDefaultTerrainAsset();
void RebuildTerrainLayerWeights(TerrainAsset& asset);
TerrainBrushResult ApplyTerrainBrush(TerrainAsset& asset, const TerrainBrushDesc& brush);
bool LoadTerrainAssetText(const wchar_t* path, TerrainAsset& outAsset);
// Same parser as the file loader; the caller owns validation and source identity.
// This entry point performs no file access and never reopens a validated path.
bool LoadTerrainAssetTextBytes(const std::string& bytes, TerrainAsset& outAsset);
bool LoadOrCreateTerrainAsset(const wchar_t* path, TerrainAsset& outAsset);
bool SaveTerrainAssetText(const wchar_t* path, const TerrainAsset& asset);
TerrainCookedMesh BuildTerrainCookedMesh(const TerrainAsset& asset);
TerrainCollisionHeightfield BuildTerrainCollisionHeightfield(const TerrainAsset& asset);
TerrainAssetStats BuildTerrainAssetStats(const TerrainAsset& asset, const TerrainCookedMesh& cookedMesh);
