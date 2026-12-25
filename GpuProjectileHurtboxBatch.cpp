#include "GpuProjectileHurtboxBatch.h"

#include "D3D12ComputeBufferUtils.h"
#include "Direct3D12.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>
#include <wrl/client.h>

namespace GpuProjectileHurtboxBatch {
namespace {
using Microsoft::WRL::ComPtr;

// Only paid once per simulated batch; a missed deadline means CPU for that
// invocation. The private queue never waits on the renderer's frame fence.
constexpr DWORD BatchWaitMilliseconds = 1;
constexpr DWORD ShutdownWaitMilliseconds = 200;
constexpr UINT64 InputCapacity = sizeof(CellRect) * (MaxTargets + MaxQueries);
constexpr UINT64 OutputCapacity = sizeof(CandidateRow) * MaxQueries;
static_assert(sizeof(CellRect) == 4 * sizeof(std::int32_t));
static_assert(sizeof(CandidateRow) == (1 + MaxCandidates) * sizeof(std::uint32_t));

D3D12_RESOURCE_BARRIER Transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES from,
	D3D12_RESOURCE_STATES to) {
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
	return barrier;
}

bool IsOrdered(const CellRect& rect) {
	return rect.minX <= rect.maxX && rect.minZ <= rect.maxZ;
}

struct QueueState {
	ComPtr<ID3D12Device> device;
	ComPtr<ID3D12CommandQueue> queue;
	ComPtr<ID3D12CommandAllocator> allocator;
	ComPtr<ID3D12GraphicsCommandList> commands;
	ComPtr<ID3D12Fence> fence;
	ComPtr<ID3D12RootSignature> root;
	ComPtr<ID3D12PipelineState> pipeline;
	ComPtr<ID3D12Resource> upload, input, output, readback;
	void* mappedUpload = nullptr;
	HANDLE event = nullptr;
	UINT64 ticket = 0;
	UINT64 pending = 0;
	bool signaled = false;
	bool eventArmed = false;
	bool unusable = false;

	~QueueState() {
		if (mappedUpload) upload->Unmap(0, nullptr);
		if (event) CloseHandle(event);
		for (IUnknown* handle : {static_cast<IUnknown*>(upload.Get()), static_cast<IUnknown*>(input.Get()),
			static_cast<IUnknown*>(output.Get()), static_cast<IUnknown*>(readback.Get()),
			static_cast<IUnknown*>(pipeline.Get()), static_cast<IUnknown*>(root.Get())}) {
			if (handle) UnregisterGpuResource(handle);
		}
	}

	bool Initialize(ID3D12Device* current) {
		device = current;
		D3D12_COMMAND_QUEUE_DESC queueDesc{};
		queueDesc.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
		if (FAILED(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue))) ||
			FAILED(device->CreateCommandAllocator(queueDesc.Type, IID_PPV_ARGS(&allocator))) ||
			FAILED(device->CreateCommandList(0, queueDesc.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&commands))) ||
			FAILED(commands->Close()) || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) {
			return false;
		}
		queue->SetName(L"Isekai Projectile Broadphase Compute Queue");
		allocator->SetName(L"Isekai Projectile Broadphase Allocator");
		commands->SetName(L"Isekai Projectile Broadphase Command List");
		fence->SetName(L"Isekai Projectile Broadphase Fence");
		event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		if (!event) return false;

		D3D12_ROOT_PARAMETER parameters[3]{};
		parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		parameters[0].Constants = {0, 0, 2};
		parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
		D3D12_ROOT_SIGNATURE_DESC rootDesc{};
		rootDesc.NumParameters = 3;
		rootDesc.pParameters = parameters;
		ComPtr<ID3DBlob> signature;
		if (FAILED(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, nullptr)) ||
			FAILED(device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(),
				IID_PPV_ARGS(&root)))) return false;
		RegisterGpuResource(root.Get(), GpuResourceCategory::GlobalObject, GpuResourceOwnerKind::FeatureOwned,
			0, "ProjectileBroadphase.Root", L"Isekai Projectile Broadphase Root Signature");

		// Same FXC profile and optimization flags as the repository's other
		// throughput-oriented compute shaders (IVG).
		ComPtr<ID3DBlob> bytecode, diagnostics;
		if (FAILED(D3DCompileFromFile(L"Res/gpu_projectile_hurtbox_batch_cs.hlsl", nullptr, nullptr, "main", "cs_5_0",
			D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &bytecode, &diagnostics))) {
			if (diagnostics) std::printf("[ProjectileBroadphaseGpu] fxc failed: %s\n",
				static_cast<const char*>(diagnostics->GetBufferPointer()));
			return false;
		}
		D3D12_COMPUTE_PIPELINE_STATE_DESC pipelineDesc{};
		pipelineDesc.pRootSignature = root.Get();
		pipelineDesc.CS = {bytecode->GetBufferPointer(), bytecode->GetBufferSize()};
		if (FAILED(device->CreateComputePipelineState(&pipelineDesc, IID_PPV_ARGS(&pipeline)))) return false;
		RegisterGpuResource(pipeline.Get(), GpuResourceCategory::PipelineState, GpuResourceOwnerKind::FeatureOwned,
			0, "ProjectileBroadphase.PSO", L"Isekai Projectile Broadphase PSO");

		D3D12_RESOURCE_DESC desc{};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		desc.Width = InputCapacity;
		desc.Height = 1;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.SampleDesc.Count = 1;
		desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		const auto uploadHeap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
		if (FAILED(device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &desc,
			D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload)))) return false;
		RegisterGpuResource(upload.Get(), GpuResourceCategory::UploadBuffer, GpuResourceOwnerKind::FeatureOwned,
			InputCapacity, "ProjectileBroadphase.Upload", L"Isekai Projectile Broadphase Upload");
		const D3D12_RANGE noRead{0, 0};
		if (FAILED(upload->Map(0, &noRead, &mappedUpload)) || !mappedUpload) return false;
		input.Attach(D3D12CreateDefaultBuffer(InputCapacity, D3D12_RESOURCE_FLAG_NONE,
			D3D12_RESOURCE_STATE_COPY_DEST, GpuResourceOwnerKind::FeatureOwned,
			"ProjectileBroadphase.Input", L"Isekai Projectile Broadphase Inputs"));
		output.Attach(D3D12CreateDefaultBuffer(OutputCapacity, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS, GpuResourceOwnerKind::FeatureOwned,
			"ProjectileBroadphase.Output", L"Isekai Projectile Broadphase Outputs"));
		readback.Attach(D3D12CreateReadbackBuffer(OutputCapacity, GpuResourceOwnerKind::FeatureOwned,
			"ProjectileBroadphase.Readback", L"Isekai Projectile Broadphase Readback"));
		return input && output && readback;
	}

	bool Poll() {
		const UINT64 completed = fence->GetCompletedValue();
		if (completed == UINT64_MAX || FAILED(device->GetDeviceRemovedReason())) {
			pending = 0;
			unusable = true;
			return false;
		}
		if (pending && signaled && completed >= pending) pending = 0;
		return pending == 0;
	}

	bool WaitOnce(DWORD milliseconds) {
		if (Poll()) return true;
		if (unusable || !signaled) return false;
		if (!eventArmed) {
			ResetEvent(event);
			eventArmed = SUCCEEDED(fence->SetEventOnCompletion(pending, event));
		}
		if (eventArmed) WaitForSingleObject(event, milliseconds);
		// The wakeup is advisory: only the exact private fence retires the
		// input, allocator and output, even if an event fires late.
		return Poll();
	}

	bool Dispatch(const CellRect* targets, UINT targetCount, const CellRect* queries,
		UINT queryCount, CandidateRow* results) {
		// If the previous batch missed its deadline, do not wait on it again
		// or overwrite any GPU-owned memory. Its result is never reused.
		if (unusable || !Poll()) return false;
		if (FAILED(allocator->Reset()) || FAILED(commands->Reset(allocator.Get(), pipeline.Get()))) {
			unusable = true;
			return false;
		}
		const auto targetBytes = sizeof(CellRect) * targetCount;
		const auto queryBytes = sizeof(CellRect) * queryCount;
		const auto resultBytes = sizeof(CandidateRow) * queryCount;
		std::memcpy(mappedUpload, targets, targetBytes);
		std::memcpy(static_cast<char*>(mappedUpload) + targetBytes, queries, queryBytes);
		commands->CopyBufferRegion(input.Get(), 0, upload.Get(), 0, targetBytes + queryBytes);
		const auto readyInput = Transition(input.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		commands->ResourceBarrier(1, &readyInput);
		commands->SetComputeRootSignature(root.Get());
		const UINT constants[] = {targetCount, MaxCandidates};
		commands->SetComputeRoot32BitConstants(0, 2, constants, 0);
		commands->SetComputeRootShaderResourceView(1, input->GetGPUVirtualAddress());
		commands->SetComputeRootUnorderedAccessView(2, output->GetGPUVirtualAddress());
		commands->Dispatch(queryCount, 1, 1);
		const D3D12_RESOURCE_BARRIER copyReady[] = {
			Transition(input.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST),
			Transition(output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE)};
		commands->ResourceBarrier(2, copyReady);
		commands->CopyBufferRegion(readback.Get(), 0, output.Get(), 0, resultBytes);
		const auto resetOutput = Transition(output.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		commands->ResourceBarrier(1, &resetOutput);
		if (FAILED(commands->Close())) {
			unusable = true;
			return false;
		}
		ID3D12CommandList* run[] = {commands.Get()};
		pending = ++ticket;
		eventArmed = false;
		queue->ExecuteCommandLists(1, run);
		signaled = SUCCEEDED(queue->Signal(fence.Get(), pending));
		if (!signaled || !WaitOnce(BatchWaitMilliseconds)) return false;

		const D3D12_RANGE data{0, resultBytes};
		void* mapped = nullptr;
		if (FAILED(readback->Map(0, &data, &mapped)) || !mapped) return false;
		std::memcpy(results, mapped, resultBytes);
		const D3D12_RANGE noWrite{0, 0};
		readback->Unmap(0, &noWrite);
		return true;
	}

	bool Drain() {
		if (Poll()) return true;
		if (unusable && !pending) return true; // Removed device, no queue work survives.
		if (!signaled) signaled = SUCCEEDED(queue->Signal(fence.Get(), pending));
		WaitOnce(ShutdownWaitMilliseconds);
		return pending == 0;
	}
};

// Released on the game thread before D3D teardown, not by a global
// destructor after the resource registry has been destroyed.
QueueState* gState = nullptr;
ID3D12Device* gFailedInitialization = nullptr;
}

bool Run(const CellRect* targets, std::uint32_t targetCount, const CellRect* queries,
	std::uint32_t queryCount, CandidateRow* results) {
	if (!targets || !queries || !results || !targetCount || targetCount > MaxTargets ||
		!queryCount || queryCount > MaxQueries || IsDirect3DDeviceRemoved()) return false;
	for (std::uint32_t i = 0; i < targetCount; ++i) if (!IsOrdered(targets[i])) return false;
	for (std::uint32_t i = 0; i < queryCount; ++i) if (!IsOrdered(queries[i])) return false;
	ID3D12Device* device = GetDirect3DDevice();
	if (!device || device == gFailedInitialization) return false;
	if (gState && gState->device.Get() != device) {
		// Device recreation must use the new GPU and new resources.
		Shutdown();
		if (gState) return false;
	}
	if (!gState) {
		auto next = std::make_unique<QueueState>();
		if (!next->Initialize(device)) {
			gFailedInitialization = device;
			std::printf("[ProjectileBroadphaseGpu] initialization failed; using CPU\n");
			return false;
		}
		gState = next.release();
	}
	return gState->Dispatch(targets, targetCount, queries, queryCount, results);
}

void Shutdown() {
	gFailedInitialization = nullptr;
	if (!gState) return;
	if (gState->Drain()) {
		delete std::exchange(gState, nullptr);
	} else {
		// A live queue with no retirement confirmation is not safe to free.
		// Retain this one bounded allocation, never submit to it again, and
		// retry draining on next shutdown/device change.
		gState->unusable = true;
		std::printf("[ProjectileBroadphaseGpu] shutdown did not retire its queue; resources retained\n");
	}
}
}
