#pragma once

#include "GltfRasterCookedPixel.h"

namespace TerrainRasterCookedPixel {
inline constexpr wchar_t Standard[] = L"Res/terrain_ps.hlsl";
inline constexpr wchar_t Painted[] = L"Res/terrain_vertex_layers_ps.hlsl";
inline constexpr const wchar_t* StandardDependencies[] = {
	Standard,L"Res/forward_indirect_output.hlsli",L"Res/shadow_receiver_plane.hlsli",
	L"Res/fixture_lighting.hlsli",L"Res/diffuse_bounce.hlsli",L"Res/terrain_stochastic_pasture.hlsli"
};
inline constexpr const wchar_t* PaintedDependencies[] = {
	Painted,Standard,L"Res/forward_indirect_output.hlsli",L"Res/shadow_receiver_plane.hlsli",
	L"Res/fixture_lighting.hlsli",L"Res/diffuse_bounce.hlsli",L"Res/terrain_stochastic_pasture.hlsli"
};

inline constexpr bool MatchesRasterPair(std::wstring_view vertex,std::wstring_view pixel) noexcept {
	return vertex==L"Res/terrain_vs.hlsl" && (pixel==Standard || pixel==Painted);
}

inline bool ReadBesideExecutable(std::wstring_view pixel,ID3DBlob** out) {
	if (pixel==Standard) return GltfRasterCookedPixel::ReadBesideExecutableFor(L"terrain_ps.cso",StandardDependencies,out);
	if (pixel==Painted) return GltfRasterCookedPixel::ReadBesideExecutableFor(L"terrain_vertex_layers_ps.cso",PaintedDependencies,out);
	return false;
}
}
