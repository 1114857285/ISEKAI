/*
Interview Review Notes / 面接レビュー注釈
JP: AI 向け VFX 証拠パイプラインです。画像・ROI・GPU readback は必ず境界とハッシュ証拠を持ちます。
EN: AI-facing VFX evidence pipeline. Image, ROI, and GPU readback data are kept behind explicit boundaries and hash-pinned evidence.
Focus: AI VFX evidence and GPU/readback pipeline.
*/

#pragma once

#include "AiVfxImageWriter.h"
#include "AiVfxReadbackQueue.h"

#include <cstdint>
#include <string>

enum class AiVfxPixelCaptureKind {
	FinalColor,
	RoiVfx
};

enum class AiVfxPixelCaptureSourceMode {
	PostProcessBackbufferCappedCrop,
	PostDebugUiBackbufferCappedCrop,
	CappedOffscreenTarget,
	PostProcessBackbufferFullFrameDownsample,
	PostGameUiBackbufferFullFrameDownsample,
	PostDebugUiBackbufferFullFrameDownsample
};

enum class AiVfxPixelCapturePlanStatus {
	Rejected,
	PlannedReadbackPending
};

struct AiVfxPixelCaptureRect {
	uint32_t x = 0;
	uint32_t y = 0;
	uint32_t width = 0;
	uint32_t height = 0;
};

struct AiVfxPixelCaptureRequest {
	uint64_t requestId = 0;
	std::wstring visualEvidenceBundleDir;
	AiVfxPixelCaptureKind kind = AiVfxPixelCaptureKind::FinalColor;
	AiVfxPixelCaptureSourceMode sourceMode = AiVfxPixelCaptureSourceMode::PostProcessBackbufferFullFrameDownsample;
	uint32_t captureWidth = 640;
	uint32_t captureHeight = 360;
	uint32_t sourceWidth = 0;
	uint32_t sourceHeight = 0;
	AiVfxPixelCaptureRect crop;
	DXGI_FORMAT sourceFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
	bool requestDriven = false;
	bool devModeEnabled = false;
	bool allowOverwrite = false;
};

struct AiVfxPixelCapturePlanResult {
	bool accepted = false;
	AiVfxPixelCapturePlanStatus status = AiVfxPixelCapturePlanStatus::Rejected;
	std::string errorCode;
	std::wstring stageName;
	std::wstring imagePath;
	AiVfxPixelCaptureRect captureRect;
	AiVfxReadbackRequest readbackRequest;
	uint64_t readbackByteSize = 0;
	uint32_t sourceFrameWidth = 0;
	uint32_t sourceFrameHeight = 0;
	bool fullSourceFrameCovered = false;
	bool gpuDownsampleRequired = false;
	bool aspectFitPreserved = false;
	bool upperLeftCropRejected = false;
	bool imageAvailable = false;
	bool gpuCopySubmitted = false;
	bool pngWriteSubmitted = false;
};

class AiVfxPixelCapturePlanner {
public:
	static constexpr uint32_t kDefaultCaptureWidth = 640;
	static constexpr uint32_t kDefaultCaptureHeight = 360;
	static constexpr uint32_t kMaxCaptureWidth = AiVfxReadbackQueue::kMaxCaptureWidth;
	static constexpr uint32_t kMaxCaptureHeight = AiVfxReadbackQueue::kMaxCaptureHeight;

	static bool IsVisualEvidenceBundleDirAllowed(const std::wstring& bundleDir);
	static std::wstring BuildImagePath(const std::wstring& bundleDir, AiVfxPixelCaptureKind kind);
	static AiVfxPixelCapturePlanResult BuildPlan(const AiVfxPixelCaptureRequest& request);
	static AiVfxPngWriteDesc MakePngWriteDescForReadyCpuBuffer(
		const AiVfxPixelCapturePlanResult& plan,
		const void* pixels,
		uint32_t rowPitchBytes,
		AiVfxImagePixelFormat pixelFormat,
		bool allowOverwrite);
};

AiVfxPixelCapturePlanResult BuildAiVfxPixelCapturePlan(const AiVfxPixelCaptureRequest& request);
AiVfxPngWriteDesc MakeAiVfxPngWriteDescForReadyCpuBuffer(
	const AiVfxPixelCapturePlanResult& plan,
	const void* pixels,
	uint32_t rowPitchBytes,
	AiVfxImagePixelFormat pixelFormat,
	bool allowOverwrite);
