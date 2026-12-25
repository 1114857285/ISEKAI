/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "TerrainAsset.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

using namespace DirectX;

namespace {
	constexpr uint32_t kDefaultTerrainResolution = 129;
	constexpr float kDefaultTerrainSpacing = 0.75f;
	constexpr size_t kTerrainTextLineBufferBytes = 65536;
	constexpr float kTerrainMinHeight = -32.0f;
	constexpr float kDeepGorgeMinHeight = -128.0f;
	constexpr float kTerrainMaxHeight = 32.0f;

	float Clamp01(float value) {
		return (std::max)(0.0f, (std::min)(value, 1.0f));
	}

	float SmoothStep(float edge0, float edge1, float value) {
		if (std::fabs(edge1 - edge0) <= 0.000001f) {
			return value >= edge1 ? 1.0f : 0.0f;
		}
		const float t = Clamp01((value - edge0) / (edge1 - edge0));
		return t * t * (3.0f - 2.0f * t);
	}

	float TerrainRuleNoise01(float worldX, float worldZ) {
		const float n0 = std::sin(worldX * 0.173f + worldZ * 0.117f) * 0.5f + 0.5f;
		const float n1 = std::sin(worldX * 0.071f - worldZ * 0.193f + 2.17f) * 0.5f + 0.5f;
		const float n2 = std::sin((worldX + worldZ) * 0.041f + 5.23f) * 0.5f + 0.5f;
		return Clamp01(n0 * 0.50f + n1 * 0.32f + n2 * 0.18f);
	}

	float SampleHeightFunction(float x, float z) {
		const float dist = std::sqrt(x * x + z * z);
		float height = 0.35f * std::sin(x * 0.16f) * std::cos(z * 0.12f);
		height += 0.18f * std::sin((x + z) * 0.09f);
		const float centerBlend = Clamp01((dist - 8.0f) / 12.0f);
		height *= centerBlend;
		return height - 0.05f;
	}

	float GetSourceHeight(const TerrainSourceData& source, uint32_t x, uint32_t z) {
		if (source.width == 0 || source.height == 0 || source.heights.empty()) {
			return 0.0f;
		}
		x = (std::min)(x, source.width - 1);
		z = (std::min)(z, source.height - 1);
		return source.heights[static_cast<size_t>(z) * source.width + x];
	}

	bool SourceWorldToGrid(const TerrainSourceData& source, float worldX, float worldZ, float& outGridX, float& outGridZ) {
		if (source.width < 2 || source.height < 2 || source.spacing <= 0.0001f || source.heights.empty()) {
			return false;
		}
		const float halfX = static_cast<float>(source.width - 1) * source.spacing * 0.5f;
		const float halfZ = static_cast<float>(source.height - 1) * source.spacing * 0.5f;
		outGridX = (worldX + halfX) / source.spacing;
		outGridZ = (worldZ + halfZ) / source.spacing;
		return outGridX >= 0.0f && outGridZ >= 0.0f &&
			outGridX <= static_cast<float>(source.width - 1) &&
			outGridZ <= static_cast<float>(source.height - 1);
	}

	float SampleSourceHeightBilinear(const TerrainSourceData& source, float worldX, float worldZ, bool* outInside = nullptr) {
		float gx = 0.0f;
		float gz = 0.0f;
		const bool inside = SourceWorldToGrid(source, worldX, worldZ, gx, gz);
		if (outInside) {
			*outInside = inside;
		}
		if (!inside) {
			return 0.0f;
		}
		const uint32_t x0 = (std::min)(static_cast<uint32_t>(std::floor(gx)), source.width - 1);
		const uint32_t z0 = (std::min)(static_cast<uint32_t>(std::floor(gz)), source.height - 1);
		const uint32_t x1 = (std::min)(x0 + 1, source.width - 1);
		const uint32_t z1 = (std::min)(z0 + 1, source.height - 1);
		const float tx = gx - static_cast<float>(x0);
		const float tz = gz - static_cast<float>(z0);
		const float h00 = GetSourceHeight(source, x0, z0);
		const float h10 = GetSourceHeight(source, x1, z0);
		const float h01 = GetSourceHeight(source, x0, z1);
		const float h11 = GetSourceHeight(source, x1, z1);
		const float hx0 = h00 + (h10 - h00) * tx;
		const float hx1 = h01 + (h11 - h01) * tx;
		return hx0 + (hx1 - hx0) * tz;
	}

	XMFLOAT3 SampleSourceNormalBilinear(const TerrainSourceData& source, float worldX, float worldZ) {
		const float delta = (std::max)(source.spacing, 0.001f);
		const float hL = SampleSourceHeightBilinear(source, worldX - delta, worldZ);
		const float hR = SampleSourceHeightBilinear(source, worldX + delta, worldZ);
		const float hD = SampleSourceHeightBilinear(source, worldX, worldZ - delta);
		const float hU = SampleSourceHeightBilinear(source, worldX, worldZ + delta);
		XMVECTOR n = XMVectorSet(-(hR - hL), 2.0f * delta, -(hU - hD), 0.0f);
		n = XMVector3Normalize(n);
		XMFLOAT3 result = { 0.0f, 1.0f, 0.0f };
		XMStoreFloat3(&result, n);
		return result;
	}

	XMFLOAT3 ComputeNormal(const TerrainSourceData& source, uint32_t x, uint32_t z) {
		const uint32_t xl = x > 0 ? x - 1 : x;
		const uint32_t xr = (std::min)(x + 1, source.width - 1);
		const uint32_t zd = z > 0 ? z - 1 : z;
		const uint32_t zu = (std::min)(z + 1, source.height - 1);
		const float hL = GetSourceHeight(source, xl, z);
		const float hR = GetSourceHeight(source, xr, z);
		const float hD = GetSourceHeight(source, x, zd);
		const float hU = GetSourceHeight(source, x, zu);
		XMVECTOR n = XMVectorSet(
			-(hR - hL),
			2.0f * source.spacing,
			-(hU - hD),
			0.0f);
		n = XMVector3Normalize(n);
		XMFLOAT3 result = { 0.0f, 1.0f, 0.0f };
		XMStoreFloat3(&result, n);
		return result;
	}

	XMFLOAT4 BuildLayerWeights(float height, const XMFLOAT3& normal, float worldX, float worldZ) {
		const float slope = Clamp01(1.0f - normal.y);
		const float noise = TerrainRuleNoise01(worldX, worldZ);
		const float noiseSigned = noise * 2.0f - 1.0f;
		const float noisyHeight = height + noiseSigned * 0.07f;
		const float noisySlope = Clamp01(slope + noiseSigned * 0.035f);

		const float rockCore = SmoothStep(0.15f, 0.46f, noisySlope);
		const float highRock = SmoothStep(1.20f, 2.60f, height) * 0.22f;
		const float rock = Clamp01((rockCore + highRock) * (1.0f - SmoothStep(-0.12f, 0.08f, -noisyHeight) * 0.35f));

		const float lowSoil = SmoothStep(0.18f, -0.12f, noisyHeight) * (1.0f - rock * 0.55f);
		const float exposedSoil = SmoothStep(0.045f, 0.20f, noisySlope) * (1.0f - rock * 0.65f);
		const float heightBandSoil = SmoothStep(-0.25f, 0.10f, noisyHeight) * (1.0f - SmoothStep(0.85f, 1.55f, noisyHeight));
		const float dirt = Clamp01(exposedSoil * 0.72f + heightBandSoil * (0.26f + noise * 0.22f) + lowSoil * 0.58f);

		float grass = 1.0f;
		grass *= (1.0f - rock * 0.92f);
		grass *= (1.0f - lowSoil * 0.48f);
		grass *= (1.0f - exposedSoil * 0.35f);
		grass = Clamp01(grass);

		const float weights[4] = {
			(std::max)(0.02f, grass),
			(std::max)(0.0f, dirt),
			(std::max)(0.0f, rock),
			0.0f
		};
		const float sum = (std::max)(weights[0] + weights[1] + weights[2] + weights[3], 0.0001f);
		return { weights[0] / sum, weights[1] / sum, weights[2] / sum, weights[3] / sum };
	}

	XMFLOAT4 BuildLayerWeightsAtSource(const TerrainSourceData& source, uint32_t x, uint32_t z) {
		const float halfX = static_cast<float>(source.width - 1) * source.spacing * 0.5f;
		const float halfZ = static_cast<float>(source.height - 1) * source.spacing * 0.5f;
		const float worldX = static_cast<float>(x) * source.spacing - halfX;
		const float worldZ = static_cast<float>(z) * source.spacing - halfZ;
		return BuildLayerWeights(GetSourceHeight(source, x, z), ComputeNormal(source, x, z), worldX, worldZ);
	}

	float BuildFoliageDensityAtSource(const TerrainSourceData& source, uint32_t x, uint32_t z) {
		if (source.width == 0 || source.height == 0 || source.heights.empty()) {
			return 0.0f;
		}
		const float halfX = static_cast<float>(source.width - 1) * source.spacing * 0.5f;
		const float halfZ = static_cast<float>(source.height - 1) * source.spacing * 0.5f;
		const float worldX = static_cast<float>(x) * source.spacing - halfX;
		const float worldZ = static_cast<float>(z) * source.spacing - halfZ;
		const float height = GetSourceHeight(source, x, z);
		const XMFLOAT3 normal = ComputeNormal(source, x, z);
		const XMFLOAT4 weights = BuildLayerWeights(height, normal, worldX, worldZ);
		const float flatness = SmoothStep(0.48f, 0.90f, normal.y);
		const float lowHeightMask = 1.0f - SmoothStep(1.20f, 2.80f, height);
		const float noise = TerrainRuleNoise01(worldX * 1.7f + 13.0f, worldZ * 1.7f - 7.0f);
		const float patchNoise = SmoothStep(0.28f, 0.82f, noise);
		return Clamp01(weights.x * flatness * lowHeightMask * (0.35f + patchNoise * 0.75f));
	}

	void RebuildTerrainFoliageDensityInternal(TerrainAsset& asset) {
		TerrainSourceData& source = asset.source;
		if (source.width == 0 || source.height == 0 || source.heights.empty()) {
			source.foliageDensity.clear();
			return;
		}
		source.foliageDensity.resize(source.heights.size());
		for (uint32_t z = 0; z < source.height; ++z) {
			for (uint32_t x = 0; x < source.width; ++x) {
				source.foliageDensity[static_cast<size_t>(z) * source.width + x] = BuildFoliageDensityAtSource(source, x, z);
			}
		}
	}

	TerrainLayerDesc MakeTerrainLayer(
		const char* name,
		const XMFLOAT4& color,
		float roughness,
		float metallic,
		const char* baseColorTexture,
		float tiling,
		float textureStrength) {
		TerrainLayerDesc layer = {};
		layer.name = name ? name : "Layer";
		layer.baseColor = color;
		layer.baseColor.w = 1.0f;
		layer.roughness = Clamp01(roughness);
		layer.metallic = Clamp01(metallic);
		layer.baseColorTexturePath = baseColorTexture ? baseColorTexture : "builtin:terrain";
		layer.normalTexturePath = "builtin:flat-normal";
		layer.roughnessTexturePath = "builtin:roughness";
		layer.metallicTexturePath = "builtin:metallic";
		layer.aoTexturePath = "builtin:ao";
		layer.heightTexturePath = "builtin:height-flat";
		layer.textureTiling = (std::max)(0.01f, tiling);
		layer.textureStrength = Clamp01(textureStrength);
		layer.normalStrength = 1.0f;
		layer.roughnessTextureStrength = 0.0f;
		layer.metallicTextureStrength = 0.0f;
		layer.aoStrength = 1.0f;
		layer.heightStrength = 0.0f;
		return layer;
	}

	void ApplyTerrainLayerTextureSet(
		TerrainLayerDesc& layer,
		const char* baseColor,
		const char* normal,
		const char* roughness,
		const char* ao,
		float roughnessTextureStrength = 1.0f,
		const char* height = "builtin:height-flat",
		float heightStrength = 0.0f) {
		layer.baseColorTexturePath = baseColor ? baseColor : "builtin:terrain";
		layer.normalTexturePath = normal ? normal : "builtin:flat-normal";
		layer.roughnessTexturePath = roughness ? roughness : "builtin:roughness";
		layer.aoTexturePath = ao ? ao : "builtin:ao";
		layer.metallicTexturePath = "builtin:metallic";
		layer.heightTexturePath = height ? height : "builtin:height-flat";
		layer.textureStrength = 1.0f;
		layer.normalStrength = 1.0f;
		layer.roughnessTextureStrength = Clamp01(roughnessTextureStrength);
		layer.metallicTextureStrength = 0.0f;
		layer.aoStrength = 1.0f;
		layer.heightStrength = (std::max)(0.0f, (std::min)(heightStrength, 0.15f));
	}

	XMFLOAT4 NormalizeLayerWeights(const XMFLOAT4& value, uint32_t fallbackLayer = 0) {
		float weights[4] = {
			(std::max)(0.0f, value.x),
			(std::max)(0.0f, value.y),
			(std::max)(0.0f, value.z),
			(std::max)(0.0f, value.w)
		};
		float sum = weights[0] + weights[1] + weights[2] + weights[3];
		if (sum <= 0.0001f || !std::isfinite(sum)) {
			XMFLOAT4 result = { 0.0f, 0.0f, 0.0f, 0.0f };
			const uint32_t layer = (std::min)(fallbackLayer, 3u);
			if (layer == 0u) { result.x = 1.0f; }
			else if (layer == 1u) { result.y = 1.0f; }
			else if (layer == 2u) { result.z = 1.0f; }
			else { result.w = 1.0f; }
			return result;
		}
		const float invSum = 1.0f / sum;
		return {
			weights[0] * invSum,
			weights[1] * invSum,
			weights[2] * invSum,
			weights[3] * invSum
		};
	}

	void RebuildTerrainLayerWeightsInternal(TerrainAsset& asset) {
		TerrainSourceData& source = asset.source;
		if (source.width == 0 || source.height == 0 || source.heights.empty()) {
			source.layerWeights.clear();
			return;
		}
		source.layerWeights.resize(source.heights.size());
		for (uint32_t z = 0; z < source.height; ++z) {
			for (uint32_t x = 0; x < source.width; ++x) {
				source.layerWeights[static_cast<size_t>(z) * source.width + x] = BuildLayerWeightsAtSource(source, x, z);
			}
		}
	}

	void EnsureFoliageDensitySize(TerrainSourceData& source) {
		const size_t expected = static_cast<size_t>(source.width) * source.height;
		if (expected == 0 || source.heights.empty()) {
			source.foliageDensity.clear();
			return;
		}
		if (source.foliageDensity.size() != expected) {
			source.foliageDensity.assign(expected, 0.0f);
		}
	}

	void FillProceduralSource(TerrainAsset& asset, uint32_t resolution, float spacing) {
		resolution = (std::max)(uint32_t(3), resolution);
		if ((resolution & 1u) == 0u) {
			++resolution;
		}
		TerrainSourceData& source = asset.source;
		source.width = resolution;
		source.height = resolution;
		source.spacing = spacing > 0.001f ? spacing : kDefaultTerrainSpacing;
		source.heightScale = 1.0f;
		source.heights.resize(static_cast<size_t>(source.width) * source.height);
		source.layerWeights.resize(source.heights.size());
		const float halfX = static_cast<float>(source.width - 1) * source.spacing * 0.5f;
		const float halfZ = static_cast<float>(source.height - 1) * source.spacing * 0.5f;
		for (uint32_t z = 0; z < source.height; ++z) {
			for (uint32_t x = 0; x < source.width; ++x) {
				const float worldX = static_cast<float>(x) * source.spacing - halfX;
				const float worldZ = static_cast<float>(z) * source.spacing - halfZ;
				source.heights[static_cast<size_t>(z) * source.width + x] = SampleHeightFunction(worldX, worldZ);
			}
		}
		RebuildTerrainLayerWeightsInternal(asset);
		RebuildTerrainFoliageDensityInternal(asset);
		asset.manualLayerWeights = false;
		asset.manualFoliageDensity = false;
	}

	std::string Trim(const std::string& value) {
		size_t begin = 0;
		while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) {
			++begin;
		}
		size_t end = value.size();
		while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) {
			--end;
		}
		return value.substr(begin, end - begin);
	}

	bool ParseFloat(const std::string& value, float& out) {
		char* end = nullptr;
		const float parsed = std::strtof(value.c_str(), &end);
		if (end == value.c_str() || !std::isfinite(parsed)) {
			return false;
		}
		out = parsed;
		return true;
	}

	bool ParseUInt(const std::string& value, uint32_t& out) {
		char* end = nullptr;
		const unsigned long parsed = std::strtoul(value.c_str(), &end, 10);
		if (end == value.c_str()) {
			return false;
		}
		out = static_cast<uint32_t>(parsed);
		return true;
	}

	bool IsSupportedRenderCollisionProfile(const TerrainCookSettings& settings) {
		return !settings.renderMatchesCollision
			|| (settings.renderDownsample == 1 && settings.collisionDownsample == 1);
	}

	bool IsValidMatchedProfileLayerWeights(const XMFLOAT4& value) {
		for (const float weight : { value.x, value.y, value.z, value.w }) {
			if (!std::isfinite(weight) || weight < 0.0f || weight > 1.0f) {
				return false;
			}
		}
		const double sum = static_cast<double>(value.x) + value.y + value.z + value.w;
		return std::fabs(sum - 1.0) <= 0.00005;
	}

	std::vector<std::string> SplitCsv(const std::string& value) {
		std::vector<std::string> result;
		std::stringstream stream(value);
		std::string item;
		while (std::getline(stream, item, ',')) {
			result.push_back(Trim(item));
		}
		return result;
	}

	std::vector<float> ParseFloatList(const std::string& value) {
		std::vector<float> result;
		std::string normalized = value;
		for (char& ch : normalized) {
			if (ch == ',') {
				ch = ' ';
			}
		}
		std::stringstream stream(normalized);
		std::string token;
		while (stream >> token) {
			float parsed = 0.0f;
			if (ParseFloat(token, parsed)) {
				result.push_back(parsed);
			}
		}
		return result;
	}

	bool ParseHeightRowIndex(const std::string& key, uint32_t& outIndex) {
		static constexpr const char* kPrefix = "heightRow";
		const size_t prefixLength = std::strlen(kPrefix);
		if (key.size() <= prefixLength || key.compare(0, prefixLength, kPrefix) != 0) {
			return false;
		}
		return ParseUInt(key.substr(prefixLength), outIndex);
	}

	bool ParseWeightRowIndex(const std::string& key, uint32_t& outIndex) {
		static constexpr const char* kPrefix = "weightRow";
		const size_t prefixLength = std::strlen(kPrefix);
		if (key.size() <= prefixLength || key.compare(0, prefixLength, kPrefix) != 0) {
			return false;
		}
		return ParseUInt(key.substr(prefixLength), outIndex);
	}

	bool ParseFoliageRowIndex(const std::string& key, uint32_t& outIndex) {
		static constexpr const char* kPrefix = "foliageRow";
		const size_t prefixLength = std::strlen(kPrefix);
		if (key.size() <= prefixLength || key.compare(0, prefixLength, kPrefix) != 0) {
			return false;
		}
		return ParseUInt(key.substr(prefixLength), outIndex);
	}

	bool ParseLayerPropertyIndex(const std::string& key, const char* prefix, uint32_t& outIndex) {
		const size_t prefixLength = std::strlen(prefix);
		if (key.size() <= prefixLength || key.compare(0, prefixLength, prefix) != 0) {
			return false;
		}
		return ParseUInt(key.substr(prefixLength), outIndex) && outIndex < 4u;
	}

	bool ApplyExplicitHeightRows(TerrainAsset& asset, uint32_t resolution, float spacing, const std::vector<std::vector<float>>& rows) {
		if (resolution < 3 || rows.size() < resolution) {
			return false;
		}
		for (uint32_t z = 0; z < resolution; ++z) {
			if (rows[z].size() < resolution) {
				return false;
			}
		}
		if ((resolution & 1u) == 0u) {
			++resolution;
			return false;
		}
		TerrainSourceData& source = asset.source;
		source.width = resolution;
		source.height = resolution;
		source.spacing = spacing > 0.001f ? spacing : kDefaultTerrainSpacing;
		source.heightScale = 1.0f;
		source.heights.assign(static_cast<size_t>(source.width) * source.height, 0.0f);
		for (uint32_t z = 0; z < source.height; ++z) {
			for (uint32_t x = 0; x < source.width; ++x) {
				source.heights[static_cast<size_t>(z) * source.width + x] =
					(std::max)(source.deepGorgeHeightProfile ? kDeepGorgeMinHeight : kTerrainMinHeight, (std::min)(rows[z][x], kTerrainMaxHeight));
			}
		}
		RebuildTerrainLayerWeightsInternal(asset);
		RebuildTerrainFoliageDensityInternal(asset);
		asset.manualLayerWeights = false;
		asset.manualFoliageDensity = false;
		asset.procedural = false;
		return true;
	}

	bool ApplyExplicitLayerWeightRows(TerrainAsset& asset, uint32_t resolution, const std::vector<std::vector<float>>& rows) {
		if (resolution < 3 || rows.size() < resolution) {
			return false;
		}
		if (asset.cookSettings.renderMatchesCollision && rows.size() != resolution) {
			return false;
		}
		for (uint32_t z = 0; z < resolution; ++z) {
			if (rows[z].size() < static_cast<size_t>(resolution) * 4u) {
				return false;
			}
			if (asset.cookSettings.renderMatchesCollision) {
				if (rows[z].size() != static_cast<size_t>(resolution) * 4u) {
					return false;
				}
				for (uint32_t x = 0; x < resolution; ++x) {
					const size_t base = static_cast<size_t>(x) * 4u;
					if (!IsValidMatchedProfileLayerWeights({ rows[z][base], rows[z][base + 1], rows[z][base + 2], rows[z][base + 3] })) {
						return false;
					}
				}
			}
		}
		TerrainSourceData& source = asset.source;
		if (source.width != resolution || source.height != resolution || source.heights.size() < static_cast<size_t>(resolution) * resolution) {
			return false;
		}
		const XMFLOAT4 defaultWeights = { 1.0f, 0.0f, 0.0f, 0.0f };
		source.layerWeights.assign(static_cast<size_t>(source.width) * source.height, defaultWeights);
		for (uint32_t z = 0; z < source.height; ++z) {
			for (uint32_t x = 0; x < source.width; ++x) {
				const size_t rowBase = static_cast<size_t>(x) * 4u;
				const XMFLOAT4 weights = {
					rows[z][rowBase + 0],
					rows[z][rowBase + 1],
					rows[z][rowBase + 2],
					rows[z][rowBase + 3]
				};
				// The explicitly matched height-only profile preserves validated
				// hand-authored Float32 rows; repeated load/save normalization would
				// otherwise change unrelated material data on a terrain revision.
				source.layerWeights[static_cast<size_t>(z) * source.width + x] = asset.cookSettings.renderMatchesCollision
					? weights : NormalizeLayerWeights(weights);
			}
		}
		asset.manualLayerWeights = true;
		asset.procedural = false;
		return true;
	}

	bool ApplyExplicitFoliageRows(TerrainAsset& asset, uint32_t resolution, const std::vector<std::vector<float>>& rows) {
		if (resolution < 3 || rows.size() < resolution) {
			return false;
		}
		for (uint32_t z = 0; z < resolution; ++z) {
			if (rows[z].size() < resolution) {
				return false;
			}
		}
		TerrainSourceData& source = asset.source;
		if (source.width != resolution || source.height != resolution || source.heights.size() < static_cast<size_t>(resolution) * resolution) {
			return false;
		}
		source.foliageDensity.assign(static_cast<size_t>(source.width) * source.height, 0.0f);
		for (uint32_t z = 0; z < source.height; ++z) {
			for (uint32_t x = 0; x < source.width; ++x) {
				source.foliageDensity[static_cast<size_t>(z) * source.width + x] = Clamp01(rows[z][x]);
			}
		}
		asset.manualFoliageDensity = true;
		asset.procedural = false;
		return true;
	}
}

bool TerrainAsset::SampleHeight(float worldX, float worldZ, float& outHeight) const {
	bool inside = false;
	outHeight = SampleSourceHeightBilinear(source, worldX, worldZ, &inside);
	return inside;
}

bool TerrainAsset::SampleNormal(float worldX, float worldZ, DirectX::XMFLOAT3& outNormal) const {
	float gx = 0.0f;
	float gz = 0.0f;
	if (!SourceWorldToGrid(source, worldX, worldZ, gx, gz)) {
		outNormal = { 0.0f, 1.0f, 0.0f };
		return false;
	}
	outNormal = SampleSourceNormalBilinear(source, worldX, worldZ);
	return true;
}

TerrainQueryHit TerrainAsset::Raycast(const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& direction, float maxDistance) const {
	TerrainQueryHit hit = {};
	if (maxDistance <= 0.0f || !std::isfinite(maxDistance)) {
		return hit;
	}
	const XMVECTOR dirV = XMVector3Normalize(XMLoadFloat3(&direction));
	XMFLOAT3 dir = {};
	XMStoreFloat3(&dir, dirV);
	const float dirLenSq = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
	if (dirLenSq <= 1e-8f || !std::isfinite(dirLenSq)) {
		return hit;
	}
	const uint32_t steps = (std::min)(uint32_t(256), (std::max)(uint32_t(16), static_cast<uint32_t>(maxDistance / (std::max)(source.spacing, 0.25f)) + 1u));
	float previousT = 0.0f;
	float previousDiff = 0.0f;
	bool previousValid = false;
	for (uint32_t i = 0; i <= steps; ++i) {
		const float t = maxDistance * static_cast<float>(i) / static_cast<float>(steps);
		const XMFLOAT3 p = {
			origin.x + dir.x * t,
			origin.y + dir.y * t,
			origin.z + dir.z * t
		};
		float terrainY = 0.0f;
		if (!SampleHeight(p.x, p.z, terrainY)) {
			previousValid = false;
			continue;
		}
		const float diff = p.y - terrainY;
		if (std::fabs(diff) <= 0.002f || (previousValid && previousDiff > 0.0f && diff <= 0.0f)) {
			float lo = previousValid ? previousT : t;
			float hi = t;
			for (int refine = 0; refine < 8; ++refine) {
				const float mid = (lo + hi) * 0.5f;
				const XMFLOAT3 mp = {
					origin.x + dir.x * mid,
					origin.y + dir.y * mid,
					origin.z + dir.z * mid
				};
				float mh = 0.0f;
				if (!SampleHeight(mp.x, mp.z, mh)) {
					lo = mid;
					continue;
				}
				if (mp.y > mh) {
					lo = mid;
				}
				else {
					hi = mid;
				}
			}
			const float finalT = (lo + hi) * 0.5f;
			hit.hit = true;
			hit.distance = finalT;
			hit.position = {
				origin.x + dir.x * finalT,
				origin.y + dir.y * finalT,
				origin.z + dir.z * finalT
			};
			SampleHeight(hit.position.x, hit.position.z, hit.position.y);
			SampleNormal(hit.position.x, hit.position.z, hit.normal);
			return hit;
		}
		previousT = t;
		previousDiff = diff;
		previousValid = true;
	}
	return hit;
}

TerrainAsset CreateDefaultTerrainAsset() {
	TerrainAsset asset = {};
	asset.debugName = "DefaultTerrain";
	asset.procedural = true;
	asset.loadedFromFile = false;
	asset.cookSettings.renderDownsample = 1;
	asset.cookSettings.collisionDownsample = 1;
	asset.layers[0] = MakeTerrainLayer("Grass", { 1.0f, 1.0f, 1.0f, 1.0f }, 0.86f, 0.0f, "builtin:grass", 42.0f, 1.0f);
	ApplyTerrainLayerTextureSet(
		asset.layers[0],
		"Res/Terrain/Textures/grass_1K-PNG/Ground037_1K-PNG_Color.png",
		"Res/Terrain/Textures/grass_1K-PNG/Ground037_1K-PNG_NormalDX.png",
		"Res/Terrain/Textures/grass_1K-PNG/Ground037_1K-PNG_Roughness.png",
		"Res/Terrain/Textures/grass_1K-PNG/Ground037_1K-PNG_AmbientOcclusion.png",
		1.0f,
		"Res/Terrain/Textures/grass_1K-PNG/Ground037_1K-PNG_Displacement.png",
		0.026f);
	asset.layers[1] = MakeTerrainLayer("Dirt", { 1.0f, 1.0f, 1.0f, 1.0f }, 0.82f, 0.0f, "builtin:dirt", 34.0f, 1.0f);
#ifndef ISEKAI_GY31_ARENA
	ApplyTerrainLayerTextureSet(
		asset.layers[1],
		"Res/Terrain/Textures/ForestRootsGround01_ALBEDO_1K.png",
		"Res/Terrain/Textures/ForestRootsGround01_NORMAL_DX_1K.png",
		"Res/Terrain/Textures/ForestRootsGround01_ROUGH_1K.png",
		"Res/Terrain/Textures/ForestRootsGround01_AO_1K.png",
		1.0f,
		"builtin:height-dirt",
		0.030f);
#endif
	asset.layers[2] = MakeTerrainLayer("Rock", { 1.0f, 1.0f, 1.0f, 1.0f }, 0.78f, 0.0f, "builtin:rock", 20.0f, 1.0f);
	ApplyTerrainLayerTextureSet(
		asset.layers[2],
		"Res/Terrain/Textures/Rock063_2K-PNG/Rock063_2K-PNG_Color.png",
		"Res/Terrain/Textures/Rock063_2K-PNG/Rock063_2K-PNG_NormalDX.png",
		"Res/Terrain/Textures/Rock063_2K-PNG/Rock063_2K-PNG_Roughness.png",
		"Res/Terrain/Textures/Rock063_2K-PNG/Rock063_2K-PNG_AmbientOcclusion.png",
		1.0f,
		"Res/Terrain/Textures/Rock063_2K-PNG/Rock063_2K-PNG_Displacement.png",
		0.052f);
	asset.layers[3] = MakeTerrainLayer("Rock Road", { 0.92f, 0.94f, 0.96f, 1.0f }, 0.72f, 0.0f, "builtin:rockroad", 12.0f, 1.0f);
	ApplyTerrainLayerTextureSet(
		asset.layers[3],
		"Res/Terrain/Textures/PavingStones054_1K-PNG/PavingStones054_1K-PNG_Color.png",
		"Res/Terrain/Textures/PavingStones054_1K-PNG/PavingStones054_1K-PNG_NormalDX.png",
		"Res/Terrain/Textures/PavingStones054_1K-PNG/PavingStones054_1K-PNG_Roughness.png",
		"Res/Terrain/Textures/PavingStones054_1K-PNG/PavingStones054_1K-PNG_AmbientOcclusion.png",
		1.0f,
		"Res/Terrain/Textures/PavingStones054_1K-PNG/PavingStones054_1K-PNG_Displacement.png",
		0.0f);
	FillProceduralSource(asset, kDefaultTerrainResolution, kDefaultTerrainSpacing);
	return asset;
}

void RebuildTerrainLayerWeights(TerrainAsset& asset) {
	RebuildTerrainLayerWeightsInternal(asset);
	asset.manualLayerWeights = false;
}

TerrainBrushResult ApplyTerrainBrush(TerrainAsset& asset, const TerrainBrushDesc& brush) {
	TerrainBrushResult result = {};
	TerrainSourceData& source = asset.source;
	if (source.width < 2 || source.height < 2 || source.spacing <= 0.0001f || source.heights.empty()) {
		return result;
	}
	const float radius = (std::max)(source.spacing, brush.radius);
	const float radiusSq = radius * radius;
	const float halfX = static_cast<float>(source.width - 1) * source.spacing * 0.5f;
	const float halfZ = static_cast<float>(source.height - 1) * source.spacing * 0.5f;
	const float centerGridX = (brush.center.x + halfX) / source.spacing;
	const float centerGridZ = (brush.center.z + halfZ) / source.spacing;
	const float radiusGrid = radius / source.spacing;
	const int minX = (std::max)(0, static_cast<int>(std::floor(centerGridX - radiusGrid)) - 1);
	const int maxX = (std::min)(static_cast<int>(source.width) - 1, static_cast<int>(std::ceil(centerGridX + radiusGrid)) + 1);
	const int minZ = (std::max)(0, static_cast<int>(std::floor(centerGridZ - radiusGrid)) - 1);
	const int maxZ = (std::min)(static_cast<int>(source.height) - 1, static_cast<int>(std::ceil(centerGridZ + radiusGrid)) + 1);
	if (minX > maxX || minZ > maxZ) {
		return result;
	}

	if (source.layerWeights.size() != source.heights.size()) {
		RebuildTerrainLayerWeightsInternal(asset);
		asset.manualLayerWeights = false;
	}
	EnsureFoliageDensitySize(source);
	const std::vector<float> originalHeights = source.heights;
	result.minHeight = kTerrainMaxHeight;
	result.maxHeight = source.deepGorgeHeightProfile ? kDeepGorgeMinHeight : kTerrainMinHeight;
	for (int z = minZ; z <= maxZ; ++z) {
		for (int x = minX; x <= maxX; ++x) {
			const float worldX = static_cast<float>(x) * source.spacing - halfX;
			const float worldZ = static_cast<float>(z) * source.spacing - halfZ;
			const float dx = worldX - brush.center.x;
			const float dz = worldZ - brush.center.z;
			const float distSq = dx * dx + dz * dz;
			if (distSq > radiusSq) {
				continue;
			}
			const float dist = std::sqrt(distSq);
			const float radial = Clamp01(1.0f - dist / radius);
			const float falloff = brush.falloff == TerrainBrushFalloff::Hard
				? 1.0f
				: radial * radial * (3.0f - 2.0f * radial);
			const size_t index = static_cast<size_t>(z) * source.width + static_cast<size_t>(x);
			const float current = source.heights[index];
			if (brush.operation == TerrainBrushOperation::Foliage) {
				if (index >= source.foliageDensity.size()) {
					continue;
				}
				const float blend = Clamp01(brush.strength * falloff);
				if (blend <= 0.000001f) {
					continue;
				}
				const float currentDensity = source.foliageDensity[index];
				const float target = brush.foliageErase ? 0.0f : 1.0f;
				const float nextDensity = Clamp01(currentDensity + (target - currentDensity) * blend);
				if (std::fabs(nextDensity - currentDensity) <= 0.00001f) {
					continue;
				}
				source.foliageDensity[index] = nextDensity;
				result.changed = true;
				++result.samplesAffected;
				result.minHeight = (std::min)(result.minHeight, current);
				result.maxHeight = (std::max)(result.maxHeight, current);
				continue;
			}
			if (brush.operation == TerrainBrushOperation::Paint) {
				if (index >= source.layerWeights.size()) {
					continue;
				}
				const uint32_t paintLayer = (std::min)(brush.paintLayer, 3u);
				const float blend = Clamp01(brush.strength * falloff);
				if (blend <= 0.000001f) {
					continue;
				}
				const XMFLOAT4 currentWeights = NormalizeLayerWeights(source.layerWeights[index], paintLayer);
				float values[4] = { currentWeights.x, currentWeights.y, currentWeights.z, currentWeights.w };
				for (float& value : values) {
					value *= (1.0f - blend);
				}
				values[paintLayer] += blend;
				const XMFLOAT4 mixedWeights = { values[0], values[1], values[2], values[3] };
				const XMFLOAT4 nextWeights = NormalizeLayerWeights(mixedWeights, paintLayer);
				const float delta =
					std::fabs(nextWeights.x - currentWeights.x) +
					std::fabs(nextWeights.y - currentWeights.y) +
					std::fabs(nextWeights.z - currentWeights.z) +
					std::fabs(nextWeights.w - currentWeights.w);
				if (delta <= 0.00001f) {
					continue;
				}
				source.layerWeights[index] = nextWeights;
				result.changed = true;
				++result.samplesAffected;
				result.minHeight = (std::min)(result.minHeight, current);
				result.maxHeight = (std::max)(result.maxHeight, current);
				continue;
			}
			float next = current;
			switch (brush.operation) {
			case TerrainBrushOperation::Raise:
				next = current + brush.strength * falloff;
				break;
			case TerrainBrushOperation::Lower:
				next = current - brush.strength * falloff;
				break;
			case TerrainBrushOperation::Smooth:
			{
				const int xl = (std::max)(0, x - 1);
				const int xr = (std::min)(static_cast<int>(source.width) - 1, x + 1);
				const int zd = (std::max)(0, z - 1);
				const int zu = (std::min)(static_cast<int>(source.height) - 1, z + 1);
				float sum = 0.0f;
				uint32_t count = 0;
				for (int nz = zd; nz <= zu; ++nz) {
					for (int nx = xl; nx <= xr; ++nx) {
						sum += originalHeights[static_cast<size_t>(nz) * source.width + static_cast<size_t>(nx)];
						++count;
					}
				}
				const float average = count > 0 ? sum / static_cast<float>(count) : current;
				const float blend = Clamp01(brush.strength * falloff);
				next = current + (average - current) * blend;
				break;
			}
			case TerrainBrushOperation::Flatten:
			{
				const float blend = Clamp01(brush.strength * falloff);
				next = current + (brush.flattenHeight - current) * blend;
				break;
			}
			default:
				break;
			}
			next = (std::max)(source.deepGorgeHeightProfile ? kDeepGorgeMinHeight : kTerrainMinHeight, (std::min)(next, kTerrainMaxHeight));
			if (std::fabs(next - current) <= 0.000001f) {
				continue;
			}
			source.heights[index] = next;
			result.changed = true;
			++result.samplesAffected;
			result.minHeight = (std::min)(result.minHeight, next);
			result.maxHeight = (std::max)(result.maxHeight, next);
		}
	}
	if (result.changed) {
		if (brush.operation == TerrainBrushOperation::Paint) {
			asset.manualLayerWeights = true;
		}
		else if (brush.operation == TerrainBrushOperation::Foliage) {
			asset.manualFoliageDensity = true;
		}
		else if (!asset.manualLayerWeights) {
			RebuildTerrainLayerWeightsInternal(asset);
		}
		if (brush.operation != TerrainBrushOperation::Foliage && !asset.manualFoliageDensity &&
			(!asset.cookSettings.renderMatchesCollision || brush.operation != TerrainBrushOperation::Paint)) {
			RebuildTerrainFoliageDensityInternal(asset);
		}
		asset.procedural = false;
	}
	else {
		result.minHeight = 0.0f;
		result.maxHeight = 0.0f;
	}
	return result;
}

namespace {
template<class ReadLine>
bool ParseTerrainAssetText(ReadLine&& readLine, TerrainAsset& outAsset) {
	TerrainAsset asset = CreateDefaultTerrainAsset();
	uint32_t resolution = kDefaultTerrainResolution;
	float spacing = kDefaultTerrainSpacing;
	bool manualLayerWeightsSpecified = false;
	bool manualLayerWeightsFromFile = false;
	bool manualFoliageDensitySpecified = false;
	bool manualFoliageDensityFromFile = false;
	bool renderMatchesCollisionSpecified = false;
	bool heightProfileSpecified = false;
	bool fullRenderResolution = false;
	bool fullCollisionResolution = false;
	bool renderDownsampleSpecified = false;
	bool collisionDownsampleSpecified = false;
	std::vector<std::vector<float>> heightRows;
	std::vector<std::vector<float>> weightRows;
	std::vector<std::vector<float>> foliageRows;
	std::string line;
	while (readLine(line)) {
		line = Trim(line);
		if (line.empty() || line[0] == '#') {
			continue;
		}
		const size_t eq = line.find('=');
		if (eq == std::string::npos) {
			continue;
		}
		const std::string key = Trim(line.substr(0, eq));
		const std::string value = Trim(line.substr(eq + 1));
		if (key == "name") {
			asset.debugName = value;
		}
		else if (key == "sourceResolution") {
			ParseUInt(value, resolution);
		}
		else if (key == "sourceSpacing") {
			ParseFloat(value, spacing);
		}
		else if (key == "sourceHeightProfile") {
			if (heightProfileSpecified || value != "deep_gorge_v1") return false;
			heightProfileSpecified = true;
			asset.source.deepGorgeHeightProfile = true;
		}
		else if (key == "cookRenderDownsample") {
			fullRenderResolution = !renderDownsampleSpecified && value == "1";
			renderDownsampleSpecified = true;
			ParseUInt(value, asset.cookSettings.renderDownsample);
		}
		else if (key == "cookCollisionDownsample") {
			fullCollisionResolution = !collisionDownsampleSpecified && value == "1";
			collisionDownsampleSpecified = true;
			ParseUInt(value, asset.cookSettings.collisionDownsample);
		}
		else if (key == "cookRenderMatchesCollision") {
			if (renderMatchesCollisionSpecified || (value != "0" && value != "1")) {
				return false;
			}
			renderMatchesCollisionSpecified = true;
			asset.cookSettings.renderMatchesCollision = value == "1";
		}
		else if (key == "manualLayerWeights") {
			uint32_t parsed = 0;
			if (ParseUInt(value, parsed)) {
				manualLayerWeightsSpecified = true;
				manualLayerWeightsFromFile = parsed != 0;
			}
		}
		else if (key == "manualFoliageDensity") {
			uint32_t parsed = 0;
			if (ParseUInt(value, parsed)) {
				manualFoliageDensitySpecified = true;
				manualFoliageDensityFromFile = parsed != 0;
			}
		}
		else {
			uint32_t heightRowIndex = 0;
			if (ParseHeightRowIndex(key, heightRowIndex)) {
				if (heightRows.size() <= heightRowIndex) {
					heightRows.resize(static_cast<size_t>(heightRowIndex) + 1);
				}
				heightRows[heightRowIndex] = ParseFloatList(value);
			}
			uint32_t weightRowIndex = 0;
			if (ParseWeightRowIndex(key, weightRowIndex)) {
				if (weightRows.size() <= weightRowIndex) {
					weightRows.resize(static_cast<size_t>(weightRowIndex) + 1);
				}
				weightRows[weightRowIndex] = ParseFloatList(value);
			}
			uint32_t foliageRowIndex = 0;
			if (ParseFoliageRowIndex(key, foliageRowIndex)) {
				if (foliageRows.size() <= foliageRowIndex) {
					foliageRows.resize(static_cast<size_t>(foliageRowIndex) + 1);
				}
				foliageRows[foliageRowIndex] = ParseFloatList(value);
			}
		}
		if (key.rfind("layer", 0) == 0 && key.size() == 6) {
			const int layerIndex = key[5] - '0';
			if (layerIndex >= 0 && layerIndex < 4) {
				const std::vector<std::string> parts = SplitCsv(value);
				if (parts.size() >= 6) {
					TerrainLayerDesc layer = asset.layers[layerIndex];
					layer.name = parts[0];
					ParseFloat(parts[1], layer.baseColor.x);
					ParseFloat(parts[2], layer.baseColor.y);
					ParseFloat(parts[3], layer.baseColor.z);
					ParseFloat(parts[4], layer.roughness);
					ParseFloat(parts[5], layer.metallic);
					if (parts.size() >= 7) {
						layer.baseColorTexturePath = parts[6];
					}
					if (parts.size() >= 8) {
						ParseFloat(parts[7], layer.textureTiling);
					}
					if (parts.size() >= 9) {
						ParseFloat(parts[8], layer.textureStrength);
					}
					if (parts.size() >= 10) {
						layer.normalTexturePath = parts[9];
					}
					if (parts.size() >= 11) {
						layer.roughnessTexturePath = parts[10];
					}
					if (parts.size() >= 12) {
						layer.metallicTexturePath = parts[11];
					}
					if (parts.size() >= 13) {
						layer.aoTexturePath = parts[12];
					}
					if (parts.size() >= 14) {
						layer.heightTexturePath = parts[13];
					}
					if (parts.size() >= 15) {
						ParseFloat(parts[14], layer.heightStrength);
					}
					layer.baseColor.w = 1.0f;
					layer.textureTiling = (std::max)(0.01f, layer.textureTiling);
					layer.textureStrength = Clamp01(layer.textureStrength);
					layer.heightStrength = (std::max)(0.0f, (std::min)(layer.heightStrength, 0.15f));
					asset.layers[layerIndex] = layer;
				}
			}
		}
		uint32_t layerPropertyIndex = 0;
		if (ParseLayerPropertyIndex(key, "layerTexture", layerPropertyIndex)) {
			asset.layers[layerPropertyIndex].baseColorTexturePath = value;
		}
		else if (ParseLayerPropertyIndex(key, "layerNormalTexture", layerPropertyIndex)) {
			asset.layers[layerPropertyIndex].normalTexturePath = value;
		}
		else if (ParseLayerPropertyIndex(key, "layerRoughnessTexture", layerPropertyIndex)) {
			asset.layers[layerPropertyIndex].roughnessTexturePath = value;
		}
		else if (ParseLayerPropertyIndex(key, "layerMetallicTexture", layerPropertyIndex)) {
			asset.layers[layerPropertyIndex].metallicTexturePath = value;
		}
		else if (ParseLayerPropertyIndex(key, "layerAoTexture", layerPropertyIndex)) {
			asset.layers[layerPropertyIndex].aoTexturePath = value;
		}
		else if (ParseLayerPropertyIndex(key, "layerHeightTexture", layerPropertyIndex)) {
			asset.layers[layerPropertyIndex].heightTexturePath = value;
		}
		else if (ParseLayerPropertyIndex(key, "layerTiling", layerPropertyIndex)) {
			ParseFloat(value, asset.layers[layerPropertyIndex].textureTiling);
			asset.layers[layerPropertyIndex].textureTiling = (std::max)(0.01f, asset.layers[layerPropertyIndex].textureTiling);
		}
		else if (ParseLayerPropertyIndex(key, "layerTextureStrength", layerPropertyIndex)) {
			ParseFloat(value, asset.layers[layerPropertyIndex].textureStrength);
			asset.layers[layerPropertyIndex].textureStrength = Clamp01(asset.layers[layerPropertyIndex].textureStrength);
		}
		else if (ParseLayerPropertyIndex(key, "layerNormalStrength", layerPropertyIndex)) {
			ParseFloat(value, asset.layers[layerPropertyIndex].normalStrength);
			asset.layers[layerPropertyIndex].normalStrength = (std::max)(0.0f, (std::min)(asset.layers[layerPropertyIndex].normalStrength, 2.0f));
		}
		else if (ParseLayerPropertyIndex(key, "layerRoughnessTextureStrength", layerPropertyIndex)) {
			ParseFloat(value, asset.layers[layerPropertyIndex].roughnessTextureStrength);
			asset.layers[layerPropertyIndex].roughnessTextureStrength = Clamp01(asset.layers[layerPropertyIndex].roughnessTextureStrength);
		}
		else if (ParseLayerPropertyIndex(key, "layerMetallicTextureStrength", layerPropertyIndex)) {
			ParseFloat(value, asset.layers[layerPropertyIndex].metallicTextureStrength);
			asset.layers[layerPropertyIndex].metallicTextureStrength = Clamp01(asset.layers[layerPropertyIndex].metallicTextureStrength);
		}
		else if (ParseLayerPropertyIndex(key, "layerAoStrength", layerPropertyIndex)) {
			ParseFloat(value, asset.layers[layerPropertyIndex].aoStrength);
			asset.layers[layerPropertyIndex].aoStrength = Clamp01(asset.layers[layerPropertyIndex].aoStrength);
		}
		else if (ParseLayerPropertyIndex(key, "layerHeightStrength", layerPropertyIndex)) {
			ParseFloat(value, asset.layers[layerPropertyIndex].heightStrength);
			asset.layers[layerPropertyIndex].heightStrength = (std::max)(0.0f, (std::min)(asset.layers[layerPropertyIndex].heightStrength, 0.15f));
		}
	}
	// Validate opt-in before legacy normalization; zero or malformed cook values
	// must not silently become a supported full-resolution collision profile.
	if (!IsSupportedRenderCollisionProfile(asset.cookSettings)
		|| (asset.cookSettings.renderMatchesCollision && (!fullRenderResolution || !fullCollisionResolution))) {
		return false;
	}
	asset.cookSettings.renderDownsample = (std::max)(uint32_t(1), asset.cookSettings.renderDownsample);
	asset.cookSettings.collisionDownsample = (std::max)(uint32_t(1), asset.cookSettings.collisionDownsample);
	if (asset.source.deepGorgeHeightProfile && (!asset.cookSettings.renderMatchesCollision ||
		resolution != 129 || spacing != kDefaultTerrainSpacing || heightRows.size() != resolution)) return false;
	if (asset.source.deepGorgeHeightProfile) for (const auto& row : heightRows) {
		if (row.size() != resolution || !std::all_of(row.begin(), row.end(), [](float height) {
			return std::isfinite(height) && height >= kDeepGorgeMinHeight && height <= kTerrainMaxHeight;
		})) return false;
	}
	FillProceduralSource(asset, resolution, spacing);
	if (ApplyExplicitHeightRows(asset, resolution, spacing, heightRows)) {
		asset.procedural = false;
	}
	const bool explicitLayerWeightsApplied = ApplyExplicitLayerWeightRows(asset, resolution, weightRows);
	if (asset.cookSettings.renderMatchesCollision && !explicitLayerWeightsApplied) {
		// Invalid/missing matched-profile weights are not procedural defaults.
		return false;
	}
	if (explicitLayerWeightsApplied) {
		asset.procedural = false;
		if (manualLayerWeightsSpecified) {
			asset.manualLayerWeights = manualLayerWeightsFromFile;
		}
	}
	if (ApplyExplicitFoliageRows(asset, resolution, foliageRows)) {
		asset.procedural = false;
		if (manualFoliageDensitySpecified) {
			asset.manualFoliageDensity = manualFoliageDensityFromFile;
		}
	}
	EnsureFoliageDensitySize(asset.source);
	asset.loadedFromFile = true;
	outAsset = asset;
	return true;
}
} // namespace

bool LoadTerrainAssetText(const wchar_t* path, TerrainAsset& outAsset) {
	if (!path || path[0] == 0) return false;
	FILE* file = nullptr;
	if (_wfopen_s(&file, path, L"rb") != 0 || !file) return false;
	struct CloseFile { FILE* file; ~CloseFile() { std::fclose(file); } } close{ file };
	char buffer[kTerrainTextLineBufferBytes] = {};
	return ParseTerrainAssetText([&](std::string& line) {
		if (!std::fgets(buffer, sizeof(buffer), file)) return false;
		line = buffer;
		return true;
	}, outAsset);
}

bool LoadTerrainAssetTextBytes(const std::string& bytes, TerrainAsset& outAsset) {
	if (bytes.empty() || bytes.find('\0') != std::string::npos) return false;
	size_t cursor = 0;
	return ParseTerrainAssetText([&](std::string& line) {
		if (cursor == bytes.size()) return false;
		const size_t newline = bytes.find('\n', cursor);
		const size_t lineEnd = newline == std::string::npos ? bytes.size() : newline + 1;
		// Match the existing fgets chunk boundary without reading any path again.
		const size_t end = (std::min)(lineEnd, cursor + kTerrainTextLineBufferBytes - 1);
		line.assign(bytes.data() + cursor, end - cursor);
		cursor = end;
		return true;
	}, outAsset);
}

bool LoadOrCreateTerrainAsset(const wchar_t* path, TerrainAsset& outAsset) {
	if (LoadTerrainAssetText(path, outAsset)) {
		return true;
	}
	outAsset = CreateDefaultTerrainAsset();
	return false;
}

bool SaveTerrainAssetText(const wchar_t* path, const TerrainAsset& asset) {
	if (!path || path[0] == 0 || asset.source.width == 0 || asset.source.height == 0 || asset.source.heights.empty()) {
		return false;
	}
	if (!IsSupportedRenderCollisionProfile(asset.cookSettings)) {
		return false;
	}
	if (asset.source.deepGorgeHeightProfile && (!asset.cookSettings.renderMatchesCollision ||
		asset.source.width != 129 || asset.source.height != 129 || asset.source.spacing != kDefaultTerrainSpacing ||
		asset.source.heights.size() != 129u * 129u ||
		!std::all_of(asset.source.heights.begin(), asset.source.heights.end(), [](float height) {
			return std::isfinite(height) && height >= kDeepGorgeMinHeight && height <= kTerrainMaxHeight;
		}))) return false;
	if (asset.cookSettings.renderMatchesCollision) {
		if (asset.source.layerWeights.size() != static_cast<size_t>(asset.source.width) * asset.source.height) {
			return false;
		}
		for (const XMFLOAT4& weights : asset.source.layerWeights) {
			if (!IsValidMatchedProfileLayerWeights(weights)) {
				return false;
			}
		}
	}
	FILE* file = nullptr;
	if (_wfopen_s(&file, path, L"wb") != 0 || !file) {
		return false;
	}
	std::fprintf(file, "# DX12 PBR terrain asset v7\n");
	std::fprintf(file, "# Explicit height and weight rows are the editable source. Runtime render/collision data is cooked from this source.\n");
	std::fprintf(file, "name=%s\n", asset.debugName.empty() ? "Terrain" : asset.debugName.c_str());
	std::fprintf(file, "sourceResolution=%u\n", asset.source.width);
	std::fprintf(file, "sourceSpacing=%.6g\n", asset.source.spacing);
	if (asset.source.deepGorgeHeightProfile) std::fprintf(file, "sourceHeightProfile=deep_gorge_v1\n");
	std::fprintf(file, "cookRenderDownsample=%u\n", (std::max)(uint32_t(1), asset.cookSettings.renderDownsample));
	std::fprintf(file, "cookCollisionDownsample=%u\n", (std::max)(uint32_t(1), asset.cookSettings.collisionDownsample));
	if (asset.cookSettings.renderMatchesCollision) {
		std::fprintf(file, "cookRenderMatchesCollision=1\n");
	}
	std::fprintf(file, "manualLayerWeights=%u\n", asset.manualLayerWeights ? 1u : 0u);
	std::fprintf(file, "manualFoliageDensity=%u\n", asset.manualFoliageDensity ? 1u : 0u);
	for (uint32_t i = 0; i < 4; ++i) {
		const TerrainLayerDesc& layer = asset.layers[i];
		std::fprintf(file,
			"layer%u=%s,%.6g,%.6g,%.6g,%.6g,%.6g\n",
			i,
			layer.name.empty() ? "Layer" : layer.name.c_str(),
			layer.baseColor.x,
			layer.baseColor.y,
			layer.baseColor.z,
			layer.roughness,
			layer.metallic);
		std::fprintf(file, "layerTexture%u=%s\n", i, layer.baseColorTexturePath.empty() ? "builtin:terrain" : layer.baseColorTexturePath.c_str());
		std::fprintf(file, "layerNormalTexture%u=%s\n", i, layer.normalTexturePath.empty() ? "builtin:flat-normal" : layer.normalTexturePath.c_str());
		std::fprintf(file, "layerRoughnessTexture%u=%s\n", i, layer.roughnessTexturePath.empty() ? "builtin:roughness" : layer.roughnessTexturePath.c_str());
		std::fprintf(file, "layerMetallicTexture%u=%s\n", i, layer.metallicTexturePath.empty() ? "builtin:metallic" : layer.metallicTexturePath.c_str());
		std::fprintf(file, "layerAoTexture%u=%s\n", i, layer.aoTexturePath.empty() ? "builtin:ao" : layer.aoTexturePath.c_str());
		std::fprintf(file, "layerHeightTexture%u=%s\n", i, layer.heightTexturePath.empty() ? "builtin:height-flat" : layer.heightTexturePath.c_str());
		std::fprintf(file, "layerTiling%u=%.6g\n", i, layer.textureTiling);
		std::fprintf(file, "layerTextureStrength%u=%.6g\n", i, layer.textureStrength);
		std::fprintf(file, "layerNormalStrength%u=%.6g\n", i, layer.normalStrength);
		std::fprintf(file, "layerRoughnessTextureStrength%u=%.6g\n", i, layer.roughnessTextureStrength);
		std::fprintf(file, "layerMetallicTextureStrength%u=%.6g\n", i, layer.metallicTextureStrength);
		std::fprintf(file, "layerAoStrength%u=%.6g\n", i, layer.aoStrength);
		std::fprintf(file, "layerHeightStrength%u=%.6g\n", i, layer.heightStrength);
	}
	std::fprintf(file, "\n");
	// Preserve each float32 sample on a wider aligned field, including when
	// the offline compiler reopens it for road paint. Keep legacy output stable.
	const int sourcePrecision = asset.source.width == 129 && asset.source.spacing == 1.125f
		&& asset.cookSettings.renderMatchesCollision ? 9 : 6;
	for (uint32_t z = 0; z < asset.source.height; ++z) {
		std::fprintf(file, "heightRow%u=", z);
		for (uint32_t x = 0; x < asset.source.width; ++x) {
			const size_t index = static_cast<size_t>(z) * asset.source.width + x;
			std::fprintf(file, "%s%.*g", x == 0 ? "" : ",", sourcePrecision, asset.source.heights[index]);
		}
		std::fprintf(file, "\n");
	}
	std::fprintf(file, "\n");
	for (uint32_t z = 0; z < asset.source.height; ++z) {
		std::fprintf(file, "weightRow%u=", z);
		for (uint32_t x = 0; x < asset.source.width; ++x) {
			const size_t index = static_cast<size_t>(z) * asset.source.width + x;
			const XMFLOAT4 weights = asset.cookSettings.renderMatchesCollision
				? asset.source.layerWeights[index]
				: (index < asset.source.layerWeights.size()
					? NormalizeLayerWeights(asset.source.layerWeights[index])
					: NormalizeLayerWeights(BuildLayerWeightsAtSource(asset.source, x, z)));
			std::fprintf(file,
				"%s%.*g,%.*g,%.*g,%.*g",
				x == 0 ? "" : ",",
				sourcePrecision, weights.x,
				sourcePrecision, weights.y,
				sourcePrecision, weights.z,
				sourcePrecision, weights.w);
		}
		std::fprintf(file, "\n");
	}
	std::fprintf(file, "\n");
	for (uint32_t z = 0; z < asset.source.height; ++z) {
		std::fprintf(file, "foliageRow%u=", z);
		for (uint32_t x = 0; x < asset.source.width; ++x) {
			const size_t index = static_cast<size_t>(z) * asset.source.width + x;
			const float density = index < asset.source.foliageDensity.size() ? Clamp01(asset.source.foliageDensity[index]) : 0.0f;
			std::fprintf(file, "%s%.*g", x == 0 ? "" : ",", sourcePrecision, density);
		}
		std::fprintf(file, "\n");
	}
	std::fclose(file);
	return true;
}

TerrainCookedMesh BuildTerrainCookedMesh(const TerrainAsset& asset) {
	TerrainCookedMesh mesh = {};
	const TerrainSourceData& source = asset.source;
	if (source.width < 2 || source.height < 2 || source.heights.empty()) {
		return mesh;
	}
	if (!IsSupportedRenderCollisionProfile(asset.cookSettings)) {
		return mesh;
	}
	const uint32_t step = (std::max)(uint32_t(1), asset.cookSettings.renderDownsample);
	mesh.width = ((source.width - 1) / step) + 1;
	mesh.height = ((source.height - 1) / step) + 1;
	mesh.spacing = source.spacing * static_cast<float>(step);
	mesh.vertices.reserve(static_cast<size_t>(mesh.width) * mesh.height);
	mesh.indices.reserve(static_cast<size_t>(mesh.width - 1) * (mesh.height - 1) * 6);
	const float halfX = static_cast<float>(source.width - 1) * source.spacing * 0.5f;
	const float halfZ = static_cast<float>(source.height - 1) * source.spacing * 0.5f;
	for (uint32_t z = 0; z < mesh.height; ++z) {
		for (uint32_t x = 0; x < mesh.width; ++x) {
			const uint32_t sx = (std::min)(x * step, source.width - 1);
			const uint32_t sz = (std::min)(z * step, source.height - 1);
			TerrainCookedMesh::Vertex vertex = {};
			vertex.position = {
				static_cast<float>(sx) * source.spacing - halfX,
				GetSourceHeight(source, sx, sz),
				static_cast<float>(sz) * source.spacing - halfZ
			};
			vertex.normal = ComputeNormal(source, sx, sz);
			vertex.texcoord = {
				mesh.width > 1 ? static_cast<float>(x) / static_cast<float>(mesh.width - 1) : 0.0f,
				mesh.height > 1 ? static_cast<float>(z) / static_cast<float>(mesh.height - 1) : 0.0f
			};
			const size_t sourceIndex = static_cast<size_t>(sz) * source.width + sx;
			vertex.layerWeights = sourceIndex < source.layerWeights.size()
				? NormalizeLayerWeights(source.layerWeights[sourceIndex])
				: NormalizeLayerWeights(BuildLayerWeightsAtSource(source, sx, sz));
			mesh.vertices.push_back(vertex);
		}
	}
	for (uint32_t z = 0; z + 1 < mesh.height; ++z) {
		for (uint32_t x = 0; x + 1 < mesh.width; ++x) {
			const uint32_t i0 = z * mesh.width + x;
			const uint32_t i1 = i0 + 1;
			const uint32_t i2 = i0 + mesh.width;
			const uint32_t i3 = i2 + 1;
			if (asset.cookSettings.renderMatchesCollision) {
				// Jolt heightfield facets share the 00 -> 11 diagonal. Keep the
				// renderer's upward winding without changing vertex attributes.
				mesh.indices.push_back(i0);
				mesh.indices.push_back(i3);
				mesh.indices.push_back(i1);
				mesh.indices.push_back(i0);
				mesh.indices.push_back(i2);
				mesh.indices.push_back(i3);
				continue;
			}
			mesh.indices.push_back(i0);
			mesh.indices.push_back(i2);
			mesh.indices.push_back(i1);
			mesh.indices.push_back(i1);
			mesh.indices.push_back(i2);
			mesh.indices.push_back(i3);
		}
	}
	return mesh;
}

TerrainCollisionHeightfield BuildTerrainCollisionHeightfield(const TerrainAsset& asset) {
	TerrainCollisionHeightfield heightfield = {};
	const TerrainSourceData& source = asset.source;
	if (source.width < 2 || source.height < 2 || source.heights.empty() ||
		!IsSupportedRenderCollisionProfile(asset.cookSettings)) {
		return heightfield;
	}
	const uint32_t step = (std::max)(uint32_t(1), asset.cookSettings.collisionDownsample);
	heightfield.width = ((source.width - 1) / step) + 1;
	heightfield.height = ((source.height - 1) / step) + 1;
	heightfield.spacing = source.spacing * static_cast<float>(step);
	const float halfX = static_cast<float>(source.width - 1) * source.spacing * 0.5f;
	const float halfZ = static_cast<float>(source.height - 1) * source.spacing * 0.5f;
	heightfield.origin = { -halfX, 0.0f, -halfZ };
	heightfield.heights.reserve(static_cast<size_t>(heightfield.width) * heightfield.height);
	for (uint32_t z = 0; z < heightfield.height; ++z) {
		for (uint32_t x = 0; x < heightfield.width; ++x) {
			const uint32_t sx = (std::min)(x * step, source.width - 1);
			const uint32_t sz = (std::min)(z * step, source.height - 1);
			heightfield.heights.push_back(GetSourceHeight(source, sx, sz));
		}
	}
	return heightfield;
}

TerrainAssetStats BuildTerrainAssetStats(const TerrainAsset& asset, const TerrainCookedMesh& cookedMesh) {
	TerrainAssetStats stats = {};
	const TerrainCollisionHeightfield collision = BuildTerrainCollisionHeightfield(asset);
	stats.valid = asset.source.width > 0 && asset.source.height > 0 && !asset.source.heights.empty();
	stats.loadedFromFile = asset.loadedFromFile;
	stats.manualLayerWeights = asset.manualLayerWeights;
	stats.manualFoliageDensity = asset.manualFoliageDensity;
	stats.sourceWidth = asset.source.width;
	stats.sourceHeight = asset.source.height;
	stats.cookedWidth = cookedMesh.width;
	stats.cookedHeight = cookedMesh.height;
	stats.collisionWidth = collision.width;
	stats.collisionHeight = collision.height;
	stats.renderDownsample = (std::max)(uint32_t(1), asset.cookSettings.renderDownsample);
	stats.collisionDownsample = (std::max)(uint32_t(1), asset.cookSettings.collisionDownsample);
	stats.sourceHeightBytes = asset.source.heights.size() * sizeof(float);
	stats.sourceWeightBytes = asset.source.layerWeights.size() * sizeof(DirectX::XMFLOAT4);
	stats.sourceFoliageBytes = asset.source.foliageDensity.size() * sizeof(float);
	stats.cookedVertexBytes = cookedMesh.vertices.size() * sizeof(TerrainCookedMesh::Vertex);
	stats.cookedIndexBytes = cookedMesh.indices.size() * sizeof(uint32_t);
	stats.collisionHeightBytes = collision.heights.size() * sizeof(float);
	if (!asset.source.layerWeights.empty()) {
		XMFLOAT4 sum = { 0.0f, 0.0f, 0.0f, 0.0f };
		for (const XMFLOAT4& rawWeights : asset.source.layerWeights) {
			const XMFLOAT4 weights = NormalizeLayerWeights(rawWeights);
			sum.x += weights.x;
			sum.y += weights.y;
			sum.z += weights.z;
			sum.w += weights.w;
		}
		const float invCount = 1.0f / static_cast<float>(asset.source.layerWeights.size());
		stats.averageLayerWeights = {
			sum.x * invCount,
			sum.y * invCount,
			sum.z * invCount,
			sum.w * invCount
		};
	}
	if (!asset.source.foliageDensity.empty()) {
		float sum = 0.0f;
		size_t active = 0;
		for (float density : asset.source.foliageDensity) {
			const float clamped = Clamp01(density);
			sum += clamped;
			if (clamped > 0.001f) {
				++active;
			}
		}
		stats.foliageSampleCount = active;
		stats.averageFoliageDensity = sum / static_cast<float>(asset.source.foliageDensity.size());
	}
	return stats;
}
