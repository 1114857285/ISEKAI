/*
Interview Review Notes / 面接レビュー注釈
JP: AI 向け VFX 証拠パイプラインです。画像・ROI・GPU readback は必ず境界とハッシュ証拠を持ちます。
EN: AI-facing VFX evidence pipeline. Image, ROI, and GPU readback data are kept behind explicit boundaries and hash-pinned evidence.
Focus: AI VFX evidence and GPU/readback pipeline.
*/

#include "AiVfxPixelCapture.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <limits>

namespace {
std::wstring ToLowerSlashed(std::wstring path) {
	std::replace(path.begin(), path.end(), L'/', L'\\');
	std::transform(path.begin(), path.end(), path.begin(), [](wchar_t c) {
		return static_cast<wchar_t>(std::towlower(c));
	});
	return path;
}

bool ContainsParentTraversal(const std::wstring& normalizedPath) {
	const bool endsWithParent = normalizedPath.size() >= 3 &&
		normalizedPath.compare(normalizedPath.size() - 3, 3, L"\\..") == 0;
	return normalizedPath.find(L"\\..\\") != std::wstring::npos ||
		normalizedPath.rfind(L"..\\", 0) == 0 ||
		endsWithParent;
}

const wchar_t* ImageFileName(AiVfxPixelCaptureKind kind) {
	switch (kind) {
	case AiVfxPixelCaptureKind::RoiVfx:
		return L"roi_vfx.png";
	case AiVfxPixelCaptureKind::FinalColor:
	default:
		return L"final_color.png";
	}
}

std::wstring StageName(AiVfxPixelCaptureSourceMode sourceMode) {
	switch (sourceMode) {
	case AiVfxPixelCaptureSourceMode::PostDebugUiBackbufferFullFrameDownsample:
		return L"PostDebugUiBackbufferFullFrameDownsample";
	case AiVfxPixelCaptureSourceMode::PostGameUiBackbufferFullFrameDownsample:
		return L"PostGameUiBackbufferFullFrameDownsample";
	case AiVfxPixelCaptureSourceMode::PostProcessBackbufferFullFrameDownsample:
		return L"PostProcessBackbufferFullFrameDownsample";
	case AiVfxPixelCaptureSourceMode::PostDebugUiBackbufferCappedCrop:
		return L"PostDebugUiBackbufferCappedCrop";
	case AiVfxPixelCaptureSourceMode::CappedOffscreenTarget:
		return L"CappedOffscreenTargetBeforeDebugUi";
	case AiVfxPixelCaptureSourceMode::PostProcessBackbufferCappedCrop:
	default:
		return L"PostProcessBeforeDebugUiCappedCrop";
	}
}

bool IsFullFrameDownsampleMode(AiVfxPixelCaptureSourceMode sourceMode) {
	return sourceMode == AiVfxPixelCaptureSourceMode::PostProcessBackbufferFullFrameDownsample ||
		sourceMode == AiVfxPixelCaptureSourceMode::PostGameUiBackbufferFullFrameDownsample ||
		sourceMode == AiVfxPixelCaptureSourceMode::PostDebugUiBackbufferFullFrameDownsample;
}

AiVfxPixelCapturePlanResult Reject(const AiVfxPixelCaptureRequest& request, const char* errorCode) {
	AiVfxPixelCapturePlanResult result;
	result.accepted = false;
	result.status = AiVfxPixelCapturePlanStatus::Rejected;
	result.errorCode = errorCode ? errorCode : "ai_vfx_pixel_capture_rejected";
	result.imagePath = AiVfxPixelCapturePlanner::BuildImagePath(request.visualEvidenceBundleDir, request.kind);
	result.stageName = StageName(request.sourceMode);
	result.imageAvailable = false;
	result.gpuCopySubmitted = false;
	result.pngWriteSubmitted = false;
	return result;
}

uint32_t NormalizeDimension(uint32_t value, uint32_t fallback) {
	return value != 0 ? value : fallback;
}

uint32_t BytesPerPixelForFormat(DXGI_FORMAT format) {
	switch (format) {
	case DXGI_FORMAT_R32G32B32A32_FLOAT:
		return 16;
	case DXGI_FORMAT_R16G16B16A16_FLOAT:
		return 8;
	case DXGI_FORMAT_R16_FLOAT:
		return 2;
	case DXGI_FORMAT_R32_UINT:
	case DXGI_FORMAT_R8G8B8A8_UNORM:
	case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
	case DXGI_FORMAT_B8G8R8A8_UNORM:
	case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
	case DXGI_FORMAT_D24_UNORM_S8_UINT:
	default:
		return AiVfxReadbackQueue::kDefaultBytesPerPixel;
	}
}

bool AddWillOverflow(uint32_t lhs, uint32_t rhs) {
	return rhs > (std::numeric_limits<uint32_t>::max() - lhs);
}
}

bool AiVfxPixelCapturePlanner::IsVisualEvidenceBundleDirAllowed(const std::wstring& bundleDir) {
	if (bundleDir.empty()) {
		return false;
	}
	const std::wstring normalized = ToLowerSlashed(bundleDir);
	if (ContainsParentTraversal(normalized)) {
		return false;
	}
	return normalized.find(L"res\\aibridge\\pipeline\\visual_evidence\\") != std::wstring::npos;
}

std::wstring AiVfxPixelCapturePlanner::BuildImagePath(const std::wstring& bundleDir, AiVfxPixelCaptureKind kind) {
	if (bundleDir.empty()) {
		return L"";
	}
	std::filesystem::path path(bundleDir);
	path /= L"images";
	path /= ImageFileName(kind);
	return path.wstring();
}

AiVfxPixelCapturePlanResult AiVfxPixelCapturePlanner::BuildPlan(const AiVfxPixelCaptureRequest& request) {
	if (!request.requestDriven) {
		return Reject(request, "ai_vfx_pixel_capture_requires_explicit_request");
	}
	if (!request.devModeEnabled) {
		return Reject(request, "ai_vfx_pixel_capture_requires_dev_mode");
	}
	if (request.requestId == 0) {
		return Reject(request, "ai_vfx_pixel_capture_invalid_request_id");
	}
	if (!IsVisualEvidenceBundleDirAllowed(request.visualEvidenceBundleDir)) {
		return Reject(request, "ai_vfx_pixel_capture_bundle_path_not_allowed");
	}

	const uint32_t captureWidth = NormalizeDimension(request.captureWidth, kDefaultCaptureWidth);
	const uint32_t captureHeight = NormalizeDimension(request.captureHeight, kDefaultCaptureHeight);
	if (!AiVfxReadbackQueue::IsCaptureSizeAllowed(captureWidth, captureHeight)) {
		return Reject(request, "ai_vfx_pixel_capture_resolution_exceeds_p2_cap");
	}

	const bool fullFrameDownsample = IsFullFrameDownsampleMode(request.sourceMode);
	if (fullFrameDownsample &&
		(request.sourceWidth == 0 || request.sourceHeight == 0)) {
		return Reject(request, "ai_vfx_pixel_capture_full_frame_source_dimensions_required");
	}

	AiVfxPixelCaptureRect captureRect = request.crop;
	if (captureRect.width == 0 || captureRect.height == 0) {
		captureRect.width = captureWidth;
		captureRect.height = captureHeight;
	}
	if (captureRect.width != captureWidth || captureRect.height != captureHeight) {
		return Reject(request, "ai_vfx_pixel_capture_copy_region_must_not_scale");
	}
	if (!AiVfxReadbackQueue::IsCaptureSizeAllowed(captureRect.width, captureRect.height)) {
		return Reject(request, "ai_vfx_pixel_capture_crop_exceeds_p2_cap");
	}
	if (AddWillOverflow(captureRect.x, captureRect.width) || AddWillOverflow(captureRect.y, captureRect.height)) {
		return Reject(request, "ai_vfx_pixel_capture_crop_overflow");
	}
	if ((request.sourceWidth != 0 && captureRect.x + captureRect.width > request.sourceWidth) ||
		(request.sourceHeight != 0 && captureRect.y + captureRect.height > request.sourceHeight)) {
		return Reject(request, "ai_vfx_pixel_capture_crop_outside_source");
	}

	const uint32_t bytesPerPixel = BytesPerPixelForFormat(request.sourceFormat);
	const uint32_t rowPitch = AiVfxReadbackQueue::AlignRowPitch(captureWidth, bytesPerPixel);
	const uint64_t byteSize = AiVfxReadbackQueue::ComputeReadbackBufferSize(rowPitch, captureHeight);
	if (rowPitch == 0 || byteSize == 0) {
		return Reject(request, "ai_vfx_pixel_capture_readback_size_invalid");
	}

	AiVfxPixelCapturePlanResult result;
	result.accepted = true;
	result.status = AiVfxPixelCapturePlanStatus::PlannedReadbackPending;
	result.errorCode.clear();
	result.stageName = StageName(request.sourceMode);
	result.imagePath = BuildImagePath(request.visualEvidenceBundleDir, request.kind);
	result.captureRect = captureRect;
	result.readbackRequest.requestId = request.requestId;
	result.readbackRequest.width = captureWidth;
	result.readbackRequest.height = captureHeight;
	result.readbackRequest.rowPitchBytes = rowPitch;
	result.readbackRequest.bytesPerPixel = bytesPerPixel;
	result.readbackRequest.sourceFormat = request.sourceFormat;
	result.readbackRequest.debugName = result.stageName;
	result.readbackByteSize = byteSize;
	result.sourceFrameWidth = request.sourceWidth;
	result.sourceFrameHeight = request.sourceHeight;
	result.fullSourceFrameCovered = fullFrameDownsample;
	result.gpuDownsampleRequired = fullFrameDownsample &&
		(request.sourceWidth != captureWidth || request.sourceHeight != captureHeight);
	result.aspectFitPreserved = fullFrameDownsample;
	result.upperLeftCropRejected = fullFrameDownsample;
	result.imageAvailable = false;
	result.gpuCopySubmitted = false;
	result.pngWriteSubmitted = false;
	return result;
}

AiVfxPngWriteDesc AiVfxPixelCapturePlanner::MakePngWriteDescForReadyCpuBuffer(
	const AiVfxPixelCapturePlanResult& plan,
	const void* pixels,
	uint32_t rowPitchBytes,
	AiVfxImagePixelFormat pixelFormat,
	bool allowOverwrite) {
	AiVfxPngWriteDesc desc;
	if (!plan.accepted || plan.imagePath.empty()) {
		return desc;
	}
	desc.outputPath = plan.imagePath;
	desc.pixels = pixels;
	desc.width = plan.readbackRequest.width;
	desc.height = plan.readbackRequest.height;
	desc.rowPitchBytes = rowPitchBytes != 0 ? rowPitchBytes : plan.readbackRequest.rowPitchBytes;
	desc.pixelFormat = pixelFormat;
	desc.allowOverwrite = allowOverwrite;
	return desc;
}

AiVfxPixelCapturePlanResult BuildAiVfxPixelCapturePlan(const AiVfxPixelCaptureRequest& request) {
	return AiVfxPixelCapturePlanner::BuildPlan(request);
}

AiVfxPngWriteDesc MakeAiVfxPngWriteDescForReadyCpuBuffer(
	const AiVfxPixelCapturePlanResult& plan,
	const void* pixels,
	uint32_t rowPitchBytes,
	AiVfxImagePixelFormat pixelFormat,
	bool allowOverwrite) {
	return AiVfxPixelCapturePlanner::MakePngWriteDescForReadyCpuBuffer(
		plan,
		pixels,
		rowPitchBytes,
		pixelFormat,
		allowOverwrite);
}
