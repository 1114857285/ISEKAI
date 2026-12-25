#pragma once

#include "GltfRasterCookedPixel.h"

namespace PrimitiveRasterCookedPixel {
inline constexpr wchar_t Source[] = L"Res/primitive_ps.hlsl";
inline constexpr wchar_t CompiledName[] = L"primitive_ps.cso";
inline constexpr const wchar_t* Dependencies[] = {
	Source,L"Res/forward_indirect_output.hlsli",L"Res/shadow_receiver_plane.hlsli",
	L"Res/fixture_lighting.hlsli",L"Res/diffuse_bounce.hlsli",L"Res/crown_finish.hlsli"
};

inline bool ReadBesideExecutable(ID3DBlob** out) {
	return GltfRasterCookedPixel::ReadBesideExecutableFor(CompiledName,Dependencies,out);
}
}
