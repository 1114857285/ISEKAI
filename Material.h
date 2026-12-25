/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#pragma once
#include "utils.h"
#include "Direct3D12.h"
#include "DescriptorAllocator.h"
#include "RenderFrameContext.h"

enum class GpuResourceOwnership {
	Borrowed,
	Owned
};

class Material {
public:
	GPUProgram* mGPUProgram;
	ID3D12PipelineState* mPipelineState;
	ID3D12DescriptorHeap* mDescriptorHeap;
	DescriptorAllocation mDescriptorAllocation;
	GpuResourceHandle mDescriptorHeapHandle;
	GpuResourceOwnership mDescriptorHeapOwnership;
	Vec4UniformBufferData* mVec4s;
	ID3D12Resource* mTextures[28];
	GpuResourceHandle mTextureHandles[28];
	GpuResourceOwnership mTextureOwnership[28];
	GpuResourceHandle mPipelineStateHandle;
	GpuResourceOwnership mPipelineStateOwnership;
	bool mbNeedUpdatePSO, mbEnableDepthTest, mbEnableWriteDepth, mbEnableAlphaBlend;
	// Sealed by the original glTF material factory; derived material variants do not inherit it.
	bool mbIvgOpaqueEarlyDepth = false;
	bool mbIvgOpaquePackedOrm = false;
	D3D12_PRIMITIVE_TOPOLOGY mD3D12_PRIMITIVE_TOPOLOGY;
	D3D12_PRIMITIVE_TOPOLOGY_TYPE mD3D12_PRIMITIVE_TOPOLOGY_TYPE;
	D3D12_CULL_MODE mD3D12_CULL_MODE;
	bool mFrontCounterClockwise;
	bool mbUseStandardPsoDesc;
	StandardPsoDesc mStandardPsoDesc;
	ForwardRenderTargetLayout mPsoTargetLayout = {};
	int mPsoVertexDataSize = 0;
	bool mHasPsoTargetLayout = false;
	static ID3D12RootSignature* mRootSignature;
	ID3D12RootSignature* mRootSignatureOverride = nullptr;
	bool mRequiresRootSignatureOverride = false;
	GpuResourceOwnership mRootSignatureOverrideOwnership = GpuResourceOwnership::Borrowed;
	ID3D12RootSignature* GetRootSignature() const { return mRequiresRootSignatureOverride ? mRootSignatureOverride : (mRootSignatureOverride ? mRootSignatureOverride : mRootSignature); }
	void SetRootSignatureOverride(ID3D12RootSignature* root, GpuResourceOwnership ownership = GpuResourceOwnership::Borrowed);
	Material(LPCWSTR inVSPath, LPCWSTR inFSPath);
	Material(StandardPsoPreset inPreset);
	void EnableDepthTest(bool inEnable);
	void SetDepthWrite(bool inEnable);
	void SetAlphaBlend(bool inEnable);
	void SetVec4(int inIndex, float* v);
	void SetVec4(int inIndex, float x, float y, float z, float w = 0.0f);
	void SetVec4Range(int first,const DirectX::XMFLOAT4* values,std::size_t count);
	void SetCameraWorldPosition(float inX, float inY, float inZ, float inW = 1.0f);
	void SetPrimitiveType(D3D12_PRIMITIVE_TOPOLOGY inD3D12_PRIMITIVE_TOPOLOGY);
	void SetFrontCounterClockwise(bool inFrontCounterClockwise = true);
	void SetCullMode(D3D12_CULL_MODE inD3D12_CULL_MODE);
	void SetTexture(int inIndex, DXGI_FORMAT inFormat, ID3D12Resource* inTexture, int inMipmapLevelNum = 1, GpuResourceOwnership ownership = GpuResourceOwnership::Borrowed);
	void SetTexture(int inIndex, DXGI_FORMAT inFormat, ID3D12Resource* inTexture, GpuResourceOwnership ownership);
	void SetTextureCube(int inIndex, DXGI_FORMAT inFormat, ID3D12Resource* inTexture, int inMipmapLevelNum = 1, GpuResourceOwnership ownership = GpuResourceOwnership::Borrowed);
	void SetTextureCube(int inIndex, DXGI_FORMAT inFormat, ID3D12Resource* inTexture, GpuResourceOwnership ownership);
	void SetTextureView(int index, ID3D12Resource* texture, const D3D12_SHADER_RESOURCE_VIEW_DESC& view,
		GpuResourceOwnership ownership = GpuResourceOwnership::Borrowed);
	int GetTextureSlotCount() const;
	ID3D12Resource* GetTexture(int inIndex) const;
	GpuResourceHandle GetTextureHandle(int inIndex) const;
	GpuResourceOwnership GetTextureOwnership(int inIndex) const;
	ID3D12DescriptorHeap* GetDescriptorHeap() const;
	const DescriptorAllocation& GetDescriptorAllocation() const;
	GpuResourceHandle GetDescriptorHeapHandle() const;
	GpuResourceOwnership GetDescriptorHeapOwnership() const;
	ID3D12PipelineState* GetPipelineState() const;
	GpuResourceHandle GetPipelineStateHandle() const;
	GpuResourceOwnership GetPipelineStateOwnership() const;
	void ReleaseOwnedGpuResources(const char* reason = "Material");
	// Use this for materials whose textures are updated through the setters above.
	void EnableFrameSafeBindings();
	bool PrepareResources();
	bool BindResources(ID3D12GraphicsCommandList* cmd, RenderCommandStateCache* stateCache = nullptr);
	bool Active(ID3D12GraphicsCommandList* inCommandList,int inVertexDataSize, DXGI_FORMAT inColorRTFormat, DXGI_FORMAT inDSRTFormat, RenderCommandStateCache* inStateCache = nullptr, DXGI_FORMAT inIndirectRTFormat = DXGI_FORMAT_UNKNOWN);

private:
	bool RefreshTextureTable();
	void ReleaseDescriptorHeap(const char* reason);
	D3D12_SHADER_RESOURCE_VIEW_DESC mTextureViews[28] = {};
	bool mFrameSafeBindings = false;
	bool mTextureTableDirty = false;
	uint64_t mConstantRecordingSerial = 0;
	D3D12_GPU_VIRTUAL_ADDRESS mConstantSnapshot = 0;
};
