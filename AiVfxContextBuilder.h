/*
Interview Review Notes / 面接レビュー注釈
JP: AI 向け VFX 証拠パイプラインです。画像・ROI・GPU readback は必ず境界とハッシュ証拠を持ちます。
EN: AI-facing VFX evidence pipeline. Image, ROI, and GPU readback data are kept behind explicit boundaries and hash-pinned evidence.
Focus: AI VFX evidence and GPU/readback pipeline.
*/

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include <DirectXMath.h>

#include "VfxGraphAsset.h"

struct EffectsLiveBoundsSnapshot;

// JP: VFX の projected bounds を AI context に入れるためのカメラ/viewport 情報です。
//     画像だけでなく、どの空間から計算したかを evidence として残します。
// EN: Camera/viewport data used to add projected VFX bounds to AI context. The
//     evidence records the coordinate source, not just the final image.
struct AiVfxProjectionContext {
	bool available = false;
	DirectX::XMFLOAT4X4 viewProjection = {};
	float sourceViewportWidth = 0.0f;
	float sourceViewportHeight = 0.0f;
	float captureViewportWidth = 640.0f;
	float captureViewportHeight = 360.0f;
};

// JP: sidecar ROI は canonical bundle を置き換えません。AI が追加証拠として
//     参照するだけで、source image や元 bundle の mutation を防ぎます。
// EN: Sidecar ROI never replaces the canonical bundle. It is supplemental
//     evidence only, preserving source images and original bundles.
struct AiVfxSidecarRoiEvidence {
	bool requested = false;
	bool supplementalAvailable = false;
	bool semantic = false;
	bool heuristicFallback = false;
	bool hashPinned = false;
	bool sourceBundleMutation = false;
	bool canonicalRoiReplacement = false;
	bool copyIntoSourceBundle = false;
	std::string errorCode;
	std::string message;
	std::string extensionPath;
	std::string extensionSha256;
	std::string sourceBundlePath;
	std::string sourceFinalColorPath;
	std::string sourceFinalColorSha256;
	std::string canonicalRoiPath;
	std::string canonicalRoiSha256;
	std::string sidecarRoiPath;
	std::string sidecarRoiSha256;
	std::string candidateId;
	std::string candidateSource;
	size_t sidecarRoiWidth = 0;
	size_t sidecarRoiHeight = 0;
};

struct AiVfxContextBuildResult {
	bool ok = false;
	std::string sourcePath;
	std::string message;
	std::string contextJson;
	size_t emitterCount = 0;
	size_t parameterCount = 0;
	size_t warningCount = 0;
	size_t errorCount = 0;
	bool liveBoundsAvailable = false;
	size_t liveBoundsEmitterCount = 0;
	size_t liveBoundsActiveParticles = 0;
	uint64_t liveBoundsSequence = 0;
	bool projectedBoundsAvailable = false;
	size_t projectedBoundsEmitterCount = 0;
	size_t projectedBoundsProjectedEmitterCount = 0;
	bool sidecarRoiSupplementalAvailable = false;
	bool sidecarRoiSemantic = false;
	bool sidecarRoiHeuristicFallback = false;
	bool sidecarRoiHashPinned = false;
	bool sidecarRoiSourceBundleMutation = false;
	bool sidecarRoiCanonicalReplacement = false;
	std::string sidecarRoiErrorCode;
	VfxImportReport importReport;
};

std::string BuildAiVfxContextSummaryJson(
	const char* sourcePath,
	const VfxSystemDesc& system,
	const VfxImportReport* importReport = nullptr,
	const EffectsLiveBoundsSnapshot* liveBoundsSnapshot = nullptr,
	const AiVfxProjectionContext* projectionContext = nullptr,
	const AiVfxSidecarRoiEvidence* sidecarRoiEvidence = nullptr);

AiVfxContextBuildResult BuildAiVfxContextSummaryJsonFromFile(
	const char* sourcePath,
	const EffectsLiveBoundsSnapshot* liveBoundsSnapshot = nullptr,
	const AiVfxProjectionContext* projectionContext = nullptr,
	const AiVfxSidecarRoiEvidence* sidecarRoiEvidence = nullptr);
