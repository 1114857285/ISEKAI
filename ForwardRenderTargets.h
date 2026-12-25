#pragma once
#include "RenderFrameContext.h"

// All opaque writers must use the same attachments. A partially populated
// indirect contract is an error, never permission to leave stale RT1 pixels.
inline bool ValidateForwardRenderTargets(const RenderFrameContext& ctx) {
	const bool resource = ctx.indirectResource != nullptr;
	const bool rtv = ctx.indirectRtv.ptr != 0;
	const bool format = ctx.indirectFormat != DXGI_FORMAT_UNKNOWN;
	if (resource != rtv || resource != format ||
		(resource && ctx.indirectResource->GetDesc().Format != ctx.indirectFormat)) {
		printf("[ForwardRendering] inconsistent actual-indirect MRT contract\n");
		return false;
	}
	return true;
}
inline bool BindForwardRenderTargets(const RenderFrameContext& ctx) {
	if (!ctx.cmd || !ctx.colorRtv.ptr || !ValidateForwardRenderTargets(ctx)) return false;
	const D3D12_CPU_DESCRIPTOR_HANDLE rtvs[] = { ctx.colorRtv, ctx.indirectRtv };
	ctx.cmd->OMSetRenderTargets(ctx.indirectResource ? 2 : 1, rtvs, FALSE, ctx.depthDsv.ptr ? &ctx.depthDsv : nullptr);
	return true;
}
