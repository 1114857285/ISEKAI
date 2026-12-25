#include "StaticWorldGpuBatch.h"
#include "UploadManager.h"

#include <cstdio>
#include <wrl/client.h>

bool IsD3D12ActiveMainRecordingList(const ID3D12GraphicsCommandList*) noexcept;

namespace StaticWorldGpuBatch {
namespace {
using Microsoft::WRL::ComPtr;

D3D12_RESOURCE_DESC BufferDesc(std::uint64_t size, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE) {
	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = size;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	desc.Flags = flags;
	return desc;
}

bool AddAllocation(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc, std::uint64_t count,
	std::uint64_t budget, std::uint64_t& total) {
	const auto size = device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
	if (!count || !size || size > (budget - total) / count) return false;
	total += size * count;
	return true;
}
}

D3D12_VERTEX_BUFFER_VIEW Frame::View(const Bin& bin) const noexcept {
	if (!*this || !bin.capacity || recording != GetD3D12CommandRecordingSerial()) return {};
	if (compactShadow && (!view || view >= ViewCount)) return {};
	const UINT stride = compactShadow ? ShadowStride : sizeof(PrimitiveInstanceData);
	const auto offset = std::uint64_t(bin.first) * stride;
	const auto bytes = std::uint64_t(bin.capacity) * stride;
	const auto total = instances->GetDesc().Width;
	if (offset > total || bytes > total - offset || bytes > UINT32_MAX) return {};
	return { instances->GetGPUVirtualAddress() + offset, static_cast<UINT>(bytes), stride };
}

Compactor::~Compactor() {
	Shutdown();
}

void Compactor::Shutdown() {
	Reset();
	DeferredReleaseAndNull(mDraw, "StaticGpu.DrawIndexed");
	DeferredReleaseAndNull(mPso, "StaticGpu.Cull.PSO");
	DeferredReleaseAndNull(mRoot, "StaticGpu.Cull.Root");
}

void Compactor::Reset() {
	for (auto& slot : mSlots) {
		DeferredReleaseAndNull(slot.instances, "StaticGpu.VisibleInstances");
		DeferredReleaseAndNull(slot.arguments, "StaticGpu.DrawArguments");
		DeferredReleaseAndNull(slot.report, "StaticGpu.DiagnosticReadback");
	}
	mSlots.clear();
	DeferredReleaseAndNull(mSource, "StaticGpu.Source");
	DeferredReleaseAndNull(mBins, "StaticGpu.Bins");
	mAllocationBytes = 0;
	mUploadRecording = 0;
	mItemCount = mBinCount = 0;
}

bool Compactor::CreatePipeline() {
	if (mPso) return true;
	auto* device = GetDirect3DDevice();
	if (!device) return false;
	D3D12_ROOT_PARAMETER params[5]{};
	for (UINT i = 0; i < 4; ++i) {
		params[i].ParameterType = i < 2 ? D3D12_ROOT_PARAMETER_TYPE_SRV : D3D12_ROOT_PARAMETER_TYPE_UAV;
		params[i].Descriptor.ShaderRegister = i & 1;
	}
	params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	params[4].Constants.Num32BitValues = sizeof(Work) / sizeof(UINT);
	D3D12_ROOT_SIGNATURE_DESC desc{};
	desc.NumParameters = _countof(params);
	desc.pParameters = params;
	ComPtr<ID3DBlob> serialized, bytecode, errors;
	ComPtr<ID3D12RootSignature> root;
	ComPtr<ID3D12PipelineState> pipeline;
	ComPtr<ID3D12CommandSignature> draw;
	if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &errors)) ||
		FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root)))) return false;
	const HRESULT compile = D3DCompileFromFile(L"Res/isekai_static_world_batch_cs.hlsl", nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
		"main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_STRICTNESS, 0, &bytecode, &errors);
	if (FAILED(compile)) {
		std::printf("[StaticGpu] compile rejected hr=0x%08x: %s\n", static_cast<unsigned>(compile),
			errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no diagnostics");
		return false;
	}
	D3D12_COMPUTE_PIPELINE_STATE_DESC pso{};
	pso.pRootSignature = root.Get();
	pso.CS = { bytecode->GetBufferPointer(), bytecode->GetBufferSize() };
	D3D12_INDIRECT_ARGUMENT_DESC argument{};
	argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
	const D3D12_COMMAND_SIGNATURE_DESC signature{ sizeof(D3D12_DRAW_INDEXED_ARGUMENTS), 1, &argument, 0 };
	if (FAILED(device->CreateComputePipelineState(&pso, IID_PPV_ARGS(&pipeline))) ||
		FAILED(device->CreateCommandSignature(&signature, nullptr, IID_PPV_ARGS(&draw)))) return false;
	mRoot = root.Detach(); mPso = pipeline.Detach(); mDraw = draw.Detach();
	RegisterGpuResource(mRoot, GpuResourceCategory::GlobalObject, GpuResourceOwnerKind::FeatureOwned, 0, "StaticGpu.Cull.Root");
	RegisterGpuResource(mPso, GpuResourceCategory::PipelineState, GpuResourceOwnerKind::FeatureOwned, 0, "StaticGpu.Cull.PSO");
	RegisterGpuResource(mDraw, GpuResourceCategory::GlobalObject, GpuResourceOwnerKind::FeatureOwned, 0, "StaticGpu.DrawIndexed");
	return true;
}

bool Compactor::SetSource(ID3D12GraphicsCommandList* cmd, const std::vector<Item>& items, const std::vector<Bin>& bins,
	std::uint64_t budget) {
	if (!IsD3D12ActiveMainRecordingList(cmd) || IsDirect3DDeviceRemoved() ||
		!Validate(items.data(), items.size(), bins.data(), bins.size())) return false;
	auto* device = GetDirect3DDevice();
	const auto slots = GetD3D12CommandSlotCount();
	if (!device || !slots) return false;
	const auto source = BufferDesc(items.size() * sizeof(Item));
	const auto ranges = BufferDesc(bins.size() * sizeof(Bin));
	const auto visible = BufferDesc(items.size() * sizeof(PrimitiveInstanceData), D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
	const auto args = BufferDesc(bins.size() * sizeof(D3D12_DRAW_INDEXED_ARGUMENTS), D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
	std::uint64_t bytes = 0;
	if (!AddAllocation(device, source, 1, budget, bytes) || !AddAllocation(device, ranges, 1, budget, bytes) ||
		!AddAllocation(device, visible, slots, budget, bytes) || !AddAllocation(device, args, slots, budget, bytes) ||
		!CreatePipeline()) return false;
	Reset();
	mSlots.resize(slots);
	const auto heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	const auto create = [&](const D3D12_RESOURCE_DESC& resource, ID3D12Resource** output, const char* label) {
		if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &resource,
			D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(output)))) return false;
		RegisterGpuResource(*output, GpuResourceCategory::Buffer, GpuResourceOwnerKind::FeatureOwned,
			device->GetResourceAllocationInfo(0, 1, &resource).SizeInBytes, label);
		return true;
	};
	for (auto& slot : mSlots) {
		if (!create(visible, &slot.instances, "StaticGpu.VisibleInstances") ||
			!create(args, &slot.arguments, "StaticGpu.DrawArguments")) { Reset(); return false; }
	}
	mSource = UploadManager::UploadBuffer(cmd, items.data(), source.Width, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, "StaticGpu.Source");
	mBins = UploadManager::UploadBuffer(cmd, bins.data(), ranges.Width, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, "StaticGpu.Bins");
	if (!mSource || !mBins) { Reset(); return false; }
	mAllocationBytes = bytes;
	mUploadRecording = GetD3D12CommandRecordingSerial();
	mItemCount = static_cast<UINT>(items.size());
	mBinCount = static_cast<UINT>(bins.size());
	return true;
}

Frame Compactor::Record(ID3D12GraphicsCommandList* cmd, Work work, std::uint32_t view) {
	const auto i = GetD3D12RecordingCommandSlot();
	const auto recording = GetD3D12CommandRecordingSerial();
	if (view >= ViewCount || !ValidateCurrentSource(cmd) || !recording || i < 0 || static_cast<std::size_t>(i) >= mSlots.size()) return {};
	auto& slot = mSlots[i];
	const bool alreadyUsed = slot.recording == recording;
	if (!alreadyUsed) slot.recordedViews = 0;
	if (slot.recordedViews & (1u << view)) return {};
	// First use follows the slot fence and buffer state decay. Within one
	// list, transition from the previous view's read states. The GPU orders
	// its draw before the next UAV overwrites the same scratch allocation.
	const D3D12_RESOURCE_BARRIER toWrite[]{
		InitResourceBarrier(slot.instances, alreadyUsed ? D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER : D3D12_RESOURCE_STATE_COMMON,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
		InitResourceBarrier(slot.arguments, alreadyUsed ? D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT : D3D12_RESOURCE_STATE_COMMON,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS) };
	cmd->ResourceBarrier(_countof(toWrite), toWrite);
	work.itemCount = mItemCount; work.binCount = mBinCount; work.phase = 0;
	cmd->SetComputeRootSignature(mRoot);
	cmd->SetPipelineState(mPso);
	cmd->SetComputeRootShaderResourceView(0, mSource->GetGPUVirtualAddress());
	cmd->SetComputeRootShaderResourceView(1, mBins->GetGPUVirtualAddress());
	cmd->SetComputeRootUnorderedAccessView(2, slot.instances->GetGPUVirtualAddress());
	cmd->SetComputeRootUnorderedAccessView(3, slot.arguments->GetGPUVirtualAddress());
	cmd->SetComputeRoot32BitConstants(4, sizeof(Work) / sizeof(UINT), &work, 0);
	cmd->Dispatch((mBinCount + GroupSize - 1) / GroupSize, 1, 1);
	D3D12_RESOURCE_BARRIER sync{};
	sync.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
	sync.UAV.pResource = slot.arguments;
	cmd->ResourceBarrier(1, &sync);
	cmd->SetComputeRoot32BitConstant(4, 1, offsetof(Work, phase) / sizeof(UINT));
	cmd->Dispatch((mItemCount + GroupSize - 1) / GroupSize, 1, 1);
	const D3D12_RESOURCE_BARRIER draw[]{
		InitResourceBarrier(slot.instances, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER),
		InitResourceBarrier(slot.arguments, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT) };
	cmd->ResourceBarrier(_countof(draw), draw);
	slot.recording = recording;
	slot.currentView = view;
	slot.recordedViews |= (1u << view);
	return { slot.instances, slot.arguments, recording, view, &slot.currentView };
}

bool Compactor::ValidateCurrentSource(ID3D12GraphicsCommandList* cmd) {
	if (!mSource || !mBins || !IsD3D12ActiveMainRecordingList(cmd) || IsDirect3DDeviceRemoved()) return false;
	// Confirm the actual upload submission even if this frame has no visible
	// candidates and therefore won't record a draw for this static layer.
	if (mUploadRecording && GetD3D12CommandRecordingSerial() != mUploadRecording) {
		if (GetD3D12LastSuccessfulCommandSubmissionSerial() != mUploadRecording) { Reset(); return false; }
		mUploadRecording = 0;
	}
	return true;
}

bool Compactor::RecordReceipt(ID3D12GraphicsCommandList* cmd, const Frame& frame, std::uint32_t cpuCount) {
	const auto i = GetD3D12RecordingCommandSlot();
	if (!frame || frame.recording != GetD3D12CommandRecordingSerial() || i < 0 ||
		static_cast<std::size_t>(i) >= mSlots.size() || !IsD3D12ActiveMainRecordingList(cmd)) return false;
	auto& slot = mSlots[i];
	const auto viewBit = 1u << frame.view;
	if (slot.arguments != frame.arguments || (slot.reportRecording && slot.reportRecording != frame.recording) ||
		(slot.reportedViews & viewBit)) return false;
	const auto size = std::uint64_t(mBinCount) * sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
	if (!slot.report) {
		auto* device = GetDirect3DDevice();
		const auto report = BufferDesc(size * ViewCount);
		const auto heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_READBACK);
		if (!device || FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &report,
			D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&slot.report)))) return false;
		RegisterGpuResource(slot.report, GpuResourceCategory::Buffer, GpuResourceOwnerKind::Temporary,
			device->GetResourceAllocationInfo(0, 1, &report).SizeInBytes, "StaticGpu.DiagnosticReadback");
	}
	const auto before = InitResourceBarrier(slot.arguments, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
	const auto after = InitResourceBarrier(slot.arguments, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
	cmd->ResourceBarrier(1, &before);
	cmd->CopyBufferRegion(slot.report, size * frame.view, slot.arguments, 0, size);
	cmd->ResourceBarrier(1, &after);
	slot.reportRecording = frame.recording;
	slot.reportedViews |= viewBit;
	slot.expected[frame.view] = cpuCount;
	return true;
}

void Compactor::PollReceipt() {
	if (IsDirect3DDeviceRemoved()) return;
	const auto recording = GetD3D12CommandRecordingSerial();
	const auto submitted = GetD3D12LastSuccessfulCommandSubmissionSerial();
	const auto fence = GetD3D12FrameConnectionStats();
	for (auto& slot : mSlots) {
		if (!slot.reportRecording || slot.reportRecording >= recording) continue;
		if (!slot.reportFence) {
			if (slot.reportRecording != submitted) { slot.reportedViews = 0; slot.reportRecording = 0; continue; }
			slot.reportFence = fence.currentFenceValue;
		}
		if (slot.reportFence > fence.completedFenceValue) continue;
		const D3D12_RANGE read{ 0, mBinCount * ViewCount * sizeof(D3D12_DRAW_INDEXED_ARGUMENTS) };
		void* raw = nullptr;
		if (SUCCEEDED(slot.report->Map(0, &read, &raw)) && raw) {
			for (std::uint32_t view = 0; view < ViewCount; ++view) {
				if (!(slot.reportedViews & (1u << view))) continue;
				const auto* draws = static_cast<const D3D12_DRAW_INDEXED_ARGUMENTS*>(raw) + view * mBinCount;
				std::uint32_t sum = 0, nonempty = 0;
				for (std::uint32_t i = 0; i < mBinCount; ++i) {
					sum += draws[i].InstanceCount;
					nonempty += draws[i].InstanceCount != 0;
				}
				std::printf("[StaticGpu] receipt recording=%llu fence=%llu gpuVisible=%u cpuVisible=%u nonempty=%u bins=%u view=%u\n",
					static_cast<unsigned long long>(slot.reportRecording), static_cast<unsigned long long>(slot.reportFence),
					sum, slot.expected[view], nonempty, mBinCount, view);
			}
			const D3D12_RANGE unwritten{};
			slot.report->Unmap(0, &unwritten);
		}
		slot.reportRecording = slot.reportFence = 0;
		slot.reportedViews = 0;
	}
}
}
