/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"
#include "GpuResourceManager.h"

#include <string>

class GpuResourceRefBase {
public:
	GpuResourceRefBase();

	void Attach(IUnknown* object,
		GpuResourceCategory category,
		GpuResourceOwnerKind owner,
		bool owned,
		UINT64 byteSize = 0,
		const char* tag = nullptr,
		const wchar_t* debugName = nullptr);
	IUnknown* Detach();
	void ReleaseOwnedGpuResources(const char* reason = "GpuResourceRef");

	IUnknown* GetObject() const;
	GpuResourceHandle GetHandle() const;
	GpuResourceOwnerKind GetOwnerKind() const;
	bool IsOwned() const;

protected:
	void Clear();

	IUnknown* mObject;
	GpuResourceHandle mHandle;
	GpuResourceCategory mCategory;
	GpuResourceOwnerKind mOwnerKind;
	bool mOwned;
	std::string mTag;
	std::wstring mDebugName;
};

class GpuBuffer : public GpuResourceRefBase {
public:
	void Attach(ID3D12Resource* resource,
		GpuResourceOwnerKind owner,
		bool owned,
		UINT64 byteSize = 0,
		const char* tag = "GpuBuffer",
		const wchar_t* debugName = L"GPU Buffer");
	ID3D12Resource* Get() const;
};

class GpuTexture : public GpuResourceRefBase {
public:
	void Attach(ID3D12Resource* resource,
		GpuResourceOwnerKind owner,
		bool owned,
		UINT64 byteSize = 0,
		const char* tag = "GpuTexture",
		const wchar_t* debugName = L"GPU Texture");
	ID3D12Resource* Get() const;
};

class GpuPipelineStateRef : public GpuResourceRefBase {
public:
	void Attach(ID3D12PipelineState* pipelineState,
		GpuResourceOwnerKind owner,
		bool owned,
		const char* tag = "GpuPipelineState",
		const wchar_t* debugName = L"GPU Pipeline State");
	ID3D12PipelineState* Get() const;
};

class GpuDescriptorHeapRef : public GpuResourceRefBase {
public:
	void Attach(ID3D12DescriptorHeap* heap,
		const GpuDescriptorHeapDesc& desc,
		bool owned);
	ID3D12DescriptorHeap* Get() const;
};
