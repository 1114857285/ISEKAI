#pragma once

#include "DlssRuntime.h"

class DlssRasterPass {
public:
	struct CameraFrame {
		DirectX::XMFLOAT4X4 view = {};
		DirectX::XMFLOAT4X4 projection = {};
		DirectX::XMFLOAT4X4 rasterProjection = {};
		DirectX::XMFLOAT4X4 previousView = {};
		DirectX::XMFLOAT4X4 previousProjection = {};
		DirectX::XMFLOAT2 jitter = {};
		DirectX::XMFLOAT2 previousJitter = {};
		bool reset = false;
	};

	static DirectX::XMFLOAT2 JitterPixels(uint32_t frameIndex, unsigned inputWidth, unsigned inputHeight,
		unsigned outputWidth, unsigned outputHeight);
	static DirectX::XMMATRIX JitterProjection(DirectX::FXMMATRIX projection, const DirectX::XMFLOAT2& jitter,
		unsigned inputWidth, unsigned inputHeight);

	bool Prepare(unsigned inputWidth, unsigned inputHeight, unsigned outputWidth, unsigned outputHeight);
	void Shutdown();

	// Optional slot map and row-major raster-to-previous-clip matrices.
	// Entries use the same generation and displayed poses as the colour pass.
	struct ObjectMotion {
		ID3D12Resource* owners = nullptr;
		ID3D12Resource* matrices = nullptr;
		uint64_t byteOffset = 0;
		unsigned count = 0;
	};
	bool PrepareObjectMotion();

	// The graph reads scene color/depth as NON_PIXEL_SHADER_RESOURCE, writes the
	// three guide targets as UAVs, and transitions them for evaluation afterward.
	// This path reprojects static surfaces and the sky using camera motion.
	bool RecordGuides(ID3D12GraphicsCommandList* cmd, ID3D12Resource* sceneColor,
		ID3D12Resource* sceneDepth, const CameraFrame& camera, const ObjectMotion* objects = nullptr);
	bool Evaluate(ID3D12GraphicsCommandList* cmd, DlssRuntime::Quality quality, uint32_t frameIndex,
		const CameraFrame& camera);
	bool CompositeDisocclusions(ID3D12GraphicsCommandList* cmd, const CameraFrame& camera);
	bool RecordHistoryDepth(ID3D12GraphicsCommandList* cmd);

	ID3D12Resource* InputColor() const { return mInputColor; }
	ID3D12Resource* HardwareDepth() const { return mHardwareDepth; }
	ID3D12Resource* Motion() const { return mMotion; }
	ID3D12Resource* Output() const { return mOutput; }
	bool HasDisocclusionProtection() const { return mDisocclusionReady; }
	ID3D12Resource* PreviousHardwareDepth() const { return mPreviousDepth; }
	ID3D12Resource* ColorHistoryBias() const { return mDisocclusionMask; }
	ID3D12Resource* CompositedOutput() const { return mCompositedOutput; }

private:
	bool Initialize();
	void PrepareDisocclusion(ID3D12Device* device);
	ID3D12RootSignature* mRootSignature = nullptr;
	ID3D12PipelineState* mPipeline = nullptr;
	ID3D12RootSignature* mObjectRootSignature = nullptr;
	ID3D12PipelineState* mObjectPipeline = nullptr;
	ID3D12RootSignature* mCompositeRootSignature = nullptr;
	ID3D12PipelineState* mCompositePipeline = nullptr;
	ID3D12Resource* mInputColor = nullptr;
	ID3D12Resource* mHardwareDepth = nullptr;
	ID3D12Resource* mMotion = nullptr;
	ID3D12Resource* mOutput = nullptr;
	ID3D12Resource* mPreviousDepth = nullptr;
	ID3D12Resource* mDisocclusionMask = nullptr;
	ID3D12Resource* mCompositedOutput = nullptr;
	unsigned mInputWidth = 0;
	unsigned mInputHeight = 0;
	unsigned mOutputWidth = 0;
	unsigned mOutputHeight = 0;
	uint64_t mGuideRecordingSerial = 0;
	uint64_t mEvaluatedSerial = 0;
	uint64_t mHistoryRecordingSerial = 0;
	bool mDisocclusionReady = false;
	bool mMaskValid = false;
};
