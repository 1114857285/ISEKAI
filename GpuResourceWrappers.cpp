/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "GpuResourceWrappers.h"

namespace {
bool IsWrapperOwnerManaged(GpuResourceOwnerKind owner) {
	return owner == GpuResourceOwnerKind::SceneOwned ||
		owner == GpuResourceOwnerKind::FeatureOwned ||
		owner == GpuResourceOwnerKind::Temporary;
}
}

GpuResourceRefBase::GpuResourceRefBase()
	: mObject(nullptr)
	, mHandle({})
	, mCategory(GpuResourceCategory::Unknown)
	, mOwnerKind(GpuResourceOwnerKind::Unknown)
	, mOwned(false) {
}

void GpuResourceRefBase::Attach(IUnknown* object,
	GpuResourceCategory category,
	GpuResourceOwnerKind owner,
	bool owned,
	UINT64 byteSize,
	const char* tag,
	const wchar_t* debugName) {
	ReleaseOwnedGpuResources("GpuResourceRef.Attach.Replace");
	mObject = object;
	mCategory = category;
	mOwnerKind = owner;
	mOwned = owned;
	mTag = tag ? tag : "";
	mDebugName = debugName ? debugName : L"";
	if (mObject) {
		mHandle = RegisterGpuResource(mObject,
			mCategory,
			mOwnerKind,
			byteSize,
			mTag.empty() ? nullptr : mTag.c_str(),
			mDebugName.empty() ? nullptr : mDebugName.c_str());
	}
}

IUnknown* GpuResourceRefBase::Detach() {
	IUnknown* object = mObject;
	Clear();
	return object;
}

void GpuResourceRefBase::ReleaseOwnedGpuResources(const char* reason) {
	if (mObject && mOwned && IsWrapperOwnerManaged(mOwnerKind)) {
		ReleaseD3D12ObjectAfterGpuIdle(mObject, reason ? reason : "GpuResourceRef");
	}
	Clear();
}

IUnknown* GpuResourceRefBase::GetObject() const {
	return mObject;
}

GpuResourceHandle GpuResourceRefBase::GetHandle() const {
	return mHandle;
}

GpuResourceOwnerKind GpuResourceRefBase::GetOwnerKind() const {
	return mOwnerKind;
}

bool GpuResourceRefBase::IsOwned() const {
	return mOwned;
}

void GpuResourceRefBase::Clear() {
	mObject = nullptr;
	mHandle = {};
	mCategory = GpuResourceCategory::Unknown;
	mOwnerKind = GpuResourceOwnerKind::Unknown;
	mOwned = false;
	mTag.clear();
	mDebugName.clear();
}

void GpuBuffer::Attach(ID3D12Resource* resource,
	GpuResourceOwnerKind owner,
	bool owned,
	UINT64 byteSize,
	const char* tag,
	const wchar_t* debugName) {
	GpuResourceRefBase::Attach(resource,
		GpuResourceCategory::Buffer,
		owner,
		owned,
		byteSize,
		tag,
		debugName);
}

ID3D12Resource* GpuBuffer::Get() const {
	return static_cast<ID3D12Resource*>(mObject);
}

void GpuTexture::Attach(ID3D12Resource* resource,
	GpuResourceOwnerKind owner,
	bool owned,
	UINT64 byteSize,
	const char* tag,
	const wchar_t* debugName) {
	GpuResourceRefBase::Attach(resource,
		GpuResourceCategory::Texture,
		owner,
		owned,
		byteSize,
		tag,
		debugName);
}

ID3D12Resource* GpuTexture::Get() const {
	return static_cast<ID3D12Resource*>(mObject);
}

void GpuPipelineStateRef::Attach(ID3D12PipelineState* pipelineState,
	GpuResourceOwnerKind owner,
	bool owned,
	const char* tag,
	const wchar_t* debugName) {
	GpuResourceRefBase::Attach(pipelineState,
		GpuResourceCategory::PipelineState,
		owner,
		owned,
		0,
		tag,
		debugName);
}

ID3D12PipelineState* GpuPipelineStateRef::Get() const {
	return static_cast<ID3D12PipelineState*>(mObject);
}

void GpuDescriptorHeapRef::Attach(ID3D12DescriptorHeap* heap,
	const GpuDescriptorHeapDesc& desc,
	bool owned) {
	ReleaseOwnedGpuResources("GpuDescriptorHeapRef.Attach.Replace");
	mObject = heap;
	mCategory = GpuResourceCategory::DescriptorHeap;
	mOwnerKind = desc.owner;
	mOwned = owned;
	mTag = desc.tag ? desc.tag : "";
	mDebugName = desc.debugName ? desc.debugName : L"";
	if (heap) {
		mHandle = RegisterDescriptorHeap(heap, desc);
	}
}

ID3D12DescriptorHeap* GpuDescriptorHeapRef::Get() const {
	return static_cast<ID3D12DescriptorHeap*>(mObject);
}
