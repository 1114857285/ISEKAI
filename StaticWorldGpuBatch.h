#pragma once

#include "Direct3D12.h"
#include "StaticWorldGpuBatchLayout.h"
#include <array>
#include <vector>

namespace StaticWorldGpuBatch {
struct Frame {
	ID3D12Resource* instances = nullptr;
	ID3D12Resource* arguments = nullptr;
	std::uint64_t recording = 0;
	std::uint32_t view = UINT32_MAX;
	const std::uint32_t* currentScratchView = nullptr;
	// Only shadow_depth_instanced_vs takes the four world rows alone.
	// Existing producers keep the full primitive layout in every view.
	static constexpr UINT ShadowStride = offsetof(PrimitiveInstanceData, normal0);
	bool compactShadow = false;
	D3D12_VERTEX_BUFFER_VIEW View(const Bin& bin) const noexcept;
	explicit operator bool() const noexcept {
		return instances && arguments && recording && currentScratchView && *currentScratchView == view;
	}
};

class Compactor {
public:
	Compactor() = default;
	~Compactor();
	Compactor(const Compactor&) = delete;
	Compactor& operator=(const Compactor&) = delete;
	// Budget includes persistent input buffers and every in-flight output
	// slot's driver allocation, not just the logical buffer strides.
	bool SetSource(ID3D12GraphicsCommandList*, const std::vector<Item>&, const std::vector<Bin>&, std::uint64_t byteBudget);
	// The returned scratch slice must be drawn before recording the next view.
	Frame Record(ID3D12GraphicsCommandList*, Work, std::uint32_t view = 0);
	bool RecordReceipt(ID3D12GraphicsCommandList*, const Frame&, std::uint32_t cpuCount);
	void PollReceipt();
	bool ValidateCurrentSource(ID3D12GraphicsCommandList*);
	void Reset();
	void Shutdown();
	ID3D12CommandSignature* DrawSignature() const noexcept { return mDraw; }
	std::uint64_t AllocatedBytes() const noexcept { return mAllocationBytes; }
private:
	bool CreatePipeline();
	struct Slot {
		ID3D12Resource* instances = nullptr;
		ID3D12Resource* arguments = nullptr;
		ID3D12Resource* report = nullptr;
		std::uint64_t recording = 0, reportRecording = 0, reportFence = 0;
		std::uint32_t currentView = UINT32_MAX, recordedViews = 0, reportedViews = 0;
		std::array<std::uint32_t, ViewCount> expected{};
	};
	std::vector<Slot> mSlots;
	ID3D12Resource* mSource = nullptr;
	ID3D12Resource* mBins = nullptr;
	ID3D12RootSignature* mRoot = nullptr;
	ID3D12PipelineState* mPso = nullptr;
	ID3D12CommandSignature* mDraw = nullptr;
	std::uint64_t mAllocationBytes = 0;
	std::uint64_t mUploadRecording = 0;
	std::uint32_t mItemCount = 0, mBinCount = 0;
};
}
