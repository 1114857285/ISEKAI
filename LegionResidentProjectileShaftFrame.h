#pragma once

#include "D3D12ComputeBufferUtils.h"
#include "DescriptorAllocator.h"
#include "Direct3D12.h"
#include "LegionResidentProjectileCapture.h"
#include "LegionResidentProjectileDispatch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace LegionResidentProjectileShaftFrame {
namespace World = LegionResidentProjectileWorldAbi;
namespace Body = LegionResidentProjectileBodyAbi;
namespace Source = LegionResidentProjectileCapture;
using Pipeline = LegionResidentProjectileDispatch::ShaftPipeline;
inline Pipeline& GetPipeline() { static Pipeline instance; return instance; }

constexpr UINT64 Align(UINT64 at, UINT64 stride) { return (at + stride - 1) / stride * stride; }
constexpr UINT64 CatalogOffset = Align(sizeof(Body::Segment) * Source::MaxFlights, sizeof(World::Catalog));
constexpr UINT64 BodiesOffset = Align(CatalogOffset + sizeof(World::Catalog), sizeof(World::Body));
constexpr UINT64 TerrainOffset = Align(BodiesOffset + sizeof(World::Body) * World::MaxDenseBodies, sizeof(World::Terrain));
constexpr UINT64 InputBytes = TerrainOffset + sizeof(World::Terrain);
constexpr UINT64 OutputBytes = sizeof(World::ShaftResult) * Source::MaxFlights;

inline D3D12_RESOURCE_BARRIER Transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES from,
	D3D12_RESOURCE_STATES to) {
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
	return barrier;
}

class Slot {
public:
	using BufferView = LegionResidentProjectileDispatch::BufferView;
	struct ReadViews { BufferView segments, catalog, bodies, terrain, result; };
	ReadViews ForSameRecording() const {
		return {{input_, 0, count_}, {input_, CatalogOffset / sizeof(World::Catalog), 1},
			{input_, BodiesOffset / sizeof(World::Body), (std::max)(1u, geometryRows_)},
			{input_, TerrainOffset / sizeof(World::Terrain), 1}, {output_, 0, count_}};
	}
	bool Record(ID3D12Device* device, ID3D12GraphicsCommandList* cmd, const Source::Batch& batch, UINT epoch,
		const std::vector<Body::Segment>* orderedBodySlices = nullptr) {
		if (!device || !cmd || count_ || !batch.visit || !batch.step || !epoch || !batch.world ||
			batch.catalog.complete != 1u || !batch.catalog.revision || batch.catalog.backend != World::KinematicFallback ||
			batch.bodies.size() != batch.catalog.bodyCount || batch.bodies.size() > World::MaxDenseBodies ||
			batch.segments.empty() || batch.segments.size() > Source::MaxFlights ||
			batch.segments.size() != batch.shaftExpected.size() ||
			(orderedBodySlices && orderedBodySlices->size() != batch.segments.size())) return false;
		const auto visit = batch.visit, step = batch.step;
		const UINT stepLo = static_cast<UINT>(step), stepHi = static_cast<UINT>(step >> 32);
		const UINT visitLo = static_cast<UINT>(visit), visitHi = static_cast<UINT>(visit >> 32);
		for (const auto& segment : batch.segments) {
			if (!segment.key.entity || segment.key.stepLo != stepLo || segment.key.stepHi != stepHi ||
				segment.key.phaseToken != Source::ProjectilePhase || segment.key.worldRevision != batch.catalog.revision)
				return false;
		}
		auto& pipeline = GetPipeline();
		if (!pipeline.Ensure(device) || !Ensure(device)) return false;
		auto* tableHeap = DescriptorAllocator::AllocateTransientShaderHeap(Pipeline::DescriptorCount);
		if (!tableHeap) return false;
		const auto count = static_cast<UINT>(batch.segments.size());
		const auto bodyCapacity = (std::max)(1u, batch.catalog.bodyCount);
		const Pipeline::Views views{{
			{input_, 0, count}, {input_, CatalogOffset / sizeof(World::Catalog), 1},
			{input_, BodiesOffset / sizeof(World::Body), bodyCapacity}, {input_, TerrainOffset / sizeof(World::Terrain), 1},
			{output_, 0, count}}};
		Pipeline::Table table{};
		if (!pipeline.WriteTable(tableHeap, 0u, views, table)) return false;
		auto catalog = batch.catalog;
		catalog.stepLo = stepLo;
		catalog.stepHi = stepHi;
		catalog.phaseToken = Source::ProjectilePhase;
		catalog.visitLo = visitLo;
		catalog.visitHi = visitHi;
		catalog.epoch = epoch;
		const auto segmentBytes = sizeof(Body::Segment) * count;
		const auto bodyBytes = sizeof(World::Body) * bodyCapacity;
		// The body capture validates flight identity/geometry exactly before
		// passing a table with candidateBase/Count filled for these same flights.
		const auto& segmentTable = orderedBodySlices ? *orderedBodySlices : batch.segments;
		std::memcpy(mapped_, segmentTable.data(), segmentBytes);
		std::memcpy(mapped_ + CatalogOffset, &catalog, sizeof(catalog));
		if (batch.bodies.empty()) std::memset(mapped_ + BodiesOffset, 0, bodyBytes);
		else std::memcpy(mapped_ + BodiesOffset, batch.bodies.data(), bodyBytes);
		std::memcpy(mapped_ + TerrainOffset, &batch.terrain, sizeof(batch.terrain));
		// Input buffer promotes to COPY_DEST for these disjoint copies. Both
		// scratch buffers decay at the end of this submitted DIRECT list.
		cmd->CopyBufferRegion(input_, 0, upload_, 0, segmentBytes);
		cmd->CopyBufferRegion(input_, CatalogOffset, upload_, CatalogOffset, sizeof(catalog));
		cmd->CopyBufferRegion(input_, BodiesOffset, upload_, BodiesOffset, bodyBytes);
		cmd->CopyBufferRegion(input_, TerrainOffset, upload_, TerrainOffset, sizeof(batch.terrain));
		const D3D12_RESOURCE_BARRIER ready[] = {
			Transition(input_, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
			Transition(output_, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)};
		cmd->ResourceBarrier(_countof(ready), ready);
		const World::Dispatch args{0, count, stepLo, stepHi, Source::ProjectilePhase, catalog.revision,
			visitLo, visitHi, epoch, 0, 0, 0};
		if (!pipeline.Record(cmd, args, table)) return false;
		const auto readable = Transition(output_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
		cmd->ResourceBarrier(1, &readable);
		cmd->CopyBufferRegion(readback_, 0, output_, 0, sizeof(World::ShaftResult) * count);
		// CPU expectations are retained only here for the asynchronous audit;
		// they are never uploaded to the pass deciding contact.
		std::copy(batch.shaftExpected.begin(), batch.shaftExpected.end(), expected_.begin());
		for (UINT i = 0; i < count; ++i) {
			keys_[i] = batch.segments[i].key;
			revisions_[i] = batch.segments[i].segmentRevision;
		}
		count_ = count;
		revision_ = catalog.revision;
		geometryRows_ = catalog.bodyCount;
		terrainMode_ = catalog.terrainMode;
		unsupportedModes_ = batch.skippedUnsupported;
		capacityDrops_ = batch.droppedCapacity;
		return true;
	}

	// Only called by the existing physical slot after its exact recording's
	// submission fence has already retired. There is no stop/wait/poll here.
	void Collect(UINT64 visit, UINT64 step, UINT64 recording, UINT64 fence) {
		if (!count_) return;
		const auto v = static_cast<unsigned long long>(visit), s = static_cast<unsigned long long>(step);
		const D3D12_RANGE read{0, sizeof(World::ShaftResult) * count_};
		void* ptr = nullptr;
		if (FAILED(readback_->Map(0, &read, &ptr)) || !ptr) {
			std::printf("[LegionProjectileShaftError] visit=%llu step=%llu reason=retired_map\n", v, s);
			count_ = 0;
			return;
		}
		UINT nativeHits = 0, gpuHits = 0, nativeTerrain = 0, gpuTerrain = 0, unavailable = 0, mismatch = 0;
		for (UINT i = 0; i < count_; ++i) {
			World::ShaftResult actual{};
			std::memcpy(&actual, static_cast<const unsigned char*>(ptr) + i * sizeof(actual), sizeof(actual));
			const auto& expected = expected_[i];
			if (expected.status == World::Hit) ++nativeHits;
			if (actual.status == World::Hit) ++gpuHits;
			if (expected.status == World::Hit && expected.shape == 3u) ++nativeTerrain; // engine HeightField
			if (actual.status == World::Hit && actual.candidate.kind == 2u) ++gpuTerrain; // selector Terrain
			const bool same = std::memcmp(&actual.candidate.key, &keys_[i], sizeof(keys_[i])) == 0 &&
				actual.candidate.flightOrdinal == i && actual.candidate.segmentRevision == revisions_[i];
			const bool resolved = same && (actual.status == World::Hit || actual.status == World::Miss ||
				actual.status == World::NativeNoShaft);
			if (!resolved) { ++unavailable; continue; }
			const auto matchesFloat = [](float a, float b) {
				return std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= 0.00025f;
			};
			bool matches = expected.status == actual.status && matchesFloat(actual.travelMeters, expected.travelMeters);
			if (matches && actual.status == World::Hit) {
				matches = actual.candidate.subjectLo == expected.ownerLo && actual.candidate.subjectHi == expected.ownerHi &&
					actual.role == expected.role && actual.shape == expected.shape &&
					matchesFloat(actual.candidate.worldMeters, expected.meters);
				for (UINT axis = 0; axis < 3; ++axis) matches = matches &&
					matchesFloat(actual.position[axis], expected.position[axis]) &&
					matchesFloat(actual.normal[axis], expected.normal[axis]);
			}
			if (!matches) {
				if (!mismatch) std::printf("[LegionProjectileShaftFirstDifference] visit=%llu step=%llu row=%u id=%u cpu=%u gpu=%u cpuOwner=%08x:%08x gpuOwner=%08x:%08x cpuTime=%.9g gpuTime=%.9g\n",
					v, s, i, keys_[i].entity, expected.status, actual.status, expected.ownerHi, expected.ownerLo,
					actual.candidate.subjectHi, actual.candidate.subjectLo, expected.meters, actual.candidate.worldMeters);
				++mismatch;
			}
		}
		const D3D12_RANGE noWrite{0, 0};
		readback_->Unmap(0, &noWrite);
		std::printf("[LegionProjectileShaftAudit] visit=%llu step=%llu count=%u nativeHits=%u gpuHits=%u unavailable=%u mismatch=%u revision=%u bodies=%u terrain=%u recording=%llu fence=%llu nativeTerrain=%u gpuTerrain=%u unsupportedModes=%u capacityDrops=%u\n",
			v, s, count_, nativeHits, gpuHits, unavailable, mismatch, revision_, geometryRows_, terrainMode_,
			static_cast<unsigned long long>(recording), static_cast<unsigned long long>(fence),
			nativeTerrain, gpuTerrain, unsupportedModes_, capacityDrops_);
		count_ = 0;
	}

	void Release() {
		if (mapped_) upload_->Unmap(0, nullptr);
		ReleaseD3D12ObjectAfterGpuIdle(upload_, "LegionProjectileShaft.Upload");
		ReleaseD3D12ObjectAfterGpuIdle(input_, "LegionProjectileShaft.Input");
		ReleaseD3D12ObjectAfterGpuIdle(output_, "LegionProjectileShaft.Output");
		ReleaseD3D12ObjectAfterGpuIdle(readback_, "LegionProjectileShaft.Readback");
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
				"LegionProjectileShaft.Upload", L"Legion Projectile Shaft Upload");
		}
		if (!mapped_) {
			const D3D12_RANGE noRead{0, 0};
			void* ptr = nullptr;
			if (FAILED(upload_->Map(0, &noRead, &ptr)) || !ptr) return false;
			mapped_ = static_cast<unsigned char*>(ptr);
		}
		if (!input_) input_ = D3D12CreateDefaultBuffer(InputBytes, D3D12_RESOURCE_FLAG_NONE,
			D3D12_RESOURCE_STATE_COMMON, owner, "LegionProjectileShaft.Input", L"Legion Projectile Shaft Inputs");
		if (!output_) output_ = D3D12CreateDefaultBuffer(OutputBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
			D3D12_RESOURCE_STATE_COMMON, owner, "LegionProjectileShaft.Output", L"Legion Projectile Shaft Results");
		if (!readback_) readback_ = D3D12CreateReadbackBuffer(OutputBytes, owner,
			"LegionProjectileShaft.Readback", L"Legion Projectile Shaft Readback");
		return input_ && output_ && readback_;
	}

	ID3D12Resource* upload_ = nullptr;
	ID3D12Resource* input_ = nullptr;
	ID3D12Resource* output_ = nullptr;
	ID3D12Resource* readback_ = nullptr;
	unsigned char* mapped_ = nullptr;
	std::array<Source::ShaftExpected, Source::MaxFlights> expected_{};
	std::array<Body::Key, Source::MaxFlights> keys_{};
	std::array<UINT, Source::MaxFlights> revisions_{};
	UINT count_ = 0, revision_ = 0, geometryRows_ = 0, terrainMode_ = 0, unsupportedModes_ = 0, capacityDrops_ = 0;
};
}
