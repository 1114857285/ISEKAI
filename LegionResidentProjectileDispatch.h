#pragma once

#include "LegionResidentProjectileBodyAbi.h"
#include "LegionResidentProjectileGuardAbi.h"
#include "LegionResidentProjectileIntentAbi.h"
#include "LegionResidentProjectileLaunchAbi.h"
#include "LegionResidentProjectileOrderedCommitAbi.h"
#include "LegionResidentProjectileCandidatesAbi.h"
#include "LegionResidentProjectileOrderedSampleAbi.h"
#include "LegionResidentProjectileWorldAbi.h"

#include <d3d12.h>
#include <d3d12shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>

namespace LegionResidentProjectileDispatch {
namespace WorldAbi = LegionResidentProjectileWorldAbi;
namespace BodyAbi = LegionResidentProjectileBodyAbi;
namespace IntentAbi = LegionResidentProjectileIntentAbi;

// The compiled kernels call StructuredBuffer.GetDimensions. Do not replace
// these sized table descriptors with root GPU virtual addresses: root views
// carry no size. DirectX Resource Binding / Root Descriptor restrictions:
// https://microsoft.github.io/DirectX-Specs/d3d/ResourceBinding.html
// Caller owns live heap slots, resource states/barriers and fences. The
// recorder neither creates storage, submits, waits, maps nor reads results.
struct BufferView {
	ID3D12Resource* resource = nullptr;
	std::uint64_t firstElement = 0;
	std::uint32_t elementCount = 0;
};

namespace Detail {
using Microsoft::WRL::ComPtr;
template<class Contract, class = void>
inline constexpr UINT GroupSize = 64;
template<class Contract>
inline constexpr UINT GroupSize<Contract, std::void_t<decltype(Contract::ThreadsX)>> = Contract::ThreadsX;
struct Binding { const char* name; UINT reg, stride; bool uav; };

inline bool Covers(std::uint32_t base, std::uint32_t count, std::uint32_t limit) noexcept {
	return count != 0u && base <= limit && count <= limit - base;
}

struct ShaftContract {
	using Dispatch = WorldAbi::Dispatch;
	static constexpr const wchar_t* Path = L"Res/legion_resident_projectile_world_cs.hlsl";
	static constexpr const char* Entry = "ShaftMain";
	static constexpr const char* Constants = "ProjectileWorldDispatch";
	inline static constexpr std::array<Binding, 5> Bindings{{
		{"worldSegments", 0, sizeof(BodyAbi::Segment), false}, {"worldCatalogs", 2, sizeof(WorldAbi::Catalog), false},
		{"worldBodies", 3, sizeof(WorldAbi::Body), false}, {"worldTerrain", 4, sizeof(WorldAbi::Terrain), false},
		{"shaftResults", 0, sizeof(WorldAbi::ShaftResult), true},
	}};
	static bool Valid(const Dispatch& d, const std::array<std::uint32_t, 5>& n) noexcept {
		return d.phaseToken && d.worldRevision && d.epoch && !d.reserved0 && !d.reserved1 &&
			Covers(d.rowBase, d.rowCount, n[0]) && Covers(d.rowBase, d.rowCount, n[4]) && d.catalogIndex < n[1];
	}
	static std::uint32_t Work(const Dispatch& d) noexcept { return d.rowCount; }
};

struct AccessContract {
	using Dispatch = WorldAbi::Dispatch;
	static constexpr const wchar_t* Path = ShaftContract::Path;
	static constexpr const char* Entry = "AccessMain";
	static constexpr const char* Constants = ShaftContract::Constants;
	inline static constexpr std::array<Binding, 11> Bindings{{
		{"worldSegments", 0, sizeof(BodyAbi::Segment), false}, {"accessJobs", 1, sizeof(BodyAbi::Job), false},
		{"worldCatalogs", 2, sizeof(WorldAbi::Catalog), false}, {"worldBodies", 3, sizeof(WorldAbi::Body), false},
		{"worldTerrain", 4, sizeof(WorldAbi::Terrain), false}, {"accessMotion", 5, 32, false},
		{"accessResidents", 6, 80, false}, {"accessShapes", 7, sizeof(BodyAbi::Shape), false},
		{"accessCombatActors", 8, sizeof(BodyAbi::CombatActor), false}, {"accessActorScopes", 9, sizeof(WorldAbi::ActorScope), false},
		{"accessResults", 1, sizeof(BodyAbi::Access), true},
	}};
	static bool Valid(const Dispatch& d, const std::array<std::uint32_t, 11>& n) noexcept {
		return d.phaseToken && d.worldRevision && d.epoch && !d.reserved0 && !d.reserved1 &&
			Covers(d.rowBase, d.rowCount, n[1]) && d.catalogIndex < n[2];
	}
	static std::uint32_t Work(const Dispatch& d) noexcept { return d.rowCount; }
};

struct BodyContract {
	using Dispatch = BodyAbi::Dispatch;
	static constexpr const wchar_t* Path = L"Res/legion_resident_projectile_body_cs.hlsl";
	static constexpr const char* Entry = "main";
	static constexpr const char* Constants = "ProjectileBodyDispatch";
	inline static constexpr std::array<Binding, 8> Bindings{{
		{"bodyJobs", 0, sizeof(BodyAbi::Job), false}, {"segments", 1, sizeof(BodyAbi::Segment), false},
		{"finalMotion", 2, 32, false}, {"residentActors", 3, 80, false},
		{"bodyShapes", 4, sizeof(BodyAbi::Shape), false}, {"combatActors", 5, sizeof(BodyAbi::CombatActor), false},
		{"bodyAccess", 6, sizeof(BodyAbi::Access), false}, {"actorCandidates", 0, sizeof(BodyAbi::Candidate), true},
	}};
	static bool Valid(const Dispatch& d, const std::array<std::uint32_t, 8>& n) noexcept {
		return d.phaseToken && d.worldRevision && d.residentEpoch && !d.reserved0 && !d.reserved1 && !d.reserved2 &&
			Covers(d.jobBase, d.jobCount, n[0]);
	}
	static std::uint32_t Work(const Dispatch& d) noexcept { return d.jobCount; }
};

struct IntentContract {
	using Dispatch = IntentAbi::Dispatch;
	static constexpr const wchar_t* Path = L"Res/legion_resident_projectile_intent_cs.hlsl";
	static constexpr const char* Entry = "IntentMain";
	static constexpr const char* Constants = "ProjectileIntentDispatch";
	inline static constexpr std::array<Binding, 12> Bindings{{
		{"intentSegments", 0, sizeof(BodyAbi::Segment), false}, {"intentShafts", 1, sizeof(WorldAbi::ShaftResult), false},
		{"intentSlices", 2, sizeof(IntentAbi::Slice), false}, {"intentJobs", 3, sizeof(BodyAbi::Job), false},
		{"intentBodies", 4, sizeof(BodyAbi::Candidate), false}, {"intentActors", 5, sizeof(BodyAbi::CombatActor), false},
		{"worldCatalogs", 6, sizeof(WorldAbi::Catalog), false}, {"worldBodies", 7, sizeof(WorldAbi::Body), false},
		{"worldTerrain", 8, sizeof(WorldAbi::Terrain), false},
		{"intentPlates", 9, sizeof(LegionResidentProjectileGuardAbi::Plate), false}, {"intentMotion", 10, 32u, false},
		{"intentResults", 0, sizeof(IntentAbi::Result), true},
	}};
	static bool Valid(const Dispatch& d, const std::array<std::uint32_t, 12>& n) noexcept {
		return d.phaseToken && d.worldRevision && d.epoch && !d.reserved0 && !d.reserved1 && !d.reserved2 &&
			Covers(d.rowBase, d.rowCount, n[0]) && Covers(d.rowBase, d.rowCount, n[1]) &&
			Covers(d.rowBase, d.rowCount, n[2]) && Covers(d.rowBase, d.rowCount, n[11]);
	}
	static std::uint32_t Work(const Dispatch& d) noexcept { return d.rowCount; }
};

struct OrderedGeometryContract {
	using Dispatch = WorldAbi::Dispatch;
	static constexpr const wchar_t* Path = L"Res/legion_resident_projectile_geometry_cs.hlsl";
	static constexpr const char* Entry = "ProjectileGeometryMain";
	static constexpr const char* Constants = "ProjectileWorldDispatch";
	inline static constexpr std::array<Binding, 5> Bindings{{
		{"projectileGeometrySeeds", 0, 96u, false}, {"projectileGeometryMotion", 1, 32u, false},
		{"projectileGeometryResidents", 2, 80u, false}, {"projectileGeometryRows", 0, 112u, true},
		{"projectileGeometryAudit", 1, 4u, true},
	}};
	static bool Valid(const Dispatch& d, const std::array<std::uint32_t, Bindings.size()>& n) noexcept {
		return !d.rowBase && d.rowCount && d.rowCount <= 4096u && d.rowCount == n[0] && d.rowCount == n[3] &&
			d.phaseToken && d.worldRevision && d.epoch && n[1] && n[2] && n[4] >= 72u &&
			!d.catalogIndex && !d.reserved0 && !d.reserved1;
	}
	static std::uint32_t Work(const Dispatch& d) noexcept { return d.rowCount; }
};

struct OrderedSamplesContract {
	using Dispatch = WorldAbi::Dispatch;
	static constexpr const wchar_t* Path = L"Res/legion_resident_projectile_ordered_samples_cs.hlsl";
	static constexpr const char* Entry = "OrderedSamplesMain";
	static constexpr const char* Constants = IntentContract::Constants; // shared t6–t8 world tracer mode
	inline static constexpr std::array<Binding, 9> Bindings{{
		{"orderedSampleSegments", 0, sizeof(BodyAbi::Segment), false}, {"orderedSampleFlights", 1, 80, false},
		{"orderedSampleJobs", 2, sizeof(LegionResidentProjectileOrderedSampleAbi::Job), false},
		{"orderedSampleGeometry", 3, 112u, false}, {"worldCatalogs", 6, sizeof(WorldAbi::Catalog), false},
		{"worldBodies", 7, sizeof(WorldAbi::Body), false}, {"worldTerrain", 8, sizeof(WorldAbi::Terrain), false},
		{"orderedSamplePlates", 9, sizeof(LegionResidentProjectileGuardAbi::Plate), false},
		{"orderedSamples", 0, sizeof(LegionResidentProjectileOrderedSampleAbi::Sample), true},
	}};
	static bool Valid(const Dispatch& d, const std::array<std::uint32_t, Bindings.size()>& n) noexcept {
		return d.phaseToken && d.worldRevision && d.epoch && !d.reserved0 && !d.reserved1 &&
			n[0] == n[1] && Covers(d.rowBase, d.rowCount, n[2]) &&
			Covers(d.rowBase, d.rowCount, n[8]) && d.catalogIndex < n[4];
	}
	static std::uint32_t Work(const Dispatch& d) noexcept { return d.rowCount; }
};

struct OrderedReceiptContract {
	using Dispatch = WorldAbi::Dispatch;
	static constexpr const wchar_t* Path = L"Res/legion_resident_projectile_ordered_receipt_cs.hlsl";
	static constexpr const char* Entry = "OrderedReceiptMain";
	static constexpr const char* Constants = "OrderedSampleReceiptDispatch";
	inline static constexpr std::array<Binding, 2> Bindings{{
		{"receiptSamples", 0, sizeof(LegionResidentProjectileOrderedSampleAbi::Sample), false},
		{"orderedSampleReceipt", 0, sizeof(LegionResidentProjectileOrderedSampleAbi::Receipt), true},
	}};
	static bool Valid(const Dispatch& d, const std::array<std::uint32_t, 2>& n) noexcept {
		return d.phaseToken && d.worldRevision && d.epoch && !d.reserved0 && !d.reserved1 &&
			Covers(d.rowBase, d.rowCount, n[0]) && n[1] == 1u;
	}
	static std::uint32_t Work(const Dispatch&) noexcept { return 64u; } // one reduction group
};

struct ProjectileCandidatesContract {
	using AbiScope = LegionResidentProjectileCandidatesAbi::ActorScope;
	using Dispatch = LegionResidentProjectileCandidatesAbi::Dispatch;
	static constexpr const wchar_t* Path = L"Res/legion_resident_projectile_candidates_cs.hlsl";
	static constexpr const char* Entry = "ProjectileCandidatesMain";
	static constexpr const char* Constants = "ProjectileCandidatesDispatch";
	inline static constexpr std::array<Binding, 7> Bindings{{
		{"candidateSegments", 0, sizeof(BodyAbi::Segment), false}, {"candidateGeometry", 1, 112u, false},
		{"candidateActorScope", 2, sizeof(AbiScope), false}, {"candidateGeometryWitness", 3, 96u, false},
		{"candidateResults", 0, sizeof(LegionResidentProjectileCandidatesAbi::Result), true},
		{"candidateEntries", 1, sizeof(LegionResidentProjectileCandidatesAbi::Entry), true},
		{"candidateDiagnostics", 2, sizeof(LegionResidentProjectileCandidatesAbi::Diagnostic), true},
	}};
	static bool Valid(const Dispatch& d, const std::array<std::uint32_t, Bindings.size()>& n) noexcept {
		return d.segmentCount && d.segmentCount <= 512u && d.actorCount && d.actorCount <= 4096u &&
			!d.reserved0 && !d.reserved1 && d.phaseToken && d.epoch && d.revision && (d.visit[0] || d.visit[1]) &&
			Covers(d.segmentBase, d.segmentCount, n[0]) && n[1] == d.actorCount && n[2] == d.actorCount && n[3] == d.actorCount &&
			Covers(d.segmentBase, d.segmentCount, n[4]) &&
			Covers(d.segmentBase, d.segmentCount, n[5] / LegionResidentProjectileCandidatesAbi::EntriesPerFlight) &&
			Covers(d.segmentBase, d.segmentCount, n[6]);
	}
	static std::uint32_t Work(const Dispatch& d) noexcept { return d.segmentCount * 64u; }
};

struct DeviceSamplesContract {
	using Dispatch = WorldAbi::Dispatch;
	static constexpr const wchar_t* Path = L"Res/legion_resident_projectile_device_samples_cs.hlsl";
	static constexpr const char* Entry = "DeviceSamplesMain";
	static constexpr const char* Constants = IntentContract::Constants;
	inline static constexpr std::array<Binding, 13> Bindings{{
		{"orderedSampleSegments", 0, sizeof(BodyAbi::Segment), false}, {"orderedSampleFlights", 1, 80u, false},
		{"deviceCandidateResults", 2, 80u, false}, {"orderedSampleGeometry", 3, 112u, false},
		{"deviceCandidateEntries", 4, 16u, false}, {"deviceSampleActors", 5, 32u, false},
		{"worldCatalogs", 6, sizeof(WorldAbi::Catalog), false}, {"worldBodies", 7, sizeof(WorldAbi::Body), false},
		{"worldTerrain", 8, sizeof(WorldAbi::Terrain), false}, {"orderedSamplePlates", 9, sizeof(LegionResidentProjectileGuardAbi::Plate), false},
		{"deviceSampleFlights", 10, 48u, false}, {"deviceSamplePriorHits", 11, 4u, false},
		{"orderedSamples", 0, sizeof(LegionResidentProjectileOrderedSampleAbi::Sample), true},
	}};
	static bool Valid(const Dispatch& d, const std::array<std::uint32_t, Bindings.size()>& n) noexcept {
		return d.rowCount && d.rowCount <= 512u && d.phaseToken && d.worldRevision && d.epoch && !d.reserved0 && !d.reserved1 &&
			Covers(d.rowBase, d.rowCount, n[0]) && n[0] == n[1] && n[0] == n[2] && n[0] == n[10] &&
			n[3] == n[5] && n[3] == n[9] && n[4] == n[12] &&
			Covers(d.rowBase, d.rowCount, n[12] / LegionResidentProjectileCandidatesAbi::EntriesPerFlight) && d.catalogIndex < n[6];
	}
	static std::uint32_t Work(const Dispatch& d) noexcept { return d.rowCount * 64u; }
};

struct OrderedCommitContract {
	using Dispatch = LegionResidentProjectileOrderedCommitAbi::Dispatch;
	static constexpr const wchar_t* Path = L"Res/legion_resident_projectile_ordered_commit_cs.hlsl";
	static constexpr const char* Entry = "OrderedCommitMain";
	static constexpr const char* Constants = IntentContract::Constants;
	static constexpr UINT ThreadsX = 1u;
	inline static constexpr UINT FlightKickSlots = 4096u;
	inline static constexpr UINT FlightKickScratchStride = 32u, FlightKickMailboxStride = 64u;
	inline static constexpr std::array<Binding, 26> Bindings{{
		{"transactionActorSeed", 0, sizeof(LegionResidentProjectileOrderedCommitAbi::Actor), false},
		{"transactionFlights", 1, sizeof(LegionResidentProjectileOrderedCommitAbi::Flight), false},
		{"transactionShafts", 2, sizeof(WorldAbi::ShaftResult), false},
		{"transactionSamples", 3, sizeof(LegionResidentProjectileOrderedSampleAbi::Sample), false},
		{"transactionRawSlots", 4, sizeof(LegionResidentProjectileOrderedCommitAbi::RawSlot), false},
		{"transactionPlan", 5, sizeof(LegionResidentProjectileOrderedCommitAbi::BatchPlan), false},
		{"worldCatalogs", 6, sizeof(WorldAbi::Catalog), false}, {"worldBodies", 7, sizeof(WorldAbi::Body), false},
		{"worldTerrain", 8, sizeof(WorldAbi::Terrain), false},
		{"transactionSplashSpecs", 9, sizeof(LegionResidentProjectileOrderedCommitAbi::SplashSpec), false},
		{"transactionSplashActorSeed", 10, sizeof(LegionResidentProjectileOrderedCommitAbi::SplashActorSeed), false},
		{"transactionSegments", 11, sizeof(BodyAbi::Segment), false},
		{"transactionGeometry", 12, 112u, false}, {"transactionResidents", 13, 80u, false},
		{"transactionLaunchActorSeed", 14, sizeof(LegionResidentProjectileLaunchAbi::Actor), false},
		{"transactionLaunchFlights", 15, sizeof(LegionResidentProjectileLaunchAbi::FlightMetadata), false},
		{"transactionCandidates", 16, sizeof(LegionResidentProjectileCandidatesAbi::Result), false},
		{"transactionCandidateDiagnostics", 17, sizeof(LegionResidentProjectileCandidatesAbi::Diagnostic), false},
		{"transactionActorScratch", 0, sizeof(LegionResidentProjectileOrderedCommitAbi::Actor), true},
		{"transactionSlotScratch", 1, sizeof(LegionResidentProjectileOrderedCommitAbi::SlotResult), true},
		{"transactionReceipt", 2, sizeof(LegionResidentProjectileOrderedCommitAbi::BatchReceipt), true},
		{"transactionSplashScratch", 3, sizeof(LegionResidentProjectileOrderedCommitAbi::SplashScratch), true},
		{"transactionSplashEffects", 4, sizeof(LegionResidentProjectileOrderedCommitAbi::SplashEffect), true},
		{"transactionLaunchActorScratch", 5, sizeof(LegionResidentProjectileLaunchAbi::Actor), true},
		{"transactionKickScratch", 6, FlightKickScratchStride, true},
		{"transactionKickMailbox", 7, FlightKickMailboxStride, true},
	}};
	static bool Valid(const Dispatch& d, const std::array<std::uint32_t, Bindings.size()>& n) noexcept {
		return d.rowBase == 0u && d.rowCount && d.rowCount <= 512u && d.rowCount == n[4] && d.rowCount == n[19] &&
			d.phaseToken && d.worldRevision && d.epoch && !d.reserved0 && !d.reserved1 && d.catalogIndex < n[6] &&
			n[0] == n[12] && n[0] == n[18] && n[1] == n[2] && n[1] == n[11] && n[5] == 1u && n[20] == 1u &&
			(n[16] == 1u || n[16] == n[1]) && n[17] == n[16] &&
			((n[14] == 1u && n[15] == 1u && n[23] == 1u) || (n[14] == n[0] && n[15] == n[1] && n[23] == n[0])) &&
			((n[24] == 1u && n[25] == 1u) ||
			 (n[25] == FlightKickSlots && (n[24] == 1u || n[24] == n[0])));
	}
	static std::uint32_t Work(const Dispatch&) noexcept { return 1u; } // walk all native dense slots in one lane
};

template<class T>
inline bool OnDevice(T* child, ID3D12Device* expected) noexcept {
	ComPtr<ID3D12Device> actual;
	return child && SUCCEEDED(child->GetDevice(IID_PPV_ARGS(&actual))) && actual.Get() == expected;
}

inline bool ValidView(BufferView b, const Binding& binding, ID3D12Device* expected) noexcept {
	if (!b.resource || !b.elementCount || !OnDevice(b.resource, expected)) return false;
	const auto desc = b.resource->GetDesc();
	if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || desc.Format != DXGI_FORMAT_UNKNOWN || desc.SampleDesc.Count != 1 ||
		(binding.uav ? !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) : (desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))) return false;
	const auto elements = desc.Width / binding.stride;
	return b.firstElement <= elements && b.elementCount <= elements - b.firstElement;
}

template<class Contract>
inline bool MatchesShader(ID3DBlob* code) noexcept {
	ComPtr<ID3D12ShaderReflection> reflect;
	if (!code || FAILED(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(&reflect)))) return false;
	UINT x = 0, y = 0, z = 0;
	reflect->GetThreadGroupSize(&x, &y, &z);
	D3D12_SHADER_DESC shader{};
	if (x != GroupSize<Contract> || y != 1 || z != 1 || FAILED(reflect->GetDesc(&shader)) ||
		shader.BoundResources != Contract::Bindings.size() + 1) return false;
	const auto bindingMatches = [&reflect](const char* name, D3D_SHADER_INPUT_TYPE type, UINT reg) {
		D3D12_SHADER_INPUT_BIND_DESC b{};
		return SUCCEEDED(reflect->GetResourceBindingDescByName(name, &b)) && b.Type == type && b.BindCount == 1 && b.BindPoint == reg && b.Space == 0;
	};
	for (const auto& b : Contract::Bindings)
		if (!bindingMatches(b.name, b.uav ? D3D_SIT_UAV_RWSTRUCTURED : D3D_SIT_STRUCTURED, b.reg)) return false;
	const auto constants = reflect->GetConstantBufferByName(Contract::Constants);
	D3D12_SHADER_BUFFER_DESC layout{};
	return constants && SUCCEEDED(constants->GetDesc(&layout)) && layout.Size == sizeof(typename Contract::Dispatch) &&
		bindingMatches(Contract::Constants, D3D_SIT_CBUFFER, 0);
}

template<class Contract>
inline bool Compile(ComPtr<ID3DBlob>& code) {
	return SUCCEEDED(D3DCompileFromFile(Contract::Path, nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, Contract::Entry, "cs_5_0",
		D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_IEEE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 |
		D3DCOMPILE_WARNINGS_ARE_ERRORS, 0, &code, nullptr)) && MatchesShader<Contract>(code.Get());
}
}

template<class Contract>
class Pipeline {
public:
	using Dispatch = typename Contract::Dispatch;
	static constexpr UINT DescriptorCount = static_cast<UINT>(Contract::Bindings.size());
	static constexpr UINT ThreadsX = Detail::GroupSize<Contract>;
	using Views = std::array<BufferView, DescriptorCount>;
	static_assert(sizeof(Dispatch) == 12u * sizeof(UINT) && std::is_trivially_copyable_v<Dispatch>);

	class Table {
		friend class Pipeline;
		const Pipeline* mOwner = nullptr;
		std::uint64_t mEpoch = 0;
		ID3D12DescriptorHeap* mHeap = nullptr;
		D3D12_GPU_DESCRIPTOR_HANDLE mGpu{};
		std::array<std::uint32_t, DescriptorCount> mCounts{};
	};

	Pipeline() = default;
	Pipeline(const Pipeline&) = delete;
	Pipeline& operator=(const Pipeline&) = delete;

	// Single recording/device owner. Do not implicitly destroy an in-flight PSO
	// when a different device is supplied; release it explicitly after idle.
	bool Ensure(ID3D12Device* device) {
		if (!device) return false;
		if (mDevice) return device == mDevice.Get() && mRoot && mPipeline;
		if (mAttempted) return false;
		mAttempted = true;

		Detail::ComPtr<ID3DBlob> code;
		if (!Detail::Compile<Contract>(code)) return false;
		std::array<D3D12_DESCRIPTOR_RANGE, DescriptorCount> ranges{};
		for (UINT i = 0; i < DescriptorCount; ++i) {
			const auto b = Contract::Bindings[i];
			ranges[i] = {b.uav ? D3D12_DESCRIPTOR_RANGE_TYPE_UAV : D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1u, b.reg, 0u, i};
		}
		std::array<D3D12_ROOT_PARAMETER, 2> params{};
		params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		params[0].Constants = {0, 0, static_cast<UINT>(sizeof(Dispatch) / sizeof(UINT))};
		params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		params[1].DescriptorTable = {DescriptorCount, ranges.data()};
		D3D12_ROOT_SIGNATURE_DESC rootDesc{};
		rootDesc.NumParameters = static_cast<UINT>(params.size());
		rootDesc.pParameters = params.data();
		Detail::ComPtr<ID3DBlob> serialized;
		Detail::ComPtr<ID3D12RootSignature> root;
		if (FAILED(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr)) ||
			FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root)))) return false;
		D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
		desc.pRootSignature = root.Get();
		desc.CS = {code->GetBufferPointer(), code->GetBufferSize()};
		Detail::ComPtr<ID3D12PipelineState> pso;
		if (FAILED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pso)))) return false;
		mDevice = device;
		mRoot = std::move(root);
		mPipeline = std::move(pso);
		return true;
	}

	// Supply real buffers including capacity for logically empty catalogs. Never
	// write these slots while any submitted command references them. Validate
	// all input/output views before writing the first descriptor.
	bool WriteTable(ID3D12DescriptorHeap* heap, UINT firstDescriptor, const Views& views, Table& table) const {
		table = {};
		if (!mDevice || !Detail::OnDevice(heap, mDevice.Get())) return false;
		const auto heapDesc = heap->GetDesc();
		if (heapDesc.Type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV || !(heapDesc.Flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE) ||
			!Detail::Covers(firstDescriptor, DescriptorCount, heapDesc.NumDescriptors)) return false;
		const UINT stride = mDevice->GetDescriptorHandleIncrementSize(heapDesc.Type);
		const auto cpu = heap->GetCPUDescriptorHandleForHeapStart();
		const auto gpu = heap->GetGPUDescriptorHandleForHeapStart();
		const auto lastByteOffset = std::uint64_t(firstDescriptor + DescriptorCount - 1u) * stride;
		if (!stride || !cpu.ptr || !gpu.ptr || lastByteOffset > (std::numeric_limits<SIZE_T>::max)() - cpu.ptr ||
			lastByteOffset > (std::numeric_limits<UINT64>::max)() - gpu.ptr) return false;

		for (UINT i = 0; i < DescriptorCount; ++i) {
			const auto b = Contract::Bindings[i];
			if (!Detail::ValidView(views[i], b, mDevice.Get())) return false;
			for (UINT j = 0; j < i; ++j)
				if ((b.uav || Contract::Bindings[j].uav) && views[i].resource == views[j].resource) return false;
		}
		for (UINT i = 0; i < DescriptorCount; ++i) {
			const auto b = Contract::Bindings[i];
			const auto view = views[i];
			const D3D12_CPU_DESCRIPTOR_HANDLE dest{cpu.ptr + SIZE_T(firstDescriptor + i) * stride};
			if (b.uav) {
				D3D12_UNORDERED_ACCESS_VIEW_DESC d{};
				d.Format = DXGI_FORMAT_UNKNOWN;
				d.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
				d.Buffer.FirstElement = view.firstElement;
				d.Buffer.NumElements = view.elementCount;
				d.Buffer.StructureByteStride = b.stride;
				mDevice->CreateUnorderedAccessView(view.resource, nullptr, &d, dest);
			} else {
				D3D12_SHADER_RESOURCE_VIEW_DESC d{};
				d.Format = DXGI_FORMAT_UNKNOWN;
				d.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
				d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
				d.Buffer.FirstElement = view.firstElement;
				d.Buffer.NumElements = view.elementCount;
				d.Buffer.StructureByteStride = b.stride;
				mDevice->CreateShaderResourceView(view.resource, &d, dest);
			}
			table.mCounts[i] = view.elementCount;
		}
		table.mOwner = this;
		table.mEpoch = mEpoch;
		table.mHeap = heap;
		table.mGpu.ptr = gpu.ptr + std::uint64_t(firstDescriptor) * stride;
		return true;
	}

	// Call after transitioning every producer SRV/output UAV. The caller must
	// order this output before a consumer/copy, and restore its own descriptor
	// heap and root/PSO state when needed. Access/Body require a proven unique
	// candidate write map; bounds checks in shader do not prove row disjointness.
	bool CanRecord(ID3D12GraphicsCommandList* cmd, const Dispatch& dispatch, const Table& table) const {
		if (!cmd || !mDevice || !mRoot || !mPipeline || table.mOwner != this || table.mEpoch != mEpoch || !table.mHeap ||
			!table.mGpu.ptr || !Contract::Valid(dispatch, table.mCounts)) return false;
		const auto count = Contract::Work(dispatch);
		const auto groups = (std::uint64_t(count) + ThreadsX - 1u) / ThreadsX;
		return groups && groups <= D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION &&
			(cmd->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT || cmd->GetType() == D3D12_COMMAND_LIST_TYPE_COMPUTE) &&
			Detail::OnDevice(cmd, mDevice.Get());
	}

	bool Record(ID3D12GraphicsCommandList* cmd, const Dispatch& dispatch, const Table& table) const {
		if (!CanRecord(cmd, dispatch, table)) return false;
		const auto groups = (std::uint64_t(Contract::Work(dispatch)) + ThreadsX - 1u) / ThreadsX;
		ID3D12DescriptorHeap* heaps[]{table.mHeap};
		cmd->SetDescriptorHeaps(1, heaps);
		cmd->SetComputeRootSignature(mRoot.Get());
		cmd->SetPipelineState(mPipeline.Get());
		cmd->SetComputeRoot32BitConstants(0, static_cast<UINT>(sizeof(Dispatch) / sizeof(UINT)), &dispatch, 0);
		cmd->SetComputeRootDescriptorTable(1, table.mGpu);
		cmd->Dispatch(static_cast<UINT>(groups), 1, 1);
		return true;
	}

	// Must be called only after all submitted command lists that reference the
	// pipeline are completed (or discarded before submission).
	void ReleaseAfterIdle() noexcept {
		mPipeline.Reset();
		mRoot.Reset();
		mDevice.Reset();
		mAttempted = false;
		if (++mEpoch == 0u) ++mEpoch;
	}

private:
	Detail::ComPtr<ID3D12Device> mDevice;
	Detail::ComPtr<ID3D12RootSignature> mRoot;
	Detail::ComPtr<ID3D12PipelineState> mPipeline;
	std::uint64_t mEpoch = 1;
	bool mAttempted = false;
};

using ShaftPipeline = Pipeline<Detail::ShaftContract>;
using AccessPipeline = Pipeline<Detail::AccessContract>;
using BodyPipeline = Pipeline<Detail::BodyContract>;
using IntentPipeline = Pipeline<Detail::IntentContract>;
using OrderedSamplesPipeline = Pipeline<Detail::OrderedSamplesContract>;
using OrderedGeometryPipeline = Pipeline<Detail::OrderedGeometryContract>;
using ProjectileCandidatesPipeline = Pipeline<Detail::ProjectileCandidatesContract>;
using DeviceSamplesPipeline = Pipeline<Detail::DeviceSamplesContract>;
using OrderedReceiptPipeline = Pipeline<Detail::OrderedReceiptContract>;
using OrderedCommitPipeline = Pipeline<Detail::OrderedCommitContract>;
}
