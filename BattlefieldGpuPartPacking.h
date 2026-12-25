#pragma once

#include "D3D12ComputeBufferUtils.h"
#include "Direct3D12.h"
#include "FrameResources.h"
#include "LegionResidentMotion.h"
#include "PrimitiveRenderer.h"
#include "UploadManager.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <d3dcompiler.h>
#include <type_traits>
#include <vector>

// Packs the exact CPU-authored modular parts into the existing raster instance ABI.
// Main and shadow passes keep their former stable per-kind order. A mixed-alpha
// kind gets a compact shadow range while an opaque kind shares its main range.
class BattlefieldGpuPartPacking {
public:
	struct DrawBatch {
		PrimitiveMeshKind kind{};
		D3D12_VERTEX_BUFFER_VIEW mainView{};
		uint32_t mainCount = 0;
		D3D12_VERTEX_BUFFER_VIEW shadowView{};
		uint32_t shadowCount = 0;
		bool dynamicReceiver = false;
	};

	// Optional metadata in the exact same order as the source parts. Token is
	// the same-step result row plus one; zero keeps the authored CPU matrix.
	struct ResidentRootBinding {
		DirectX::XMFLOAT3 sourceRoot{};
		uint32_t token = 0, entity = 0, generation = 0;
	};

	bool Prepare(const std::vector<PrimitiveDirectInstanceDesc>& instances, uint32_t baseMaterialFlags,
		const std::vector<ResidentRootBinding>* residentBindings = nullptr) {
		ResetFrame();
		if (instances.empty()) return false;
		if (instances.size() > MaxParts || baseMaterialFlags > MaxMaterialFlags) return Reject("batch_size_or_material_flags");
		const auto frame = FrameResources::GetStats();
		if (frame.activeFrameIndex >= slots_.size() || frame.activeFrameIndex >= frame.slots ||
			GetD3D12RecordingCommandSlot() != static_cast<int>(frame.activeFrameIndex) ||
			IsDirect3DDeviceRemoved()) return Reject("recording_slot_unavailable");
		auto& slot = slots_[frame.activeFrameIndex];
		if (slot.fence > frame.activeBeginCompletedFence) return Reject("slot_in_flight");
		if (!EnsurePipeline()) return Reject("compute_pipeline_unavailable");

		struct KindGroup {
			uint32_t mainCount = 0, shadowCount = 0;
			uint32_t mainStart = 0, shadowStart = 0;
			bool dynamicReceiver = false;
		};
		std::array<KindGroup, kPrimitiveMeshKindCount> kinds{};
		for (const auto& instance : instances) {
			const auto kind = static_cast<size_t>(instance.kind);
			if (kind >= kinds.size() || instance.materialFlags > MaxMaterialFlags) return Reject("unsupported_kind_or_material_flags");
			auto& group = kinds[kind];
			++group.mainCount;
			if (instance.alpha >= 0.999f) ++group.shadowCount;
			group.dynamicReceiver = group.dynamicReceiver || instance.entityId != 0;
		}

		const auto partCount = static_cast<uint32_t>(instances.size());
		uint32_t nextMain = 0, nextShadow = partCount;
		for (auto& group : kinds) {
			group.mainStart = nextMain;
			nextMain += group.mainCount;
			group.shadowStart = group.mainStart;
			if (group.shadowCount && group.shadowCount < group.mainCount) {
				group.shadowStart = nextShadow;
				nextShadow += group.shadowCount;
			}
		}
		if (!EnsureOutput(slot, nextShadow)) return Reject("gpu_output_unavailable");

		const auto sourceBytes = instances.size() * sizeof(PrimitiveDirectInstanceDesc);
		const auto destinationBytes = instances.size() * sizeof(Destination);
		const auto input = UploadManager::AllocateTransient(sourceBytes + destinationBytes, 16);
		if (!input) return Reject("transient_upload_unavailable");

		const auto gpuAddress = slot.output->GetGPUVirtualAddress();
		const auto view = [=](uint32_t start, uint32_t count) -> D3D12_VERTEX_BUFFER_VIEW {
			if (!count) return {};
			return {gpuAddress + static_cast<UINT64>(start) * InstanceStride, count * InstanceStride, InstanceStride};
		};
		std::array<Destination, kPrimitiveMeshKindCount> cursors{};
		for (size_t kind = 0; kind < kinds.size(); ++kind) {
			const auto& group = kinds[kind];
			if (!group.mainCount) continue;
			batches_.push_back({static_cast<PrimitiveMeshKind>(kind), view(group.mainStart, group.mainCount),
				group.mainCount, view(group.shadowStart, group.shadowCount), group.shadowCount, group.dynamicReceiver});
			cursors[kind] = {group.mainStart, group.shadowStart >= partCount ? group.shadowStart : NoShadowCopy};
		}

		destinations_.resize(instances.size());
		for (size_t i = 0; i < instances.size(); ++i) {
			const auto& instance = instances[i];
			auto& cursor = cursors[static_cast<size_t>(instance.kind)];
			const bool separateShadow = cursor.shadow != NoShadowCopy && instance.alpha >= 0.999f;
			destinations_[i] = {cursor.main++, separateShadow ? cursor.shadow++ : NoShadowCopy};
		}
		std::memcpy(input.cpuAddress, instances.data(), sourceBytes);
		std::memcpy(input.cpuAddress + sourceBytes, destinations_.data(), destinationBytes);
		source_ = input.gpuAddress;
		destination_ = input.gpuAddress + sourceBytes;
		if (residentBindings && residentBindings->size() == instances.size() &&
			std::any_of(residentBindings->begin(), residentBindings->end(), [](const ResidentRootBinding& x) { return x.token != 0; })) {
			const auto bytes = residentBindings->size() * sizeof(ResidentRootBinding);
			// Keep the existing packing input usable when the optional sidecar
			// does not fit in this physical slot's bounded transient upload.
			if (const auto sidecar = UploadManager::AllocateTransient(bytes, 16)) {
				std::memcpy(sidecar.cpuAddress, residentBindings->data(), bytes);
				residentBindings_ = sidecar.gpuAddress;
			}
		}
		frameSlot_ = &slot;
		partCount_ = partCount;
		outputCount_ = nextShadow;
		baseMaterialFlags_ = baseMaterialFlags;
		return true;
	}

	void ResetFrame() {
		frameSlot_ = nullptr;
		partCount_ = outputCount_ = baseMaterialFlags_ = 0;
		source_ = destination_ = residentBindings_ = 0;
		batches_.clear();
	}

	void Record(ID3D12GraphicsCommandList* cmd,
		D3D12_GPU_VIRTUAL_ADDRESS residentMotion = 0, uint32_t residentMotionCount = 0,
		D3D12_GPU_VIRTUAL_ADDRESS residentReceipt = 0) {
		if (!cmd || !partCount_ || !frameSlot_) return;
		const bool bindResident = residentBindings_ && residentMotion && residentMotionCount &&
			residentMotionCount <= LegionResidentMotion::MaxResidentActors;
		const bool writeReceipt = bindResident && residentReceipt;
		const uint32_t constants[] = {partCount_, baseMaterialFlags_, bindResident ? residentMotionCount : 0u, writeReceipt ? 1u : 0u};
		const auto output = frameSlot_->output->GetGPUVirtualAddress();
		cmd->SetComputeRootSignature(root_);
		cmd->SetPipelineState(pipeline_);
		cmd->SetComputeRoot32BitConstants(0, _countof(constants), constants, 0);
		cmd->SetComputeRootShaderResourceView(1, source_);
		cmd->SetComputeRootShaderResourceView(2, destination_);
		cmd->SetComputeRootUnorderedAccessView(3, output);
		// With count=0 both optional descriptors are valid placeholders and
		// cannot be indexed. The caller supplies only a same-step, same-list view.
		cmd->SetComputeRootShaderResourceView(4, bindResident ? residentBindings_ : source_);
		cmd->SetComputeRootShaderResourceView(5, bindResident ? residentMotion : source_);
		// Caller supplies a zero-initialized 20-word same-list UAV, with words
		// 16–19 reserved for packing. Without opt-in, u1 is never accessed.
		cmd->SetComputeRootUnorderedAccessView(6, writeReceipt ? residentReceipt : output);
		cmd->Dispatch((partCount_ + 63u) / 64u, 1, 1);
		frameSlot_->fence = GetD3D12FrameConnectionStats().currentFenceValue + 1;
	}

	ID3D12Resource* OutputResource() const { return frameSlot_ ? frameSlot_->output : nullptr; }
	bool HasResidentBindings() const { return residentBindings_ != 0; }
	const std::vector<DrawBatch>& Batches() const { return batches_; }
	uint32_t PartCount() const { return partCount_; }
	uint32_t OutputInstanceCount() const { return outputCount_; }

	void Shutdown() {
		ResetFrame();
		for (auto& slot : slots_) {
			ReleaseD3D12ObjectAfterGpuIdle(slot.output, "BattlefieldGpuPartPacking.Output");
			slot = {};
		}
		ReleaseD3D12ObjectAfterGpuIdle(pipeline_, "BattlefieldGpuPartPacking.Pipeline");
		ReleaseD3D12ObjectAfterGpuIdle(root_, "BattlefieldGpuPartPacking.Root");
		root_ = nullptr;
		pipeline_ = nullptr;
		attempted_ = false;
	}

private:
	static bool Reject(const char* reason) {
		static const char* last = nullptr;
		if (last != reason) {
			std::printf("[BattlefieldGpuPartPacking] fallback=%s\n", reason);
			last = reason;
		}
		return false;
	}
	static constexpr uint32_t InstanceStride = sizeof(DirectX::XMFLOAT4) * 13u;
	static constexpr uint32_t MaxParts = 65536u;
	static constexpr uint32_t MaxMaterialFlags = 0x00ffffffu;
	static constexpr uint32_t NoShadowCopy = UINT32_MAX;
	struct Destination { uint32_t main, shadow; };
	struct FrameSlot { ID3D12Resource* output = nullptr; uint32_t capacity = 0; uint64_t fence = 0; };
	static_assert(std::is_trivially_copyable_v<PrimitiveDirectInstanceDesc> &&
		std::is_standard_layout_v<PrimitiveDirectInstanceDesc> && sizeof(PrimitiveDirectInstanceDesc) == 128 &&
		offsetof(PrimitiveDirectInstanceDesc, world) == 4 && offsetof(PrimitiveDirectInstanceDesc, color) == 68 &&
		offsetof(PrimitiveDirectInstanceDesc, roughness) == 84 && offsetof(PrimitiveDirectInstanceDesc, metallic) == 88 &&
		offsetof(PrimitiveDirectInstanceDesc, alpha) == 92 && offsetof(PrimitiveDirectInstanceDesc, textureTiling) == 96 &&
		offsetof(PrimitiveDirectInstanceDesc, materialFlags) == 100 && offsetof(PrimitiveDirectInstanceDesc, entityId) == 104 &&
		offsetof(PrimitiveDirectInstanceDesc, surfaceStain) == 112 &&
		sizeof(Destination) == 8, "Battlefield part packing shader ABI must match CPU structures.");
	static_assert(std::is_trivially_copyable_v<ResidentRootBinding> && std::is_standard_layout_v<ResidentRootBinding> &&
		sizeof(ResidentRootBinding) == 24 && offsetof(ResidentRootBinding, token) == 12 &&
		offsetof(ResidentRootBinding, entity) == 16 && offsetof(ResidentRootBinding, generation) == 20);

	static bool EnsureOutput(FrameSlot& slot, uint32_t required) {
		if (slot.capacity >= required) return true;
		const uint32_t capacity = (required + 4095u) & ~4095u;
		auto* output = D3D12CreateDefaultBuffer(static_cast<uint64_t>(capacity) * InstanceStride,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON,
			GpuResourceOwnerKind::FeatureOwned, "BattlefieldGpuPartPacking.Output", L"Battlefield Packed Instances");
		if (!output) return false;
		ReleaseD3D12ObjectAfterGpuIdle(slot.output, "BattlefieldGpuPartPacking.Output");
		slot.output = output;
		slot.capacity = capacity;
		return true;
	}

	bool EnsurePipeline() {
		if (attempted_) return root_ && pipeline_;
		attempted_ = true;
		auto* device = GetDirect3DDevice();
		if (!device) return false;
		D3D12_ROOT_PARAMETER parameters[7]{};
		parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		parameters[0].Constants = {0, 0, 4};
		for (uint32_t i = 0; i < 2; ++i) {
			parameters[i + 1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
			parameters[i + 1].Descriptor.ShaderRegister = i;
		}
		parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
		parameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		parameters[4].Descriptor.ShaderRegister = 2;
		parameters[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		parameters[5].Descriptor.ShaderRegister = 4;
		parameters[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
		parameters[6].Descriptor.ShaderRegister = 1;
		D3D12_ROOT_SIGNATURE_DESC desc{};
		desc.NumParameters = _countof(parameters);
		desc.pParameters = parameters;
		ID3DBlob* signature = nullptr;
		const HRESULT serialize = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, nullptr);
		if (FAILED(serialize) || !signature) return false;
		const HRESULT create = device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(),
			IID_PPV_ARGS(&root_));
		signature->Release();
		if (FAILED(create) || !root_) return false;

		ID3DBlob* shader = nullptr;
		ID3DBlob* messages = nullptr;
		const HRESULT compile = D3DCompileFromFile(L"Res/battlefield_gpu_part_packing_cs.hlsl", nullptr,
			D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_1",
			D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &shader, &messages);
		if (messages) {
			std::printf("[BattlefieldGpuPartPacking] shader %.*s\n", static_cast<int>(messages->GetBufferSize()),
				static_cast<const char*>(messages->GetBufferPointer()));
			messages->Release();
		}
		if (FAILED(compile) || !shader) return false;
		D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};
		pipeline.pRootSignature = root_;
		pipeline.CS = {shader->GetBufferPointer(), shader->GetBufferSize()};
		const HRESULT built = device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&pipeline_));
		shader->Release();
		return SUCCEEDED(built) && pipeline_;
	}

	std::array<FrameSlot, 4> slots_{};
	FrameSlot* frameSlot_ = nullptr;
	ID3D12RootSignature* root_ = nullptr;
	ID3D12PipelineState* pipeline_ = nullptr;
	D3D12_GPU_VIRTUAL_ADDRESS source_ = 0, destination_ = 0, residentBindings_ = 0;
	uint32_t partCount_ = 0, outputCount_ = 0, baseMaterialFlags_ = 0;
	bool attempted_ = false;
	std::vector<DrawBatch> batches_;
	std::vector<Destination> destinations_;
};
