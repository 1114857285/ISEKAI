/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#include "Material.h"
#include "Mesh.h"
#include "UploadManager.h"
#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#ifndef DX12_MATERIAL_PSO_LOG
#define DX12_MATERIAL_PSO_LOG 0
#endif

ID3D12RootSignature* Material::mRootSignature = nullptr;

namespace {
static constexpr int kMaterialTextureSlotCount = 28;

bool IsValidTextureSlot(int index) {
	return index >= 0 && index < kMaterialTextureSlotCount;
}

std::string MakeMaterialReleaseTag(const char* reason, const char* resource) {
	std::string tag = reason && reason[0] != '\0' ? reason : "Material";
	tag += ".";
	tag += resource && resource[0] != '\0' ? resource : "GpuResource";
	return tag;
}

bool TransferTextureOwnershipToAnotherSlot(Material* material, int sourceIndex, ID3D12Resource* texture) {
	if (!material || !texture) {
		return false;
	}
	for (int i = 0; i < kMaterialTextureSlotCount; ++i) {
		if (i == sourceIndex || material->mTextures[i] != texture) {
			continue;
		}
		if (material->mTextureOwnership[i] == GpuResourceOwnership::Borrowed) {
			material->mTextureOwnership[i] = GpuResourceOwnership::Owned;
		}
		return true;
	}
	return false;
}

void RegisterOwnedMaterialTexture(ID3D12Resource* texture, const char* fallbackTag) {
	if (!texture) {
		return;
	}

	GpuResourceRecord record = {};
	if (TryGetGpuResourceRecord(texture, record)) {
		RegisterGpuResource(texture,
			record.category == GpuResourceCategory::Unknown ? GpuResourceCategory::Texture : record.category,
			GpuResourceOwnerKind::FeatureOwned,
			record.byteSize,
			record.tag.empty() ? fallbackTag : record.tag.c_str(),
			record.debugName.empty() ? L"Material Owned Texture" : record.debugName.c_str());
		return;
	}

	RegisterGpuResource(texture,
		GpuResourceCategory::Texture,
		GpuResourceOwnerKind::FeatureOwned,
		0,
		fallbackTag,
		L"Material Owned Texture");
}

void ReleaseOwnedTextureSlot(Material* material, int index) {
	if (!material || !IsValidTextureSlot(index)) {
		return;
	}
	ID3D12Resource* texture = material->mTextures[index];
	if (material->mTextureOwnership[index] == GpuResourceOwnership::Owned && texture &&
		!TransferTextureOwnershipToAnotherSlot(material, index, texture)) {
		ReleaseD3D12ObjectAfterGpuIdle(material->mTextures[index], "MaterialTextureReplace");
	}
	material->mTextures[index] = nullptr;
	material->mTextureHandles[index] = {};
	material->mTextureOwnership[index] = GpuResourceOwnership::Borrowed;
}

void InitializeMaterialDefaults(Material* material) {
	material->mDescriptorAllocation = DescriptorAllocator::AllocateShaderVisible(28,
		D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
		GpuResourceOwnerKind::FeatureOwned,
		"MaterialDescriptorAllocation",
		L"Material Descriptor Allocation");
	material->mDescriptorHeap = material->mDescriptorAllocation.heap;
	if (!material->mDescriptorHeap) {
		material->mDescriptorHeap = CreateDescriptorHeap(28,
			D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
			GpuResourceOwnerKind::FeatureOwned,
			"MaterialDescriptorHeap",
			L"Material Descriptor Heap");
	}
	material->mDescriptorHeapHandle = FindGpuResourceHandle(material->mDescriptorHeap);
	material->mDescriptorHeapOwnership = GpuResourceOwnership::Owned;
	material->mbNeedUpdatePSO = true;
	// Preserve [0,1024), then 768 bounce slots and 512 exact receiver slots.
	static_assert(Vec4UniformBufferData::kCapacityVec4 >= 2304,
		"Material receiver slots must not be silently clamped by uniform storage.");
	static_assert(2304 * sizeof(float) * 4 <= 64 * 1024,
		"Material constants must fit one D3D12 constant buffer.");
	material->mVec4s = new Vec4UniformBufferData(2304);
	material->mVec4s->SetGpuOwnerKind(GpuResourceOwnerKind::FeatureOwned,
		"MaterialVec4UniformBuffer",
		L"Material Vec4 Constant Buffer");
	float defaultBaseColorFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	float defaultMaterialFactors[4] = { 1.0f, 1.0f, 0.0f, 0.0f };
	float defaultEmissiveFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	material->mVec4s->SetVec4(1, defaultBaseColorFactor);
	material->mVec4s->SetVec4(2, defaultMaterialFactors);
	material->mVec4s->SetVec4(3, defaultEmissiveFactor);
	material->mGPUProgram = nullptr;
	material->mD3D12_PRIMITIVE_TOPOLOGY = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
	material->mD3D12_PRIMITIVE_TOPOLOGY_TYPE = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	memset(material->mTextures, 0, sizeof(material->mTextures));
	for (int i = 0; i < kMaterialTextureSlotCount; ++i) {
		material->mTextureHandles[i] = {};
		material->mTextureOwnership[i] = GpuResourceOwnership::Borrowed;
	}
	material->mbEnableDepthTest = true;
	material->mbEnableWriteDepth = true;
	material->mbEnableAlphaBlend = false;
	material->mPipelineState = nullptr;
	material->mPipelineStateHandle = {};
	material->mPipelineStateOwnership = GpuResourceOwnership::Owned;
	material->mFrontCounterClockwise = true;
	material->mD3D12_CULL_MODE = D3D12_CULL_MODE_BACK;
	material->mbUseStandardPsoDesc = false;
	material->mStandardPsoDesc = {
		StandardVertexLayout::StaticPNTTangent,
		D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
		true,
		true,
		false,
		DXGI_FORMAT_R8G8B8A8_UNORM,
		DXGI_FORMAT_D24_UNORM_S8_UINT,
		D3D12_CULL_MODE_BACK,
		true
	};
}

StandardPsoDesc MakeMaterialStandardPsoDesc(const StandardShaderSet& shaderSet) {
	StandardPsoDesc desc = {};
	desc.mVertexLayout = shaderSet.mVertexLayout;
	desc.mTopologyType = shaderSet.mTopologyType;
	desc.mEnableDepthTest = shaderSet.mEnableDepthTest;
	desc.mEnableDepthWrite = shaderSet.mEnableDepthWrite;
	desc.mEnableAlphaBlend = shaderSet.mEnableAlphaBlend;
	desc.mColorRTFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.mDepthFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
	desc.mCullMode = shaderSet.mCullMode;
	desc.mFrontCounterClockwise = shaderSet.mFrontCounterClockwise;
	return desc;
}
}

Material::Material(LPCWSTR inVSPath, LPCWSTR inFSPath) {
	InitializeMaterialDefaults(this);
	mGPUProgram = GPUProgram::GetGPUProgram(inVSPath, inFSPath);
}
Material::Material(StandardPsoPreset inPreset) {
	InitializeMaterialDefaults(this);

	StandardShaderSet shaderSet = {};
	if (!GetStandardShaderSet(inPreset, shaderSet)) {
		GetStandardShaderSet(StandardPsoPreset::MeshPbrIbl, shaderSet);
	}

	mGPUProgram = GPUProgram::GetGPUProgram(shaderSet.mVertexShaderPath, shaderSet.mPixelShaderPath);
	mD3D12_PRIMITIVE_TOPOLOGY_TYPE = shaderSet.mTopologyType;
	mbEnableDepthTest = shaderSet.mEnableDepthTest;
	mbEnableWriteDepth = shaderSet.mEnableDepthWrite;
	mbEnableAlphaBlend = shaderSet.mEnableAlphaBlend;
	mD3D12_CULL_MODE = shaderSet.mCullMode;
	mFrontCounterClockwise = shaderSet.mFrontCounterClockwise;
	mbUseStandardPsoDesc = true;
	mStandardPsoDesc = MakeMaterialStandardPsoDesc(shaderSet);
}
void Material::EnableDepthTest(bool inEnable) {
	mbEnableDepthTest = inEnable;
	mbEnableWriteDepth = inEnable;
	if (mbUseStandardPsoDesc) {
		mStandardPsoDesc.mEnableDepthTest = inEnable;
		mStandardPsoDesc.mEnableDepthWrite = inEnable;
	}
	mbNeedUpdatePSO = true;
}
void Material::SetDepthWrite(bool inEnable) {
	mbEnableWriteDepth = inEnable;
	if (mbUseStandardPsoDesc) {
		mStandardPsoDesc.mEnableDepthWrite = inEnable;
	}
	mbNeedUpdatePSO = true;
}
void Material::SetAlphaBlend(bool inEnable) {
	mbEnableAlphaBlend = inEnable;
	if (mbUseStandardPsoDesc) {
		mStandardPsoDesc.mEnableAlphaBlend = inEnable;
	}
	mbNeedUpdatePSO = true;
}
bool Material::Active(ID3D12GraphicsCommandList* inCommandList, int inVertexDataSize, DXGI_FORMAT inColorRTFormat, DXGI_FORMAT inDSRTFormat, RenderCommandStateCache* inStateCache, DXGI_FORMAT inIndirectRTFormat) {
	if (IsDirect3DDeviceRemoved()) {
		return false;
	}
	ID3D12RootSignature* rootSignature = GetRootSignature();
	if (!inCommandList || !rootSignature) return false;
	const ForwardRenderTargetLayout targetLayout = ForwardRenderTargetLayout::Make(inColorRTFormat, inDSRTFormat, inIndirectRTFormat);
	if (!mHasPsoTargetLayout || mPsoTargetLayout != targetLayout || mPsoVertexDataSize != inVertexDataSize) mbNeedUpdatePSO = true;
	if (mbNeedUpdatePSO) {
		if (mPipelineState != nullptr) {
			const std::string tag = MakeMaterialReleaseTag("MaterialPSORebuild", "PSO");
			if (mPipelineStateOwnership == GpuResourceOwnership::Owned) {
				ReleaseD3D12ObjectAfterGpuIdle(mPipelineState, tag.c_str());
			}
			mPipelineState = nullptr;
			mPipelineStateHandle = {};
			mPipelineStateOwnership = GpuResourceOwnership::Owned;
		}
		if (mGPUProgram == nullptr) {
			return false;
		}
		if (mbUseStandardPsoDesc) {
			StandardPsoDesc desc = mStandardPsoDesc;
			desc.mColorRTFormat = inColorRTFormat;
			desc.mDepthFormat = inDSRTFormat;
			desc.mIndirectRTFormat = inIndirectRTFormat;
			mPipelineState = GenStandardPipelineStateObject(rootSignature, mGPUProgram, desc);
		}
		else if (inVertexDataSize == sizeof(StaticMeshVertexData)) {
			mPipelineState = GenPipelineStateObject(rootSignature, mGPUProgram, mD3D12_PRIMITIVE_TOPOLOGY_TYPE,
				mbEnableDepthTest, mbEnableWriteDepth, inColorRTFormat, mD3D12_CULL_MODE, mFrontCounterClockwise, mbEnableAlphaBlend, inIndirectRTFormat, inDSRTFormat);
		}
		else if (inVertexDataSize == sizeof(SkinedMeshVertexData)) {
			if (DX12_MATERIAL_PSO_LOG) {
				wprintf(L"[Material] Build skinned PSO vertexSize=%d vs='%ls' ps='%ls'\n",
					inVertexDataSize,
					mGPUProgram->mVertexShaderPath.c_str(),
					mGPUProgram->mPixelShaderPath.c_str());
			}
			mPipelineState = GenPipelineStateObject3(rootSignature, mGPUProgram, mD3D12_PRIMITIVE_TOPOLOGY_TYPE,
				mbEnableDepthTest, mbEnableWriteDepth, inColorRTFormat, mD3D12_CULL_MODE, mFrontCounterClockwise, mbEnableAlphaBlend, inIndirectRTFormat, inDSRTFormat);
		}
		else {
			mPipelineState = GenPipelineStateObject2(rootSignature, mGPUProgram, mD3D12_PRIMITIVE_TOPOLOGY_TYPE,
				mbEnableDepthTest, mbEnableWriteDepth, inColorRTFormat, mD3D12_CULL_MODE, mFrontCounterClockwise, mbEnableAlphaBlend, inIndirectRTFormat, inDSRTFormat);
		}
		mPipelineStateHandle = FindGpuResourceHandle(mPipelineState);
		mPipelineStateOwnership = GpuResourceOwnership::Owned;
		mbNeedUpdatePSO = mPipelineState == nullptr;
		mHasPsoTargetLayout = mPipelineState != nullptr;
		if (mPipelineState) {
			mPsoTargetLayout = targetLayout;
			mPsoVertexDataSize = inVertexDataSize;
		}
	}
	if (!mPipelineState) return false;
	if (inStateCache) {
		inStateCache->SetPrimitiveTopology(inCommandList, mD3D12_PRIMITIVE_TOPOLOGY);
		inStateCache->SetPipelineState(inCommandList, mPipelineState);
		inStateCache->SetRootSignature(inCommandList, rootSignature);
	} else {
		inCommandList->IASetPrimitiveTopology(mD3D12_PRIMITIVE_TOPOLOGY);
		inCommandList->SetPipelineState(mPipelineState);
		inCommandList->SetGraphicsRootSignature(rootSignature);
	}
	return BindResources(inCommandList, inStateCache);
}

void Material::EnableFrameSafeBindings() {
	if (mFrameSafeBindings) return;
	mFrameSafeBindings = true;
	mTextureTableDirty = true;
}

bool Material::PrepareResources() {
	if (!mVec4s) return false;
	if (mFrameSafeBindings) {
		if (!RefreshTextureTable()) return false;
		const auto serial = GetD3D12CommandRecordingSerial();
		if (!serial || serial != mConstantRecordingSerial || mVec4s->mbNeedSyncData) {
			mConstantSnapshot = UploadManager::UploadTransientConstants(mVec4s->mData, mVec4s->mByteSize);
			if (!mConstantSnapshot) {
				std::fprintf(stderr, "[Material] Frame constants could not be uploaded.\n");
				return false;
			}
			mConstantRecordingSerial = serial;
			mVec4s->mbNeedSyncData = false;
			mVec4s->mDirtyByteSize = 0;
		}
		return mDescriptorHeap && mConstantSnapshot;
	}
	mVec4s->UpdateGPUData();
	return mDescriptorHeap && mVec4s->mResource && mVec4s->mResource->GetGPUVirtualAddress();
}

bool Material::BindResources(ID3D12GraphicsCommandList* cmd, RenderCommandStateCache* stateCache) {
	if (!cmd || !PrepareResources()) return false;
	const auto constants = mFrameSafeBindings ? mConstantSnapshot : mVec4s->mResource->GetGPUVirtualAddress();
	const auto table = mDescriptorAllocation.IsValid() ? mDescriptorAllocation.GpuHandle()
		: mDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
	if (stateCache) {
		stateCache->SetDescriptorHeap(cmd, mDescriptorHeap);
		stateCache->SetRootConstantBufferView(cmd, 3, constants);
		stateCache->SetRootDescriptorTable(cmd, 4, table);
	} else {
		ID3D12DescriptorHeap* heaps[] = {mDescriptorHeap};
		cmd->SetDescriptorHeaps(_countof(heaps), heaps);
		cmd->SetGraphicsRootConstantBufferView(3, constants);
		cmd->SetGraphicsRootDescriptorTable(4, table);
	}
	return true;
}

bool Material::RefreshTextureTable() {
	if (!mTextureTableDirty && mDescriptorHeap) return true;
	auto* device = GetDirect3DDevice();
	if (!device) return false;
	auto table = DescriptorAllocator::AllocateShaderVisible(kMaterialTextureSlotCount, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
		GpuResourceOwnerKind::FeatureOwned, "MaterialDescriptorAllocation", L"Material Descriptor Allocation");
	if (!table.IsValid()) {
		std::fprintf(stderr, "[Material] Texture table could not be allocated.\n");
		return false;
	}
	D3D12_SHADER_RESOURCE_VIEW_DESC unused = {};
	unused.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	unused.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	unused.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	unused.Texture2D.MipLevels = 1;
	for (UINT index = 0; index < kMaterialTextureSlotCount; ++index) {
		const auto& description = mTextureViews[index];
		const auto* view = description.ViewDimension == D3D12_SRV_DIMENSION_UNKNOWN ? &unused : &description;
		device->CreateShaderResourceView(mTextures[index], view, table.CpuHandle(index));
	}
	ReleaseDescriptorHeap("Material.TextureTableReplaced");
	mDescriptorAllocation = std::move(table);
	mDescriptorHeap = mDescriptorAllocation.heap;
	mDescriptorHeapHandle = mDescriptorAllocation.heapHandle;
	mDescriptorHeapOwnership = GpuResourceOwnership::Owned;
	mTextureTableDirty = false;
	return true;
}
void Material::SetRootSignatureOverride(ID3D12RootSignature* root, GpuResourceOwnership ownership) {
	if (root != mRootSignatureOverride && mRootSignatureOverride && mRootSignatureOverrideOwnership == GpuResourceOwnership::Owned) {
		ReleaseD3D12ObjectAfterGpuIdle(mRootSignatureOverride, "Material.RootSignatureOverrideReplace");
	}
	mRootSignatureOverride = root;
	mRootSignatureOverrideOwnership = ownership;
	mbNeedUpdatePSO = true;
}
void Material::SetVec4(int inIndex, float* inVec4) {
	mVec4s->SetVec4(inIndex, inVec4);
}
void Material::SetVec4(int inIndex, float x, float y, float z, float w) {
	float v[4];
	v[0] = x;
	v[1] = y;
	v[2] = z;
	v[3] = w;
	SetVec4(inIndex, v);
}
void Material::SetVec4Range(int first,const DirectX::XMFLOAT4* values,std::size_t count) {
	static_assert(sizeof(DirectX::XMFLOAT4)==4*sizeof(float));
	mVec4s->SetVec4Range(first,values,count);
}
void Material::SetCameraWorldPosition(float inX, float inY, float inZ, float inW /* = 1.0f */) {
	SetVec4(0, inX, inY, inZ, inW);
}
void Material::SetPrimitiveType(D3D12_PRIMITIVE_TOPOLOGY inD3D12_PRIMITIVE_TOPOLOGY) {
	mD3D12_PRIMITIVE_TOPOLOGY = inD3D12_PRIMITIVE_TOPOLOGY;
	if (inD3D12_PRIMITIVE_TOPOLOGY == D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST ||
		inD3D12_PRIMITIVE_TOPOLOGY == D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP) {
		mD3D12_PRIMITIVE_TOPOLOGY_TYPE = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	}
	else if (inD3D12_PRIMITIVE_TOPOLOGY == D3D_PRIMITIVE_TOPOLOGY_LINELIST ||
		inD3D12_PRIMITIVE_TOPOLOGY == D3D_PRIMITIVE_TOPOLOGY_LINESTRIP) {
		mD3D12_PRIMITIVE_TOPOLOGY_TYPE = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
	}
	else if (inD3D12_PRIMITIVE_TOPOLOGY == D3D_PRIMITIVE_TOPOLOGY_POINTLIST) {
		mD3D12_PRIMITIVE_TOPOLOGY_TYPE = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
	}
	else {
		//
	}
	if (mbUseStandardPsoDesc) {
		mStandardPsoDesc.mTopologyType = mD3D12_PRIMITIVE_TOPOLOGY_TYPE;
	}
	mbNeedUpdatePSO = true;
}
void Material::SetFrontCounterClockwise(bool inFrontCounterClockwise /* = true */) {
	mFrontCounterClockwise = inFrontCounterClockwise;
	if (mbUseStandardPsoDesc) {
		mStandardPsoDesc.mFrontCounterClockwise = inFrontCounterClockwise;
	}
	mbNeedUpdatePSO = true;
}
void Material::SetCullMode(D3D12_CULL_MODE inD3D12_CULL_MODE) {
	mD3D12_CULL_MODE = inD3D12_CULL_MODE;
	if (mbUseStandardPsoDesc) {
		mStandardPsoDesc.mCullMode = inD3D12_CULL_MODE;
	}
	mbNeedUpdatePSO = true;
}
void Material::SetTexture(int inIndex, DXGI_FORMAT inFormat, ID3D12Resource* inTexture, int inMipmapLevelNum, GpuResourceOwnership ownership) {
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Format = inFormat;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Texture2D.MipLevels = inMipmapLevelNum;
	SetTextureView(inIndex, inTexture, srvDesc, ownership);
}
void Material::SetTexture(int inIndex, DXGI_FORMAT inFormat, ID3D12Resource* inTexture, GpuResourceOwnership ownership) {
	SetTexture(inIndex, inFormat, inTexture, 1, ownership);
}
void Material::SetTextureCube(int inIndex, DXGI_FORMAT inFormat, ID3D12Resource* inTexture, int inMipmapLevelNum, GpuResourceOwnership ownership) {
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Format = inFormat;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
	srvDesc.TextureCube.MostDetailedMip = 0;
	srvDesc.TextureCube.MipLevels = inMipmapLevelNum;
	srvDesc.TextureCube.ResourceMinLODClamp = 0.0f;
	SetTextureView(inIndex, inTexture, srvDesc, ownership);
}
void Material::SetTextureCube(int inIndex, DXGI_FORMAT inFormat, ID3D12Resource* inTexture, GpuResourceOwnership ownership) {
	SetTextureCube(inIndex, inFormat, inTexture, 1, ownership);
}


void Material::SetTextureView(int index, ID3D12Resource* texture, const D3D12_SHADER_RESOURCE_VIEW_DESC& view,
	GpuResourceOwnership ownership) {
	if (!IsValidTextureSlot(index)) return;
	auto desc = view;
	if (!texture && desc.Format == DXGI_FORMAT_UNKNOWN) desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	const auto handle = FindGpuResourceHandle(texture);
	const bool changed = mTextures[index] != texture || mTextureHandles[index].id != handle.id ||
		std::memcmp(&mTextureViews[index], &desc, sizeof(desc)) != 0;
	if (mFrameSafeBindings && !changed && mTextureOwnership[index] == ownership) return;
	if (mTextures[index] != texture) ReleaseOwnedTextureSlot(this, index);
	mTextureViews[index] = desc;
	mTextures[index] = texture;
	mTextureHandles[index] = handle;
	mTextureOwnership[index] = ownership;
	if (texture && ownership == GpuResourceOwnership::Owned) {
		RegisterOwnedMaterialTexture(texture, desc.ViewDimension == D3D12_SRV_DIMENSION_TEXTURECUBE
			? "MaterialOwnedTextureCube" : "MaterialOwnedTexture2D");
		mTextureHandles[index] = FindGpuResourceHandle(texture);
	}
	if (mFrameSafeBindings) {
		mTextureTableDirty |= changed;
		return;
	}
	auto* device = GetDirect3DDevice();
	if (!texture || !device || !mDescriptorHeap) return;
	auto srv = mDescriptorAllocation.IsValid() ? mDescriptorAllocation.CpuHandle(static_cast<UINT>(index))
		: mDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	if (!mDescriptorAllocation.IsValid()) {
		srv.ptr += static_cast<SIZE_T>(index) * device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	}
	device->CreateShaderResourceView(texture, &desc, srv);
}

int Material::GetTextureSlotCount() const {
	return kMaterialTextureSlotCount;
}

ID3D12Resource* Material::GetTexture(int inIndex) const {
	return IsValidTextureSlot(inIndex) ? mTextures[inIndex] : nullptr;
}

GpuResourceHandle Material::GetTextureHandle(int inIndex) const {
	return IsValidTextureSlot(inIndex) ? mTextureHandles[inIndex] : GpuResourceHandle{};
}

GpuResourceOwnership Material::GetTextureOwnership(int inIndex) const {
	return IsValidTextureSlot(inIndex) ? mTextureOwnership[inIndex] : GpuResourceOwnership::Borrowed;
}

ID3D12DescriptorHeap* Material::GetDescriptorHeap() const {
	return mDescriptorHeap;
}

const DescriptorAllocation& Material::GetDescriptorAllocation() const {
	return mDescriptorAllocation;
}

GpuResourceHandle Material::GetDescriptorHeapHandle() const {
	return mDescriptorHeapHandle;
}

GpuResourceOwnership Material::GetDescriptorHeapOwnership() const {
	return mDescriptorHeapOwnership;
}

ID3D12PipelineState* Material::GetPipelineState() const {
	return mPipelineState;
}

GpuResourceHandle Material::GetPipelineStateHandle() const {
	return mPipelineStateHandle;
}

GpuResourceOwnership Material::GetPipelineStateOwnership() const {
	return mPipelineStateOwnership;
}

void Material::ReleaseOwnedGpuResources(const char* reason) {
	if (mRootSignatureOverride && mRootSignatureOverrideOwnership == GpuResourceOwnership::Owned) {
		ReleaseD3D12ObjectAfterGpuIdle(mRootSignatureOverride, "Material.RootSignatureOverride");
	}
	mRootSignatureOverride = nullptr;
	mRootSignatureOverrideOwnership = GpuResourceOwnership::Borrowed;
	std::vector<ID3D12Resource*> releasedTextures;
	for (int i = 0; i < kMaterialTextureSlotCount; ++i) {
		ID3D12Resource* texture = mTextures[i];
		if (mTextureOwnership[i] == GpuResourceOwnership::Owned && texture &&
			std::find(releasedTextures.begin(), releasedTextures.end(), texture) == releasedTextures.end()) {
			const std::string tag = MakeMaterialReleaseTag(reason, "Texture");
			ReleaseD3D12ObjectAfterGpuIdle(texture, tag.c_str());
			releasedTextures.push_back(texture);
		}
		mTextures[i] = nullptr;
		mTextureHandles[i] = {};
		mTextureOwnership[i] = GpuResourceOwnership::Borrowed;
	}

	if (mPipelineState) {
		const std::string tag = MakeMaterialReleaseTag(reason, "PSO");
		if (mPipelineStateOwnership == GpuResourceOwnership::Owned) {
			ReleaseD3D12ObjectAfterGpuIdle(mPipelineState, tag.c_str());
		}
		mPipelineState = nullptr;
		mPipelineStateHandle = {};
		mPipelineStateOwnership = GpuResourceOwnership::Owned;
	}

	const std::string tag = MakeMaterialReleaseTag(reason, "DescriptorHeap");
	ReleaseDescriptorHeap(tag.c_str());
	mConstantRecordingSerial = 0;
	mConstantSnapshot = 0;
}

void Material::ReleaseDescriptorHeap(const char* reason) {
	if (mDescriptorHeap && mDescriptorHeapOwnership == GpuResourceOwnership::Owned) {
		if (mDescriptorAllocation.IsValid() && mDescriptorAllocation.heap == mDescriptorHeap) {
			DescriptorAllocator::Release(mDescriptorAllocation, reason);
		} else {
			ReleaseD3D12ObjectAfterGpuIdle(mDescriptorHeap, reason);
		}
	}
	mDescriptorAllocation = {};
	mDescriptorHeap = nullptr;
	mDescriptorHeapHandle = {};
	mDescriptorHeapOwnership = GpuResourceOwnership::Borrowed;
}
