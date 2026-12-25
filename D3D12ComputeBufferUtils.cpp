/*
Interview Review Notes
EN: Small shared D3D12 compute-buffer helpers. Reduces descriptor and buffer
creation duplication for D17.
Focus: compute buffer utilities.
*/

#include "D3D12ComputeBufferUtils.h"

#include "Direct3D12.h"

#include <cstring>

void D3D12WriteStructuredBufferSrv(
	ID3D12Resource* resource,
	uint32_t elementCount,
	uint32_t stride,
	D3D12_CPU_DESCRIPTOR_HANDLE handle) {
	D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};
	desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
	desc.Buffer.FirstElement = 0;
	desc.Buffer.NumElements = elementCount;
	desc.Buffer.StructureByteStride = stride;
	desc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
	GetDirect3DDevice()->CreateShaderResourceView(resource, &desc, handle);
}

void D3D12WriteStructuredBufferUav(
	ID3D12Resource* resource,
	uint32_t elementCount,
	uint32_t stride,
	D3D12_CPU_DESCRIPTOR_HANDLE handle) {
	D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {};
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
	desc.Buffer.FirstElement = 0;
	desc.Buffer.NumElements = elementCount;
	desc.Buffer.StructureByteStride = stride;
	desc.Buffer.CounterOffsetInBytes = 0;
	desc.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_NONE;
	GetDirect3DDevice()->CreateUnorderedAccessView(resource, nullptr, &desc, handle);
}

ID3D12Resource* D3D12CreateDefaultBuffer(
	uint64_t byteSize,
	D3D12_RESOURCE_FLAGS flags,
	D3D12_RESOURCE_STATES initialState,
	GpuResourceOwnerKind owner,
	const char* tag,
	const wchar_t* debugName) {
	if (byteSize == 0 || IsDirect3DDeviceRemoved()) {
		return nullptr;
	}
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return nullptr;
	}
	D3D12_RESOURCE_DESC bufferDesc = {};
	bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	bufferDesc.Width = byteSize;
	bufferDesc.Height = 1;
	bufferDesc.DepthOrArraySize = 1;
	bufferDesc.MipLevels = 1;
	bufferDesc.Format = DXGI_FORMAT_UNKNOWN;
	bufferDesc.SampleDesc.Count = 1;
	bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	bufferDesc.Flags = flags;

	ID3D12Resource* resource = nullptr;
	D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	const HRESULT hr = device->CreateCommittedResource(
		&heap,
		D3D12_HEAP_FLAG_NONE,
		&bufferDesc,
		initialState,
		nullptr,
		IID_PPV_ARGS(&resource));
	if (FAILED(hr) || !resource) {
		return nullptr;
	}
	if (debugName) {
		resource->SetName(debugName);
	}
	RegisterGpuResource(resource,
		GpuResourceCategory::Buffer,
		owner,
		byteSize,
		tag ? tag : "D3D12Compute.DefaultBuffer",
		debugName ? debugName : L"D3D12 Compute Default Buffer");
	return resource;
}

ID3D12Resource* D3D12CreateReadbackBuffer(
	uint64_t byteSize,
	GpuResourceOwnerKind owner,
	const char* tag,
	const wchar_t* debugName) {
	if (byteSize == 0 || IsDirect3DDeviceRemoved()) {
		return nullptr;
	}
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return nullptr;
	}
	D3D12_RESOURCE_DESC bufferDesc = {};
	bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	bufferDesc.Width = byteSize;
	bufferDesc.Height = 1;
	bufferDesc.DepthOrArraySize = 1;
	bufferDesc.MipLevels = 1;
	bufferDesc.Format = DXGI_FORMAT_UNKNOWN;
	bufferDesc.SampleDesc.Count = 1;
	bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	bufferDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

	ID3D12Resource* resource = nullptr;
	D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_READBACK);
	const HRESULT hr = device->CreateCommittedResource(
		&heap,
		D3D12_HEAP_FLAG_NONE,
		&bufferDesc,
		D3D12_RESOURCE_STATE_COPY_DEST,
		nullptr,
		IID_PPV_ARGS(&resource));
	if (FAILED(hr) || !resource) {
		return nullptr;
	}
	if (debugName) {
		resource->SetName(debugName);
	}
	RegisterGpuResource(resource,
		GpuResourceCategory::Buffer,
		owner,
		byteSize,
		tag ? tag : "D3D12Compute.ReadbackBuffer",
		debugName ? debugName : L"D3D12 Compute Readback Buffer");
	return resource;
}

ID3D12Resource* D3D12CreateUploadBufferFromData(
	const void* data,
	uint64_t byteSize,
	GpuResourceOwnerKind owner,
	const char* tag,
	const wchar_t* debugName) {
	if (!data || byteSize == 0 || IsDirect3DDeviceRemoved()) {
		return nullptr;
	}
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return nullptr;
	}
	D3D12_RESOURCE_DESC bufferDesc = {};
	bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	bufferDesc.Width = byteSize;
	bufferDesc.Height = 1;
	bufferDesc.DepthOrArraySize = 1;
	bufferDesc.MipLevels = 1;
	bufferDesc.Format = DXGI_FORMAT_UNKNOWN;
	bufferDesc.SampleDesc.Count = 1;
	bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	bufferDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

	ID3D12Resource* resource = nullptr;
	D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
	HRESULT hr = device->CreateCommittedResource(
		&heap,
		D3D12_HEAP_FLAG_NONE,
		&bufferDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&resource));
	if (FAILED(hr) || !resource) {
		return nullptr;
	}
	if (debugName) {
		resource->SetName(debugName);
	}
	void* mapped = nullptr;
	hr = resource->Map(0, nullptr, &mapped);
	if (FAILED(hr) || !mapped) {
		resource->Release();
		return nullptr;
	}
	std::memcpy(mapped, data, static_cast<size_t>(byteSize));
	resource->Unmap(0, nullptr);
	RegisterGpuResource(resource,
		GpuResourceCategory::UploadBuffer,
		owner,
		byteSize,
		tag ? tag : "D3D12Compute.UploadBuffer",
		debugName ? debugName : L"D3D12 Compute Upload Buffer");
	return resource;
}

D3D12_RESOURCE_BARRIER D3D12MakeUavBarrier(ID3D12Resource* resource) {
	D3D12_RESOURCE_BARRIER barrier = {};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
	barrier.UAV.pResource = resource;
	return barrier;
}
