#pragma once

#include "Direct3D12.h"
#include <vector>

struct EcsEntity;
struct RenderFrameContext;
struct ShadowRenderContext;

// One immutable roster per visit. Prepare must succeed before the old
// submission skips any actors. Record takes the finished simulation SRVs,
// not a mirror of the previous step. All work uses the same DIRECT list.
namespace LegionDeviceView {
bool Prepare(ID3D12GraphicsCommandList*, const std::vector<EcsEntity>&, uint32_t shotCapacity);
bool Owns(EcsEntity entity);
bool Record(ID3D12GraphicsCommandList*, D3D12_GPU_VIRTUAL_ADDRESS units, uint32_t count, uint32_t step,
	D3D12_GPU_VIRTUAL_ADDRESS shots, uint32_t shotCapacity);
bool Ready();
size_t DrawShadow(const ShadowRenderContext&);
size_t DrawMain(const RenderFrameContext&);
void Reset();
void Shutdown();
}
