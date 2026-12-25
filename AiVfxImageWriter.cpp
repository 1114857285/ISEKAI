/*
Interview Review Notes / 面接レビュー注釈
JP: AI 向け VFX 証拠パイプラインです。画像・ROI・GPU readback は必ず境界とハッシュ証拠を持ちます。
EN: AI-facing VFX evidence pipeline. Image, ROI, and GPU readback data are kept behind explicit boundaries and hash-pinned evidence.
Focus: AI VFX evidence and GPU/readback pipeline.
*/

#include "AiVfxImageWriter.h"

#include <algorithm>
#include <filesystem>
#include <vector>
#include <wincodec.h>

#pragma comment(lib, "windowscodecs.lib")

namespace {
constexpr uint32_t kMaxAiVfxCaptureWidth = 960;
constexpr uint32_t kMaxAiVfxCaptureHeight = 540;
constexpr uint32_t kBytesPerPixel = 4;

template <typename T>
void SafeRelease(T*& ptr) {
	if (ptr) {
		ptr->Release();
		ptr = nullptr;
	}
}

std::wstring ToLowerSlashed(std::wstring path) {
	std::replace(path.begin(), path.end(), L'/', L'\\');
	std::transform(path.begin(), path.end(), path.begin(), [](wchar_t c) {
		return static_cast<wchar_t>(towlower(c));
	});
	return path;
}

bool EndsWith(const std::wstring& value, const wchar_t* suffix) {
	const std::wstring suffixString = suffix ? suffix : L"";
	if (value.size() < suffixString.size()) {
		return false;
	}
	return value.compare(value.size() - suffixString.size(), suffixString.size(), suffixString) == 0;
}

bool IsSafeVisualEvidenceImagePath(const std::wstring& outputPath) {
	if (outputPath.empty()) {
		return false;
	}
	const std::wstring normalized = ToLowerSlashed(outputPath);
	if (!EndsWith(normalized, L".png")) {
		return false;
	}
	if (normalized.find(L"\\..\\") != std::wstring::npos || normalized.rfind(L"..\\", 0) == 0) {
		return false;
	}
	const std::wstring evidenceRoot = L"res\\aibridge\\pipeline\\visual_evidence\\";
	const size_t evidenceRootPos = normalized.find(evidenceRoot);
	if (evidenceRootPos == std::wstring::npos) {
		return false;
	}
	const size_t imagesPos = normalized.find(L"\\images\\", evidenceRootPos + evidenceRoot.size());
	if (imagesPos == std::wstring::npos) {
		return false;
	}
	return true;
}

AiVfxPngWriteResult MakeError(const AiVfxPngWriteDesc& desc, const wchar_t* errorCode, HRESULT hr) {
	AiVfxPngWriteResult result;
	result.ok = false;
	result.hresult = hr;
	result.errorCode = errorCode ? errorCode : L"ai_vfx_png_write_failed";
	result.outputPath = desc.outputPath;
	return result;
}

WICPixelFormatGUID ToWicFormat(AiVfxImagePixelFormat format) {
	switch (format) {
	case AiVfxImagePixelFormat::Bgra8:
		return GUID_WICPixelFormat32bppBGRA;
	case AiVfxImagePixelFormat::Rgba8:
	default:
		return GUID_WICPixelFormat32bppRGBA;
	}
}

bool SameGuid(const GUID& lhs, const GUID& rhs) {
	return IsEqualGUID(lhs, rhs) != FALSE;
}

void ConvertRgbaToBgra(
	const BYTE* source,
	uint32_t width,
	uint32_t height,
	uint32_t sourceRowPitch,
	std::vector<BYTE>& outPixels) {
	const uint32_t outputRowPitch = width * kBytesPerPixel;
	outPixels.assign(static_cast<size_t>(outputRowPitch) * height, 0);
	for (uint32_t y = 0; y < height; ++y) {
		const BYTE* sourceRow = source + static_cast<size_t>(sourceRowPitch) * y;
		BYTE* outputRow = outPixels.data() + static_cast<size_t>(outputRowPitch) * y;
		for (uint32_t x = 0; x < width; ++x) {
			const BYTE* src = sourceRow + static_cast<size_t>(x) * kBytesPerPixel;
			BYTE* dst = outputRow + static_cast<size_t>(x) * kBytesPerPixel;
			dst[0] = src[2];
			dst[1] = src[1];
			dst[2] = src[0];
			dst[3] = src[3];
		}
	}
}
}

AiVfxPngWriteResult SaveAiVfxVisualEvidencePng(const AiVfxPngWriteDesc& desc) {
	if (!desc.pixels || desc.width == 0 || desc.height == 0) {
		return MakeError(desc, L"ai_vfx_png_invalid_input", E_INVALIDARG);
	}
	if (desc.width > kMaxAiVfxCaptureWidth || desc.height > kMaxAiVfxCaptureHeight) {
		return MakeError(desc, L"ai_vfx_png_resolution_exceeds_p2_cap", E_INVALIDARG);
	}
	const uint64_t minimumRowPitch = static_cast<uint64_t>(desc.width) * kBytesPerPixel;
	const uint64_t minimumBufferSize = minimumRowPitch * desc.height;
	if (desc.rowPitchBytes < minimumRowPitch || minimumBufferSize > UINT32_MAX) {
		return MakeError(desc, L"ai_vfx_png_invalid_stride", E_INVALIDARG);
	}
	const uint64_t providedBufferSize = static_cast<uint64_t>(desc.rowPitchBytes) * desc.height;
	if (providedBufferSize > UINT32_MAX) {
		return MakeError(desc, L"ai_vfx_png_buffer_too_large", E_INVALIDARG);
	}
	if (!IsSafeVisualEvidenceImagePath(desc.outputPath)) {
		return MakeError(desc, L"ai_vfx_png_output_path_not_allowed", E_ACCESSDENIED);
	}

	std::error_code fsError;
	const std::filesystem::path outputPath(desc.outputPath);
	if (std::filesystem::exists(outputPath, fsError) && !desc.allowOverwrite) {
		return MakeError(desc, L"ai_vfx_png_output_exists", HRESULT_FROM_WIN32(ERROR_FILE_EXISTS));
	}
	const std::filesystem::path parentPath = outputPath.parent_path();
	if (!parentPath.empty()) {
		std::filesystem::create_directories(parentPath, fsError);
		if (fsError) {
			return MakeError(desc, L"ai_vfx_png_create_directory_failed", HRESULT_FROM_WIN32(fsError.value()));
		}
	}

	const std::filesystem::path tempPath = outputPath.wstring() + L".tmp";
	std::filesystem::remove(tempPath, fsError);

	HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	const bool shouldUninitializeCom = SUCCEEDED(hr);
	if (hr == RPC_E_CHANGED_MODE) {
		hr = S_OK;
	}
	if (FAILED(hr)) {
		return MakeError(desc, L"ai_vfx_png_com_init_failed", hr);
	}

	IWICImagingFactory* factory = nullptr;
	IWICStream* stream = nullptr;
	IWICBitmapEncoder* encoder = nullptr;
	IWICBitmapFrameEncode* frame = nullptr;
	IPropertyBag2* encoderOptions = nullptr;
	std::vector<BYTE> convertedPixels;
	const BYTE* pixelsToWrite = static_cast<const BYTE*>(desc.pixels);
	UINT rowPitchToWrite = desc.rowPitchBytes;
	UINT bufferSizeToWrite = static_cast<UINT>(providedBufferSize);
	WICPixelFormatGUID desiredPixelFormat = ToWicFormat(desc.pixelFormat);
	if (desc.pixelFormat == AiVfxImagePixelFormat::Rgba8) {
		ConvertRgbaToBgra(
			static_cast<const BYTE*>(desc.pixels),
			desc.width,
			desc.height,
			desc.rowPitchBytes,
			convertedPixels);
		pixelsToWrite = convertedPixels.data();
		rowPitchToWrite = desc.width * kBytesPerPixel;
		bufferSizeToWrite = static_cast<UINT>(convertedPixels.size());
		desiredPixelFormat = GUID_WICPixelFormat32bppBGRA;
	}

	hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
	if (SUCCEEDED(hr)) {
		hr = factory->CreateStream(&stream);
	}
	if (SUCCEEDED(hr)) {
		hr = stream->InitializeFromFilename(tempPath.c_str(), GENERIC_WRITE);
	}
	if (SUCCEEDED(hr)) {
		hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
	}
	if (SUCCEEDED(hr)) {
		hr = encoder->Initialize(stream, WICBitmapEncoderNoCache);
	}
	if (SUCCEEDED(hr)) {
		hr = encoder->CreateNewFrame(&frame, &encoderOptions);
	}
	if (SUCCEEDED(hr)) {
		hr = frame->Initialize(encoderOptions);
	}
	if (SUCCEEDED(hr)) {
		hr = frame->SetSize(desc.width, desc.height);
	}
	WICPixelFormatGUID actualPixelFormat = desiredPixelFormat;
	if (SUCCEEDED(hr)) {
		hr = frame->SetPixelFormat(&actualPixelFormat);
		if (SUCCEEDED(hr) && !SameGuid(actualPixelFormat, desiredPixelFormat)) {
			hr = WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT;
		}
	}
	if (SUCCEEDED(hr)) {
		hr = frame->WritePixels(
			desc.height,
			rowPitchToWrite,
			bufferSizeToWrite,
			const_cast<BYTE*>(pixelsToWrite));
	}
	if (SUCCEEDED(hr)) {
		hr = frame->Commit();
	}
	if (SUCCEEDED(hr)) {
		hr = encoder->Commit();
	}

	SafeRelease(encoderOptions);
	SafeRelease(frame);
	SafeRelease(encoder);
	SafeRelease(stream);
	SafeRelease(factory);

	if (shouldUninitializeCom) {
		CoUninitialize();
	}

	if (FAILED(hr)) {
		std::filesystem::remove(tempPath, fsError);
		return MakeError(desc, L"ai_vfx_png_wic_encode_failed", hr);
	}

	if (desc.allowOverwrite) {
		std::filesystem::remove(outputPath, fsError);
	}
	fsError.clear();
	std::filesystem::rename(tempPath, outputPath, fsError);
	if (fsError) {
		std::filesystem::remove(tempPath, fsError);
		return MakeError(desc, L"ai_vfx_png_commit_file_failed", HRESULT_FROM_WIN32(fsError.value()));
	}

	AiVfxPngWriteResult result;
	result.ok = true;
	result.hresult = S_OK;
	result.errorCode = L"";
	result.outputPath = desc.outputPath;
	return result;
}
