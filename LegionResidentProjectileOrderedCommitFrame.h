#pragma once

#include "D3D12ComputeBufferUtils.h"
#include "Direct3D12.h"
#include "LegionResidentProjectileDispatch.h"
#include "LegionResidentProjectileOrderedCommitInputs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

bool IsD3D12ActiveMainRecordingList(const ID3D12GraphicsCommandList* commandList) noexcept;

namespace LegionResidentProjectileOrderedCommitFrame {
namespace D3D = LegionResidentProjectileDispatch;
namespace Abi = LegionResidentProjectileOrderedCommitAbi;
namespace LaunchAbi = LegionResidentProjectileLaunchAbi;
namespace CandidateAbi = LegionResidentProjectileCandidatesAbi;
namespace CommitInputs = LegionResidentProjectileOrderedCommitInputs;

// Ensure is owned by the caller's PSO preparation worker. The recording path
// only uses the already-prepared pipeline; it never compiles or waits.
inline D3D::OrderedCommitPipeline& CommitPipeline() { static D3D::OrderedCommitPipeline pipeline; return pipeline; }

// Producer retains its physical slot through the same DIRECT fence. The views
// must come from the already-validated same recording (not a previous frame or
// legacy shaft audit), in NON_PIXEL_SHADER_RESOURCE or GENERIC_READ state.
// Logically empty views still bind a real capacity-one descriptor.
struct ReadViews {
	D3D::BufferView shafts, samples, segments, catalog, bodies, terrain, geometry, residents, candidates, candidateDiagnostics;
};

struct NativeUnboundWitness { UINT entity, generation, cause; };

namespace Detail {
inline constexpr UINT ViewsCapacity(UINT logical) noexcept { return (std::max)(1u, logical); }
inline constexpr UINT64 Joined(UINT lo, UINT hi) noexcept { return UINT64(lo) | (UINT64(hi) << 32u); }

inline bool ExactScope(const Abi::BatchPlan& a, const Abi::BatchReceipt& b) noexcept {
	return a.stepLo == b.stepLo && a.stepHi == b.stepHi && a.phaseToken == b.phaseToken && a.worldRevision == b.worldRevision &&
		a.visitLo == b.visitLo && a.visitHi == b.visitHi && a.epoch == b.epoch && a.tokenLo == b.tokenLo && a.tokenHi == b.tokenHi;
}

inline bool IsExactRetirement(UINT64 expected, UINT64 recording, UINT64 completedFence) noexcept {
	return expected && expected == recording && completedFence && completedFence != (std::numeric_limits<UINT64>::max)();
}

inline bool CandidateWitnessCurrent(const Abi::BatchPlan& p, const CandidateAbi::Diagnostic& d,
	const Abi::RejectionDetail& detail, UINT projectile, UINT generation) noexcept {
	const auto mask = d.witnessMask;
	if (detail.stage != Abi::RejectStage::DeviceCandidates || detail.innerCode != 2u ||
		!mask || (mask & ~(CandidateAbi::DiagnosticMissing | CandidateAbi::DiagnosticCrossing)) ||
		d.step[0] != p.stepLo || d.step[1] != p.stepHi || d.visit[0] != p.visitLo || d.visit[1] != p.visitHi ||
		d.epoch != p.epoch || d.revision != p.worldRevision || d.phaseToken != p.phaseToken ||
		d.flightOrdinal != detail.ordinal || d.flightOrdinal >= p.advanceCount || d.projectile != projectile ||
		d.projectileGeneration != generation || d.segmentRevision != 1u) return false;
	const auto actor = [&](const CandidateAbi::ActorWitness& row, UINT reasonMask) {
		return row.entity && row.generation && row.ordinal < p.actorCount && row.rejectStatus &&
			!(row.rejectStatus & ~reasonMask) && (detail.laneStates & row.rejectStatus) == row.rejectStatus;
	};
	return (!(mask & CandidateAbi::DiagnosticMissing) || actor(d.missing, CandidateAbi::StaleGeometry | CandidateAbi::GeometryUnavailable)) &&
		(!(mask & CandidateAbi::DiagnosticCrossing) || actor(d.crossing, CandidateAbi::CoverageMismatch));
}

inline bool ValidInputs(const CommitInputs::Inputs& p, const ReadViews& v) noexcept {
	const auto& a = p.plan;
	const auto& d = p.dispatch;
	if (!(a.flags & Abi::BatchInputsComplete) || (a.flags & ~(Abi::BatchInputsComplete | Abi::BatchAllowPlainSplash | Abi::BatchAllowEliteLaunch | Abi::BatchDeviceCandidates)) ||
		!Joined(a.tokenLo, a.tokenHi) || !Joined(a.stepLo, a.stepHi) || !Joined(a.visitLo, a.visitHi) ||
		!a.phaseToken || !a.epoch || !a.worldRevision || !std::isfinite(a.dt) || !(a.dt > 0.f) || a.dt > .1f ||
		!a.slotCount || a.slotCount > CommitInputs::Phase::MaxFlights || a.actorCount > CommitInputs::Phase::MaxActors ||
		a.advanceCount > a.slotCount || a.slotCount != p.slots.size() || a.advanceCount != p.flights.size() ||
		a.actorCount != p.actors.size() || d.rowBase || d.rowCount != a.slotCount || d.stepLo != a.stepLo ||
		d.stepHi != a.stepHi || d.phaseToken != a.phaseToken || d.worldRevision != a.worldRevision ||
		d.visitLo != a.visitLo || d.visitHi != a.visitHi || d.epoch != a.epoch || d.reserved0 || d.reserved1 ||
		d.catalogIndex >= v.catalog.elementCount || !v.bodies.elementCount || !v.terrain.elementCount ||
		v.shafts.elementCount != ViewsCapacity(a.advanceCount) || v.segments.elementCount != ViewsCapacity(a.advanceCount) ||
		v.geometry.elementCount != ViewsCapacity(a.actorCount) || !v.residents.elementCount) return false;
	if (a.flags & Abi::BatchAllowPlainSplash) {
		if (!a.advanceCount || a.splashScratchCapacity != a.actorCount || p.splashSpecs.size() != a.advanceCount ||
			p.splashActors.size() != a.actorCount || UINT64(a.splashEffectCapacity) > UINT64(a.actorCount) * a.advanceCount) return false;
	} else if (a.splashScratchCapacity || a.splashEffectCapacity || !p.splashSpecs.empty() || !p.splashActors.empty()) return false;
	if (a.flags & Abi::BatchAllowEliteLaunch) {
		if (!(a.flags & Abi::BatchAllowPlainSplash) || !a.advanceCount || p.launchActors.size() != a.actorCount ||
			p.launchFlights.size() != a.advanceCount) return false;
	} else if (!p.launchActors.empty() || !p.launchFlights.empty()) return false;
	UINT rows = 0;
	for (UINT i = 0; i < a.advanceCount; ++i) {
		const auto& f = p.flights[i];
		if (f.flightOrdinal != i || f.candidateOffset != rows ||
			f.candidateCount > CommitInputs::Geometry::MaxJobs - rows) return false;
		rows += f.candidateCount;
	}
	const bool device = (a.flags & Abi::BatchDeviceCandidates) != 0u;
	return v.samples.elementCount == ViewsCapacity(device ? a.advanceCount * CandidateAbi::EntriesPerFlight : rows) &&
		v.candidates.elementCount == (device ? ViewsCapacity(a.advanceCount) : 1u) &&
		v.candidateDiagnostics.elementCount == v.candidates.elementCount;
}

// One host-write upload per retired physical slot and one default input buffer.
// The SRVs share the input buffer, with each slice aligned to its own stride.
// Absent optional rows are real zeroed descriptors, never a prior batch's data.
struct InputLayout {
	struct Slice { const void* data; UINT stride, count; UINT64 offset; };
	std::array<Slice, 8> slices{};
	UINT next{};
	UINT64 bytes{};
	template<class T> void Add(const T* data, UINT count) {
		static_assert(std::is_trivially_copyable_v<T>);
		const UINT stride = sizeof(T);
		bytes = (bytes + stride - 1u) / stride * stride;
		slices[next++] = {data, stride, ViewsCapacity(count), bytes};
		bytes += UINT64(ViewsCapacity(count)) * stride;
	}
	template<class T> void Add(const std::vector<T>& rows) {
		Add(rows.empty() ? nullptr : rows.data(), static_cast<UINT>(rows.size()));
	}
	D3D::BufferView View(ID3D12Resource* buffer, UINT lane) const {
		const auto& s = slices[lane];
		return {buffer, s.offset / s.stride, s.count};
	}
	void Write(unsigned char* mapped) const {
		for (const auto& s : slices) {
			const auto written = static_cast<std::size_t>(UINT64(s.stride) * s.count);
			if (s.data) std::memcpy(mapped + s.offset, s.data, written);
			else std::memset(mapped + s.offset, 0, written);
		}
	}
};

inline D3D12_RESOURCE_BARRIER Transition(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) noexcept {
	D3D12_RESOURCE_BARRIER b{};
	b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	b.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
	return b;
}

// Drop a scratch resource only after completion of THIS physical slot (or idle
// at teardown). The registry does not own a ref; do not idle the entire queue.
template<class T> inline void ReleaseRetired(T*& resource) {
	if (!resource) return;
	UnregisterGpuResource(resource);
	resource->Release();
	resource = nullptr;
}
} // namespace Detail

class Slot {
public:
	Slot() = default;
	Slot(const Slot&) = delete;
	Slot& operator=(const Slot&) = delete;

	// Optional persistent 4096x64 flight mailbox enters and leaves in
	// NON_PIXEL_SHADER_RESOURCE. This recorder publishes only completed scratch
	// output, on the same DIRECT list as the producer and later consumer.
	bool Record(ID3D12Device* device, ID3D12GraphicsCommandList* cmd, const CommitInputs::Inputs& packed,
		const ReadViews& source, UINT64 recording, D3D::BufferView flightKickMailbox = {},
		const std::vector<NativeUnboundWitness>& unboundNative = {}) {
		if (!device || device != GetDirect3DDevice() || !IsD3D12ActiveMainRecordingList(cmd) || recording_ ||
			!recording || recording != GetD3D12CommandRecordingSerial() ||
			!Detail::ValidInputs(packed, source)) return false;
		using CommitContract = D3D::Detail::OrderedCommitContract;
		const bool externalMailbox = flightKickMailbox.resource != nullptr;
		if (externalMailbox) {
			const auto desc = flightKickMailbox.resource->GetDesc();
			if (flightKickMailbox.firstElement || flightKickMailbox.elementCount != CommitContract::FlightKickSlots ||
				desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) ||
				desc.Width < UINT64(CommitContract::FlightKickSlots) * CommitContract::FlightKickMailboxStride ||
				flightKickMailbox.resource == source.residents.resource || flightKickMailbox.resource == source.geometry.resource ||
				flightKickMailbox.resource == source.shafts.resource || flightKickMailbox.resource == source.samples.resource ||
				flightKickMailbox.resource == source.segments.resource || flightKickMailbox.resource == source.catalog.resource ||
				flightKickMailbox.resource == source.bodies.resource || flightKickMailbox.resource == source.terrain.resource ||
				flightKickMailbox.resource == source.candidates.resource || flightKickMailbox.resource == source.candidateDiagnostics.resource) return false;
		} else if (flightKickMailbox.firstElement || flightKickMailbox.elementCount) return false;
		const int physicalSlot = GetD3D12RecordingCommandSlot();
		if (physicalSlot < 0) return false;
		const auto& p = packed.plan;
		const auto padded = Detail::ViewsCapacity;
		Detail::InputLayout layout{};
		layout.Add(packed.actors);
		layout.Add(packed.flights);
		layout.Add(packed.slots);
		layout.Add(&p, 1u);
		layout.Add(packed.splashSpecs);
		layout.Add(packed.splashActors);
		layout.Add(packed.launchActors);
		layout.Add(packed.launchFlights);
		const auto launchCapacity = padded(static_cast<UINT>(packed.launchActors.size()));
		const auto kickCapacity = (externalMailbox && (p.flags & Abi::BatchAllowEliteLaunch)) ? padded(p.actorCount) : 1u;
		if (!Ensure(device, layout.bytes, p, kickCapacity, !externalMailbox)) return false;
		if (!externalMailbox) flightKickMailbox = {kickMailboxDummy_, 0u, 1u};

		const auto view = [&](UINT i) { return layout.View(input_, i); };
		D3D::OrderedCommitPipeline::Table table{};
		auto& pipeline = CommitPipeline();
		if (!pipeline.WriteTable(heap_, 0u, {{
			view(0), view(1), source.shafts, source.samples, view(2), view(3), source.catalog, source.bodies, source.terrain,
			view(4), view(5), source.segments, source.geometry, source.residents, view(6), view(7), source.candidates, source.candidateDiagnostics,
			{actorScratch_, 0u, padded(p.actorCount)}, {slotScratch_, 0u, p.slotCount}, {receipt_, 0u, 1u},
			{splashScratch_, 0u, padded(p.splashScratchCapacity)}, {splashEffects_, 0u, padded(p.splashEffectCapacity)},
			{launchScratch_, 0u, launchCapacity}, {kickScratch_, 0u, kickCapacity}, flightKickMailbox,
		}}, table) || !pipeline.CanRecord(cmd, packed.dispatch, table)) return false;

		// Pin descriptor referents through retirement. The producer also must not
		// overwrite these resources in another recording before this fence.
		pins_ = {source.shafts.resource, source.samples.resource, source.segments.resource, source.catalog.resource,
			source.bodies.resource, source.terrain.resource, source.geometry.resource, source.residents.resource, source.candidates.resource,
			source.candidateDiagnostics.resource, externalMailbox ? flightKickMailbox.resource : nullptr};
		plan_ = p;
		nativeUnbound_ = unboundNative;
		// Preserve only this slot's immutable flight identities for attribution.
		// Do not map GPU scratch or read the write-combined upload heap on failure.
		for (UINT i = 0u; i < p.slotCount; ++i) {
			const auto& key = packed.slots[i].key;
			flightIdentity_[i] = {key.entity, key.generation, key.creationLo, key.creationHi, packed.slots[i].sourceOwner};
		}
		recording_ = recording;
		physicalSlot_ = physicalSlot;
		layout.Write(mapped_);
		cmd->CopyBufferRegion(input_, 0u, upload_, 0u, layout.bytes);
		// Copy promotes the default buffer from COMMON; resources below decay to
		// COMMON after ExecuteCommandLists. Never record this physical slot twice
		// in one submission. Output UAVs are independent and never feed CPU ECS.
		const auto uav = [](ID3D12Resource* r) {
			return Detail::Transition(r, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		};
		const D3D12_RESOURCE_BARRIER ready[]{
			Detail::Transition(input_, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			uav(actorScratch_), uav(slotScratch_), uav(receipt_), uav(splashScratch_), uav(splashEffects_), uav(launchScratch_), uav(kickScratch_),
			Detail::Transition(flightKickMailbox.resource,
				externalMailbox ? D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_COMMON,
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
		};
		cmd->ResourceBarrier(_countof(ready), ready);
		const bool dispatched = pipeline.Record(cmd, packed.dispatch, table);
		if (externalMailbox) {
			const auto published = Detail::Transition(flightKickMailbox.resource, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
			cmd->ResourceBarrier(1u, &published);
		}
		if (!dispatched) return false; // still retire pins if owner lifetime violated
		const auto readable = Detail::Transition(receipt_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
		cmd->ResourceBarrier(1u, &readable);
		cmd->CopyBufferRegion(readback_, 0u, receipt_, 0u, sizeof(Abi::BatchReceipt));
		readbackRecorded_ = true;
		return true;
	}

	// The caller MUST obtain completedFence for this recording and physical slot
	// from GetD3D12CompletedMainSubmissionFenceForSlot, not from a predicted or
	// merely submitted fence. Microsoft: ID3D12Resource::Map is NOT a wait.
	// https://learn.microsoft.com/windows/win32/direct3d12/readback-data-using-heaps
	void Collect(UINT64 visit, UINT64 step, UINT64 recording, UINT64 completedFence) {
		if (!Detail::IsExactRetirement(recording_, recording, completedFence) ||
			GetD3D12CompletedMainSubmissionFenceForSlot(physicalSlot_, recording) != completedFence) return;
		const auto v = static_cast<unsigned long long>(visit);
		const auto s = static_cast<unsigned long long>(step);
		const auto r = static_cast<unsigned long long>(recording);
		const auto f = static_cast<unsigned long long>(completedFence);
		if (readbackRecorded_ && visit == Detail::Joined(plan_.visitLo, plan_.visitHi) && step == Detail::Joined(plan_.stepLo, plan_.stepHi)) {
			void* mapped = nullptr;
			const D3D12_RANGE read{0, sizeof(Abi::BatchReceipt)}, noWrite{};
			if (SUCCEEDED(readback_->Map(0u, &read, &mapped)) && mapped) {
				Abi::BatchReceipt receipt{};
				std::memcpy(&receipt, mapped, sizeof(receipt));
				readback_->Unmap(0u, &noWrite);
				const bool exact = Detail::ExactScope(plan_, receipt);
				const bool prepared = Abi::MatchesPrepared(plan_, receipt);
				std::printf("[LegionProjectileOrderedCommit] visit=%llu step=%llu recording=%llu fence=%llu sameToken=%u prepared=%u status=%u reason=%u firstFailedDense=%u slotsResolved=%u/%u advanceResolved=%u/%u actors=%u/%u splashEffects=%u scratchOnly=1 launchEffects=%u launchDirect=%u launchSplash=%u launchRagdoll=%u launchOrderHash=%08x launchDamageHash=%08x\n",
					v, s, r, f, exact ? 1u : 0u, prepared ? 1u : 0u, receipt.status, receipt.reason, receipt.firstFailedDense,
					receipt.slotsResolved, plan_.slotCount, receipt.advanceResolved, plan_.advanceCount, receipt.actorCount, plan_.actorCount, receipt.splashEffectCount,
					receipt.launchAppliedCount, receipt.launchDirectCount, receipt.launchSplashCount, receipt.launchRagdollCount,
					receipt.launchOrderHash, receipt.launchDamageHash);
				Abi::RejectionDetail detail{};
				if (exact && Abi::DecodeRejectionDetail(receipt, plan_.slotCount, detail)) {
					const auto& flight = flightIdentity_[receipt.firstFailedDense];
					if (detail.stage == Abi::RejectStage::DeviceCandidates) {
						std::printf("[LegionProjectileDeviceCandidatesReject] visit=%llu step=%llu recording=%llu fence=%llu dense=%u projectile=%u flight=%u owner=%u statusBits=%u cause=%u witnessActor=%u\n",
							v, s, r, f, receipt.firstFailedDense, flight.entity, detail.ordinal, flight.owner,
							detail.laneStates, detail.innerCode, detail.hasCandidateWitness ? receipt.rejectedActor : 0u);
						const auto& d = receipt.candidateDiagnostic;
						if (Detail::CandidateWitnessCurrent(plan_, d, detail, flight.entity, flight.generation)) {
							const auto emit = [&](const char* kind, const CandidateAbi::ActorWitness& a) {
								std::printf("[LegionProjectileCandidateWitness] visit=%llu step=%llu recording=%llu fence=%llu projectile=%u generation=%u creation=%llu flight=%u kind=%s actor=%u actorGeneration=%u ordinal=%u geometryReason=%u geometryFlags=%u scopeFlags=%u seedFlags=%u statusBits=%u\n",
									v, s, r, f, flight.entity, flight.generation, static_cast<unsigned long long>(Detail::Joined(flight.creationLo, flight.creationHi)),
									d.flightOrdinal, kind, a.entity, a.generation, a.ordinal, a.geometryReason, a.geometryFlags, a.scopeFlags, a.seedFlags, a.rejectStatus);
							};
							if (d.witnessMask & CandidateAbi::DiagnosticMissing) emit("missing", d.missing);
							if (d.witnessMask & CandidateAbi::DiagnosticMissing) {
								const auto host = std::find_if(nativeUnbound_.begin(), nativeUnbound_.end(), [&](const auto& a) {
									return a.entity == d.missing.entity && a.generation == d.missing.generation;
								});
								if (host != nativeUnbound_.end()) std::printf("[LegionProjectileCandidateNativeCause] visit=%llu step=%llu recording=%llu fence=%llu flight=%u actor=%u actorGeneration=%u cause=%u\n",
									v, s, r, f, d.flightOrdinal, host->entity, host->generation, host->cause);
							}
							if (d.witnessMask & CandidateAbi::DiagnosticCrossing) {
								emit("crossing", d.crossing);
								const auto& n = d.nativeCells; const auto& g = d.deviceCells; const auto& q = d.queryCells;
								const auto& nr = d.nativeRootBits; const auto& gr = d.deviceRootBits;
								std::printf("[LegionProjectileCandidateCrossGrid] visit=%llu step=%llu recording=%llu fence=%llu flight=%u actor=%u native=%d,%d,%d,%d device=%d,%d,%d,%d query=%d,%d,%d,%d nativeRoot=%08x,%08x,%08x deviceRoot=%08x,%08x,%08x motionIndex=%u residentIndex=%u\n",
									v, s, r, f, d.flightOrdinal, d.crossing.entity, n[0], n[1], n[2], n[3], g[0], g[1], g[2], g[3],
									q[0], q[1], q[2], q[3], nr[0], nr[1], nr[2], gr[0], gr[1], gr[2], d.nativeMotionIndex, d.residentIndex);
							}
						} else if (d.witnessMask) {
							std::printf("[LegionProjectileCandidateWitnessError] visit=%llu step=%llu recording=%llu fence=%llu reason=scope\n", v, s, r, f);
						}
					} else {
					std::printf("[LegionProjectileOrderedRejectDetail] visit=%llu step=%llu recording=%llu fence=%llu reason=%u dense=%u projectile=%u projectileGen=%u creation=%llu actor=%u stage=%s ordinal=%u bodyGeometry=%u bodyAccess=%u guardGeometry=%u guardAccess=%u inner=%u\n",
						v, s, r, f, receipt.reason, receipt.firstFailedDense, flight.entity, flight.generation,
						static_cast<unsigned long long>(Detail::Joined(flight.creationLo, flight.creationHi)),
						receipt.rejectedActor, Abi::RejectStageName(detail.stage), detail.ordinal,
						detail.laneStates & 3u, (detail.laneStates >> 2u) & 3u, (detail.laneStates >> 4u) & 3u,
						(detail.laneStates >> 6u) & 3u, detail.innerCode);
					}
				}
			} else std::printf("[LegionProjectileOrderedCommitError] visit=%llu step=%llu recording=%llu fence=%llu reason=receipt_map\n", v, s, r, f);
		} else std::printf("[LegionProjectileOrderedCommitError] visit=%llu step=%llu recording=%llu fence=%llu reason=%s\n",
			v, s, r, f, readbackRecorded_ ? "retired_scope_mismatch" : "no_receipt_copy");
		pins_ = {};
		nativeUnbound_.clear();
		recording_ = 0u;
		physicalSlot_ = -1;
		plan_ = {};
		readbackRecorded_ = false;
	}

	UINT64 Recording() const noexcept { return recording_; }

	// Renderer teardown only, after this queue has drained. Ordinary slot
	// recycling is Collect; the implementation never issues a queue wait.
	void Release() {
		pins_ = {};
		if (mapped_) upload_->Unmap(0u, nullptr);
		mapped_ = nullptr;
		Detail::ReleaseRetired(upload_);
		Detail::ReleaseRetired(input_);
		Detail::ReleaseRetired(actorScratch_);
		Detail::ReleaseRetired(slotScratch_);
		Detail::ReleaseRetired(receipt_);
		Detail::ReleaseRetired(splashScratch_);
		Detail::ReleaseRetired(splashEffects_);
		Detail::ReleaseRetired(launchScratch_);
		Detail::ReleaseRetired(kickScratch_);
		Detail::ReleaseRetired(kickMailboxDummy_);
		Detail::ReleaseRetired(readback_);
		Detail::ReleaseRetired(heap_);
		recording_ = 0u;
		physicalSlot_ = -1;
		plan_ = {};
		readbackRecorded_ = false;
	}

private:
	bool Ensure(ID3D12Device* device, UINT64 inputBytes, const Abi::BatchPlan& p, UINT kickCapacity, bool needDummyMailbox) {
		constexpr auto owner = GpuResourceOwnerKind::FeatureOwned;
		const auto grow = [](UINT64 bytes) { return (bytes + 65535u) / 65536u * 65536u; };
		const auto ensureDefault = [grow](ID3D12Resource*& resource, UINT64 bytes, bool uav, const char* tag, const wchar_t* name) {
			if (resource && resource->GetDesc().Width < bytes) Detail::ReleaseRetired(resource);
			if (!resource) resource = D3D12CreateDefaultBuffer(grow(bytes),
				uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE,
				D3D12_RESOURCE_STATE_COMMON, GpuResourceOwnerKind::FeatureOwned, tag, name);
			return resource != nullptr;
		};
		if (upload_ && upload_->GetDesc().Width < inputBytes) {
			if (mapped_) upload_->Unmap(0u, nullptr);
			mapped_ = nullptr;
			Detail::ReleaseRetired(upload_);
		}
		if (!upload_) {
			D3D12_RESOURCE_DESC desc{};
			desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
			desc.Width = grow(inputBytes);
			desc.Height = 1u; desc.DepthOrArraySize = 1u; desc.MipLevels = 1u; desc.SampleDesc.Count = 1u;
			desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
			const auto props = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
			if (FAILED(device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc,
				D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload_)))) return false;
			RegisterGpuResource(upload_, GpuResourceCategory::UploadBuffer, owner, desc.Width,
				"LegionProjectileOrderedCommit.Upload", L"Ordered Projectile Commit Upload");
		}
		if (!mapped_) {
			const D3D12_RANGE noRead{};
			void* raw = nullptr;
			if (FAILED(upload_->Map(0u, &noRead, &raw)) || !raw) return false;
			mapped_ = static_cast<unsigned char*>(raw);
		}
		if (!heap_) {
			D3D12_DESCRIPTOR_HEAP_DESC d{};
			d.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
			d.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
			d.NumDescriptors = D3D::OrderedCommitPipeline::DescriptorCount;
			if (FAILED(device->CreateDescriptorHeap(&d, IID_PPV_ARGS(&heap_)))) return false;
			RegisterDescriptorHeap(heap_, {d.Type, d.NumDescriptors, d.Flags, owner,
				"LegionProjectileOrderedCommit.Views", L"Ordered Projectile Commit Views"});
		}
		if (!readback_) readback_ = D3D12CreateReadbackBuffer(sizeof(Abi::BatchReceipt), owner,
			"LegionProjectileOrderedCommit.Readback", L"Ordered Projectile Commit Receipt Readback");
		const auto bytes = [](UINT count, UINT stride) { return UINT64(Detail::ViewsCapacity(count)) * stride; };
		return readback_ && ensureDefault(input_, inputBytes, false, "LegionProjectileOrderedCommit.Input", L"Ordered Projectile Commit Inputs") &&
			ensureDefault(actorScratch_, bytes(p.actorCount, sizeof(Abi::Actor)), true, "LegionProjectileOrderedCommit.ActorScratch", L"Ordered Projectile Actors Scratch") &&
			ensureDefault(slotScratch_, bytes(p.slotCount, sizeof(Abi::SlotResult)), true, "LegionProjectileOrderedCommit.SlotScratch", L"Ordered Projectile Slots Scratch") &&
			ensureDefault(receipt_, sizeof(Abi::BatchReceipt), true, "LegionProjectileOrderedCommit.Receipt", L"Ordered Projectile Commit Receipt GPU") &&
			ensureDefault(splashScratch_, bytes(p.splashScratchCapacity, sizeof(Abi::SplashScratch)), true, "LegionProjectileOrderedCommit.SplashScratch", L"Ordered Projectile Splash Scratch") &&
			ensureDefault(splashEffects_, bytes(p.splashEffectCapacity, sizeof(Abi::SplashEffect)), true, "LegionProjectileOrderedCommit.SplashEffects", L"Ordered Projectile Splash Effects Scratch") &&
			ensureDefault(launchScratch_, bytes((p.flags & Abi::BatchAllowEliteLaunch) ? p.actorCount : 0u, sizeof(LaunchAbi::Actor)), true,
				"LegionProjectileOrderedCommit.LaunchScratch", L"Ordered Projectile Launch Actor Scratch") &&
			ensureDefault(kickScratch_, bytes(kickCapacity, D3D::Detail::OrderedCommitContract::FlightKickScratchStride), true,
				"LegionProjectileOrderedCommit.KickScratch", L"Ordered Projectile Raw Kick Scratch") &&
			(!needDummyMailbox || ensureDefault(kickMailboxDummy_, D3D::Detail::OrderedCommitContract::FlightKickMailboxStride, true,
				"LegionProjectileOrderedCommit.KickDummy", L"Disabled Ordered Kick Mailbox"));
	}

	ID3D12Resource* upload_{}, *input_{}, *actorScratch_{}, *slotScratch_{}, *receipt_{}, *splashScratch_{}, *splashEffects_{}, *launchScratch_{}, *readback_{};
	ID3D12Resource* kickScratch_{}, *kickMailboxDummy_{};
	ID3D12DescriptorHeap* heap_{};
	std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, 11> pins_{};
	std::vector<NativeUnboundWitness> nativeUnbound_;
	struct FlightIdentity { std::uint32_t entity, generation, creationLo, creationHi, owner; };
	std::array<FlightIdentity, CommitInputs::Phase::MaxFlights> flightIdentity_{};
	unsigned char* mapped_{};
	Abi::BatchPlan plan_{};
	UINT64 recording_{};
	int physicalSlot_ = -1;
	bool readbackRecorded_{};
};
} // namespace LegionResidentProjectileOrderedCommitFrame
