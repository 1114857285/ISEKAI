/*
Interview Review Notes
EN: D17.CS0 Battlefield Compute Runtime. CPU remains authoritative;
GPU writes only delayed debug output.
Focus: battlefield compute runtime.
*/

#include "BattlefieldComputeRuntime.h"

#include "BattlefieldTargetCandidateCache.h"
#include "D3D12ComputeBufferUtils.h"
#include "Direct3D12.h"

#include <algorithm>
#include <cstring>
#include <cstdio>

namespace {
	constexpr uint32_t kBattlefieldComputeThreadGroupSize = 128;
	constexpr uint32_t kBattlefieldComputeDescriptorCount = 16;
	constexpr uint32_t kBattlefieldComputeReadbackSlots = 3;
	constexpr uint32_t kBattlefieldComputeUploadSlots = 3;
	constexpr uint32_t kBattlefieldGridBucketCount = 8192;
	constexpr uint32_t kBattlefieldGridBucketCapacity = 64;
	constexpr uint32_t kBattlefieldComputeRootConstants = 0;
	constexpr uint32_t kBattlefieldComputeRootSrvTable = 1;
	constexpr uint32_t kBattlefieldComputeRootUavTable = 2;
	constexpr uint32_t kBattlefieldComputeRootPassConstants = 3;

	uint64_t BattlefieldBufferCapacity(uint64_t required) {
		uint64_t capacity = 1024u;
		while (capacity < required) {
			capacity *= 2u;
		}
		return capacity;
	}

	ID3D12RootSignature* CreateBattlefieldComputeRootSignature() {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return nullptr;
		}

		D3D12_ROOT_DESCRIPTOR cbv = {};
		cbv.ShaderRegister = 0;
		cbv.RegisterSpace = 0;

		D3D12_DESCRIPTOR_RANGE srvRange = {};
		srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		srvRange.NumDescriptors = 8;
		srvRange.BaseShaderRegister = 0;
		srvRange.RegisterSpace = 0;
		srvRange.OffsetInDescriptorsFromTableStart = 0;

		D3D12_DESCRIPTOR_RANGE uavRange = {};
		uavRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
		uavRange.NumDescriptors = 8;
		uavRange.BaseShaderRegister = 0;
		uavRange.RegisterSpace = 0;
		uavRange.OffsetInDescriptorsFromTableStart = 0;

		D3D12_ROOT_PARAMETER params[4] = {};
		params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		params[0].Descriptor = cbv;
		params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		params[1].DescriptorTable.NumDescriptorRanges = 1;
		params[1].DescriptorTable.pDescriptorRanges = &srvRange;
		params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		params[2].DescriptorTable.NumDescriptorRanges = 1;
		params[2].DescriptorTable.pDescriptorRanges = &uavRange;
		params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		params[3].Constants.ShaderRegister = 1;
		params[3].Constants.RegisterSpace = 0;
		params[3].Constants.Num32BitValues = 4;
		params[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = _countof(params);
		desc.pParameters = params;
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

		ID3DBlob* signature = nullptr;
		ID3DBlob* error = nullptr;
		const HRESULT serializeHr = D3D12SerializeRootSignature(
			&desc,
			D3D_ROOT_SIGNATURE_VERSION_1,
			&signature,
			&error);
		if (FAILED(serializeHr) || !signature) {
			if (error) {
				std::printf("[BattlefieldCompute] Root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
				error->Release();
			}
			return nullptr;
		}
		if (error) {
			error->Release();
		}

		ID3D12RootSignature* rootSignature = nullptr;
		const HRESULT createHr = device->CreateRootSignature(
			0,
			signature->GetBufferPointer(),
			signature->GetBufferSize(),
			IID_PPV_ARGS(&rootSignature));
		signature->Release();
		if (FAILED(createHr) || !rootSignature) {
			std::printf("[BattlefieldCompute] Root signature create failed hr=0x%08X\n", static_cast<unsigned int>(createHr));
			return nullptr;
		}
		RegisterGpuResource(rootSignature,
			GpuResourceCategory::GlobalObject,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"BattlefieldCompute.RootSignature",
			L"Battlefield Compute Root Signature");
		return rootSignature;
	}
}

bool BattlefieldComputeRuntime::EnsurePipeline() {
	if (mRootSignature && mPipelineState && mConstants) {
		mDebug.initialized = true;
		return true;
	}
	if (!mRootSignature) {
		mRootSignature = CreateBattlefieldComputeRootSignature();
	}
	if (!mRootSignature) {
		mDebug.psoCreateFailed = true;
		mDebug.status = "root_signature_failed";
		return false;
	}
	if (!mPipelineState) {
		GPUProgram* program = GPUProgram::GetComputeProgram(L"Res/battle_test_cs.hlsl");
		if (!program) {
			mDebug.shaderCompileFailed = true;
			mDebug.status = "shader_compile_failed";
			return false;
		}
		mPipelineState = GenComputePipelineStateObject(mRootSignature, program);
		if (!mPipelineState) {
			mDebug.psoCreateFailed = true;
			mDebug.status = "pso_create_failed";
			return false;
		}
	}
	if (!mConstants) {
		mConstants = GenConstantBuffer(
			sizeof(Constants),
			GpuResourceOwnerKind::FeatureOwned,
			"BattlefieldCompute.Constants",
			L"Battlefield Compute Constants");
	}
	if (!mConstants) {
		mDebug.status = "constant_buffer_failed";
		return false;
	}
	mDebug.initialized = true;
	return true;
}

bool BattlefieldComputeRuntime::EnsureBuffers(
	ID3D12GraphicsCommandList* cmd,
	const BattlefieldSoldierGpuState* soldiers,
	uint32_t soldierCount,
	uint64_t expectedSubmittedFence) {
	if (!cmd || !soldiers || soldierCount == 0) {
		return false;
	}
	const uint64_t submittedSoldierByteSize = static_cast<uint64_t>(soldierCount) * sizeof(BattlefieldSoldierGpuState);
	if (soldierCount > mCapacity || !mSoldierBuffer || !mOutputBuffer ||
		!mGridCountsBuffer || !mGridEntriesBuffer || !mDescriptorHeap) {
		ReleaseFrameResources();
		ReleaseReadbackSlots();
		mCapacity = BattlefieldBufferCapacity(soldierCount);
		mOutputByteSize = 0;
		const uint64_t soldierByteSize = mCapacity * sizeof(BattlefieldSoldierGpuState);
		const uint64_t outputByteSize = mCapacity * sizeof(BattlefieldComputeOutput);
		mSoldierBuffer = D3D12CreateDefaultBuffer(
			soldierByteSize,
			D3D12_RESOURCE_FLAG_NONE,
			D3D12_RESOURCE_STATE_COPY_DEST,
			GpuResourceOwnerKind::FeatureOwned,
			"BattlefieldCompute.SoldierBuffer",
			L"Battlefield Compute Soldier Structured Buffer");
		mOutputBuffer = D3D12CreateDefaultBuffer(
			outputByteSize,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
			GpuResourceOwnerKind::FeatureOwned,
			"BattlefieldCompute.OutputBuffer",
			L"Battlefield Compute Output UAV Buffer");
		mGridCountsBuffer = D3D12CreateDefaultBuffer(
			static_cast<uint64_t>(kBattlefieldGridBucketCount) * sizeof(uint32_t),
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
			GpuResourceOwnerKind::FeatureOwned,
			"BattlefieldCompute.GridCounts",
			L"Battlefield Compute Grid Bucket Counts");
		mGridEntriesBuffer = D3D12CreateDefaultBuffer(
			static_cast<uint64_t>(kBattlefieldGridBucketCount) * kBattlefieldGridBucketCapacity * sizeof(uint32_t),
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
			GpuResourceOwnerKind::FeatureOwned,
			"BattlefieldCompute.GridEntries",
			L"Battlefield Compute Grid Bucket Entries");
		mDescriptorHeap = CreateDescriptorHeap(
			kBattlefieldComputeDescriptorCount,
			D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
			GpuResourceOwnerKind::FeatureOwned,
			"BattlefieldCompute.DescriptorHeap",
			L"Battlefield Compute Descriptor Heap");
		if (!mSoldierBuffer || !mOutputBuffer || !mGridCountsBuffer || !mGridEntriesBuffer || !mDescriptorHeap) {
			mDebug.descriptorInvalid = true;
			mDebug.status = "buffer_or_descriptor_failed";
			return false;
		}
		if (!EnsureReadbackSlots(outputByteSize)) {
			mDebug.status = "readback_slot_failed";
			return false;
		}
		if (!EnsureUploadSlots(soldierByteSize)) {
			mDebug.status = "upload_ring_failed";
			return false;
		}
	}

	if (!EnsureUploadSlots(mCapacity * sizeof(BattlefieldSoldierGpuState))) {
		mDebug.status = "upload_ring_failed";
		return false;
	}
	const uint64_t completedFence = GetD3D12FrameConnectionStats().completedFenceValue;
	UploadSlot* uploadSlot = nullptr;
	for (uint32_t offset = 0; offset < kBattlefieldComputeUploadSlots; ++offset) {
		UploadSlot& candidate = mUploadSlots[(mNextUploadSlot + offset) % kBattlefieldComputeUploadSlots];
		if (candidate.submittedFence == 0 || candidate.submittedFence <= completedFence) {
			uploadSlot = &candidate;
			break;
		}
	}
	if (!uploadSlot || !uploadSlot->resource || !uploadSlot->mapped) {
		mDebug.status = "upload_ring_full";
		return false;
	}
	std::memcpy(uploadSlot->mapped, soldiers, static_cast<size_t>(submittedSoldierByteSize));
	cmd->CopyBufferRegion(mSoldierBuffer, 0, uploadSlot->resource, 0, submittedSoldierByteSize);
	uploadSlot->submittedFence = expectedSubmittedFence;
	mNextUploadSlot = (uploadSlot->slotIndex + 1u) % kBattlefieldComputeUploadSlots;
	D3D12_RESOURCE_BARRIER soldierToSrv = InitResourceBarrier(
		mSoldierBuffer,
		D3D12_RESOURCE_STATE_COPY_DEST,
		D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	cmd->ResourceBarrier(1, &soldierToSrv);
	return WriteDescriptors(soldierCount);
}

bool BattlefieldComputeRuntime::EnsureUploadSlots(uint64_t byteSize) {
	if (byteSize == 0 || !GetDirect3DDevice()) {
		return false;
	}
	bool ready = true;
	for (const UploadSlot& slot : mUploadSlots) {
		ready = ready && slot.resource && slot.mapped && slot.capacityBytes >= byteSize;
	}
	if (ready) {
		return true;
	}
	ReleaseUploadSlots();
	D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = byteSize;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	for (uint32_t i = 0; i < kBattlefieldComputeUploadSlots; ++i) {
		UploadSlot& slot = mUploadSlots[i];
		slot.slotIndex = i;
		const HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(
			&heap,
			D3D12_HEAP_FLAG_NONE,
			&desc,
			D3D12_RESOURCE_STATE_GENERIC_READ,
			nullptr,
			IID_PPV_ARGS(&slot.resource));
		D3D12_RANGE readRange = { 0, 0 };
		if (FAILED(hr) || !slot.resource ||
			FAILED(slot.resource->Map(0, &readRange, &slot.mapped)) || !slot.mapped) {
			ReleaseUploadSlots();
			return false;
		}
		slot.capacityBytes = byteSize;
		slot.resource->SetName(L"Battlefield Compute Persistent Upload Slot");
		RegisterGpuResource(
			slot.resource,
			GpuResourceCategory::UploadBuffer,
			GpuResourceOwnerKind::FeatureOwned,
			byteSize,
			"BattlefieldCompute.UploadRing");
	}
	mNextUploadSlot = 0;
	return true;
}

bool BattlefieldComputeRuntime::EnsureReadbackSlots(uint64_t byteSize) {
	if (byteSize == 0) {
		return false;
	}
	if (mReadbackSlots.size() == kBattlefieldComputeReadbackSlots && mOutputByteSize == byteSize) {
		bool valid = true;
		for (const ReadbackSlot& slot : mReadbackSlots) {
			valid = valid && slot.resource != nullptr;
		}
		if (valid) {
			return true;
		}
	}
	ReleaseReadbackSlots();
	mReadbackSlots.resize(kBattlefieldComputeReadbackSlots);
	for (uint32_t i = 0; i < kBattlefieldComputeReadbackSlots; ++i) {
		ReadbackSlot& slot = mReadbackSlots[i];
		slot.slotIndex = i;
		slot.resource = D3D12CreateReadbackBuffer(
			byteSize,
			GpuResourceOwnerKind::FeatureOwned,
			"BattlefieldCompute.ReadbackSlot",
			L"Battlefield Compute Readback Slot");
		if (!slot.resource) {
			ReleaseReadbackSlots();
			return false;
		}
	}
	mOutputByteSize = byteSize;
	mNextReadbackSlot = 0;
	return true;
}

bool BattlefieldComputeRuntime::WriteDescriptors(uint32_t soldierCount) {
	if (!mDescriptorHeap || !mSoldierBuffer || !mOutputBuffer) {
		mDebug.descriptorInvalid = true;
		return false;
	}
	const UINT stride = GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	D3D12_CPU_DESCRIPTOR_HANDLE handle = mDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	D3D12WriteStructuredBufferSrv(
		mSoldierBuffer,
		soldierCount,
		sizeof(BattlefieldSoldierGpuState),
		handle);
	handle.ptr += static_cast<SIZE_T>(8) * stride;
	D3D12WriteStructuredBufferUav(
		mOutputBuffer,
		soldierCount,
		sizeof(BattlefieldComputeOutput),
		handle);
	handle.ptr += stride;
	D3D12WriteStructuredBufferUav(
		mGridCountsBuffer,
		kBattlefieldGridBucketCount,
		sizeof(uint32_t),
		handle);
	handle.ptr += stride;
	D3D12WriteStructuredBufferUav(
		mGridEntriesBuffer,
		kBattlefieldGridBucketCount * kBattlefieldGridBucketCapacity,
		sizeof(uint32_t),
		handle);
	return true;
}

void BattlefieldComputeRuntime::ResetFailureFlagsForFrame() {
	mDebug.shaderCompileFailed = false;
	mDebug.psoCreateFailed = false;
	mDebug.descriptorInvalid = false;
	mDebug.readbackNotReady = false;
	mDebug.dispatchRecorded = false;
}

bool BattlefieldComputeRuntime::Tick(
	ID3D12GraphicsCommandList* cmd,
	const std::vector<BattlefieldSoldierGpuState>& soldiers,
	float deltaTime,
	uint32_t frameIndex,
	uint64_t expectedSubmittedFence) {
	ResetFailureFlagsForFrame();
	mDebug.battleComputeEnabled = true;
	mDebug.uploadedSoldierCount = static_cast<uint32_t>((std::min)(soldiers.size(), static_cast<size_t>(UINT32_MAX)));
	mDebug.battleComputeOutputCount = mDebug.uploadedSoldierCount;
	mDebug.dispatchGroupCount = 0;
	mDebug.completedFence = GetD3D12FrameConnectionStats().completedFenceValue;
	mDebug.spatialGridBroadphase = false;
	mDebug.gridBucketCount = kBattlefieldGridBucketCount;
	mDebug.gridBucketCapacity = kBattlefieldGridBucketCapacity;
	mDebug.status = soldiers.empty() ? "no_soldiers" : "begin";
	UpdatePendingSlotCount();
	if (!cmd || soldiers.empty()) {
		return false;
	}
	if (!EnsurePipeline()) {
		return false;
	}
	if (!EnsureBuffers(cmd, soldiers.data(), static_cast<uint32_t>(soldiers.size()), expectedSubmittedFence)) {
		return false;
	}
	mDebug.spatialGridBroadphase = true;

	Constants constants = {};
	constants.soldierCount = static_cast<uint32_t>(soldiers.size());
	constants.frameIndex = frameIndex;
	constants.deltaTime = deltaTime;
	constants.debugMode = 1;
	UpdateConstantBuffer(mConstants, &constants, sizeof(constants));

	cmd->SetComputeRootSignature(mRootSignature);
	cmd->SetPipelineState(mPipelineState);
	ID3D12DescriptorHeap* heaps[] = { mDescriptorHeap };
	cmd->SetDescriptorHeaps(_countof(heaps), heaps);
	cmd->SetComputeRootConstantBufferView(kBattlefieldComputeRootConstants, mConstants->GetGPUVirtualAddress());
	const D3D12_GPU_DESCRIPTOR_HANDLE srvTable = mDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
	D3D12_GPU_DESCRIPTOR_HANDLE uavTable = srvTable;
	uavTable.ptr += static_cast<UINT64>(8u) * GetDirect3DDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	cmd->SetComputeRootDescriptorTable(kBattlefieldComputeRootSrvTable, srvTable);
	cmd->SetComputeRootDescriptorTable(kBattlefieldComputeRootUavTable, uavTable);

	const uint32_t groups = (constants.soldierCount + kBattlefieldComputeThreadGroupSize - 1u) / kBattlefieldComputeThreadGroupSize;
	const uint32_t clearGroups = (kBattlefieldGridBucketCount + kBattlefieldComputeThreadGroupSize - 1u) / kBattlefieldComputeThreadGroupSize;
	uint32_t passConstants[4] = { 0u, kBattlefieldGridBucketCount, kBattlefieldGridBucketCapacity, 0u };
	cmd->SetComputeRoot32BitConstants(kBattlefieldComputeRootPassConstants, 4u, passConstants, 0u);
	cmd->Dispatch(clearGroups, 1u, 1u);
	D3D12_RESOURCE_BARRIER gridBarrier = D3D12MakeUavBarrier(nullptr);
	cmd->ResourceBarrier(1, &gridBarrier);
	passConstants[0] = 1u;
	cmd->SetComputeRoot32BitConstants(kBattlefieldComputeRootPassConstants, 4u, passConstants, 0u);
	cmd->Dispatch(groups, 1u, 1u);
	cmd->ResourceBarrier(1, &gridBarrier);
	passConstants[0] = 2u;
	cmd->SetComputeRoot32BitConstants(kBattlefieldComputeRootPassConstants, 4u, passConstants, 0u);
	cmd->Dispatch(groups, 1u, 1u);
	mDebug.dispatchRecorded = true;
	mDebug.dispatchGroupCount = groups;

	D3D12_RESOURCE_BARRIER uavBarrier = D3D12MakeUavBarrier(mOutputBuffer);
	cmd->ResourceBarrier(1, &uavBarrier);
	D3D12_RESOURCE_BARRIER outputToCopy = InitResourceBarrier(
		mOutputBuffer,
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
		D3D12_RESOURCE_STATE_COPY_SOURCE);
	cmd->ResourceBarrier(1, &outputToCopy);

	ReadbackSlot& slot = mReadbackSlots[mNextReadbackSlot % mReadbackSlots.size()];
	if (slot.pending && slot.submittedFence > GetD3D12FrameConnectionStats().completedFenceValue) {
		mDebug.readbackNotReady = true;
		mDebug.status = "readback_ring_full";
	}
	else {
		const uint64_t submittedByteSize = static_cast<uint64_t>(constants.soldierCount) * sizeof(BattlefieldComputeOutput);
		cmd->CopyBufferRegion(slot.resource, 0, mOutputBuffer, 0, submittedByteSize);
		slot.pending = true;
		slot.submittedFence = expectedSubmittedFence;
		slot.submittedByteSize = submittedByteSize;
		slot.submittedFrame = frameIndex;
		slot.outputCount = constants.soldierCount;
		mDebug.submittedFence = expectedSubmittedFence;
		mDebug.readbackSlotIndex = slot.slotIndex;
		mNextReadbackSlot = (mNextReadbackSlot + 1u) % static_cast<uint32_t>(mReadbackSlots.size());
		mDebug.status = "dispatched";
	}

	D3D12_RESOURCE_BARRIER outputToUav = InitResourceBarrier(
		mOutputBuffer,
		D3D12_RESOURCE_STATE_COPY_SOURCE,
		D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	cmd->ResourceBarrier(1, &outputToUav);
	D3D12_RESOURCE_BARRIER soldierToCopy = InitResourceBarrier(
		mSoldierBuffer,
		D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
		D3D12_RESOURCE_STATE_COPY_DEST);
	cmd->ResourceBarrier(1, &soldierToCopy);

	UpdatePendingSlotCount();
	return true;
}

void BattlefieldComputeRuntime::ConsumeReadbacks(uint64_t completedFence, uint32_t frameIndex) {
	mDebug.completedFence = completedFence;
	const BattlefieldTargetCandidateCacheStats beforeCacheStats = BattlefieldTargetCandidateCacheGetStats();
	mDebug.targetCacheEntryCount = beforeCacheStats.entryCount;
	mDebug.targetCacheCandidateCount = beforeCacheStats.totalCandidateCount;
	mDebug.targetCacheFrame = beforeCacheStats.frameIndex;
	mDebug.targetCacheQueryHits = beforeCacheStats.queryHits;
	mDebug.targetCacheQueryMisses = beforeCacheStats.queryMisses;
	bool consumed = false;
	for (ReadbackSlot& slot : mReadbackSlots) {
		if (!slot.pending || !slot.resource || slot.submittedFence == 0 || slot.submittedFence > completedFence) {
			continue;
		}
		D3D12_RANGE readRange = {};
		readRange.Begin = 0;
		readRange.End = static_cast<SIZE_T>((std::min)(slot.submittedByteSize, mOutputByteSize));
		void* mapped = nullptr;
		const HRESULT hr = slot.resource->Map(0, &readRange, &mapped);
		const bool mappedOk = SUCCEEDED(hr) && mapped;
		if (mappedOk && slot.submittedByteSize >= sizeof(BattlefieldComputeOutput)) {
			const uint32_t outputCount = slot.outputCount;
			const BattlefieldComputeOutput* first = static_cast<const BattlefieldComputeOutput*>(mapped);
			mDebug.firstOutputSoldierId = first->soldierId;
			mDebug.firstOutputAlive = first->alive;
			mDebug.firstOutputHp = first->hp;
			mDebug.firstOutputNearestHostileId = first->nearestHostileId;
			mDebug.firstOutputCandidateCount = first->candidateCount;
			mDebug.firstOutputNearestHostileDistanceSq = first->nearestHostileDistanceSq;
			mDebug.completedReadbackFrame = slot.submittedFrame;
			mDebug.gpuReadbackLatencyFrames = frameIndex >= slot.submittedFrame
				? frameIndex - slot.submittedFrame
				: 0;
			mDebug.readbackSlotIndex = slot.slotIndex;
			BattlefieldTargetCandidateCachePublish(
				static_cast<const BattlefieldComputeOutput*>(mapped),
				outputCount,
				slot.submittedFrame);
			const BattlefieldTargetCandidateCacheStats cacheStats = BattlefieldTargetCandidateCacheGetStats();
			mDebug.targetCacheEntryCount = cacheStats.entryCount;
			mDebug.targetCacheCandidateCount = cacheStats.totalCandidateCount;
			mDebug.targetCacheFrame = cacheStats.frameIndex;
			mDebug.targetCacheQueryHits = cacheStats.queryHits;
			mDebug.targetCacheQueryMisses = cacheStats.queryMisses;
			consumed = true;
		}
		if (mappedOk) {
			D3D12_RANGE writeRange = {};
			writeRange.Begin = 0;
			writeRange.End = 0;
			slot.resource->Unmap(0, &writeRange);
		}
		else {
			mDebug.status = "readback_map_failed";
		}
		slot.pending = false;
		slot.submittedFence = 0;
		slot.submittedByteSize = 0;
		slot.submittedFrame = 0;
		slot.outputCount = 0;
	}
	if (consumed) {
		mDebug.status = "readback_consumed";
	}
	else if (mDebug.battleComputeEnabled) {
		mDebug.readbackNotReady = true;
	}
	UpdatePendingSlotCount();
}

void BattlefieldComputeRuntime::UpdatePendingSlotCount() {
	uint32_t pending = 0;
	for (const ReadbackSlot& slot : mReadbackSlots) {
		if (slot.pending) {
			++pending;
		}
	}
	mDebug.readbackPendingSlots = pending;
	uint32_t uploadBusy = 0;
	const uint64_t completedFence = GetD3D12FrameConnectionStats().completedFenceValue;
	for (const UploadSlot& slot : mUploadSlots) {
		if (slot.resource && slot.submittedFence > completedFence) {
			++uploadBusy;
		}
	}
	mDebug.uploadRingBusySlots = uploadBusy;
}

void BattlefieldComputeRuntime::ReleaseFrameResources() {
	ReleaseUploadSlots();
	DeferredReleaseAndNull(mSoldierBuffer, "BattlefieldCompute.SoldierBuffer");
	DeferredReleaseAndNull(mOutputBuffer, "BattlefieldCompute.OutputBuffer");
	DeferredReleaseAndNull(mGridCountsBuffer, "BattlefieldCompute.GridCounts");
	DeferredReleaseAndNull(mGridEntriesBuffer, "BattlefieldCompute.GridEntries");
	DeferredReleaseAndNull(mDescriptorHeap, "BattlefieldCompute.DescriptorHeap");
}

void BattlefieldComputeRuntime::ReleaseUploadSlots() {
	for (UploadSlot& slot : mUploadSlots) {
		if (slot.resource && slot.mapped) {
			slot.resource->Unmap(0, nullptr);
		}
		slot.mapped = nullptr;
		DeferredReleaseAndNull(slot.resource, "BattlefieldCompute.UploadRing");
		slot = {};
	}
	mNextUploadSlot = 0;
}

void BattlefieldComputeRuntime::ReleaseReadbackSlots() {
	for (ReadbackSlot& slot : mReadbackSlots) {
		DeferredReleaseAndNull(slot.resource, "BattlefieldCompute.ReadbackSlot");
		slot = {};
	}
	mReadbackSlots.clear();
}

BattlefieldComputeDebugState BattlefieldComputeRuntime::GetDebugState() const {
	BattlefieldComputeDebugState debug = mDebug;
	const BattlefieldTargetCandidateCacheStats cacheStats = BattlefieldTargetCandidateCacheGetStats();
	debug.targetCacheEntryCount = cacheStats.entryCount;
	debug.targetCacheCandidateCount = cacheStats.totalCandidateCount;
	debug.targetCacheFrame = cacheStats.frameIndex;
	debug.targetCacheQueryHits = cacheStats.queryHits;
	debug.targetCacheQueryMisses = cacheStats.queryMisses;
	return debug;
}

void BattlefieldComputeRuntime::Shutdown() {
	ReleaseFrameResources();
	ReleaseReadbackSlots();
	BattlefieldTargetCandidateCacheClear();
	DeferredReleaseAndNull(mConstants, "BattlefieldCompute.Constants");
	DeferredReleaseAndNull(mPipelineState, "BattlefieldCompute.PSO");
	DeferredReleaseAndNull(mRootSignature, "BattlefieldCompute.RootSignature");
	mCapacity = 0;
	mOutputByteSize = 0;
	mNextUploadSlot = 0;
	mNextReadbackSlot = 0;
	mDebug = {};
}

BattlefieldComputeRuntime& GetBattlefieldComputeRuntime() {
	static BattlefieldComputeRuntime sRuntime;
	return sRuntime;
}
