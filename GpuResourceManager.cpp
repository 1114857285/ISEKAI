/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "GpuResourceManager.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

struct RetiredGpuObject {
	IUnknown* object;
	UINT64 resourceId;
	UINT64 fenceValue;
	std::string tag;
};

struct RegisteredGpuObject {
	UINT64 id;
	IUnknown* object;
	GpuResourceCategory category;
	GpuResourceOwnerKind owner;
	UINT64 byteSize;
	std::string tag;
	std::wstring debugName;
	bool retiring;
	UINT64 retireFenceValue;
	std::string retireTag;
	bool hasDescriptorHeapDesc;
	D3D12_DESCRIPTOR_HEAP_TYPE descriptorHeapType;
	UINT descriptorCount;
	D3D12_DESCRIPTOR_HEAP_FLAGS descriptorFlags;
};

namespace {
std::vector<RetiredGpuObject> gRetiredGpuObjects;
std::vector<RegisteredGpuObject> gRegisteredGpuObjects;
UINT64 gRetiredGpuObjectsEnqueued = 0;
UINT64 gRetiredGpuObjectsReleased = 0;
UINT64 gRetiredGpuObjectsForced = 0;
UINT64 gRetiredGpuObjectsDuplicateRetires = 0;
UINT64 gNextGpuResourceId = 1;

const char* ToString(GpuResourceCategory category) {
	switch (category) {
	case GpuResourceCategory::Buffer:
		return "Buffer";
	case GpuResourceCategory::UploadBuffer:
		return "UploadBuffer";
	case GpuResourceCategory::Texture:
		return "Texture";
	case GpuResourceCategory::RenderTarget:
		return "RenderTarget";
	case GpuResourceCategory::DepthStencil:
		return "DepthStencil";
	case GpuResourceCategory::ConstantBuffer:
		return "ConstantBuffer";
	case GpuResourceCategory::DescriptorHeap:
		return "DescriptorHeap";
	case GpuResourceCategory::PipelineState:
		return "PipelineState";
	case GpuResourceCategory::SwapChainBuffer:
		return "SwapChainBuffer";
	case GpuResourceCategory::GlobalObject:
		return "GlobalObject";
	default:
		return "Unknown";
	}
}

const char* ToString(GpuResourceOwnerKind owner) {
	switch (owner) {
	case GpuResourceOwnerKind::Borrowed:
		return "Borrowed";
	case GpuResourceOwnerKind::SceneOwned:
		return "SceneOwned";
	case GpuResourceOwnerKind::FeatureOwned:
		return "FeatureOwned";
	case GpuResourceOwnerKind::Temporary:
		return "Temporary";
	case GpuResourceOwnerKind::Global:
		return "Global";
	default:
		return "Unknown";
	}
}

const char* ToString(D3D12_DESCRIPTOR_HEAP_TYPE type) {
	switch (type) {
	case D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV:
		return "CBV_SRV_UAV";
	case D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER:
		return "Sampler";
	case D3D12_DESCRIPTOR_HEAP_TYPE_RTV:
		return "RTV";
	case D3D12_DESCRIPTOR_HEAP_TYPE_DSV:
		return "DSV";
	default:
		return "Unknown";
	}
}

std::vector<RegisteredGpuObject>::iterator FindRegisteredGpuObject(IUnknown* object) {
	return std::find_if(gRegisteredGpuObjects.begin(), gRegisteredGpuObjects.end(),
		[object](const RegisteredGpuObject& registered) {
			return registered.object == object;
		});
}

std::vector<RegisteredGpuObject>::const_iterator FindRegisteredGpuObjectConst(IUnknown* object) {
	return std::find_if(gRegisteredGpuObjects.begin(), gRegisteredGpuObjects.end(),
		[object](const RegisteredGpuObject& registered) {
			return registered.object == object;
		});
}

std::vector<RegisteredGpuObject>::const_iterator FindRegisteredGpuObjectByHandle(GpuResourceHandle handle) {
	if (!handle.IsValid()) {
		return gRegisteredGpuObjects.end();
	}
	return std::find_if(gRegisteredGpuObjects.begin(), gRegisteredGpuObjects.end(),
		[handle](const RegisteredGpuObject& registered) {
			return registered.id == handle.id && registered.object == handle.object;
		});
}

GpuResourceHandle MakeHandle(const RegisteredGpuObject& registered) {
	GpuResourceHandle handle = {};
	handle.id = registered.id;
	handle.object = registered.object;
	return handle;
}

GpuResourceRecord MakeRecord(const RegisteredGpuObject& registered) {
	GpuResourceRecord record = {};
	record.handle = MakeHandle(registered);
	record.category = registered.category;
	record.owner = registered.owner;
	record.byteSize = registered.byteSize;
	record.tag = registered.tag;
	record.debugName = registered.debugName;
	record.retiring = registered.retiring;
	record.retireFenceValue = registered.retireFenceValue;
	record.retireTag = registered.retireTag;
	record.hasDescriptorHeapDesc = registered.hasDescriptorHeapDesc;
	record.descriptorHeapType = registered.descriptorHeapType;
	record.descriptorCount = registered.descriptorCount;
	record.descriptorFlags = registered.descriptorFlags;
	return record;
}

UINT64 GetRegisteredGpuResourceId(IUnknown* object) {
	const auto it = FindRegisteredGpuObject(object);
	return it != gRegisteredGpuObjects.end() ? it->id : 0;
}

std::wstring MakeWideDebugLabel(const char* tag) {
	std::wstring result;
	if (!tag) {
		return result;
	}
	while (*tag) {
		result.push_back(static_cast<unsigned char>(*tag));
		++tag;
	}
	return result;
}

std::wstring MakeDebugNameWithGpuId(const char* tag, const wchar_t* debugName, UINT64 id) {
	std::wstring result = debugName && debugName[0] != L'\0' ? debugName : MakeWideDebugLabel(tag);
	if (result.empty() || id == 0) {
		return result;
	}
	if (result.find(L"[gpuId=") == std::wstring::npos) {
		result += L" [gpuId=";
		result += std::to_wstring(id);
		result += L"]";
	}
	return result;
}

void ApplyD3D12DebugName(IUnknown* object, const std::wstring& debugName) {
	if (!object || debugName.empty()) {
		return;
	}

	ID3D12Object* d3d12Object = nullptr;
	if (SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(&d3d12Object))) && d3d12Object) {
		d3d12Object->SetName(debugName.c_str());
		// This releases only the temporary QueryInterface reference used for
		// tooling metadata. It does not release the registered GPU resource.
		d3d12Object->Release();
	}
}

void MarkRegisteredObjectRetiring(IUnknown* object, UINT64 fenceValue, const char* tag) {
	auto it = FindRegisteredGpuObject(object);
	if (it == gRegisteredGpuObjects.end()) {
		RegisterGpuResource(object,
			GpuResourceCategory::Unknown,
			GpuResourceOwnerKind::Unknown,
			0,
			tag,
			nullptr);
		it = FindRegisteredGpuObject(object);
	}
	if (it == gRegisteredGpuObjects.end()) {
		return;
	}
	const bool shouldUpdateTag = !it->retiring || fenceValue >= it->retireFenceValue;
	it->retiring = true;
	if (fenceValue > it->retireFenceValue) {
		it->retireFenceValue = fenceValue;
	}
	if (shouldUpdateTag) {
		it->retireTag = tag ? tag : "";
	}
}

bool IsGpuLifetimeLogEnabled() {
	static bool initialized = false;
	static bool enabled = false;
	if (!initialized) {
		initialized = true;
		char value[16] = {};
		const DWORD length = GetEnvironmentVariableA("DX12_GPU_LIFETIME_LOG", value, static_cast<DWORD>(sizeof(value)));
		enabled = length > 0 && value[0] != '\0' && value[0] != '0';
	}
	return enabled;
}

bool ShouldListBefore(const RegisteredGpuObject& a, const RegisteredGpuObject& b) {
	if (a.retiring != b.retiring) {
		return a.retiring && !b.retiring;
	}
	if (a.retiring && b.retiring && a.retireFenceValue != b.retireFenceValue) {
		return a.retireFenceValue < b.retireFenceValue;
	}
	if (a.byteSize != b.byteSize) {
		return a.byteSize > b.byteSize;
	}
	if (a.id != b.id) {
		return a.id < b.id;
	}
	return a.object < b.object;
}

bool IsExpectedShutdownRemainder(GpuResourceOwnerKind owner) {
	return owner == GpuResourceOwnerKind::Global ||
		owner == GpuResourceOwnerKind::Borrowed;
}

size_t DescriptorHeapTypeIndex(D3D12_DESCRIPTOR_HEAP_TYPE type) {
	switch (type) {
	case D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV:
		return 0;
	case D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER:
		return 1;
	case D3D12_DESCRIPTOR_HEAP_TYPE_RTV:
		return 2;
	case D3D12_DESCRIPTOR_HEAP_TYPE_DSV:
		return 3;
	default:
		return 4;
	}
}

const char* DescriptorHeapTypeAuditName(size_t typeIndex) {
	switch (typeIndex) {
	case 0:
		return "CBV_SRV_UAV";
	case 1:
		return "Sampler";
	case 2:
		return "RTV";
	case 3:
		return "DSV";
	default:
		return "Unknown";
	}
}

bool IsDescriptorMigrationCandidate(const RegisteredGpuObject& registered) {
	if (registered.category != GpuResourceCategory::DescriptorHeap ||
		!registered.hasDescriptorHeapDesc) {
		return false;
	}
	return registered.owner == GpuResourceOwnerKind::FeatureOwned ||
		registered.owner == GpuResourceOwnerKind::Temporary;
}

bool IsDescriptorSharedOrGlobal(const RegisteredGpuObject& registered) {
	return registered.owner == GpuResourceOwnerKind::Global ||
		registered.owner == GpuResourceOwnerKind::Borrowed;
}

bool ShouldListDescriptorHeapBefore(const RegisteredGpuObject& a, const RegisteredGpuObject& b) {
	if (a.hasDescriptorHeapDesc != b.hasDescriptorHeapDesc) {
		return !a.hasDescriptorHeapDesc && b.hasDescriptorHeapDesc;
	}
	if (a.owner != b.owner) {
		if (a.owner == GpuResourceOwnerKind::Unknown) {
			return true;
		}
		if (b.owner == GpuResourceOwnerKind::Unknown) {
			return false;
		}
	}
	if (a.descriptorCount != b.descriptorCount) {
		return a.descriptorCount > b.descriptorCount;
	}
	if (a.id != b.id) {
		return a.id < b.id;
	}
	return a.object < b.object;
}
}

GpuResourceHandle RegisterGpuResource(IUnknown* object,
	GpuResourceCategory category,
	GpuResourceOwnerKind owner,
	UINT64 byteSize,
	const char* tag,
	const wchar_t* debugName) {
	if (!object) {
		return {};
	}
	auto it = FindRegisteredGpuObject(object);
	if (it == gRegisteredGpuObjects.end()) {
		RegisteredGpuObject registered = {};
		registered.id = gNextGpuResourceId++;
		registered.object = object;
		registered.category = category;
		registered.owner = owner;
		registered.byteSize = byteSize;
		registered.tag = tag ? tag : "";
		registered.debugName = MakeDebugNameWithGpuId(tag, debugName, registered.id);
		registered.retiring = false;
		registered.retireFenceValue = 0;
		registered.hasDescriptorHeapDesc = false;
		registered.descriptorHeapType = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		registered.descriptorCount = 0;
		registered.descriptorFlags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
		ApplyD3D12DebugName(object, registered.debugName);
		gRegisteredGpuObjects.push_back(registered);
		return MakeHandle(gRegisteredGpuObjects.back());
	}
	it->category = category;
	it->owner = owner;
	it->byteSize = byteSize;
	it->tag = tag ? tag : "";
	if (debugName) {
		const std::wstring updatedDebugName = MakeDebugNameWithGpuId(tag, debugName, it->id);
		if (updatedDebugName != it->debugName) {
			it->debugName = updatedDebugName;
			ApplyD3D12DebugName(object, it->debugName);
		}
	}
	else if (it->debugName.empty()) {
		const std::wstring fallbackDebugName = MakeDebugNameWithGpuId(tag, nullptr, it->id);
		if (!fallbackDebugName.empty()) {
			it->debugName = fallbackDebugName;
			ApplyD3D12DebugName(object, it->debugName);
		}
	}
	return MakeHandle(*it);
}

GpuResourceHandle RegisterDescriptorHeap(ID3D12DescriptorHeap* heap, const GpuDescriptorHeapDesc& desc) {
	GpuResourceHandle handle = RegisterGpuResource(heap,
		GpuResourceCategory::DescriptorHeap,
		desc.owner,
		0,
		desc.tag,
		desc.debugName);
	auto it = FindRegisteredGpuObject(heap);
	if (it != gRegisteredGpuObjects.end()) {
		it->hasDescriptorHeapDesc = true;
		it->descriptorHeapType = desc.type;
		it->descriptorCount = desc.descriptorCount;
		it->descriptorFlags = desc.flags;
	}
	return handle;
}

void UnregisterGpuResource(IUnknown* object) {
	if (!object) {
		return;
	}
	const auto it = FindRegisteredGpuObject(object);
	if (it != gRegisteredGpuObjects.end()) {
		gRegisteredGpuObjects.erase(it);
	}
}

GpuResourceHandle FindGpuResourceHandle(IUnknown* object) {
	const auto it = FindRegisteredGpuObjectConst(object);
	return it != gRegisteredGpuObjects.end() ? MakeHandle(*it) : GpuResourceHandle{};
}

bool TryGetGpuResourceRecord(GpuResourceHandle handle, GpuResourceRecord& outRecord) {
	const auto it = FindRegisteredGpuObjectByHandle(handle);
	if (it == gRegisteredGpuObjects.end()) {
		return false;
	}
	outRecord = MakeRecord(*it);
	return true;
}

bool TryGetGpuResourceRecord(IUnknown* object, GpuResourceRecord& outRecord) {
	const auto it = FindRegisteredGpuObjectConst(object);
	if (it == gRegisteredGpuObjects.end()) {
		return false;
	}
	outRecord = MakeRecord(*it);
	return true;
}

std::vector<GpuResourceRecord> SnapshotGpuResourceRegistry() {
	std::vector<GpuResourceRecord> records;
	records.reserve(gRegisteredGpuObjects.size());
	for (const RegisteredGpuObject& registered : gRegisteredGpuObjects) {
		records.push_back(MakeRecord(registered));
	}
	return records;
}

void RetireGpuObjectAfterFence(IUnknown* object, UINT64 fenceValue, const char* tag) {
	if (!object) {
		return;
	}
	for (RetiredGpuObject& pending : gRetiredGpuObjects) {
		if (pending.object == object) {
			const bool extendedFence = fenceValue > pending.fenceValue;
			if (extendedFence) {
				pending.fenceValue = fenceValue;
			}
			if (tag && tag[0] != '\0' && (pending.tag.empty() || extendedFence)) {
				pending.tag = tag;
			}
			MarkRegisteredObjectRetiring(object, pending.fenceValue, pending.tag.c_str());
			if (pending.resourceId == 0) {
				pending.resourceId = GetRegisteredGpuResourceId(object);
			}
			++gRetiredGpuObjectsDuplicateRetires;
			if (IsGpuLifetimeLogEnabled()) {
				printf("[D3D12][Lifetime] duplicate defer id=%llu object=%p fence=%llu tag='%s' duplicates=%llu\n",
					static_cast<unsigned long long>(pending.resourceId),
					object,
					static_cast<unsigned long long>(pending.fenceValue),
					pending.tag.c_str(),
					static_cast<unsigned long long>(gRetiredGpuObjectsDuplicateRetires));
			}
			return;
		}
	}
	RetiredGpuObject retired = {};
	retired.object = object;
	retired.fenceValue = fenceValue;
	retired.tag = tag ? tag : "";
	MarkRegisteredObjectRetiring(object, fenceValue, retired.tag.c_str());
	retired.resourceId = GetRegisteredGpuResourceId(object);
	gRetiredGpuObjects.push_back(retired);
	++gRetiredGpuObjectsEnqueued;
	if (IsGpuLifetimeLogEnabled()) {
		printf("[D3D12][Lifetime] defer id=%llu object=%p fence=%llu tag='%s' pending=%zu\n",
			static_cast<unsigned long long>(retired.resourceId),
			object,
			static_cast<unsigned long long>(fenceValue),
			retired.tag.c_str(),
			gRetiredGpuObjects.size());
	}
}

void FlushRetiredGpuObjects(UINT64 completedFenceValue, bool forceRelease) {
	if (gRetiredGpuObjects.empty()) {
		return;
	}
	const UINT64 completedFence = forceRelease ? UINT64_MAX : completedFenceValue;
	size_t writeIndex = 0;
	size_t releasedCount = 0;
	for (size_t readIndex = 0; readIndex < gRetiredGpuObjects.size(); ++readIndex) {
		RetiredGpuObject& pending = gRetiredGpuObjects[readIndex];
		if (pending.object && (forceRelease || pending.fenceValue <= completedFence)) {
			if (IsGpuLifetimeLogEnabled()) {
				printf("[D3D12][Lifetime] release id=%llu object=%p fence=%llu completed=%llu tag='%s'%s\n",
					static_cast<unsigned long long>(pending.resourceId),
					pending.object,
					static_cast<unsigned long long>(pending.fenceValue),
					static_cast<unsigned long long>(completedFence),
					pending.tag.c_str(),
					forceRelease ? " forced" : "");
			}
			// Release category: deferred GPU object. The fence/forced-cleanup path
			// proves submitted command lists can no longer reference it.
			pending.object->Release();
			UnregisterGpuResource(pending.object);
			pending.object = nullptr;
			++releasedCount;
			++gRetiredGpuObjectsReleased;
			if (forceRelease) {
				++gRetiredGpuObjectsForced;
			}
		}
		else {
			gRetiredGpuObjects[writeIndex++] = pending;
		}
	}
	gRetiredGpuObjects.resize(writeIndex);
	if (IsGpuLifetimeLogEnabled() && (releasedCount > 0 || forceRelease)) {
		printf("[D3D12][Lifetime] flush released=%zu remaining=%zu completed=%llu enqueued=%llu totalReleased=%llu forced=%llu%s\n",
			releasedCount,
			gRetiredGpuObjects.size(),
			static_cast<unsigned long long>(completedFence),
			static_cast<unsigned long long>(gRetiredGpuObjectsEnqueued),
			static_cast<unsigned long long>(gRetiredGpuObjectsReleased),
			static_cast<unsigned long long>(gRetiredGpuObjectsForced),
			forceRelease ? " forced" : "");
	}
}

size_t GetRetiredGpuObjectCount() {
	return gRetiredGpuObjects.size();
}

void LogGpuResourceManagerSummary(const char* context, UINT64 completedFenceValue, UINT64 currentFenceValue) {
	if (!IsGpuLifetimeLogEnabled()) {
		return;
	}
	static bool hasLastSummary = false;
	static size_t lastPending = 0;
	static UINT64 lastEnqueued = 0;
	static UINT64 lastReleased = 0;
	static UINT64 lastForced = 0;
	static UINT64 lastDuplicateRetires = 0;
	static size_t lastRegistered = 0;
	static size_t lastRetiring = 0;
	static UINT64 lastKnownBytes = 0;
	size_t retiringCount = 0;
	UINT64 knownBytes = 0;
	size_t categoryCounts[static_cast<size_t>(GpuResourceCategory::GlobalObject) + 1] = {};
	size_t ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Global) + 1] = {};
	for (const RegisteredGpuObject& registered : gRegisteredGpuObjects) {
		if (registered.retiring) {
			++retiringCount;
		}
		knownBytes += registered.byteSize;
		const size_t categoryIndex = static_cast<size_t>(registered.category);
		if (categoryIndex < _countof(categoryCounts)) {
			++categoryCounts[categoryIndex];
		}
		const size_t ownerIndex = static_cast<size_t>(registered.owner);
		if (ownerIndex < _countof(ownerCounts)) {
			++ownerCounts[ownerIndex];
		}
	}
	if (hasLastSummary &&
		lastPending == gRetiredGpuObjects.size() &&
		lastEnqueued == gRetiredGpuObjectsEnqueued &&
		lastReleased == gRetiredGpuObjectsReleased &&
		lastForced == gRetiredGpuObjectsForced &&
		lastDuplicateRetires == gRetiredGpuObjectsDuplicateRetires &&
		lastRegistered == gRegisteredGpuObjects.size() &&
		lastRetiring == retiringCount &&
		lastKnownBytes == knownBytes) {
		return;
	}
	hasLastSummary = true;
	lastPending = gRetiredGpuObjects.size();
	lastEnqueued = gRetiredGpuObjectsEnqueued;
	lastReleased = gRetiredGpuObjectsReleased;
	lastForced = gRetiredGpuObjectsForced;
	lastDuplicateRetires = gRetiredGpuObjectsDuplicateRetires;
	lastRegistered = gRegisteredGpuObjects.size();
	lastRetiring = retiringCount;
	lastKnownBytes = knownBytes;
	printf("[D3D12][Lifetime] summary context='%s' pending=%zu registered=%zu retiring=%zu knownMB=%.2f enqueued=%llu released=%llu forced=%llu duplicateRetires=%llu completedFence=%llu currentFence=%llu\n",
		context ? context : "",
		gRetiredGpuObjects.size(),
		gRegisteredGpuObjects.size(),
		retiringCount,
		static_cast<double>(knownBytes) / (1024.0 * 1024.0),
		static_cast<unsigned long long>(gRetiredGpuObjectsEnqueued),
		static_cast<unsigned long long>(gRetiredGpuObjectsReleased),
		static_cast<unsigned long long>(gRetiredGpuObjectsForced),
		static_cast<unsigned long long>(gRetiredGpuObjectsDuplicateRetires),
		static_cast<unsigned long long>(completedFenceValue),
		static_cast<unsigned long long>(currentFenceValue));
	printf("[D3D12][Lifetime] registry categories Buffer=%zu Upload=%zu Texture=%zu RT=%zu DS=%zu CB=%zu Heap=%zu PSO=%zu Swap=%zu owners Scene=%zu Feature=%zu Temp=%zu Global=%zu Borrowed=%zu\n",
		categoryCounts[static_cast<size_t>(GpuResourceCategory::Buffer)],
		categoryCounts[static_cast<size_t>(GpuResourceCategory::UploadBuffer)],
		categoryCounts[static_cast<size_t>(GpuResourceCategory::Texture)],
		categoryCounts[static_cast<size_t>(GpuResourceCategory::RenderTarget)],
		categoryCounts[static_cast<size_t>(GpuResourceCategory::DepthStencil)],
		categoryCounts[static_cast<size_t>(GpuResourceCategory::ConstantBuffer)],
		categoryCounts[static_cast<size_t>(GpuResourceCategory::DescriptorHeap)],
		categoryCounts[static_cast<size_t>(GpuResourceCategory::PipelineState)],
		categoryCounts[static_cast<size_t>(GpuResourceCategory::SwapChainBuffer)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::SceneOwned)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::FeatureOwned)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Temporary)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Global)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Borrowed)]);
}

void LogGpuResourceManagerDetails(const char* context, size_t maxRows, bool forceLog) {
	if (!forceLog && !IsGpuLifetimeLogEnabled()) {
		return;
	}
	if (maxRows == 0 || gRegisteredGpuObjects.empty()) {
		return;
	}

	std::vector<RegisteredGpuObject> rows = gRegisteredGpuObjects;
	std::sort(rows.begin(), rows.end(), ShouldListBefore);
	if (rows.size() > maxRows) {
		rows.resize(maxRows);
	}

	printf("[D3D12][Lifetime] details context='%s' rows=%zu/%zu\n",
		context ? context : "",
		rows.size(),
		gRegisteredGpuObjects.size());
	for (size_t i = 0; i < rows.size(); ++i) {
		const RegisteredGpuObject& row = rows[i];
		printf("[D3D12][Lifetime]   resource[%zu] id=%llu object=%p category=%s owner=%s bytes=%llu retiring=%d retireFence=%llu tag='%s' retireTag='%s'\n",
			i,
			static_cast<unsigned long long>(row.id),
			row.object,
			ToString(row.category),
			ToString(row.owner),
			static_cast<unsigned long long>(row.byteSize),
			row.retiring ? 1 : 0,
			static_cast<unsigned long long>(row.retireFenceValue),
			row.tag.c_str(),
			row.retireTag.c_str());
		if (!row.debugName.empty()) {
			wprintf(L"[D3D12][Lifetime]     name='%ls'\n", row.debugName.c_str());
		}
		if (row.hasDescriptorHeapDesc) {
			printf("[D3D12][Lifetime]     descriptorHeap type=%s count=%u flags=0x%x\n",
				ToString(row.descriptorHeapType),
				row.descriptorCount,
				static_cast<unsigned int>(row.descriptorFlags));
		}
	}
}

void LogGpuResourceManagerOwnershipAudit(const char* context, bool forceLog) {
	if (!forceLog && !IsGpuLifetimeLogEnabled()) {
		return;
	}

	size_t ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Global) + 1] = {};
	size_t suspiciousCount = 0;
	UINT64 suspiciousBytes = 0;
	std::vector<RegisteredGpuObject> suspiciousRows;
	for (const RegisteredGpuObject& registered : gRegisteredGpuObjects) {
		const size_t ownerIndex = static_cast<size_t>(registered.owner);
		if (ownerIndex < _countof(ownerCounts)) {
			++ownerCounts[ownerIndex];
		}
		if (!IsExpectedShutdownRemainder(registered.owner)) {
			++suspiciousCount;
			suspiciousBytes += registered.byteSize;
			suspiciousRows.push_back(registered);
		}
	}

	printf("[D3D12][Lifetime] ownership audit context='%s' registered=%zu nonGlobal=%zu nonGlobalKnownMB=%.2f owners Unknown=%zu Borrowed=%zu Scene=%zu Feature=%zu Temp=%zu Global=%zu\n",
		context ? context : "",
		gRegisteredGpuObjects.size(),
		suspiciousCount,
		static_cast<double>(suspiciousBytes) / (1024.0 * 1024.0),
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Unknown)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Borrowed)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::SceneOwned)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::FeatureOwned)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Temporary)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Global)]);

	if (suspiciousCount > 0) {
		printf("[D3D12][Lifetime] ownership audit note: nonGlobal entries are not released here. They indicate resources that should be reviewed for feature/scene ownership or deferred retirement coverage.\n");
		std::sort(suspiciousRows.begin(), suspiciousRows.end(), ShouldListBefore);
		const size_t maxRows = suspiciousRows.size() < 8 ? suspiciousRows.size() : 8;
		printf("[D3D12][Lifetime] ownership audit nonGlobal details rows=%zu/%zu\n",
			maxRows,
			suspiciousRows.size());
		for (size_t i = 0; i < maxRows; ++i) {
			const RegisteredGpuObject& row = suspiciousRows[i];
			printf("[D3D12][Lifetime]   nonGlobal[%zu] id=%llu object=%p category=%s owner=%s bytes=%llu retiring=%d retireFence=%llu tag='%s' retireTag='%s'\n",
				i,
				static_cast<unsigned long long>(row.id),
				row.object,
				ToString(row.category),
				ToString(row.owner),
				static_cast<unsigned long long>(row.byteSize),
				row.retiring ? 1 : 0,
				static_cast<unsigned long long>(row.retireFenceValue),
				row.tag.c_str(),
				row.retireTag.c_str());
			if (!row.debugName.empty()) {
				wprintf(L"[D3D12][Lifetime]     name='%ls'\n", row.debugName.c_str());
			}
			if (row.hasDescriptorHeapDesc) {
				printf("[D3D12][Lifetime]     descriptorHeap type=%s count=%u flags=0x%x\n",
					ToString(row.descriptorHeapType),
					row.descriptorCount,
					static_cast<unsigned int>(row.descriptorFlags));
			}
		}
	}
}

void LogGpuDescriptorHeapAudit(const char* context, bool forceLog) {
	if (!forceLog && !IsGpuLifetimeLogEnabled()) {
		return;
	}

	constexpr size_t kDescriptorTypeCount = 5;
	size_t typeCounts[kDescriptorTypeCount] = {};
	UINT64 typeDescriptorCounts[kDescriptorTypeCount] = {};
	size_t ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Global) + 1] = {};
	size_t heapCount = 0;
	size_t shaderVisibleCount = 0;
	size_t missingMetadataCount = 0;
	size_t ownerUnknownCount = 0;
	size_t migrationCandidateCount = 0;
	size_t sharedOrGlobalCount = 0;
	size_t inconsistentCategoryCount = 0;
	UINT64 totalDescriptors = 0;
	std::vector<RegisteredGpuObject> descriptorRows;
	std::vector<RegisteredGpuObject> suspiciousRows;

	for (const RegisteredGpuObject& registered : gRegisteredGpuObjects) {
		const bool isDescriptorHeap = registered.category == GpuResourceCategory::DescriptorHeap;
		const bool hasDescriptorMetadata = registered.hasDescriptorHeapDesc;
		if (!isDescriptorHeap && !hasDescriptorMetadata) {
			continue;
		}

		const bool inconsistentCategory = !isDescriptorHeap && hasDescriptorMetadata;
		if (inconsistentCategory) {
			++inconsistentCategoryCount;
		}

		++heapCount;
		descriptorRows.push_back(registered);
		const size_t ownerIndex = static_cast<size_t>(registered.owner);
		if (ownerIndex < _countof(ownerCounts)) {
			++ownerCounts[ownerIndex];
		}
		if (!hasDescriptorMetadata) {
			++missingMetadataCount;
		}
		if (registered.owner == GpuResourceOwnerKind::Unknown) {
			++ownerUnknownCount;
		}
		if (IsDescriptorMigrationCandidate(registered)) {
			++migrationCandidateCount;
		}
		if (IsDescriptorSharedOrGlobal(registered)) {
			++sharedOrGlobalCount;
		}
		if (hasDescriptorMetadata) {
			const size_t typeIndex = DescriptorHeapTypeIndex(registered.descriptorHeapType);
			++typeCounts[typeIndex];
			typeDescriptorCounts[typeIndex] += registered.descriptorCount;
			totalDescriptors += registered.descriptorCount;
			if ((registered.descriptorFlags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE) != 0) {
				++shaderVisibleCount;
			}
		}
		if (!hasDescriptorMetadata ||
			registered.owner == GpuResourceOwnerKind::Unknown ||
			inconsistentCategory) {
			suspiciousRows.push_back(registered);
		}
	}

	printf("[D3D12][Lifetime] descriptor audit context='%s' heaps=%zu descriptors=%llu shaderVisible=%zu missingMetadata=%zu ownerUnknown=%zu migrationCandidates=%zu sharedOrGlobal=%zu inconsistentCategory=%zu\n",
		context ? context : "",
		heapCount,
		static_cast<unsigned long long>(totalDescriptors),
		shaderVisibleCount,
		missingMetadataCount,
		ownerUnknownCount,
		migrationCandidateCount,
		sharedOrGlobalCount,
		inconsistentCategoryCount);
	printf("[D3D12][Lifetime] descriptor audit owners Unknown=%zu Borrowed=%zu Scene=%zu Feature=%zu Temp=%zu Global=%zu\n",
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Unknown)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Borrowed)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::SceneOwned)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::FeatureOwned)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Temporary)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Global)]);
	printf("[D3D12][Lifetime] descriptor audit types");
	for (size_t i = 0; i < kDescriptorTypeCount; ++i) {
		printf(" %s=%zu/%llu",
			DescriptorHeapTypeAuditName(i),
			typeCounts[i],
			static_cast<unsigned long long>(typeDescriptorCounts[i]));
	}
	printf("\n");

	if (!suspiciousRows.empty()) {
		std::sort(suspiciousRows.begin(), suspiciousRows.end(), ShouldListDescriptorHeapBefore);
		const size_t maxRows = suspiciousRows.size() < 8 ? suspiciousRows.size() : 8;
		printf("[D3D12][Lifetime] descriptor audit suspicious rows=%zu/%zu. These rows are diagnostics only and must not trigger release decisions.\n",
			maxRows,
			suspiciousRows.size());
		for (size_t i = 0; i < maxRows; ++i) {
			const RegisteredGpuObject& row = suspiciousRows[i];
			printf("[D3D12][Lifetime]   descriptorIssue[%zu] id=%llu object=%p category=%s owner=%s metadata=%d count=%u flags=0x%x tag='%s'\n",
				i,
				static_cast<unsigned long long>(row.id),
				row.object,
				ToString(row.category),
				ToString(row.owner),
				row.hasDescriptorHeapDesc ? 1 : 0,
				row.descriptorCount,
				static_cast<unsigned int>(row.descriptorFlags),
				row.tag.c_str());
			if (!row.debugName.empty()) {
				wprintf(L"[D3D12][Lifetime]     name='%ls'\n", row.debugName.c_str());
			}
		}
	}

	if (!descriptorRows.empty()) {
		std::sort(descriptorRows.begin(), descriptorRows.end(), ShouldListDescriptorHeapBefore);
		const size_t maxRows = descriptorRows.size() < 8 ? descriptorRows.size() : 8;
		printf("[D3D12][Lifetime] descriptor audit top heaps rows=%zu/%zu\n",
			maxRows,
			descriptorRows.size());
		for (size_t i = 0; i < maxRows; ++i) {
			const RegisteredGpuObject& row = descriptorRows[i];
			printf("[D3D12][Lifetime]   descriptorHeap[%zu] id=%llu object=%p owner=%s type=%s count=%u flags=0x%x tag='%s'\n",
				i,
				static_cast<unsigned long long>(row.id),
				row.object,
				ToString(row.owner),
				row.hasDescriptorHeapDesc ? ToString(row.descriptorHeapType) : "MissingMetadata",
				row.descriptorCount,
				static_cast<unsigned int>(row.descriptorFlags),
				row.tag.c_str());
			if (!row.debugName.empty()) {
				wprintf(L"[D3D12][Lifetime]     name='%ls'\n", row.debugName.c_str());
			}
		}
	}
}

void LogGpuConstantBufferAudit(const char* context, bool forceLog) {
	if (!forceLog && !IsGpuLifetimeLogEnabled()) {
		return;
	}

	size_t cbCount = 0;
	size_t retiringCount = 0;
	size_t missingMetadataCount = 0;
	size_t ownerUnknownCount = 0;
	UINT64 totalBytes = 0;
	size_t ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Global) + 1] = {};
	std::vector<RegisteredGpuObject> suspiciousRows;
	std::vector<RegisteredGpuObject> cbRows;

	for (const RegisteredGpuObject& registered : gRegisteredGpuObjects) {
		if (registered.category != GpuResourceCategory::ConstantBuffer) {
			continue;
		}
		++cbCount;
		cbRows.push_back(registered);
		totalBytes += registered.byteSize;
		if (registered.retiring) {
			++retiringCount;
		}
		const size_t ownerIndex = static_cast<size_t>(registered.owner);
		if (ownerIndex < _countof(ownerCounts)) {
			++ownerCounts[ownerIndex];
		}
		const bool missingMetadata = registered.byteSize == 0 || registered.tag.empty();
		if (missingMetadata) {
			++missingMetadataCount;
		}
		if (registered.owner == GpuResourceOwnerKind::Unknown) {
			++ownerUnknownCount;
		}
		if (missingMetadata || registered.owner == GpuResourceOwnerKind::Unknown) {
			suspiciousRows.push_back(registered);
		}
	}

	printf("[D3D12][Lifetime] constant-buffer audit context='%s' buffers=%zu knownKB=%.2f retiring=%zu missingMetadata=%zu ownerUnknown=%zu owners Unknown=%zu Borrowed=%zu Scene=%zu Feature=%zu Temp=%zu Global=%zu\n",
		context ? context : "",
		cbCount,
		static_cast<double>(totalBytes) / 1024.0,
		retiringCount,
		missingMetadataCount,
		ownerUnknownCount,
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Unknown)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Borrowed)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::SceneOwned)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::FeatureOwned)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Temporary)],
		ownerCounts[static_cast<size_t>(GpuResourceOwnerKind::Global)]);

	if (!suspiciousRows.empty()) {
		std::sort(suspiciousRows.begin(), suspiciousRows.end(), ShouldListBefore);
		const size_t maxRows = suspiciousRows.size() < 8 ? suspiciousRows.size() : 8;
		printf("[D3D12][Lifetime] constant-buffer audit suspicious rows=%zu/%zu. These rows are diagnostics only and must not trigger release decisions.\n",
			maxRows,
			suspiciousRows.size());
		for (size_t i = 0; i < maxRows; ++i) {
			const RegisteredGpuObject& row = suspiciousRows[i];
			printf("[D3D12][Lifetime]   cbIssue[%zu] id=%llu object=%p owner=%s bytes=%llu retiring=%d retireFence=%llu tag='%s' retireTag='%s'\n",
				i,
				static_cast<unsigned long long>(row.id),
				row.object,
				ToString(row.owner),
				static_cast<unsigned long long>(row.byteSize),
				row.retiring ? 1 : 0,
				static_cast<unsigned long long>(row.retireFenceValue),
				row.tag.c_str(),
				row.retireTag.c_str());
			if (!row.debugName.empty()) {
				wprintf(L"[D3D12][Lifetime]     name='%ls'\n", row.debugName.c_str());
			}
		}
	}

	if (!cbRows.empty() && (forceLog || IsGpuLifetimeLogEnabled())) {
		std::sort(cbRows.begin(), cbRows.end(), ShouldListBefore);
		const size_t maxRows = cbRows.size() < 8 ? cbRows.size() : 8;
		printf("[D3D12][Lifetime] constant-buffer audit top buffers rows=%zu/%zu\n",
			maxRows,
			cbRows.size());
		for (size_t i = 0; i < maxRows; ++i) {
			const RegisteredGpuObject& row = cbRows[i];
			printf("[D3D12][Lifetime]   cb[%zu] id=%llu object=%p owner=%s bytes=%llu retiring=%d tag='%s'\n",
				i,
				static_cast<unsigned long long>(row.id),
				row.object,
				ToString(row.owner),
				static_cast<unsigned long long>(row.byteSize),
				row.retiring ? 1 : 0,
				row.tag.c_str());
		}
	}
}
