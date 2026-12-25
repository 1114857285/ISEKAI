/*
Interview Review Notes
EN: Small shared D3D12 compute-buffer helpers. Adds reusable D17 utilities
without disturbing existing feature-owned compute passes.
Focus: compute buffer utilities.
*/

#pragma once

#include "GpuResourceManager.h"

#include <d3d12.h>
#include <cstdint>

void D3D12WriteStructuredBufferSrv(
	ID3D12Resource* resource,
	uint32_t elementCount,
	uint32_t stride,
	D3D12_CPU_DESCRIPTOR_HANDLE handle);

void D3D12WriteStructuredBufferUav(
	ID3D12Resource* resource,
	uint32_t elementCount,
	uint32_t stride,
	D3D12_CPU_DESCRIPTOR_HANDLE handle);

ID3D12Resource* D3D12CreateDefaultBuffer(
	uint64_t byteSize,
	D3D12_RESOURCE_FLAGS flags,
	D3D12_RESOURCE_STATES initialState,
	GpuResourceOwnerKind owner,
	const char* tag,
	const wchar_t* debugName);

ID3D12Resource* D3D12CreateReadbackBuffer(
	uint64_t byteSize,
	GpuResourceOwnerKind owner,
	const char* tag,
	const wchar_t* debugName);

ID3D12Resource* D3D12CreateUploadBufferFromData(
	const void* data,
	uint64_t byteSize,
	GpuResourceOwnerKind owner,
	const char* tag,
	const wchar_t* debugName);

D3D12_RESOURCE_BARRIER D3D12MakeUavBarrier(ID3D12Resource* resource);
