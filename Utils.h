/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#pragma once

#include <windows.h>
#include <wincodec.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <D3Dcompiler.h>
#include <DirectXMath.h>
#include <stdio.h>
#include <string>
#include <unordered_map>
#include <vector>
#include "GpuResourceManager.h"
#define SAFE_RELEASE(p) { if ( (p) ) { (p)->Release(); (p) = 0; } }
extern "C" {
#include "stbi/stb_image.h"
}
struct SubMesh {
	unsigned int* mIndexes;
	int mIndexCount;
};
struct Mat4UniformBufferData {
	int mMat4Count;
	bool mbNeedSyncData;
	ID3D12Resource* mResource;
	GpuResourceHandle mResourceHandle;
	GpuResourceOwnerKind mGpuOwnerKind;
	UINT64 mByteSize;
	UINT64 mDirtyByteSize;
	std::string mDebugTag;
	std::wstring mDebugName;
	float mData[16384];
	Mat4UniformBufferData(int inMat4Count);
	void SetGpuOwnerKind(GpuResourceOwnerKind owner, const char* tag = nullptr, const wchar_t* debugName = nullptr);
	GpuResourceOwnerKind GetGpuOwnerKind() const;
	GpuResourceHandle GetResourceHandle() const;
	void SetMat4(int inIndex, const void* inMat4);
	void UpdateGPUData();
	void ReleaseOwnedGpuResources(const char* reason = "Mat4UniformBuffer");
};
struct Vec4UniformBufferData {
	static constexpr int kCapacityVec4 = 2304;
	static_assert(kCapacityVec4 * sizeof(float) * 4 <= 65536, "D3D12 constant-buffer limit");
	int mVec4Count;
	bool mbNeedSyncData;
	float mData[kCapacityVec4 * 4];
	ID3D12Resource* mResource;
	GpuResourceHandle mResourceHandle;
	GpuResourceOwnerKind mGpuOwnerKind;
	UINT64 mByteSize;
	UINT64 mDirtyByteSize;
	std::string mDebugTag;
	std::wstring mDebugName;
	Vec4UniformBufferData(int inVec4Count);
	void SetGpuOwnerKind(GpuResourceOwnerKind owner, const char* tag = nullptr, const wchar_t* debugName = nullptr);
	GpuResourceOwnerKind GetGpuOwnerKind() const;
	GpuResourceHandle GetResourceHandle() const;
	void SetVec4(int inIndex, float* inVec4);
	void SetVec4Range(int first,const void* values,std::size_t count);
	void UpdateGPUData();
	void ReleaseOwnedGpuResources(const char* reason = "Vec4UniformBuffer");
};
struct ImageData {
	DXGI_FORMAT mDXGI_FORMAT;
	int mImageWidth,mImageHeight;
	int mBPP;
	int mBPR;
	BYTE* mPixelData;
	int mPixelDataLen;
};
DXGI_FORMAT GetDXGIFormatFromWICFormat(WICPixelFormatGUID& wicFormatGUID);
WICPixelFormatGUID GetConvertToWICFormat(WICPixelFormatGUID& wicFormatGUID);
int GetDXGIFormatBitsPerPixel(DXGI_FORMAT& dxgiFormat);
ImageData* LoadImageDataFromFile(LPCWSTR filename);
ImageData* LoadImageDataFromMemory(const void* data, int dataLen);
