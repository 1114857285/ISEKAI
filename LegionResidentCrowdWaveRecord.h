#pragma once

#include "LegionResidentOrder.h"

#include <d3d12.h>
#include <d3d12shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

// Staging recorder only. It never submits, waits, reads a GPU buffer, or
// publishes gameplay state. The caller owns the scratch actor buffer, its
// epoch and initial contents, and the command list and fence lifetimes.
namespace LegionResidentCrowdWave {

struct ActorIdentity { std::uint32_t entity, generation; };
struct CandidateRef { std::uint32_t ordinal, entity, generation, reserved; };
struct CrowdQuery {
	float center[3]; std::uint32_t entity;
	float moveDirection[3]; std::uint32_t generation;
	float pressureDirection[3]; std::uint32_t faction;
	float safeFront[3]; std::uint32_t flags;
	float targetDistance, moveSpeedScale, forwardPressureScale, contactMoveScale;
	std::uint32_t candidateOffset, candidateCount, actorOrdinal, waveToken;
};

struct PoseCommit {
	float root[3]; std::uint32_t ordinal;
	std::uint32_t entity, generation, waveToken, flags;
};

struct PoseExpected {
	std::uint32_t ordinal, entity, generation, waveToken;
	float xzBounds[4];
	std::uint32_t extent, pad0, pad1, pad2;
};

struct SourceRow {
	LegionResidentOrder::Access footprint;
	CrowdQuery query;
};

struct Buffers {
	// Prepared by caller in UNORDERED_ACCESS state, retained through its fence.
	ID3D12Resource* actorScratch = nullptr;   // LiveActor, 32 bytes / dense ordinal.
	ID3D12Resource* crowdResults = nullptr;   // CrowdResult, 96 bytes / packed row.
	ID3D12Resource* poseReceipts = nullptr;   // LivePoseReceipt, 16 bytes / packed row.
	ID3D12Resource* approvedPoses = nullptr;  // GPU producer's PoseCommit, 32 bytes / packed row.
};

struct WaveRange { std::uint32_t rowOffset = 0, rowCount = 0, waveToken = 0; };

static_assert(sizeof(CrowdQuery) == 96 && offsetof(CrowdQuery, actorOrdinal) == 88);
static_assert(sizeof(CandidateRef) == 16 && sizeof(PoseCommit) == 32 && sizeof(PoseExpected) == 48);

namespace Detail {
using Microsoft::WRL::ComPtr;
constexpr std::uint32_t MaxActors = 4096;
constexpr std::uint32_t MaxRows = 4096;
constexpr std::uint32_t MaxCandidateRefs = 1u << 20u;
constexpr std::uint32_t GroupSize = 64;
constexpr std::uint32_t NoHit = (std::numeric_limits<std::uint32_t>::max)();

inline bool Finite(const float (&v)[3]) noexcept {
	return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

inline bool Matches(const ActorIdentity& id, std::uint32_t entity, std::uint32_t generation) noexcept {
	return entity && generation && id.entity == entity && id.generation == generation;
}

inline bool Inside(const LegionResidentOrder::Footprint& f, const float (&p)[3]) noexcept {
	if (f.extent == LegionResidentOrder::Extent::Unknown) return true;
	return f.extent == LegionResidentOrder::Extent::ClosedRect && p[0] >= f.bounds.minX && p[0] <= f.bounds.maxX &&
		p[2] >= f.bounds.minZ && p[2] <= f.bounds.maxZ;
}

struct PackedPlan {
	std::vector<WaveRange> waves;
	std::vector<CrowdQuery> queries;
	std::vector<PoseExpected> expected;
	// Native source row -> packed result row. The shader never consumes this.
	std::vector<std::uint32_t> sourceToPacked;
};

inline bool Pack(const SourceRow* rows, std::uint32_t rowCount, const CandidateRef* refs, std::uint32_t refCount,
	const ActorIdentity* identities, std::uint32_t actorCount, std::uint32_t firstToken, PackedPlan& output) {
	if (!rows || !rowCount || rowCount > MaxRows || !identities || !actorCount || actorCount > MaxActors ||
		(refCount && !refs) || refCount > MaxCandidateRefs || firstToken == 0) return false;
	std::vector<std::uint32_t> entityIds(actorCount);
	for (std::uint32_t i = 0; i < actorCount; ++i) {
		if (!identities[i].entity || !identities[i].generation) return false;
		entityIds[i] = identities[i].entity;
	}
	std::sort(entityIds.begin(), entityIds.end());
	if (std::adjacent_find(entityIds.begin(), entityIds.end()) != entityIds.end()) return false;
	std::vector<LegionResidentOrder::Access> access(rowCount);
	std::vector<std::uint32_t> assigned(rowCount);
	for (std::uint32_t i = 0; i < rowCount; ++i) access[i] = rows[i].footprint;
	std::uint32_t waveCount = 0;
	if (!LegionResidentOrder::AssignEarliestWaves(access.data(), rowCount, assigned.data(), assigned.size(), waveCount) ||
		!waveCount || waveCount - 1 > (std::numeric_limits<std::uint32_t>::max)() - firstToken) return false;

	// Check the actual GPU reads by ordinal too. A broad identity list that
	// intersects another write in the same wave is not proof of commutativity,
	// even when the two declared rectangles by themselves did not overlap.
	std::vector<std::uint32_t> writeWave(actorCount, NoHit), readWave(actorCount, NoHit);
	std::vector<std::uint32_t> counts(waveCount, 0u);
	for (std::uint32_t i = 0; i < rowCount; ++i) {
		const auto& query = rows[i].query;
		const auto actor = query.actorOrdinal;
		const auto wave = assigned[i];
		if (query.waveToken != 0 || query.faction > 2 || (query.flags & ~1u) != 0 ||
			actor >= actorCount || !Matches(identities[actor], query.entity, query.generation) ||
			!Finite(query.center) || !Finite(query.moveDirection) || !Finite(query.pressureDirection) || !Finite(query.safeFront) ||
			!std::isfinite(query.targetDistance) || !std::isfinite(query.contactMoveScale) ||
			!std::isfinite(query.moveSpeedScale) || !std::isfinite(query.forwardPressureScale) ||
			!Inside(access[i].reads, query.center) || access[i].writes.extent == LegionResidentOrder::Extent::Empty ||
			query.candidateOffset > refCount || query.candidateCount > refCount - query.candidateOffset) return false;
		if ((writeWave[actor] != NoHit && writeWave[actor] >= wave) ||
			(readWave[actor] != NoHit && readWave[actor] >= wave)) return false; // WAW / WAR
		std::uint32_t previous = 0;
		for (std::uint32_t n = 0; n < query.candidateCount; ++n) {
			const auto& ref = refs[query.candidateOffset + n];
			if (ref.reserved != 0 || ref.ordinal >= actorCount || (n && ref.ordinal <= previous) ||
				!Matches(identities[ref.ordinal], ref.entity, ref.generation) ||
				(writeWave[ref.ordinal] != NoHit && writeWave[ref.ordinal] >= wave)) return false; // RAW
			previous = ref.ordinal;
			auto& prior = readWave[ref.ordinal];
			if (prior == NoHit || prior < wave) prior = wave;
		}
		writeWave[actor] = wave;
		++counts[wave];
	}

	PackedPlan next;
	next.waves.resize(waveCount);
	next.queries.resize(rowCount);
	next.expected.resize(rowCount);
	next.sourceToPacked.resize(rowCount);
	std::vector<std::uint32_t> cursors(waveCount);
	std::uint32_t offset = 0;
	for (std::uint32_t wave = 0; wave < waveCount; ++wave) {
		if (!counts[wave]) return false;
		next.waves[wave] = {offset, counts[wave], firstToken + wave};
		cursors[wave] = offset;
		offset += counts[wave];
	}
	for (std::uint32_t i = 0; i < rowCount; ++i) {
		const auto wave = assigned[i];
		const auto packed = cursors[wave]++;
		next.queries[packed] = rows[i].query;
		next.queries[packed].waveToken = next.waves[wave].waveToken;
		const auto& q = next.queries[packed];
		const auto& writes = access[i].writes;
		next.expected[packed] = {q.actorOrdinal, q.entity, q.generation, q.waveToken,
			{writes.bounds.minX, writes.bounds.minZ, writes.bounds.maxX, writes.bounds.maxZ},
			writes.extent == LegionResidentOrder::Extent::ClosedRect ? 1u : 2u, 0u, 0u, 0u};
		next.sourceToPacked[i] = packed;
	}
	output = std::move(next);
	return true;
}

inline bool Owns(ID3D12Device* device, ID3D12DeviceChild* object) noexcept {
	ComPtr<ID3D12Device> actual;
	return device && object && SUCCEEDED(object->GetDevice(IID_PPV_ARGS(&actual))) && actual.Get() == device;
}

struct GpuRange { std::uint64_t begin, end; };

inline bool ValidateUav(ID3D12Device* device, ID3D12Resource* buffer, std::uint32_t count, std::uint32_t stride,
	GpuRange& range) noexcept {
	if (!Owns(device, buffer)) return false;
	const auto desc = buffer->GetDesc();
	if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || desc.SampleDesc.Count != 1 ||
		(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) == 0 ||
		desc.Width < static_cast<std::uint64_t>(count) * stride) return false;
	const auto address = buffer->GetGPUVirtualAddress();
	if (!address || address % D3D12_RAW_UAV_SRV_BYTE_ALIGNMENT != 0 ||
		desc.Width > (std::numeric_limits<std::uint64_t>::max)() - address) return false;
	range = {address, address + desc.Width};
	return true;
}

inline bool Overlap(GpuRange a, GpuRange b) noexcept { return a.begin < b.end && b.begin < a.end; }

inline bool Upload(ID3D12Device* device, const void* data, std::size_t bytes, std::size_t stride,
	ComPtr<ID3D12Resource>& buffer) {
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_UPLOAD;
	heap.CreationNodeMask = heap.VisibleNodeMask = 1;
	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = bytes ? bytes : stride;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr, IID_PPV_ARGS(&buffer)))) return false;
	const D3D12_RANGE noRead{0, 0};
	void* mapped = nullptr;
	if (FAILED(buffer->Map(0, &noRead, &mapped)) || !mapped) return false;
	if (bytes) std::memcpy(mapped, data, bytes);
	else std::memset(mapped, 0, stride);
	const D3D12_RANGE wrote{0, static_cast<SIZE_T>(desc.Width)};
	buffer->Unmap(0, &wrote);
	const auto gpu = buffer->GetGPUVirtualAddress();
	return gpu && gpu % D3D12_RAW_UAV_SRV_BYTE_ALIGNMENT == 0;
}

inline bool CheckShader(ID3DBlob* bytecode, bool fold) noexcept {
	ComPtr<ID3D12ShaderReflection> reflect;
	if (!bytecode || FAILED(D3DReflect(bytecode->GetBufferPointer(), bytecode->GetBufferSize(), IID_PPV_ARGS(&reflect)))) return false;
	UINT x = 0, y = 0, z = 0;
	reflect->GetThreadGroupSize(&x, &y, &z);
	D3D12_SHADER_DESC desc{};
	if (x != GroupSize || y != 1 || z != 1 || FAILED(reflect->GetDesc(&desc)) || desc.BoundResources != 5u) return false;
	const auto binding = [&](const char* name, D3D_SHADER_INPUT_TYPE type, UINT index) {
		D3D12_SHADER_INPUT_BIND_DESC b{};
		return SUCCEEDED(reflect->GetResourceBindingDescByName(name, &b)) && b.Type == type && b.BindCount == 1 &&
			b.BindPoint == index && b.Space == 0;
	};
	auto* constants = reflect->GetConstantBufferByName("LiveWaveDispatch");
	D3D12_SHADER_BUFFER_DESC words{};
	return constants && SUCCEEDED(constants->GetDesc(&words)) && words.Size == 8 * sizeof(UINT) &&
		binding("LiveWaveDispatch", D3D_SIT_CBUFFER, 0) && binding("liveActors", D3D_SIT_UAV_RWSTRUCTURED, 0) &&
		binding(fold ? "waveQueries" : "approvedPoses", D3D_SIT_STRUCTURED, 0) &&
		binding(fold ? "waveCandidates" : "expectedPoses", D3D_SIT_STRUCTURED, 1) &&
		binding(fold ? "waveResults" : "poseReceipts", D3D_SIT_UAV_RWSTRUCTURED, 1);
}

inline bool Pipeline(ID3D12Device* device, ID3D12RootSignature* root, bool fold, ComPtr<ID3D12PipelineState>& pso) {
	ComPtr<ID3DBlob> code;
	if (FAILED(D3DCompileFromFile(fold ? L"Res/legion_resident_crowd_wave_cs.hlsl" : L"Res/legion_resident_pose_commit_cs.hlsl",
		nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS |
		D3DCOMPILE_IEEE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_WARNINGS_ARE_ERRORS,
		0, &code, nullptr)) || !CheckShader(code.Get(), fold)) return false;
	D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
	desc.pRootSignature = root;
	desc.CS = {code->GetBufferPointer(), code->GetBufferSize()};
	return SUCCEEDED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pso)));
}

inline bool Root(ID3D12Device* device, ComPtr<ID3D12RootSignature>& root) {
	std::array<D3D12_ROOT_PARAMETER, 5> p{};
	p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	p[0].Constants = {0, 0, 8};
	for (UINT i = 0; i < 2; ++i) {
		p[1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		p[1 + i].Descriptor.ShaderRegister = i;
		p[3 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
		p[3 + i].Descriptor.ShaderRegister = i;
	}
	D3D12_ROOT_SIGNATURE_DESC desc{};
	desc.NumParameters = static_cast<UINT>(p.size());
	desc.pParameters = p.data();
	ComPtr<ID3DBlob> encoded;
	return SUCCEEDED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &encoded, nullptr)) &&
		SUCCEEDED(device->CreateRootSignature(0, encoded->GetBufferPointer(), encoded->GetBufferSize(), IID_PPV_ARGS(&root)));
}

inline void OrderUav(ID3D12GraphicsCommandList* cmd, ID3D12Resource* buffer) noexcept {
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
	barrier.UAV.pResource = buffer;
	cmd->ResourceBarrier(1, &barrier);
}

inline void Transition(ID3D12GraphicsCommandList* cmd, ID3D12Resource* buffer, D3D12_RESOURCE_STATES before,
	D3D12_RESOURCE_STATES after) noexcept {
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition = {buffer, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
	cmd->ResourceBarrier(1, &barrier);
}
} // namespace Detail

// Single-use owner. Keep it alive and unmoved until all commands it records
// are retired. In particular closing a list is NOT permission to free its
// private uploads. Immutable metadata is copied before recording. Actual pose
// rows are produced on the GPU between the recorded fold and commit calls;
// the commit verifies them against the only permitted actor and footprint.
class Recorder {
public:
	Recorder() = default;
	Recorder(const Recorder&) = delete;
	Recorder& operator=(const Recorder&) = delete;
	Recorder(Recorder&&) = delete;
	Recorder& operator=(Recorder&&) = delete;

	bool Prepare(ID3D12Device* device, Buffers buffers, const SourceRow* source, std::uint32_t rowCount,
		const CandidateRef* refs, std::uint32_t refCount, const ActorIdentity* identities, std::uint32_t actorCount,
		std::uint32_t firstWaveToken) {
		if (!device || mDevice) return false;
		Detail::PackedPlan next;
		Detail::GpuRange a{}, f{}, r{}, p{};
		if (!Detail::Pack(source, rowCount, refs, refCount, identities, actorCount, firstWaveToken, next) ||
			!Detail::ValidateUav(device, buffers.actorScratch, actorCount, 32, a) ||
			!Detail::ValidateUav(device, buffers.crowdResults, rowCount, 96, f) ||
			!Detail::ValidateUav(device, buffers.poseReceipts, rowCount, 16, r) ||
			!Detail::ValidateUav(device, buffers.approvedPoses, rowCount, sizeof(PoseCommit), p) ||
			Detail::Overlap(a, f) || Detail::Overlap(a, r) || Detail::Overlap(a, p) ||
			Detail::Overlap(f, r) || Detail::Overlap(f, p) || Detail::Overlap(r, p)) return false;

		Detail::ComPtr<ID3D12RootSignature> root;
		Detail::ComPtr<ID3D12PipelineState> fold, commit;
		Detail::ComPtr<ID3D12Resource> queries, candidates, expected;
		if (!Detail::Root(device, root) || !Detail::Pipeline(device, root.Get(), true, fold) ||
			!Detail::Pipeline(device, root.Get(), false, commit) ||
			!Detail::Upload(device, next.queries.data(), sizeof(CrowdQuery) * next.queries.size(), sizeof(CrowdQuery), queries) ||
			!Detail::Upload(device, refs, sizeof(CandidateRef) * refCount, sizeof(CandidateRef), candidates) ||
			!Detail::Upload(device, next.expected.data(), sizeof(PoseExpected) * next.expected.size(), sizeof(PoseExpected), expected)) return false;

		mDevice = device;
		mActor = buffers.actorScratch;
		mResult = buffers.crowdResults;
		mReceipt = buffers.poseReceipts;
		mPoses = buffers.approvedPoses;
		mRoot = std::move(root);
		mFold = std::move(fold);
		mCommit = std::move(commit);
		mQueries = std::move(queries);
		mCandidates = std::move(candidates);
		mExpected = std::move(expected);
		mPlan = std::move(next);
		mActorCount = actorCount;
		mRowCount = rowCount;
		mCandidateCount = refCount;
		return true;
	}

	WaveRange NextWave() const noexcept { return mNext < mPlan.waves.size() ? mPlan.waves[mNext] : WaveRange{}; }
	std::uint32_t PackedRowForSource(std::uint32_t source) const noexcept {
		return source < mPlan.sourceToPacked.size() ? mPlan.sourceToPacked[source] : Detail::NoHit;
	}
	bool FinishedRecording() const noexcept { return mDevice && mNext == mPlan.waves.size() && !mFoldPendingCommit; }

	bool RecordNextFold(ID3D12GraphicsCommandList* cmd) noexcept {
		if (!CanRecord(cmd) || mFoldPendingCommit) return false;
		mList = cmd;
		Detail::OrderUav(cmd, mActor.Get());
		Record(cmd, true);
		Detail::OrderUav(cmd, mResult.Get());
		// Close this read before a later pose dispatch writes the same table.
		Detail::OrderUav(cmd, mActor.Get());
		mFoldPendingCommit = true;
		return true;
	}
	bool RecordNextCommit(ID3D12GraphicsCommandList* cmd) noexcept {
		if (!CanRecord(cmd) || !mFoldPendingCommit) return false;
		// A matching GPU producer has populated this wave's private packed rows
		// since the fold. Receipts must be honored before publishing scratch;
		// rejecting a row does not undo other valid rows in the GPU dispatch.
		Detail::Transition(cmd, mPoses.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		Record(cmd, false);
		Detail::Transition(cmd, mPoses.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		Detail::OrderUav(cmd, mActor.Get());
		Detail::OrderUav(cmd, mReceipt.Get());
		mFoldPendingCommit = false;
		++mNext;
		return true;
	}

private:
	bool CanRecord(ID3D12GraphicsCommandList* cmd) const noexcept {
		return mDevice && mNext < mPlan.waves.size() && (!mList || mList == cmd) && Detail::Owns(mDevice.Get(), cmd) &&
			(cmd->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT || cmd->GetType() == D3D12_COMMAND_LIST_TYPE_COMPUTE);
	}

	void Record(ID3D12GraphicsCommandList* cmd, bool fold) const noexcept {
		const auto wave = mPlan.waves[mNext];
		const UINT words[] = {wave.rowOffset, wave.rowCount, mRowCount, fold ? mCandidateCount : 0u,
			mActorCount, mRowCount, wave.waveToken, 0u};
		cmd->SetComputeRootSignature(mRoot.Get());
		cmd->SetPipelineState(fold ? mFold.Get() : mCommit.Get());
		cmd->SetComputeRoot32BitConstants(0, 8, words, 0);
		cmd->SetComputeRootShaderResourceView(1, (fold ? mQueries.Get() : mPoses.Get())->GetGPUVirtualAddress());
		cmd->SetComputeRootShaderResourceView(2, (fold ? mCandidates.Get() : mExpected.Get())->GetGPUVirtualAddress());
		cmd->SetComputeRootUnorderedAccessView(3, mActor->GetGPUVirtualAddress());
		cmd->SetComputeRootUnorderedAccessView(4, (fold ? mResult.Get() : mReceipt.Get())->GetGPUVirtualAddress());
		cmd->Dispatch((wave.rowCount + Detail::GroupSize - 1) / Detail::GroupSize, 1, 1);
	}

	Detail::ComPtr<ID3D12Device> mDevice;
	Detail::ComPtr<ID3D12RootSignature> mRoot;
	Detail::ComPtr<ID3D12PipelineState> mFold, mCommit;
	Detail::ComPtr<ID3D12Resource> mQueries, mCandidates, mExpected, mPoses, mActor, mResult, mReceipt;
	Detail::PackedPlan mPlan;
	ID3D12GraphicsCommandList* mList = nullptr;
	std::uint32_t mActorCount = 0, mRowCount = 0, mCandidateCount = 0;
	std::size_t mNext = 0;
	bool mFoldPendingCommit = false;
};

} // namespace LegionResidentCrowdWave
