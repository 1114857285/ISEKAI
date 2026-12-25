/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "ShadowRenderer.h"

#include "Camera.h"
#include "DebugRuntimeSettings.h"
#include "UploadManager.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

using namespace DirectX;

namespace {
	XMFLOAT3 NormalizeOrFallback(const XMFLOAT3& value, const XMFLOAT3& fallback) {
		const float lenSq = value.x * value.x + value.y * value.y + value.z * value.z;
		if (lenSq <= 0.00000001f || !std::isfinite(lenSq)) {
			return fallback;
		}
		const float invLen = 1.0f / std::sqrt(lenSq);
		return { value.x * invLen, value.y * invLen, value.z * invLen };
	}

	XMVECTOR LoadDirection(const XMFLOAT3& value) {
		const XMFLOAT3 normalized = NormalizeOrFallback(value, { 0.378f, 0.895f, -0.239f });
		return XMVector3Normalize(XMVectorSet(normalized.x, normalized.y, normalized.z, 0.0f));
	}

	float ClampFinite(float value, float fallback, float minValue, float maxValue) {
		if (!std::isfinite(value)) {
			return fallback;
		}
		return (std::max)(minValue, (std::min)(value, maxValue));
	}

	uint32_t ClampResolution(uint32_t resolution) {
		resolution = (std::max)(512u, (std::min)(resolution, 8192u));
		if ((resolution & (resolution - 1u)) == 0u) {
			return resolution;
		}
		uint32_t pow2 = 512;
		while (pow2 < resolution && pow2 < 8192u) {
			pow2 <<= 1u;
		}
		return pow2;
	}

	uint32_t ClampCascadeCount(uint32_t cascadeCount) {
		return (std::max)(1u, (std::min)(cascadeCount, kMaxShadowCascades));
	}

	D3D12_RESOURCE_DESC MakeShadowMapDesc(uint32_t resolution, uint32_t cascadeCount) {
		D3D12_RESOURCE_DESC desc = {};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		desc.Alignment = 0;
		desc.Width = resolution;
		desc.Height = resolution;
		desc.DepthOrArraySize = static_cast<UINT16>(cascadeCount);
		desc.MipLevels = 1;
		desc.Format = DXGI_FORMAT_R32_TYPELESS;
		desc.SampleDesc.Count = 1;
		desc.SampleDesc.Quality = 0;
		desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
		desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
		return desc;
	}

	XMVECTOR FrustumCorner(const XMVECTOR& cameraPosition,
		const XMVECTOR& forward,
		const XMVECTOR& right,
		const XMVECTOR& up,
		float distance,
		float halfWidth,
		float halfHeight,
		float sx,
		float sy) {
		return XMVectorAdd(
			XMVectorAdd(cameraPosition, XMVectorScale(forward, distance)),
			XMVectorAdd(XMVectorScale(right, sx * halfWidth), XMVectorScale(up, sy * halfHeight)));
	}
}

bool ShadowRenderer::Init(const ShadowSettings& settings) {
	return EnsureResources(settings.resolution, settings.cascadeCount, settings.fixtureShadows);
}

bool ShadowRenderer::IsReady() const {
	return mShadowMap && mDsvHeap && mStats.ready && mShadowConstantSerial &&
		mShadowConstantSerial == GetD3D12CommandRecordingSerial();
}

bool ShadowRenderer::EnsureResources(uint32_t resolution, uint32_t cascadeCount, bool fixtureShadows) {
	resolution = ClampResolution(resolution);
	cascadeCount = ClampCascadeCount(cascadeCount);
	const uint32_t layers = cascadeCount + (fixtureShadows ? kMaxFixtureShadowFaces : 0);
	if (mShadowMap && mDsvHeap && mResolution == resolution && mCascadeCount == cascadeCount && mLayerCount == layers) {
		return true;
	}
	ReleaseResources();
	ResetCascadeValidity();

	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return false;
	}

	D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc = {};
	dsvHeapDesc.NumDescriptors = layers;
	dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
	dsvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
	HRESULT hr = device->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&mDsvHeap));
	if (FAILED(hr) || !mDsvHeap) {
		printf("[ShadowRenderer] DSV heap create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
		return false;
	}
	RegisterDescriptorHeap(mDsvHeap, {
		D3D12_DESCRIPTOR_HEAP_TYPE_DSV,
		layers,
		D3D12_DESCRIPTOR_HEAP_FLAG_NONE,
		GpuResourceOwnerKind::FeatureOwned,
		"ShadowRenderer.DsvHeap",
		L"Shadow Renderer DSV Heap"
	});

	D3D12_CLEAR_VALUE clearValue = {};
	clearValue.Format = DXGI_FORMAT_D32_FLOAT;
	clearValue.DepthStencil.Depth = 1.0f;
	clearValue.DepthStencil.Stencil = 0;
	D3D12_HEAP_PROPERTIES heapProps = InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
	D3D12_RESOURCE_DESC desc = MakeShadowMapDesc(resolution, layers);
	hr = device->CreateCommittedResource(
		&heapProps,
		D3D12_HEAP_FLAG_NONE,
		&desc,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
		&clearValue,
		IID_PPV_ARGS(&mShadowMap));
	if (FAILED(hr) || !mShadowMap) {
		printf("[ShadowRenderer] Shadow map create failed hr=0x%08X resolution=%u\n",
			static_cast<unsigned int>(hr),
			resolution);
		ReleaseResources();
		return false;
	}
	mShadowMap->SetName(L"ShadowRenderer.ShadowMap");
	RegisterGpuResource(mShadowMap,
		GpuResourceCategory::DepthStencil,
		GpuResourceOwnerKind::FeatureOwned,
		static_cast<UINT64>(resolution) * static_cast<UINT64>(resolution) * static_cast<UINT64>(layers) * 4ull,
		"ShadowRenderer.ShadowMap",
		L"Shadow Renderer Shadow Map");

	D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc = {};
	dsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
	dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
	dsvDesc.Flags = D3D12_DSV_FLAG_NONE;
	dsvDesc.Texture2DArray.MipSlice = 0;
	dsvDesc.Texture2DArray.ArraySize = 1;
	const UINT dsvStride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
	D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = mDsvHeap->GetCPUDescriptorHandleForHeapStart();
	for (uint32_t i = 0; i < layers; ++i) {
		dsvDesc.Texture2DArray.FirstArraySlice = i;
		device->CreateDepthStencilView(mShadowMap, &dsvDesc, dsvHandle);
		dsvHandle.ptr += dsvStride;
	}

	mResolution = resolution;
	mCascadeCount = cascadeCount;
	mLayerCount = layers;
	ResetCascadeValidity();
	return true;
}

void ShadowRenderer::BeginFrame(const ShadowSettings& settings, const Camera& camera) {
	if (mReceiverRestrictedDepth&&(!settings.enabled||settings.freeze||settings.cascadeDecimation)) {
		ResetCascadeValidity();
		mHasFrozenFrame=false;
	}
	mStats = {};
	mShadowConstantSerial = 0;
	mFrameConstantAddress = 0;
	for (auto& address : mCascadeConstantAddresses) address = 0;
	mStats.enabled = settings.enabled;
	mStats.resolution = ClampResolution(settings.resolution);
	mStats.cascadeCount = ClampCascadeCount(settings.cascadeCount);
	mStats.pcf = settings.pcf;
	mStats.frozen = settings.freeze && mHasFrozenFrame;
	mStats.casterCulling = settings.casterCulling;
	mStats.cascadeDecimation = settings.cascadeDecimation;
	mStats.skinnedCascadeLimit = (std::min)(settings.skinnedCascadeLimit, kMaxShadowCascades);
	{
		const XMFLOAT3 normalizedLightDirection = NormalizeOrFallback(settings.lightDirection, { 0.378f, 0.895f, -0.239f });
		mStats.lightDirection = normalizedLightDirection;
	}
	for (uint32_t i = 0; i < kMaxShadowCascades; ++i) {
		mStats.cascades[i].updateInterval = (std::max)(1u, settings.cascadeUpdateIntervals[i]);
		mStats.cascades[i].valid = mCascadeDepthValid[i];
		mStats.cascades[i].framesSinceUpdate = mCascadeFramesSinceUpdate[i];
	}
	if (!EnsureResources(settings.resolution, settings.cascadeCount, settings.fixtureShadows)) {
		return;
	}
	mStats.cascadeCount = mCascadeCount;
	mFrameConstants.lightDirection = {
		mStats.lightDirection.x,
		mStats.lightDirection.y,
		mStats.lightDirection.z,
		ClampFinite(settings.strength, 0.85f, 0.0f, 1.0f)
	};
	// Publisher Studio path: the filter and the stabilized projection must
	// change together. The existing PCF quality setting selects that pair.
	const bool softSun = settings.pcf;
	const bool samplingModeChanged = softSun != (mFrameConstants.shadowParams.w > 1.5f);
	mFrameConstants.shadowParams = {
		settings.enabled ? 1.0f : 0.0f,
		ClampFinite(settings.receiverDepthBias, 0.0006f, 0.0f, 0.05f),
		mResolution > 0 ? 1.0f / static_cast<float>(mResolution) : 1.0f / 2048.0f,
		softSun ? 2.0f : 0.0f
	};
	mFrameConstants.cascadeParams = {
		static_cast<float>(mCascadeCount),
		settings.debug ? 1.0f : 0.0f,
		ClampFinite(settings.terrainNormalBias, 0.028f, 0.0f, 0.25f),
		ClampFinite(settings.terrainReceiverBiasScale, 1.8f, 0.25f, 16.0f)
	};
	UpdateCameraChangeState(camera);
	mForceCascadeUpdateThisFrame |= samplingModeChanged;
	if (settings.enabled && (!settings.freeze || !mHasFrozenFrame)) {
		UpdateLightMatrices(settings, camera);
		mHasFrozenFrame = true;
	}
	mStats.cascadeSplits[0] = mFrameConstants.cascadeSplits.x;
	mStats.cascadeSplits[1] = mFrameConstants.cascadeSplits.y;
	mStats.cascadeSplits[2] = mFrameConstants.cascadeSplits.z;
	mStats.cascadeSplits[3] = mFrameConstants.cascadeSplits.w;
	for (uint32_t i = 0; i < mCascadeCount; ++i) {
		mCascadeConstants[i].lightDirection = mFrameConstants.lightDirection;
		mCascadeConstants[i].shadowParams = mFrameConstants.shadowParams;
	}
	++mFrameIndex;
	mForceCascadeUpdateThisFrame = false;
}

bool ShadowRenderer::ShouldUpdateCascade(const ShadowSettings& settings, uint32_t cascadeIndex) const {
	if (cascadeIndex >= kMaxShadowCascades) {
		return false;
	}
	if (mForceCascadeUpdateThisFrame) {
		return true;
	}
	if (!settings.cascadeDecimation || cascadeIndex == 0 || !mCascadeDepthValid[cascadeIndex]) {
		return true;
	}
	const uint32_t interval = (std::max)(1u, settings.cascadeUpdateIntervals[cascadeIndex]);
	return (mFrameIndex % static_cast<uint64_t>(interval)) == 0ull;
}

void ShadowRenderer::UpdateCameraChangeState(const Camera& camera) {
	XMFLOAT3 position = {};
	XMFLOAT3 forward = { 0.0f, 0.0f, 1.0f };
	XMStoreFloat3(&position, camera.mPosition);
	const XMVECTOR viewDirection = camera.mViewDirection;
	if (XMVectorGetX(XMVector3LengthSq(viewDirection)) > 0.000001f) {
		XMStoreFloat3(&forward, XMVector3Normalize(viewDirection));
	}
	if (!mHasLastCameraState) {
		mLastCameraPosition = position;
		mLastCameraForward = forward;
		mHasLastCameraState = true;
		mForceCascadeUpdateThisFrame = true;
		return;
	}
	const float dx = position.x - mLastCameraPosition.x;
	const float dy = position.y - mLastCameraPosition.y;
	const float dz = position.z - mLastCameraPosition.z;
	const float moveSq = dx * dx + dy * dy + dz * dz;
	const float forwardDot =
		forward.x * mLastCameraForward.x +
		forward.y * mLastCameraForward.y +
		forward.z * mLastCameraForward.z;
	// Reusing old far cascade slices is only safe while the camera is effectively
	// stationary. During camera dolly/orbit, stale light boxes make shadows appear
	// to be clipped by a moving square at cascade boundaries.
	mForceCascadeUpdateThisFrame = moveSq > 0.0001f || forwardDot < 0.9999f;
	mLastCameraPosition = position;
	mLastCameraForward = forward;
}

void ShadowRenderer::ResetCascadeValidity() {
	mReceiverRestrictedDepth=false;
	for (uint32_t i = 0; i < kMaxShadowCascades; ++i) {
		mCascadeDepthValid[i] = false;
		mCascadeFramesSinceUpdate[i] = 0;
	}
	mFrameIndex = 0;
	mHasLastCameraState = false;
	mForceCascadeUpdateThisFrame = false;
}

void ShadowRenderer::UpdateLightMatrices(const ShadowSettings& settings, const Camera& camera) {
	const XMVECTOR cameraPosition = camera.mPosition;
	const XMVECTOR forward = XMVector3Normalize(camera.mViewDirection);
	XMVECTOR right = XMVector3Cross(forward, XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
	if (XMVectorGetX(XMVector3LengthSq(right)) < 0.000001f) {
		right = XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f);
	}
	right = XMVector3Normalize(right);
	XMVECTOR up = XMVector3Normalize(XMVector3Cross(right, forward));

	const float fovY = XMConvertToRadians(45.0f);
	const int viewportWidth = (std::max)(1, GetD3D12ViewportWidth());
	const int viewportHeight = (std::max)(1, GetD3D12ViewportHeight());
	const float aspect = static_cast<float>(viewportWidth) / static_cast<float>(viewportHeight);
	const float nearDistance = 0.1f;
	const float farDistance = ClampFinite(settings.distance, 120.0f, 8.0f, 1000.0f);

	const XMVECTOR lightDirection = LoadDirection(settings.lightDirection);
	XMFLOAT3 lightDirectionFloat = {};
	XMStoreFloat3(&lightDirectionFloat, lightDirection);
	mStats.lightDirection = lightDirectionFloat;
	mFrameConstants.lightDirection = {
		lightDirectionFloat.x,
		lightDirectionFloat.y,
		lightDirectionFloat.z,
		mFrameConstants.lightDirection.w
	};

	const float cascadeLambda = 0.65f;
	float splitNear = nearDistance;
	float splits[kMaxShadowCascades] = {};
	for (uint32_t cascadeIndex = 0; cascadeIndex < mCascadeCount; ++cascadeIndex) {
		const float p = static_cast<float>(cascadeIndex + 1u) / static_cast<float>(mCascadeCount);
		const float logSplit = nearDistance * std::pow(farDistance / nearDistance, p);
		const float uniformSplit = nearDistance + (farDistance - nearDistance) * p;
		const float splitFar = (cascadeIndex + 1u == mCascadeCount)
			? farDistance
			: cascadeLambda * logSplit + (1.0f - cascadeLambda) * uniformSplit;
		splits[cascadeIndex] = splitFar;
		mStats.cascadeSplits[cascadeIndex] = splitFar;
		const bool updateCascade = ShouldUpdateCascade(settings, cascadeIndex);
		mStats.cascades[cascadeIndex].updated = updateCascade;
		mStats.cascades[cascadeIndex].valid = mCascadeDepthValid[cascadeIndex] || updateCascade;
		mStats.cascades[cascadeIndex].updateInterval = (std::max)(1u, settings.cascadeUpdateIntervals[cascadeIndex]);
		if (!updateCascade) {
			++mCascadeFramesSinceUpdate[cascadeIndex];
			mStats.cascades[cascadeIndex].framesSinceUpdate = mCascadeFramesSinceUpdate[cascadeIndex];
		}

		const float nearHalfHeight = std::tan(fovY * 0.5f) * splitNear;
		const float nearHalfWidth = nearHalfHeight * aspect;
		const float farHalfHeight = std::tan(fovY * 0.5f) * splitFar;
		const float farHalfWidth = farHalfHeight * aspect;

		XMVECTOR corners[8] = {
			FrustumCorner(cameraPosition, forward, right, up, splitNear, nearHalfWidth, nearHalfHeight, -1.0f, -1.0f),
			FrustumCorner(cameraPosition, forward, right, up, splitNear, nearHalfWidth, nearHalfHeight, -1.0f, 1.0f),
			FrustumCorner(cameraPosition, forward, right, up, splitNear, nearHalfWidth, nearHalfHeight, 1.0f, -1.0f),
			FrustumCorner(cameraPosition, forward, right, up, splitNear, nearHalfWidth, nearHalfHeight, 1.0f, 1.0f),
			FrustumCorner(cameraPosition, forward, right, up, splitFar, farHalfWidth, farHalfHeight, -1.0f, -1.0f),
			FrustumCorner(cameraPosition, forward, right, up, splitFar, farHalfWidth, farHalfHeight, -1.0f, 1.0f),
			FrustumCorner(cameraPosition, forward, right, up, splitFar, farHalfWidth, farHalfHeight, 1.0f, -1.0f),
			FrustumCorner(cameraPosition, forward, right, up, splitFar, farHalfWidth, farHalfHeight, 1.0f, 1.0f)
		};

		XMVECTOR center = XMVectorZero();
		for (const XMVECTOR& corner : corners) {
			center = XMVectorAdd(center, corner);
		}
		center = XMVectorScale(center, 1.0f / 8.0f);
		float radius = 1.0f;
		for (const XMVECTOR& corner : corners) {
			radius = (std::max)(radius, XMVectorGetX(XMVector3Length(XMVectorSubtract(corner, center))));
		}
		radius = std::ceil(radius * 16.0f) / 16.0f;
		const float guardBandScale = 1.20f;
		if (settings.anchoredFrom && cascadeIndex >= settings.anchoredFrom) {
			// AI_NAV_CROWN_SHADOW_R2. A sphere about the camera through the
			// far corners of the slice, widened by the snapping distance. The
			// radius and grid depend only on the splits, field and aspect.
			const float reach = std::ceil(std::sqrt(splitFar * splitFar + farHalfWidth * farHalfWidth +
			                                        farHalfHeight * farHalfHeight) * 16.0f) / 16.0f;
			const float step = std::ceil(2.0f * reach * guardBandScale / (std::max)(4.0f, settings.anchorCells));
			XMFLOAT3 eye{};
			XMStoreFloat3(&eye, cameraPosition);
			center = XMVectorSet(std::round(eye.x / step) * step, std::round(eye.y / step) * step,
			                     std::round(eye.z / step) * step, 0.0f);
			radius = std::ceil(reach + 0.8660254f * step);
		}

		XMVECTOR lightUp = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
		if (std::fabs(XMVectorGetX(XMVector3Dot(lightDirection, lightUp))) > 0.94f) {
			lightUp = XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f);
		}
		const XMVECTOR lightEye = XMVectorAdd(center, XMVectorScale(lightDirection, radius * 2.0f));
		const XMMATRIX lightView = XMMatrixLookAtLH(lightEye, center, lightUp);

		XMFLOAT3 centerLightSpace = {};
		XMStoreFloat3(&centerLightSpace, XMVector3TransformCoord(center, lightView));

		// Stable CSM: use the cascade bounding sphere instead of the light-space
		// frustum AABB. The AABB gets narrower at some camera angles and visibly
		// clips shadows with a diagonal square edge.
		const float extent = radius * 2.0f * guardBandScale;
		const float texelSize = mResolution > 0 ? extent / static_cast<float>(mResolution) : 1.0f;
		mStats.cascadeTexelWorldSize[cascadeIndex] = texelSize;
		float centerX = centerLightSpace.x;
		float centerY = centerLightSpace.y;
		if (texelSize > 0.0f && std::isfinite(texelSize)) {
			if (mFrameConstants.shadowParams.w > 1.5f) {
				// The LookAt target is always near (0,0) in its own basis.
				// Anchor the actual texel lattice to a fixed world point.
				XMFLOAT3 originLightSpace{};
				XMStoreFloat3(&originLightSpace, XMVector3TransformCoord(XMVectorZero(), lightView));
				centerX += std::remainder(originLightSpace.x - centerX, texelSize);
				centerY += std::remainder(originLightSpace.y - centerY, texelSize);
			} else {
				centerX = std::floor(centerX / texelSize) * texelSize;
				centerY = std::floor(centerY / texelSize) * texelSize;
			}
		}

		const float minX = centerX - extent * 0.5f;
		const float maxX = centerX + extent * 0.5f;
		const float minY = centerY - extent * 0.5f;
		const float maxY = centerY + extent * 0.5f;
		const float depthPadding = radius * 2.0f * guardBandScale;
		const float nearZ = (std::max)(0.01f, centerLightSpace.z - depthPadding);
		const float farZ = (std::max)(nearZ + 1.0f, centerLightSpace.z + depthPadding);
		const XMMATRIX lightProjection = XMMatrixOrthographicOffCenterLH(minX, maxX, minY, maxY, nearZ, farZ);
		if (updateCascade) {
			XMStoreFloat4x4(&mFrameConstants.lightViewProjection[cascadeIndex], XMMatrixMultiply(lightView, lightProjection));
			mCascadeConstants[cascadeIndex].lightViewProjection = mFrameConstants.lightViewProjection[cascadeIndex];
			mCascadeConstants[cascadeIndex].lightDirection = mFrameConstants.lightDirection;
			mCascadeConstants[cascadeIndex].shadowParams = mFrameConstants.shadowParams;
			mCascadeDepthValid[cascadeIndex] = true;
			mCascadeFramesSinceUpdate[cascadeIndex] = 0;
			mStats.cascades[cascadeIndex].valid = true;
			mStats.cascades[cascadeIndex].framesSinceUpdate = 0;
		}
		splitNear = splitFar;
	}
	for (uint32_t i = mCascadeCount; i < kMaxShadowCascades; ++i) {
		splits[i] = farDistance;
		mStats.cascadeSplits[i] = farDistance;
		mStats.cascadeTexelWorldSize[i] = mStats.cascadeTexelWorldSize[mCascadeCount - 1u];
		mFrameConstants.lightViewProjection[i] = mFrameConstants.lightViewProjection[mCascadeCount - 1u];
	}
	mFrameConstants.cascadeSplits = XMFLOAT4(splits[0], splits[1], splits[2], splits[3]);
}

void ShadowRenderer::BeginFixtureFrame(const RenderFrameContext& lights) {
    mFixtureFaces=0; mFixturePrimitiveDraws=0; mFixtureMeshDraws=0; mFixtureBudgetRejected=false;
    for(auto& info:mFrameConstants.fixtureInfo) info={};
    unsigned requested=0;
    for(unsigned i=0;i<16;++i) if(lights.fixtureShadowRequested[i]) ++requested;
    mFixtureBudgetRejected=requested>kMaxFixtureShadowLights;
    const auto serial = GetD3D12CommandRecordingSerial();
    if (!serial || !mShadowMap || !mDsvHeap) return;
    if(mLayerCount>mCascadeCount && !mFixtureBudgetRejected) {
        const XMVECTOR directions[]={XMVectorSet(1,0,0,0),XMVectorSet(-1,0,0,0),XMVectorSet(0,1,0,0),XMVectorSet(0,-1,0,0),XMVectorSet(0,0,1,0),XMVectorSet(0,0,-1,0)};
        const XMVECTOR ups[]={XMVectorSet(0,1,0,0),XMVectorSet(0,1,0,0),XMVectorSet(0,0,-1,0),XMVectorSet(0,0,1,0),XMVectorSet(0,1,0,0),XMVectorSet(0,1,0,0)};
        for(unsigned i=0;i<16;++i) if(lights.fixtureShadowRequested[i]) {
            const auto& p=lights.pointLightPositionRadius[i];
            const auto eye=XMVectorSet(p.x,p.y,p.z,1);
            const auto projection=XMMatrixPerspectiveFovLH(XM_PIDIV2,1.f,.05f,p.w);
            mFrameConstants.fixtureInfo[i]={float(mFixtureFaces),float(mCascadeCount+mFixtureFaces),.05f,1.f};
            for(unsigned f=0;f<6;++f) {
                const auto matrix=XMMatrixLookToLH(eye,directions[f],ups[f])*projection;
                auto& stored=mFrameConstants.fixtureMatrices[mFixtureFaces];
                XMStoreFloat4x4(&stored,matrix);
                ShadowDepthConstants depth; depth.lightViewProjection=stored;
                mCascadeConstantAddresses[mCascadeCount + mFixtureFaces] =
                    UploadManager::UploadTransientConstants(&depth, sizeof(depth));
                ++mFixtureFaces;
            }
        }
    }
    for (uint32_t i = 0; i < mCascadeCount; ++i) {
        mCascadeConstantAddresses[i] = UploadManager::UploadTransientConstants(&mCascadeConstants[i], sizeof(mCascadeConstants[i]));
    }
    mFrameConstantAddress = UploadManager::UploadTransientConstants(&mFrameConstants, sizeof(mFrameConstants));
    mShadowConstantSerial = serial;
    mStats.ready = mFrameConstantAddress != 0 &&
        std::all_of(mCascadeConstantAddresses, mCascadeConstantAddresses + mCascadeCount + mFixtureFaces,
            [](D3D12_GPU_VIRTUAL_ADDRESS address) { return address != 0; });
    if (!mStats.ready) std::fprintf(stderr, "[ShadowRenderer] Frame constants could not be uploaded.\n");
}

void ShadowRenderer::BeginShadowPass(ID3D12GraphicsCommandList* cmd, uint32_t cascadeIndex) {
	if (!cmd || !IsReady()) {
		return;
	}
	cascadeIndex = (std::min)(cascadeIndex, mLayerCount > 0 ? mLayerCount - 1u : 0u);
	D3D12_VIEWPORT viewport = {};
	viewport.TopLeftX = 0.0f;
	viewport.TopLeftY = 0.0f;
	viewport.Width = static_cast<float>(mResolution);
	viewport.Height = static_cast<float>(mResolution);
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;
	D3D12_RECT scissor = {};
	scissor.left = 0;
	scissor.top = 0;
	scissor.right = static_cast<LONG>(mResolution);
	scissor.bottom = static_cast<LONG>(mResolution);
	const D3D12_CPU_DESCRIPTOR_HANDLE dsv = GetDsv(cascadeIndex);
	cmd->RSSetViewports(1, &viewport);
	cmd->RSSetScissorRects(1, &scissor);
	cmd->OMSetRenderTargets(0, nullptr, FALSE, &dsv);
	cmd->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
}

D3D12_CPU_DESCRIPTOR_HANDLE ShadowRenderer::GetDsv(uint32_t cascadeIndex) const {
	if (!mDsvHeap) {
		return D3D12_CPU_DESCRIPTOR_HANDLE{};
	}
	cascadeIndex = (std::min)(cascadeIndex, mLayerCount > 0 ? mLayerCount - 1u : 0u);
	D3D12_CPU_DESCRIPTOR_HANDLE handle = mDsvHeap->GetCPUDescriptorHandleForHeapStart();
	if (ID3D12Device* device = GetDirect3DDevice()) {
		handle.ptr += static_cast<SIZE_T>(cascadeIndex) * device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
	}
	return handle;
}

D3D12_GPU_VIRTUAL_ADDRESS ShadowRenderer::GetFrameConstantBufferGpuAddress() const {
	return IsReady() ? mFrameConstantAddress : 0;
}

D3D12_GPU_VIRTUAL_ADDRESS ShadowRenderer::GetCascadeConstantBufferGpuAddress(uint32_t cascadeIndex) const {
	cascadeIndex = (std::min)(cascadeIndex, mLayerCount > 0 ? mLayerCount - 1u : 0u);
	return IsReady() ? mCascadeConstantAddresses[cascadeIndex] : 0;
}

const XMFLOAT4X4& ShadowRenderer::GetCascadeLightViewProjection(uint32_t cascadeIndex) const {
	cascadeIndex = (std::min)(cascadeIndex, mCascadeCount > 0 ? mCascadeCount - 1u : 0u);
	return mFrameConstants.lightViewProjection[cascadeIndex];
}

bool ShadowRenderer::ShouldRenderCascade(uint32_t cascadeIndex) const {
	cascadeIndex = (std::min)(cascadeIndex, mCascadeCount > 0 ? mCascadeCount - 1u : 0u);
	return mStats.cascades[cascadeIndex].updated || !mStats.cascades[cascadeIndex].valid;
}

void ShadowRenderer::AddTerrainDrawCalls(uint32_t cascadeIndex, size_t count) {
	cascadeIndex = (std::min)(cascadeIndex, mCascadeCount > 0 ? mCascadeCount - 1u : 0u);
	mStats.cascades[cascadeIndex].terrainDrawCalls += count;
	mStats.cascades[cascadeIndex].drawCalls += count;
	mStats.terrainDrawCalls += count;
	mStats.drawCalls += count;
}

void ShadowRenderer::AddFoliageDrawCalls(uint32_t cascadeIndex, size_t count) {
	cascadeIndex = (std::min)(cascadeIndex, mCascadeCount > 0 ? mCascadeCount - 1u : 0u);
	mStats.cascades[cascadeIndex].foliageDrawCalls += count;
	mStats.cascades[cascadeIndex].drawCalls += count;
	mStats.foliageDrawCalls += count;
	mStats.drawCalls += count;
}

void ShadowRenderer::AddPrimitiveDrawCalls(uint32_t cascadeIndex, size_t count) {
	cascadeIndex = (std::min)(cascadeIndex, mCascadeCount > 0 ? mCascadeCount - 1u : 0u);
	mStats.cascades[cascadeIndex].primitiveDrawCalls += count;
	mStats.cascades[cascadeIndex].drawCalls += count;
	mStats.primitiveDrawCalls += count;
	mStats.drawCalls += count;
}

void ShadowRenderer::AddStaticPbrDrawCalls(uint32_t cascadeIndex, size_t count) {
	cascadeIndex = (std::min)(cascadeIndex, mCascadeCount > 0 ? mCascadeCount - 1u : 0u);
	mStats.cascades[cascadeIndex].staticPbrDrawCalls += count;
	mStats.cascades[cascadeIndex].drawCalls += count;
	mStats.staticPbrDrawCalls += count;
	mStats.drawCalls += count;
}

void ShadowRenderer::AddGltfDrawCalls(uint32_t cascadeIndex, size_t count) {
	cascadeIndex = (std::min)(cascadeIndex, mCascadeCount > 0 ? mCascadeCount - 1u : 0u);
	mStats.cascades[cascadeIndex].gltfDrawCalls += count;
	mStats.cascades[cascadeIndex].drawCalls += count;
	mStats.gltfDrawCalls += count;
	mStats.drawCalls += count;
}

void ShadowRenderer::AddCasterCullStats(uint32_t cascadeIndex, size_t candidates, size_t rejected) {
	cascadeIndex = (std::min)(cascadeIndex, mCascadeCount > 0 ? mCascadeCount - 1u : 0u);
	mStats.cascades[cascadeIndex].casterCullCandidates += candidates;
	mStats.cascades[cascadeIndex].casterCullRejected += rejected;
	mStats.casterCullCandidates += candidates;
	mStats.casterCullRejected += rejected;
}

void ShadowRenderer::AddCascadeRecordTimeMs(uint32_t cascadeIndex, float cpuRecordMs) {
	cascadeIndex = (std::min)(cascadeIndex, mCascadeCount > 0 ? mCascadeCount - 1u : 0u);
	mStats.cascades[cascadeIndex].cpuRecordMs += cpuRecordMs;
}

void ShadowRenderer::Shutdown() {
	ReleaseResources();
	mFrameConstants = {};
	mStats = {};
	mHasFrozenFrame = false;
}

void ShadowRenderer::ReleaseResources() {
	DeferredReleaseAndNull(mShadowMap, "ShadowRenderer.ShadowMap");
	DeferredReleaseAndNull(mDsvHeap, "ShadowRenderer.DsvHeap");
	mShadowConstantSerial = 0;
	mFrameConstantAddress = 0;
	for (auto& address : mCascadeConstantAddresses) address = 0;
	mResolution = 0;
	mLayerCount = 0;
	mFixtureFaces = 0;
	mCascadeCount = 1;
	mHasFrozenFrame = false;
	ResetCascadeValidity();
}

D3D12_SHADER_RESOURCE_VIEW_DESC MakeShadowMapSrvDesc(ID3D12Resource* shadowMap) {
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Format = DXGI_FORMAT_R32_FLOAT;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
	srvDesc.Texture2DArray.MostDetailedMip = 0;
	srvDesc.Texture2DArray.MipLevels = 1;
	srvDesc.Texture2DArray.FirstArraySlice = 0;
	srvDesc.Texture2DArray.ArraySize = shadowMap
		? static_cast<UINT>(shadowMap->GetDesc().DepthOrArraySize)
		: kMaxShadowCascades;
	srvDesc.Texture2DArray.PlaneSlice = 0;
	srvDesc.Texture2DArray.ResourceMinLODClamp = 0.0f;
	return srvDesc;
}

void WriteShadowMapSrv(ID3D12Resource* shadowMap, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
	ID3D12Device* device = GetDirect3DDevice();
	if (!device || !handle.ptr) return;
	const auto srvDesc = MakeShadowMapSrvDesc(shadowMap);
	device->CreateShaderResourceView(shadowMap, &srvDesc, handle);
}
