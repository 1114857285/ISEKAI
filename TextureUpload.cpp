/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "Direct3D12.h"
#include "GpuResourceManager.h"
#include "IsekaiSiegeAssetLoadTrace.h"
#include "UploadManager.h"
#include "Utils.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>

namespace {
	struct CpuTextureMipLevel {
		UINT width = 0;
		UINT height = 0;
		UINT rowPitch = 0;
		std::vector<BYTE> pixels;
	};

	bool CanGenerateCpuMips(DXGI_FORMAT format, const ImageData* image) {
		if (!image || image->mBPP != 32 || image->mImageWidth <= 0 || image->mImageHeight <= 0 || image->mBPR <= 0) {
			return false;
		}
		return format == DXGI_FORMAT_R8G8B8A8_UNORM ||
			format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
			format == DXGI_FORMAT_B8G8R8A8_UNORM ||
			format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
	}

	bool CanGenerateGpuMips(DXGI_FORMAT format, const ImageData* image) {
		if (!image || image->mBPP != 32 || image->mImageWidth <= 1 || image->mImageHeight <= 1 || image->mBPR <= 0) {
			return false;
		}
		// First compute path is intentionally narrow. R8G8B8A8_UNORM supports
		// typed UAV stores on the hardware we target, while BGRA/sRGB UAV paths
		// are more device-dependent and keep using the mature CPU fallback.
		if (format != DXGI_FORMAT_R8G8B8A8_UNORM) {
			return false;
		}
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return false;
		}
		D3D12_FEATURE_DATA_FORMAT_SUPPORT support = {};
		support.Format = format;
		if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support)))) {
			return false;
		}
		return (support.Support1 & D3D12_FORMAT_SUPPORT1_TEXTURE2D) != 0 &&
			(support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_LOAD) != 0 &&
			(support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE) != 0;
	}

	UINT CalculateMipCount(UINT width, UINT height) {
		UINT count = 1;
		while (width > 1u || height > 1u) {
			width = (std::max)(1u, width / 2u);
			height = (std::max)(1u, height / 2u);
			++count;
		}
		return count;
	}

	size_t EstimateRgba8MipChainBytes(UINT width, UINT height, UINT mipCount) {
		size_t bytes = 0;
		for (UINT mip = 0; mip < mipCount; ++mip) {
			bytes += static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
			width = (std::max)(1u, width / 2u);
			height = (std::max)(1u, height / 2u);
		}
		return bytes;
	}

	UINT GpuMipMode(TextureMipGenerationMode mipMode) {
		switch (mipMode) {
		case TextureMipGenerationMode::SrgbColor:
			return 1u;
		case TextureMipGenerationMode::NormalMap:
			return 2u;
		default:
			return 0u;
		}
	}

	ID3D12RootSignature* gGenerateMipsRootSignature = nullptr;
	ID3D12PipelineState* gGenerateMipsPipelineState = nullptr;

	ID3D12RootSignature* CreateGenerateMipsRootSignature() {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return nullptr;
		}
		D3D12_DESCRIPTOR_RANGE ranges[2] = {};
		ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		ranges[0].NumDescriptors = 1;
		ranges[0].BaseShaderRegister = 0;
		ranges[0].RegisterSpace = 0;
		ranges[0].OffsetInDescriptorsFromTableStart = 0;
		ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
		ranges[1].NumDescriptors = 1;
		ranges[1].BaseShaderRegister = 0;
		ranges[1].RegisterSpace = 0;
		ranges[1].OffsetInDescriptorsFromTableStart = 1;

		D3D12_ROOT_PARAMETER rootParameters[2] = {};
		rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[0].Constants.ShaderRegister = 0;
		rootParameters[0].Constants.RegisterSpace = 0;
		rootParameters[0].Constants.Num32BitValues = 8;
		rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		rootParameters[1].DescriptorTable.NumDescriptorRanges = _countof(ranges);
		rootParameters[1].DescriptorTable.pDescriptorRanges = ranges;

		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = _countof(rootParameters);
		desc.pParameters = rootParameters;
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

		ID3DBlob* signature = nullptr;
		ID3DBlob* error = nullptr;
		HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
		if (FAILED(hr)) {
			if (error) {
				printf("[TextureUpload] Generate mips root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
				error->Release();
			}
			return nullptr;
		}
		if (error) {
			error->Release();
		}
		ID3D12RootSignature* rootSignature = nullptr;
		hr = device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&rootSignature));
		signature->Release();
		if (FAILED(hr)) {
			printf("[TextureUpload] Generate mips root signature create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(rootSignature,
			GpuResourceCategory::GlobalObject,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"TextureUpload.GenerateMips.RootSignature",
			L"Texture Upload Generate Mips Root Signature");
		return rootSignature;
	}

	bool EnsureGenerateMipsPipeline() {
		if (gGenerateMipsRootSignature && gGenerateMipsPipelineState) {
			return true;
		}
		if (!gGenerateMipsRootSignature) {
			gGenerateMipsRootSignature = CreateGenerateMipsRootSignature();
		}
		if (!gGenerateMipsRootSignature) {
			return false;
		}
		if (!gGenerateMipsPipelineState) {
			GPUProgram* program = GPUProgram::GetComputeProgram(L"Res/generate_mips_cs.hlsl");
			if (!program) {
				return false;
			}
			gGenerateMipsPipelineState = GenComputePipelineStateObject(gGenerateMipsRootSignature, program);
		}
		return gGenerateMipsPipelineState != nullptr;
	}

	D3D12_RESOURCE_BARRIER MakeSubresourceTransition(
		ID3D12Resource* resource,
		UINT subresource,
		D3D12_RESOURCE_STATES before,
		D3D12_RESOURCE_STATES after) {
		D3D12_RESOURCE_BARRIER barrier = {};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = resource;
		barrier.Transition.Subresource = subresource;
		barrier.Transition.StateBefore = before;
		barrier.Transition.StateAfter = after;
		return barrier;
	}

	void TransitionSubresource(
		ID3D12GraphicsCommandList* cmd,
		ID3D12Resource* resource,
		std::vector<D3D12_RESOURCE_STATES>& states,
		UINT subresource,
		D3D12_RESOURCE_STATES after) {
		if (!cmd || !resource || subresource >= states.size() || states[subresource] == after) {
			return;
		}
		D3D12_RESOURCE_BARRIER barrier = MakeSubresourceTransition(resource, subresource, states[subresource], after);
		cmd->ResourceBarrier(1, &barrier);
		states[subresource] = after;
	}

	void WriteGenerateMipsSrv(ID3D12Resource* texture, UINT mipSlice, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
		D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
		srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srvDesc.Format = texture->GetDesc().Format;
		srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MostDetailedMip = mipSlice;
		srvDesc.Texture2D.MipLevels = 1;
		srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
		GetDirect3DDevice()->CreateShaderResourceView(texture, &srvDesc, handle);
	}

	void WriteGenerateMipsUav(ID3D12Resource* texture, UINT mipSlice, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
		D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc = {};
		uavDesc.Format = texture->GetDesc().Format;
		uavDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
		uavDesc.Texture2D.MipSlice = mipSlice;
		GetDirect3DDevice()->CreateUnorderedAccessView(texture, nullptr, &uavDesc, handle);
	}

	BYTE ClampByteFromFloat(float value) {
		value = (std::max)(0.0f, (std::min)(1.0f, value));
		return static_cast<BYTE>(value * 255.0f + 0.5f);
	}

	float ByteToUnit(BYTE value) {
		return static_cast<float>(value) / 255.0f;
	}

	float SrgbByteToLinear(BYTE value) {
		return std::pow(ByteToUnit(value), 2.2f);
	}

	BYTE LinearToSrgbByte(float value) {
		value = (std::max)(0.0f, (std::min)(1.0f, value));
		return ClampByteFromFloat(std::pow(value, 1.0f / 2.2f));
	}

	CpuTextureMipLevel MakeBaseMipLevel(const ImageData* image) {
		CpuTextureMipLevel level = {};
		level.width = static_cast<UINT>(image->mImageWidth);
		level.height = static_cast<UINT>(image->mImageHeight);
		level.rowPitch = level.width * 4u;
		level.pixels.resize(static_cast<size_t>(level.rowPitch) * static_cast<size_t>(level.height));
		const UINT copyRowBytes = (std::min)(level.rowPitch, static_cast<UINT>(image->mBPR));
		for (UINT y = 0; y < level.height; ++y) {
			memcpy(
				level.pixels.data() + static_cast<size_t>(y) * level.rowPitch,
				image->mPixelData + static_cast<size_t>(y) * image->mBPR,
				copyRowBytes);
		}
		return level;
	}

	void SampleMipTexel(const CpuTextureMipLevel& level, UINT x, UINT y, BYTE outRgba[4]) {
		x = (std::min)(x, level.width - 1u);
		y = (std::min)(y, level.height - 1u);
		const size_t offset = (static_cast<size_t>(y) * level.rowPitch) + static_cast<size_t>(x) * 4u;
		outRgba[0] = level.pixels[offset + 0];
		outRgba[1] = level.pixels[offset + 1];
		outRgba[2] = level.pixels[offset + 2];
		outRgba[3] = level.pixels[offset + 3];
	}

	CpuTextureMipLevel DownsampleMipLevel(const CpuTextureMipLevel& source, TextureMipGenerationMode mipMode) {
		CpuTextureMipLevel level = {};
		level.width = (std::max)(1u, source.width / 2u);
		level.height = (std::max)(1u, source.height / 2u);
		level.rowPitch = level.width * 4u;
		level.pixels.resize(static_cast<size_t>(level.rowPitch) * static_cast<size_t>(level.height));

		for (UINT y = 0; y < level.height; ++y) {
			for (UINT x = 0; x < level.width; ++x) {
				BYTE samples[4][4] = {};
				const UINT sx = x * 2u;
				const UINT sy = y * 2u;
				SampleMipTexel(source, sx, sy, samples[0]);
				SampleMipTexel(source, sx + 1u, sy, samples[1]);
				SampleMipTexel(source, sx, sy + 1u, samples[2]);
				SampleMipTexel(source, sx + 1u, sy + 1u, samples[3]);

				BYTE out[4] = {};
				if (mipMode == TextureMipGenerationMode::SrgbColor) {
					for (int c = 0; c < 3; ++c) {
						const float linear = (SrgbByteToLinear(samples[0][c]) +
							SrgbByteToLinear(samples[1][c]) +
							SrgbByteToLinear(samples[2][c]) +
							SrgbByteToLinear(samples[3][c])) * 0.25f;
						out[c] = LinearToSrgbByte(linear);
					}
					out[3] = ClampByteFromFloat((ByteToUnit(samples[0][3]) +
						ByteToUnit(samples[1][3]) +
						ByteToUnit(samples[2][3]) +
						ByteToUnit(samples[3][3])) * 0.25f);
				}
				else if (mipMode == TextureMipGenerationMode::NormalMap) {
					float nx = 0.0f;
					float ny = 0.0f;
					float nz = 0.0f;
					float alpha = 0.0f;
					for (int sampleIndex = 0; sampleIndex < 4; ++sampleIndex) {
						const BYTE* s = samples[sampleIndex];
						nx += ByteToUnit(s[0]) * 2.0f - 1.0f;
						ny += ByteToUnit(s[1]) * 2.0f - 1.0f;
						nz += ByteToUnit(s[2]) * 2.0f - 1.0f;
						alpha += ByteToUnit(s[3]);
					}
					const float lengthSq = nx * nx + ny * ny + nz * nz;
					if (lengthSq > 0.000001f) {
						const float invLength = 1.0f / std::sqrt(lengthSq);
						nx *= invLength;
						ny *= invLength;
						nz *= invLength;
					}
					else {
						nx = 0.0f;
						ny = 0.0f;
						nz = 1.0f;
					}
					out[0] = ClampByteFromFloat(nx * 0.5f + 0.5f);
					out[1] = ClampByteFromFloat(ny * 0.5f + 0.5f);
					out[2] = ClampByteFromFloat(nz * 0.5f + 0.5f);
					out[3] = ClampByteFromFloat(alpha * 0.25f);
				}
				else {
					for (int c = 0; c < 4; ++c) {
						out[c] = ClampByteFromFloat((ByteToUnit(samples[0][c]) +
							ByteToUnit(samples[1][c]) +
							ByteToUnit(samples[2][c]) +
							ByteToUnit(samples[3][c])) * 0.25f);
					}
				}

				const size_t offset = static_cast<size_t>(y) * level.rowPitch + static_cast<size_t>(x) * 4u;
				level.pixels[offset + 0] = out[0];
				level.pixels[offset + 1] = out[1];
				level.pixels[offset + 2] = out[2];
				level.pixels[offset + 3] = out[3];
			}
		}
		return level;
	}

	std::vector<CpuTextureMipLevel> BuildCpuMipChain(const ImageData* image, TextureMipGenerationMode mipMode) {
		std::vector<CpuTextureMipLevel> mips;
		mips.push_back(MakeBaseMipLevel(image));
		while (mips.back().width > 1u || mips.back().height > 1u) {
			mips.push_back(DownsampleMipLevel(mips.back(), mipMode));
		}
		return mips;
	}
}

ID3D12Resource* CreateTexture2DFromImageData(ID3D12GraphicsCommandList* inCommandList, ImageData* inImageData, DXGI_FORMAT& inFormat) {
	if (!inCommandList || !inImageData || !inImageData->mPixelData) {
		return nullptr;
	}

	D3D12_RESOURCE_DESC imageResourceDesc = {};
	imageResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	imageResourceDesc.Alignment = 0;
	imageResourceDesc.Width = inImageData->mImageWidth;
	imageResourceDesc.Height = inImageData->mImageHeight;
	imageResourceDesc.DepthOrArraySize = 1;
	imageResourceDesc.MipLevels = 1;
	imageResourceDesc.Format = inImageData->mDXGI_FORMAT;
	imageResourceDesc.SampleDesc.Count = 1;
	imageResourceDesc.SampleDesc.Quality = 0;
	imageResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	imageResourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

	ID3D12Resource* texture = nullptr;
	D3D12_HEAP_PROPERTIES textureHeapProperties = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(
		&textureHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&imageResourceDesc,
		D3D12_RESOURCE_STATE_COPY_DEST,
		nullptr,
		IID_PPV_ARGS(&texture));
	if (FAILED(hr)) {
		return nullptr;
	}
	texture->SetName(L"Texture Buffer");

	UINT64 textureUploadBufferSize = 0;
	GetDirect3DDevice()->GetCopyableFootprints(&imageResourceDesc, 0, 1, 0, nullptr, nullptr, nullptr, &textureUploadBufferSize);

	ID3D12Resource* tempBuffer = nullptr;
	D3D12_HEAP_PROPERTIES tempHeapProperties = {};
	tempHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
	tempHeapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	tempHeapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	tempHeapProperties.CreationNodeMask = 1;
	tempHeapProperties.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC tempResourceDesc = {};
	tempResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	tempResourceDesc.Width = textureUploadBufferSize;
	tempResourceDesc.Height = 1;
	tempResourceDesc.DepthOrArraySize = 1;
	tempResourceDesc.MipLevels = 1;
	tempResourceDesc.Format = DXGI_FORMAT_UNKNOWN;
	tempResourceDesc.SampleDesc.Count = 1;
	tempResourceDesc.SampleDesc.Quality = 0;
	tempResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	tempResourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
	hr = GetDirect3DDevice()->CreateCommittedResource(
		&tempHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&tempResourceDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&tempBuffer));
	if (FAILED(hr)) {
		// Release category: pre-submit failure. The texture was never copied or
		// transitioned, so immediate Release is safe here.
		texture->Release();
		return nullptr;
	}
	tempBuffer->SetName(L"Temp Texture Buffer");

	D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout = {};
	UINT rowCount = 0;
	UINT64 rowSizeInBytes = 0;
	UINT64 memorySizeUsed = 0;
	GetDirect3DDevice()->GetCopyableFootprints(&imageResourceDesc, 0, 1, 0, &layout, &rowCount, &rowSizeInBytes, &memorySizeUsed);

	BYTE* tempBufferData = nullptr;
	hr = tempBuffer->Map(0, nullptr, reinterpret_cast<void**>(&tempBufferData));
	if (FAILED(hr) || !tempBufferData) {
		// Release category: pre-submit failure. No command list references these
		// resources until the CopyTextureRegion below is recorded.
		tempBuffer->Release();
		texture->Release();
		return nullptr;
	}
	BYTE* dstRows = tempBufferData + layout.Offset;
	const BYTE* srcRows = inImageData->mPixelData;
	const UINT copyRowBytes = static_cast<UINT>(std::min<UINT64>(rowSizeInBytes, static_cast<UINT64>(inImageData->mBPR)));
	for (UINT y = 0; y < rowCount; ++y) {
		memcpy(dstRows + layout.Footprint.RowPitch * y, srcRows + inImageData->mBPR * y, copyRowBytes);
	}
	tempBuffer->Unmap(0, nullptr);

	D3D12_TEXTURE_COPY_LOCATION dst = {};
	dst.pResource = texture;
	dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	dst.SubresourceIndex = 0;
	D3D12_TEXTURE_COPY_LOCATION src = {};
	src.pResource = tempBuffer;
	src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	src.PlacedFootprint = layout;
	inCommandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

	D3D12_RESOURCE_BARRIER barrier = {};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
	barrier.Transition.pResource = texture;
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	inCommandList->ResourceBarrier(1, &barrier);
	RegisterGpuResource(texture,
		GpuResourceCategory::Texture,
		GpuResourceOwnerKind::FeatureOwned,
		memorySizeUsed,
		"Texture.CreateTexture2DFromImageData",
		L"Texture Buffer");
	RegisterGpuResource(tempBuffer,
		GpuResourceCategory::UploadBuffer,
		GpuResourceOwnerKind::Temporary,
		textureUploadBufferSize,
		"UploadTempBuffer.CreateTexture2DFromImageData",
		L"Temp Texture Buffer");
	UploadManager::RetireUploadResource(tempBuffer, textureUploadBufferSize, "UploadTempBuffer.CreateTexture2DFromImageData");

	inFormat = imageResourceDesc.Format;
	return texture;
}

ID3D12Resource* CreateTexture2DFromImageDataWithGpuMips(ID3D12GraphicsCommandList* inCommandList, ImageData* inImageData, DXGI_FORMAT& inFormat, TextureMipGenerationMode mipMode) {
	if (!inCommandList || !inImageData || !inImageData->mPixelData) {
		return nullptr;
	}
	if (mipMode == TextureMipGenerationMode::None || !CanGenerateGpuMips(inImageData->mDXGI_FORMAT, inImageData)) {
		return nullptr;
	}
	IsekaiSiegeAssetLoadTrace::Mark("ensure_gpu_mip_pipeline");
	if (!EnsureGenerateMipsPipeline()) {
		return nullptr;
	}
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return nullptr;
	}

	const UINT width = static_cast<UINT>(inImageData->mImageWidth);
	const UINT height = static_cast<UINT>(inImageData->mImageHeight);
	const UINT mipCount = CalculateMipCount(width, height);
	if (mipCount <= 1u || mipCount > 15u) {
		return nullptr;
	}

	const UINT descriptorsPerMipDispatch = 2u;
	const UINT descriptorCount = descriptorsPerMipDispatch * (mipCount - 1u);
	IsekaiSiegeAssetLoadTrace::Mark("create_mip_descriptors");
	ID3D12DescriptorHeap* descriptorHeap = CreateDescriptorHeap(
		static_cast<int>(descriptorCount),
		D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
		GpuResourceOwnerKind::Temporary,
		"TextureUpload.GenerateMips.DescriptorHeap",
		L"Texture Upload Generate Mips Descriptor Heap");
	if (!descriptorHeap) {
		return nullptr;
	}

	D3D12_RESOURCE_DESC imageResourceDesc = {};
	imageResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	imageResourceDesc.Alignment = 0;
	imageResourceDesc.Width = width;
	imageResourceDesc.Height = height;
	imageResourceDesc.DepthOrArraySize = 1;
	imageResourceDesc.MipLevels = static_cast<UINT16>(mipCount);
	imageResourceDesc.Format = inImageData->mDXGI_FORMAT;
	imageResourceDesc.SampleDesc.Count = 1;
	imageResourceDesc.SampleDesc.Quality = 0;
	imageResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	imageResourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

	ID3D12Resource* texture = nullptr;
	D3D12_HEAP_PROPERTIES textureHeapProperties = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	IsekaiSiegeAssetLoadTrace::Mark("allocate_default_mip_texture");
	HRESULT hr = device->CreateCommittedResource(
		&textureHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&imageResourceDesc,
		D3D12_RESOURCE_STATE_COPY_DEST,
		nullptr,
		IID_PPV_ARGS(&texture));
	if (FAILED(hr) || !texture) {
		DeferredReleaseAndNull(descriptorHeap, "TextureUpload.GenerateMips.DescriptorHeap.CreateTextureFailed");
		return nullptr;
	}
	texture->SetName(L"Texture Buffer GPU Mipmapped");

	D3D12_PLACED_SUBRESOURCE_FOOTPRINT baseLayout = {};
	UINT baseRowCount = 0;
	UINT64 baseRowSizeInBytes = 0;
	UINT64 textureUploadBufferSize = 0;
	device->GetCopyableFootprints(
		&imageResourceDesc,
		0,
		1,
		0,
		&baseLayout,
		&baseRowCount,
		&baseRowSizeInBytes,
		&textureUploadBufferSize);

	ID3D12Resource* tempBuffer = nullptr;
	D3D12_HEAP_PROPERTIES tempHeapProperties = {};
	tempHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
	tempHeapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	tempHeapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	tempHeapProperties.CreationNodeMask = 1;
	tempHeapProperties.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC tempResourceDesc = {};
	tempResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	tempResourceDesc.Width = textureUploadBufferSize;
	tempResourceDesc.Height = 1;
	tempResourceDesc.DepthOrArraySize = 1;
	tempResourceDesc.MipLevels = 1;
	tempResourceDesc.Format = DXGI_FORMAT_UNKNOWN;
	tempResourceDesc.SampleDesc.Count = 1;
	tempResourceDesc.SampleDesc.Quality = 0;
	tempResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	tempResourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
	IsekaiSiegeAssetLoadTrace::Mark("allocate_staging_mip_texture");
	hr = device->CreateCommittedResource(
		&tempHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&tempResourceDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&tempBuffer));
	if (FAILED(hr) || !tempBuffer) {
		DeferredReleaseAndNull(descriptorHeap, "TextureUpload.GenerateMips.DescriptorHeap.CreateUploadFailed");
		texture->Release();
		return nullptr;
	}
	tempBuffer->SetName(L"Temp Texture GPU Mip Base Buffer");

	BYTE* tempBufferData = nullptr;
	IsekaiSiegeAssetLoadTrace::Mark("map_staging_mip_texture");
	hr = tempBuffer->Map(0, nullptr, reinterpret_cast<void**>(&tempBufferData));
	if (FAILED(hr) || !tempBufferData) {
		tempBuffer->Release();
		DeferredReleaseAndNull(descriptorHeap, "TextureUpload.GenerateMips.DescriptorHeap.MapFailed");
		texture->Release();
		return nullptr;
	}
	BYTE* dstRows = tempBufferData + baseLayout.Offset;
	const BYTE* srcRows = inImageData->mPixelData;
	const UINT copyRows = (std::min)(baseRowCount, static_cast<UINT>(inImageData->mImageHeight));
	const UINT copyRowBytes = static_cast<UINT>((std::min)(baseRowSizeInBytes, static_cast<UINT64>(inImageData->mBPR)));
	for (UINT y = 0; y < copyRows; ++y) {
		memcpy(dstRows + baseLayout.Footprint.RowPitch * y, srcRows + static_cast<size_t>(inImageData->mBPR) * y, copyRowBytes);
	}
	tempBuffer->Unmap(0, nullptr);

	D3D12_TEXTURE_COPY_LOCATION dst = {};
	dst.pResource = texture;
	dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	dst.SubresourceIndex = 0;
	D3D12_TEXTURE_COPY_LOCATION src = {};
	src.pResource = tempBuffer;
	src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	src.PlacedFootprint = baseLayout;
	inCommandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

	std::vector<D3D12_RESOURCE_STATES> subresourceStates(mipCount, D3D12_RESOURCE_STATE_COPY_DEST);
	const UINT descriptorStride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	const D3D12_CPU_DESCRIPTOR_HANDLE cpuDescriptorBase = descriptorHeap->GetCPUDescriptorHandleForHeapStart();
	const D3D12_GPU_DESCRIPTOR_HANDLE gpuDescriptorBase = descriptorHeap->GetGPUDescriptorHandleForHeapStart();

	inCommandList->SetComputeRootSignature(gGenerateMipsRootSignature);
	inCommandList->SetPipelineState(gGenerateMipsPipelineState);
	ID3D12DescriptorHeap* heaps[] = { descriptorHeap };
	inCommandList->SetDescriptorHeaps(_countof(heaps), heaps);

	UINT srcWidth = width;
	UINT srcHeight = height;
	for (UINT mip = 1; mip < mipCount; ++mip) {
		const UINT dstWidth = (std::max)(1u, srcWidth / 2u);
		const UINT dstHeight = (std::max)(1u, srcHeight / 2u);
		TransitionSubresource(inCommandList, texture, subresourceStates, mip - 1u, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		TransitionSubresource(inCommandList, texture, subresourceStates, mip, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

		const UINT descriptorPairIndex = (mip - 1u) * descriptorsPerMipDispatch;
		D3D12_CPU_DESCRIPTOR_HANDLE srvHandle = cpuDescriptorBase;
		srvHandle.ptr += static_cast<SIZE_T>(descriptorPairIndex) * descriptorStride;
		D3D12_CPU_DESCRIPTOR_HANDLE uavHandle = srvHandle;
		uavHandle.ptr += descriptorStride;
		D3D12_GPU_DESCRIPTOR_HANDLE gpuTableHandle = gpuDescriptorBase;
		gpuTableHandle.ptr += static_cast<UINT64>(descriptorPairIndex) * descriptorStride;

		// Each dispatch needs stable descriptors until the command list executes.
		// Reusing one SRV/UAV pair corrupts later mip reads because CPU writes all
		// descriptors before the GPU consumes any of them.
		WriteGenerateMipsSrv(texture, mip - 1u, srvHandle);
		WriteGenerateMipsUav(texture, mip, uavHandle);

		const UINT constants[8] = {
			srcWidth,
			srcHeight,
			dstWidth,
			dstHeight,
			GpuMipMode(mipMode),
			0u,
			0u,
			0u
		};
		inCommandList->SetComputeRoot32BitConstants(0, _countof(constants), constants, 0);
		inCommandList->SetComputeRootDescriptorTable(1, gpuTableHandle);
		inCommandList->Dispatch((dstWidth + 7u) / 8u, (dstHeight + 7u) / 8u, 1u);

		D3D12_RESOURCE_BARRIER uavBarrier = {};
		uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
		uavBarrier.UAV.pResource = texture;
		inCommandList->ResourceBarrier(1, &uavBarrier);

		srcWidth = dstWidth;
		srcHeight = dstHeight;
	}

	const UINT64 mipChainBytes = static_cast<UINT64>(EstimateRgba8MipChainBytes(width, height, mipCount));
	D3D12_RESOURCE_DESC sampledResourceDesc = imageResourceDesc;
	sampledResourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
	ID3D12Resource* sampledTexture = nullptr;
	hr = device->CreateCommittedResource(
		&textureHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&sampledResourceDesc,
		D3D12_RESOURCE_STATE_COPY_DEST,
		nullptr,
		IID_PPV_ARGS(&sampledTexture));
	if (SUCCEEDED(hr) && sampledTexture) {
		sampledTexture->SetName(L"Texture Buffer GPU Mipmapped Sampled");
		for (UINT mip = 0; mip < mipCount; ++mip) {
			TransitionSubresource(inCommandList, texture, subresourceStates, mip, D3D12_RESOURCE_STATE_COPY_SOURCE);
			D3D12_TEXTURE_COPY_LOCATION copySrc = {};
			copySrc.pResource = texture;
			copySrc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
			copySrc.SubresourceIndex = mip;
			D3D12_TEXTURE_COPY_LOCATION copyDst = {};
			copyDst.pResource = sampledTexture;
			copyDst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
			copyDst.SubresourceIndex = mip;
			inCommandList->CopyTextureRegion(&copyDst, 0, 0, 0, &copySrc, nullptr);
		}
		D3D12_RESOURCE_BARRIER sampledBarrier = {};
		sampledBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		sampledBarrier.Transition.pResource = sampledTexture;
		sampledBarrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		sampledBarrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
		sampledBarrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		inCommandList->ResourceBarrier(1, &sampledBarrier);

		RegisterGpuResource(sampledTexture,
			GpuResourceCategory::Texture,
			GpuResourceOwnerKind::FeatureOwned,
			mipChainBytes,
			"Texture.CreateTexture2DFromImageDataWithGpuMips.Sampled",
			L"Texture Buffer GPU Mipmapped Sampled");
		RegisterGpuResource(texture,
			GpuResourceCategory::Texture,
			GpuResourceOwnerKind::Temporary,
			mipChainBytes,
			"Texture.CreateTexture2DFromImageDataWithGpuMips.Working",
			L"Texture Buffer GPU Mipmapped Working");
		ReleaseD3D12ObjectAfterGpuIdle(texture, "TextureUpload.GenerateMips.WorkingTexture");
		texture = sampledTexture;
	}
	else {
		printf("[TextureUpload] Generate mips sampled texture create failed hr=0x%08X; returning UAV-capable texture fallback.\n", static_cast<unsigned int>(hr));
		for (UINT mip = 0; mip < mipCount; ++mip) {
			TransitionSubresource(inCommandList, texture, subresourceStates, mip, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		}
		RegisterGpuResource(texture,
			GpuResourceCategory::Texture,
			GpuResourceOwnerKind::FeatureOwned,
			mipChainBytes,
			"Texture.CreateTexture2DFromImageDataWithGpuMips",
			L"Texture Buffer GPU Mipmapped");
	}
	RegisterGpuResource(tempBuffer,
		GpuResourceCategory::UploadBuffer,
		GpuResourceOwnerKind::Temporary,
		textureUploadBufferSize,
		"UploadTempBuffer.CreateTexture2DFromImageDataWithGpuMips",
		L"Temp Texture GPU Mip Base Buffer");
	UploadManager::RetireUploadResource(tempBuffer, textureUploadBufferSize, "UploadTempBuffer.CreateTexture2DFromImageDataWithGpuMips");
	ReleaseD3D12ObjectAfterGpuIdle(descriptorHeap, "TextureUpload.GenerateMips.DescriptorHeap");

	inFormat = imageResourceDesc.Format;
	return texture;
}

void ShutdownTextureUploadComputeResources() {
	DeferredReleaseAndNull(gGenerateMipsPipelineState, "TextureUpload.GenerateMips.PSO");
	DeferredReleaseAndNull(gGenerateMipsRootSignature, "TextureUpload.GenerateMips.RootSignature");
}

ID3D12Resource* CreateTexture2DFromImageDataWithMips(ID3D12GraphicsCommandList* inCommandList, ImageData* inImageData, DXGI_FORMAT& inFormat, TextureMipGenerationMode mipMode) {
	if (!inCommandList || !inImageData || !inImageData->mPixelData) {
		return nullptr;
	}
	if (mipMode == TextureMipGenerationMode::None || !CanGenerateCpuMips(inImageData->mDXGI_FORMAT, inImageData)) {
		return CreateTexture2DFromImageData(inCommandList, inImageData, inFormat);
	}

	std::vector<CpuTextureMipLevel> mips = BuildCpuMipChain(inImageData, mipMode);
	if (mips.empty()) {
		return CreateTexture2DFromImageData(inCommandList, inImageData, inFormat);
	}

	D3D12_RESOURCE_DESC imageResourceDesc = {};
	imageResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	imageResourceDesc.Alignment = 0;
	imageResourceDesc.Width = inImageData->mImageWidth;
	imageResourceDesc.Height = inImageData->mImageHeight;
	imageResourceDesc.DepthOrArraySize = 1;
	imageResourceDesc.MipLevels = static_cast<UINT16>(mips.size());
	imageResourceDesc.Format = inImageData->mDXGI_FORMAT;
	imageResourceDesc.SampleDesc.Count = 1;
	imageResourceDesc.SampleDesc.Quality = 0;
	imageResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	imageResourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

	ID3D12Resource* texture = nullptr;
	D3D12_HEAP_PROPERTIES textureHeapProperties = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	HRESULT hr = GetDirect3DDevice()->CreateCommittedResource(
		&textureHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&imageResourceDesc,
		D3D12_RESOURCE_STATE_COPY_DEST,
		nullptr,
		IID_PPV_ARGS(&texture));
	if (FAILED(hr)) {
		return nullptr;
	}
	texture->SetName(L"Texture Buffer Mipmapped");

	const UINT mipCount = static_cast<UINT>(mips.size());
	std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layouts(mipCount);
	std::vector<UINT> rowCounts(mipCount);
	std::vector<UINT64> rowSizesInBytes(mipCount);
	UINT64 textureUploadBufferSize = 0;
	GetDirect3DDevice()->GetCopyableFootprints(
		&imageResourceDesc,
		0,
		mipCount,
		0,
		layouts.data(),
		rowCounts.data(),
		rowSizesInBytes.data(),
		&textureUploadBufferSize);

	ID3D12Resource* tempBuffer = nullptr;
	D3D12_HEAP_PROPERTIES tempHeapProperties = {};
	tempHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
	tempHeapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	tempHeapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	tempHeapProperties.CreationNodeMask = 1;
	tempHeapProperties.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC tempResourceDesc = {};
	tempResourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	tempResourceDesc.Width = textureUploadBufferSize;
	tempResourceDesc.Height = 1;
	tempResourceDesc.DepthOrArraySize = 1;
	tempResourceDesc.MipLevels = 1;
	tempResourceDesc.Format = DXGI_FORMAT_UNKNOWN;
	tempResourceDesc.SampleDesc.Count = 1;
	tempResourceDesc.SampleDesc.Quality = 0;
	tempResourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	tempResourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
	hr = GetDirect3DDevice()->CreateCommittedResource(
		&tempHeapProperties,
		D3D12_HEAP_FLAG_NONE,
		&tempResourceDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&tempBuffer));
	if (FAILED(hr)) {
		texture->Release();
		return nullptr;
	}
	tempBuffer->SetName(L"Temp Texture Mip Buffer");

	BYTE* tempBufferData = nullptr;
	hr = tempBuffer->Map(0, nullptr, reinterpret_cast<void**>(&tempBufferData));
	if (FAILED(hr) || !tempBufferData) {
		tempBuffer->Release();
		texture->Release();
		return nullptr;
	}
	for (UINT mip = 0; mip < mipCount; ++mip) {
		const CpuTextureMipLevel& sourceMip = mips[mip];
		BYTE* dstRows = tempBufferData + layouts[mip].Offset;
		const BYTE* srcRows = sourceMip.pixels.data();
		const UINT copyRows = (std::min)(rowCounts[mip], sourceMip.height);
		const UINT copyRowBytes = static_cast<UINT>((std::min)(rowSizesInBytes[mip], static_cast<UINT64>(sourceMip.rowPitch)));
		for (UINT y = 0; y < copyRows; ++y) {
			memcpy(dstRows + layouts[mip].Footprint.RowPitch * y, srcRows + sourceMip.rowPitch * y, copyRowBytes);
		}
	}
	tempBuffer->Unmap(0, nullptr);

	for (UINT mip = 0; mip < mipCount; ++mip) {
		D3D12_TEXTURE_COPY_LOCATION dst = {};
		dst.pResource = texture;
		dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		dst.SubresourceIndex = mip;
		D3D12_TEXTURE_COPY_LOCATION src = {};
		src.pResource = tempBuffer;
		src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		src.PlacedFootprint = layouts[mip];
		inCommandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
	}

	D3D12_RESOURCE_BARRIER barrier = {};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
	barrier.Transition.pResource = texture;
	barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
	barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	inCommandList->ResourceBarrier(1, &barrier);

	RegisterGpuResource(texture,
		GpuResourceCategory::Texture,
		GpuResourceOwnerKind::FeatureOwned,
		textureUploadBufferSize,
		"Texture.CreateTexture2DFromImageDataWithMips",
		L"Texture Buffer Mipmapped");
	RegisterGpuResource(tempBuffer,
		GpuResourceCategory::UploadBuffer,
		GpuResourceOwnerKind::Temporary,
		textureUploadBufferSize,
		"UploadTempBuffer.CreateTexture2DFromImageDataWithMips",
		L"Temp Texture Mip Buffer");
	UploadManager::RetireUploadResource(tempBuffer, textureUploadBufferSize, "UploadTempBuffer.CreateTexture2DFromImageDataWithMips");

	inFormat = imageResourceDesc.Format;
	return texture;
}

ID3D12Resource* CreateTexture2DFromMemory(ID3D12GraphicsCommandList* inCommandList, const void* inData, int inDataLen, DXGI_FORMAT& inFormat) {
	ImageData* imageData = LoadImageDataFromMemory(inData, inDataLen);
	if (!imageData) {
		return nullptr;
	}
	ID3D12Resource* texture = CreateTexture2DFromImageData(inCommandList, imageData, inFormat);
	free(imageData->mPixelData);
	delete imageData;
	return texture;
}
