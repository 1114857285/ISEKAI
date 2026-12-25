#pragma once

#include "LegionResidentProjectileBodyCapture.h"
#include "LegionResidentProjectileIntentAbi.h"
#include "LegionResidentProjectileShaftFrame.h"

namespace LegionResidentProjectileBodyFrame {
namespace Source = LegionResidentProjectileBodyCapture;
namespace Shaft = LegionResidentProjectileShaftFrame;
namespace D3D = LegionResidentProjectileDispatch;
namespace Body = LegionResidentProjectileBodyAbi;
namespace World = LegionResidentProjectileWorldAbi;
namespace Intent = LegionResidentProjectileIntentAbi;
namespace Guard = LegionResidentProjectileGuardAbi;
inline D3D::AccessPipeline& AccessPipeline() { static D3D::AccessPipeline p; return p; }
inline D3D::BodyPipeline& BodyPipeline() { static D3D::BodyPipeline p; return p; }
inline D3D::IntentPipeline& IntentPipeline() { static D3D::IntentPipeline p; return p; }
constexpr UINT64 Shapes = Shaft::Align(sizeof(Body::Job) * Source::MaxCandidates, sizeof(Body::Shape));
constexpr UINT64 Actors = Shaft::Align(Shapes + sizeof(Body::Shape) * Source::MaxCandidates, sizeof(Body::CombatActor));
constexpr UINT64 Scopes = Shaft::Align(Actors + sizeof(Body::CombatActor) * Source::MaxCandidates, sizeof(World::ActorScope));
constexpr UINT64 Slices = Shaft::Align(Scopes + sizeof(World::ActorScope) * Source::MaxCandidates, sizeof(Intent::Slice));
constexpr UINT64 Plates = Shaft::Align(Slices + sizeof(Intent::Slice) * LegionResidentProjectileCapture::MaxFlights, sizeof(Guard::Plate));
constexpr UINT64 InputBytes = Plates + sizeof(Guard::Plate) * Source::MaxCandidates;
constexpr UINT64 AccessBytes = sizeof(Body::Access) * Source::MaxCandidates;
constexpr UINT64 CandidateBytes = sizeof(Body::Candidate) * Source::MaxCandidates;
constexpr UINT64 IntentOffset = AccessBytes + CandidateBytes;
constexpr UINT64 IntentBytes = sizeof(Intent::Result) * LegionResidentProjectileCapture::MaxFlights;

class Slot {
public:
	bool Record(ID3D12Device* device, ID3D12GraphicsCommandList* cmd, const Source::Inputs& batch,
		const Shaft::Slot::ReadViews& world, D3D::BufferView motion, D3D::BufferView residents,
		UINT64 visit, UINT64 step, UINT revision, UINT epoch) {
		if (!device || !cmd || flights_ || !visit || !step || !revision || !epoch ||
			batch.segments.size() != world.segments.elementCount || batch.segments.size() != batch.ranges.size() ||
			batch.segments.empty() || batch.segments.size() > LegionResidentProjectileCapture::MaxFlights ||
			batch.jobs.size() > Source::MaxCandidates ||
			batch.jobs.size() != batch.shapes.size() || batch.jobs.size() != batch.actors.size() ||
			batch.jobs.size() != batch.scopes.size() || batch.jobs.size() != batch.guards.size()) return false;
		const auto count = static_cast<UINT>(batch.jobs.size());
		const auto flightCount = static_cast<UINT>(batch.segments.size());
		const UINT steplo = static_cast<UINT>(step), stephi = static_cast<UINT>(step >> 32u);
		const UINT visitlo = static_cast<UINT>(visit), visithi = static_cast<UINT>(visit >> 32u);
		const UINT phase = LegionResidentProjectileCapture::ProjectilePhase;
		UINT mappedCount = 0, incomplete = 0, possibleGuard = 0;
		for (UINT i = 0; i < count; ++i) {
			const auto& row = batch.jobs[i];
			if (row.candidateRow != i || row.actorOrdinal != i) return false;
			if (row.motionIndex < motion.elementCount && row.residentIndex < residents.elementCount) ++mappedCount;
			const auto* expected = Source::GetCapture().Expected(i);
			if (!expected) return false;
			expected_[i] = *expected;
			keys_[i] = row;
		}
		for (UINT flight = 0; flight < flightCount; ++flight) {
			const auto& range = batch.ranges[flight];
			if (!range.complete) ++incomplete;
			if (range.guardPossible) ++possibleGuard;
			const auto& segment = batch.segments[flight];
			if (range.start > count || range.count > count - range.start || segment.candidateBase != range.start ||
				segment.candidateCount != range.count) return false;
			for (UINT i = 0; i < range.count; ++i) {
				const auto& job = batch.jobs[range.start + i];
				if (job.flightOrdinal != flight || job.sourceOrdinal != i) return false;
			}
			const Intent::Slice slice{segment.key, flight, segment.segmentRevision, range.start, range.start, range.count,
				range.complete ? 1u : 0u, visitlo, visithi, epoch, 0u, 0u, 0u};
			slices_[flight] = slice;
			const auto* expected = Source::GetCapture().Selected(flight);
			if (!expected) return false;
			selected_[flight] = *expected;
		}
		auto& accessPipe = AccessPipeline();
		auto& bodyPipe = BodyPipeline();
		auto& intentPipe = IntentPipeline();
		if ((count && (!accessPipe.Ensure(device) || !bodyPipe.Ensure(device))) ||
			!intentPipe.Ensure(device) || !Ensure(device)) return false;
		auto* accessHeap = count ? DescriptorAllocator::AllocateTransientShaderHeap(D3D::AccessPipeline::DescriptorCount) : nullptr;
		auto* bodyHeap = count ? DescriptorAllocator::AllocateTransientShaderHeap(D3D::BodyPipeline::DescriptorCount) : nullptr;
		auto* intentHeap = DescriptorAllocator::AllocateTransientShaderHeap(D3D::IntentPipeline::DescriptorCount);
		if ((count && (!accessHeap || !bodyHeap)) || !intentHeap) return false;
		// D3D binding requires nonempty views; for zero jobs every slice is
		// independently range-checked above and never reads a candidate.
		const UINT boundRows = (std::max)(count, 1u);
		const D3D::BufferView jobs{input_, 0, boundRows}, shapes{input_, Shapes / sizeof(Body::Shape), boundRows},
			actors{input_, Actors / sizeof(Body::CombatActor), boundRows}, scopes{input_, Scopes / sizeof(World::ActorScope), boundRows},
			accessOut{access_, 0, boundRows}, candidates{candidates_, 0, boundRows},
			plates{input_, Plates / sizeof(Guard::Plate), boundRows},
			slices{input_, Slices / sizeof(Intent::Slice), flightCount}, intent{intent_, 0, flightCount};
		D3D::AccessPipeline::Table accessTable{};
		D3D::BodyPipeline::Table bodyTable{};
		D3D::IntentPipeline::Table intentTable{};
		if ((count && (!accessPipe.WriteTable(accessHeap, 0u, {{world.segments, jobs, world.catalog, world.bodies, world.terrain,
			motion, residents, shapes, actors, scopes, accessOut}}, accessTable) ||
			!bodyPipe.WriteTable(bodyHeap, 0u, {{jobs, world.segments, motion, residents, shapes, actors, accessOut, candidates}}, bodyTable))) ||
			!intentPipe.WriteTable(intentHeap, 0u, {{world.segments, world.result, slices, jobs, candidates, actors,
				world.catalog, world.bodies, world.terrain, plates, motion, intent}}, intentTable))
			return false;
		const auto copy = [&](UINT64 offset, const auto& table) {
			const auto bytes = sizeof(table.front()) * table.size();
			std::memcpy(mapped_ + offset, table.data(), bytes);
			cmd->CopyBufferRegion(input_, offset, upload_, offset, bytes);
		};
		if (count) {
			copy(0, batch.jobs);
			copy(Shapes, batch.shapes);
			copy(Actors, batch.actors);
			copy(Scopes, batch.scopes);
			copy(Plates, batch.guards);
		}
		const UINT64 sliceBytes = sizeof(Intent::Slice) * flightCount;
		std::memcpy(mapped_ + Slices, slices_.data(), sliceBytes);
		cmd->CopyBufferRegion(input_, Slices, upload_, Slices, sliceBytes);
		const D3D12_RESOURCE_BARRIER ready[] = {
			Shaft::Transition(input_, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			Shaft::Transition(intent_, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			Shaft::Transition(access_, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			Shaft::Transition(candidates_, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)};
		cmd->ResourceBarrier(count ? _countof(ready) : 2u, ready);
		const World::Dispatch accessArgs{0, count, steplo, stephi, phase, revision, visitlo, visithi, epoch};
		const Body::Dispatch bodyArgs{0, count, steplo, stephi, phase, revision, visitlo, visithi, epoch};
		if (count) {
			if (!accessPipe.Record(cmd, accessArgs, accessTable)) return false;
			const auto readAccess = Shaft::Transition(access_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
			cmd->ResourceBarrier(1, &readAccess);
			if (!bodyPipe.Record(cmd, bodyArgs, bodyTable)) return false;
		}
		const D3D12_RESOURCE_BARRIER reduceReady[] = {
			Shaft::Transition(candidates_, count ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_COMMON,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			Shaft::Transition(world.result.resource, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE)};
		cmd->ResourceBarrier(_countof(reduceReady), reduceReady);
		const Intent::Dispatch intentArgs{0, flightCount, steplo, stephi, phase, revision, visitlo, visithi, epoch};
		if (!intentPipe.Record(cmd, intentArgs, intentTable)) return false;
		count_ = count;
		flights_ = flightCount;
		hostMapped_ = mappedCount;
		incomplete_ = incomplete;
		possibleGuard_ = possibleGuard;
		const D3D12_RESOURCE_BARRIER copies[] = {
			Shaft::Transition(intent_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE),
			Shaft::Transition(candidates_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE),
			Shaft::Transition(access_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE)};
		cmd->ResourceBarrier(count ? _countof(copies) : 1u, copies);
		if (count) {
			cmd->CopyBufferRegion(readback_, 0, candidates_, 0, sizeof(Body::Candidate) * count);
			cmd->CopyBufferRegion(readback_, CandidateBytes, access_, 0, sizeof(Body::Access) * count);
		}
		cmd->CopyBufferRegion(readback_, IntentOffset, intent_, 0, sizeof(Intent::Result) * flightCount);
		return true;
	}

	void Collect(UINT64 visit, UINT64 step, UINT64 recording, UINT64 fence) {
		if (!flights_) return;
		const auto v = static_cast<unsigned long long>(visit), s = static_cast<unsigned long long>(step);
		const D3D12_RANGE range{0, IntentOffset + sizeof(Intent::Result) * flights_};
		void* ptr = nullptr;
		if (FAILED(readback_->Map(0, &range, &ptr)) || !ptr) {
			std::printf("[LegionProjectileBodyError] visit=%llu step=%llu reason=retired_map\n", v, s);
			count_ = 0;
			flights_ = 0;
			return;
		}
		UINT exact = 0, unavailable = 0, pose = 0, guard = 0, hits = 0;
		UINT checked = 0, mismatch = 0, accessChecked = 0, accessBlocked = 0, accessMismatch = 0;
		for (UINT i = 0; i < count_; ++i) {
			const auto* data = static_cast<const unsigned char*>(ptr);
			Body::Candidate candidate{};
			Body::Access access{};
			std::memcpy(&candidate, data + sizeof(candidate) * i, sizeof(candidate));
			std::memcpy(&access, data + CandidateBytes + sizeof(access) * i, sizeof(access));
			const auto& job = keys_[i];
			const auto& expected = expected_[i];
			const auto keyMatches = [&](const Body::Key& key) { return std::memcmp(&key, &job.key, sizeof(key)) == 0; };
			const bool validCandidate = keyMatches(candidate.key) && candidate.sourceOrdinal == job.sourceOrdinal &&
				candidate.flightOrdinal == job.flightOrdinal && candidate.segmentRevision == job.segmentRevision &&
				candidate.actorOrdinal == job.actorOrdinal && candidate.actorRevision == job.actorRevision &&
				candidate.subjectLo == job.actorEntity && candidate.subjectHi == job.actorGeneration;
			if (!validCandidate || (candidate.flags != 0u && candidate.flags != Body::BodyWithAccess)) {
				++unavailable;
				if (validCandidate && candidate.flags == (Body::Unavailable | Body::UnsupportedPose)) ++pose;
				if (validCandidate && candidate.flags == (Body::Unavailable | Body::UnsupportedGuard)) ++guard;
				continue;
			}
			++exact;
			const bool gpuHit = candidate.flags == Body::BodyWithAccess;
			if (gpuHit) ++hits;
			// Native avoids the solid query for candidates already later than
			// the current winner. That does NOT prove them clear or blocked.
			if (!expected.intersects || expected.accessTested) {
				++checked;
				const bool nativeHit = expected.intersects && expected.accessTested && expected.accessAllowed;
				if (gpuHit != nativeHit || (gpuHit && (!std::isfinite(candidate.bodyT) ||
					std::fabs(candidate.bodyT - expected.bodyT) > 0.00001f))) ++mismatch;
			}
			if (expected.accessTested && keyMatches(access.key) && access.flightOrdinal == job.flightOrdinal &&
				access.segmentRevision == job.segmentRevision && access.sourceOrdinal == job.sourceOrdinal &&
				access.actorEntity == job.actorEntity && access.actorGeneration == job.actorGeneration &&
				access.actorOrdinal == job.actorOrdinal && access.actorRevision == job.actorRevision &&
				(access.status == Body::AccessClear || access.status == Body::AccessBlocked)) {
				++accessChecked;
				if (access.status == Body::AccessBlocked) ++accessBlocked;
				if ((access.status == Body::AccessClear) != expected.accessAllowed) ++accessMismatch;
			}
		}
		UINT planReady = 0, planMismatch = 0, worldHits = 0, bodyHits = 0, noHits = 0, guardUnknown = 0, unavailablePlan = 0;
		UINT guardTests = 0, guardProbes = 0, guardBlocked = 0, guardHits = 0, nativeGuards = 0, nativeGuardsReady = 0;
		for (UINT i = 0; i < flights_; ++i) {
			Intent::Result result{};
			std::memcpy(&result, static_cast<const unsigned char*>(ptr) + IntentOffset + sizeof(result) * i, sizeof(result));
			const auto& slice = slices_[i];
			const auto& selected = result.selection;
			const auto& native = selected_[i];
			if (native.kind == Intent::ContactGuard) ++nativeGuards;
			if (std::memcmp(&selected.key, &slice.key, sizeof(slice.key)) != 0 ||
				selected.queryOrdinal != i || selected.segmentRevision != slice.segmentRevision || result.reserved ||
				result.guardTests > slice.candidateCount || result.guardProbes > result.guardTests ||
				result.guardBlocked > result.guardProbes) {
				++unavailablePlan;
				continue;
			}
			guardTests += result.guardTests;
			guardProbes += result.guardProbes;
			guardBlocked += result.guardBlocked;
			if (selected.status != Intent::Ok) {
				++unavailablePlan;
				if (selected.status == Intent::GuardUnavailable) ++guardUnknown;
				continue;
			}
			++planReady;
			if (native.kind == Intent::ContactGuard) ++nativeGuardsReady;
			if (selected.kind == Intent::ContactNone) ++noHits;
			else if (selected.kind == Intent::ContactBody) ++bodyHits;
			else if (selected.kind == Intent::ContactGuard) ++guardHits;
			else if (selected.kind == Intent::ContactSolid || selected.kind == Intent::ContactTerrain) ++worldHits;
			if (selected.kind != native.kind || (selected.kind != Intent::ContactNone &&
				(selected.subjectLo != native.subjectLo || selected.subjectHi != native.subjectHi ||
				!result.positionValid || !std::isfinite(selected.hitT) || std::fabs(selected.hitT - native.t) > 0.00001f))) {
				if (!planMismatch) std::printf("[LegionProjectileIntentFirstDifference] visit=%llu step=%llu flight=%u nativeKind=%u gpuKind=%u nativeSubject=%u:%u gpuSubject=%u:%u nativeT=%.9g gpuT=%.9g\n",
					v, s, i, native.kind, selected.kind, native.subjectHi, native.subjectLo, selected.subjectHi,
					selected.subjectLo, native.t, selected.hitT);
				++planMismatch;
			}
		}
		const D3D12_RANGE noWrite{0, 0};
		readback_->Unmap(0, &noWrite);
		std::printf("[LegionProjectileBodyAudit] visit=%llu step=%llu jobs=%u hostMapped=%u resolved=%u unavailable=%u pose=%u guard=%u bodyHits=%u checked=%u mismatch=%u accessChecked=%u accessBlocked=%u accessMismatch=%u incompleteFlights=%u guardFlights=%u recording=%llu fence=%llu\n",
			v, s, count_, hostMapped_, exact, unavailable, pose, guard, hits, checked, mismatch, accessChecked,
			accessBlocked, accessMismatch, incomplete_, possibleGuard_,
			static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
		std::printf("[LegionProjectileIntentAudit] visit=%llu step=%llu flights=%u ready=%u unavailable=%u guard=%u noHit=%u worldHit=%u bodyHit=%u mismatch=%u guardHit=%u nativeGuard=%u nativeGuardReady=%u guardTests=%u guardProbes=%u guardBlocked=%u recording=%llu fence=%llu\n",
			v, s, flights_, planReady, unavailablePlan, guardUnknown, noHits, worldHits, bodyHits, planMismatch,
			guardHits, nativeGuards, nativeGuardsReady, guardTests, guardProbes, guardBlocked,
			static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence));
		count_ = 0;
		flights_ = 0;
	}

	void Release() {
		if (mapped_) upload_->Unmap(0, nullptr);
		ReleaseD3D12ObjectAfterGpuIdle(upload_, "LegionProjectileBody.Upload");
		ReleaseD3D12ObjectAfterGpuIdle(input_, "LegionProjectileBody.Input");
		ReleaseD3D12ObjectAfterGpuIdle(access_, "LegionProjectileBody.Access");
		ReleaseD3D12ObjectAfterGpuIdle(candidates_, "LegionProjectileBody.Candidates");
		ReleaseD3D12ObjectAfterGpuIdle(intent_, "LegionProjectileBody.Intent");
		ReleaseD3D12ObjectAfterGpuIdle(readback_, "LegionProjectileBody.Readback");
		*this = {};
	}
private:
	bool Ensure(ID3D12Device* device) {
		constexpr auto owner = GpuResourceOwnerKind::FeatureOwned;
		if (!upload_) {
			D3D12_RESOURCE_DESC desc{};
			desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
			desc.Width = InputBytes;
			desc.Height = 1;
			desc.DepthOrArraySize = 1;
			desc.MipLevels = 1;
			desc.SampleDesc.Count = 1;
			desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
			const auto heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
			if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
				D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload_)))) return false;
			RegisterGpuResource(upload_, GpuResourceCategory::UploadBuffer, owner, InputBytes,
				"LegionProjectileBody.Upload", L"Legion Projectile Body Upload");
		}
		if (!mapped_) {
			const D3D12_RANGE noRead{0, 0};
			void* ptr = nullptr;
			if (FAILED(upload_->Map(0, &noRead, &ptr)) || !ptr) return false;
			mapped_ = static_cast<unsigned char*>(ptr);
		}
		const auto make = [&](UINT64 bytes, const char* name, const wchar_t* wide, bool uav) {
			return D3D12CreateDefaultBuffer(bytes, uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE,
				D3D12_RESOURCE_STATE_COMMON, owner, name, wide);
		};
		if (!input_) input_ = make(InputBytes, "LegionProjectileBody.Input", L"Legion Projectile Body Inputs", false);
		if (!access_) access_ = make(AccessBytes, "LegionProjectileBody.Access", L"Legion Projectile Access Results", true);
		if (!candidates_) candidates_ = make(CandidateBytes, "LegionProjectileBody.Candidates", L"Legion Projectile Body Candidates", true);
		if (!intent_) intent_ = make(IntentBytes, "LegionProjectileBody.Intent", L"Legion Projectile Body Intent", true);
		if (!readback_) readback_ = D3D12CreateReadbackBuffer(IntentOffset + IntentBytes, owner,
			"LegionProjectileBody.Readback", L"Legion Projectile Body Readback");
		return input_ && access_ && candidates_ && intent_ && readback_;
	}
	ID3D12Resource* upload_{}, *input_{}, *access_{}, *candidates_{}, *intent_{}, *readback_{};
	unsigned char* mapped_{};
	std::array<Source::BodyExpected, Source::MaxCandidates> expected_{};
	std::array<Body::Job, Source::MaxCandidates> keys_{};
	std::array<Intent::Slice, LegionResidentProjectileCapture::MaxFlights> slices_{};
	std::array<Source::SelectionExpected, LegionResidentProjectileCapture::MaxFlights> selected_{};
	UINT count_{}, flights_{}, hostMapped_{}, incomplete_{}, possibleGuard_{};
};
}
