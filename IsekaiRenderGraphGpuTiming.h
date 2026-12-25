#pragma once

#include <d3d12.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>

// Opt-in primary DIRECT queue diagnostic. Like the publisher sampler, each
// pass includes its incoming barriers and callback; final export barriers
// belong to the separately recorded whole-frame interval, not to a pass.
// www.microsoft.com/windows/win32/direct3d12/timing (see Microsoft Learn).
class IsekaiRenderGraphGpuTiming final {
public:
	static constexpr UINT kFrontageViews = 4;
	static constexpr UINT kOriginalCasterCount = 2;
	static constexpr UINT kCasterCascades = 3;
	static constexpr UINT OriginalCasterView(UINT caster, UINT cascade) noexcept {
		return kFrontageViews + caster * kCasterCascades + cascade;
	}

	bool Initialize(ID3D12Device* device, ID3D12CommandQueue* queue, ID3D12Fence* fence, UINT stride,
		bool terrainPipelineStats = false) noexcept {
		if (mHeap || !device || !queue || !fence || !stride || queue->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT)
			return InitFailure(E_INVALIDARG);
		UINT64 frequency = 0;
		HRESULT hr = queue->GetTimestampFrequency(&frequency);
		if (FAILED(hr) || !frequency) return InitFailure(FAILED(hr) ? hr : E_FAIL);
		const auto nodeMask = queue->GetDesc().NodeMask;
		D3D12_QUERY_HEAP_DESC query{};
		query.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
		query.Count = kSlots * kQueriesPerSlot;
		query.NodeMask = nodeMask;
		Microsoft::WRL::ComPtr<ID3D12QueryHeap> heap;
		hr = device->CreateQueryHeap(&query, IID_PPV_ARGS(heap.GetAddressOf()));
		if (FAILED(hr)) return InitFailure(hr);
		D3D12_HEAP_PROPERTIES properties{};
		properties.Type = D3D12_HEAP_TYPE_READBACK;
		properties.CreationNodeMask = properties.VisibleNodeMask = nodeMask ? nodeMask : 1;
		D3D12_RESOURCE_DESC desc{};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		desc.Width = kSlots * kSlotBytes;
		desc.Height = 1;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.SampleDesc.Count = 1;
		desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		hr = device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc,
			D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(readback.GetAddressOf()));
		if (FAILED(hr)) return InitFailure(hr);
		void* mapped = nullptr;
		const D3D12_RANGE bytes{0, kSlots * kSlotBytes};
		hr = readback->Map(0, &bytes, &mapped);
		if (FAILED(hr) || !mapped) return InitFailure(FAILED(hr) ? hr : E_FAIL);
		mHeap = heap;
		mReadback = readback;
		mMapped = static_cast<const std::byte*>(mapped);
		mFence = fence;
		mFrequency = frequency;
		mStride = stride;
		mStatus = S_OK;
		if (terrainPipelineStats) InitializeTerrainStats(device, properties, desc, nodeMask);
		std::printf("[IsekaiGpuPassTimingStart] queue=DIRECT scope=incoming_barriers_and_callback slots=%u maxPasses=%u stride=%u frequencyHz=%llu\n",
			kSlots, kMaxPasses, mStride, mFrequency);
		return true;
	}

	bool BeginGraph(ID3D12GraphicsCommandList* list, UINT64 serial) noexcept {
		if (!mHeap || FAILED(mStatus) || !list || !serial) return false;
		if (serial != mLastGraphSerial) {
			mLastGraphSerial = serial;
			const auto ordinal = mSeenRecordings++;
			const bool timestamps = (ordinal % mStride) == 0;
			const bool terrainStats = mTerrainHeap && (ordinal % kTerrainStatsStride) == 0;
			if (!timestamps && !terrainStats) return false;
			if (mActiveIndex != kSlots) {
				mSlots[mActiveIndex].invalid = true;
				return false;
			}
			UINT index = 0;
			while (index < kSlots && mSlots[index].phase != Phase::Free) ++index;
			if (index == kSlots) { ++mRingFull; return false; }
			auto& slot = mSlots[index];
			slot.phase = Phase::Recording;
			slot.serial = serial;
			slot.fence = 0;
			slot.count = slot.graphs = 0;
			slot.viewBegun = slot.viewEnded = slot.viewCulled = 0;
			slot.timestampSample = timestamps;
			slot.terrainSample = terrainStats;
			slot.terrainPass = kMaxPasses;
			slot.resolved = slot.invalid = slot.graphOpen = slot.passOpen = false;
			mActiveIndex = index;
			mList = list;
			++mRecorded;
		}
		if (!OwnsRecording(list) || mSlots[mActiveIndex].serial != serial) return false;
		auto& slot = mSlots[mActiveIndex];
		// The enclosing pass already includes a nested graph on the same list.
		if (slot.graphOpen) { ++mNestedGraphs; return false; }
		slot.graphOpen = true;
		++slot.graphs;
		return true;
	}

	bool BeginPass(ID3D12GraphicsCommandList* list, UINT pass, const char* name) noexcept {
		if (!OwnsRecording(list)) return false;
		auto& slot = mSlots[mActiveIndex];
		if (slot.invalid) return false;
		if (!slot.graphOpen || slot.passOpen || slot.count >= kMaxPasses || !name) {
			slot.invalid = true;
			return false;
		}
		auto& label = slot.labels[slot.count];
		std::size_t n = 0;
		for (; n + 1 < sizeof(label.name) && name[n]; ++n) {
			const auto c = static_cast<unsigned char>(name[n]);
			label.name[n] = c >= 32 && c < 127 && c != '"' && c != '\\' ? static_cast<char>(c) : '_';
		}
		if (!n || name[n]) { slot.invalid = true; return false; }
		label.name[n] = 0;
		label.graph = slot.graphs - 1;
		label.pass = pass;
		if (slot.timestampSample)
			list->EndQuery(mHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, QueryBase(mActiveIndex) + 2 * slot.count);
		if (slot.terrainSample && slot.terrainPass == kMaxPasses && label.graph == 0 && std::strcmp(name, "Terrain") == 0) {
			slot.terrainPass = slot.count;
			list->BeginQuery(mTerrainHeap.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, mActiveIndex);
		}
		slot.passOpen = true;
		return true;
	}

	void EndPass(ID3D12GraphicsCommandList* list) noexcept {
		if (!OwnsRecording(list) || !mSlots[mActiveIndex].passOpen) return;
		auto& slot = mSlots[mActiveIndex];
		if (slot.terrainPass == slot.count)
			list->EndQuery(mTerrainHeap.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS, mActiveIndex);
		if (slot.timestampSample)
			list->EndQuery(mHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, QueryBase(mActiveIndex) + 2 * slot.count + 1);
		slot.passOpen = false;
		++slot.count;
	}

	// Subranges of the already timed outer graph: one matched asset batch in
	// the color pass and each directional cascade. They cannot be summed with
	// the enclosing passes, and are resolved on the same DIRECT fence.
	bool BeginAssetView(ID3D12GraphicsCommandList* list, UINT view) noexcept {
		if (!OwnsRecording(list) || view >= kAssetViews) return false;
		auto& slot = mSlots[mActiveIndex];
		if (!slot.timestampSample) return false;
		const UINT bit = 1u << view;
		if (slot.invalid || !slot.passOpen || ((slot.viewBegun | slot.viewCulled) & bit)) {
			slot.invalid = true;
			return false;
		}
		slot.viewBegun |= bit;
		list->EndQuery(mHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, AssetQueryBase(mActiveIndex)+2*view);
		return true;
	}

	void EndAssetView(ID3D12GraphicsCommandList* list, UINT view) noexcept {
		if (!OwnsRecording(list) || view >= kAssetViews) return;
		auto& slot = mSlots[mActiveIndex];
		if (!slot.timestampSample) return;
		const UINT bit = 1u << view;
		if (!slot.passOpen || !(slot.viewBegun & bit) || (slot.viewEnded & bit)) { slot.invalid = true; return; }
		slot.viewEnded |= bit;
		list->EndQuery(mHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, AssetQueryBase(mActiveIndex)+2*view+1);
	}

	void CullAssetView(ID3D12GraphicsCommandList* list, UINT view) noexcept {
		if (!OwnsRecording(list) || view >= kAssetViews) return;
		auto& slot = mSlots[mActiveIndex];
		if (!slot.timestampSample) return;
		const UINT bit = 1u << view;
		if (!slot.passOpen || ((slot.viewBegun | slot.viewCulled) & bit)) { slot.invalid = true; return; }
		slot.viewCulled |= bit;
	}

	void EndGraph(ID3D12GraphicsCommandList* list) noexcept {
		if (!OwnsRecording(list)) return;
		auto& slot = mSlots[mActiveIndex];
		if (!slot.graphOpen || slot.passOpen) slot.invalid = true;
		slot.graphOpen = false;
	}

	void Resolve(ID3D12GraphicsCommandList* list) noexcept {
		if (!OwnsRecording(list)) return;
		auto& slot = mSlots[mActiveIndex];
		if (slot.invalid || slot.graphOpen || slot.passOpen || !slot.count || slot.viewBegun != slot.viewEnded) return;
		if (slot.timestampSample)
			list->ResolveQueryData(mHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, QueryBase(mActiveIndex), slot.count * 2,
				mReadback.Get(), mActiveIndex * kSlotBytes);
		for (UINT v=0;v<kAssetViews;++v)
			if (slot.viewEnded & (1u<<v)) list->ResolveQueryData(mHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
				AssetQueryBase(mActiveIndex)+2*v,2,mReadback.Get(),mActiveIndex*kSlotBytes+kPassBytes+2*v*sizeof(UINT64));
		// terrainPass is only below count once EndPass closed the query.
		if (slot.terrainPass < slot.count) list->ResolveQueryData(mTerrainHeap.Get(), D3D12_QUERY_TYPE_PIPELINE_STATISTICS,
			mActiveIndex, 1, mTerrainReadback.Get(), mActiveIndex * kTerrainSlotBytes);
		slot.resolved = true;
	}

	void OnSubmitted(ID3D12GraphicsCommandList* list, UINT64 fence) noexcept {
		if (!OwnsRecording(list)) return;
		if (!fence || fence <= mLastFence || fence == kNoFence) { OnUnfenced(list, E_INVALIDARG); return; }
		mSlots[mActiveIndex].phase = Phase::InFlight;
		mSlots[mActiveIndex].fence = mLastFence = fence;
		++mSubmitted;
		ClearRecording();
	}

	void OnNotExecuted(ID3D12GraphicsCommandList* list) noexcept {
		if (!OwnsRecording(list)) return;
		mSlots[mActiveIndex].phase = Phase::Free;
		++mCancelled;
		ClearRecording();
	}

	// Execute succeeded but the fence did not: its range might still be GPU
	// writable, so stop recording and never reuse it before queue idle.
	void OnUnfenced(ID3D12GraphicsCommandList* list, HRESULT error) noexcept {
		if (!OwnsRecording(list)) return;
		mSlots[mActiveIndex].phase = Phase::Unfenced;
		mStatus = FAILED(error) ? error : E_FAIL;
		++mUnfenced;
		ClearRecording();
	}

	void Drain() noexcept {
		if (!mFence || !mMapped) return;
		const UINT64 completed = mFence->GetCompletedValue();
		if (completed == kNoFence) { mStatus = DXGI_ERROR_DEVICE_REMOVED; return; }
		for (;;) {
			UINT index = kSlots;
			UINT64 next = kNoFence;
			for (UINT i = 0; i < kSlots; ++i) {
				const auto& candidate = mSlots[i];
				if (candidate.phase == Phase::InFlight && candidate.fence <= completed && candidate.fence < next) {
					index = i;
					next = candidate.fence;
				}
			}
			if (index == kSlots) return;
			auto& slot = mSlots[index];
			slot.phase = Phase::Free;
			if (!slot.resolved) { ++mInvalid; continue; }
			if (slot.terrainPass < slot.count) {
				D3D12_QUERY_DATA_PIPELINE_STATISTICS data{};
				std::memcpy(&data, mTerrainMapped + index * kTerrainSlotBytes, sizeof(data));
				const auto& label = slot.labels[slot.terrainPass];
				std::printf("[IsekaiTerrainPipeline] recordingSerial=%llu fence=%llu graph=%u pass=%u iaPrimitives=%llu vsInvocations=%llu psInvocations=%llu clipInvocations=%llu clipPrimitives=%llu\n",
					slot.serial, slot.fence, label.graph, label.pass, data.IAPrimitives, data.VSInvocations, data.PSInvocations,
					data.CInvocations, data.CPrimitives);
			}
			if (!slot.timestampSample) { ++mCollected; continue; }
			std::array<UINT64, 2 * kMaxPasses> ticks;
			std::memcpy(ticks.data(), mMapped + index * kSlotBytes, slot.count * 2 * sizeof(UINT64));
			bool valid = true;
			for (UINT i = 0; i < slot.count; ++i) {
				if (!ticks[2*i] || ticks[2*i+1] < ticks[2*i] || (i && ticks[2*i] < ticks[2*i-1])) valid = false;
			}
			if (!valid) { ++mInvalid; continue; }
			for (UINT i = 0; i < slot.count; ++i) {
				const auto& label = slot.labels[i];
				const UINT64 begin = ticks[2*i], end = ticks[2*i+1];
				const double ms = 1000.0 * static_cast<double>(end-begin) / static_cast<double>(mFrequency);
				std::printf("[IsekaiGpuPassTiming] recordingSerial=%llu fence=%llu graph=%u pass=%u name=\"%s\" tickBegin=%llu tickEnd=%llu frequencyHz=%llu gpuMs=%.6f\n",
					slot.serial, slot.fence, label.graph, label.pass, label.name, begin, end, mFrequency, ms);
				++mPasses;
			}
			for (UINT v=0;v<kAssetViews;++v) {
				const UINT bit=1u<<v;
				const bool caster=v>=kFrontageViews;
				const UINT casterIndex=caster?(v-kFrontageViews)/kCasterCascades:0;
				const UINT cascade=caster?(v-kFrontageViews)%kCasterCascades:0;
				if (slot.viewCulled & bit) {
					if (caster)
						std::printf("[IsekaiGpuOriginalCasterShadow] recordingSerial=%llu fence=%llu caster=%u cascade=%u clipped=1 gpuMs=0.000000\n",
							slot.serial,slot.fence,casterIndex,cascade);
					else
						std::printf("[IsekaiGpuAssetView] recordingSerial=%llu fence=%llu view=%u clipped=1 gpuMs=0.000000\n",
							slot.serial,slot.fence,v);
				} else if (slot.viewEnded & bit) {
					UINT64 viewTicks[2];
					std::memcpy(viewTicks,mMapped+index*kSlotBytes+kPassBytes+sizeof(viewTicks)*v,sizeof(viewTicks));
					if (!viewTicks[0] || viewTicks[1]<viewTicks[0] || viewTicks[0]<ticks[0] ||
						viewTicks[1]>ticks[2*slot.count-1]) { ++mInvalid; continue; }
					const double ms=1000.0*static_cast<double>(viewTicks[1]-viewTicks[0])/static_cast<double>(mFrequency);
					if (caster)
						std::printf("[IsekaiGpuOriginalCasterShadow] recordingSerial=%llu fence=%llu caster=%u cascade=%u clipped=0 tickBegin=%llu tickEnd=%llu frequencyHz=%llu gpuMs=%.6f\n",
							slot.serial,slot.fence,casterIndex,cascade,viewTicks[0],viewTicks[1],mFrequency,ms);
					else
						std::printf("[IsekaiGpuAssetView] recordingSerial=%llu fence=%llu view=%u clipped=0 gpuMs=%.6f\n",
							slot.serial,slot.fence,v,ms);
				}
			}
			++mCollected;
		}
	}

	void Finish(bool queueIdle, bool deviceRemoved) noexcept {
		if (!mHeap) return;
		Drain();
		const bool complete = queueIdle && !deviceRemoved && SUCCEEDED(mStatus) && !mRingFull && !mUnfenced &&
			!mInvalid && mCollected == mSubmitted && mRecorded == mSubmitted + mCancelled && mActiveIndex == kSlots;
		std::printf("[IsekaiGpuPassTimingEnd] seen=%llu recorded=%llu submitted=%llu collected=%llu passes=%llu ringFull=%llu cancelled=%llu unfenced=%llu invalid=%llu nestedGraphs=%llu completed=%u\n",
			mSeenRecordings, mRecorded, mSubmitted, mCollected, mPasses, mRingFull, mCancelled, mUnfenced, mInvalid,
			mNestedGraphs, complete ? 1u : 0u);
		if (!queueIdle && !deviceRemoved) return;
		const D3D12_RANGE noCpuWrites{0,0};
		mReadback->Unmap(0, &noCpuWrites);
		mMapped = nullptr;
		mReadback.Reset();
		mHeap.Reset();
		if (mTerrainMapped) mTerrainReadback->Unmap(0, &noCpuWrites);
		mTerrainMapped = nullptr;
		mTerrainReadback.Reset();
		mTerrainHeap.Reset();
		mFence.Reset();
	}

private:
	static constexpr UINT kSlots = 16;
	static constexpr UINT kMaxPasses = 128;
	static constexpr UINT kAssetViews = kFrontageViews + kOriginalCasterCount * kCasterCascades;
	static_assert(kAssetViews <= 32, "Asset timing lanes must fit in the mask");
	static constexpr UINT kQueriesPerSlot = (kMaxPasses + kAssetViews) * 2;
	static constexpr std::size_t kPassBytes = kMaxPasses * 2 * sizeof(UINT64);
	static constexpr std::size_t kSlotBytes = kQueriesPerSlot * sizeof(UINT64);
	static constexpr UINT kTerrainStatsStride = 60;
	static constexpr std::size_t kTerrainSlotBytes = sizeof(D3D12_QUERY_DATA_PIPELINE_STATISTICS);
	static_assert(kTerrainSlotBytes % 8 == 0);
	static constexpr UINT64 kNoFence = (std::numeric_limits<UINT64>::max)();
	enum class Phase { Free, Recording, InFlight, Unfenced };
	struct Label { UINT graph, pass; char name[96]; };
	struct Slot {
		Phase phase = Phase::Free;
		UINT64 serial = 0, fence = 0;
		UINT count = 0, graphs = 0;
		UINT viewBegun = 0, viewEnded = 0, viewCulled = 0;
		UINT terrainPass = kMaxPasses;
		bool timestampSample = false, terrainSample = false;
		bool resolved = false, invalid = false, graphOpen = false, passOpen = false;
		std::array<Label, kMaxPasses> labels;
	};
	static constexpr UINT QueryBase(UINT slot) noexcept { return slot * kQueriesPerSlot; }
	static constexpr UINT AssetQueryBase(UINT slot) noexcept { return QueryBase(slot)+kMaxPasses*2; }
	void InitializeTerrainStats(ID3D12Device* device, const D3D12_HEAP_PROPERTIES& properties,
		D3D12_RESOURCE_DESC desc, UINT nodeMask) noexcept {
		D3D12_QUERY_HEAP_DESC query{};
		query.Type = D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS;
		query.Count = kSlots;
		query.NodeMask = nodeMask;
		Microsoft::WRL::ComPtr<ID3D12QueryHeap> heap;
		Microsoft::WRL::ComPtr<ID3D12Resource> readback;
		HRESULT hr = device->CreateQueryHeap(&query, IID_PPV_ARGS(heap.GetAddressOf()));
		desc.Width = kSlots * kTerrainSlotBytes;
		if (SUCCEEDED(hr)) hr = device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc,
			D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(readback.GetAddressOf()));
		void* mapped = nullptr;
		const D3D12_RANGE bytes{0, kSlots * kTerrainSlotBytes};
		if (SUCCEEDED(hr)) hr = readback->Map(0, &bytes, &mapped);
		if (FAILED(hr) || !mapped) {
			std::fprintf(stderr, "[IsekaiTerrainPipelineUnavailable] hr=0x%08lX\n",
				static_cast<unsigned long>(FAILED(hr) ? hr : E_FAIL));
			return;
		}
		mTerrainHeap = heap;
		mTerrainReadback = readback;
		mTerrainMapped = static_cast<const std::byte*>(mapped);
		std::printf("[IsekaiTerrainPipelineStart] queue=DIRECT slots=%u stride=%u pass=Terrain\n", kSlots, kTerrainStatsStride);
	}
	bool InitFailure(HRESULT error) noexcept {
		mStatus = error;
		std::fprintf(stderr, "[IsekaiGpuPassTimingUnavailable] hr=0x%08lX\n", static_cast<unsigned long>(error));
		return false;
	}
	bool OwnsRecording(ID3D12GraphicsCommandList* list) const noexcept {
		return list && mList == list && mActiveIndex != kSlots;
	}
	void ClearRecording() noexcept { mActiveIndex = kSlots; mList = nullptr; }
	Microsoft::WRL::ComPtr<ID3D12QueryHeap> mHeap;
	Microsoft::WRL::ComPtr<ID3D12Resource> mReadback;
	Microsoft::WRL::ComPtr<ID3D12QueryHeap> mTerrainHeap;
	Microsoft::WRL::ComPtr<ID3D12Resource> mTerrainReadback;
	Microsoft::WRL::ComPtr<ID3D12Fence> mFence;
	const std::byte* mMapped = nullptr;
	const std::byte* mTerrainMapped = nullptr;
	ID3D12GraphicsCommandList* mList = nullptr;
	std::array<Slot, kSlots> mSlots{};
	UINT mActiveIndex = kSlots, mStride = 1;
	UINT64 mFrequency = 0, mLastFence = 0, mLastGraphSerial = 0, mSeenRecordings = 0;
	UINT64 mRecorded = 0, mSubmitted = 0, mCollected = 0, mPasses = 0;
	UINT64 mRingFull = 0, mCancelled = 0, mUnfenced = 0, mInvalid = 0, mNestedGraphs = 0;
	HRESULT mStatus = S_FALSE;
};
