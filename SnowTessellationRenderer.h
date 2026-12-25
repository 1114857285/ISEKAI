#pragma once

#include "Direct3D12.h"

#include <cstdint>
#include <vector>

struct RenderFrameContext;

// World-space rectangular accumulation bed. Row-major [z * width + x] samples
// are signed metres relative to surfaceY: ruts are negative, berms positive.
// The first/last nodes lie exactly on the supplied bounds. CPU owns the field.
struct SnowTessellationDrawDesc {
	float minX = 0.0f;
	float minZ = 0.0f;
	float maxX = 0.0f;
	float maxZ = 0.0f;
	float surfaceY = 0.0f;
	uint32_t gridWidth = 0;
	uint32_t gridHeight = 0;
	const float* heightOffsetsMeters = nullptr;
	// Same grid, but relative to the undisturbed snow surface. This is material
	// input only: a rut in a naturally raised drift is still compressed snow.
	const float* movementOffsetsMeters = nullptr;
	// Nonzero identifies immutable paired height/movement contents across
	// frames and visits. Change it whenever either grid changes; 0 disables reuse.
	uint64_t snapshotId = 0;
};

class SnowTessellationRenderer {
public:
	// One snow bed per frame. Uses a fence-isolated copy of the authoritative
	// CPU surface and writes opaque HDR, diffuse indirect and depth.
	bool Draw(const RenderFrameContext& ctx, const SnowTessellationDrawDesc& desc);
	void Shutdown();

private:
	struct Frame {
		ID3D12Resource* upload = nullptr;
		void* mapped = nullptr;
		ID3D12DescriptorHeap* shadowHeap = nullptr;
		size_t bytes = 0;
		unsigned long long lastDrawSerial = 0;
		uint64_t snapshotId = 0;
		uint32_t gridWidth = 0;
		uint32_t gridHeight = 0;
		const float* heights = nullptr;
		const float* movement = nullptr;
		float minOffset = 0.0f;
		float maxOffset = 0.0f;
	};

	bool EnsurePipeline(const ForwardRenderTargetLayout& layout);
	bool EnsureFrame(Frame& frame, size_t bytes);
	void ReleaseFrames();

	ID3D12RootSignature* mRoot = nullptr;
	ID3D12PipelineState* mPipeline = nullptr;
	ForwardRenderTargetLayout mLayout = {};
	bool mPipelineAttempted = false;
	std::vector<Frame> mFrames;
};
