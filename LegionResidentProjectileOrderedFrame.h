#pragma once

#include "D3D12ComputeBufferUtils.h"
#include "DescriptorAllocator.h"
#include "Direct3D12.h"
#include "LegionResidentProjectileDispatch.h"
#include "LegionResidentProjectileGeometryAbi.h"
#include "LegionResidentProjectilePhaseCapture.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <future>
#include <type_traits>
#include <vector>

namespace LegionResidentProjectileOrderedFrame {
namespace D3D = LegionResidentProjectileDispatch;
namespace World = LegionResidentProjectileWorldAbi;
namespace Sample = LegionResidentProjectileOrderedSampleAbi;
namespace Phase = LegionResidentProjectilePhaseCapture;
namespace Geometry = LegionResidentProjectileGeometryAbi;
namespace Candidate = LegionResidentProjectileCandidatesAbi;

inline auto& GeometryPipeline() { static D3D::OrderedGeometryPipeline p; return p; }
inline auto& SamplesPipeline() { static D3D::OrderedSamplesPipeline p; return p; }
inline auto& ReceiptPipeline() { static D3D::OrderedReceiptPipeline p; return p; }
inline auto& CandidatePipeline() { static D3D::ProjectileCandidatesPipeline p; return p; }
inline auto& DeviceSamplesPipeline() { static D3D::DeviceSamplesPipeline p; return p; }
// Separate PSO instance from the legacy shaft audit; its setup there is
// synchronous, so sharing it with this background compilation would race.
inline auto& FreshShaftPipeline() { static D3D::ShaftPipeline p; return p; }

enum class Preparation { Cold, Pending, Ready, Failed };
template<class Pipeline>
bool PreparePass(const char* pass, Pipeline& pipeline, ID3D12Device* device) {
	const auto begin = std::chrono::steady_clock::now();
	std::printf("[LegionProjectileOrderedPrepare] pass=%s state=building\n", pass);
	std::fflush(stdout);
	const bool ready = pipeline.Ensure(device);
	const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
	std::printf("[LegionProjectileOrderedPrepare] pass=%s state=%s ms=%.3f\n", pass, ready ? "ready" : "failed", ms);
	std::fflush(stdout);
	return ready;
}
class PreparationTask {
public:
	template<class Prepare>
	Preparation Poll(ID3D12Device* device, Prepare prepare) {
		if (state_ == Preparation::Cold) {
			if (!device) return state_;
			try {
				Microsoft::WRL::ComPtr<ID3D12Device> owner(device);
				pending_ = std::async(std::launch::async, [owner, prepare]() { return prepare(owner.Get()); });
				state_ = Preparation::Pending;
			} catch (...) { state_ = Preparation::Failed; }
		}
		if (state_ == Preparation::Pending &&
			pending_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
			try { state_ = pending_.get() ? Preparation::Ready : Preparation::Failed; }
			catch (...) { state_ = Preparation::Failed; }
		}
		return state_;
	}
	void JoinAfterIdle() {
		if (pending_.valid()) pending_.wait(); // teardown only; frame recording never waits
		pending_ = {};
		state_ = Preparation::Cold;
	}
private:
	std::future<bool> pending_;
	Preparation state_{};
};
class PipelinePreparation {
public:
	Preparation Poll(ID3D12Device* device) {
		return geometry_.Poll(device, [](ID3D12Device* creating) {
			return PreparePass("actor_geometry", GeometryPipeline(), creating) &&
				PreparePass("samples", SamplesPipeline(), creating) && PreparePass("receipt", ReceiptPipeline(), creating) &&
				PreparePass("fresh_shaft", FreshShaftPipeline(), creating);
		});
	}
	template<class Prepare>
	Preparation PollCommit(ID3D12Device* device, Prepare prepare) { return commit_.Poll(device, prepare); }
	Preparation PollDevice(ID3D12Device* device) {
		return device_.Poll(device, [](ID3D12Device* creating) {
			return PreparePass("device_candidates", CandidatePipeline(), creating) &&
				PreparePass("device_samples", DeviceSamplesPipeline(), creating);
		});
	}
	void Release() {
		geometry_.JoinAfterIdle();
		commit_.JoinAfterIdle();
		device_.JoinAfterIdle();
		DeviceSamplesPipeline().ReleaseAfterIdle();
		CandidatePipeline().ReleaseAfterIdle();
		FreshShaftPipeline().ReleaseAfterIdle();
		ReceiptPipeline().ReleaseAfterIdle();
		SamplesPipeline().ReleaseAfterIdle();
		GeometryPipeline().ReleaseAfterIdle();
	}
private:
	PreparationTask geometry_, commit_, device_;
};
inline PipelinePreparation& Pipelines() { static PipelinePreparation preparation; return preparation; }

inline D3D12_RESOURCE_BARRIER Transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
	D3D12_RESOURCE_BARRIER b{};
	b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	b.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
	return b;
}

// Bound host upload. Slices are aligned to the structured element stride so
// that descriptors can point into one batch buffer using FirstElement.
struct InputLayout {
	struct Slice { const void* data; UINT stride, count; UINT64 offset; };
	std::array<Slice, 13> slices{};
	UINT size{};
	UINT64 bytes{};
	template<class T> void Add(const T* data, UINT count) {
		static_assert(std::is_trivially_copyable_v<T>);
		constexpr UINT stride = sizeof(T);
		bytes = ((bytes + stride - 1u) / stride) * stride;
		slices[size++] = {data, stride, (std::max)(1u, count), bytes};
		bytes += UINT64(stride) * (std::max)(1u, count);
	}
	template<class T> void Add(const std::vector<T>& rows) {
		Add(rows.empty() ? nullptr : rows.data(), static_cast<UINT>(rows.size()));
	}
	D3D::BufferView View(ID3D12Resource* buffer, UINT i) const {
		const auto& s = slices[i];
		return {buffer, s.offset / s.stride, s.count};
	}
	void Write(unsigned char* mapped) const {
		UINT64 previousEnd = 0;
		for (UINT i = 0; i < size; ++i) {
			const auto& s = slices[i];
			const UINT64 extent = UINT64(s.stride) * s.count;
			if (s.offset > previousEnd)
				std::memset(mapped + previousEnd, 0, static_cast<size_t>(s.offset - previousEnd));
			if (s.data) std::memcpy(mapped + s.offset, s.data, static_cast<size_t>(extent));
			else std::memset(mapped + s.offset, 0, static_cast<size_t>(extent));
			previousEnd = s.offset + extent;
		}
	}
};

// Owned by the DIRECT physical frame slot. Reuse is permitted only after the
// existing exact recording fence is retired; no waiting or submissions here.
class Slot {
public:
	struct ReadViews {
		D3D::BufferView segments, flights, jobs, geometry, catalog, bodies, terrain, plates, samples, shafts, candidateHeaders,
			candidateDiagnostics;
	};

	template<class Inputs>
	bool Record(ID3D12Device* device, ID3D12GraphicsCommandList* cmd, const Phase::Batch& phase,
		const Inputs& packed, D3D::BufferView motion, D3D::BufferView residents, D3D::BufferView audit, UINT epoch, UINT64 recording,
		bool deviceMode = false) {
		if (!device || !cmd || recording_ || !recording || !epoch || !phase.visit || !phase.step ||
			!phase.catalog.revision || phase.catalog.complete != 1u || phase.catalog.backend != World::KinematicFallback ||
			phase.bodies.size() != phase.catalog.bodyCount || phase.bodies.size() > World::MaxDenseBodies ||
			packed.visit != phase.visit || packed.step != phase.step || packed.worldRevision != phase.catalog.revision ||
			packed.jobs.size() > 65536u || (!packed.jobs.empty() && packed.segments.empty()) ||
			packed.segments.size() > Phase::MaxFlights || packed.segments.size() != packed.flights.size() ||
			packed.geometrySeeds.size() != phase.actors.size() || packed.geometrySeeds.empty() ||
			packed.geometrySeeds.size() > Phase::MaxActors || packed.guards.size() > packed.jobs.size()) return false;
		const auto count = deviceMode ? 0u : static_cast<UINT>(packed.jobs.size());
		const auto actorCount = static_cast<UINT>(packed.geometrySeeds.size());
		const auto flightCount = static_cast<UINT>(packed.segments.size());
		const auto deviceRows = deviceMode ? flightCount * Candidate::EntriesPerFlight : 0u;
		if (deviceRows && (packed.deviceActors.size() != actorCount || packed.deviceScopes.size() != actorCount ||
			packed.devicePlates.size() != actorCount || packed.deviceFlights.size() != flightCount)) return false;
		const World::Dispatch dispatch{0u, count, static_cast<UINT>(phase.step), static_cast<UINT>(phase.step >> 32),
			Phase::PhaseToken, phase.catalog.revision, static_cast<UINT>(phase.visit), static_cast<UINT>(phase.visit >> 32),
			epoch, 0u, 0u, 0u};
		auto catalog = phase.catalog;
		catalog.stepLo = dispatch.stepLo;
		catalog.stepHi = dispatch.stepHi;
		catalog.phaseToken = dispatch.phaseToken;
		catalog.visitLo = dispatch.visitLo;
		catalog.visitHi = dispatch.visitHi;
		catalog.epoch = epoch;
		InputLayout layout{};
		layout.Add(packed.segments);
		layout.Add(packed.flights);
		layout.Add(count ? packed.jobs.data() : nullptr, count);
		layout.Add(packed.geometrySeeds);
		layout.Add(&catalog, 1u);
		layout.Add(phase.bodies);
		layout.Add(&phase.terrain, 1u);
		layout.Add(count ? packed.guards.data() : nullptr, count ? static_cast<UINT>(packed.guards.size()) : 0u);
		if (deviceRows) {
			deviceScopes_ = packed.deviceScopes;
			for (auto& scope : deviceScopes_) scope.epoch = epoch;
			layout.Add(deviceScopes_);
			layout.Add(packed.deviceActors);
			layout.Add(packed.devicePlates);
			layout.Add(packed.deviceFlights);
			layout.Add(packed.devicePriorHits);
		}

		auto& samplesPipe = SamplesPipeline();
		auto& receiptPipe = ReceiptPipeline();
		auto& shaftPipe = FreshShaftPipeline();
		const bool firstResources = !samples_;
		const auto traceFirst = [&](const char* state) {
			if (!firstResources) return;
			std::printf("[LegionProjectileOrderedFirstRecord] visit=%llu step=%llu stage=%s jobs=%u inputBytes=%llu\n",
				static_cast<unsigned long long>(phase.visit), static_cast<unsigned long long>(phase.step), state, count,
				static_cast<unsigned long long>(layout.bytes));
			std::fflush(stdout);
		};
		traceFirst("allocate_begin");
		if (!Ensure(device, layout.bytes, UINT64((std::max)(1u, count)) * sizeof(Sample::Sample), deviceRows, deviceMode)) return false;
		traceFirst("allocate_done");
		const auto view = [&](UINT i) { return layout.View(input_, i); };
		const D3D::BufferView sampleRows{samples_, 0, (std::max)(1u, count)};
		const D3D::BufferView shaftRows{shafts_, 0, (std::max)(1u, flightCount)};
		const D3D::BufferView geometryRows{geometry_, 0, actorCount};
		const D3D::BufferView headers{candidateHeaders_, 0, deviceRows ? flightCount : 1u};
		const D3D::BufferView diagnostics{candidateDiagnostics_, 0, headers.elementCount};
		const D3D::BufferView entries{candidateEntries_, 0, deviceRows};
		const D3D::BufferView deviceSamples{deviceSamples_, 0, deviceRows};
		auto& geometryPipe = GeometryPipeline();
		auto geometryDispatch = dispatch;
		geometryDispatch.rowCount = actorCount;
		D3D::OrderedGeometryPipeline::Table geometryTable{};
		auto* geometryHeap = DescriptorAllocator::AllocateTransientShaderHeap(D3D::OrderedGeometryPipeline::DescriptorCount);
		if (!geometryHeap || !geometryPipe.WriteTable(geometryHeap, 0u,
			{{view(3), motion, residents, geometryRows, audit}}, geometryTable)) return false;
		D3D::OrderedSamplesPipeline::Table sampleTable{};
		D3D::OrderedReceiptPipeline::Table receiptTable{};
		D3D::ShaftPipeline::Table shaftTable{};
		D3D::ProjectileCandidatesPipeline::Table candidateTable{};
		D3D::DeviceSamplesPipeline::Table deviceTable{};
		auto deviceDispatch = dispatch;
		deviceDispatch.rowCount = flightCount;
		const Candidate::Dispatch candidateDispatch{0u, flightCount, actorCount, 0u,
			{dispatch.stepLo, dispatch.stepHi}, {dispatch.visitLo, dispatch.visitHi}, epoch, dispatch.worldRevision, dispatch.phaseToken, 0u};
		if (deviceRows) {
			auto* candidatesHeap = DescriptorAllocator::AllocateTransientShaderHeap(D3D::ProjectileCandidatesPipeline::DescriptorCount);
			auto* deviceHeap = DescriptorAllocator::AllocateTransientShaderHeap(D3D::DeviceSamplesPipeline::DescriptorCount);
			if (!candidatesHeap || !deviceHeap || !CandidatePipeline().WriteTable(candidatesHeap, 0u,
				{{view(0), geometryRows, view(8), view(3), headers, entries, diagnostics}}, candidateTable) ||
				!DeviceSamplesPipeline().WriteTable(deviceHeap, 0u,
				{{view(0), view(1), headers, geometryRows, entries, view(9), view(4), view(5), view(6),
					view(10), view(11), view(12), deviceSamples}}, deviceTable) ||
				!CandidatePipeline().CanRecord(cmd, candidateDispatch, candidateTable) ||
				!DeviceSamplesPipeline().CanRecord(cmd, deviceDispatch, deviceTable)) return false;
		}
		if (count) {
			auto* sampleHeap = DescriptorAllocator::AllocateTransientShaderHeap(D3D::OrderedSamplesPipeline::DescriptorCount);
			auto* receiptHeap = DescriptorAllocator::AllocateTransientShaderHeap(D3D::OrderedReceiptPipeline::DescriptorCount);
			if (!sampleHeap || !receiptHeap || !samplesPipe.WriteTable(sampleHeap, 0u,
				{{view(0), view(1), view(2), geometryRows, view(4), view(5), view(6), view(7), sampleRows}}, sampleTable) ||
				!receiptPipe.WriteTable(receiptHeap, 0u, {{sampleRows, {receipt_, 0, 1}}}, receiptTable)) return false;
		}
		if (flightCount) {
			auto* heap = DescriptorAllocator::AllocateTransientShaderHeap(D3D::ShaftPipeline::DescriptorCount);
			if (!heap || !shaftPipe.WriteTable(heap, 0u, {{view(0), view(4), view(5), view(6), shaftRows}}, shaftTable)) return false;
		}
		traceFirst("descriptors_ready");
		layout.Write(mapped_);
		cmd->CopyBufferRegion(input_, 0, upload_, 0, layout.bytes);
		const D3D12_RESOURCE_BARRIER ready[] = {
			Transition(input_, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			Transition(geometry_, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			Transition(shafts_, D3D12_RESOURCE_STATE_COMMON, flightCount ?
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			Transition(samples_, D3D12_RESOURCE_STATE_COMMON, count ?
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			Transition(candidateHeaders_, D3D12_RESOURCE_STATE_COMMON, deviceRows ?
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			Transition(candidateDiagnostics_, D3D12_RESOURCE_STATE_COMMON, deviceRows ?
				D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			Transition(receipt_, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)};
		cmd->ResourceBarrier(_countof(ready), ready);
		if (!geometryPipe.Record(cmd, geometryDispatch, geometryTable)) return false;
		const auto geometryReady = Transition(geometry_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		cmd->ResourceBarrier(1u, &geometryReady);
		if (deviceRows) {
			const D3D12_RESOURCE_BARRIER outputs[] = {
				Transition(candidateEntries_, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
				Transition(deviceSamples_, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)};
			cmd->ResourceBarrier(_countof(outputs), outputs);
			if (!CandidatePipeline().Record(cmd, candidateDispatch, candidateTable)) return false;
			const D3D12_RESOURCE_BARRIER complete[] = {
				Transition(candidateHeaders_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
				Transition(candidateDiagnostics_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
				Transition(candidateEntries_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE)};
			cmd->ResourceBarrier(_countof(complete), complete);
			if (!DeviceSamplesPipeline().Record(cmd, deviceDispatch, deviceTable)) return false;
			const auto completeSamples = Transition(deviceSamples_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
			cmd->ResourceBarrier(1u, &completeSamples);
		}
		if (flightCount) {
			auto shaftDispatch = dispatch;
			shaftDispatch.rowCount = flightCount;
			if (!shaftPipe.Record(cmd, shaftDispatch, shaftTable)) return false;
			const auto readyShafts = Transition(shafts_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
			cmd->ResourceBarrier(1, &readyShafts);
			traceFirst("fresh_shaft_recorded");
		}
		if (count) {
			if (!samplesPipe.Record(cmd, dispatch, sampleTable)) return false;
			traceFirst("samples_recorded");
			const auto sampleReady = Transition(samples_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
			cmd->ResourceBarrier(1, &sampleReady);
			if (!receiptPipe.Record(cmd, dispatch, receiptTable)) return false;
			traceFirst("receipt_recorded");
			const auto readable = Transition(receipt_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
			cmd->ResourceBarrier(1, &readable);
			cmd->CopyBufferRegion(readback_, 0, receipt_, 0, sizeof(Sample::Receipt));
		}
		views_ = {view(0), view(1), view(2), geometryRows, view(4), view(5), view(6), view(7),
			deviceRows ? deviceSamples : sampleRows, shaftRows, headers, diagnostics};
		recording_ = recording;
		count_ = count; flights_ = flightCount; dense_ = static_cast<UINT>(phase.flights.size());
		unsupported_ = phase.unsupported; args_ = dispatch;
		traceFirst("published_for_same_recording");
		return true;
	}

	const ReadViews* ForSameRecording(UINT64 visit, UINT64 step, UINT64 recording, UINT epoch, UINT revision) const {
		const UINT64 packedVisit = (UINT64(args_.visitHi) << 32u) | args_.visitLo;
		const UINT64 packedStep = (UINT64(args_.stepHi) << 32u) | args_.stepLo;
		return recording_ && recording_ == recording && packedVisit == visit && packedStep == step &&
			args_.epoch == epoch && args_.worldRevision == revision ? &views_ : nullptr;
	}

	void Collect(UINT64 visit, UINT64 step, UINT64 recording, UINT64 fence) {
		if (!recording_ || recording != recording_) return;
		recording_ = 0;
		if (!count_) { views_ = {}; return; }
		const auto v = static_cast<unsigned long long>(visit), s = static_cast<unsigned long long>(step);
		void* raw = nullptr;
		const D3D12_RANGE read{0, sizeof(Sample::Receipt)}, noWrite{};
		if (SUCCEEDED(readback_->Map(0, &read, &raw)) && raw) {
			Sample::Receipt receipt{};
			std::memcpy(&receipt, raw, sizeof(receipt));
			readback_->Unmap(0, &noWrite);
			using Cause = Sample::BodyUnknownCause;
			const auto cause = [&](Cause id) { return receipt.bodyUnknownCauses[static_cast<std::size_t>(id)]; };
			UINT64 classified = 0;
			for (const auto count : receipt.bodyUnknownCauses) classified += count;
			const bool valid = receipt.seen == count_ && receipt.malformed == 0u && count_ == receipt.eligible + receipt.excluded &&
				receipt.eligible == receipt.bodyHit + receipt.bodyMiss + receipt.bodyUnknown &&
				receipt.eligible == receipt.guardHit + receipt.guardMiss + receipt.guardUnknown &&
				receipt.bodyClear <= receipt.bodyHit && receipt.guardClear <= receipt.guardHit &&
				classified == receipt.bodyUnknown && !cause(Cause::Unclassified) &&
				receipt.stepLo == args_.stepLo && receipt.stepHi == args_.stepHi && receipt.revision == args_.worldRevision &&
				receipt.epoch == args_.epoch;
			std::printf("[LegionProjectileOrderedSamples] visit=%llu step=%llu dense=%u sampledFlights=%u jobs=%u valid=%u malformed=%u eligible=%u excluded=%u bodyHit=%u bodyMiss=%u bodyUnknown=%u bodyClear=%u guardHit=%u guardMiss=%u guardUnknown=%u guardClear=%u unsupported=%u recording=%llu fence=%llu\n",
				v, s, dense_, flights_, count_, valid ? 1u : 0u, receipt.malformed, receipt.eligible, receipt.excluded,
				receipt.bodyHit, receipt.bodyMiss, receipt.bodyUnknown, receipt.bodyClear, receipt.guardHit, receipt.guardMiss,
				receipt.guardUnknown, receipt.guardClear, unsupported_, static_cast<unsigned long long>(recording),
				static_cast<unsigned long long>(fence));
			std::printf("[LegionProjectileOrderedPoseCauses] visit=%llu step=%llu valid=%u unknown=%u noHostBinding=%u motionIndexRange=%u residentIndexRange=%u motionIdentity=%u residentIdentity=%u stepMismatch=%u visitMismatch=%u epochMismatch=%u parityMissing=%u nonFiniteRoot=%u residentRootBits=%u nativeRootBits=%u shapeUnavailable=%u shapeNumeric=%u invalidFlight=%u unclassified=%u recording=%llu fence=%llu\n",
				v, s, valid ? 1u : 0u, receipt.bodyUnknown, cause(Cause::NoHostBinding), cause(Cause::MotionIndexRange),
				cause(Cause::ResidentIndexRange), cause(Cause::MotionIdentity), cause(Cause::ResidentIdentity),
				cause(Cause::StepMismatch), cause(Cause::VisitMismatch), cause(Cause::EpochMismatch), cause(Cause::ParityMissing),
				cause(Cause::NonFiniteRoot), cause(Cause::ResidentRootBits), cause(Cause::NativeRootBits),
				cause(Cause::ShapeUnavailable), cause(Cause::ShapeNumeric), cause(Cause::InvalidFlight), cause(Cause::Unclassified),
				static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
		} else {
			std::printf("[LegionProjectileOrderedSamplesError] visit=%llu step=%llu reason=receipt_map\n", v, s);
		}
		views_ = {}; count_ = 0;
	}

	void Release() {
		if (mapped_) upload_->Unmap(0, nullptr);
		ReleaseD3D12ObjectAfterGpuIdle(upload_, "LegionProjectileOrdered.Upload");
		ReleaseD3D12ObjectAfterGpuIdle(input_, "LegionProjectileOrdered.Input");
		ReleaseD3D12ObjectAfterGpuIdle(samples_, "LegionProjectileOrdered.Samples");
		ReleaseD3D12ObjectAfterGpuIdle(candidateHeaders_, "LegionProjectileOrdered.CandidateHeaders");
		ReleaseD3D12ObjectAfterGpuIdle(candidateDiagnostics_, "LegionProjectileOrdered.CandidateDiagnostics");
		ReleaseD3D12ObjectAfterGpuIdle(candidateEntries_, "LegionProjectileOrdered.CandidateEntries");
		ReleaseD3D12ObjectAfterGpuIdle(deviceSamples_, "LegionProjectileOrdered.DeviceSamples");
		ReleaseD3D12ObjectAfterGpuIdle(geometry_, "LegionProjectileOrdered.ActorGeometry");
		ReleaseD3D12ObjectAfterGpuIdle(shafts_, "LegionProjectileOrdered.FreshShafts");
		ReleaseD3D12ObjectAfterGpuIdle(receipt_, "LegionProjectileOrdered.Receipt");
		ReleaseD3D12ObjectAfterGpuIdle(readback_, "LegionProjectileOrdered.Readback");
		*this = {};
	}
private:
	bool Ensure(ID3D12Device* device, UINT64 inputBytes, UINT64 sampleBytes, UINT deviceRows, bool deviceMode) {
		constexpr auto owner = GpuResourceOwnerKind::FeatureOwned;
		const auto roundAllocation = [](UINT64 bytes) { return ((bytes + 65535u) / 65536u) * 65536u; };
		const auto make = [&](UINT64 bytes, const char* tag, const wchar_t* name, bool uav) {
			return D3D12CreateDefaultBuffer(roundAllocation(bytes), uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS
				: D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON, owner, tag, name);
		};
		if (upload_ && upload_->GetDesc().Width < inputBytes) {
			if (mapped_) upload_->Unmap(0, nullptr);
			mapped_ = nullptr;
			ReleaseD3D12ObjectAfterGpuIdle(upload_, "LegionProjectileOrdered.Upload"); upload_ = nullptr;
		}
		if (!upload_) {
			D3D12_RESOURCE_DESC desc{};
			desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; desc.Width = roundAllocation(inputBytes);
			desc.Height = 1; desc.DepthOrArraySize = 1; desc.MipLevels = 1; desc.SampleDesc.Count = 1;
			desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
			const auto heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
			if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
				D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload_)))) return false;
			RegisterGpuResource(upload_, GpuResourceCategory::UploadBuffer, owner, desc.Width,
				"LegionProjectileOrdered.Upload", L"Legion Projectile Ordered Input Upload");
		}
		if (!mapped_) {
			const D3D12_RANGE noRead{};
			void* raw = nullptr;
			if (FAILED(upload_->Map(0, &noRead, &raw)) || !raw) return false;
			mapped_ = static_cast<unsigned char*>(raw);
		}
		if (input_ && input_->GetDesc().Width < inputBytes) {
			ReleaseD3D12ObjectAfterGpuIdle(input_, "LegionProjectileOrdered.Input"); input_ = nullptr;
		}
		if (samples_ && samples_->GetDesc().Width < sampleBytes) {
			ReleaseD3D12ObjectAfterGpuIdle(samples_, "LegionProjectileOrdered.Samples"); samples_ = nullptr;
		}
		if (!input_) input_ = make(inputBytes, "LegionProjectileOrdered.Input", L"Legion Projectile Ordered Geometry Inputs", false);
		if (!samples_) samples_ = make(sampleBytes, "LegionProjectileOrdered.Samples", L"Legion Projectile Ordered Geometry Samples", true);
		if (!candidateHeaders_) candidateHeaders_ = make(sizeof(Candidate::Result) * Phase::MaxFlights,
			"LegionProjectileOrdered.CandidateHeaders", L"Legion Projectile Device Candidate Headers", true);
		if (!candidateDiagnostics_) candidateDiagnostics_ = make(sizeof(Candidate::Diagnostic) * (deviceMode ? Phase::MaxFlights : 1u),
			"LegionProjectileOrdered.CandidateDiagnostics", L"Legion Projectile Candidate Failure Witness", true);
		if (deviceRows) {
			const auto grow = [&](ID3D12Resource*& resource, UINT64 bytes, const char* tag, const wchar_t* name) {
				if (resource && resource->GetDesc().Width < bytes) {
					ReleaseD3D12ObjectAfterGpuIdle(resource, tag); resource = nullptr;
				}
				if (!resource) resource = make(bytes, tag, name, true);
				return resource != nullptr;
			};
			if (!grow(candidateEntries_, UINT64(deviceRows) * sizeof(Candidate::Entry), "LegionProjectileOrdered.CandidateEntries",
				L"Legion Projectile Device Candidate Entries") || !grow(deviceSamples_, UINT64(deviceRows) * sizeof(Sample::Sample),
				"LegionProjectileOrdered.DeviceSamples", L"Legion Projectile Device Candidate Samples")) return false;
		}
		if (!geometry_) geometry_ = make(sizeof(Geometry::Row) * Phase::MaxActors,
			"LegionProjectileOrdered.ActorGeometry", L"Legion Projectile Same-Step Actor Geometry", true);
		if (!shafts_) shafts_ = make(sizeof(World::ShaftResult) * Phase::MaxFlights,
			"LegionProjectileOrdered.FreshShafts", L"Legion Projectile Fresh GPU Shaft Results", true);
		if (!receipt_) receipt_ = make(sizeof(Sample::Receipt), "LegionProjectileOrdered.Receipt", L"Legion Projectile Ordered Geometry Receipt", true);
		if (!readback_) readback_ = D3D12CreateReadbackBuffer(sizeof(Sample::Receipt), owner,
			"LegionProjectileOrdered.Readback", L"Legion Projectile Ordered Receipt Readback");
		return input_ && samples_ && candidateHeaders_ && candidateDiagnostics_ && geometry_ && shafts_ && receipt_ && readback_;
	}
	ID3D12Resource* upload_{}, *input_{}, *samples_{}, *geometry_{}, *shafts_{}, *receipt_{}, *readback_{};
	ID3D12Resource* candidateHeaders_{}, *candidateEntries_{}, *deviceSamples_{}, *candidateDiagnostics_{};
	std::vector<Candidate::ActorScope> deviceScopes_;
	unsigned char* mapped_{};
	ReadViews views_{};
	World::Dispatch args_{};
	UINT64 recording_{};
	UINT count_{}, flights_{}, dense_{}, unsupported_{};
};
}
