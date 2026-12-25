#pragma once

#include "D3D12ComputeBufferUtils.h"
#include "Direct3D12.h"
#include "FrameResources.h"
#include "PrimitiveRenderer.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <d3dcompiler.h>
#include <vector>

// The production Far rig remains the source of the templates. One dispatch
// expands compact presentation state into the existing PrimitiveRenderer
// instance ABI. Both raster passes can bind the same GPU vertex range.
class BattlefieldGpuVisualRig {
public:
	static constexpr uint32_t SampleCount = 65;
	static constexpr uint32_t PaletteCount = 11;
	static constexpr uint32_t InstanceStride = sizeof(DirectX::XMFLOAT4) * 13;
	struct Soldier {
		DirectX::XMFLOAT4 rotation, positionScale, phaseWalkBob;
		std::array<DirectX::XMFLOAT4, PaletteCount> palette;
	};
	static constexpr uint32_t NoResidentMotionIndex = UINT32_MAX;
	static void SetResidentMotionIndex(Soldier& soldier, uint32_t index) {
		// A raw integer token, not a phase parameter. Zero preserves the CPU root.
		const uint32_t encoded = index == NoResidentMotionIndex ? 0u : index + 1u;
		std::memcpy(&soldier.phaseWalkBob.w, &encoded, sizeof(encoded));
	}
	struct Part {
		DirectX::XMFLOAT4 material;
		uint32_t tint = 0;
		float bobWeight = 0.0f;
		uint32_t padding[2]{};
	};
	struct TemplatePart {
		PrimitiveMeshKind kind;
		Part part;
		std::array<DirectX::XMFLOAT4X4, SampleCount> poses;
	};
	struct DrawBatch {
		PrimitiveMeshKind kind;
		D3D12_VERTEX_BUFFER_VIEW view;
		uint32_t count;
	};
	struct ProfileKey {
		uint32_t species, equipment, appearance;
		bool operator==(const ProfileKey& other) const {
			return species == other.species && equipment == other.equipment && appearance == other.appearance;
		}
	};
	static constexpr uint32_t NoProfile = UINT32_MAX;

	bool Begin() {
		ResetFrame();
		const auto frame = FrameResources::GetStats();
		if (frame.slots == 0 || frame.slots > slots_.size() || frame.activeFrameIndex >= frame.slots ||
			IsDirect3DDeviceRemoved()) return false;
		auto& slot = slots_[frame.activeFrameIndex];
		if (slot.fence > frame.activeBeginCompletedFence || !EnsurePipeline() || !EnsureTemplates()) return false;
		if (!slot.output)
			slot.output = D3D12CreateDefaultBuffer(MaxInstances * InstanceStride,
				D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON,
				GpuResourceOwnerKind::FeatureOwned, "BattlefieldGpuVisual.Output", L"Battlefield GPU Visual Instances");
		if (!slot.output || !slot.inputs.Ensure(InputBytes, "BattlefieldGpuVisual.FrameInput")) return false;
		frameSlot_ = &slot;
		return true;
	}

	void ResetFrame() {
		frameSlot_ = nullptr;
		soldierCount_ = 0;
		partCount_ = 0;
		batches_.clear();
		for (auto& profile : profiles_) profile.soldiers.clear();
	}

	uint32_t FindProfile(const ProfileKey& key) const {
		for (uint32_t i = 0; i < profiles_.size(); ++i)
			if (profiles_[i].key == key) return i;
		return NoProfile;
	}

	uint32_t AddProfile(const ProfileKey& key, std::vector<TemplatePart>& entries) {
		if (profiles_.size() == MaxProfiles || entries.empty() || entries.size() > MaxPartsPerProfile ||
			entries.size() > MaxTemplateParts - templatePartCount_) return NoProfile;
		std::stable_sort(entries.begin(), entries.end(),
			[](const auto& a, const auto& b) { return a.kind < b.kind; });
		Profile profile{};
		profile.key = key;
		profile.partCount = static_cast<uint32_t>(entries.size());
		for (const auto& entry : entries) {
			if (profile.ranges.empty() || profile.ranges.back().kind != entry.kind)
				profile.ranges.push_back({entry.kind, templatePartCount_, 0});
			++profile.ranges.back().count;
			std::memcpy(templates_.data + templatePartCount_ * sizeof(Part), &entry.part, sizeof(Part));
			std::memcpy(templates_.data + PoseOffset + templatePartCount_ * sizeof(entry.poses),
				entry.poses.data(), sizeof(entry.poses));
			++templatePartCount_;
		}
		profiles_.push_back(std::move(profile));
		return static_cast<uint32_t>(profiles_.size() - 1);
	}

	uint32_t Queue(uint32_t profileIndex, const Soldier& soldier) {
		if (!frameSlot_ || profileIndex >= profiles_.size() || soldierCount_ == MaxSoldiers) return 0;
		auto& profile = profiles_[profileIndex];
		if (profile.partCount > MaxInstances - partCount_) return 0;
		profile.soldiers.push_back(soldier);
		++soldierCount_;
		partCount_ += profile.partCount;
		return profile.partCount;
	}

	// Call once with the frame command list, before either draw pass. Begin()
	// allocates every fixed GPU resource before the caller may drop CPU parts.
	void Record(ID3D12GraphicsCommandList* cmd, uint32_t baseMaterialFlags,
		D3D12_GPU_VIRTUAL_ADDRESS residentMotion = 0, uint32_t residentMotionCount = 0) {
		if (!partCount_ || !frameSlot_ || !cmd) return;
		auto& slot = *frameSlot_;
		pending_.clear();
		jobScratch_.clear();
		uint32_t firstSoldier = 0;
		for (const auto& profile : profiles_) {
			const auto count = static_cast<uint32_t>(profile.soldiers.size());
			if (!count) continue;
			std::memcpy(slot.inputs.data + firstSoldier * sizeof(Soldier),
				profile.soldiers.data(), count * sizeof(Soldier));
			for (const auto& group : profile.ranges)
				pending_.push_back({group.kind, {0, count * group.count, group.first, group.count, firstSoldier}});
			firstSoldier += count;
		}
		std::stable_sort(pending_.begin(), pending_.end(),
			[](const auto& a, const auto& b) { return a.kind < b.kind; });
		uint32_t firstOutput = 0;
		for (auto& item : pending_) {
			item.job.firstOutput = firstOutput;
			jobScratch_.push_back(item.job);
			if (batches_.empty() || batches_.back().kind != item.kind) {
				batches_.push_back({ item.kind,
					{slot.output->GetGPUVirtualAddress() + firstOutput * InstanceStride, 0, InstanceStride}, 0 });
			}
			firstOutput += item.job.outputCount;
			batches_.back().count += item.job.outputCount;
			batches_.back().view.SizeInBytes += item.job.outputCount * InstanceStride;
		}
		std::memcpy(slot.inputs.data + JobOffset, jobScratch_.data(), jobScratch_.size() * sizeof(Job));
		// The producer and this dispatch are ordered on the same frame list. No
		// address or count is retained for a later submission/physical slot.
		const uint32_t constants[] = {static_cast<uint32_t>(jobScratch_.size()), partCount_, baseMaterialFlags,
			SampleCount, residentMotion ? residentMotionCount : 0u};
		cmd->SetComputeRootSignature(root_);
		cmd->SetPipelineState(pipeline_);
		cmd->SetComputeRoot32BitConstants(0, _countof(constants), constants, 0);
		cmd->SetComputeRootShaderResourceView(1, slot.inputs.resource->GetGPUVirtualAddress());
		cmd->SetComputeRootShaderResourceView(2, slot.inputs.resource->GetGPUVirtualAddress() + JobOffset);
		cmd->SetComputeRootShaderResourceView(3, templates_.resource->GetGPUVirtualAddress());
		cmd->SetComputeRootShaderResourceView(4, templates_.resource->GetGPUVirtualAddress() + PoseOffset);
		cmd->SetComputeRootUnorderedAccessView(5, slot.output->GetGPUVirtualAddress());
		// A valid SRV is always bound. With no resident result the shader count is
		// zero and this placeholder buffer is never indexed as motion data.
		cmd->SetComputeRootShaderResourceView(6, residentMotion ? residentMotion : slot.inputs.resource->GetGPUVirtualAddress());
		cmd->Dispatch((partCount_ + 63) / 64, 1, 1);
		// RenderGraph owns UAV -> vertex input -> COMMON. This buffer and
		// persistently mapped input stay owned until submission retires.
		// The dispatch is still recording. The shared DIRECT queue signals on submission.
		slot.fence = GetD3D12FrameConnectionStats().currentFenceValue + 1;
	}

	const std::vector<DrawBatch>& Batches() const { return batches_; }
	ID3D12Resource* OutputResource() const { return frameSlot_ ? frameSlot_->output : nullptr; }
	uint32_t SoldierCount() const { return soldierCount_; }
	uint32_t PartCount() const { return partCount_; }

	void Shutdown() {
		ResetFrame();
		for (auto& slot : slots_) {
			slot.inputs.Release();
			ReleaseD3D12ObjectAfterGpuIdle(slot.output, "BattlefieldGpuVisual.Output");
			slot = {};
		}
		templates_.Release();
		ReleaseD3D12ObjectAfterGpuIdle(pipeline_, "BattlefieldGpuVisual.Pipeline");
		ReleaseD3D12ObjectAfterGpuIdle(root_, "BattlefieldGpuVisual.Root");
		pipeline_ = nullptr;
		root_ = nullptr;
		attempted_ = false;
		profiles_.clear();
		templatePartCount_ = 0;
	}

private:
	static constexpr uint32_t MaxSoldiers = 1024;
	static constexpr uint32_t MaxProfiles = 64;
	static constexpr uint32_t MaxPartsPerProfile = 40;
	static constexpr uint32_t MaxTemplateParts = MaxProfiles * MaxPartsPerProfile;
	static constexpr uint32_t MaxInstances = MaxSoldiers * MaxPartsPerProfile;
	struct Job { uint32_t firstOutput, outputCount, firstPart, partsPerSoldier, firstSoldier; };
	struct PendingJob { PrimitiveMeshKind kind; Job job; };
	struct Range { PrimitiveMeshKind kind; uint32_t first, count; };
	struct Profile {
		ProfileKey key{};
		uint32_t partCount = 0;
		std::vector<Range> ranges;
		std::vector<Soldier> soldiers;
	};
	static_assert(sizeof(Soldier) == 14 * 16 && sizeof(Part) == 32 && sizeof(Job) == 20);
	static constexpr size_t JobOffset = (MaxSoldiers * sizeof(Soldier) + 255u) & ~size_t(255u);
	static constexpr size_t InputBytes = JobOffset + MaxTemplateParts * sizeof(Job);
	static constexpr size_t PoseOffset = (MaxTemplateParts * sizeof(Part) + 255u) & ~size_t(255u);
	static constexpr size_t TemplateBytes = PoseOffset + MaxTemplateParts * SampleCount * sizeof(DirectX::XMFLOAT4X4);

	struct Upload {
		ID3D12Resource* resource = nullptr;
		uint8_t* data = nullptr;

		bool Ensure(size_t size, const char* tag) {
			if (resource && data) return true;
			auto* device = GetDirect3DDevice();
			if (!device) return false;
			D3D12_RESOURCE_DESC desc{};
			desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
			desc.Width = size;
			desc.Height = 1;
			desc.DepthOrArraySize = 1;
			desc.MipLevels = 1;
			desc.SampleDesc.Count = 1;
			desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
			const auto heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
			if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
				D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&resource)))) return false;
			const D3D12_RANGE cpuRead{0, 0};
			void* mapped = nullptr;
			if (FAILED(resource->Map(0, &cpuRead, &mapped)) || !mapped) {
				resource->Release();
				resource = nullptr;
				return false;
			}
			data = static_cast<uint8_t*>(mapped);
			RegisterGpuResource(resource, GpuResourceCategory::UploadBuffer, GpuResourceOwnerKind::FeatureOwned,
				size, tag, L"Battlefield GPU Visual Upload");
			return true;
		}
		void Release() {
			if (resource) {
				resource->Unmap(0, nullptr);
				ReleaseD3D12ObjectAfterGpuIdle(resource, "BattlefieldGpuVisual.Upload");
			}
			resource = nullptr;
			data = nullptr;
		}
	};
	struct FrameSlot { Upload inputs; ID3D12Resource* output = nullptr; uint64_t fence = 0; };
	bool EnsureTemplates() {
		return templates_.Ensure(TemplateBytes, "BattlefieldGpuVisual.CompactFarClipBank");
	}
	bool EnsurePipeline() {
		if (attempted_) return root_ && pipeline_;
		attempted_ = true;
		auto* device = GetDirect3DDevice();
		if (!device) return false;
		D3D12_ROOT_PARAMETER parameters[7]{};
		parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		parameters[0].Constants = {0, 0, 5};
		for (uint32_t i = 0; i < 4; ++i) {
			parameters[i + 1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
			parameters[i + 1].Descriptor.ShaderRegister = i;
		}
		parameters[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
		parameters[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		parameters[6].Descriptor.ShaderRegister = 4;
		D3D12_ROOT_SIGNATURE_DESC desc{};
		desc.NumParameters = _countof(parameters);
		desc.pParameters = parameters;
		ID3DBlob* signature = nullptr;
		const auto result = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, nullptr);
		if (FAILED(result) || !signature) return false;
		const auto rootResult = device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(),
			IID_PPV_ARGS(&root_));
		signature->Release();
		if (FAILED(rootResult) || !root_) return false;
		ID3DBlob* shader = nullptr;
		ID3DBlob* errors = nullptr;
		const HRESULT shaderResult = D3DCompileFromFile(L"Res/battlefield_visual_rig_cs.hlsl", nullptr,
			D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_1", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &shader, &errors);
		if (errors) {
			std::printf("[BattlefieldGpuVisual] shader %.*s\n", static_cast<int>(errors->GetBufferSize()),
				static_cast<const char*>(errors->GetBufferPointer()));
			errors->Release();
		}
		if (FAILED(shaderResult) || !shader) return false;
		D3D12_COMPUTE_PIPELINE_STATE_DESC pipelineDesc{};
		pipelineDesc.pRootSignature = root_;
		pipelineDesc.CS = {shader->GetBufferPointer(), shader->GetBufferSize()};
		const HRESULT pipelineResult = device->CreateComputePipelineState(&pipelineDesc, IID_PPV_ARGS(&pipeline_));
		shader->Release();
		return SUCCEEDED(pipelineResult) && pipeline_;
	}

	Upload templates_;
	std::array<FrameSlot, 4> slots_;
	FrameSlot* frameSlot_ = nullptr;
	ID3D12RootSignature* root_ = nullptr;
	ID3D12PipelineState* pipeline_ = nullptr;
	bool attempted_ = false;
	uint32_t templatePartCount_ = 0;
	uint32_t soldierCount_ = 0;
	uint32_t partCount_ = 0;
	std::vector<Profile> profiles_;
	std::vector<PendingJob> pending_;
	std::vector<Job> jobScratch_;
	std::vector<DrawBatch> batches_;
};
