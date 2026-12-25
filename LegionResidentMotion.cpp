#include "LegionResidentMotion.h"
#include "LegionResidentHardFirstWitness.h"
#include "LegionResidentMotorWitness.h"

#include "D3D12ComputeBufferUtils.h"
#include "Direct3D12.h"
#include "FrameResources.h"
#include "LegionResidentMotionCapture.h"
#include "LegionResidentProjectileBodyFrame.h"
#include "LegionResidentProjectileOrderedCommitFrame.h"
#include "LegionResidentProjectileOrderedCommitInputs.h"
#include "LegionResidentProjectileOrderedFrame.h"
#include "LegionResidentProjectileOrderedInputs.h"
#include "LegionResidentProjectilePhaseCapture.h"
#include "LegionResidentProjectileShaftFrame.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <wrl/client.h>

bool IsD3D12ActiveMainRecordingList(const ID3D12GraphicsCommandList*) noexcept;

namespace LegionResidentMotion {
namespace {
using Microsoft::WRL::ComPtr;
constexpr UINT MaxRequests = MaxResidentActors;
constexpr UINT MaxBodies = 512;
static_assert(MaxBodies == HardFirst::MaxWorld);
constexpr UINT64 BodyOffset = sizeof(MotionRequest) * MaxRequests;
constexpr UINT64 HardBodyOffset = BodyOffset + sizeof(MotionBody) * MaxBodies;
constexpr UINT64 HardBodyUploadBytes = sizeof(BodySolveRow) * MaxHardBodyActors;
constexpr UINT64 HardBodyResultBytes = 32ull * MaxHardBodyActors;
constexpr UINT64 ZeroOffset = HardBodyOffset + HardBodyUploadBytes;
constexpr UINT64 ResultBytes = sizeof(MotionResult) * MaxRequests;
// Words 0–71 retain their old ABI. 72: optional raw hard-body roots;
// 73: authored stationary holds. Preserve the 16-byte data alignment.
constexpr UINT AuditWords = 76, HardBodyBitWord = 72, StationaryHoldCarryWord = 73;
constexpr UINT64 CounterBytes = AuditWords * sizeof(std::uint32_t);
constexpr UINT HardPairTraceRows = MaxHardBodyTraceRows, HardPairTraceRowWords = 20, HardTraceHeaderWords = 4;
constexpr UINT64 HardPairTraceBytes = (HardTraceHeaderWords + HardPairTraceRows * HardPairTraceRowWords) * sizeof(std::uint32_t);
constexpr UINT64 CausalMotorOffset = HardBodyUploadBytes;
constexpr UINT64 CausalLiveOffset = CausalMotorOffset + ResultBytes;
constexpr UINT64 CausalExactOffset = CausalLiveOffset + HardBodyResultBytes;
constexpr UINT64 CausalPartitionOffset = CausalExactOffset + HardBodyResultBytes;
constexpr UINT64 CausalPartitionStatsOffset = CausalPartitionOffset + HardBodyResultBytes;
constexpr UINT64 BackendLiveOffset = CausalPartitionStatsOffset + HardTraceHeaderWords * sizeof(std::uint32_t);
constexpr UINT64 BackendSeedOffset = BackendLiveOffset + HardBodyResultBytes;
constexpr UINT64 CausalTraceBytes = BackendSeedOffset + HardBodyResultBytes;
constexpr UINT64 ResidentStateBytes = 80ull * MaxResidentActors; // ResidentActor GPU row
constexpr UINT64 ResidentFlightBytes = 64ull * MaxResidentActors; // ResidentFlight GPU row
constexpr UINT64 ResidentFlightKickBytes = 64ull * MaxResidentActors; // ResidentFlightKick GPU row
static_assert(ResidentFlightBytes <= ResidentStateBytes); // reuse initialization zeros
static_assert(ResidentFlightKickBytes <= ResidentStateBytes);
constexpr UINT64 ResidentZeroOffset = ZeroOffset + CounterBytes;
constexpr UINT64 SeedOffset = ResidentZeroOffset + ResidentStateBytes;
constexpr UINT64 SeedBytes = sizeof(LifecycleSeed) * MaxResidentActors;
constexpr UINT64 UploadBytes = SeedOffset + SeedBytes;
constexpr UINT64 GroupSize = 64;
static_assert(BodyOffset % D3D12_RAW_UAV_SRV_BYTE_ALIGNMENT == 0);

D3D12_RESOURCE_BARRIER Transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
	D3D12_RESOURCE_STATES after) {
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
	return barrier;
}
D3D12_RESOURCE_BARRIER OrderUav(ID3D12Resource* resource) {
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
	barrier.UAV.pResource = resource;
	return barrier;
}

HardFirst::Search firstHardSearch;

void FirstHardError(UINT64 visit, UINT64 step, UINT64 recording, const char* reason) {
	if (firstHardSearch.closed) return;
	firstHardSearch.closed = true;
	std::printf("[LegionHardFirstError] visit=%llu step=%llu recording=%llu reason=%s\n",
		static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step),
		static_cast<unsigned long long>(recording), reason);
}

struct PhysicalSlot {
	ID3D12Resource* upload = nullptr;
	ID3D12Resource* inputs = nullptr;
	ID3D12Resource* results = nullptr;
	ID3D12Resource* sweepStarts = nullptr;
	ID3D12Resource* counters = nullptr;
	ID3D12Resource* seedInputs = nullptr;
	ID3D12Resource* readback = nullptr;
	ID3D12Resource* hardBodyInputs = nullptr;
	ID3D12Resource* hardBodyBound = nullptr;
	ID3D12Resource* hardBodyResults = nullptr;
	ID3D12Resource* exactBodyResults = nullptr;
	ID3D12Resource* exactBodyTrace = nullptr;
	ID3D12Resource* exactBodyTraceReadback = nullptr;
	ID3D12Resource* causalBodyReadback = nullptr;
	ID3D12Resource* partitionBodyResults = nullptr;
	ID3D12Resource* baselineBodyResults = nullptr;
	ID3D12Resource* baselineTraceReadback = nullptr;
	ID3D12Resource* motorWitnessReadback = nullptr;
	ID3D12Resource* firstHardReadback = nullptr;
	LegionResidentProjectileShaftFrame::Slot projectileShaft;
	LegionResidentProjectileBodyFrame::Slot projectileBody;
	LegionResidentProjectileOrderedFrame::Slot projectileOrdered;
	LegionResidentProjectileOrderedCommitFrame::Slot projectileTransaction;
	unsigned char* cpuUpload = nullptr;
	UINT64 step = 0;
	UINT64 visit = 0;
	UINT64 recording = 0;
	UINT count = 0;
	UINT worldBytes = 0;
	UINT lifecycleOffered = 0;
	UINT hardBodyCount = 0;
	bool receiptSealed = false;
	bool hasExactTrace = false;
	bool hasCausalBodyTrace = false;
	bool hasPartitionBodyTrace = false;
	bool hasBaselineBodyTrace = false;
	bool continuousBodyDxil = false;
	std::vector<BodySolveRow> causalNativeBodies;
	std::vector<BodySolveRow> firstHardNative;
	HardFirst::Scope firstHardScope;
	std::vector<MotionRequest> motorWitnessRequests;
	UINT motorWitnessEpoch = 0;
	bool motorWitnessIncludesBody = false;

	bool EnsureFirstHardReadback() {
		if (!firstHardReadback) firstHardReadback = D3D12CreateReadbackBuffer(HardFirst::BufferBytes,
			GpuResourceOwnerKind::FeatureOwned, "LegionResidentMotion.FirstHardReadback", L"Legion rolling first divergence");
		return firstHardReadback != nullptr;
	}
	void CollectFirstHard(UINT actualSlot, UINT64 fence, const std::array<std::uint32_t, AuditWords>& values) {
		if (firstHardNative.empty()) return;
		if (!firstHardSearch.closed) {
			auto scope = firstHardScope;
			scope.fence = fence;
			if (scope.visit != visit || scope.step != step || scope.recording != recording || scope.physicalSlot != actualSlot ||
				scope.bodies != hardBodyCount || scope.motors != count || values[20] != scope.bodies || !firstHardSearch.Observe(scope)) {
				FirstHardError(visit, step, recording, "scope");
			} else if (scope.mode == HardFirst::Mode::Bit && (values[23] > scope.bodies ||
				values[HardBodyBitWord] > scope.bodies - values[23] || values[HardBodyBitWord] < values[22])) {
				FirstHardError(visit, step, recording, "bit_counter");
			} else {
				if (scope.mode == HardFirst::Mode::Bit) {
					std::printf("[LegionResidentHardBodyBitAudit] visit=%llu step=%llu count=%u bitMismatches=%u recording=%llu fence=%llu\n",
						static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step), scope.bodies,
						values[HardBodyBitWord], static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
				}
				if (!HardFirst::ShouldMap(scope.mode, values[22], values[HardBodyBitWord])) {
					firstHardNative.clear();
					return;
				}
				const D3D12_RANGE read{0, HardFirst::BufferBytes}, noWrite{0, 0};
				void* mapped = nullptr;
				if (FAILED(firstHardReadback->Map(0, &read, &mapped)) || !mapped) {
					FirstHardError(visit, step, recording, "readback_map");
				} else {
					const auto* buffer = static_cast<const unsigned char*>(mapped);
					HardFirst::Scan scan;
					if (HardFirst::Inspect(scope, firstHardNative.data(), firstHardNative.size(), buffer, HardFirst::BufferBytes,
						values[20], values[22], values[23], values[HardBodyBitWord], scan) && scan.first != HardFirst::NoRow) {
						firstHardSearch.closed = true;
						HardFirst::Print(scope, firstHardSearch, scan, firstHardNative.data(), buffer, values[1]);
					} else FirstHardError(visit, step, recording, "mismatch_witness");
					firstHardReadback->Unmap(0, &noWrite);
				}
			}
		}
		firstHardNative.clear();
	}

	bool EnsureMotorWitness() {
		if (!motorWitnessReadback) motorWitnessReadback = D3D12CreateReadbackBuffer(MotorWitness::BufferBytes,
			GpuResourceOwnerKind::FeatureOwned, "LegionResidentMotion.MotorWitness", L"Legion motor causal witness");
		return motorWitnessReadback != nullptr;
	}
	void PrintMotorWitness(UINT64 fence) {
		if (motorWitnessRequests.empty()) return;
		const D3D12_RANGE read{0, MotorWitness::BufferBytes}, noWrite{0, 0};
		void* mapped = nullptr;
		if (SUCCEEDED(motorWitnessReadback->Map(0, &read, &mapped)) && mapped) {
			MotorWitness::Print(static_cast<const unsigned char*>(mapped), motorWitnessRequests.data(),
				static_cast<UINT>(motorWitnessRequests.size()), motorWitnessEpoch,
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step),
				static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence), motorWitnessIncludesBody);
			motorWitnessReadback->Unmap(0, &noWrite);
		} else std::printf("[LegionMotorWitnessError] reason=readback_map\n");
		motorWitnessRequests.clear();
	}

	bool Ensure(ID3D12Device* device) {
		if (!upload) {
			D3D12_RESOURCE_DESC desc{};
			desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
			desc.Width = UploadBytes;
			desc.Height = 1;
			desc.DepthOrArraySize = 1;
			desc.MipLevels = 1;
			desc.SampleDesc.Count = 1;
			desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
			const auto heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
			if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
				D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload)))) return false;
			RegisterGpuResource(upload, GpuResourceCategory::UploadBuffer, GpuResourceOwnerKind::FeatureOwned,
				UploadBytes, "LegionResidentMotion.Upload", L"Legion Resident Motion Frame Upload");
		}
		if (!cpuUpload) {
			const D3D12_RANGE noRead{0, 0};
			void* mapped = nullptr;
			if (FAILED(upload->Map(0, &noRead, &mapped)) || !mapped) return false;
			cpuUpload = static_cast<unsigned char*>(mapped);
			std::memset(cpuUpload + ZeroOffset, 0, CounterBytes + ResidentStateBytes);
		}
		constexpr auto owner = GpuResourceOwnerKind::FeatureOwned;
		if (!inputs) inputs = D3D12CreateDefaultBuffer(BodyOffset, D3D12_RESOURCE_FLAG_NONE,
			D3D12_RESOURCE_STATE_COPY_DEST, owner, "LegionResidentMotion.Inputs", L"Legion Resident Motion Inputs");
		if (!results) results = D3D12CreateDefaultBuffer(ResultBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON, owner, "LegionResidentMotion.Results", L"Legion Resident Motion Results");
		if (!sweepStarts) sweepStarts = D3D12CreateDefaultBuffer(ResultBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON, owner, "LegionResidentMotion.SweepStarts", L"Legion Resident Motion Sweep Starts");
		if (!counters) counters = D3D12CreateDefaultBuffer(CounterBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COPY_DEST, owner, "LegionResidentMotion.Counters", L"Legion Resident Motion Counters");
		if (!readback) readback = D3D12CreateReadbackBuffer(CounterBytes, owner,
			"LegionResidentMotion.CounterReadback", L"Legion Resident Motion Counter Readback");
		return inputs && results && sweepStarts && counters && readback;
	}
	bool EnsureHardBodyScratch() {
		constexpr auto owner = GpuResourceOwnerKind::FeatureOwned;
		if (!hardBodyInputs) hardBodyInputs = D3D12CreateDefaultBuffer(HardBodyUploadBytes, D3D12_RESOURCE_FLAG_NONE,
			D3D12_RESOURCE_STATE_COMMON, owner, "LegionResidentMotion.HardBodyInputs", L"Legion Resident Hard Body Inputs");
		if (!hardBodyBound) hardBodyBound = D3D12CreateDefaultBuffer(HardBodyUploadBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON, owner, "LegionResidentMotion.HardBodyBound", L"Legion Resident Hard Body Linked Inputs");
		if (!hardBodyResults) hardBodyResults = D3D12CreateDefaultBuffer(HardBodyResultBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON, owner, "LegionResidentMotion.HardBodyResults", L"Legion Resident Hard Body Results");
		return hardBodyInputs && hardBodyBound && hardBodyResults;
	}
	bool EnsureExactBodyScratch() {
		constexpr auto owner = GpuResourceOwnerKind::FeatureOwned;
		if (!exactBodyResults) exactBodyResults = D3D12CreateDefaultBuffer(HardBodyResultBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON, owner, "LegionResidentMotion.ExactBodyResults", L"Legion Exact Seed Body Results");
		if (!exactBodyTrace) exactBodyTrace = D3D12CreateDefaultBuffer(HardPairTraceBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON, owner, "LegionResidentMotion.ExactBodyTrace", L"Legion Exact Seed Trace");
		if (!exactBodyTraceReadback) exactBodyTraceReadback = D3D12CreateReadbackBuffer(HardPairTraceBytes, owner,
			"LegionResidentMotion.ExactBodyTraceReadback", L"Legion Exact Seed Trace Readback");
		return exactBodyResults && exactBodyTrace && exactBodyTraceReadback;
	}
	bool EnsureLifecycleScratch() {
		if (!seedInputs) seedInputs = D3D12CreateDefaultBuffer(SeedBytes, D3D12_RESOURCE_FLAG_NONE,
			D3D12_RESOURCE_STATE_COMMON, GpuResourceOwnerKind::FeatureOwned,
			"LegionResidentMotion.LifecycleInputs", L"Legion Native Spawn and Revival Inputs");
		return seedInputs != nullptr;
	}
	bool EnsureCausalBodyReadback() {
		if (!causalBodyReadback) causalBodyReadback = D3D12CreateReadbackBuffer(CausalTraceBytes,
			GpuResourceOwnerKind::FeatureOwned, "LegionResidentMotion.CausalBodyReadback", L"Legion Selected Body Causal Trace");
		return causalBodyReadback != nullptr;
	}
	bool EnsurePartitionBodyResults() {
		if (!partitionBodyResults) partitionBodyResults = D3D12CreateDefaultBuffer(HardBodyResultBytes,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON, GpuResourceOwnerKind::FeatureOwned,
			"LegionResidentMotion.PartitionBodyResults", L"Legion Selected GPU Partition Results");
		return partitionBodyResults != nullptr;
	}
	bool EnsureBaselineBodyTrace() {
		constexpr auto owner = GpuResourceOwnerKind::FeatureOwned;
		if (!baselineBodyResults) baselineBodyResults = D3D12CreateDefaultBuffer(HardBodyResultBytes,
			D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON, owner,
			"LegionResidentMotion.BaselineBodyResults", L"Legion selected baseline body results");
		if (!baselineTraceReadback) baselineTraceReadback = D3D12CreateReadbackBuffer(HardPairTraceBytes, owner,
			"LegionResidentMotion.BaselineTraceReadback", L"Legion selected baseline pair trace");
		return baselineBodyResults && baselineTraceReadback;
	}

	// One explicitly selected simulation step only. Called after THIS physical
	// slot's proven fence; these observations are never consumed by the game.
	void PrintCausalBodyTrace(UINT64 fence) const {
		const auto v = static_cast<unsigned long long>(visit), s = static_cast<unsigned long long>(step);
		const auto serial = static_cast<unsigned long long>(recording), retired = static_cast<unsigned long long>(fence);
		const D3D12_RANGE read{0, CausalTraceBytes}, noWrite{0, 0};
		void* source = nullptr;
		if (FAILED(causalBodyReadback->Map(0, &read, &source)) || !source) {
			std::printf("[LegionHardCausalError] visit=%llu step=%llu recording=%llu fence=%llu reason=map\n", v, s, serial, retired);
			return;
		}
		const auto* bytes = static_cast<const unsigned char*>(source);
		const auto equal3 = [](const float* a, const float* b) { return std::memcmp(a, b, sizeof(float) * 3u) == 0; };
		const auto asBits = [](const float* a) { std::array<UINT, 3> bits{}; std::memcpy(bits.data(), a, sizeof(bits)); return bits; };
		constexpr UINT exactMatch = 0x80000000u, validBit = 1u, passiveUnavailable = 1u << 29u, cpuOnly = ~0u;
		UINT startDiff{}, endDiff{}, finalDiff{}, invalid{}, nativeEnd{}, liveMiss{}, exactMiss{}, firstPrinted{};
		UINT partitionValid{}, partitionRootDiff{}, partitionFlagDiff{}, partitionFirstDiff{};
		struct BackendCounts { UINT valid{}, diff{}, oldBits{}, newBits{}, oldOutside{}, newOutside{}, oldMoved{}, first{}; };
		BackendCounts liveBackend{}, seedBackend{};
		std::array<std::uint32_t, HardTraceHeaderWords> partitionStats{};
		if (hasPartitionBodyTrace) std::memcpy(partitionStats.data(), bytes + CausalPartitionStatsOffset, sizeof(partitionStats));
		for (UINT i = 0; i < hardBodyCount; ++i) {
			BodySolveRow native{}, bound{};
			MotionResult motor{}, live{}, exact{};
			native = causalNativeBodies[i];
			std::memcpy(&bound, bytes + UINT64(i) * sizeof(bound), sizeof(bound));
			std::memcpy(&live, bytes + CausalLiveOffset + UINT64(i) * sizeof(live), sizeof(live));
			std::memcpy(&exact, bytes + CausalExactOffset + UINT64(i) * sizeof(exact), sizeof(exact));
			const auto agrees = [&](const auto& row) { return row.entity == native.entity && row.generation == native.generation; };
			if (hasBaselineBodyTrace) {
				const auto compare = [&](UINT64 offset, const MotionResult& candidate, BackendCounts& counts, const char* input) {
					MotionResult old{};
					std::memcpy(&old, bytes + offset + UINT64(i) * sizeof(old), sizeof(old));
					const auto usable = [&](const MotionResult& result) {
						return agrees(result) && (result.flags & validBit) && std::isfinite(result.root[0]) &&
							std::isfinite(result.root[1]) && std::isfinite(result.root[2]);
					};
					if (!usable(old) || !usable(candidate)) return;
					++counts.valid;
					counts.oldMoved += (old.flags & 2u) != 0u;
					counts.oldOutside += (old.flags & exactMatch) == 0u;
					counts.newOutside += (candidate.flags & exactMatch) == 0u;
					counts.oldBits += !equal3(old.root, native.reference);
					counts.newBits += !equal3(candidate.root, native.reference);
					const bool diff = !equal3(old.root, candidate.root) || old.flags != candidate.flags;
					counts.diff += diff;
					if (diff && !counts.first) {
						counts.first = native.entity;
						const auto a = asBits(old.root), b = asBits(candidate.root), c = asBits(native.reference);
						std::printf("[LegionHardBackendFirstDiff] visit=%llu step=%llu input=%s entity=%u generation=%u "
							"old=%08x,%08x,%08x candidate=%08x,%08x,%08x native=%08x,%08x,%08x oldFlags=%08x candidateFlags=%08x recording=%llu fence=%llu\n",
							v, s, input, native.entity, native.generation, a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2],
							old.flags, candidate.flags, serial, retired);
					}
				};
				compare(BackendLiveOffset, live, liveBackend, "resident");
				compare(BackendSeedOffset, exact, seedBackend, "native");
			}
			if (hasPartitionBodyTrace) {
				MotionResult partition{};
				std::memcpy(&partition, bytes + CausalPartitionOffset + UINT64(i) * sizeof(partition), sizeof(partition));
				if (agrees(live) && agrees(partition) && (live.flags & validBit) && (partition.flags & validBit) &&
					std::isfinite(partition.root[0]) && std::isfinite(partition.root[1]) && std::isfinite(partition.root[2]) &&
					std::isfinite(live.root[0]) && std::isfinite(live.root[1]) && std::isfinite(live.root[2])) {
					++partitionValid;
					const bool rootDiff = !equal3(live.root, partition.root);
					const bool flagDiff = live.flags != partition.flags;
					partitionRootDiff += rootDiff;
					partitionFlagDiff += flagDiff;
					if ((rootDiff || flagDiff) && !partitionFirstDiff) {
						partitionFirstDiff = native.entity;
						const auto a = asBits(live.root), b = asBits(partition.root);
						std::printf("[LegionHardPartitionFirstDiff] visit=%llu step=%llu entity=%u generation=%u serial=%08x,%08x,%08x "
							"partition=%08x,%08x,%08x serialFlags=%08x partitionFlags=%08x\n",
							v, s, native.entity, native.generation, a[0], a[1], a[2], b[0], b[1], b[2], live.flags, partition.flags);
					}
				}
			}
			bool hasMotor = false;
			if (bound.motionIndex < count) {
				std::memcpy(&motor, bytes + CausalMotorOffset + UINT64(bound.motionIndex) * sizeof(motor), sizeof(motor));
				hasMotor = agrees(motor) && std::isfinite(motor.root[0]) && std::isfinite(motor.root[1]) && std::isfinite(motor.root[2]);
			}
			if (!agrees(bound) || !agrees(live) || !agrees(exact) || !(live.flags & validBit) || !(exact.flags & validBit) ||
				(bound.motionIndex != cpuOnly && !hasMotor)) { ++invalid; continue; }
			const bool nativeEndUsed = !hasMotor || (motor.flags & passiveUnavailable);
			const auto* deviceEnd = nativeEndUsed ? bound.end : motor.root;
			nativeEnd += nativeEndUsed ? 1u : 0u;
			startDiff += !equal3(bound.start, native.start);
			endDiff += !equal3(deviceEnd, native.end);
			finalDiff += !equal3(live.root, exact.root);
			const bool liveFailed = !(live.flags & exactMatch), exactFailed = !(exact.flags & exactMatch);
			liveMiss += liveFailed;
			exactMiss += exactFailed;
			if ((!liveFailed && !exactFailed) || firstPrinted >= 12u) continue;
			++firstPrinted;
			const auto ns = asBits(native.start), gs = asBits(bound.start), ne = asBits(native.end), ge = asBits(deviceEnd);
			const auto lf = asBits(live.root), ef = asBits(exact.root), nf = asBits(native.reference);
			std::printf("[LegionHardCausalBody] visit=%llu step=%llu entity=%u generation=%u index=%u nativeEnd=%u liveMatch=%u exactMatch=%u "
				"nativeStart=%08x,%08x,%08x boundStart=%08x,%08x,%08x nativePostMotor=%08x,%08x,%08x boundPostMotor=%08x,%08x,%08x "
				"nativeFinal=%08x,%08x,%08x boundFinal=%08x,%08x,%08x exactFinal=%08x,%08x,%08x\n",
				v, s, native.entity, native.generation, i, nativeEndUsed ? 1u : 0u, liveFailed ? 0u : 1u, exactFailed ? 0u : 1u,
				ns[0], ns[1], ns[2], gs[0], gs[1], gs[2], ne[0], ne[1], ne[2], ge[0], ge[1], ge[2],
				nf[0], nf[1], nf[2], lf[0], lf[1], lf[2], ef[0], ef[1], ef[2]);
		}
		causalBodyReadback->Unmap(0, &noWrite);
		std::printf("[LegionHardCausalSummary] visit=%llu step=%llu rows=%u invalid=%u nativeEnd=%u startBitDiff=%u endBitDiff=%u liveVsExactBitDiff=%u liveMiss=%u exactMiss=%u printed=%u recording=%llu fence=%llu\n",
			v, s, hardBodyCount, invalid, nativeEnd, startDiff, endDiff, finalDiff, liveMiss, exactMiss, firstPrinted, serial, retired);
		if (hasPartitionBodyTrace) std::printf("[LegionHardPartitionCompare] visit=%llu step=%llu rows=%u bothValid=%u rootBitDiff=%u flagDiff=%u firstDiff=%u "
			"activePasses=%u multiRangePasses=%u maxRanges=%u accumulatedRanges=%u recording=%llu fence=%llu\n",
			v, s, hardBodyCount, partitionValid, partitionRootDiff, partitionFlagDiff, partitionFirstDiff,
			partitionStats[0], partitionStats[1], partitionStats[2], partitionStats[3], serial, retired);
		if (hasBaselineBodyTrace) {
			const auto report = [&](const BackendCounts& counts, const char* input) {
				std::printf("[LegionHardBackendCompare] visit=%llu step=%llu input=%s rows=%u valid=%u outputDiff=%u oldBits=%u candidateBits=%u "
					"oldOutside=%u candidateOutside=%u recording=%llu fence=%llu\n", v, s, input, hardBodyCount, counts.valid,
					counts.diff, counts.oldBits, counts.newBits, counts.oldOutside, counts.newOutside, serial, retired);
			};
			report(liveBackend, "resident");
			report(seedBackend, "native");
			std::printf("[LegionHardBaselineParity] visit=%llu step=%llu tested=%u changed=%u mismatches=%u invalid=%u recording=%llu\n",
				v, s, hardBodyCount, seedBackend.oldMoved, seedBackend.oldOutside, hardBodyCount - seedBackend.valid, serial);
		}
	}

	void PrintExactTrace(bool baseline = false) const {
		const auto v = static_cast<unsigned long long>(visit), s = static_cast<unsigned long long>(step);
		const D3D12_RANGE traceRange{0, HardPairTraceBytes};
		auto* readback = baseline ? baselineTraceReadback : exactBodyTraceReadback;
		const char* tag = baseline ? "LegionHardBaselineGpu" : "LegionHardExactGpu";
		void* source = nullptr;
		if (FAILED(readback->Map(0, &traceRange, &source)) || !source) {
			std::printf("[%sError] visit=%llu step=%llu reason=trace_map\n", tag, v, s);
			return;
		}
		std::array<std::uint32_t, HardTraceHeaderWords> header{};
		std::memcpy(header.data(), source, sizeof(header));
		const auto captured = header[0], total = header[1];
		const bool validCount = captured == (total < HardPairTraceRows ? total : HardPairTraceRows);
		std::vector<std::uint32_t> words(validCount ? captured * HardPairTraceRowWords : 0);
		if (!words.empty()) std::memcpy(words.data(), static_cast<const unsigned char*>(source) + sizeof(header),
			words.size() * sizeof(words[0]));
		const D3D12_RANGE noWrite{0, 0};
		readback->Unmap(0, &noWrite);
		if (!validCount) {
			std::printf("[%sError] visit=%llu step=%llu reason=trace_header\n", tag, v, s);
			return;
		}
		std::printf("[%s] visit=%llu step=%llu traced=%u total=%u order=%08x limit=%u\n",
			tag, v, s, captured, total, header[2], HardPairTraceRows);
		constexpr char hex[] = "0123456789abcdef";
		for (UINT row = 0; row < captured; ++row) {
			char record[HardPairTraceRowWords * 9]{};
			for (UINT i = 0; i < HardPairTraceRowWords; ++i) {
				const auto word = words[row * HardPairTraceRowWords + i];
				for (UINT n = 0; n < 8; ++n) record[9 * i + n] = hex[(word >> (28u - 4u * n)) & 15u];
				if (i + 1 < HardPairTraceRowWords) record[9 * i + 8] = ' ';
			}
			std::printf("[%sPair] visit=%llu step=%llu index=%u words=%s\n", tag, v, s, row, record);
		}
	}

	bool Collect(UINT actualSlot) {
		if (!recording) return true;
		const auto fence = GetD3D12CompletedMainSubmissionFenceForSlot(static_cast<int>(actualSlot), recording);
		if (!fence) return false;
		projectileShaft.Collect(visit, step, recording, fence);
		projectileBody.Collect(visit, step, recording, fence);
		projectileOrdered.Collect(visit, step, recording, fence);
		projectileTransaction.Collect(visit, step, recording, fence);
		if (!receiptSealed) {
			if (!firstHardNative.empty()) FirstHardError(visit, step, recording, "unsealed");
			firstHardNative.clear();
			std::printf("[LegionResidentMotionAuditError] step=%llu slot=%u reason=unsealed_render_receipt\n",
				static_cast<unsigned long long>(step), actualSlot);
			recording = 0;
			return true;
		}
		void* raw = nullptr;
		const D3D12_RANGE readRange{0, CounterBytes};
		if (SUCCEEDED(readback->Map(0, &readRange, &raw)) && raw) {
			std::array<std::uint32_t, AuditWords> values{};
			std::memcpy(values.data(), raw, CounterBytes);
			const D3D12_RANGE noWrite{0, 0};
			readback->Unmap(0, &noWrite);
			std::printf("[LegionResidentMotionAudit] visit=%llu step=%llu slot=%u count=%u tested=%u mismatches=%u contacts=%u support=%u continued=%u chainMismatch=%u externalWrites=%u ownerMismatch=%u respawnSeeds=%u gapSeeds=%u preSupport=%u standingProbe=%u velocityRows=%u continuedVelocity=%u velocityMismatch=%u externalVelocity=%u recording=%llu fence=%llu\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step), actualSlot, count,
				values[0], values[1], values[2], values[3], values[4], values[5], values[6], values[7], values[8], values[9], values[10], values[11],
				values[12], values[13], values[14], values[15],
				static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
			if (values[41]) std::printf("[LegionResidentMotorReaction] visit=%llu step=%llu offered=%u seedMismatch=%u matched=%u recording=%llu fence=%llu\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step), values[41], values[42], values[43],
				static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
			if (values[44]) std::printf("[LegionResidentAirborne] visit=%llu step=%llu offered=%u impulses=%u continued=%u matched=%u exactRoot=%u landed=%u inputRejected=%u solveRejected=%u relaunches=%u poseEligible=%u support=%u probed=%u recording=%llu fence=%llu\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step),
				values[44], values[45], values[46], values[47], values[48], values[49], values[50], values[51],
				values[52], values[53], values[54], values[55], static_cast<unsigned long long>(recording),
				static_cast<unsigned long long>(fence));
			if (values[56] || values[57]) std::printf("[LegionResidentFlightKick] visit=%llu step=%llu gpu=%u nativeOnly=%u inputMismatch=%u poseEligible=%u recording=%llu fence=%llu\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step),
				values[56], values[57], values[58], values[59], static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
			if (values[60]) std::printf("[LegionResidentMotorCancel] visit=%llu step=%llu offered=%u seedMismatch=%u matched=%u recording=%llu fence=%llu\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step),
				values[60], values[61], values[62], static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
			if (values[63] || values[65]) std::printf("[LegionResidentFlightKickMixed] visit=%llu step=%llu gpu=%u poseEligible=%u unsupportedOrder=%u recording=%llu fence=%llu\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step),
				values[63], values[64], values[65], static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
			if (values[66]) std::printf("[LegionProjectileGeometry] visit=%llu step=%llu offered=%u ready=%u exact=%u cellMoves=%u exactCellMismatch=%u unbound=%u recording=%llu fence=%llu\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step),
				values[66], values[67], values[68], values[69], values[70], values[71],
				static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
			if (values[StationaryHoldCarryWord])
				std::printf("[LegionResidentStationaryHoldCarry] visit=%llu step=%llu count=%u recording=%llu fence=%llu\n",
					static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step), values[StationaryHoldCarryWord],
					static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
			PrintMotorWitness(fence);
			std::printf("[LegionResidentWorldAudit] visit=%llu step=%llu uploadBytes=%u recording=%llu\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step), worldBytes,
				static_cast<unsigned long long>(recording));
			std::printf("[LegionResidentPackedPose] visit=%llu step=%llu matched=%u rejected=%u shadowEligible=%u displaced=%u recording=%llu\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step),
				values[16], values[17], values[18], values[19], static_cast<unsigned long long>(recording));
			std::printf("[LegionResidentHardBodyAudit] visit=%llu step=%llu count=%u tested=%u changed=%u mismatches=%u invalid=%u gpuPoseCommitted=%u nativeOnly=%u recording=%llu\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step), hardBodyCount,
				values[20], values[21], values[22], values[23], values[24], values[25], static_cast<unsigned long long>(recording));
			CollectFirstHard(actualSlot, fence, values);
			if (continuousBodyDxil) std::printf("[LegionResidentHardBodyBackend] visit=%llu step=%llu count=%u recording=%llu fence=%llu mode=dxil_continuous\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step), hardBodyCount,
				static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
			std::printf("[LegionResidentBodyStartAudit] visit=%llu step=%llu count=%u linked=%u changed=%u recording=%llu\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step), hardBodyCount,
				values[30], values[31], static_cast<unsigned long long>(recording));
			std::printf("[LegionResidentBodyPassiveCarry] visit=%llu step=%llu attempted=%u held=%u recording=%llu fence=%llu\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step),
				values[32], values[33], static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
			std::printf("[LegionResidentLifecycle] visit=%llu step=%llu offered=%u spawn=%u revived=%u medical=%u motorFromBirth=%u passiveFromBirth=%u passiveNoAdjacent=%u passiveRootMismatch=%u recording=%llu fence=%llu\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step), lifecycleOffered,
				values[34], values[35], values[40], values[36], values[37], values[38], values[39],
				static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
			if (hasExactTrace) {
				std::printf("[LegionHardExactParity] visit=%llu step=%llu tested=%u changed=%u mismatches=%u invalid=%u recording=%llu\n",
					static_cast<unsigned long long>(visit), static_cast<unsigned long long>(step),
					values[26], values[27], values[28], values[29], static_cast<unsigned long long>(recording));
				PrintExactTrace();
				if (hasCausalBodyTrace) PrintCausalBodyTrace(fence);
				if (hasBaselineBodyTrace) PrintExactTrace(true);
			}
		} else {
			if (!firstHardNative.empty()) FirstHardError(visit, step, recording, "counter_map");
			firstHardNative.clear();
			std::printf("[LegionResidentMotionAuditError] step=%llu slot=%u reason=counter_map\n",
				static_cast<unsigned long long>(step), actualSlot);
		}
		recording = 0;
		return true;
	}

	void Release() {
		if (cpuUpload) upload->Unmap(0, nullptr);
		ReleaseD3D12ObjectAfterGpuIdle(upload, "LegionResidentMotion.Upload");
		ReleaseD3D12ObjectAfterGpuIdle(inputs, "LegionResidentMotion.Inputs");
		ReleaseD3D12ObjectAfterGpuIdle(results, "LegionResidentMotion.Results");
		ReleaseD3D12ObjectAfterGpuIdle(sweepStarts, "LegionResidentMotion.SweepStarts");
		ReleaseD3D12ObjectAfterGpuIdle(counters, "LegionResidentMotion.Counters");
		ReleaseD3D12ObjectAfterGpuIdle(seedInputs, "LegionResidentMotion.LifecycleInputs");
		ReleaseD3D12ObjectAfterGpuIdle(readback, "LegionResidentMotion.CounterReadback");
		ReleaseD3D12ObjectAfterGpuIdle(hardBodyInputs, "LegionResidentMotion.HardBodyInputs");
		ReleaseD3D12ObjectAfterGpuIdle(hardBodyBound, "LegionResidentMotion.HardBodyBound");
		ReleaseD3D12ObjectAfterGpuIdle(hardBodyResults, "LegionResidentMotion.HardBodyResults");
		ReleaseD3D12ObjectAfterGpuIdle(exactBodyResults, "LegionResidentMotion.ExactBodyResults");
		ReleaseD3D12ObjectAfterGpuIdle(exactBodyTrace, "LegionResidentMotion.ExactBodyTrace");
		ReleaseD3D12ObjectAfterGpuIdle(exactBodyTraceReadback, "LegionResidentMotion.ExactBodyTraceReadback");
		ReleaseD3D12ObjectAfterGpuIdle(causalBodyReadback, "LegionResidentMotion.CausalBodyReadback");
		ReleaseD3D12ObjectAfterGpuIdle(partitionBodyResults, "LegionResidentMotion.PartitionBodyResults");
		ReleaseD3D12ObjectAfterGpuIdle(baselineBodyResults, "LegionResidentMotion.BaselineBodyResults");
		ReleaseD3D12ObjectAfterGpuIdle(baselineTraceReadback, "LegionResidentMotion.BaselineTraceReadback");
		ReleaseD3D12ObjectAfterGpuIdle(motorWitnessReadback, "LegionResidentMotion.MotorWitness");
		ReleaseD3D12ObjectAfterGpuIdle(firstHardReadback, "LegionResidentMotion.FirstHardReadback");
		projectileShaft.Release();
		projectileBody.Release();
		projectileOrdered.Release();
		projectileTransaction.Release();
		// The ordered transaction retains fence-owned descriptors (noncopyable).
		// Reset legacy raw views without replacing any of the owning slot objects.
		upload = inputs = results = sweepStarts = counters = seedInputs = readback = nullptr;
		hardBodyInputs = hardBodyBound = hardBodyResults = exactBodyResults = exactBodyTrace = exactBodyTraceReadback = nullptr;
		causalBodyReadback = partitionBodyResults = motorWitnessReadback = nullptr;
		baselineBodyResults = baselineTraceReadback = nullptr;
		firstHardReadback = nullptr;
		cpuUpload = nullptr;
		step = visit = recording = 0;
		count = worldBytes = lifecycleOffered = hardBodyCount = 0;
		receiptSealed = hasExactTrace = hasCausalBodyTrace = hasPartitionBodyTrace = hasBaselineBodyTrace = continuousBodyDxil = false;
		causalNativeBodies.clear();
		firstHardNative.clear();
		firstHardScope = {};
		motorWitnessRequests.clear();
	}
};

std::array<PhysicalSlot, 4> slots;

// Only the explicit diagnostic orders retired batches across back-buffer
// slots; no fence is waited on and the usual per-slot path remains untouched.
void CollectFirstHardInOrder() {
	for (;;) {
		UINT oldest = static_cast<UINT>(slots.size());
		for (UINT i = 0; i < slots.size(); ++i)
			if (slots[i].recording && (oldest == slots.size() || slots[i].recording < slots[oldest].recording)) oldest = i;
		if (oldest == slots.size() || !slots[oldest].Collect(oldest)) return;
	}
}
LegionResidentProjectileOrderedInputs::Inputs orderedProjectileInputs;
LegionResidentProjectileOrderedCommitInputs::Inputs orderedTransactionInputs;
ID3D12Resource* residentState = nullptr;
ID3D12Resource* residentFlights = nullptr;
ID3D12Resource* residentFlightKicks = nullptr;
ID3D12Resource* residentWorld = nullptr;
std::array<MotionBody, MaxBodies> worldMirror{};
UINT worldMirrorCount = 0;
UINT64 worldUploadSerial = 0, stateZeroSerial = 0;
bool worldValid = false, stateValid = false;
struct PendingLifecycleSubmission {
	std::vector<LifecycleSeed> rows;
	UINT64 serial{}, visit{};
	UINT epoch{};
} lifecycleInFlight;
std::vector<LifecycleSeed> lifecycleRows;

void ObserveSharedPublications(UINT64 current) {
	const UINT64 submitted = GetD3D12LastSuccessfulCommandSubmissionSerial();
	const auto observe = [current, submitted](UINT64& pending, bool& valid) {
		if (!pending || current == pending) return;
		// Same DIRECT queue guarantees GPU arrival order. An abandoned or
		// unobserved submission never authorizes using the CPU mirror.
		valid = submitted == pending;
		pending = 0;
	};
	observe(worldUploadSerial, worldValid);
	observe(stateZeroSerial, stateValid);
	if (lifecycleInFlight.serial && lifecycleInFlight.serial != current) {
		if (submitted == lifecycleInFlight.serial)
			GetCapture().AckLifecycleBatch(lifecycleInFlight.visit, lifecycleInFlight.epoch, lifecycleInFlight.rows);
		lifecycleInFlight.serial = 0;
		lifecycleInFlight.rows.clear();
	}
}
ID3D12RootSignature* root = nullptr;
ID3D12PipelineState* pipeline = nullptr;
bool pipelineAttempted = false;

struct BodyStage {
	ID3D12RootSignature* root = nullptr;
	ID3D12PipelineState* pipeline = nullptr;
	void Release() {
		ReleaseD3D12ObjectAfterGpuIdle(pipeline, "LegionResidentMotion.BodyPipeline");
		ReleaseD3D12ObjectAfterGpuIdle(root, "LegionResidentMotion.BodyRoot");
		*this = {};
	}
	bool Init(ID3D12Device* device, const wchar_t* shader, UINT words, UINT srvCount, UINT uavCount,
		const D3D_SHADER_MACRO* definitions = nullptr, const char* entry = "main", ID3DBlob* prepared = nullptr) {
		D3D12_ROOT_PARAMETER parameters[6]{};
		parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		parameters[0].Constants = {0, 0, words};
		for (UINT i = 0; i < srvCount + uavCount; ++i) {
			parameters[1 + i].ParameterType = i < srvCount ? D3D12_ROOT_PARAMETER_TYPE_SRV : D3D12_ROOT_PARAMETER_TYPE_UAV;
			parameters[1 + i].Descriptor.ShaderRegister = i < srvCount ? i : i - srvCount;
		}
		D3D12_ROOT_SIGNATURE_DESC desc{};
		desc.NumParameters = 1 + srvCount + uavCount;
		desc.pParameters = parameters;
		ComPtr<ID3DBlob> signature, errors, bytecode;
		if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, nullptr))) return false;
		if (prepared) bytecode = prepared;
		else if (FAILED(D3DCompileFromFile(shader, definitions, D3D_COMPILE_STANDARD_FILE_INCLUDE,
			entry, "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_IEEE_STRICTNESS |
			D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &bytecode, &errors))) {
			if (errors) std::printf("[LegionResidentHardBodyAuditError] compile=%s\n", static_cast<const char*>(errors->GetBufferPointer()));
			return false;
		}
		ComPtr<ID3D12RootSignature> signatureObject;
		if (FAILED(device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(),
			IID_PPV_ARGS(&signatureObject)))) return false;
		D3D12_COMPUTE_PIPELINE_STATE_DESC pipelineDesc{};
		pipelineDesc.pRootSignature = signatureObject.Get();
		pipelineDesc.CS = {bytecode->GetBufferPointer(), bytecode->GetBufferSize()};
		if (FAILED(device->CreateComputePipelineState(&pipelineDesc, IID_PPV_ARGS(&pipeline)))) return false;
		root = signatureObject.Detach();
		constexpr auto owner = GpuResourceOwnerKind::FeatureOwned;
		RegisterGpuResource(root, GpuResourceCategory::GlobalObject, owner, 0, "LegionResidentMotion.BodyRoot", shader);
		RegisterGpuResource(pipeline, GpuResourceCategory::PipelineState, owner, 0, "LegionResidentMotion.BodyPipeline", shader);
		return true;
	}
};

BodyStage hardBodyBind, hardBodySolve, hardBodyPartition, hardBodyShareProbe, hardBodyBaseline, hardBodyApply, lifecyclePublish;
bool hardBodyAttempted = false, hardBodyUsesFp64 = false, hardBodyPartitionAttempted = false, hardBodyBaselineAttempted = false;
bool hardBodyDxilContinuous = false;
const char* hardBodyShareProbeMode = nullptr;

bool LoadHardBodyDiagnostic(ID3D12Device* device, BodyStage& stage, const wchar_t* blob, const wchar_t* label) {
	// Checked, optional artifacts live next to the isolated exe, never in
	// the common shader directory consumed by the ordinary release.
	std::wstring file(32768, L'\0');
	const DWORD fileLength = GetModuleFileNameW(nullptr, file.data(), static_cast<DWORD>(file.size()));
	if (!fileLength || fileLength >= file.size()) return false;
	file.resize(fileLength);
	const auto slash = file.find_last_of(L"\\/");
	if (slash == std::wstring::npos) return false;
	file.resize(slash + 1u);
	file += blob;
	ComPtr<ID3DBlob> prepared;
	return SUCCEEDED(D3DReadFileToBlob(file.c_str(), prepared.GetAddressOf())) &&
		stage.Init(device, label, 4, 3, 2, nullptr, "main", prepared.Get());
}

bool EnsureHardBodyPipeline(ID3D12Device* device) {
	if (hardBodyAttempted) return hardBodyBind.pipeline && hardBodySolve.pipeline && hardBodyApply.pipeline &&
		(!hardBodyDxilContinuous || hardBodyShareProbe.pipeline);
	hardBodyAttempted = true;
	D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
	bool useFp64 = SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options))) &&
		options.DoublePrecisionFloatShaderOps;
	// Compile to the actual host buffer length. Older executables that load
	// this shader from Res use its original (128-row) default instead.
	char traceRows[11]{};
	std::snprintf(traceRows, sizeof(traceRows), "%u", HardPairTraceRows);
	const D3D_SHADER_MACRO fp64[] = {{"LEGION_BODY_CONTACT_FP64", "1"}, {"LEGION_HARD_TRACE_ROWS", traceRows}, {nullptr, nullptr}};
	const D3D_SHADER_MACRO fp32[] = {{"LEGION_HARD_TRACE_ROWS", traceRows}, {nullptr, nullptr}};
	if (useFp64) useFp64 = hardBodySolve.Init(device, L"Res/legion_resident_hard_body_cs.hlsl", 4, 3, 2, fp64);
	if (!useFp64 && !hardBodySolve.Init(device, L"Res/legion_resident_hard_body_cs.hlsl", 4, 3, 2, fp32)) return false;
	wchar_t shareProbeSwitch[2]{}, dxilSwitch[2]{}, dxilContinuousSwitch[2]{};
	const bool dxilExact = GetEnvironmentVariableW(L"ISEKAI_LEGION_DIAGNOSTIC_DXIL_EXACT", dxilSwitch, _countof(dxilSwitch)) == 1u && dxilSwitch[0] == L'1';
	hardBodyDxilContinuous = dxilExact && GetEnvironmentVariableW(L"ISEKAI_LEGION_DIAGNOSTIC_DXIL_CONTINUOUS", dxilContinuousSwitch,
		_countof(dxilContinuousSwitch)) == 1u && dxilContinuousSwitch[0] == L'1';
	if (dxilExact) {
		D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_0};
		if (useFp64 && SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model))) && model.HighestShaderModel >= D3D_SHADER_MODEL_6_0 &&
			LoadHardBodyDiagnostic(device, hardBodyShareProbe, L"legion-hard-exact-dxil-fp64.cso", L"Legion same-source exact DXIL diagnostic")) {
			hardBodyShareProbeMode = "dxil_exact";
			std::printf("[LegionResidentHardBodyShareProbe] exactOnly=%u mode=dxil_exact\n", hardBodyDxilContinuous ? 0u : 1u);
		} else {
			std::printf("[LegionResidentHardBodyShareProbeError] reason=unsupported_or_blob mode=dxil_exact\n");
			if (hardBodyDxilContinuous) return false;
		}
	} else if (GetEnvironmentVariableW(L"ISEKAI_LEGION_DIAGNOSTIC_SHARE_RNE", shareProbeSwitch, _countof(shareProbeSwitch)) == 1u &&
		(shareProbeSwitch[0] == L'1' || shareProbeSwitch[0] == L'2')) {
		const bool integer = shareProbeSwitch[0] == L'2';
		const char* mode = integer ? "u32_rne" : "fp64_residual";
		const wchar_t* shader = integer ? L"Res/legion_resident_hard_body_share_u32_probe_cs.hlsl" :
			L"Res/legion_resident_hard_body_share_probe_cs.hlsl";
		const char* entry = integer ? "LegionHardBodyShareU32Probe" : "LegionHardBodyShareProbe";
		if (!useFp64 || !hardBodyShareProbe.Init(device, shader, 4, 3, 2, fp64, entry)) {
			std::printf("[LegionResidentHardBodyShareProbeError] reason=unsupported_or_compile mode=%s\n", mode);
		} else {
			hardBodyShareProbeMode = mode;
			std::printf("[LegionResidentHardBodyShareProbe] exactOnly=1 mode=%s\n", mode);
		}
	}
	if (!hardBodyBind.Init(device, L"Res/legion_resident_body_start_apply_cs.hlsl", 2, 3, 2)) return false;
	if (!hardBodyApply.Init(device, L"Res/legion_resident_hard_body_apply_cs.hlsl", 3, 2, 3)) return false;
	hardBodyUsesFp64 = useFp64;
	std::printf("[LegionResidentHardBodyMode] fp64=%u orderedPasses=8\n", useFp64 ? 1u : 0u);
	return true;
}

bool EnsureHardBodyPartition(ID3D12Device* device) {
	if (hardBodyPartitionAttempted) return hardBodyPartition.pipeline != nullptr;
	hardBodyPartitionAttempted = true;
	// At a chosen early native step, compiling the alternate shader could
	// stall the visible source. Read the opt-in launcher's prepared blob next
	// to this isolated executable. No source compile or precision fallback.
	const bool ready = LoadHardBodyDiagnostic(device, hardBodyPartition,
		hardBodyUsesFp64 ? L"legion-hard-partition-fp64.cso" : L"legion-hard-partition-fp32.cso", L"Legion selected-step partition shader");
	std::printf("[LegionHardPartitionPrepare] ready=%u fp64=%u precompiled=1\n", ready ? 1u : 0u, hardBodyUsesFp64 ? 1u : 0u);
	return ready;
}

bool WantsHardBodyBaseline() {
	wchar_t flag[2]{};
	return GetEnvironmentVariableW(L"ISEKAI_LEGION_DIAGNOSTIC_DXIL_BASELINE", flag, _countof(flag)) == 1u && flag[0] == L'1';
}

bool EnsureHardBodyBaseline(ID3D12Device* device) {
	if (!hardBodyBaselineAttempted) {
		hardBodyBaselineAttempted = true;
		const bool ready = hardBodyDxilContinuous && hardBodyUsesFp64 && LoadHardBodyDiagnostic(device, hardBodyBaseline,
			L"legion-hard-baseline-dxil-fp64.cso", L"Legion selected baseline backend");
		std::printf("[LegionHardBaselinePrepare] ready=%u diagnosticOnly=1\n", ready ? 1u : 0u);
	}
	return hardBodyBaseline.pipeline != nullptr;
}

bool WantsMotorWitness() {
	static const bool enabled = [] {
		wchar_t flag[2]{};
		return GetEnvironmentVariableW(L"ISEKAI_LEGION_MOTOR_WITNESS", flag, _countof(flag)) == 1u && flag[0] == L'1';
	}();
	return enabled;
}

HardFirst::Mode RequestedFirstHardWitness() {
	static const HardFirst::Mode mode = [] {
		wchar_t flag[2]{};
		if (GetEnvironmentVariableW(L"ISEKAI_LEGION_HARD_FIRST_WITNESS", flag, _countof(flag)) != 1u)
			return HardFirst::Mode::Off;
		return flag[0] == L'1' ? HardFirst::Mode::Threshold :
			flag[0] == L'2' ? HardFirst::Mode::Bit : HardFirst::Mode::Off;
	}();
	return mode;
}

bool WantsFirstHardWitness() {
	return HardFirst::IsCaptureMode(RequestedFirstHardWitness()) &&
		!firstHardSearch.closed && !GetCapture().ExactBodyTraceSourceStep();
}

bool WantsDeviceProjectileCandidates() {
	static const bool enabled = [] {
		wchar_t flag[2]{};
		return GetEnvironmentVariableW(L"ISEKAI_LEGION_DEVICE_PROJECTILE_CANDIDATES", flag, _countof(flag)) == 1u && flag[0] == L'1';
	}();
	return enabled;
}

bool EnsurePipeline(ID3D12Device* device) {
	if (pipelineAttempted) return root && pipeline;
	pipelineAttempted = true;
	D3D12_ROOT_PARAMETER parameters[9]{};
	parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	parameters[0].Constants = {0, 0, 10};
	for (UINT i = 0; i < 2; ++i) {
		parameters[1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		parameters[1 + i].Descriptor.ShaderRegister = i;
		parameters[3 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
		parameters[3 + i].Descriptor.ShaderRegister = i;
	}
	parameters[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
	parameters[5].Descriptor.ShaderRegister = 2;
	parameters[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
	parameters[6].Descriptor.ShaderRegister = 3;
	parameters[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
	parameters[7].Descriptor.ShaderRegister = 4;
	parameters[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	parameters[8].Descriptor.ShaderRegister = 2;
	D3D12_ROOT_SIGNATURE_DESC rootDesc{};
	rootDesc.NumParameters = _countof(parameters);
	rootDesc.pParameters = parameters;
	ComPtr<ID3DBlob> signature, errors;
	if (FAILED(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, nullptr)) ||
		FAILED(device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&root)))) return false;
	RegisterGpuResource(root, GpuResourceCategory::GlobalObject, GpuResourceOwnerKind::FeatureOwned,
		0, "LegionResidentMotion.Root", L"Legion Resident Motion Root Signature");
	ComPtr<ID3DBlob> bytecode;
	const D3D_SHADER_MACRO defines[] = {{"LEGION_RESIDENT_BODY_GPU_START", "1"},
		{"LEGION_MOTOR_ROOT_WITNESS", WantsMotorWitness() ? "1" : "0"}, {nullptr, nullptr}};
	const auto hr = D3DCompileFromFile(L"Res/legion_resident_motion_cs.hlsl", defines, D3D_COMPILE_STANDARD_FILE_INCLUDE,
		"main", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_IEEE_STRICTNESS |
		D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &bytecode, &errors);
	if (FAILED(hr) || !bytecode) {
		if (errors) std::printf("[LegionResidentMotionAuditError] compile=%s\n", static_cast<const char*>(errors->GetBufferPointer()));
		return false;
	}
	D3D12_COMPUTE_PIPELINE_STATE_DESC pipelineDesc{};
	pipelineDesc.pRootSignature = root;
	pipelineDesc.CS = {bytecode->GetBufferPointer(), bytecode->GetBufferSize()};
	if (FAILED(device->CreateComputePipelineState(&pipelineDesc, IID_PPV_ARGS(&pipeline)))) return false;
	RegisterGpuResource(pipeline, GpuResourceCategory::PipelineState, GpuResourceOwnerKind::FeatureOwned,
		0, "LegionResidentMotion.Pipeline", L"Legion Resident Motion Pipeline");
	std::printf("[LegionResidentMotorMode] response=uint_rne\n");
	return true;
}
}

void PollRetired(ID3D12GraphicsCommandList* cmd) {
	if (!IsD3D12ActiveMainRecordingList(cmd)) return;
	ObserveSharedPublications(GetD3D12CommandRecordingSerial());
	if (WantsFirstHardWitness()) {
		CollectFirstHardInOrder();
		return;
	}
	const int slot = GetD3D12RecordingCommandSlot();
	if (slot >= 0 && static_cast<std::size_t>(slot) < slots.size()) slots[slot].Collect(static_cast<UINT>(slot));
}

View Record(ID3D12GraphicsCommandList* cmd, const MotionRequest* requests, UINT count,
	const MotionBody* bodies, UINT bodyCount, std::uint64_t sourceStep, std::uint64_t visit, UINT residentEpoch,
	const BodySolveRow* hardBodies, UINT hardBodyCount, bool exactBodyTrace) {
	if (!IsD3D12ActiveMainRecordingList(cmd)) return {};
	const auto frame = FrameResources::GetStats();
	const int commandSlot = GetD3D12RecordingCommandSlot();
	const auto serial = GetD3D12CommandRecordingSerial();
	if (!serial || commandSlot < 0 || !frame.slots || frame.slots > slots.size() ||
		frame.activeFrameIndex >= frame.slots || static_cast<UINT>(commandSlot) != frame.activeFrameIndex) return {};
	auto& slot = slots[frame.activeFrameIndex];
	// This checks the exact old serial for this physical slot, not the last
	// submission or a predicted fence. A failed proof cannot authorize reuse.
	if (slot.recording == serial) return {};
	if (WantsFirstHardWitness()) {
		CollectFirstHardInOrder();
		if (slot.recording) return {};
	} else if (!slot.Collect(frame.activeFrameIndex)) return {};
	if (!requests || !count || count > MaxRequests || bodyCount > MaxBodies || (bodyCount && !bodies) ||
		!sourceStep || !visit || !residentEpoch || hardBodyCount > MaxHardBodyActors ||
		(hardBodyCount && !hardBodies) || (exactBodyTrace && !hardBodyCount)) return {};
	auto* device = GetDirect3DDevice();
	if (!device || !EnsurePipeline(device) || !slot.Ensure(device) ||
		(hardBodyCount && (!EnsureHardBodyPipeline(device) || !slot.EnsureHardBodyScratch()))) {
		if (hardBodyCount && WantsFirstHardWitness()) FirstHardError(visit, sourceStep, serial, "producer_prepare");
		return {};
	}
	if (exactBodyTrace && !slot.EnsureExactBodyScratch()) return {};
	const bool causalBodyTrace = exactBodyTrace && GetCapture().ExactBodyTraceSourceStep() == sourceStep && slot.EnsureCausalBodyReadback();
	if (causalBodyTrace) slot.causalNativeBodies.assign(hardBodies, hardBodies + hardBodyCount);
	const bool baselineRequested = causalBodyTrace && WantsHardBodyBaseline();
	const bool baselineBodyTrace = causalBodyTrace && baselineRequested && EnsureHardBodyBaseline(device) && slot.EnsureBaselineBodyTrace();
	const bool partitionBodyTrace = causalBodyTrace && !baselineRequested && EnsureHardBodyPartition(device) && slot.EnsurePartitionBodyResults();
	const auto witnessStep = GetCapture().ExactBodyTraceSourceStep();
	const bool motorWitness = WantsMotorWitness() && MotorWitness::CapturesMotor(sourceStep, witnessStep) && slot.EnsureMotorWitness();
	slot.motorWitnessIncludesBody = motorWitness && MotorWitness::CapturesBody(sourceStep, witnessStep);
	slot.motorWitnessRequests.clear();
	const auto orderedPreparation = LegionResidentProjectileOrderedFrame::Pipelines().Poll(device);
	const bool deviceCandidates = WantsDeviceProjectileCandidates();
	const auto devicePreparation = deviceCandidates ? LegionResidentProjectileOrderedFrame::Pipelines().PollDevice(device)
		: LegionResidentProjectileOrderedFrame::Preparation::Ready;
	const auto transactionPreparation = LegionResidentProjectileOrderedFrame::Pipelines().PollCommit(device, [](ID3D12Device* creating) {
		return LegionResidentProjectileOrderedFrame::PreparePass("ordered_commit",
			LegionResidentProjectileOrderedCommitFrame::CommitPipeline(), creating);
	});
	ObserveSharedPublications(serial);
	GetCapture().BuildLifecycleBatch(visit, sourceStep, residentEpoch, lifecycleRows);
	const auto lifecycleCount = static_cast<UINT>(lifecycleRows.size());
	if (lifecycleCount &&
		(!slot.EnsureLifecycleScratch() || (!lifecyclePublish.pipeline &&
			!lifecyclePublish.Init(device, L"Res/legion_resident_birth_cs.hlsl", 6, 1, 2)))) {
		std::printf("[LegionResidentLifecycleError] visit=%llu step=%llu reason=pipeline_or_slot\n",
			static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep));
		return {};
	}
	if (!residentState) {
		residentState = D3D12CreateDefaultBuffer(ResidentStateBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON, GpuResourceOwnerKind::FeatureOwned,
			"LegionResidentMotion.ResidentActors", L"Legion Resident Motion Persistent State");
		if (!residentState) return {};
	}
	if (!residentFlights) {
		residentFlights = D3D12CreateDefaultBuffer(ResidentFlightBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON, GpuResourceOwnerKind::FeatureOwned,
			"LegionResidentMotion.ResidentFlights", L"Legion Resident Motion Persistent Flight State");
		if (!residentFlights) return {};
	}
	if (!residentFlightKicks) {
		residentFlightKicks = D3D12CreateDefaultBuffer(ResidentFlightKickBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON, GpuResourceOwnerKind::FeatureOwned,
			"LegionResidentMotion.FlightKicks", L"Legion Resident Flight Kick Mailbox");
		if (!residentFlightKicks) return {};
	}
	if (!residentWorld) {
		residentWorld = D3D12CreateDefaultBuffer(sizeof(worldMirror), D3D12_RESOURCE_FLAG_NONE,
			D3D12_RESOURCE_STATE_COMMON, GpuResourceOwnerKind::FeatureOwned,
			"LegionResidentMotion.ResidentWorld", L"Legion Resident Motion Static Collision Bodies");
		if (!residentWorld) return {};
	}
	const bool initializeResident = !stateValid;
	if (initializeResident) {
		cmd->CopyBufferRegion(residentState, 0, slot.upload, ResidentZeroOffset, ResidentStateBytes);
		cmd->CopyBufferRegion(residentFlights, 0, slot.upload, ResidentZeroOffset, ResidentFlightBytes);
		cmd->CopyBufferRegion(residentFlightKicks, 0, slot.upload, ResidentZeroOffset, ResidentFlightKickBytes);
		stateZeroSerial = serial;
	}
	const auto requestBytes = sizeof(MotionRequest) * count;
	const auto bodyBytes = sizeof(MotionBody) * bodyCount;
	std::memcpy(slot.cpuUpload, requests, requestBytes);
	cmd->CopyBufferRegion(slot.inputs, 0, slot.upload, 0, requestBytes);
	const bool uploadWorld = bodyBytes && (!worldValid || worldMirrorCount != bodyCount ||
		std::memcmp(worldMirror.data(), bodies, bodyBytes) != 0);
	if (uploadWorld) {
		std::memcpy(worldMirror.data(), bodies, bodyBytes);
		std::memcpy(slot.cpuUpload + BodyOffset, bodies, bodyBytes);
		cmd->CopyBufferRegion(residentWorld, 0, slot.upload, BodyOffset, bodyBytes);
		worldMirrorCount = bodyCount;
		worldUploadSerial = serial;
	}
	cmd->CopyBufferRegion(slot.counters, 0, slot.upload, ZeroOffset, CounterBytes);
	if (lifecycleCount) {
		const auto bytes = sizeof(LifecycleSeed) * lifecycleCount;
		std::memcpy(slot.cpuUpload + SeedOffset, lifecycleRows.data(), bytes);
		cmd->CopyBufferRegion(slot.seedInputs, 0, slot.upload, SeedOffset, bytes);
	}
	if (hardBodyCount) {
		const auto bytes = sizeof(BodySolveRow) * hardBodyCount;
		std::memcpy(slot.cpuUpload + HardBodyOffset, hardBodies, bytes);
		cmd->CopyBufferRegion(slot.hardBodyInputs, 0, slot.upload, HardBodyOffset, bytes);
	}
	if (exactBodyTrace)
		cmd->CopyBufferRegion(slot.exactBodyTrace, 0, slot.upload, ZeroOffset, HardTraceHeaderWords * sizeof(std::uint32_t));
	// The old DIRECT ExecuteCommandLists is confirmed retired; these buffers
	// decay to COMMON between submissions. The copies promote to COPY_DEST.
	const D3D12_RESOURCE_BARRIER computeReady[] = {
		Transition(slot.inputs, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
		Transition(slot.counters, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
		Transition(slot.results, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
		Transition(slot.sweepStarts, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
		Transition(residentState, initializeResident ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
		Transition(residentFlights, initializeResident ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON,
			D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
		Transition(residentFlightKicks, initializeResident ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON,
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE)};
	cmd->ResourceBarrier(_countof(computeReady), computeReady);
	if (uploadWorld) {
		const auto worldReady = Transition(residentWorld, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		cmd->ResourceBarrier(1, &worldReady);
	}
	if (lifecycleCount) {
		const auto readSeeds = Transition(slot.seedInputs, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		cmd->ResourceBarrier(1, &readSeeds);
		cmd->SetComputeRootSignature(lifecyclePublish.root);
		cmd->SetPipelineState(lifecyclePublish.pipeline);
		const UINT seedConstants[] = {lifecycleCount, residentEpoch, static_cast<UINT>(visit), static_cast<UINT>(visit >> 32),
			static_cast<UINT>(sourceStep), static_cast<UINT>(sourceStep >> 32)};
		cmd->SetComputeRoot32BitConstants(0, _countof(seedConstants), seedConstants, 0);
		cmd->SetComputeRootShaderResourceView(1, slot.seedInputs->GetGPUVirtualAddress());
		cmd->SetComputeRootUnorderedAccessView(2, residentState->GetGPUVirtualAddress());
		cmd->SetComputeRootUnorderedAccessView(3, slot.counters->GetGPUVirtualAddress());
		cmd->Dispatch((lifecycleCount + GroupSize - 1) / GroupSize, 1, 1);
		const D3D12_RESOURCE_BARRIER completeSeed[] = {OrderUav(residentState), OrderUav(slot.counters)};
		cmd->ResourceBarrier(_countof(completeSeed), completeSeed);
		lifecycleInFlight.visit = visit;
		lifecycleInFlight.serial = serial;
		lifecycleInFlight.epoch = residentEpoch;
		lifecycleRows.swap(lifecycleInFlight.rows);
	}
	const auto copyMotorWitness = [&](ID3D12Resource* source, UINT64 offset, UINT64 bytes) {
		const auto toCopy = Transition(source, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
		cmd->ResourceBarrier(1, &toCopy);
		cmd->CopyBufferRegion(slot.motorWitnessReadback, offset, source, 0, bytes);
		const auto restore = Transition(source, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		cmd->ResourceBarrier(1, &restore);
	};
	if (motorWitness) copyMotorWitness(residentState, 0, ResidentStateBytes);
	cmd->SetComputeRootSignature(root);
	cmd->SetPipelineState(pipeline);
	const auto previousStep = sourceStep - 1u;
	const UINT parameters[] = {count, bodyCount, static_cast<UINT>(sourceStep), static_cast<UINT>(sourceStep >> 32),
		static_cast<UINT>(previousStep), static_cast<UINT>(previousStep >> 32),
		static_cast<UINT>(visit), static_cast<UINT>(visit >> 32), residentEpoch, motorWitness ? 1u : 0u};
	cmd->SetComputeRoot32BitConstants(0, _countof(parameters), parameters, 0);
	cmd->SetComputeRootShaderResourceView(1, slot.inputs->GetGPUVirtualAddress());
	cmd->SetComputeRootShaderResourceView(2, residentWorld->GetGPUVirtualAddress());
	cmd->SetComputeRootUnorderedAccessView(3, slot.results->GetGPUVirtualAddress());
	cmd->SetComputeRootUnorderedAccessView(4, slot.counters->GetGPUVirtualAddress());
	cmd->SetComputeRootUnorderedAccessView(5, residentState->GetGPUVirtualAddress());
	cmd->SetComputeRootUnorderedAccessView(6, slot.sweepStarts->GetGPUVirtualAddress());
	cmd->SetComputeRootUnorderedAccessView(7, residentFlights->GetGPUVirtualAddress());
	cmd->SetComputeRootShaderResourceView(8, residentFlightKicks->GetGPUVirtualAddress());
	cmd->Dispatch(static_cast<UINT>((count + GroupSize - 1) / GroupSize), 1, 1);
	if (motorWitness) {
		static_assert(ResidentStateBytes == MotorWitness::ActorBytes);
		copyMotorWitness(residentState, MotorWitness::ActorBytes, ResidentStateBytes);
		copyMotorWitness(slot.results, MotorWitness::ResultOffset, sizeof(MotionResult) * count);
		copyMotorWitness(slot.sweepStarts, MotorWitness::StartOffset, sizeof(MotionResult) * count);
		slot.motorWitnessRequests.assign(requests, requests + count);
		slot.motorWitnessEpoch = residentEpoch;
	}

	if (hardBodyCount) {
		const D3D12_RESOURCE_BARRIER bodyReady[] = {
			Transition(slot.hardBodyInputs, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			Transition(slot.sweepStarts, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			Transition(slot.hardBodyBound, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			Transition(slot.hardBodyResults, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			Transition(slot.results, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			OrderUav(slot.counters)};
		cmd->ResourceBarrier(_countof(bodyReady), bodyReady);
		cmd->SetComputeRootSignature(hardBodyBind.root);
		cmd->SetPipelineState(hardBodyBind.pipeline);
		const UINT bindConstants[] = {hardBodyCount, count};
		cmd->SetComputeRoot32BitConstants(0, _countof(bindConstants), bindConstants, 0);
		cmd->SetComputeRootShaderResourceView(1, slot.hardBodyInputs->GetGPUVirtualAddress());
		cmd->SetComputeRootShaderResourceView(2, slot.sweepStarts->GetGPUVirtualAddress());
		cmd->SetComputeRootShaderResourceView(3, slot.inputs->GetGPUVirtualAddress());
		cmd->SetComputeRootUnorderedAccessView(4, slot.hardBodyBound->GetGPUVirtualAddress());
		cmd->SetComputeRootUnorderedAccessView(5, slot.counters->GetGPUVirtualAddress());
		cmd->Dispatch((hardBodyCount + 63u) / 64u, 1, 1);
		const auto boundReady = Transition(slot.hardBodyBound, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		cmd->ResourceBarrier(1, &boundReady);
		const auto solveBody = [&](const BodyStage& stage, ID3D12Resource* bodyInput, ID3D12Resource* output, ID3D12Resource* trace, UINT opts) {
			cmd->SetComputeRootSignature(stage.root);
			cmd->SetPipelineState(stage.pipeline);
			const UINT constants[] = {hardBodyCount, bodyCount, count, opts};
			cmd->SetComputeRoot32BitConstants(0, _countof(constants), constants, 0);
			cmd->SetComputeRootShaderResourceView(1, bodyInput->GetGPUVirtualAddress());
			cmd->SetComputeRootShaderResourceView(2, residentWorld->GetGPUVirtualAddress());
			cmd->SetComputeRootShaderResourceView(3, slot.results->GetGPUVirtualAddress());
			cmd->SetComputeRootUnorderedAccessView(4, output->GetGPUVirtualAddress());
			cmd->SetComputeRootUnorderedAccessView(5, trace->GetGPUVirtualAddress());
			cmd->Dispatch(1, 1, 1);
		};
		const auto applyBody = [&](ID3D12Resource* bodyResult, UINT diagnosticOptions) {
			cmd->SetComputeRootSignature(hardBodyApply.root);
			cmd->SetPipelineState(hardBodyApply.pipeline);
			const UINT constants[] = {hardBodyCount, count, diagnosticOptions};
			cmd->SetComputeRoot32BitConstants(0, _countof(constants), constants, 0);
			cmd->SetComputeRootShaderResourceView(1, slot.hardBodyInputs->GetGPUVirtualAddress());
			cmd->SetComputeRootShaderResourceView(2, bodyResult->GetGPUVirtualAddress());
			cmd->SetComputeRootUnorderedAccessView(3, slot.results->GetGPUVirtualAddress());
			cmd->SetComputeRootUnorderedAccessView(4, residentState->GetGPUVirtualAddress());
			cmd->SetComputeRootUnorderedAccessView(5, slot.counters->GetGPUVirtualAddress());
			cmd->Dispatch((hardBodyCount + 63u) / 64u, 1, 1);
		};
		// The real continuation and exact-seed comparison share the same
		// cohort/physics step, but the latter cannot write living poses.
		// Replace the single shadow live solve, not a second parallel simulation.
		// CPU authority and the exact-only comparator remain outside this writeback.
		solveBody(hardBodyDxilContinuous ? hardBodyShareProbe : hardBodySolve,
			slot.hardBodyBound, slot.hardBodyResults, slot.counters, 0u);
		if (hardBodyCount >= 2u && WantsFirstHardWitness()) {
			if (slot.EnsureFirstHardReadback()) {
				slot.firstHardScope = {visit, sourceStep, serial, 0u, residentEpoch, frame.activeFrameIndex,
					hardBodyCount, count, bodyCount, hardBodyDxilContinuous, hardBodyUsesFp64, RequestedFirstHardWitness()};
				slot.firstHardNative.assign(hardBodies, hardBodies + hardBodyCount);
				if (!firstHardSearch.armedLogged) {
					firstHardSearch.armedLogged = true;
					std::printf("[LegionHardFirstArm] visit=%llu step=%llu epoch=%u recording=%llu mode=%u\n",
						static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep), residentEpoch,
						static_cast<unsigned long long>(serial), static_cast<unsigned>(slot.firstHardScope.mode));
				}
			} else FirstHardError(visit, sourceStep, serial, "allocate");
		}
		if (!slot.firstHardNative.empty()) {
			// Snapshot exactly what this solve read and wrote. All FOUR
			// resources are restored for Apply and later graphics consumers.
			const auto copy = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES state, UINT64 offset, UINT64 bytes) {
				if (!bytes) return;
				const auto ready = Transition(resource, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
				cmd->ResourceBarrier(1, &ready);
				cmd->CopyBufferRegion(slot.firstHardReadback, offset, resource, 0, bytes);
				const auto restore = Transition(resource, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
				cmd->ResourceBarrier(1, &restore);
			};
			copy(slot.hardBodyBound, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, HardFirst::BoundOffset,
				UINT64(hardBodyCount) * sizeof(BodySolveRow));
			copy(slot.results, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, HardFirst::MotorOffset, UINT64(count) * sizeof(MotionResult));
			copy(slot.hardBodyResults, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, HardFirst::SolvedOffset,
				UINT64(hardBodyCount) * sizeof(MotionResult));
			copy(residentWorld, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, HardFirst::WorldOffset, bodyBytes);
		}
		if (exactBodyTrace) {
			const D3D12_RESOURCE_BARRIER ready[] = {
				Transition(slot.exactBodyResults, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
				Transition(slot.exactBodyTrace, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)};
			cmd->ResourceBarrier(_countof(ready), ready);
			solveBody(hardBodyShareProbe.pipeline ? hardBodyShareProbe : hardBodySolve, slot.hardBodyInputs, slot.exactBodyResults, slot.exactBodyTrace, 2u | 4u);
			if (hardBodyShareProbeMode) {
				std::printf("[LegionResidentHardBodyShareProbeDispatch] visit=%llu step=%llu recording=%llu mode=%s\n",
					static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep),
					static_cast<unsigned long long>(serial), hardBodyShareProbeMode);
			}
			const D3D12_RESOURCE_BARRIER exactDone[] = {
				Transition(slot.exactBodyResults, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
				Transition(slot.exactBodyTrace, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE)};
			cmd->ResourceBarrier(_countof(exactDone), exactDone);
			cmd->CopyBufferRegion(slot.exactBodyTraceReadback, 0, slot.exactBodyTrace, 0, HardPairTraceBytes);
			if (causalBodyTrace) {
				// Sample both paths before live Apply overwrites the motor output.
				const auto copy = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES prior, UINT64 offset, UINT64 size) {
					const auto to = Transition(resource, prior, D3D12_RESOURCE_STATE_COPY_SOURCE);
					cmd->ResourceBarrier(1, &to);
					cmd->CopyBufferRegion(slot.causalBodyReadback, offset, resource, 0, size);
					const auto back = Transition(resource, D3D12_RESOURCE_STATE_COPY_SOURCE, prior);
					cmd->ResourceBarrier(1, &back);
				};
				copy(slot.hardBodyBound, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, 0, UINT64(hardBodyCount) * sizeof(BodySolveRow));
				copy(slot.results, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, CausalMotorOffset, UINT64(count) * sizeof(MotionResult));
				copy(slot.hardBodyResults, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, CausalLiveOffset, UINT64(hardBodyCount) * sizeof(MotionResult));
				copy(slot.exactBodyResults, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, CausalExactOffset, UINT64(hardBodyCount) * sizeof(MotionResult));
				if (baselineBodyTrace) {
					const auto writable = Transition(slot.baselineBodyResults, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
					// The resident comparison sees exactly the live options and
					// views. No resident mutation occurs until both results exist.
					const auto traceWritable = Transition(slot.exactBodyTrace, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
					const D3D12_RESOURCE_BARRIER beginBaseline[] = {writable, traceWritable};
					cmd->ResourceBarrier(_countof(beginBaseline), beginBaseline);
					solveBody(hardBodyBaseline, slot.hardBodyBound, slot.baselineBodyResults, slot.exactBodyTrace, 0u);
					copy(slot.baselineBodyResults, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, BackendLiveOffset, UINT64(hardBodyCount) * sizeof(MotionResult));
					// The previous candidate trace has been copied to its own
					// readback. Clear only the trace header before reusing the UAV.
					const auto traceReset = Transition(slot.exactBodyTrace, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
					cmd->ResourceBarrier(1, &traceReset);
					cmd->CopyBufferRegion(slot.exactBodyTrace, 0, slot.upload, ZeroOffset, HardTraceHeaderWords * sizeof(std::uint32_t));
					const auto traceReady = Transition(slot.exactBodyTrace, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
					cmd->ResourceBarrier(1, &traceReady);
					solveBody(hardBodyBaseline, slot.hardBodyInputs, slot.baselineBodyResults, slot.exactBodyTrace, 2u | 4u);
					copy(slot.baselineBodyResults, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, BackendSeedOffset, UINT64(hardBodyCount) * sizeof(MotionResult));
					const auto traceDone = Transition(slot.exactBodyTrace, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
					cmd->ResourceBarrier(1, &traceDone);
					cmd->CopyBufferRegion(slot.baselineTraceReadback, 0, slot.exactBodyTrace, 0, HardPairTraceBytes);
				}
				if (partitionBodyTrace) {
					// Same immutable t0/t1/t2 and opts=0 as the live serial solve.
					// The prior exact trace is already copied; reuse its UAV for
					// four partition counters, not for a second endpoint buffer.
					const D3D12_RESOURCE_BARRIER partitionReady[]{
						Transition(slot.partitionBodyResults, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
						Transition(slot.exactBodyTrace, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)};
					cmd->ResourceBarrier(_countof(partitionReady), partitionReady);
					solveBody(hardBodyPartition, slot.hardBodyBound, slot.partitionBodyResults, slot.exactBodyTrace, 0u);
					const D3D12_RESOURCE_BARRIER partitionDone[]{
						Transition(slot.partitionBodyResults, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE),
						Transition(slot.exactBodyTrace, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE)};
					cmd->ResourceBarrier(_countof(partitionDone), partitionDone);
					cmd->CopyBufferRegion(slot.causalBodyReadback, CausalPartitionOffset, slot.partitionBodyResults, 0, UINT64(hardBodyCount) * sizeof(MotionResult));
					cmd->CopyBufferRegion(slot.causalBodyReadback, CausalPartitionStatsOffset, slot.exactBodyTrace, 0, sizeof(std::uint32_t) * HardTraceHeaderWords);
				}
			}
		}
		const D3D12_RESOURCE_BARRIER bodyDone[] = {
			Transition(slot.hardBodyResults, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			Transition(slot.results, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			OrderUav(residentState), OrderUav(slot.counters)};
		cmd->ResourceBarrier(_countof(bodyDone), bodyDone);
		const bool auditRawBits = !slot.firstHardNative.empty() && slot.firstHardScope.mode == HardFirst::Mode::Bit;
		applyBody(slot.hardBodyResults, auditRawBits ? 2u : 0u);
		if (exactBodyTrace) {
			// The second apply entry only computes diagnostics, but still
			// binds these shared UAVs to the same root signature.
			const auto ordered = OrderUav(slot.counters);
			cmd->ResourceBarrier(1, &ordered);
			applyBody(slot.exactBodyResults, 1u);
		}
	}

	if (slot.motorWitnessIncludesBody)
		copyMotorWitness(residentState, MotorWitness::AfterBodyOffset, ResidentStateBytes);
	const D3D12_RESOURCE_BARRIER copiesReady[] = {
		Transition(slot.results, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
		OrderUav(slot.counters),
		// Shared across frame slots, but all writes/reads are on DIRECT and
		// ordered by this barrier. CPU never needs to retire it to continue.
		Transition(residentState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
		// Queue-owned sidecar; do not enqueue a readback for its flight state.
		Transition(residentFlights, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON)};
	cmd->ResourceBarrier(_countof(copiesReady), copiesReady);
	if (const auto* phase = LegionResidentProjectilePhaseCapture::GetCapture().ForStep(visit, sourceStep)) {
		std::printf("[LegionProjectilePhaseSnapshot] visit=%llu step=%llu actors=%u flights=%u priorHits=%u complete=%u unsupported=%u revision=%u recording=%llu\n",
			static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep),
			static_cast<UINT>(phase->actors.size()), static_cast<UINT>(phase->flights.size()),
			static_cast<UINT>(phase->priorHitIds.size()), phase->Complete() ? 1u : 0u, phase->unsupported,
			phase->catalog.revision, static_cast<unsigned long long>(serial));
		using LegionResidentProjectileOrderedFrame::Preparation;
		if (orderedPreparation != Preparation::Ready || devicePreparation != Preparation::Ready) {
			const char* reason = devicePreparation != Preparation::Ready
				? (devicePreparation == Preparation::Failed ? "device_pipeline_failed" : "device_pipeline_pending")
				: (orderedPreparation == Preparation::Failed ? "pipeline_failed" : "pipeline_pending");
			std::printf("[LegionProjectileOrderedSamplesSkipped] visit=%llu step=%llu reason=%s\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep), reason);
		} else {
			namespace Ordered = LegionResidentProjectileOrderedInputs;
			namespace Transaction = LegionResidentProjectileOrderedCommitInputs;
			namespace CommitFrame = LegionResidentProjectileOrderedCommitFrame;
			const auto& motor = GetCapture();
			using PoseCause = LegionResidentMotion::Capture::PoseBindCause;
			std::array<UINT, static_cast<size_t>(PoseCause::Count)> hostPoseCauses{};
			std::vector<CommitFrame::NativeUnboundWitness> nativeUnbound;
			const auto bindPose = [&](UINT id, UINT generation, const float (&nativeRoot)[3], bool recordCause) -> Ordered::PoseBinding {
				const auto binding = motor.FindRecordedPoseBinding(visit, sourceStep, id, generation, nativeRoot);
				if (recordCause) ++hostPoseCauses[static_cast<size_t>(binding.cause)];
				if (binding.motionIndex >= count || binding.residentIndex >= MaxResidentActors) {
					if (deviceCandidates && recordCause) nativeUnbound.push_back({id, generation, static_cast<UINT>(binding.cause)});
					return {};
				}
				return {binding.motionIndex, binding.residentIndex};
			};
			const auto packed = Ordered::Pack(*phase, [&](UINT id, UINT generation, const float (&root)[3]) {
				return bindPose(id, generation, root, true);
			}, orderedProjectileInputs, deviceCandidates ? Ordered::CandidateSource::Device : Ordered::CandidateSource::NativeCompact);
			if (deviceCandidates && packed == Ordered::Status::Ready) {
				const auto& scopes = orderedProjectileInputs.deviceScopes;
				const auto player = std::find_if(scopes.begin(), scopes.end(), [](const auto& scope) {
					return scope.flags == LegionResidentProjectileCandidatesAbi::ScopeNativePlayer;
				});
				const auto shapeFlags = player != scopes.end() ? orderedProjectileInputs.geometrySeeds[player->actorOrdinal].flags : 0u;
				std::printf("[LegionProjectileDevicePlayerBinding] visit=%llu step=%llu recording=%llu nativePlayer=%u generation=%u admitted=%u seedFlags=%u\n",
					static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep), static_cast<unsigned long long>(serial),
					phase->nativePlayer.entity, phase->nativePlayer.generation, player != scopes.end() ? 1u : 0u, shapeFlags);
			}
			if (packed == Ordered::Status::Ready && orderedProjectileInputs.missingPoseRows) {
				const auto at = [&](PoseCause cause) { return hostPoseCauses[static_cast<size_t>(cause)]; };
				std::printf("[LegionProjectileOrderedHostPoseCauses] visit=%llu step=%llu missingRows=%u boundActors=%u wrongSource=%u untracked=%u noMotor=%u bodyWithoutMotor=%u lifeChanged=%u badBodyLink=%u rootChanged=%u rootBits=%u\n",
					static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep), orderedProjectileInputs.missingPoseRows,
					at(PoseCause::Bound), at(PoseCause::WrongSource), at(PoseCause::UntrackedActor), at(PoseCause::NoCurrentMotor),
					at(PoseCause::BodyWithoutMotor), at(PoseCause::LifeChanged), at(PoseCause::BodyLinkMissing), at(PoseCause::NativeRootChanged),
					at(PoseCause::NativeRootBitDifference));
			}
			const bool onlyExpiryOrSkip = packed == Ordered::Status::NoGeometry &&
				!orderedProjectileInputs.skippedAdvance && !phase->flights.empty();
			if (packed == Ordered::Status::Ready || onlyExpiryOrSkip) {
				const LegionResidentProjectileDispatch::BufferView motion{slot.results, 0, count};
				const LegionResidentProjectileDispatch::BufferView residents{residentState, 0, MaxResidentActors};
				if (!slot.projectileOrdered.Record(device, cmd, *phase, orderedProjectileInputs, motion, residents,
					{slot.counters, 0u, AuditWords}, residentEpoch, serial, deviceCandidates)) {
					std::printf("[LegionProjectileOrderedSamplesError] visit=%llu step=%llu reason=record_binding\n",
						static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep));
				} else if (transactionPreparation != Preparation::Ready) {
					std::printf("[LegionProjectileOrderedTransactionSkipped] visit=%llu step=%llu reason=%s\n",
						static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep),
						transactionPreparation == Preparation::Failed ? "pipeline_failed" : "pipeline_pending");
				} else {
					// Original authoring has <=16 successes per ordinary splash;
					// Pack verifies its actual all-flight bound against this capacity
					// before creating a transaction. Oversized batches are refused.
					constexpr UINT SplashEffectLimit = 16384u;
					// Visible audit only: the scratch transaction can try a real elite
					// launch now. The native gameplay path remains authoritative.
					const Transaction::Options options{residentEpoch, serial, MaxResidentActors, SplashEffectLimit, true, true};
					const auto status = Transaction::Pack(*phase, orderedProjectileInputs,
						options,
						[&](UINT id, UINT generation, const float (&root)[3]) { return bindPose(id, generation, root, false); },
						Transaction::CapturedPlainNpcSplashRecipe{}, orderedTransactionInputs);
					if (status == Transaction::Status::Ready && deviceCandidates)
						orderedTransactionInputs.plan.flags |= LegionResidentProjectileOrderedCommitAbi::BatchDeviceCandidates;
					const auto* geometry = slot.projectileOrdered.ForSameRecording(visit, sourceStep, serial,
						residentEpoch, phase->catalog.revision);
					if (status != Transaction::Status::Ready) {
						std::printf("[LegionProjectileOrderedTransactionSkipped] visit=%llu step=%llu reason=pack_rejected status=%u\n",
							static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep), static_cast<UINT>(status));
						if (status == Transaction::Status::SplashUnsupported)
							Transaction::PrintSplashRejection(visit, sourceStep, orderedTransactionInputs.rejection);
					} else if (!geometry || !slot.projectileTransaction.Record(device, cmd, orderedTransactionInputs,
						CommitFrame::ReadViews{geometry->shafts, geometry->samples, geometry->segments,
							geometry->catalog, geometry->bodies, geometry->terrain, geometry->geometry, residents,
							geometry->candidateHeaders, geometry->candidateDiagnostics}, serial,
						{residentFlightKicks, 0u, MaxResidentActors}, nativeUnbound)) {
						std::printf("[LegionProjectileOrderedTransactionSkipped] visit=%llu step=%llu reason=record_binding\n",
							static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep));
					} else {
						const auto& plan = orderedTransactionInputs.plan;
						if (deviceCandidates)
							std::printf("[LegionProjectileDeviceCandidatesDispatch] visit=%llu step=%llu recording=%llu flights=%u actors=%u\n",
								static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep),
								static_cast<unsigned long long>(serial), plan.advanceCount, plan.actorCount);
						std::printf("[LegionProjectileOrderedTransactionDispatch] visit=%llu step=%llu dense=%u advance=%u deferredLaunch=%u recording=%llu eliteLaunchScratch=%u phase=%u revision=%u\n",
							static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep), plan.slotCount,
							plan.advanceCount, orderedTransactionInputs.deferredLaunchShadowFlights, static_cast<unsigned long long>(serial),
							(plan.flags & LegionResidentProjectileOrderedCommitAbi::BatchAllowEliteLaunch) ? 1u : 0u,
							plan.phaseToken, plan.worldRevision);
					}
				}
			} else {
				std::printf("[LegionProjectileOrderedSamplesSkipped] visit=%llu step=%llu packStatus=%u reason=pack_rejected\n",
					static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep), static_cast<UINT>(packed));
			}
		}
	}
	const auto& capture = LegionResidentProjectileCapture::GetCapture();
	if (const auto* projectileBatch = capture.ForStep(visit, sourceStep)) {
		using namespace LegionResidentProjectileBodyCapture;
		const auto& motorCapture = LegionResidentMotion::GetCapture();
		using PoseCause = LegionResidentMotion::Capture::PoseBindCause;
		std::array<UINT, static_cast<size_t>(PoseCause::Count)> causes{};
		const auto* body = LegionResidentProjectileBodyCapture::GetCapture().Bind(*projectileBatch,
			[&](uint32_t id, uint32_t generation, const float (&root)[3]) -> MotionBinding {
				const auto binding = motorCapture.FindRecordedPoseBinding(visit, sourceStep, id, generation, root);
				++causes[static_cast<size_t>(binding.cause)];
				if (binding.motionIndex >= count || binding.residentIndex >= MaxResidentActors) return {};
				return {binding.motionIndex, binding.residentIndex};
			});
		if (body && !body->jobs.empty()) {
			const auto sum = [&](PoseCause cause) { return causes[static_cast<size_t>(cause)]; };
			std::printf("[LegionProjectilePoseBinding] visit=%llu step=%llu bound=%u wrongSource=%u untracked=%u noMotor=%u bodyWithoutMotor=%u lifeChanged=%u badBodyLink=%u rootChanged=%u rootBits=%u\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep),
				sum(PoseCause::Bound), sum(PoseCause::WrongSource), sum(PoseCause::UntrackedActor),
				sum(PoseCause::NoCurrentMotor), sum(PoseCause::BodyWithoutMotor), sum(PoseCause::LifeChanged),
				sum(PoseCause::BodyLinkMissing), sum(PoseCause::NativeRootChanged), sum(PoseCause::NativeRootBitDifference));
		}
		if (!slot.projectileShaft.Record(device, cmd, *projectileBatch, residentEpoch, body ? &body->segments : nullptr)) {
			std::printf("[LegionProjectileShaftError] visit=%llu step=%llu reason=record_binding\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep));
		} else if (body && !slot.projectileBody.Record(device, cmd, *body,
			slot.projectileShaft.ForSameRecording(), {slot.results, 0, count}, {residentState, 0, MaxResidentActors},
			visit, sourceStep, projectileBatch->catalog.revision, residentEpoch)) {
			std::printf("[LegionProjectileBodyError] visit=%llu step=%llu reason=record_binding\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep));
		} else if (!body) {
			std::printf("[LegionProjectileBodySkipped] visit=%llu step=%llu reason=native_slice_unpublished\n",
				static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep));
		}
	} else if (const auto status = capture.StatusForStep(visit, sourceStep);
		status != LegionResidentProjectileCapture::Status::NoEligibleFlights) {
		std::printf("[LegionProjectileShaftSkipped] visit=%llu step=%llu sourceStatus=%u\n",
			static_cast<unsigned long long>(visit), static_cast<unsigned long long>(sourceStep), static_cast<unsigned>(status));
	}
	// Same-list renderer reads GPU positions directly. Appending audit
	// counters stays on DIRECT; the host only observes a retired receipt.
	slot.recording = serial;
	slot.receiptSealed = false;
	slot.step = sourceStep;
	slot.visit = visit;
	slot.count = count;
	slot.worldBytes = uploadWorld ? static_cast<UINT>(bodyBytes) : 0u;
	slot.lifecycleOffered = lifecycleCount;
	slot.hardBodyCount = hardBodyCount;
	slot.hasExactTrace = exactBodyTrace;
	slot.hasCausalBodyTrace = causalBodyTrace;
	slot.hasPartitionBodyTrace = partitionBodyTrace;
	slot.hasBaselineBodyTrace = baselineBodyTrace;
	slot.continuousBodyDxil = hardBodyCount != 0u && hardBodyDxilContinuous;
	return {slot.results->GetGPUVirtualAddress(), count, sourceStep, slot.counters->GetGPUVirtualAddress()};
}

void SealRenderReceipt(ID3D12GraphicsCommandList* cmd, const View& view) {
	if (!view.renderReceiptAddress || !IsD3D12ActiveMainRecordingList(cmd)) return;
	const int current = GetD3D12RecordingCommandSlot();
	if (current < 0 || static_cast<size_t>(current) >= slots.size()) return;
	auto& slot = slots[current];
	if (slot.receiptSealed || slot.recording != GetD3D12CommandRecordingSerial() ||
		slot.step != view.sourceStep || slot.counters->GetGPUVirtualAddress() != view.renderReceiptAddress) return;
	const auto readable = Transition(slot.counters, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
	cmd->ResourceBarrier(1, &readable);
	cmd->CopyBufferRegion(slot.readback, 0, slot.counters, 0, CounterBytes);
	slot.receiptSealed = true;
}

void Shutdown() {
	if (WantsFirstHardWitness()) CollectFirstHardInOrder();
	for (UINT i = 0; i < slots.size(); ++i) {
		slots[i].Collect(i); // only already retired slots; no wait on shutdown here
		slots[i].Release();
	}
	ReleaseD3D12ObjectAfterGpuIdle(pipeline, "LegionResidentMotion.Pipeline");
	ReleaseD3D12ObjectAfterGpuIdle(root, "LegionResidentMotion.Root");
	ReleaseD3D12ObjectAfterGpuIdle(residentState, "LegionResidentMotion.ResidentActors");
	ReleaseD3D12ObjectAfterGpuIdle(residentFlights, "LegionResidentMotion.ResidentFlights");
	ReleaseD3D12ObjectAfterGpuIdle(residentFlightKicks, "LegionResidentMotion.FlightKicks");
	ReleaseD3D12ObjectAfterGpuIdle(residentWorld, "LegionResidentMotion.ResidentWorld");
	hardBodySolve.Release();
	hardBodyPartition.Release();
	hardBodyBaseline.Release();
	hardBodyShareProbe.Release();
	hardBodyShareProbeMode = nullptr;
	hardBodyApply.Release();
	hardBodyBind.Release();
	lifecyclePublish.Release();
	lifecycleInFlight = {};
	lifecycleRows.clear();
	LegionResidentProjectileShaftFrame::GetPipeline().ReleaseAfterIdle();
	LegionResidentProjectileBodyFrame::AccessPipeline().ReleaseAfterIdle();
	LegionResidentProjectileBodyFrame::BodyPipeline().ReleaseAfterIdle();
	LegionResidentProjectileBodyFrame::IntentPipeline().ReleaseAfterIdle();
	LegionResidentProjectileOrderedFrame::Pipelines().Release();
	LegionResidentProjectileOrderedCommitFrame::CommitPipeline().ReleaseAfterIdle();
	orderedProjectileInputs = {};
	orderedTransactionInputs = {};
	hardBodyAttempted = hardBodyPartitionAttempted = hardBodyBaselineAttempted = hardBodyUsesFp64 = false;
	hardBodyDxilContinuous = false;
	residentState = nullptr;
	residentFlights = nullptr;
	residentFlightKicks = nullptr;
	residentWorld = nullptr;
	worldValid = stateValid = false;
	worldUploadSerial = stateZeroSerial = 0;
	worldMirrorCount = 0;
	pipeline = nullptr;
	root = nullptr;
	pipelineAttempted = false;
}
}
