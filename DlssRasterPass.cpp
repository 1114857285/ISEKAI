#include "DlssRasterPass.h"

#include "DescriptorAllocator.h"
#include "Direct3D12.h"
#include "CrownShader.h"

#include <algorithm>
#include <cmath>
#include <wrl/client.h>

namespace {
using Microsoft::WRL::ComPtr;

constexpr DXGI_FORMAT kHdrFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_R32_FLOAT;
constexpr DXGI_FORMAT kMotionFormat = DXGI_FORMAT_R16G16_FLOAT;
constexpr DXGI_FORMAT kDisocclusionFormat = DXGI_FORMAT_R16_FLOAT;

struct GuideConstants {
	DirectX::XMFLOAT4X4 rasterToCurrent;
	DirectX::XMFLOAT4X4 rasterToPrevious;
	DirectX::XMFLOAT4X4 rasterToPreviousSky;
	uint32_t width;
	uint32_t height;
	uint32_t reset;
	uint32_t historyValid;
	DirectX::XMFLOAT2 previousJitter;
	DirectX::XMFLOAT2 previousDepthProjection;
};
constexpr unsigned kConstantDwords = sizeof(GuideConstants) / sizeof(uint32_t);
static_assert(kConstantDwords == 56);

struct CompositeConstants {
	uint32_t inputWidth;
	uint32_t inputHeight;
	uint32_t outputWidth;
	uint32_t outputHeight;
	DirectX::XMFLOAT2 currentJitter;
	DirectX::XMFLOAT2 padding;
};
constexpr unsigned kCompositeDwords = sizeof(CompositeConstants) / sizeof(uint32_t);
static_assert(kCompositeDwords == 8);

float RadicalInverse(unsigned index, unsigned base) {
	float value = 0.0f;
	const float reciprocal = 1.0f / static_cast<float>(base);
	for (float digitScale = reciprocal; index > 0; index /= base, digitScale *= reciprocal) {
		value += digitScale * static_cast<float>(index % base);
	}
	return value;
}

bool CreateGuideTexture(ID3D12Device* device, unsigned width, unsigned height, DXGI_FORMAT format,
	ComPtr<ID3D12Resource>& texture) {
	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = width;
	desc.Height = height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = format;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	const auto heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	return SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(texture.ReleaseAndGetAddressOf())));
}

void ReplaceGuideTexture(ID3D12Resource*& target, ComPtr<ID3D12Resource>& fresh, const char* tag,
	const wchar_t* label) {
	DeferredReleaseAndNull(target, tag);
	target = fresh.Detach();
	target->SetName(label);
	RegisterGpuResource(target, GpuResourceCategory::RenderTarget, GpuResourceOwnerKind::FeatureOwned, 0, tag, label);
}

bool ValidSource(ID3D12Resource* texture, unsigned width, unsigned height, DXGI_FORMAT format) {
	if (!texture) return false;
	const auto desc = texture->GetDesc();
	return desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc.Width == width && desc.Height == height &&
		desc.Format == format && desc.SampleDesc.Count == 1 && desc.DepthOrArraySize == 1;
}

void WriteSrv(ID3D12Device* device, ID3D12Resource* resource, DXGI_FORMAT format, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
	D3D12_SHADER_RESOURCE_VIEW_DESC view = {};
	view.Format = format;
	view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	view.Texture2D.MipLevels = 1;
	device->CreateShaderResourceView(resource, &view, handle);
}

void WriteUav(ID3D12Device* device, ID3D12Resource* resource, DXGI_FORMAT format, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
	D3D12_UNORDERED_ACCESS_VIEW_DESC view = {};
	view.Format = format;
	view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
	device->CreateUnorderedAccessView(resource, nullptr, &view, handle);
}

bool CreateComputePipeline(ID3D12Device* device, const wchar_t* source, unsigned constantDwords,
	unsigned srvs, unsigned uavs, ID3D12RootSignature*& rootOut, ID3D12PipelineState*& pipelineOut) {
	D3D12_DESCRIPTOR_RANGE ranges[2] = {};
	ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	ranges[0].NumDescriptors = srvs;
	ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
	ranges[1].NumDescriptors = uavs;
	D3D12_ROOT_PARAMETER parameters[3] = {};
	parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	parameters[0].Constants.Num32BitValues = constantDwords;
	for (unsigned i = 0; i < 2; ++i) {
		parameters[i + 1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		parameters[i + 1].DescriptorTable.NumDescriptorRanges = 1;
		parameters[i + 1].DescriptorTable.pDescriptorRanges = &ranges[i];
	}
	D3D12_ROOT_SIGNATURE_DESC rootDesc = {};
	rootDesc.NumParameters = 3;
	rootDesc.pParameters = parameters;
	ComPtr<ID3DBlob> rootBlob;
	if (FAILED(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, rootBlob.GetAddressOf(), nullptr))) return false;
	ComPtr<ID3D12RootSignature> root;
	if (FAILED(device->CreateRootSignature(0, rootBlob->GetBufferPointer(), rootBlob->GetBufferSize(),
		IID_PPV_ARGS(root.GetAddressOf())))) return false;

	ComPtr<ID3DBlob> shader, errors;
	const auto compiled = CrownShader::Compile(source, nullptr,
		"main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, shader.GetAddressOf(), errors.GetAddressOf());
	if (FAILED(compiled)) {
		printf("[DLSS.Raster] shader=%ls compile failed hr=0x%08X %s\n", source, static_cast<unsigned int>(compiled),
			errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
		return false;
	}
	D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {};
	pipeline.pRootSignature = root.Get();
	pipeline.CS = {shader->GetBufferPointer(), shader->GetBufferSize()};
	if (FAILED(device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&pipelineOut)))) return false;
	rootOut = root.Detach();
	RegisterGpuResource(rootOut, GpuResourceCategory::GlobalObject, GpuResourceOwnerKind::FeatureOwned,
		0, "DLSS.Raster.Root", source);
	RegisterGpuResource(pipelineOut, GpuResourceCategory::PipelineState, GpuResourceOwnerKind::FeatureOwned,
		0, "DLSS.Raster.PSO", source);
	return true;
}
}

DirectX::XMFLOAT2 DlssRasterPass::JitterPixels(uint32_t frameIndex, unsigned inputWidth, unsigned inputHeight,
	unsigned outputWidth, unsigned outputHeight) {
	if (!inputWidth || !inputHeight || !outputWidth || !outputHeight) return {};
	const float scale = (std::max)(static_cast<float>(outputWidth) / inputWidth,
		static_cast<float>(outputHeight) / inputHeight);
	const auto phaseCount = static_cast<unsigned>(std::clamp(8.0f * scale * scale, 8.0f, 128.0f));
	const auto sample = 1u + frameIndex % phaseCount;
	return {RadicalInverse(sample, 2) - 0.5f, RadicalInverse(sample, 3) - 0.5f};
}

DirectX::XMMATRIX DlssRasterPass::JitterProjection(DirectX::FXMMATRIX projection, const DirectX::XMFLOAT2& jitter,
	unsigned inputWidth, unsigned inputHeight) {
	if (!inputWidth || !inputHeight) return projection;
	// Apply the pixel offset in homogeneous NDC after projection. This adds
	// jitter.x to raster X and jitter.y to raster Y, independent of depth.
	return projection * DirectX::XMMatrixTranslation(2.0f * jitter.x / inputWidth, -2.0f * jitter.y / inputHeight, 0.0f);
}

bool DlssRasterPass::Initialize() {
	if (mPipeline) return true;
	auto* device = GetDirect3DDevice();
	if (!device || IsDirect3DDeviceRemoved()) return false;
	return CreateComputePipeline(device, L"Res/dlss_raster_guides_cs.hlsl", kConstantDwords, 3, 4,
		mRootSignature, mPipeline);
}

void DlssRasterPass::PrepareDisocclusion(ID3D12Device* device) {
	mDisocclusionReady = false;
	mMaskValid = false;
	mHistoryRecordingSerial = 0;
	DeferredReleaseAndNull(mPreviousDepth, "DLSS.Raster.PreviousDepth");
	DeferredReleaseAndNull(mDisocclusionMask, "DLSS.Raster.DisocclusionMask");
	DeferredReleaseAndNull(mCompositedOutput, "DLSS.Raster.CompositedOutput");
	if (!mCompositePipeline && !CreateComputePipeline(device, L"Res/dlss_raster_disocclusion_cs.hlsl",
		kCompositeDwords, 3, 1, mCompositeRootSignature, mCompositePipeline)) return;
	ComPtr<ID3D12Resource> previousDepth, mask, output;
	if (!CreateGuideTexture(device, mInputWidth, mInputHeight, kDepthFormat, previousDepth) ||
		!CreateGuideTexture(device, mInputWidth, mInputHeight, kDisocclusionFormat, mask) ||
		!CreateGuideTexture(device, mOutputWidth, mOutputHeight, kHdrFormat, output)) return;
	ReplaceGuideTexture(mPreviousDepth, previousDepth, "DLSS.Raster.PreviousDepth", L"DLSS Previous Depth");
	ReplaceGuideTexture(mDisocclusionMask, mask, "DLSS.Raster.DisocclusionMask", L"DLSS Raster Disocclusion Mask");
	ReplaceGuideTexture(mCompositedOutput, output, "DLSS.Raster.CompositedOutput", L"DLSS Raster Disocclusion Composite HDR");
	mDisocclusionReady = true;
}

bool DlssRasterPass::Prepare(unsigned inputWidth, unsigned inputHeight, unsigned outputWidth, unsigned outputHeight) {
	if (!inputWidth || !inputHeight || !outputWidth || !outputHeight || !Initialize()) return false;
	auto* device = GetDirect3DDevice();
	if (!device || IsDirect3DDeviceRemoved()) return false;
	const bool replaceInputs = inputWidth != mInputWidth || inputHeight != mInputHeight;
	const bool replaceOutput = outputWidth != mOutputWidth || outputHeight != mOutputHeight;
	if (!replaceInputs && !replaceOutput) return true;

	ComPtr<ID3D12Resource> input, depth, motion, output;
	if (replaceInputs &&
		(!CreateGuideTexture(device, inputWidth, inputHeight, kHdrFormat, input) ||
		 !CreateGuideTexture(device, inputWidth, inputHeight, kDepthFormat, depth) ||
		 !CreateGuideTexture(device, inputWidth, inputHeight, kMotionFormat, motion))) return false;
	if (replaceOutput && !CreateGuideTexture(device, outputWidth, outputHeight, kHdrFormat, output)) return false;
	if (replaceInputs) {
		ReplaceGuideTexture(mInputColor, input, "DLSS.Raster.InputHDR", L"DLSS Raster Input HDR");
		ReplaceGuideTexture(mHardwareDepth, depth, "DLSS.Raster.HardwareDepth", L"DLSS Raster Device Depth");
		ReplaceGuideTexture(mMotion, motion, "DLSS.Raster.Motion", L"DLSS Raster Motion Pixels");
	}
	if (replaceOutput) ReplaceGuideTexture(mOutput, output, "DLSS.Raster.OutputHDR", L"DLSS Raster Output HDR");
	mInputWidth = inputWidth;
	mInputHeight = inputHeight;
	mOutputWidth = outputWidth;
	mOutputHeight = outputHeight;
	mGuideRecordingSerial = 0;
	mEvaluatedSerial = 0;
	PrepareDisocclusion(device);
	return true;
}

bool DlssRasterPass::PrepareObjectMotion() {
	if (mObjectPipeline) return true;
	auto* device = GetDirect3DDevice();
	return device && CreateComputePipeline(device, L"Res/dlss_raster_objects_cs.hlsl", kConstantDwords, 5, 4,
		mObjectRootSignature, mObjectPipeline);
}

void DlssRasterPass::Shutdown() {
	DeferredReleaseAndNull(mObjectPipeline, "DLSS.Raster.ObjectPSO");
	DeferredReleaseAndNull(mObjectRootSignature, "DLSS.Raster.ObjectRoot");
	DeferredReleaseAndNull(mMotion, "DLSS.Raster.Motion");
	DeferredReleaseAndNull(mHardwareDepth, "DLSS.Raster.HardwareDepth");
	DeferredReleaseAndNull(mInputColor, "DLSS.Raster.InputHDR");
	DeferredReleaseAndNull(mOutput, "DLSS.Raster.OutputHDR");
	DeferredReleaseAndNull(mPreviousDepth, "DLSS.Raster.PreviousDepth");
	DeferredReleaseAndNull(mDisocclusionMask, "DLSS.Raster.DisocclusionMask");
	DeferredReleaseAndNull(mCompositedOutput, "DLSS.Raster.CompositedOutput");
	DeferredReleaseAndNull(mPipeline, "DLSS.Raster.GuidePSO");
	DeferredReleaseAndNull(mRootSignature, "DLSS.Raster.GuideRoot");
	DeferredReleaseAndNull(mCompositePipeline, "DLSS.Raster.DisocclusionPSO");
	DeferredReleaseAndNull(mCompositeRootSignature, "DLSS.Raster.DisocclusionRoot");
	mInputWidth = mInputHeight = mOutputWidth = mOutputHeight = 0;
	mGuideRecordingSerial = 0;
	mEvaluatedSerial = 0;
	mHistoryRecordingSerial = 0;
	mDisocclusionReady = false;
	mMaskValid = false;
}

bool DlssRasterPass::RecordGuides(ID3D12GraphicsCommandList* cmd, ID3D12Resource* sceneColor,
	ID3D12Resource* sceneDepth, const CameraFrame& camera, const ObjectMotion* objects) {
	mGuideRecordingSerial = 0;
	mEvaluatedSerial = 0;
	mMaskValid = false;
	auto* device = GetDirect3DDevice();
	const auto format = sceneColor ? sceneColor->GetDesc().Format : DXGI_FORMAT_UNKNOWN;
	if (!cmd || !device || !mPipeline || !mInputColor || !mHardwareDepth || !mMotion ||
		(format != DXGI_FORMAT_R32G32B32A32_FLOAT && format != kHdrFormat) ||
		!ValidSource(sceneColor, mInputWidth, mInputHeight, format) ||
		!ValidSource(sceneDepth, mInputWidth, mInputHeight, DXGI_FORMAT_R24G8_TYPELESS)) return false;
	constexpr unsigned stride = sizeof(DirectX::XMFLOAT4X4);
	const unsigned reads = objects ? 5u : 3u;
	if (objects) {
		if (!mObjectPipeline || !ValidSource(objects->owners, mInputWidth, mInputHeight, DXGI_FORMAT_R16_UNORM) ||
			!objects->count || !objects->matrices || objects->byteOffset % stride) return false;
		const auto desc = objects->matrices->GetDesc();
		if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || desc.Width < objects->byteOffset ||
			objects->count > (desc.Width - objects->byteOffset) / stride) return false;
	}
	auto* heap = DescriptorAllocator::AllocateTransientShaderHeap(reads + 4);
	if (!heap) return false;
	const auto descriptorSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	const auto cpu = [=](unsigned offset) {
		auto handle = heap->GetCPUDescriptorHandleForHeapStart();
		handle.ptr += static_cast<SIZE_T>(offset) * descriptorSize;
		return handle;
	};
	WriteSrv(device, sceneColor, format, cpu(0));
	WriteSrv(device, sceneDepth, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, cpu(1));
	WriteSrv(device, mPreviousDepth, kDepthFormat, cpu(2));
	if (objects) {
		WriteSrv(device, objects->owners, DXGI_FORMAT_R16_UNORM, cpu(3));
		D3D12_SHADER_RESOURCE_VIEW_DESC view{};
		view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
		view.Buffer.FirstElement = objects->byteOffset / stride;
		view.Buffer.NumElements = objects->count;
		view.Buffer.StructureByteStride = stride;
		device->CreateShaderResourceView(objects->matrices, &view, cpu(4));
	}
	WriteUav(device, mInputColor, kHdrFormat, cpu(reads));
	WriteUav(device, mHardwareDepth, kDepthFormat, cpu(reads + 1));
	WriteUav(device, mMotion, kMotionFormat, cpu(reads + 2));
	WriteUav(device, mDisocclusionMask, kDisocclusionFormat, cpu(reads + 3));

	GuideConstants constants{};
	constants.width = mInputWidth;
	constants.height = mInputHeight;
	constants.reset = camera.reset ? 1u : 0u;
	const bool previousDepthValid = mDisocclusionReady && !camera.reset && mHistoryRecordingSerial != 0 &&
		mHistoryRecordingSerial == GetD3D12LastSuccessfulCommandSubmissionSerial() &&
		std::isfinite(camera.previousJitter.x) && std::isfinite(camera.previousJitter.y);
	constants.historyValid = previousDepthValid ? 1u : 0u;
	constants.previousJitter = camera.previousJitter;
	constants.previousDepthProjection = {camera.previousProjection._33, camera.previousProjection._43};
	if (!camera.reset) {
		using namespace DirectX;
		const auto inverseRaster = XMMatrixInverse(nullptr, XMLoadFloat4x4(&camera.rasterProjection));
		const auto inverseView = XMMatrixInverse(nullptr, XMLoadFloat4x4(&camera.view));
		const auto viewToPrevious = inverseView * XMLoadFloat4x4(&camera.previousView);
		const auto previousProjection = XMLoadFloat4x4(&camera.previousProjection);
		auto skyViewToPrevious = viewToPrevious;
		skyViewToPrevious.r[3] = XMVectorSet(0.f, 0.f, 0.f, 1.f);
		XMStoreFloat4x4(&constants.rasterToCurrent, inverseRaster * XMLoadFloat4x4(&camera.projection));
		XMStoreFloat4x4(&constants.rasterToPrevious, inverseRaster * viewToPrevious * previousProjection);
		XMStoreFloat4x4(&constants.rasterToPreviousSky, inverseRaster * skyViewToPrevious * previousProjection);
	}

	cmd->SetDescriptorHeaps(1, &heap);
	cmd->SetComputeRootSignature(objects ? mObjectRootSignature : mRootSignature);
	cmd->SetPipelineState(objects ? mObjectPipeline : mPipeline);
	cmd->SetComputeRoot32BitConstants(0, kConstantDwords, &constants, 0);
	auto gpu = heap->GetGPUDescriptorHandleForHeapStart();
	cmd->SetComputeRootDescriptorTable(1, gpu);
	gpu.ptr += SIZE_T(reads) * descriptorSize;
	cmd->SetComputeRootDescriptorTable(2, gpu);
	cmd->Dispatch((mInputWidth + 7u) / 8u, (mInputHeight + 7u) / 8u, 1);
	mGuideRecordingSerial = GetD3D12CommandRecordingSerial();
	mMaskValid = previousDepthValid && mGuideRecordingSerial != 0;
	return mGuideRecordingSerial != 0;
}

bool DlssRasterPass::Evaluate(ID3D12GraphicsCommandList* cmd, DlssRuntime::Quality quality, uint32_t frameIndex,
	const CameraFrame& camera) {
	if (!mGuideRecordingSerial || mGuideRecordingSerial != GetD3D12CommandRecordingSerial()) return false;
	DlssRuntime::Frame frame{};
	frame.quality = quality;
	frame.rayReconstruction = false;
	frame.frameIndex = frameIndex;
	frame.reset = camera.reset;
	frame.inputWidth = mInputWidth;
	frame.inputHeight = mInputHeight;
	frame.outputWidth = mOutputWidth;
	frame.outputHeight = mOutputHeight;
	frame.view = camera.view;
	frame.projection = camera.projection;
	frame.previousView = camera.previousView;
	frame.previousProjection = camera.previousProjection;
	frame.jitter = camera.jitter;
	frame.input = {mInputColor, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
	frame.output = {mOutput, D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
	frame.hardwareDepth = {mHardwareDepth, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
	frame.motion = {mMotion, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
	if (!DlssRuntime::Evaluate(cmd, frame)) return false;
	mEvaluatedSerial = mGuideRecordingSerial;
	return true;
}

bool DlssRasterPass::CompositeDisocclusions(ID3D12GraphicsCommandList* cmd, const CameraFrame& camera) {
	if (!cmd || !mDisocclusionReady || !mMaskValid || !mEvaluatedSerial ||
		mEvaluatedSerial != GetD3D12CommandRecordingSerial()) return false;
	auto* device = GetDirect3DDevice();
	auto* heap = DescriptorAllocator::AllocateTransientShaderHeap(4);
	if (!device || !heap) return false;
	const auto descriptorSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	const auto cpu = [=](unsigned offset) {
		auto handle = heap->GetCPUDescriptorHandleForHeapStart();
		handle.ptr += static_cast<SIZE_T>(offset) * descriptorSize;
		return handle;
	};
	WriteSrv(device, mInputColor, kHdrFormat, cpu(0));
	WriteSrv(device, mDisocclusionMask, kDisocclusionFormat, cpu(1));
	WriteSrv(device, mOutput, kHdrFormat, cpu(2));
	WriteUav(device, mCompositedOutput, kHdrFormat, cpu(3));

	const CompositeConstants constants = {mInputWidth, mInputHeight, mOutputWidth, mOutputHeight, camera.jitter, {}};
	cmd->SetDescriptorHeaps(1, &heap);
	cmd->SetComputeRootSignature(mCompositeRootSignature);
	cmd->SetPipelineState(mCompositePipeline);
	cmd->SetComputeRoot32BitConstants(0, kCompositeDwords, &constants, 0);
	auto gpu = heap->GetGPUDescriptorHandleForHeapStart();
	cmd->SetComputeRootDescriptorTable(1, gpu);
	gpu.ptr += 3ull * descriptorSize;
	cmd->SetComputeRootDescriptorTable(2, gpu);
	cmd->Dispatch((mOutputWidth + 7u) / 8u, (mOutputHeight + 7u) / 8u, 1);
	return true;
}

bool DlssRasterPass::RecordHistoryDepth(ID3D12GraphicsCommandList* cmd) {
	if (!cmd || !mDisocclusionReady || !mEvaluatedSerial ||
		mEvaluatedSerial != GetD3D12CommandRecordingSerial()) return false;
	cmd->CopyResource(mPreviousDepth, mHardwareDepth);
	mHistoryRecordingSerial = mEvaluatedSerial;
	return true;
}
