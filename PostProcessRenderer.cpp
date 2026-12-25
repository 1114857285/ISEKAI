/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "PostProcessRenderer.h"

#include "Camera.h"
#include "DebugRuntimeSettings.h"
#include "SSAORenderer.h"
#include "Material.h"
#include "Mesh.h"
#include "Node.h"
#include "RenderFrameContext.h"
#include "RendererCleanup.h"
#include "RuntimeEnvironment.h"
#include "StudioWhiteBalance.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

bool PostProcessRenderer::Init(ID3D12GraphicsCommandList* cmd, ID3D12Resource* hdrColorBuffer) {
	Shutdown();
	mNode = new Node;
	FullScreenQuadMeshComponent* mesh = new FullScreenQuadMeshComponent;
	mesh->Init(cmd);
	mNode->mStaticMeshComponent = mesh;
	Material* material = new Material(L"Res/fsq_vs.hlsl", L"Res/fsq_ps.hlsl");
	material->SetPrimitiveType(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	material->SetVec4(2, 1.10f, 0.25f, 0.80f, 1.03f);
	material->SetVec4(1, 1.0f, 0.003f, 0.0f, 0.0f);
	material->SetVec4(3, 1.07f, 1.07f, 0.04f, 2.2f);
	material->SetTexture(0, DXGI_FORMAT_R32G32B32A32_FLOAT, hdrColorBuffer, GpuResourceOwnership::Borrowed);
	for (int i = 1; i <= BloomPyramidDesc::MaxLevels; ++i) {
		material->SetTexture(i, DXGI_FORMAT_R32G32B32A32_FLOAT, hdrColorBuffer, GpuResourceOwnership::Borrowed);
	}
	mNode->mStaticMeshComponent->mMaterial = material;
	return true;
}

bool PostProcessRenderer::IsReady() const {
	return mNode &&
		mNode->mStaticMeshComponent &&
		mNode->mStaticMeshComponent->mMaterial;
}

void PostProcessRenderer::TriggerExplosionShockwave(
	const DirectX::XMFLOAT3& worldPosition,
	float worldRadius,
	float strength,
	float duration) {
	if (!std::isfinite(worldPosition.x) ||
		!std::isfinite(worldPosition.y) ||
		!std::isfinite(worldPosition.z) ||
		!std::isfinite(worldRadius) ||
		!std::isfinite(strength) ||
		!std::isfinite(duration)) {
		return;
	}
	const float safeRadius = (std::max)(0.25f, (std::min)(worldRadius, 48.0f));
	const float safeStrength = (std::max)(0.0f, (std::min)(strength, 2.5f));
	const float safeDuration = (std::max)(0.08f, (std::min)(duration, 1.25f));
	if (safeStrength <= 0.001f) {
		return;
	}

	ExplosionShockwave* target = nullptr;
	for (ExplosionShockwave& wave : mExplosionShockwaves) {
		if (!wave.active || wave.age >= wave.duration) {
			target = &wave;
			break;
		}
	}
	if (!target) {
		// Keep the most visible recent waves. A new battlefield explosion replaces
		// the wave with the least remaining weighted strength instead of allocating.
		target = &mExplosionShockwaves[0];
		float weakestScore = std::numeric_limits<float>::max();
		for (ExplosionShockwave& wave : mExplosionShockwaves) {
			const float remaining = 1.0f - (std::min)(wave.age / (std::max)(wave.duration, 0.001f), 1.0f);
			const float score = wave.strength * remaining;
			if (score < weakestScore) {
				weakestScore = score;
				target = &wave;
			}
		}
	}

	target->worldPosition = worldPosition;
	target->worldRadius = safeRadius;
	target->strength = safeStrength;
	target->age = 0.0f;
	target->duration = safeDuration;
	target->serial = mNextExplosionShockwaveSerial++;
	target->active = true;
	if (mNextExplosionShockwaveSerial == 0) {
		mNextExplosionShockwaveSerial = 1;
	}
}

void PostProcessRenderer::Draw(const RenderFrameContext& ctx, const BloomPyramidDesc* bloomPyramid,
	ID3D12Resource* sceneColor, float presentationOpacity) {
	if (!IsReady() || !ctx.cmd || !ctx.projection || !ctx.camera) {
		return;
	}
	DebugRuntimeSettings& settings = GetDebugRuntimeSettings();
	const float bloomThreshold = (std::max)(0.0f, (std::min)(settings.postBloomThreshold, 64.0f));
	const float bloomStrength = settings.postBloomEnabled ? (std::max)(0.0f, (std::min)(settings.postBloomStrength, 16.0f)) : 0.0f;
	const float bloomRadius = (std::max)(0.5f, (std::min)(settings.postBloomRadius, 64.0f));
	const bool studioOutput = settings.postLookProfile == PostLookProfile::Studio &&
		(ctx.colorFormat == DXGI_FORMAT_R8G8B8A8_UNORM || ctx.colorFormat == DXGI_FORMAT_B8G8R8A8_UNORM);
	const float exposureBias = studioOutput ? std::exp2(std::clamp(settings.postStudioExposureEV, -4.0f, 4.0f)) : 1.0f;
	const float toneExposure = std::clamp(settings.postToneExposure * exposureBias, 0.01f, 16.0f);
	const float toneMode = studioOutput ? 2.0f : (settings.postToneAces ? 1.0f : 0.0f);
	const float colorContrast = (std::max)(0.0f, (std::min)(settings.postColorContrast, 4.0f));
	const float colorSaturation = (std::max)(0.0f, (std::min)(settings.postColorSaturation, 4.0f));
	const float colorVibrance = (std::max)(-1.0f, (std::min)(settings.postColorVibrance, 1.0f));
	const float colorBlackPoint = (std::max)(0.0f, (std::min)(settings.postColorBlackPoint, 0.5f));
	const float outputGamma = (std::max)(0.5f, (std::min)(settings.postOutputGamma, 4.0f));
	static bool sLoggedBloomSettings = false;
	Material* material = mNode->mStaticMeshComponent->mMaterial;
	if (sceneColor) {
		material->SetTexture(0, sceneColor->GetDesc().Format, sceneColor, GpuResourceOwnership::Borrowed);
	}
	const bool useBloomPyramid = bloomPyramid && bloomPyramid->enabled && bloomPyramid->levelCount > 0;
	const int bloomLevelCount = useBloomPyramid ? (std::max)(0, (std::min)(bloomPyramid->levelCount, BloomPyramidDesc::MaxLevels)) : 0;
	ID3D12Resource* fallbackTexture = material->GetTexture(0);
	const DXGI_FORMAT sceneColorFormat = fallbackTexture ? fallbackTexture->GetDesc().Format : DXGI_FORMAT_R32G32B32A32_FLOAT;
	for (int i = 0; i < BloomPyramidDesc::MaxLevels; ++i) {
		const bool hasPyramidLevel = useBloomPyramid && i < bloomLevelCount && bloomPyramid->levels[i];
		ID3D12Resource* levelTexture = hasPyramidLevel ? bloomPyramid->levels[i] : fallbackTexture;
		const DXGI_FORMAT levelFormat = hasPyramidLevel ? bloomPyramid->format : sceneColorFormat;
		material->SetTexture(1 + i, levelFormat, levelTexture, GpuResourceOwnership::Borrowed);
	}
	material->SetVec4(1, toneMode, colorBlackPoint, useBloomPyramid ? 1.0f : 0.0f, static_cast<float>(bloomLevelCount));
	material->SetVec4(2, bloomThreshold, bloomStrength, bloomRadius, toneExposure);
	material->SetVec4(3, colorContrast, colorSaturation, colorVibrance, outputGamma);
	material->SetVec4(19, std::clamp(presentationOpacity,0.f,1.f),0.f,0.f,0.f);
	// Slots 5–12 belong to the four shipped explosion shockwaves.
	if (studioOutput) {
		const auto balance = StudioWhiteBalance::DaylightToD65(settings.postStudioWhiteBalanceKelvin);
		for (int row = 0; row < 3; ++row) {
			material->SetVec4(16 + row, balance[row][0], balance[row][1], balance[row][2], 0.0f);
		}
	}
	const float safeDeltaTime = std::isfinite(ctx.deltaTime)
		? (std::max)(0.0f, (std::min)(ctx.deltaTime, 0.10f))
		: 0.0f;
	const DirectX::XMMATRIX viewProjection = ctx.camera->mViewMatrix * (*ctx.projection);
	const float projectionScaleY = DirectX::XMVectorGetY(ctx.projection->r[1]);
	const DirectX::XMFLOAT3 cameraPosition = {
		ctx.cameraPosition.x,
		ctx.cameraPosition.y,
		ctx.cameraPosition.z
	};
	for (size_t i = 0; i < kMaxExplosionShockwaves; ++i) {
		ExplosionShockwave& wave = mExplosionShockwaves[i];
		wave.age += safeDeltaTime;
		if (!wave.active || wave.age >= wave.duration) {
			wave.active = false;
			material->SetVec4(5 + static_cast<int>(i), 0.0f, 0.0f, 1.0f, 0.0f);
			material->SetVec4(9 + static_cast<int>(i), 0.0f, 0.0f, 0.0f, 0.0f);
			continue;
		}

		const DirectX::XMVECTOR world = DirectX::XMVectorSet(
			wave.worldPosition.x,
			wave.worldPosition.y,
			wave.worldPosition.z,
			1.0f);
		const DirectX::XMVECTOR clip = DirectX::XMVector4Transform(world, viewProjection);
		const float clipW = DirectX::XMVectorGetW(clip);
		if (!std::isfinite(clipW) || clipW <= 0.01f) {
			material->SetVec4(5 + static_cast<int>(i), 0.0f, 0.0f, 1.0f, 0.0f);
			material->SetVec4(9 + static_cast<int>(i), 0.0f, 0.0f, 0.0f, 0.0f);
			continue;
		}
		const float inverseW = 1.0f / clipW;
		const float centerX = DirectX::XMVectorGetX(clip) * inverseW * 0.5f + 0.5f;
		const float centerY = 0.5f - DirectX::XMVectorGetY(clip) * inverseW * 0.5f;
		const float dx = wave.worldPosition.x - cameraPosition.x;
		const float dy = wave.worldPosition.y - cameraPosition.y;
		const float dz = wave.worldPosition.z - cameraPosition.z;
		const float cameraDistance = std::sqrt(dx * dx + dy * dy + dz * dz);
		const float distanceAttenuation = 1.0f / (1.0f + cameraDistance * 0.022f);
		const float screenRadius = (std::max)(0.012f, (std::min)(
			wave.worldRadius * projectionScaleY * inverseW * 0.5f,
			0.65f));
		const float normalizedAge = (std::max)(0.0f, (std::min)(wave.age / wave.duration, 1.0f));
		const float ringWidth = (std::max)(0.008f, (std::min)(0.038f, screenRadius * 0.14f));
		const bool nearViewport =
			centerX >= -screenRadius && centerX <= 1.0f + screenRadius &&
			centerY >= -screenRadius && centerY <= 1.0f + screenRadius;
		const float visibleStrength = nearViewport ? wave.strength * distanceAttenuation : 0.0f;
		material->SetVec4(5 + static_cast<int>(i), centerX, centerY, normalizedAge, visibleStrength);
		material->SetVec4(9 + static_cast<int>(i), screenRadius, ringWidth, 0.0f, 0.0f);
	}
	ID3D12Resource* ssaoTex = ctx.ssaoTexture;
	if (ssaoTex) {
		material->SetTexture(14, ctx.ssaoFormat, ssaoTex, GpuResourceOwnership::Borrowed);
		float ssaoIntensity = DebugSetting_SSAOIntensity();
		float ssaoMinAO = DebugSetting_SSAOMinAO();
		float ssaoDebug = (float)DebugSetting_SSAODebug();
		float ssaoDepthDebugRange = DebugSetting_SSAODepthDebugRange();
		material->SetVec4(4, ssaoIntensity, ssaoMinAO, ssaoDebug, ssaoDepthDebugRange);
	} else {
		material->SetVec4(4, 0.0f, 0.0f, 0.0f, 0.0f);
	}
	if (!sLoggedBloomSettings) {
		printf("[Scene] PostFX bloom %s mode=%s levels=%d: threshold=%.3f softKnee=%.3f strength=%.3f radius=%.3f exposure=%.3f tonemap=%s contrast=%.3f saturation=%.3f vibrance=%.3f black=%.3f gamma=%.3f. GLTF emissive scale/tint can be tuned with DX12_GLTF_EMISSIVE_SCALE and DX12_GLTF_EMISSIVE_TINT_R/G/B.\n",
			settings.postBloomEnabled ? "active" : "disabled",
			useBloomPyramid ? "Pyramid" : "LegacyRing",
			bloomLevelCount,
			bloomThreshold,
			settings.postBloomSoftKnee,
			bloomStrength,
			bloomRadius,
			toneExposure,
			studioOutput ? "PBR Neutral / sRGB" : (settings.postToneAces ? "ACES fit" : "Reinhard"),
			colorContrast,
			colorSaturation,
			colorVibrance,
			colorBlackPoint,
			outputGamma);
		sLoggedBloomSettings = true;
	}
	DirectX::XMMATRIX projection = *ctx.projection;
	Camera& camera = *const_cast<Camera*>(ctx.camera);
	mNode->Draw(ctx.cmd, projection, camera, ctx.colorFormat, ctx.depthFormat, ctx.commandStateCache);
}

void PostProcessRenderer::Shutdown() {
	DeleteNodeCpu(mNode);
	for (ExplosionShockwave& wave : mExplosionShockwaves) {
		wave = {};
	}
	mNextExplosionShockwaveSerial = 1;
}
