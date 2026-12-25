/*
Interview Review Notes
EN: D17.CS0 Battlefield Compute Runtime. Validates the minimal GPU-assist path,
not battlefield AI.
Focus: battlefield compute runtime.
*/

#pragma once

#include "BattlefieldComputeTypes.h"

#include <d3d12.h>
#include <array>
#include <vector>

class BattlefieldComputeRuntime {
public:
	bool Tick(
		ID3D12GraphicsCommandList* cmd,
		const std::vector<BattlefieldSoldierGpuState>& soldiers,
		float deltaTime,
		uint32_t frameIndex,
		uint64_t expectedSubmittedFence);

	void ConsumeReadbacks(uint64_t completedFence, uint32_t frameIndex);
	void Shutdown();

	BattlefieldComputeDebugState GetDebugState() const;

private:
	struct Constants {
		uint32_t soldierCount = 0;
		uint32_t frameIndex = 0;
		float deltaTime = 0.0f;
		uint32_t debugMode = 0;
	};

	struct ReadbackSlot {
		ID3D12Resource* resource = nullptr;
		uint64_t submittedFence = 0;
		uint64_t submittedByteSize = 0;
		uint32_t submittedFrame = 0;
		uint32_t outputCount = 0;
		uint32_t slotIndex = 0;
		bool pending = false;
	};

	struct UploadSlot {
		ID3D12Resource* resource = nullptr;
		void* mapped = nullptr;
		uint64_t capacityBytes = 0;
		uint64_t submittedFence = 0;
		uint32_t slotIndex = 0;
	};

	bool EnsurePipeline();
	bool EnsureBuffers(
		ID3D12GraphicsCommandList* cmd,
		const BattlefieldSoldierGpuState* soldiers,
		uint32_t soldierCount,
		uint64_t expectedSubmittedFence);
	bool EnsureUploadSlots(uint64_t byteSize);
	bool EnsureReadbackSlots(uint64_t byteSize);
	bool WriteDescriptors(uint32_t soldierCount);
	void ReleaseFrameResources();
	void ReleaseUploadSlots();
	void ReleaseReadbackSlots();
	void ResetFailureFlagsForFrame();
	void UpdatePendingSlotCount();

	ID3D12RootSignature* mRootSignature = nullptr;
	ID3D12PipelineState* mPipelineState = nullptr;
	ID3D12Resource* mConstants = nullptr;
	ID3D12Resource* mSoldierBuffer = nullptr;
	ID3D12Resource* mOutputBuffer = nullptr;
	ID3D12Resource* mGridCountsBuffer = nullptr;
	ID3D12Resource* mGridEntriesBuffer = nullptr;
	ID3D12DescriptorHeap* mDescriptorHeap = nullptr;
	std::array<UploadSlot, 3> mUploadSlots = {};
	std::vector<ReadbackSlot> mReadbackSlots;
	uint64_t mCapacity = 0;
	uint64_t mOutputByteSize = 0;
	uint32_t mNextUploadSlot = 0;
	uint32_t mNextReadbackSlot = 0;
	BattlefieldComputeDebugState mDebug = {};
};

BattlefieldComputeRuntime& GetBattlefieldComputeRuntime();
