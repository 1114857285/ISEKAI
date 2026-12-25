#pragma once

#include <cstddef>
#include <cstdint>
#include <DirectXMath.h>
#include <d3d12.h>

// Standard primitive IA instance contract. The static compactor copies the
// same bytes consumed by ordinary PBR and its four-row shadow input.
struct PrimitiveInstanceData {
	DirectX::XMFLOAT4 world0 = {}, world1 = {}, world2 = {}, world3 = {};
	DirectX::XMFLOAT4 normal0 = {}, normal1 = {}, normal2 = {}, normal3 = {};
	DirectX::XMFLOAT4 baseColor = { 1, 1, 1, 1 };
	DirectX::XMFLOAT4 material = { 0, .75f, 1, 0 };
	DirectX::XMFLOAT4 textureTransform = { 1, 1, 0, 0 };
	DirectX::XMFLOAT4 textureUvClampRect = { 0, 0, 1, 1 };
	DirectX::XMFLOAT4 surfaceStain = {};
};
static_assert(sizeof(PrimitiveInstanceData) == 208);
static_assert(offsetof(PrimitiveInstanceData, world3) == 48);

namespace StaticWorldGpuBatch {
struct Item {
	DirectX::XMFLOAT3 minimum;
	std::uint32_t batch;
	DirectX::XMFLOAT3 maximum;
	std::uint32_t padding = 0;
	PrimitiveInstanceData primitive;
};
struct Bin {
	std::uint32_t first, capacity, indexCount, padding = 0;
	DirectX::XMFLOAT3 localCenter{};
	std::uint32_t hasLocalBounds = 0;
	DirectX::XMFLOAT3 localExtent{};
	std::uint32_t reserved = 0;
};
struct Work {
	DirectX::XMFLOAT4X4 worldToClip;
	DirectX::XMFLOAT3 minimum;
	std::uint32_t hasBounds;
	DirectX::XMFLOAT3 maximum;
	std::uint32_t hasFrustum;
	float projectionScale, guardBand;
	std::uint32_t itemCount, binCount, phase;
	std::uint32_t lightClip, padding[2];
	DirectX::XMFLOAT4X4 worldToLight;
};
static_assert(sizeof(Item) == 240 && offsetof(Item, primitive) == 32);
static_assert(sizeof(Bin) == 48 && offsetof(Bin, localExtent) == 32);
static_assert(sizeof(Work) == 192 && offsetof(Work, worldToLight) == 128);
static_assert(sizeof(D3D12_DRAW_INDEXED_ARGUMENTS) == 20 && offsetof(D3D12_DRAW_INDEXED_ARGUMENTS, InstanceCount) == 4);

inline constexpr std::uint32_t GroupSize = 64;
inline constexpr std::uint32_t MainPassFrustum = 2; // Work.hasFrustum; 1 is the legacy early sphere.
inline constexpr std::size_t MaxItems = 32768;
inline constexpr std::uint32_t ViewCount = 5; // main plus four directional cascades

// Every immutable item must belong to exactly one bin. Output bins reserve
// their complete input capacity, so even a wide-open view cannot truncate it.
inline bool Validate(const Item* items, std::size_t itemCount, const Bin* bins, std::size_t binCount) {
	if (!items || !bins || !itemCount || itemCount > MaxItems || !binCount || binCount > itemCount)
		return false;
	std::size_t next = 0;
	for (std::size_t i = 0; i < binCount; ++i) {
		const auto& bin = bins[i];
		if (bin.first != next || !bin.indexCount || !bin.capacity || bin.capacity > itemCount - next)
			return false;
		const auto end = next + bin.capacity;
		for (; next < end; ++next) if (items[next].batch != i) return false;
	}
	return next == itemCount;
}
}
