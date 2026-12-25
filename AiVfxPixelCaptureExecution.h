/*
Interview Review Notes / 面接レビュー注釈
JP: AI 向け VFX 証拠パイプラインです。画像・ROI・GPU readback は必ず境界とハッシュ証拠を持ちます。
EN: AI-facing VFX evidence pipeline. Image, ROI, and GPU readback data are kept behind explicit boundaries and hash-pinned evidence.
Focus: AI VFX evidence and GPU/readback pipeline.
*/

#pragma once

#include "AiVfxPixelCapture.h"

#include <cstdint>
#include <string>

enum class AiVfxPixelCaptureExecutionStatus {
	Rejected,
	SkeletonPrepared,
	RuntimeImplementationPrepared,
	AwaitingGpuFence,
	ReadyForCpuMap
};

// JP: P2/P3 の GPU capture は「request-driven」「fence 後 Map」「WIC 無効」を
//     明示してから進めます。ここは screenshot ではなく render evidence の安全境界です。
// EN: P2/P3 GPU capture must be request-driven, fence-before-map, and WIC-off.
//     This is the safety boundary for render evidence, not a screenshot shortcut.
struct AiVfxPixelCaptureExecutionRequest {
	AiVfxPixelCapturePlanResult plan;
	ID3D12Resource* sourceResource = nullptr;
	ID3D12Resource* readbackResource = nullptr;
	uint64_t submittedFenceValue = 0;
	uint64_t completedFenceValue = 0;
	bool requestDriven = false;
	bool devModeEnabled = false;
	bool queueOwnsReadbackResource = false;
	bool runtimeExecutionRequested = false;
	bool cpuMapRequested = false;
	bool wicWriteRequested = false;
	bool artifactValidationRequested = false;
};

// JP: CopyTextureRegion に渡す shape をここで固定し、no-scale copy かどうかを
//     明示します。AI evidence では暗黙スケールを避け、検証可能な crop にします。
// EN: CopyTextureRegion shape is fixed here and records whether the copy is
//     no-scale. AI evidence avoids implicit scaling and keeps crops verifiable.
struct AiVfxPixelCaptureCopyDescriptor {
	D3D12_TEXTURE_COPY_LOCATION sourceLocation = {};
	D3D12_TEXTURE_COPY_LOCATION readbackLocation = {};
	D3D12_BOX sourceBox = {};
	bool sourceResourceProvided = false;
	bool readbackResourceProvided = false;
	bool locationsReady = false;
	bool noScaleCopy = true;
};

struct AiVfxPixelCaptureRuntimeExecutionImplementation {
	bool implementationSkeletonPrepared = false;
	bool commandPathDefined = false;
	bool d3d12TextureRegionCopyPathDefined = false;
	bool readbackResourceAllocationDefined = false;
	bool resourceStateTransitionContractDefined = false;
	bool fenceSignalContractDefined = false;
	bool cpuMapTimingGateDefined = false;
	bool wicWriterHandoffContractDefined = false;
	bool artifactValidationContractDefined = false;
	bool failureCleanupContractDefined = false;
	bool explicitRequestRequired = true;
	bool devModeRequired = true;
	bool defaultOffRequired = true;
	bool cappedNoScaleCopyRequired = true;
	uint32_t defaultWidth = AiVfxPixelCapturePlanner::kDefaultCaptureWidth;
	uint32_t defaultHeight = AiVfxPixelCapturePlanner::kDefaultCaptureHeight;
	uint32_t maxWidth = AiVfxPixelCapturePlanner::kMaxCaptureWidth;
	uint32_t maxHeight = AiVfxPixelCapturePlanner::kMaxCaptureHeight;
	D3D12_RESOURCE_STATES sourceRequiredState = D3D12_RESOURCE_STATE_COPY_SOURCE;
	D3D12_RESOURCE_STATES readbackRequiredState = D3D12_RESOURCE_STATE_COPY_DEST;
	D3D12_HEAP_TYPE readbackHeapType = D3D12_HEAP_TYPE_READBACK;
	D3D12_TEXTURE_LAYOUT readbackLayout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	bool fenceCompletedBeforeCpuMap = true;
	bool wicWriterRequiresValidCpuBuffer = true;
	bool imageAvailableOnlyAfterDiskArtifactValidation = true;
	bool runtimeExecutionPerformed = false;
	bool gpuWorkSubmitted = false;
	bool readbackResourceAllocationPerformed = false;
	bool cpuMapPerformed = false;
	bool wicWriterCalled = false;
	bool imageOutputWritten = false;
	bool diskArtifactValidated = false;
};

struct AiVfxPixelCaptureExecutionResult {
	bool accepted = false;
	AiVfxPixelCaptureExecutionStatus status = AiVfxPixelCaptureExecutionStatus::Rejected;
	std::string errorCode;
	AiVfxPixelCaptureCopyDescriptor copyDescriptor;
	AiVfxPixelCaptureRuntimeExecutionImplementation runtimeImplementation;
	AiVfxReadbackRequest readbackRequest;
	AiVfxReadbackTicket fenceTicket;
	AiVfxPngWriteDesc pngWriteDesc;
	uint64_t readbackByteSize = 0;
	bool readbackResourceCreationRequired = false;
	bool readbackQueueEnqueuePlanned = false;
	bool canMapCpuReadback = false;
	bool failureCleanupRequired = true;
	bool artifactValidationPending = false;
	bool artifactValidated = false;
	bool imageAvailable = false;
	bool gpuCopySubmitted = false;
	bool readbackResourceCreated = false;
	bool cpuMapAttempted = false;
	bool wicWriteAttempted = false;
	bool pngWriteSubmitted = false;
	bool noFakeImageReference = true;
};

class AiVfxPixelCaptureExecutionPlanner {
public:
	static AiVfxPixelCaptureExecutionResult BuildSkeleton(const AiVfxPixelCaptureExecutionRequest& request);
	static AiVfxPixelCaptureExecutionResult BuildRuntimeExecutionImplementationSkeleton(
		const AiVfxPixelCaptureExecutionRequest& request);
};

AiVfxPixelCaptureExecutionResult BuildAiVfxPixelCaptureExecutionSkeleton(const AiVfxPixelCaptureExecutionRequest& request);
AiVfxPixelCaptureExecutionResult BuildAiVfxPixelCaptureRuntimeExecutionImplementationSkeleton(
	const AiVfxPixelCaptureExecutionRequest& request);
