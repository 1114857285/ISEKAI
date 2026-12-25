/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
#include "forward_indirect_output.hlsli"
#include "gy31_valley.hlsli"
#include "shadow_receiver_plane.hlsli"
struct PrimitivePixelInput {
	float4 position : SV_POSITION;
	float3 normalWS : NORMAL;
	float3 positionWS : TEXCOORD0;
	float2 texcoord : TEXCOORD1;
	float3 localPosition : TEXCOORD2;
	nointerpolation float4 material : TEXCOORD3;
	float4 textureTransform : TEXCOORD4;
	float4 tangentWS : TEXCOORD5;
	float4 textureUvClampRect : TEXCOORD6;
	float4 surfaceStain : TEXCOORD7;
	float4 color : COLOR0;
};

cbuffer PrimitiveFrameConstants : register(b0) {
	float4x4 ProjectionMatrix;
	float4x4 ViewMatrix;
	float4 CameraPosition;
	float4 EnvironmentLightingParams;
	float4 ReflectionProbeCenter;
	float4 ReflectionProbeExtents;
	float4 PointLightPositionRadius[16];
	float4 PointLightColorIntensity[16];
	float4 PointLightParams;
	float4 FixtureRoomMin[16], FixtureRoomMax[16];
	float4 FixtureBlockerMin[384], FixtureBlockerMax[384];
	float4 FixtureBounce[768];
	float4 FixtureReceiverMin[256], FixtureReceiverMax[256];
};
float4 GetFixtureRoomMin(uint i) {return FixtureRoomMin[i];}
float4 GetFixtureRoomMax(uint i) {return FixtureRoomMax[i];}
float4 GetFixtureBlockerMin(uint i) {return FixtureBlockerMin[i];}
float4 GetFixtureBlockerMax(uint i) {return FixtureBlockerMax[i];}
float4 GetFixtureBounce(uint i) {return FixtureBounce[i];}
float4 GetFixtureReceiverMin(uint i) {return FixtureReceiverMin[i];}
float4 GetFixtureReceiverMax(uint i) {return FixtureReceiverMax[i];}


TextureCube DiffuseIrradianceCubeMap : register(t0);
TextureCube PrefilteredColorCubeMap : register(t1);
Texture2D BRDFLUT : register(t2);
Texture2D BaseColorTexture : register(t3);
Texture2D NormalTexture : register(t4);
Texture2D RoughnessTexture : register(t5);
Texture2D MetallicTexture : register(t6);
Texture2D AoTexture : register(t7);
Texture2D EmissiveTexture : register(t8);
Texture2DArray ShadowMap : register(t9);
SamplerState BaseColorSampler : register(s0);
SamplerComparisonState ShadowSampler : register(s1);

cbuffer ShadowFrameConstants : register(b2) {
	float4x4 ShadowLightViewProjection[4];
	float4 ShadowLightDirection;
	float4 ShadowParams;
	float4 ShadowCascadeSplits;
	float4 ShadowCascadeParams;
	float4x4 FixtureShadowMatrices[12];
	float4 FixtureShadowInfo[16];
};

float4 GetFixtureShadowInfo(uint i) {return FixtureShadowInfo[i];}
float4 FixtureShadowProject(uint i,float3 p) {return mul(FixtureShadowMatrices[i],float4(p,1));}
#if !defined(ISEKAI_CROWN_OPAQUE)
#include "fixture_lighting.hlsli"
#include "diffuse_bounce.hlsli"
#endif
static const float PI = 3.14159265f;

float3 SafeNormalize(float3 value, float3 fallback) {
	return dot(value, value) < 0.000001f ? fallback : normalize(value);
}

float3 FresnelSchlick(float3 f0, float hDotV) {
	return f0 + (float3(1.0f, 1.0f, 1.0f) - f0) * pow(1.0f - hDotV, 5.0f);
}

float3 FresnelRoughness(float3 f0, float nDotV, float roughness) {
	float oneMinusRoughness = 1.0f - roughness;
	return f0 + (max(float3(oneMinusRoughness, oneMinusRoughness, oneMinusRoughness), f0) - f0) * pow(1.0f - nDotV, 5.0f);
}

float ComputeSpecularOcclusion(float ao, float nDotV, float roughness) {
	float exponent = exp2(-16.0f * roughness - 1.0f);
	return saturate(pow(saturate(nDotV + ao), exponent) - 1.0f + ao);
}

float3 BoxProjectReflectionDir(float3 reflectDir, float3 positionWS) {
	float intensity = saturate(ReflectionProbeCenter.w);
	if (intensity <= 0.0001f || ReflectionProbeExtents.w < 0.5f) {
		return reflectDir;
	}
	float3 extents = max(ReflectionProbeExtents.xyz, float3(0.1f, 0.1f, 0.1f));
	float3 center = ReflectionProbeCenter.xyz;
	float3 boxMin = center - extents;
	float3 boxMax = center + extents;
	float3 absDir = max(abs(reflectDir), float3(0.0001f, 0.0001f, 0.0001f));
	float3 safeDir = float3(
		reflectDir.x >= 0.0f ? absDir.x : -absDir.x,
		reflectDir.y >= 0.0f ? absDir.y : -absDir.y,
		reflectDir.z >= 0.0f ? absDir.z : -absDir.z);
	float3 t0 = (boxMin - positionWS) / safeDir;
	float3 t1 = (boxMax - positionWS) / safeDir;
	float3 tFar = max(t0, t1);
	float distanceToBox = max(min(tFar.x, min(tFar.y, tFar.z)), 0.0f);
	float3 localDir = SafeNormalize(positionWS + reflectDir * distanceToBox - center, reflectDir);
	float maxExtent = max(extents.x, max(extents.y, extents.z));
	float probeWeight = saturate(1.0f - length(positionWS - center) / max(maxExtent, 0.001f));
	return SafeNormalize(lerp(reflectDir, localDir, probeWeight * intensity), reflectDir);
}

float SurfaceStainMask(float3 localPosition, float seed, float weaponStain) {
	// Object-space ellipsoids follow the rigid Cube part without texture rewrites.
	// The entity/part seed is already hashed on CPU, so keep this per-pixel path cheap.
	float3 p = localPosition * float3(1.0f, 0.82f, 1.0f);
	float3 centerA = (frac(seed * float3(13.17f, 19.73f, 27.11f) +
		float3(0.13f, 0.47f, 0.79f)) - 0.5f) * 0.46f;
	float3 centerB = float3(-centerA.z, centerA.x * 0.55f, centerA.y) * 0.72f;
	float radiusA = lerp(0.24f, 0.40f, frac(seed * 31.91f + 0.23f));
	float radiusB = lerp(0.16f, 0.29f, frac(seed * 43.17f + 0.61f));
	float lobeA = 1.0f - smoothstep(radiusA * 0.68f, radiusA, length(p - centerA));
	float lobeB = 1.0f - smoothstep(radiusB * 0.62f, radiusB, length(p - centerB));
	float bladeSmear = (1.0f - smoothstep(0.07f, 0.18f, abs(p.x + p.z * 0.36f - centerA.x))) *
		(1.0f - smoothstep(0.30f, 0.64f, abs(p.y - centerA.y)));
	return saturate(max(lobeA, max(lobeB * 0.84f, bladeSmear * weaponStain)));
}

float NormalDistributionGGX(float3 n, float3 h, float roughness) {
	float nDotH = saturate(dot(n, h));
	float r4 = pow(roughness, 4.0f);
	float denom = nDotH * nDotH * (r4 - 1.0f) + 1.0f;
	return r4 / max(PI * denom * denom, 0.0001f);
}

float GeometrySchlickGGX(float nDotX, float roughness) {
	float k = pow(roughness + 1.0f, 2.0f) / 8.0f;
	return nDotX / max(nDotX * (1.0f - k) + k, 0.0001f);
}

float3 AccumulatePointLights(float3 positionWS, float3 normal, float3 viewDir, float3 baseColor, float metallic, float roughness, float3 fresnel0, float nDotV) {
	if (PointLightParams.z < 0.5f) {
		return float3(0.0f, 0.0f, 0.0f);
	}
	uint lightCount = (uint)clamp(PointLightParams.x + 0.5f, 0.0f, 16.0f);
	float globalScale = max(PointLightParams.y, 0.0f);
	float3 result = float3(0.0f, 0.0f, 0.0f);
	[loop]
	for (uint i = 0u; i < lightCount; ++i) {
		float4 positionRadius = PointLightPositionRadius[i];
		float radius = max(positionRadius.w, 0.01f);
		float3 toLight = positionRadius.xyz - positionWS;
		float distanceSq = dot(toLight, toLight);
		float radiusSq = radius * radius;
		if (distanceSq >= radiusSq) {
			continue;
		}
		float distanceToLight = sqrt(max(distanceSq, 0.0001f));
		float3 lightDir = toLight / distanceToLight;
		float nDotL = saturate(dot(normal, lightDir));
		if (nDotL <= 0.0f) {
			continue;
		}
		float3 halfDir = SafeNormalize(lightDir + viewDir, lightDir);
		float hDotV = saturate(dot(halfDir, viewDir));
		float3 ks = FresnelSchlick(fresnel0, hDotV);
		float3 kd = (float3(1.0f, 1.0f, 1.0f) - ks) * (1.0f - metallic);
		float distribution = NormalDistributionGGX(normal, halfDir, roughness);
		float geometry = GeometrySchlickGGX(nDotL, roughness) * GeometrySchlickGGX(nDotV, roughness);
		float3 diffuseColor = kd * baseColor / PI;
		float3 specularColor = (distribution * geometry * ks) / max(4.0f * nDotL * nDotV, 0.0001f);
		float range = saturate(1.0f - distanceSq / radiusSq);
		float rangeAttenuation = range * range;
		float inverseSquare = 1.0f / max(distanceSq, 0.25f);
		float4 colorIntensity = PointLightColorIntensity[i];
		float3 radiance = colorIntensity.rgb * colorIntensity.w * globalScale * rangeAttenuation * inverseSquare
            * FixtureVisibility(i, positionWS, normal, positionRadius.xyz);
		result += (diffuseColor + specularColor) * radiance * nDotL;
	}
	return result;
}

uint ResolveShadowCascadeIndex(float3 positionWS) {
	float viewDepth = mul(ViewMatrix, float4(positionWS, 1.0f)).z;
	uint cascadeCount = (uint)clamp(ShadowCascadeParams.x + 0.5f, 1.0f, 4.0f);
	uint cascadeIndex = 0;
	if (cascadeCount > 1u && viewDepth > ShadowCascadeSplits.x) cascadeIndex = 1u;
	if (cascadeCount > 2u && viewDepth > ShadowCascadeSplits.y) cascadeIndex = 2u;
	if (cascadeCount > 3u && viewDepth > ShadowCascadeSplits.z) cascadeIndex = 3u;
	return min(cascadeIndex, cascadeCount - 1u);
}

float3 ShadowCascadeDebugColor(uint cascadeIndex) {
	if (cascadeIndex == 0u) return float3(1.0f, 0.22f, 0.12f);
	if (cascadeIndex == 1u) return float3(0.15f, 0.95f, 0.20f);
	if (cascadeIndex == 2u) return float3(0.18f, 0.46f, 1.0f);
	return float3(1.0f, 0.82f, 0.10f);
}

float3 ApplyShadowCascadeDebug(float3 color, float3 positionWS) {
	if (ShadowCascadeParams.y < 0.5f || ShadowParams.x < 0.5f) {
		return color;
	}
	const float3 debugColor = ShadowCascadeDebugColor(ResolveShadowCascadeIndex(positionWS));
	return lerp(color, color * 0.45f + debugColor * 0.55f, 0.55f);
}

float SampleSunShadow(float3 positionWS, float3 positionDdx, float3 positionDdy) {
	if (ShadowParams.x < 0.5f) {
		return 1.0f;
	}
	uint cascadeIndex = ResolveShadowCascadeIndex(positionWS);
	uint cascadeCount = (uint)clamp(ShadowCascadeParams.x + 0.5f, 1.0f, 4.0f);
	[loop]
	for (uint sampleCascade = cascadeIndex; sampleCascade < cascadeCount; ++sampleCascade) {
		float4 lightClip = mul(ShadowLightViewProjection[sampleCascade], float4(positionWS, 1.0f));
		if (lightClip.w <= 0.0f) {
			continue;
		}
		float3 ndc = lightClip.xyz / lightClip.w;
		float2 uv = ndc.xy * float2(0.5f, -0.5f) + float2(0.5f, 0.5f);
		if (uv.x <= 0.0f || uv.x >= 1.0f || uv.y <= 0.0f || uv.y >= 1.0f || ndc.z <= 0.0f || ndc.z >= 1.0f) {
			continue;
		}
		float compareDepth = ndc.z - ShadowParams.y;
		float2 receiverGradient = ShadowReceiverDepthGradient(lightClip,
			mul(ShadowLightViewProjection[sampleCascade], float4(positionDdx, 0.0f)),
			mul(ShadowLightViewProjection[sampleCascade], float4(positionDdy, 0.0f)));
		float texelSize = ShadowParams.z;
		uint mapWidth, mapHeight, mapSlices;
		ShadowMap.GetDimensions(mapWidth, mapHeight, mapSlices);
		uint2 mapSize = uint2(mapWidth, mapHeight);
		if (ShadowParams.w < 0.5f) {
			return ShadowReceiverBilinearPCF(ShadowMap, uv, sampleCascade, mapSize, compareDepth, receiverGradient);
		}
#if defined(ISEKAI_CROWN_OPAQUE)
		// ShadowRenderer::BeginFrame emits 0 or 2. Gather the same four
		// depths per footprint, including the shared white-border fallback.
		return ShadowReceiverContactHardening(ShadowMap, uv, sampleCascade, mapSize,
			compareDepth, receiverGradient, ShadowLightViewProjection[sampleCascade], 1.0f, BaseColorSampler);
#else
		[branch]
		if (ShadowParams.w > 1.5f) {
			return ShadowReceiverContactHardening(ShadowMap, uv, sampleCascade, mapSize,
				compareDepth, receiverGradient, ShadowLightViewProjection[sampleCascade], 1.0f);
		}
		float result = 0.0f;
		[unroll]
		for (int y = -1; y <= 1; ++y) {
			[unroll]
			for (int x = -1; x <= 1; ++x) {
				float2 tapOffset = float2((float)x, (float)y) * texelSize;
				result += ShadowReceiverBilinearPCF(ShadowMap, uv + tapOffset, sampleCascade, mapSize, ShadowReceiverTapDepth(compareDepth, receiverGradient, tapOffset), receiverGradient);
			}
		}
		return result / 9.0f;
#endif
	}
	return 1.0f;
}

float BlockSurfaceHash(float2 cell) {
	float3 value = frac(float3(cell.xyx) * float3(0.1031f, 0.1030f, 0.0973f));
	value += dot(value, value.yzx + 33.33f);
	return frac((value.x + value.y) * value.z);
}

float3 ApplyBlockSurfaceMaterial(
	float3 baseColor,
	float3 positionWS,
	float3 localPosition,
	float3 normal,
	float materialKind) {
	const float2 pixelCell = floor(positionWS.xz * 3.15f + materialKind * float2(17.0f, 29.0f));
	const float2 blockCell = floor(positionWS.xz / 1.6f + materialKind * float2(7.0f, 13.0f));
	const float fine = BlockSurfaceHash(pixelCell);
	const float coarse = BlockSurfaceHash(blockCell);
	const float steppedFine = floor(fine * 4.0f) / 3.0f;
	const float pixelFootprint = max(fwidth(positionWS.x), fwidth(positionWS.z));
	const float detailFade = saturate((0.13f - pixelFootprint) / 0.105f);
	const float fineShade = lerp(0.955f, 1.028f, steppedFine);
	float shade = lerp(0.972f, 1.028f, coarse) * lerp(1.0f, fineShade, detailFade);
	float3 result = baseColor * shade;

	// Grass, dry grass and forest floor keep their hue while gaining restrained
	// pixel clusters. Highlights stay close to the material instead of becoming
	// the white confetti produced by geometry overlays.
	if (materialKind < 0.5f) {
		if (fine > 0.88f) result *= lerp(1.0f, float3(0.94f, 1.045f, 0.93f), detailFade);
		else if (fine < 0.10f) result *= lerp(1.0f, float3(0.90f, 0.95f, 0.89f), detailFade);
	}
	else if (materialKind < 1.5f) {
		if (fine > 0.86f) result *= lerp(1.0f, float3(1.045f, 1.025f, 0.92f), detailFade);
		else if (fine < 0.12f) result *= lerp(1.0f, float3(0.91f, 0.90f, 0.84f), detailFade);
	}
	else if (materialKind < 2.5f) {
		if (fine > 0.84f) result *= lerp(1.0f, float3(0.93f, 1.04f, 0.92f), detailFade);
		else if (fine < 0.16f) result *= lerp(1.0f, float3(0.84f, 0.91f, 0.83f), detailFade);
	}
	else if (materialKind < 10.0f) {
		// Scree, highland, ash, frost and sand use chunkier mineral pixels.
		const float mineral = BlockSurfaceHash(floor(positionWS.xz * 2.7f + materialKind * 9.0f));
		const float mineralShade = mineral > 0.76f ? 1.045f : (mineral < 0.14f ? 0.90f : 0.99f);
		result *= lerp(1.0f, mineralShade, detailFade);
	}
	else if (materialKind < 10.5f) {
		// Town road: a warm masonry bond aligned to each oriented road tile.
		const float2 brickCoord = float2(localPosition.x * 4.0f, localPosition.z * 3.2f);
		const float row = floor(brickCoord.y);
		const float2 brickUv = frac(brickCoord + float2(fmod(abs(row), 2.0f) * 0.5f, 0.0f));
		const float mortar = 1.0f - step(0.055f, min(min(brickUv.x, 1.0f - brickUv.x), min(brickUv.y, 1.0f - brickUv.y)));
		result = lerp(result, baseColor * 0.60f, mortar * 0.72f);
	}
	else if (materialKind < 11.5f) {
		// Settlement approach: compacted gravel with weighted mineral pieces.
		if (fine > 0.76f) result *= 1.12f;
		else if (fine < 0.20f) result *= 0.72f;
	}
	else if (materialKind < 12.5f) {
		// Wilderness dirt: organic pixels and two continuous wheel ruts.
		const float rut = 1.0f - smoothstep(0.045f, 0.11f, abs(abs(localPosition.x) - 0.24f));
		result *= lerp(1.0f, 0.72f, rut * 0.64f);
		if (fine > 0.86f) result *= float3(0.92f, 1.04f, 0.86f);
	}
	else {
		// Ruin causeway: fractured old stone, softened by dirt at broken pixels.
		const float crack = BlockSurfaceHash(floor(positionWS.xz * 3.4f + 41.0f));
		if (crack < 0.13f) result *= float3(0.62f, 0.66f, 0.58f);
	}

	// A thin, anti-aliased 1.6m cell seam preserves block readability at strategic
	// distance while surface pixels fade before turning into far-view shimmer.
	if (materialKind < 10.0f) {
		const float2 blockUv = frac(positionWS.xz / 1.6f);
		const float edgeDistance = min(min(blockUv.x, 1.0f - blockUv.x), min(blockUv.y, 1.0f - blockUv.y));
		const float edgeWidth = max(max(fwidth(blockUv.x), fwidth(blockUv.y)) * 1.15f, 0.009f);
		const float blockSeam = 1.0f - smoothstep(0.0f, edgeWidth, edgeDistance);
		result *= lerp(1.0f, 0.84f, blockSeam * 0.72f);
	}

	// Full cube side faces retain a darker earth/stone layer, a defining source of
	// Minecraft-like block readability. Horizontal surfaces remain the focus.
	result *= lerp(0.74f, 1.0f, saturate(normal.y * 1.25f));
	// Strategic-map primitives receive a strong sky/IBL contribution. Compensate
	// only this authored block material so grass, soil and stone keep their hue
	// instead of washing out into mint, cream and near-white.
	return saturate(result * 0.74f);
}

#include "crown_finish.hlsli"

float CharacterRepeatMeters(uint tile) {
	// Artistic scale, not one copy forced across every mesh. XY share one
	// physical unit; anisotropy is painted in the swatch, not from stretching.
	switch(tile) {
	case 1u: return 0.38f; // linen
	case 2u: return 0.43f; // wool
	case 3u: return 0.26f; // leather
	case 4u: return 0.56f; // worked plate
	case 5u: return 0.48f; // wood
	case 6u: return 0.60f; // clean skin
	case 7u: return 0.36f; // hair
	case 8u: return 0.30f; // undercoat
	case 9u: return 0.39f; // scales
	case 10u: return 0.50f; // frost/glass
	case 11u: return 0.82f; // gel
	case 12u: return 0.37f; // horn
	case 13u: return 0.33f; // apron
	case 14u: return 0.45f; // embroidered cloth
	default: return 0.52f; // ground blade
	}
}

float3 CharacterDecodeBaseColor(float3 srgb) {
	return lerp(srgb/12.92f,pow(saturate((srgb+0.055f)/1.055f),2.4f),step(0.04045f,srgb));
}

float2 PaintedChartUv(float2 originPx, float2 meshUv) {
	return (originPx+4.5f+saturate(meshUv)*247.0f)/float2(2048.0f,1280.0f);
}

float2 PaintedTunicUv(float2 meshUv, float isVertical, float frontZ) {
	// Original 1024x512 region. Each painted piece has a four-pixel
	// extruded gutter and is sampled once in its own chart, never mirror tiled.
	float2 chart = isVertical < 0.75f ? float2(1,1) :
		frontZ > 0.75f ? float2(0,0) : frontZ < -0.75f ? float2(1,0) : float2(0,1);
	return PaintedChartUv(float2(512.0f,0.0f)+chart*256.0f,meshUv);
}

float2 PaintedPieceUv(uint piece, float2 uv) {
	if (piece==1u) return PaintedChartUv(float2(256,0),uv);
	if (piece==4u) return PaintedChartUv(float2(256,256),uv);
	// Three posed parts use adjacent intervals of a *single* trouser pattern.
	// The seam therefore does not restart at the knee or resize with the pose.
	if (piece==5u) uv.y*=0.17f;
	else if (piece==2u) uv.y=lerp(0.17f,0.53f,uv.y);
	else uv.y=lerp(0.53f,1.0f,uv.y);
	return PaintedChartUv(float2(0,256),uv);
}

float NearCrowdCoverageThreshold(uint2 pixel) {
	// Jimenez, SIGGRAPH 2014: interleaved gradient noise samples a stable
	// screen pattern without the obvious four-pixel grid of ordered coverage.
	// Do not vary the phase over time without a temporal resolve.
	const float ign=frac(52.9829189f*frac(dot(float2(pixel),float2(0.06711056f,0.00583715f))));
	return clamp(ign,1.0f/4096.0f,1.0f-1.0f/4096.0f);
}

#if defined(ISEKAI_CROWN_OPAQUE)
[earlydepthstencil]
#endif
ForwardLightingOutput main(PrimitivePixelInput input) {
	float3 shadowPositionDdx = ddx(input.positionWS);
	float3 shadowPositionDdy = ddy(input.positionWS);
	float metallic = saturate(input.material.x);
	float roughness = clamp(input.material.y, 0.04f, 1.0f);
	float alpha = saturate(input.material.z);
	float3 normal = SafeNormalize(input.normalWS, float3(0.0f, 1.0f, 0.0f));
	float3 viewDir = SafeNormalize(CameraPosition.xyz - input.positionWS, float3(0.0f, 0.0f, -1.0f));
	float3 lightDir = SafeNormalize(ShadowLightDirection.xyz, float3(0.378f, 0.895f, -0.239f));
	float3 halfDir = SafeNormalize(lightDir + viewDir, lightDir);
	float3 baseColor = input.color.rgb;
#if defined(ISEKAI_CROWN_OPAQUE)
	// Only the procedural finish bit survives appendCube and the fracture
	// corner decoder. A newly exposed core can also clear this bit.
	const uint materialFlags = (uint)input.material.w & 512u;
	const float materialAo = 1.0f;
	const bool clampMaterialUv = false;
	const float2 materialUv = 0;
#else
	// Perspective interpolation of a constant float can drift by a few ulps.
	// Only the dedicated untextured stream uses a handedness below -3.
	const int chart = int(round(-input.tangentWS.w));
	if (chart == 7)
		baseColor = Gy31Soil(input.localPosition.xz, length(input.positionWS - CameraPosition.xyz));
	else if (chart == 8)
		baseColor = Gy31Banner(input.texcoord, baseColor);
	else if (chart == 9)
		baseColor = Gy31Banner(input.texcoord, float3(.024,.086,.175));
	uint materialFlags = (uint)input.material.w;
	const uint cameraNearMode=materialFlags & 0xC00000u;
	// Negative vertex alpha denotes trial friendly occlusion, never a
	// translucent material. Depth and tint stay coupled on retained pixels.
	if(input.color.a < 0)
		clip((-input.color.a-1.0f)-NearCrowdCoverageThreshold(uint2(input.position.xy)));
	[branch] if (cameraNearMode != 0u) {
		// Measured clear-arm case: the NPC scalp reached .05–.33 m from the
		// .10 m near plane. Give those fragments no camera coverage; ordinary
		// actors beyond arm's length are still completely opaque.
		const float3 toEye=CameraPosition.xyz-input.positionWS;
		const float d=length(toEye);
		if (cameraNearMode==0xC00000u) {
			// A queued transition packet handles the complementary inner shell.
			clip(d-0.78f);
		} else if (cameraNearMode==0x800000u) {
			if (d<=0.48f || d>=0.78f) discard;
			// Use authored outward normals, not a global winding change. An
			// interior/rear face of a closed near piece must not tint the ray twice.
			clip(dot(input.normalWS,toEye));
			alpha*=smoothstep(0.48f,0.78f,d);
		} else {
			// If the actual read-only blend pipeline/packet is unavailable, keep
			// the prior usable diagnostic behavior, not a missing stage or cut.
			if (d<=0.48f) discard;
			if (d<0.78f) clip(smoothstep(0.48f,0.78f,d)-NearCrowdCoverageThreshold(uint2(input.position.xy)));
		}
	}
	const bool useCharacterAtlas = (materialFlags & 0x4000u) != 0u;
	const bool useLibraryChart = (materialFlags & 0x200000u) != 0u && useCharacterAtlas;
	const uint characterTile = (materialFlags >> 10u) & 15u;
	float2 materialUv = input.texcoord * input.textureTransform.xy + input.textureTransform.zw;
	float materialAo = 1.0f;
	// WIC uploads color and relief as UNORM. Decode only albedo, not normals or roughness.
	[branch] if (useCharacterAtlas && (characterTile != 0u || useLibraryChart)) {
		const bool paintedTunic = (materialFlags & 0x10000u) != 0u;
		const uint paintPiece = (materialFlags >> 18u) & 7u;
		const bool painted = paintedTunic || (paintPiece>0u && input.textureTransform.z>0.75f);
		float3 tangent = SafeNormalize(input.tangentWS.xyz-normal*dot(normal,input.tangentWS.xyz),float3(1,0,0));
		float3 bitangent = SafeNormalize(cross(normal,tangent)*input.tangentWS.w,float3(0,0,1));
		const bool normalEnabled = (materialFlags & 0x8000u)==0u;
		[branch] if (useLibraryChart || painted) {
			const uint libraryIndex = max(1u, characterTile | ((materialFlags >> 14u) & 16u)) - 1u;
			float2 coord = libraryIndex < 8u ? float2(4u+(libraryIndex&3u), libraryIndex>>2u) :
				float2((libraryIndex-8u)&7u, 2u+((libraryIndex-8u)>>3u));
			// Cloth, leather, plate and weapon surface swatches use physical
			// dimensions, not one stretched square per limb face. Individual
			// props and the original tailored garments keep authored UV charts.
			float2 libraryUv = input.texcoord;
			float2 unwrappedUv = input.texcoord;
			float2 normalOrientation = 1.0f;
			if (useLibraryChart && libraryIndex < 24u) {
				const float metersPerSwatch = libraryIndex >= 18u && libraryIndex <= 22u ? 0.82f :
					libraryIndex >= 12u ? 0.50f : libraryIndex == 5u ? 0.55f : 0.41f;
				unwrappedUv = 0.5f + (input.texcoord - 0.5f) * max(input.textureTransform.xy, 0.001f) / metersPerSwatch;
				normalOrientation = 1.0f - 2.0f * step(0.5f, frac(floor(unwrappedUv) * 0.5f));
				libraryUv = 0.5f + (frac(unwrappedUv) - 0.5f) * normalOrientation;
			}
			float2 uv = useLibraryChart ? PaintedChartUv(coord*256.0f,libraryUv) :
				paintedTunic ? PaintedTunicUv(input.texcoord,input.textureTransform.z,input.textureTransform.w) :
				PaintedPieceUv(paintPiece,input.texcoord);
			float pixelSpan = max(fwidth(unwrappedUv.x),fwidth(unwrappedUv.y));
			float weight = 1.0f-smoothstep(0.045f,0.18f,pixelSpan);
			float relief = normalEnabled ? 1.0f-smoothstep(0.012f,0.041f,pixelSpan) : 0.0f;
			[branch] if (weight>0.0f) {
				float3 pigment = CharacterDecodeBaseColor(BaseColorTexture.SampleLevel(BaseColorSampler,uv,0.0f).rgb);
				float3 orm = RoughnessTexture.SampleLevel(BaseColorSampler,uv,0.0f).rgb;
				if (useLibraryChart) baseColor = lerp(baseColor,pigment * lerp(1.0f,input.color.rgb,0.18f),weight);
				else baseColor *= lerp(1.0f,saturate(pigment / 0.73f),weight);
				roughness = clamp(lerp(roughness,orm.g,weight),0.04f,1.0f);
				metallic = saturate(lerp(metallic,orm.b,weight));
				materialAo = lerp(1.0f, orm.r, weight);
				[branch] if(relief>0.0f) {
					float3 surface = NormalTexture.SampleLevel(BaseColorSampler,uv,0.0f).rgb;
					float2 slope = (surface.xy*255.0f-128.0f)/127.0f * normalOrientation * relief;
					normal = SafeNormalize(slope.x*tangent+slope.y*bitangent+max(.05f,surface.z*2.0f-1.0f)*normal,normal);
				}
			}
		} else {
		float2 meters = max(input.textureTransform.xy,0.001f);
		float2 repeats = input.texcoord * (meters / CharacterRepeatMeters(characterTile));
		// Mirror-repeat inside one swatch (not the whole atlas). Flip the two
		// tangent normal components on reflected repeats. Derivatives are taken
		// before wrapping, so a tile seam cannot cause a fake far mip.
		float2 mirroredSign = 1.0f-2.0f*step(0.5f,frac(floor(repeats)*0.5f));
		float2 mirroredUv = lerp(1.0f-frac(repeats),frac(repeats),mirroredSign*0.5f+0.5f);
		float2 footprint = max(abs(ddx(repeats)),abs(ddy(repeats))) * 57.0f;
		float detail = 1.0f - smoothstep(1.15f,4.50f,max(footprint.x,footprint.y));
		[branch] if (detail > 0.0f) {
			float2 tile = float2(characterTile & 3u, characterTile >> 2u);
			float2 texel = tile*64.0f + 3.5f + mirroredUv*57.0f;
			float2 uv = texel / float2(2048.0f,1280.0f);
			float4 surface = NormalTexture.SampleLevel(BaseColorSampler,uv,0.0f);
			float strength = normalEnabled ? detail : 0.0f;
			float3 normalTS = float3((surface.xy*255.0f-128.0f)/127.0f * mirroredSign * strength,max(.05f,surface.z*2.0f-1.0f));
			normal = SafeNormalize(normalTS.x*tangent+normalTS.y*bitangent+normalTS.z*normal,normal);
			float3 detailPaint=CharacterDecodeBaseColor(BaseColorTexture.SampleLevel(BaseColorSampler,uv,0.0f).rgb);
			baseColor *= lerp(1.0f,detailPaint,detail);
			roughness = clamp(lerp(roughness,surface.a,detail),0.04f,1.0f);
		}
		}
	}
	// Ordinary primitive/glTF material slots keep their own paths and samplers.
	// Atlas SRVs are also present on flat/direct instances sharing the draw.
	const bool clampMaterialUv = (materialFlags & 128u) != 0u;
	if (clampMaterialUv) {
		float2 uvMin = saturate(min(input.textureUvClampRect.xy, input.textureUvClampRect.zw));
		float2 uvMax = saturate(max(input.textureUvClampRect.xy, input.textureUvClampRect.zw));
		float2 uvSpan = max(uvMax - uvMin, float2(0.0005f, 0.0005f));
		float2 uvInset = min(uvSpan * 0.0015f, float2(0.0015f, 0.0015f));
		materialUv = clamp(materialUv, uvMin + uvInset, uvMax - uvInset);
	}
	if (!useCharacterAtlas && (materialFlags & 2u) != 0u) {
		baseColor *= clampMaterialUv
			? BaseColorTexture.SampleLevel(BaseColorSampler, materialUv, 0.0f).rgb
			: BaseColorTexture.Sample(BaseColorSampler, materialUv).rgb;
	}
	if (!useCharacterAtlas && (materialFlags & 4u) != 0u) {
		float3 tangent = SafeNormalize(input.tangentWS.xyz, float3(1.0f, 0.0f, 0.0f));
		float3 bitangent = SafeNormalize(cross(normal, tangent) * input.tangentWS.w, float3(0.0f, 0.0f, 1.0f));
		float3 normalTS = (clampMaterialUv
			? NormalTexture.SampleLevel(BaseColorSampler, materialUv, 0.0f).xyz
			: NormalTexture.Sample(BaseColorSampler, materialUv).xyz) * 2.0f - 1.0f;
		normal = SafeNormalize(normalTS.x * tangent + normalTS.y * bitangent + normalTS.z * normal, normal);
	}
	if (!useCharacterAtlas && (materialFlags & 8u) != 0u) {
		roughness = clamp(clampMaterialUv
			? RoughnessTexture.SampleLevel(BaseColorSampler, materialUv, 0.0f).r
			: RoughnessTexture.Sample(BaseColorSampler, materialUv).r, 0.04f, 1.0f);
	}
	if ((materialFlags & 16u) != 0u) {
		metallic = saturate(clampMaterialUv
			? MetallicTexture.SampleLevel(BaseColorSampler, materialUv, 0.0f).r
			: MetallicTexture.Sample(BaseColorSampler, materialUv).r);
	}
	if ((materialFlags & 1u) != 0u) {
		float3 localDir = normalize(input.localPosition + float3(1e-5f, 1e-5f, 1e-5f));
		float meridian = 1.0f - smoothstep(0.025f, 0.075f, abs(localDir.x));
		float tiltedBand = 1.0f - smoothstep(0.025f, 0.070f, abs(localDir.x + localDir.y * 0.35f - 0.18f));
		float capDot = 1.0f - smoothstep(0.12f, 0.20f, length(localDir.xy - float2(0.34f, 0.22f)));
		float marker = saturate(max(max(meridian * 0.55f, tiltedBand), capDot));
		baseColor = lerp(baseColor, float3(0.04f, 0.07f, 0.10f), marker * 0.82f);
	}
	if ((materialFlags & 256u) != 0u && input.surfaceStain.x > 0.001f) {
		float bloodAmount = saturate(input.surfaceStain.x);
		float stainPattern = SurfaceStainMask(input.localPosition, input.surfaceStain.y, input.surfaceStain.w);
		// Amount controls both coverage and opacity. The old path multiplied a small
		// first-hit amount into the mask a second time, reducing ordinary blood to
		// roughly 14% visibility. Keep early hits localized but clearly readable;
		// accumulated damage progressively exposes the irregular outer lobes.
		float coverageThreshold = lerp(0.34f, 0.035f, bloodAmount);
		float stainMask = saturate((stainPattern - coverageThreshold) * 2.15f) *
			lerp(0.56f, 1.0f, bloodAmount);
		float wetness = saturate(input.surfaceStain.z);
		float3 driedBlood = float3(0.125f, 0.004f, 0.003f);
		float3 wetBlood = float3(0.390f, 0.016f, 0.010f);
		baseColor = lerp(baseColor, lerp(driedBlood, wetBlood, wetness), stainMask * 0.94f);
		roughness = lerp(roughness, lerp(0.86f, 0.24f, wetness), stainMask * 0.84f);
		metallic *= 1.0f - stainMask * 0.55f;
	}
#endif
	[branch] if ((materialFlags & 512u) != 0u && input.textureTransform.w < -32.5f) {
		CrownStone(input,shadowPositionDdx,shadowPositionDdy,normal,baseColor,roughness);
	}
	else if ((materialFlags & 512u) != 0u) {
#if defined(ISEKAI_CROWN_OPAQUE)
		// Unbound stone chips have the default UV bias (.72,.72,0,0).
		const float blockMaterialKind = 0.0f;
#else
		const float blockMaterialKind = max(0.0f, input.textureTransform.x - 16.0f);
#endif
		baseColor = ApplyBlockSurfaceMaterial(
			baseColor,
			input.positionWS,
			input.localPosition,
			normal,
			blockMaterialKind);
		roughness = max(roughness, 0.88f);
	}
	float3 fresnel0 = lerp(float3(0.04f, 0.04f, 0.04f), baseColor, metallic);
	float nDotV = saturate(dot(normal, viewDir));
	float nDotL = saturate(dot(normal, lightDir));
	float hDotV = saturate(dot(halfDir, viewDir));
	float rawShadow = SampleSunShadow(input.positionWS, shadowPositionDdx, shadowPositionDdy);
	float shadowStrength = saturate(ShadowLightDirection.w);
	float shadowFactor = lerp(1.0f, rawShadow, shadowStrength);

	float3 color = float3(0.0f, 0.0f, 0.0f);
	if (nDotL > 0.0f) {
		float3 ks = FresnelSchlick(fresnel0, hDotV);
		float3 kd = (float3(1.0f, 1.0f, 1.0f) - ks) * (1.0f - metallic);
		float distribution = NormalDistributionGGX(normal, halfDir, roughness);
		float geometry = GeometrySchlickGGX(nDotL, roughness) * GeometrySchlickGGX(nDotV, roughness);
		float3 diffuseColor = kd * baseColor / PI;
		float3 specularColor = (distribution * geometry * ks) / max(4.0f * nDotL * nDotV, 0.0001f);
		color += (diffuseColor + specularColor) * nDotL * 2.0f * shadowFactor * (1.0-FixturePresentationSuppression(input.positionWS));
	}
	color += AccumulatePointLights(input.positionWS, normal, viewDir, baseColor, metallic, roughness, fresnel0, nDotV);

	float3 ambientKs = FresnelRoughness(fresnel0, nDotV, roughness);
	float3 ambientKd = (float3(1.0f, 1.0f, 1.0f) - ambientKs) * (1.0f - metallic);
	float2 envScale = FixtureEnvironmentScale(input.positionWS, EnvironmentLightingParams.xy);
	float envDiffuseScale = envScale.x;
	float envSpecularScale = envScale.y;
	float envSpecularOcclusionStrength = saturate(EnvironmentLightingParams.z);
	float envShadowOcclusionStrength = saturate(EnvironmentLightingParams.w);
	float ao = materialAo;
	if ((materialFlags & 32u) != 0u) {
		ao = saturate(clampMaterialUv
			? AoTexture.SampleLevel(BaseColorSampler, materialUv, 0.0f).r
			: AoTexture.Sample(BaseColorSampler, materialUv).r);
	}
	float3 diffuseLight = DiffuseIrradianceCubeMap.Sample(BaseColorSampler, normal).rgb;
	float3 ambientDiffuse = ambientKd * diffuseLight * baseColor * envDiffuseScale * ao;
	float2 brdf = BRDFLUT.Sample(BaseColorSampler, float2(nDotV, roughness)).rg;
	float3 reflectDir = BoxProjectReflectionDir(SafeNormalize(reflect(-viewDir, normal), normal), input.positionWS);
	float3 prefilteredColor = PrefilteredColorCubeMap.SampleLevel(BaseColorSampler, reflectDir, roughness * 4.0f).rgb;
	// Crown Fall uses a sunlit gold court. Account for its warm local
	// interreflection where the generic probe sees only sky and trees.
	[branch] if ((materialFlags & 512u) != 0u && input.textureTransform.w < -32.5f && metallic > .2f) {
		float gilded=smoothstep(.22f,.63f,metallic)*smoothstep(.05f,.27f,baseColor.g-baseColor.b);
		float irradiance=dot(prefilteredColor,float3(.2126f,.7152f,.0722f));
		prefilteredColor=lerp(prefilteredColor,float3(1.15f,.96f,.75f)*irradiance,gilded*.81f);
		color+=CrownGlints(input,normal,halfDir,shadowPositionDdx,shadowPositionDdy,
			nDotL,shadowFactor,metallic,baseColor);
	}
	float specularOcclusion = ComputeSpecularOcclusion(ao, nDotV, roughness);
	float3 ambientSpecular = prefilteredColor * (fresnel0 * brdf.x + brdf.y) * envSpecularScale *
		lerp(1.0f, specularOcclusion, envSpecularOcclusionStrength);
	float ambientProxyWeight = SunAmbientProxyWeight(SafeNormalize(input.normalWS, normal), lightDir);
	float ambientShadow = lerp(1.0f, max(0.30f, shadowFactor), shadowStrength * envShadowOcclusionStrength * ambientProxyWeight);
	color += (ambientDiffuse + ambientSpecular) * ambientShadow;
	float3 indirectDiffuse = ambientDiffuse * ambientShadow;
	float3 fixtureDiffuse = EvaluateFixtureBounce(input.positionWS, normal) *
		baseColor * (1.0f - metallic) * (0.96f / PI) * ao;
	color += fixtureDiffuse;
	indirectDiffuse += fixtureDiffuse;
	if ((materialFlags & 64u) != 0u) {
		color += clampMaterialUv
			? EmissiveTexture.SampleLevel(BaseColorSampler, materialUv, 0.0f).rgb
			: EmissiveTexture.Sample(BaseColorSampler, materialUv).rgb;
	}
	color = ApplyShadowCascadeDebug(color, input.positionWS);

#if defined(ISEKAI_CROWN_OPAQUE)
	// The optional R16 second target records the visible rigid slot in
	// the same depth-tested draw, without another pass over the city.
	return MakeForwardLightingOutput(float4(color, alpha), float3(input.textureUvClampRect.x,0,0));
#else
	indirectDiffuse *= ForwardCascadeDebugIndirectScale(ShadowCascadeParams.y, ShadowParams.x);
	if (alpha < 1.0f) return MakeForwardLightingOutput(float4(color, alpha), indirectDiffuse);
	return MakeOpaqueSurfaceOutput(float4(color, alpha), indirectDiffuse, input.normalWS, roughness);
#endif
}
