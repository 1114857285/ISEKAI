/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"
#include <DirectXMath.h>

class Camera;
struct ShadowFrameConstants;

struct RenderCommandStateCache {
	ID3D12PipelineState* pipelineState = nullptr;
	ID3D12RootSignature* rootSignature = nullptr;
	ID3D12DescriptorHeap* descriptorHeap = nullptr;
	D3D12_PRIMITIVE_TOPOLOGY primitiveTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	D3D12_GPU_VIRTUAL_ADDRESS rootCbv[8] = {};
	D3D12_GPU_VIRTUAL_ADDRESS rootSrv[8] = {};
	D3D12_GPU_DESCRIPTOR_HANDLE rootTable[8] = {};
	unsigned long long skippedPipelineState = 0;
	unsigned long long skippedRootSignature = 0;
	unsigned long long skippedDescriptorHeap = 0;
	unsigned long long skippedPrimitiveTopology = 0;
	unsigned long long skippedRootCbv = 0;
	unsigned long long skippedRootTable = 0;
	unsigned long long setPipelineState = 0;
	unsigned long long setRootSignature = 0;
	unsigned long long setDescriptorHeap = 0;
	unsigned long long setPrimitiveTopology = 0;
	unsigned long long setRootCbv = 0;
	unsigned long long setRootTable = 0;

	void Reset() {
		pipelineState = nullptr;
		rootSignature = nullptr;
		descriptorHeap = nullptr;
		primitiveTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
		for (int i = 0; i < 8; ++i) {
			rootCbv[i] = 0;
			rootSrv[i] = 0;
			rootTable[i].ptr = 0;
		}
	}

	void SetPipelineState(ID3D12GraphicsCommandList* cmd, ID3D12PipelineState* value) {
		if (pipelineState == value) {
			++skippedPipelineState;
			return;
		}
		pipelineState = value;
		++setPipelineState;
		cmd->SetPipelineState(value);
	}

	void SetRootSignature(ID3D12GraphicsCommandList* cmd, ID3D12RootSignature* value) {
		if (rootSignature == value) {
			++skippedRootSignature;
			return;
		}
		rootSignature = value;
		for (int i = 0; i < 8; ++i) {
			rootCbv[i] = 0;
			rootSrv[i] = 0;
			rootTable[i].ptr = 0;
		}
		++setRootSignature;
		cmd->SetGraphicsRootSignature(value);
	}

	void SetDescriptorHeap(ID3D12GraphicsCommandList* cmd, ID3D12DescriptorHeap* value) {
		if (descriptorHeap == value) {
			++skippedDescriptorHeap;
			return;
		}
		descriptorHeap = value;
		for (int i = 0; i < 8; ++i) {
			rootTable[i].ptr = 0;
		}
		++setDescriptorHeap;
		ID3D12DescriptorHeap* descriptorHeaps[] = { value };
		cmd->SetDescriptorHeaps(_countof(descriptorHeaps), descriptorHeaps);
	}

	void SetPrimitiveTopology(ID3D12GraphicsCommandList* cmd, D3D12_PRIMITIVE_TOPOLOGY value) {
		if (primitiveTopology == value) {
			++skippedPrimitiveTopology;
			return;
		}
		primitiveTopology = value;
		++setPrimitiveTopology;
		cmd->IASetPrimitiveTopology(value);
	}

	void SetRootConstantBufferView(ID3D12GraphicsCommandList* cmd, UINT rootIndex, D3D12_GPU_VIRTUAL_ADDRESS value) {
		if (rootIndex < _countof(rootCbv) && rootCbv[rootIndex] == value) {
			++skippedRootCbv;
			return;
		}
		if (rootIndex < _countof(rootCbv)) {
			rootCbv[rootIndex] = value;
		}
		++setRootCbv;
		cmd->SetGraphicsRootConstantBufferView(rootIndex, value);
	}

	void SetRootDescriptorTable(ID3D12GraphicsCommandList* cmd, UINT rootIndex, D3D12_GPU_DESCRIPTOR_HANDLE value) {
		if (rootIndex < _countof(rootTable) && rootTable[rootIndex].ptr == value.ptr) {
			++skippedRootTable;
			return;
		}
		if (rootIndex < _countof(rootTable)) {
			rootTable[rootIndex] = value;
		}
		++setRootTable;
		cmd->SetGraphicsRootDescriptorTable(rootIndex, value);
	}

	void SetRootShaderResourceView(ID3D12GraphicsCommandList* cmd, UINT rootIndex, D3D12_GPU_VIRTUAL_ADDRESS value) {
		if (rootIndex < _countof(rootSrv) && rootSrv[rootIndex] == value) {
			++skippedRootCbv;
			return;
		}
		if (rootIndex < _countof(rootSrv)) {
			rootSrv[rootIndex] = value;
		}
		++setRootCbv;
		cmd->SetGraphicsRootShaderResourceView(rootIndex, value);
	}
};

struct RenderFrameContext {
	static constexpr unsigned int kMaxPointLights = 16;

	ID3D12GraphicsCommandList* cmd = nullptr;
	const DirectX::XMMATRIX* projection = nullptr;
	const Camera* camera = nullptr;
	DirectX::XMFLOAT4 cameraPosition = {};
	DXGI_FORMAT colorFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT depthFormat = DXGI_FORMAT_UNKNOWN;
	D3D12_CPU_DESCRIPTOR_HANDLE colorRtv = {};
	D3D12_CPU_DESCRIPTOR_HANDLE depthDsv = {};
	// Opaque-only MRT: actual AO-eligible indirect diffuse lighting. Transparent
	// and fullscreen consumers must clear all three fields, never reuse this RT.
	ID3D12Resource* indirectResource = nullptr;
	D3D12_CPU_DESCRIPTOR_HANDLE indirectRtv = {};
	DXGI_FORMAT indirectFormat = DXGI_FORMAT_UNKNOWN;
	ID3D12Resource* sceneDepthResource = nullptr;
	float deltaTime = 0.0f;
	RenderCommandStateCache* commandStateCache = nullptr;
	// Large-map god-view scenes keep the complete world submission alive even
	// when the camera looks away; individual renderers must honor this policy.
	bool mainViewFrustumCullingEnabled = true;
	bool shadowsEnabled = false;
	ID3D12Resource* shadowMap = nullptr;
	D3D12_GPU_VIRTUAL_ADDRESS shadowFrameConstants = 0;
	const ShadowFrameConstants* shadowFrameConstantsCpu = nullptr;
	DirectX::XMFLOAT4 environmentLightingParams = { 1.0f, 1.0f, 0.85f, 0.65f };
	float gltfDirectionalKeyScale = 1.0f; // Stage-local override; does not change ordinary glTF lighting.
	DirectX::XMFLOAT4 reflectionProbeCenter = { 0.0f, 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 reflectionProbeExtents = { 1.0f, 1.0f, 1.0f, 0.0f };
	bool fixtureShadowRequested[kMaxPointLights] = {};
	D3D12_GPU_VIRTUAL_ADDRESS fixtureDxrTlas = 0;
	uint32_t fixtureDxrLightIndex = UINT32_MAX;
	DirectX::XMFLOAT4 fixtureRoomMin[kMaxPointLights] = {};
	DirectX::XMFLOAT4 fixtureRoomMax[kMaxPointLights] = {};
	DirectX::XMFLOAT4 fixtureBlockerMin[kMaxPointLights * 24] = {};
	DirectX::XMFLOAT4 fixtureBlockerMax[kMaxPointLights * 24] = {};
	// SDK-derived architectural first bounce, 8 probes x 6 directions/light.
	DirectX::XMFLOAT4 fixtureBounce[kMaxPointLights * 48] = {};
	// Exact receiver union; first min.w carries the count (0 = legacy room box).
	DirectX::XMFLOAT4 fixtureReceiverMin[kMaxPointLights * 16] = {};
	DirectX::XMFLOAT4 fixtureReceiverMax[kMaxPointLights * 16] = {};
	DirectX::XMFLOAT4 pointLightPositionRadius[kMaxPointLights] = {};
	DirectX::XMFLOAT4 pointLightColorIntensity[kMaxPointLights] = {};
	DirectX::XMFLOAT4 pointLightParams = { 0.0f, 1.0f, 0.0f, 0.0f }; // x=count, y=global intensity scale, z=enabled.
	ID3D12Resource* gbufferAlbedo = nullptr;
	ID3D12Resource* gbufferNormalRoughness = nullptr;
	ID3D12Resource* gbufferMaterial = nullptr;
	ID3D12Resource* gbufferObjectId = nullptr;
	ID3D12Resource* gbufferMaterialId = nullptr;
	DirectX::XMFLOAT4 gbufferParams = { 0.0f, 0.0f, 0.0f, 0.0f }; // x=enabled, y=width, z=height.
	ID3D12Resource* ssaoTexture = nullptr;
	DXGI_FORMAT ssaoFormat = DXGI_FORMAT_UNKNOWN;
};
