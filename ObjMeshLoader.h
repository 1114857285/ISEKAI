/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#pragma once

#include "PrimitiveMeshFactory.h"

#include <DirectXMath.h>
#include <cstddef>
#include <string>

struct ObjMeshLoadStats {
	size_t sourcePositions = 0;
	size_t sourceTexcoords = 0;
	size_t sourceNormals = 0;
	size_t faceCount = 0;
	size_t triangleCount = 0;
	size_t materialSlotCount = 0;
	size_t collisionPartCount = 0;
	size_t uvOutOfUnitMaterialSlots = 0;
	size_t uvSubrectMaterialSlots = 0;
	size_t clampTextureMaterialSlots = 0;
	DirectX::XMFLOAT4 baseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	std::wstring diffuseTexturePath;
	std::wstring normalTexturePath;
	std::wstring roughnessTexturePath;
	std::wstring metallicTexturePath;
	std::wstring aoTexturePath;
	std::wstring emissiveTexturePath;
	std::string materialName;
	bool hasMaterialColor = false;
	bool hasMaterialLibrary = false;
	bool hasDiffuseTexture = false;
	bool hasNormalTexture = false;
	bool hasRoughnessTexture = false;
	bool hasMetallicTexture = false;
	bool hasAoTexture = false;
	bool hasEmissiveTexture = false;
};

bool LoadObjMeshData(const wchar_t* path, PrimitiveMeshData& outMesh, ObjMeshLoadStats* outStats = nullptr);
