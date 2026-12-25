/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#pragma once

#include "Direct3D12.h"
#include "CgltfLoader.h"
#include <string>
#include <vector>

class Material;

struct GltfPreviewIblResources {
	ID3D12Resource* diffuseIrradianceCubeMap = nullptr;
	ID3D12Resource* prefilteredColorCubeMap = nullptr;
	ID3D12Resource* brdfLut = nullptr;
};

struct GltfPreviewMaterialFactoryConfig {
	bool textureLog = false;
	bool characterMaterialFixups = true;
	bool authoredStaticPbr = false;
	bool textureMips = true;
	bool textureGpuMips = false;
	float emissiveScale = 2.0f;
	float emissiveTintR = 0.20f;
	float emissiveTintG = 0.85f;
	float emissiveTintB = 1.40f;
	float hairIblSpecularScale = 0.12f;
	float hairDirectSpecularScale = 0.72f;
	float hairMinRoughness = 0.48f;
	float hairDiffuseIblScale = 0.62f;
	float hairNormalScale = 0.34f;
	float hairScatterStrength = 0.28f;
	float hairRimTransmission = 0.22f;
	float hairAnisotropy = 0.78f;
	float hairSecondarySpecular = 0.35f;
	float hairSpecularShift = 0.18f;
	float hairFiberVisibility = 0.65f;
	float hairLightingNormalBlend = 0.22f;
	float hairShadowNormalOffset = 0.010f;
	float hairShadowReceiverBias = 0.0009f;
	float hairShadowStrength = 0.78f;
	float hairShadowPcfRadius = 1.45f;
	int hairAlphaMode = 1;
	bool hairForceAlphaBlend = false;
	float hairAlphaCutoff = 0.34f;
	float hairAlphaSoftness = 0.22f;
	float hairAlphaDitherStrength = 0.0f;
	float hairAlphaBoost = 1.12f;
	float skinIblSpecularScale = 0.18f;
	float skinDirectSpecularScale = 0.54f;
	float skinMinRoughness = 0.54f;
	float skinDiffuseIblScale = 0.82f;
	float skinNormalScale = 0.24f;
	float skinSubsurfaceStrength = 0.48f;
	float skinBackScatter = 0.18f;
	float skinWrapLighting = 0.42f;
	float skinCavityStrength = 0.52f;
	float skinSheenStrength = 0.11f;
	float skinBloodTint = 0.18f;
	float skinLightingNormalBlend = 0.40f;
	float skinShadowNormalOffset = 0.014f;
	float skinShadowReceiverBias = 0.0008f;
	float skinShadowStrength = 0.88f;
	float skinShadowPcfRadius = 1.25f;
	float eyeIblSpecularScale = 0.28f;
	float eyeDirectSpecularScale = 0.95f;
	float eyeMinRoughness = 0.16f;
	float eyeDiffuseIblScale = 0.82f;
	float eyeNormalScale = 0.30f;
	float eyeWetness = 0.85f;
	float eyeIrisDepth = 0.36f;
	float eyeLimbalStrength = 0.42f;
	float eyeScleraWhiten = 0.42f;
	float eyeCorneaSpecular = 0.90f;
	float eyePupilGuard = 0.70f;
	float eyeLightingNormalBlend = 0.12f;
	float eyeShadowNormalOffset = 0.008f;
	float eyeShadowReceiverBias = 0.0006f;
	float eyeShadowStrength = 0.82f;
	float eyeShadowPcfRadius = 1.20f;
};

struct GltfPreviewMaterialSet {
	Material* fallbackMaterial = nullptr;
	std::vector<Material*> materials;
	std::vector<ID3D12Resource*> sharedTextures;
};

GltfPreviewMaterialSet CreateGltfPreviewMaterialSet(
	ID3D12GraphicsCommandList* cmd,
	const std::vector<CgltfMaterialData>& gltfMaterials,
	const std::vector<CgltfImageData>& gltfImages,
	const std::wstring& modelPath,
	bool doubleSidedFallback,
	const GltfPreviewIblResources& iblResources,
	const GltfPreviewMaterialFactoryConfig& config);
