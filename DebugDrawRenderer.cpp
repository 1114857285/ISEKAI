/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "DebugDrawRenderer.h"

#include "Camera.h"
#include "RenderFrameContext.h"
#include "UploadManager.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

using namespace DirectX;

namespace {
	struct DebugDrawConstants {
		XMFLOAT4X4 projection = {};
		XMFLOAT4X4 view = {};
	};

	D3D12_BLEND_DESC MakeAlphaBlendDesc() {
		D3D12_BLEND_DESC blend = {};
		blend.AlphaToCoverageEnable = FALSE;
		blend.IndependentBlendEnable = FALSE;
		D3D12_RENDER_TARGET_BLEND_DESC rt = {};
		rt.BlendEnable = TRUE;
		rt.LogicOpEnable = FALSE;
		rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		rt.BlendOp = D3D12_BLEND_OP_ADD;
		rt.SrcBlendAlpha = D3D12_BLEND_ONE;
		rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
		rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		rt.LogicOp = D3D12_LOGIC_OP_NOOP;
		rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		for (int i = 0; i < 8; ++i) {
			blend.RenderTarget[i] = rt;
		}
		return blend;
	}

	D3D12_RASTERIZER_DESC MakeRasterizerDesc() {
		D3D12_RASTERIZER_DESC raster = {};
		raster.FillMode = D3D12_FILL_MODE_SOLID;
		raster.CullMode = D3D12_CULL_MODE_NONE;
		raster.FrontCounterClockwise = FALSE;
		raster.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
		raster.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
		raster.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
		raster.DepthClipEnable = TRUE;
		raster.MultisampleEnable = FALSE;
		raster.AntialiasedLineEnable = FALSE;
		raster.ForcedSampleCount = 0;
		raster.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
		return raster;
	}

	D3D12_DEPTH_STENCIL_DESC MakeDepthStencilDesc(bool depthEnable) {
		D3D12_DEPTH_STENCIL_DESC depth = {};
		depth.DepthEnable = depthEnable ? TRUE : FALSE;
		depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		depth.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
		depth.StencilEnable = FALSE;
		depth.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
		depth.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
		return depth;
	}

	ID3D12RootSignature* CreateDebugDrawRootSignature() {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return nullptr;
		}
		D3D12_ROOT_PARAMETER rootParameter = {};
		rootParameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		rootParameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
		rootParameter.Descriptor.ShaderRegister = 0;
		rootParameter.Descriptor.RegisterSpace = 0;

		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = 1;
		desc.pParameters = &rootParameter;
		desc.NumStaticSamplers = 0;
		desc.pStaticSamplers = nullptr;
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		ID3DBlob* signature = nullptr;
		ID3DBlob* error = nullptr;
		HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
		if (FAILED(hr)) {
			if (error) {
				printf("[DebugDraw] Root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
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
			printf("[DebugDraw] Root signature create failed: 0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(rootSignature,
			GpuResourceCategory::GlobalObject,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"DebugDraw.RootSignature");
		return rootSignature;
	}

	ID3D12PipelineState* CreateDebugDrawPso(
		ID3D12RootSignature* rootSignature,
		GPUProgram* program,
		DXGI_FORMAT colorFormat,
		DXGI_FORMAT depthFormat,
		bool depthEnable) {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device || !rootSignature || !program) {
			return nullptr;
		}
		D3D12_INPUT_ELEMENT_DESC inputElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(DebugDrawLineVertex, position), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(DebugDrawLineVertex, color), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
		};

		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
		desc.pRootSignature = rootSignature;
		desc.VS = program->mVertexShader;
		desc.PS = program->mFragmentShader;
		desc.BlendState = MakeAlphaBlendDesc();
		desc.SampleMask = UINT_MAX;
		desc.RasterizerState = MakeRasterizerDesc();
		desc.DepthStencilState = MakeDepthStencilDesc(depthEnable);
		desc.InputLayout = { inputElements, _countof(inputElements) };
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
		desc.NumRenderTargets = 1;
		desc.RTVFormats[0] = colorFormat == DXGI_FORMAT_UNKNOWN ? GetBackBufferFormat() : colorFormat;
		desc.DSVFormat = depthFormat == DXGI_FORMAT_UNKNOWN ? GetDepthStencilFormat() : depthFormat;
		desc.SampleDesc.Count = 1;

		ID3D12PipelineState* pso = nullptr;
		const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
		if (FAILED(hr)) {
			printf("[DebugDraw] PSO create failed depth=%d hr=0x%08X\n", depthEnable ? 1 : 0, static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(pso,
			GpuResourceCategory::PipelineState,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			depthEnable ? "DebugDraw.DepthPso" : "DebugDraw.XRayPso",
			0);
		return pso;
	}
}

bool DebugDrawRenderer::Init() {
	if (mRootSignature) {
		return true;
	}
	mRootSignature = CreateDebugDrawRootSignature();
	return mRootSignature != nullptr;
}

void DebugDrawRenderer::Draw(const RenderFrameContext& ctx, const DebugDrawSystem& debugDraw, const DebugDrawSettings& settings) {
    mLastStats.submittedVertexCount = 0;
    mLastStats.submittedSpatialSemanticLineCount = 0;
	mLastStats.enabled = settings.enabled;
	mLastStats.commandCount = debugDraw.GetCommandCount();
	mLastStats.lineCount = debugDraw.GetLineCount();
	mLastStats.vertexCount = debugDraw.GetLineCount() * 2;
	mLastStats.vertexBufferBytes = mVertexBufferBytes;
	mLastStats.categoryMask = settings.categoryMask;
	mLastStats.bufferGrew = false;
	mLastStats.overflowed = false;

	if (!settings.enabled || !ctx.cmd || !ctx.projection || !ctx.camera || debugDraw.GetLines().empty()) {
		return;
	}
	if (!Init()) {
		return;
	}
	if (!EnsurePipelineState(ctx.colorFormat, ctx.depthFormat)) {
		return;
	}

	mDepthVertices.clear();
	mXRayVertices.clear();
	mCombinedVertices.clear();
	mDepthVertices.reserve(debugDraw.GetLineCount() * 2);
	mXRayVertices.reserve(debugDraw.GetLineCount() * 2);
	for (const DebugDrawLine& line : debugDraw.GetLines()) {
		std::vector<DebugDrawLineVertex>& target =
			(line.depthMode == DebugDrawDepthMode::DepthTest && settings.depthTest) ? mDepthVertices : mXRayVertices;
		target.push_back(line.a);
		target.push_back(line.b);
	}

	const size_t depthStartVertex = 0;
	const size_t depthVertexCount = mDepthVertices.size();
	const size_t xrayStartVertex = depthVertexCount;
	const size_t xrayVertexCount = mXRayVertices.size();
	mCombinedVertices.reserve(depthVertexCount + xrayVertexCount);
	mCombinedVertices.insert(mCombinedVertices.end(), mDepthVertices.begin(), mDepthVertices.end());
	mCombinedVertices.insert(mCombinedVertices.end(), mXRayVertices.begin(), mXRayVertices.end());
	if (mCombinedVertices.size() > UINT_MAX / sizeof(DebugDrawLineVertex)) {
		mLastStats.overflowed = true;
		return;
	}
	const UINT vertexBytes = static_cast<UINT>(mCombinedVertices.size() * sizeof(DebugDrawLineVertex));
	const auto vertices = UploadManager::AllocateTransient(vertexBytes, 16);
	if (!vertices) {
		mLastStats.overflowed = true;
		return;
	}
	memcpy(vertices.cpuAddress, mCombinedVertices.data(), vertexBytes);
	const D3D12_VERTEX_BUFFER_VIEW vertexView{vertices.gpuAddress, vertexBytes, sizeof(DebugDrawLineVertex)};

	DebugDrawConstants constants = {};
	XMStoreFloat4x4(&constants.projection, *ctx.projection);
	XMStoreFloat4x4(&constants.view, ctx.camera->mViewMatrix);
	const auto constantsAddress = UploadManager::UploadTransientConstants(&constants, sizeof(constants));
	if (!constantsAddress) {
		mLastStats.overflowed = true;
		return;
	}
	mLastStats.bufferGrew = vertexBytes > mVertexBufferBytes;
	mVertexBufferBytes = vertexBytes;

	const bool hasDepthTarget = ctx.depthDsv.ptr != 0 && settings.depthTest;
	if (ctx.colorRtv.ptr != 0) {
		D3D12_CPU_DESCRIPTOR_HANDLE* depthHandle = hasDepthTarget ? const_cast<D3D12_CPU_DESCRIPTOR_HANDLE*>(&ctx.depthDsv) : nullptr;
		ctx.cmd->OMSetRenderTargets(1, &ctx.colorRtv, FALSE, depthHandle);
	}

	if (depthVertexCount > 0) {
		DrawVertexRange(ctx, vertexView, constantsAddress, depthStartVertex, depthVertexCount,
			hasDepthTarget ? DebugDrawDepthMode::DepthTest : DebugDrawDepthMode::XRay, hasDepthTarget);
	}
	if (xrayVertexCount > 0) {
		DrawVertexRange(ctx, vertexView, constantsAddress, xrayStartVertex, xrayVertexCount, DebugDrawDepthMode::XRay, false);
	}
    if (mLastStats.submittedVertexCount == mCombinedVertices.size()) {
        for (const DebugDrawLine& line : debugDraw.GetLines()) {
            if (line.category == DebugDrawCategory::SpatialSemantics) ++mLastStats.submittedSpatialSemanticLineCount;
        }
    }
	mLastStats.vertexBufferBytes = mVertexBufferBytes;
}

void DebugDrawRenderer::Shutdown() {
	ReleasePipelineState();
	DeferredReleaseAndNull(mRootSignature, "DebugDraw.RootSignature");
	mVertexBufferBytes = 0;
	mDepthVertices.clear();
	mXRayVertices.clear();
	mCombinedVertices.clear();
	mLastStats = {};
}

bool DebugDrawRenderer::EnsurePipelineState(DXGI_FORMAT colorFormat, DXGI_FORMAT depthFormat) {
	if (mDepthPso && mXRayPso && mPsoColorFormat == colorFormat && mPsoDepthFormat == depthFormat) {
		return true;
	}
	ReleasePipelineState();
	GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/debug_draw_vs.hlsl", L"Res/debug_draw_ps.hlsl");
	if (!program) {
		return false;
	}
	mDepthPso = CreateDebugDrawPso(mRootSignature, program, colorFormat, depthFormat, true);
	mXRayPso = CreateDebugDrawPso(mRootSignature, program, colorFormat, depthFormat, false);
	mPsoColorFormat = colorFormat;
	mPsoDepthFormat = depthFormat;
	return mDepthPso && mXRayPso;
}

bool DebugDrawRenderer::DrawVertexRange(const RenderFrameContext& ctx,
	const D3D12_VERTEX_BUFFER_VIEW& vertexView,
	D3D12_GPU_VIRTUAL_ADDRESS constantsAddress,
	size_t startVertex,
	size_t vertexCount,
	DebugDrawDepthMode mode,
	bool useDepth) {
	if (vertexCount == 0) {
		return false;
	}
	ID3D12PipelineState* pso = (mode == DebugDrawDepthMode::DepthTest && useDepth) ? mDepthPso : mXRayPso;
	if (!pso) {
		return false;
	}
	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mRootSignature);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, pso);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_LINELIST);
		ctx.commandStateCache->SetRootConstantBufferView(ctx.cmd, 0, constantsAddress);
	}
	else {
		ctx.cmd->SetGraphicsRootSignature(mRootSignature);
		ctx.cmd->SetPipelineState(pso);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);
		ctx.cmd->SetGraphicsRootConstantBufferView(0, constantsAddress);
	}

	ctx.cmd->IASetVertexBuffers(0, 1, &vertexView);
	ctx.cmd->DrawInstanced(static_cast<UINT>(vertexCount), 1, static_cast<UINT>(startVertex), 0);
    mLastStats.submittedVertexCount += vertexCount;
	return true;
}

void DebugDrawRenderer::ReleasePipelineState() {
	DeferredReleaseAndNull(mDepthPso, "DebugDraw.DepthPso");
	DeferredReleaseAndNull(mXRayPso, "DebugDraw.XRayPso");
	mPsoColorFormat = DXGI_FORMAT_UNKNOWN;
	mPsoDepthFormat = DXGI_FORMAT_UNKNOWN;
}
