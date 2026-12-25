/*
Interview Review Notes / 面接レビュー注釈
JP: AI 向け VFX 証拠パイプラインです。画像・ROI・GPU readback は必ず境界とハッシュ証拠を持ちます。
EN: AI-facing VFX evidence pipeline. Image, ROI, and GPU readback data are kept behind explicit boundaries and hash-pinned evidence.
Focus: AI VFX evidence and GPU/readback pipeline.
*/

#include "AiVfxPixelCaptureExecution.h"

namespace {
AiVfxPixelCaptureExecutionResult Reject(const AiVfxPixelCaptureExecutionRequest& request, const char* errorCode) {
	AiVfxPixelCaptureExecutionResult result;
	result.accepted = false;
	result.status = AiVfxPixelCaptureExecutionStatus::Rejected;
	result.errorCode = errorCode ? errorCode : "ai_vfx_pixel_capture_execution_rejected";
	result.readbackRequest = request.plan.readbackRequest;
	result.readbackByteSize = request.plan.readbackByteSize;
	result.imageAvailable = false;
	result.gpuCopySubmitted = false;
	result.readbackResourceCreated = false;
	result.cpuMapAttempted = false;
	result.wicWriteAttempted = false;
	result.pngWriteSubmitted = false;
	result.failureCleanupRequired = true;
	result.noFakeImageReference = true;
	return result;
}

AiVfxPixelCaptureCopyDescriptor BuildCopyDescriptorShape(const AiVfxPixelCaptureExecutionRequest& request) {
	AiVfxPixelCaptureCopyDescriptor desc;
	desc.sourceResourceProvided = request.sourceResource != nullptr;
	desc.readbackResourceProvided = request.readbackResource != nullptr;
	desc.locationsReady = desc.sourceResourceProvided && desc.readbackResourceProvided;
	desc.noScaleCopy = request.plan.captureRect.width == request.plan.readbackRequest.width &&
		request.plan.captureRect.height == request.plan.readbackRequest.height;

	desc.sourceBox.left = request.plan.captureRect.x;
	desc.sourceBox.top = request.plan.captureRect.y;
	desc.sourceBox.front = 0;
	desc.sourceBox.right = request.plan.captureRect.x + request.plan.captureRect.width;
	desc.sourceBox.bottom = request.plan.captureRect.y + request.plan.captureRect.height;
	desc.sourceBox.back = 1;

	desc.sourceLocation.pResource = request.sourceResource;
	desc.sourceLocation.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	desc.sourceLocation.SubresourceIndex = 0;

	desc.readbackLocation.pResource = request.readbackResource;
	desc.readbackLocation.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	desc.readbackLocation.PlacedFootprint.Offset = 0;
	desc.readbackLocation.PlacedFootprint.Footprint.Format = request.plan.readbackRequest.sourceFormat;
	desc.readbackLocation.PlacedFootprint.Footprint.Width = request.plan.readbackRequest.width;
	desc.readbackLocation.PlacedFootprint.Footprint.Height = request.plan.readbackRequest.height;
	desc.readbackLocation.PlacedFootprint.Footprint.Depth = 1;
	desc.readbackLocation.PlacedFootprint.Footprint.RowPitch = request.plan.readbackRequest.rowPitchBytes;
	return desc;
}

AiVfxReadbackTicket BuildFenceTicket(const AiVfxPixelCaptureExecutionRequest& request) {
	AiVfxReadbackTicket ticket;
	ticket.requestId = request.plan.readbackRequest.requestId;
	ticket.fenceValue = request.submittedFenceValue;
	ticket.byteSize = request.plan.readbackByteSize;
	if (request.submittedFenceValue == 0) {
		ticket.status = AiVfxReadbackStatus::Invalid;
	}
	else if (request.completedFenceValue >= request.submittedFenceValue) {
		ticket.status = AiVfxReadbackStatus::ReadyForCpu;
	}
	else {
		ticket.status = AiVfxReadbackStatus::PendingGpu;
	}
	return ticket;
}

AiVfxPixelCaptureRuntimeExecutionImplementation BuildRuntimeImplementationContract(
	const AiVfxPixelCaptureExecutionRequest& request,
	const AiVfxPixelCaptureCopyDescriptor& copyDescriptor,
	const AiVfxReadbackTicket& fenceTicket) {
	AiVfxPixelCaptureRuntimeExecutionImplementation implementation;
	implementation.implementationSkeletonPrepared = true;
	implementation.commandPathDefined = request.requestDriven && request.devModeEnabled;
	implementation.d3d12TextureRegionCopyPathDefined = copyDescriptor.noScaleCopy;
	implementation.readbackResourceAllocationDefined = request.readbackResource == nullptr;
	implementation.resourceStateTransitionContractDefined = true;
	implementation.fenceSignalContractDefined = true;
	implementation.cpuMapTimingGateDefined =
		fenceTicket.status == AiVfxReadbackStatus::ReadyForCpu ||
		fenceTicket.status == AiVfxReadbackStatus::PendingGpu ||
		fenceTicket.status == AiVfxReadbackStatus::Invalid;
	implementation.wicWriterHandoffContractDefined = true;
	implementation.artifactValidationContractDefined = true;
	implementation.failureCleanupContractDefined = true;
	implementation.runtimeExecutionPerformed = false;
	implementation.gpuWorkSubmitted = false;
	implementation.readbackResourceAllocationPerformed = false;
	implementation.cpuMapPerformed = false;
	implementation.wicWriterCalled = false;
	implementation.imageOutputWritten = false;
	implementation.diskArtifactValidated = false;
	return implementation;
}
}

AiVfxPixelCaptureExecutionResult AiVfxPixelCaptureExecutionPlanner::BuildSkeleton(
	const AiVfxPixelCaptureExecutionRequest& request) {
	if (!request.requestDriven) {
		return Reject(request, "ai_vfx_pixel_capture_execution_requires_explicit_request");
	}
	if (!request.devModeEnabled) {
		return Reject(request, "ai_vfx_pixel_capture_execution_requires_dev_mode");
	}
	if (!request.plan.accepted) {
		return Reject(request, "ai_vfx_pixel_capture_execution_requires_accepted_plan");
	}
	if (request.runtimeExecutionRequested || request.cpuMapRequested || request.wicWriteRequested) {
		return Reject(request, "ai_vfx_pixel_capture_execution_requires_runtime_validation_gate");
	}
	if (request.artifactValidationRequested) {
		return Reject(request, "ai_vfx_pixel_capture_artifact_validation_requires_image_available");
	}
	if (!AiVfxReadbackQueue::IsCaptureSizeAllowed(
		request.plan.readbackRequest.width,
		request.plan.readbackRequest.height)) {
		return Reject(request, "ai_vfx_pixel_capture_execution_resolution_exceeds_p2_cap");
	}
	if (request.plan.captureRect.width != request.plan.readbackRequest.width ||
		request.plan.captureRect.height != request.plan.readbackRequest.height) {
		return Reject(request, "ai_vfx_pixel_capture_execution_copy_region_must_not_scale");
	}

	AiVfxPixelCaptureExecutionResult result;
	result.accepted = true;
	result.status = AiVfxPixelCaptureExecutionStatus::SkeletonPrepared;
	result.errorCode.clear();
	result.copyDescriptor = BuildCopyDescriptorShape(request);
	result.readbackRequest = request.plan.readbackRequest;
	result.fenceTicket = BuildFenceTicket(request);
	result.pngWriteDesc = MakeAiVfxPngWriteDescForReadyCpuBuffer(
		request.plan,
		nullptr,
		request.plan.readbackRequest.rowPitchBytes,
		AiVfxImagePixelFormat::Rgba8,
		false);
	result.readbackByteSize = request.plan.readbackByteSize;
	result.readbackResourceCreationRequired = request.readbackResource == nullptr;
	result.readbackQueueEnqueuePlanned = request.readbackResource != nullptr && request.submittedFenceValue != 0;
	result.canMapCpuReadback = result.fenceTicket.status == AiVfxReadbackStatus::ReadyForCpu;
	if (result.fenceTicket.status == AiVfxReadbackStatus::PendingGpu) {
		result.status = AiVfxPixelCaptureExecutionStatus::AwaitingGpuFence;
	}
	else if (result.fenceTicket.status == AiVfxReadbackStatus::ReadyForCpu) {
		result.status = AiVfxPixelCaptureExecutionStatus::ReadyForCpuMap;
	}
	result.failureCleanupRequired = true;
	result.artifactValidationPending = false;
	result.artifactValidated = false;
	result.imageAvailable = false;
	result.gpuCopySubmitted = false;
	result.readbackResourceCreated = false;
	result.cpuMapAttempted = false;
	result.wicWriteAttempted = false;
	result.pngWriteSubmitted = false;
	result.noFakeImageReference = true;
	return result;
}

AiVfxPixelCaptureExecutionResult AiVfxPixelCaptureExecutionPlanner::BuildRuntimeExecutionImplementationSkeleton(
	const AiVfxPixelCaptureExecutionRequest& request) {
	AiVfxPixelCaptureExecutionResult result = BuildSkeleton(request);
	if (!result.accepted) {
		return result;
	}

	result.status = AiVfxPixelCaptureExecutionStatus::RuntimeImplementationPrepared;
	result.runtimeImplementation = BuildRuntimeImplementationContract(
		request,
		result.copyDescriptor,
		result.fenceTicket);
	result.canMapCpuReadback = false;
	result.artifactValidationPending = false;
	result.artifactValidated = false;
	result.imageAvailable = false;
	result.gpuCopySubmitted = false;
	result.readbackResourceCreated = false;
	result.cpuMapAttempted = false;
	result.wicWriteAttempted = false;
	result.pngWriteSubmitted = false;
	result.noFakeImageReference = true;
	return result;
}

AiVfxPixelCaptureExecutionResult BuildAiVfxPixelCaptureExecutionSkeleton(
	const AiVfxPixelCaptureExecutionRequest& request) {
	return AiVfxPixelCaptureExecutionPlanner::BuildSkeleton(request);
}

AiVfxPixelCaptureExecutionResult BuildAiVfxPixelCaptureRuntimeExecutionImplementationSkeleton(
	const AiVfxPixelCaptureExecutionRequest& request) {
	return AiVfxPixelCaptureExecutionPlanner::BuildRuntimeExecutionImplementationSkeleton(request);
}
