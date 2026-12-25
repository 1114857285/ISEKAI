/*
Interview Review Notes / 面接レビュー注釈
JP: AI 向け VFX 証拠パイプラインです。画像・ROI・GPU readback は必ず境界とハッシュ証拠を持ちます。
EN: AI-facing VFX evidence pipeline. Image, ROI, and GPU readback data are kept behind explicit boundaries and hash-pinned evidence.
Focus: AI VFX evidence and GPU/readback pipeline.
*/

#pragma once

#include <cstdint>
#include <string>
#include <windows.h>

enum class AiVfxImagePixelFormat {
	Rgba8,
	Bgra8
};

struct AiVfxPngWriteDesc {
	std::wstring outputPath;
	const void* pixels = nullptr;
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t rowPitchBytes = 0;
	AiVfxImagePixelFormat pixelFormat = AiVfxImagePixelFormat::Rgba8;
	bool allowOverwrite = false;
};

struct AiVfxPngWriteResult {
	bool ok = false;
	HRESULT hresult = S_OK;
	std::wstring errorCode;
	std::wstring outputPath;
};

AiVfxPngWriteResult SaveAiVfxVisualEvidencePng(const AiVfxPngWriteDesc& desc);
