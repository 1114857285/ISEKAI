/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
#include "forward_indirect_output.hlsli"
#include "shadow_receiver_plane.hlsli"
struct TerrainPixelInput {
	float4 position : SV_POSITION;
	float3 normalWS : NORMAL;
	float3 positionWS : TEXCOORD0;
	float2 texcoord : TEXCOORD1;
	float4 layerWeights : TEXCOORD2;
};

cbuffer TerrainFrameConstants : register(b0) {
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


cbuffer TerrainObjectConstants : register(b1) {
	float4x4 WorldMatrix;
	float4x4 NormalWorldMatrix;
	float4 LayerColor0;
	float4 LayerColor1;
	float4 LayerColor2;
	float4 LayerColor3;
	float4 LayerMaterial0;
	float4 LayerMaterial1;
	float4 LayerMaterial2;
	float4 LayerMaterial3;
	float4 LayerExtra0;
	float4 LayerExtra1;
	float4 LayerExtra2;
	float4 LayerExtra3;
	float4 LayerHeightStrengths; // parallax strengths, or width/height ratios for AUTHORED_PBR
	float4 MaterialFactors;
	float4 ParallaxParams;
	float4 VertexRoadDetail; // vertex road parameters, or pinned material origin XZ for AUTHORED_PBR
};

TextureCube DiffuseIrradianceCubeMap : register(t0);
TextureCube PrefilteredColorCubeMap : register(t1);
Texture2D BRDFLUT : register(t2);
Texture2D TerrainLayerTexture0 : register(t3);
Texture2D TerrainLayerTexture1 : register(t4);
Texture2D TerrainLayerTexture2 : register(t5);
Texture2D TerrainLayerTexture3 : register(t6);
Texture2D TerrainLayerNormal0 : register(t7);
Texture2D TerrainLayerNormal1 : register(t8);
Texture2D TerrainLayerNormal2 : register(t9);
Texture2D TerrainLayerNormal3 : register(t10);
Texture2D TerrainLayerOrm0 : register(t11);
Texture2D TerrainLayerOrm1 : register(t12);
Texture2D TerrainLayerOrm2 : register(t13);
Texture2D TerrainLayerOrm3 : register(t14);
Texture2D TerrainLayerHeight0 : register(t15);
Texture2D TerrainLayerHeight1 : register(t16);
Texture2D TerrainLayerHeight2 : register(t17);
Texture2D TerrainLayerHeight3 : register(t18);
Texture2DArray ShadowMap : register(t19);
SamplerState TerrainSampler : register(s0);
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

#if defined(TERRAIN_EXACT_LAYER_MASK)
cbuffer TerrainExactLayerConstants : register(b3) {
	uint TerrainExactLayerMask;
};
#endif

float4 GetFixtureShadowInfo(uint i) {return FixtureShadowInfo[i];}
float4 FixtureShadowProject(uint i,float3 p) {return mul(FixtureShadowMatrices[i],float4(p,1));}
#include "fixture_lighting.hlsli"
#include "diffuse_bounce.hlsli"
static const float PI = 3.14159265f;
static const float3 TerrainSunColor = float3(1.0f, 1.0f, 1.0f);
static const float TerrainSunIntensity = 2.0f;
static const float TerrainAmbientIntensity = 1.0f;
static const float TerrainSpecularVisibilityBoost = 1.0f;

float3 SafeNormalize(float3 value, float3 fallback) {
	return dot(value, value) < 0.000001f ? fallback : normalize(value);
}

float3 FresnelSchlick(float3 f0, float hDotV) {
	return f0 + (float3(1.0f, 1.0f, 1.0f) - f0) * pow(1.0f - hDotV, 5.0f);
}

float3 SRGBToLinear(float3 color) {
	return pow(saturate(color), float3(2.2f, 2.2f, 2.2f));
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

float3 ResolveLayerBaseColor(float3 textureColor, float4 layerColor, float4 layerMaterial) {
	float textureWeight = saturate(layerMaterial.w * MaterialFactors.x);
	return lerp(layerColor.rgb, textureColor, textureWeight);
}

float TerrainLayerUvScale(float layerTiling) {
	return max(layerTiling, 0.01f) / max(MaterialFactors.w, 0.01f);
}

float TerrainLayerTileWorldSize(float layerTiling) {
	return max(MaterialFactors.w, 0.01f) / max(layerTiling, 0.01f);
}

float2 TerrainFlatUvXZ(float3 positionWS, float layerTiling) {
	return positionWS.xz * TerrainLayerUvScale(layerTiling);
}

float TerrainHash21(float2 value) {
	value = frac(value * float2(123.34f, 456.21f));
	value += dot(value, value + 45.32f);
	return frac(value.x * value.y);
}

float TerrainValueNoise(float2 value) {
	float2 cell = floor(value);
	float2 local = frac(value);
	float2 smoothLocal = local * local * (3.0f - 2.0f * local);
	float n00 = TerrainHash21(cell);
	float n10 = TerrainHash21(cell + float2(1.0f, 0.0f));
	float n01 = TerrainHash21(cell + float2(0.0f, 1.0f));
	float n11 = TerrainHash21(cell + float2(1.0f, 1.0f));
	float nx0 = lerp(n00, n10, smoothLocal.x);
	float nx1 = lerp(n01, n11, smoothLocal.x);
	return lerp(nx0, nx1, smoothLocal.y);
}

float2 TerrainRotateUv(float2 uv, float radians) {
	float s = sin(radians);
	float c = cos(radians);
	return float2(uv.x * c - uv.y * s, uv.x * s + uv.y * c);
}

float TerrainAntiTileStrength(float layerTiling) {
	return lerp(0.10f, 0.30f, saturate((layerTiling - 8.0f) / 32.0f));
}

float2 TerrainAntiTileUv(float2 uv, float3 positionWS, float layerTiling, float channelSeed) {
	const float tileWorld = TerrainLayerTileWorldSize(layerTiling);
	const float macroWorld = clamp(tileWorld * 7.5f, 9.0f, 42.0f);
	float2 macroCoord = positionWS.xz / macroWorld;
	float n0 = TerrainValueNoise(macroCoord + float2(channelSeed, channelSeed * 1.37f));
	float n1 = TerrainValueNoise(macroCoord * 1.31f + float2(channelSeed * 2.11f + 13.7f, channelSeed * 0.73f + 5.3f));
	float strength = TerrainAntiTileStrength(layerTiling);
	float2 uvWarp = float2(n0 - 0.5f, n1 - 0.5f) * strength;
	float rotation = (n1 - 0.5f) * strength * 0.34f;
	return TerrainRotateUv(uv, rotation) + uvWarp;
}

float3 TerrainMacroColorVariation(float3 positionWS, float layerTiling, float channelSeed) {
	const float tileWorld = TerrainLayerTileWorldSize(layerTiling);
	const float macroWorld = clamp(tileWorld * 15.0f, 18.0f, 72.0f);
	float n0 = TerrainValueNoise(positionWS.xz / macroWorld + float2(channelSeed * 0.19f, channelSeed * 0.41f));
	float n1 = TerrainValueNoise(positionWS.xz / (macroWorld * 0.57f) + float2(channelSeed + 31.0f, channelSeed * 0.53f + 9.0f));
	float strength = lerp(0.08f, 0.18f, saturate((layerTiling - 8.0f) / 32.0f));
	float shade = 1.0f + (n0 - 0.5f) * strength + (n1 - 0.5f) * strength * 0.45f;
	float warmCool = (n1 - 0.5f) * strength * 0.30f;
	return float3(shade + warmCool, shade + warmCool * 0.18f, shade - warmCool);
}

float3 TerrainTriplanarWeights(float3 normalWS) {
	float3 weights = pow(abs(normalWS), float3(4.0f, 4.0f, 4.0f));
	return weights / max(weights.x + weights.y + weights.z, 0.0001f);
}

float TerrainBaseSlopeBlend(float3 normalWS) {
	return saturate((1.0f - abs(normalWS.y) - 0.10f) / 0.35f);
}

#define DEFINE_TERRAIN_BASE_COLOR_SAMPLER(FUNC_NAME, TEXTURE_NAME, CHANNEL_SEED) \
float3 FUNC_NAME(float3 positionWS, float3 normalWS, float layerTiling) { \
	const float scale = TerrainLayerUvScale(layerTiling); \
	const float2 uvTop = TerrainAntiTileUv(positionWS.xz * scale, positionWS, layerTiling, CHANNEL_SEED); \
	const float3 topColor = SRGBToLinear(TEXTURE_NAME.Sample(TerrainSampler, uvTop).rgb); \
	const float slopeBlend = TerrainBaseSlopeBlend(normalWS); \
	const float3 macroColor = TerrainMacroColorVariation(positionWS, layerTiling, CHANNEL_SEED); \
	if (slopeBlend <= 0.001f) { \
		return saturate(topColor * macroColor); \
	} \
	const float3 triWeights = TerrainTriplanarWeights(normalWS); \
	const float3 xColor = SRGBToLinear(TEXTURE_NAME.Sample(TerrainSampler, TerrainAntiTileUv(positionWS.zy * scale, positionWS, layerTiling, CHANNEL_SEED + 5.0f)).rgb); \
	const float3 zColor = SRGBToLinear(TEXTURE_NAME.Sample(TerrainSampler, TerrainAntiTileUv(positionWS.xy * scale, positionWS, layerTiling, CHANNEL_SEED + 11.0f)).rgb); \
	const float3 triplanarColor = xColor * triWeights.x + topColor * triWeights.y + zColor * triWeights.z; \
	return saturate(lerp(topColor, triplanarColor, slopeBlend) * macroColor); \
}

#define DEFINE_TERRAIN_BASE_COLOR_TOP_SAMPLER(FUNC_NAME, TEXTURE_NAME, CHANNEL_SEED) \
float3 FUNC_NAME(float2 uv, float3 positionWS, float layerTiling) { \
	return saturate(SRGBToLinear(TEXTURE_NAME.Sample(TerrainSampler, uv).rgb) * TerrainMacroColorVariation(positionWS, layerTiling, CHANNEL_SEED)); \
}

DEFINE_TERRAIN_BASE_COLOR_SAMPLER(SampleTerrainBaseColor0, TerrainLayerTexture0, 3.0f)
DEFINE_TERRAIN_BASE_COLOR_SAMPLER(SampleTerrainBaseColor1, TerrainLayerTexture1, 17.0f)
DEFINE_TERRAIN_BASE_COLOR_SAMPLER(SampleTerrainBaseColor2, TerrainLayerTexture2, 41.0f)
DEFINE_TERRAIN_BASE_COLOR_SAMPLER(SampleTerrainBaseColor3, TerrainLayerTexture3, 71.0f)
DEFINE_TERRAIN_BASE_COLOR_TOP_SAMPLER(SampleTerrainTopBaseColor0, TerrainLayerTexture0, 3.0f)
DEFINE_TERRAIN_BASE_COLOR_TOP_SAMPLER(SampleTerrainTopBaseColor1, TerrainLayerTexture1, 17.0f)
DEFINE_TERRAIN_BASE_COLOR_TOP_SAMPLER(SampleTerrainTopBaseColor2, TerrainLayerTexture2, 41.0f)
DEFINE_TERRAIN_BASE_COLOR_TOP_SAMPLER(SampleTerrainTopBaseColor3, TerrainLayerTexture3, 71.0f)

float2 TerrainParallaxUvImpl(Texture2D heightTexture, float2 uv, float3 positionWS, float3 geomNormal, float3 viewDir, float layerWeight, float layerHeightStrength) {
	const float parallaxDistance = ParallaxParams.x;
	const float globalStrength = ParallaxParams.y;
	const float layerWeightFade = smoothstep(0.30f, 0.82f, saturate(layerWeight));
	const float effectiveStrength = globalStrength * layerHeightStrength * layerWeightFade;
	if (parallaxDistance <= 0.001f || effectiveStrength <= 0.0001f || MaterialFactors.x <= 0.001f) {
		return uv;
	}
	const float flatSurfaceFade = smoothstep(0.42f, 0.88f, abs(geomNormal.y));
	const float cameraDistance = length(CameraPosition.xyz - positionWS);
	const float distanceFade = 1.0f - smoothstep(0.0f, 1.0f, cameraDistance / max(parallaxDistance, 0.001f));
	const float viewNoL = saturate(dot(viewDir, geomNormal));
	const float grazingFade = smoothstep(0.24f, 0.58f, viewNoL);
	const float strength = effectiveStrength * flatSurfaceFade * distanceFade * grazingFade;
	if (strength <= 0.0001f) {
		return uv;
	}
	const float viewZ = max(viewNoL, 0.26f);
	const float2 viewXY = float2(dot(viewDir, float3(1.0f, 0.0f, 0.0f)), dot(viewDir, float3(0.0f, 0.0f, 1.0f)));
	const float viewAngle = 1.0f - saturate(viewZ);
	const int layerCount = (int)round(clamp(lerp(ParallaxParams.z, ParallaxParams.w, viewAngle), 1.0f, 64.0f));
	const float layerDepth = 1.0f / (float)layerCount;
	const float mipFade = saturate(cameraDistance / max(parallaxDistance, 0.001f));
	const float heightMip = lerp(0.0f, 1.75f, mipFade) + (1.0f - grazingFade) * 0.75f;
	const float2 deltaUv = viewXY / viewZ * strength / (float)layerCount;
	float2 currentUv = uv;
	float currentLayerDepth = 0.0f;
	float currentHeight = heightTexture.SampleLevel(TerrainSampler, currentUv, heightMip).r;
	[loop]
	for (int i = 0; i < 64; ++i) {
		if (i >= layerCount || currentLayerDepth >= currentHeight) {
			break;
		}
		currentUv -= deltaUv;
		currentLayerDepth += layerDepth;
		currentHeight = heightTexture.SampleLevel(TerrainSampler, currentUv, heightMip).r;
	}
	float2 previousUv = currentUv + deltaUv;
	float previousHeight = heightTexture.SampleLevel(TerrainSampler, previousUv, heightMip).r;
	float afterDepth = currentHeight - currentLayerDepth;
	float beforeDepth = previousHeight - currentLayerDepth + layerDepth;
	float blend = saturate(afterDepth / max(afterDepth - beforeDepth, 0.0001f));
	float2 refinedUv = lerp(currentUv, previousUv, blend);

	float2 lowUv = currentUv;
	float lowDepth = currentLayerDepth;
	float2 highUv = previousUv;
	float highDepth = currentLayerDepth - layerDepth;
	[unroll]
	for (int refine = 0; refine < 3; ++refine) {
		float2 midUv = (lowUv + highUv) * 0.5f;
		float midDepth = (lowDepth + highDepth) * 0.5f;
		float midHeight = heightTexture.SampleLevel(TerrainSampler, midUv, heightMip).r;
		if (midDepth >= midHeight) {
			lowUv = midUv;
			lowDepth = midDepth;
		}
		else {
			highUv = midUv;
			highDepth = midDepth;
		}
	}
	refinedUv = (lowUv + highUv) * 0.5f;
	return lerp(uv, refinedUv, saturate(strength * 40.0f));
}

float3 ResolveLayerNormal(float3 textureNormal, float normalStrength, float3 geomNormal, float3 tangent, float3 bitangent) {
	float3 tangentNormal = textureNormal * 2.0f - 1.0f;
	tangentNormal.xy *= min(max(normalStrength, 0.0f) * MaterialFactors.y, 2.0f);
	tangentNormal.z = max(tangentNormal.z, 0.001f);
	return SafeNormalize(
		tangent * tangentNormal.x +
		bitangent * tangentNormal.y +
		geomNormal * tangentNormal.z,
		geomNormal);
}

float ResolveLayerRoughness(float ormRoughness, float4 layerMaterial, float4 layerExtra) {
	return lerp(layerMaterial.y, ormRoughness, saturate(layerExtra.y * MaterialFactors.z));
}

float ResolveLayerMetallic(float ormMetallic, float4 layerMaterial, float4 layerExtra) {
	return lerp(layerMaterial.x, ormMetallic, saturate(layerExtra.z * MaterialFactors.z));
}

float ResolveLayerAo(float ormAo, float4 layerExtra) {
	return lerp(1.0f, ormAo, saturate(layerExtra.w * MaterialFactors.z));
}

float3 AccumulatePointLights(float3 positionWS, float3 normal, float3 viewDir, float3 baseColor, float metallic, float roughness, float3 fresnel0, float nDotV, float ao) {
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
		result += (diffuseColor * lerp(0.70f, 1.0f, ao) + specularColor * TerrainSpecularVisibilityBoost) * radiance * nDotL;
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

float SampleSunShadow(float3 positionWS, float3 positionDdx, float3 positionDdy, float receiverBiasScale) {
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
		float compareDepth = ndc.z - ShadowParams.y * max(receiverBiasScale, 1.0f);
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
		[branch]
		if (ShadowParams.w > 1.5f) {
			return ShadowReceiverContactHardening(ShadowMap, uv, sampleCascade, mapSize,
				compareDepth, receiverGradient, ShadowLightViewProjection[sampleCascade], 1.0f
#if defined(SHADOW_RECEIVER_GATHER_SOFT)
				, TerrainSampler
#endif
				);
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
	}
	return 1.0f;
}

#if defined(TERRAIN_VERTEX_MATERIALS_ONLY)
float GroundHash(float2 p) {
	float3 h=frac(float3(p.x,p.y,p.x)*0.1031f);
	h+=dot(h,h.yzx+33.33f);
	return frac((h.x+h.y)*h.z);
}
#if defined(TERRAIN_GREENFALL_GROUND)
float GroundNoise(float2 p) {
	float2 id=floor(p), t=frac(p);
	t=t*t*(3.0f-2.0f*t);
	return lerp(lerp(GroundHash(id),GroundHash(id+float2(1,0)),t.x),
		lerp(GroundHash(id+float2(0,1)),GroundHash(id+1.0f),t.x),t.y);
}
#endif
float3 ResolvePaintedRoadColor(float2 worldXZ, float2 footprintMeters, float paintWeight) {
	float3 plainRoad = LayerColor3.rgb;
	float3 result = plainRoad;
	[branch]
	if (min(VertexRoadDetail.z, VertexRoadDetail.w) > 0.0f) {
		float2 stoneMeters = VertexRoadDetail.zw;
		float2 footprint = footprintMeters / stoneMeters;
		float detail = (1.0f - smoothstep(0.22f, 0.75f, max(footprint.x, footprint.y))) *
			smoothstep(0.25f, 0.70f, paintWeight) *
			smoothstep(0.0f, max(VertexRoadDetail.y, 0.01f), worldXZ.x - VertexRoadDetail.x);
		[branch]
		if (detail > 0.0f) {
			float2 uv = worldXZ / stoneMeters;
			uv.x += frac(floor(uv.y) * 0.5f); // stagger every other course by half a stone
			float2 id = floor(uv);
			float2 edgeMeters = (0.5f - abs(frac(uv) - 0.5f)) * stoneMeters;
			float2 antiAlias = clamp(footprintMeters * 0.5f, 0.001f, stoneMeters * 0.20f);
			float2 onStone = smoothstep(max(0.0f, 0.010f - antiAlias), 0.010f + antiAlias, edgeMeters);
			float variation = GroundHash(id);
			float3 stone = plainRoad * float3(1.02f, 1.0f, 0.96f) * lerp(0.78f, 0.98f, variation);
			float3 mortar = plainRoad * 0.56f;
			result = lerp(plainRoad, lerp(mortar, stone, onStone.x * onStone.y), detail);
		}
	}
	return result;
}
#endif

#if defined(TERRAIN_STOCHASTIC_PASTURE)
#include "terrain_stochastic_pasture.hlsli"
#endif

#if defined(TERRAIN_EXACT_LAYER_MASK)
float2 TerrainExactAuthoredUv(float3 materialPosition, float tiling, float seed, float aspect) {
	float2 uv = TerrainAntiTileUv(TerrainFlatUvXZ(materialPosition, tiling), materialPosition, tiling, seed);
	uv.y *= aspect;
	return uv;
}
#endif

struct TerrainSurface {
	float3 positionWS;
	float3 geometryNormal;
	float3 viewDirection;
	float3 shadingNormal;
	float3 baseColor;
	float metallic;
	float roughness;
	float ao;
};

TerrainSurface EvaluateTerrainSurface(TerrainPixelInput input, float3 positionDx, float3 positionDy) {
	float4 weights = max(input.layerWeights, 0.0f);
	weights /= max(dot(weights, float4(1.0f, 1.0f, 1.0f, 1.0f)), 0.0001f);
	float3 geomNormal = SafeNormalize(input.normalWS, float3(0.0f, 1.0f, 0.0f));
	float3 viewDir = SafeNormalize(CameraPosition.xyz - input.positionWS, float3(0.0f, 0.0f, -1.0f));
#if defined(TERRAIN_VERTEX_MATERIALS_ONLY)
	// Same native layer blend, direct lights, shadows and IBL; no photographs,
	// anti-tiling, parallax or normal/ORM texture fetches for painted game maps.
	float3 roadColor = ResolvePaintedRoadColor(input.positionWS.xz,
		abs(positionDx.xz) + abs(positionDy.xz), weights.w);
	float3 baseColor = LayerColor0.rgb * weights.x + LayerColor1.rgb * weights.y +
		LayerColor2.rgb * weights.z + roadColor * weights.w;
#if defined(TERRAIN_GREENFALL_GROUND)
	const float2 xz = input.positionWS.xz;
	const float pixelSpan = max(abs(positionDx.x)+abs(positionDy.x),abs(positionDx.z)+abs(positionDy.z));
	const float wide = GroundNoise(xz * .17f);
	const float fine = (GroundNoise(xz * 4.6f) - .5f) * (1.0f-smoothstep(.06f,.25f,pixelSpan));
	const float dryShelves = smoothstep(.19f,.39f,1.0f-geomNormal.y);
	const float3 grass = LayerColor0.rgb * lerp(float3(.68f,.78f,.68f),float3(1.18f,1.12f,.88f),wide) * (1+fine*.33f);
	const float3 dirt = LayerColor1.rgb * (.76f+.30f*wide+fine*.36f);
	const float3 silt = LayerColor2.rgb * (.57f+.31f*wide+fine*.27f);
	baseColor = lerp(grass, dirt, dryShelves*.53f)*weights.x + dirt*weights.y + silt*weights.z +
		roadColor*(.88f+.16f*wide+fine*.16f)*weights.w;
#endif
	float3 normal = geomNormal;
	float metallic = saturate(dot(float4(LayerMaterial0.x,LayerMaterial1.x,LayerMaterial2.x,LayerMaterial3.x),weights));
	float roughness = clamp(dot(float4(LayerMaterial0.y,LayerMaterial1.y,LayerMaterial2.y,LayerMaterial3.y),weights),0.04f,1.0f);
	float ao = 1.0f;
#else
	float3 materialPosition = input.positionWS;
#if defined(TERRAIN_AUTHORED_PBR)
	// Material phase stays local to the authored patch. Geometry, shadows,
	// point lights and reflections continue to use the pinned world position.
	materialPosition.xz -= VertexRoadDetail.xy;
#endif
#if defined(TERRAIN_EXACT_LAYER_MASK)
	// The cooker only clears a bit when the layer has zero weight throughout
	// this draw. Do not gate texture gradients on the interpolated weights.
	float3 tangent = SafeNormalize(float3(1.0f, 0.0f, 0.0f) - geomNormal * dot(geomNormal, float3(1.0f, 0.0f, 0.0f)), float3(1.0f, 0.0f, 0.0f));
	float3 bitangent = SafeNormalize(cross(geomNormal, tangent), float3(0.0f, 0.0f, 1.0f));
	float3 layerBase0 = 0.0f, layerBase1 = 0.0f, layerBase2 = 0.0f, layerBase3 = 0.0f;
	float3 layerNormal0 = 0.0f, layerNormal1 = 0.0f, layerNormal2 = 0.0f, layerNormal3 = 0.0f;
	float4 orm0 = 0.0f, orm1 = 0.0f, orm2 = 0.0f, orm3 = 0.0f;
	[branch] if (TerrainExactLayerMask & 1u) {
		const float2 uv0 = TerrainExactAuthoredUv(materialPosition, LayerMaterial0.z, 3.0f, LayerHeightStrengths.x);
		const TerrainPastureSample pasture = SampleTerrainPasture(materialPosition.xz, uv0, input.positionWS.xz, weights.x);
		layerBase0 = ResolveLayerBaseColor(pasture.color * TerrainMacroColorVariation(materialPosition, LayerMaterial0.z, 3.0f), LayerColor0, LayerMaterial0);
		layerNormal0 = ResolveLayerNormal(pasture.encodedNormal, LayerExtra0.x, geomNormal, tangent, bitangent);
		orm0 = pasture.orm;
	}
	[branch] if (TerrainExactLayerMask & 2u) {
		const float2 uv1 = TerrainExactAuthoredUv(materialPosition, LayerMaterial1.z, 17.0f, LayerHeightStrengths.y);
		layerBase1 = ResolveLayerBaseColor(TerrainLayerTexture1.Sample(TerrainSampler, uv1).rgb * TerrainMacroColorVariation(materialPosition, LayerMaterial1.z, 17.0f), LayerColor1, LayerMaterial1);
		layerNormal1 = ResolveLayerNormal(TerrainLayerNormal1.Sample(TerrainSampler, uv1).rgb, LayerExtra1.x, geomNormal, tangent, bitangent);
		orm1 = TerrainLayerOrm1.Sample(TerrainSampler, uv1);
	}
	[branch] if (TerrainExactLayerMask & 4u) {
		const float2 uv2 = TerrainExactAuthoredUv(materialPosition, LayerMaterial2.z, 41.0f, LayerHeightStrengths.z);
		const TerrainPastureSample exposedRock = SampleTerrainExposedRock(uv2, input.positionWS.xz, weights.z);
		layerBase2 = ResolveLayerBaseColor(exposedRock.color * TerrainMacroColorVariation(materialPosition, LayerMaterial2.z, 41.0f), LayerColor2, LayerMaterial2);
		layerNormal2 = ResolveLayerNormal(exposedRock.encodedNormal, LayerExtra2.x, geomNormal, tangent, bitangent);
		orm2 = exposedRock.orm;
	}
	[branch] if (TerrainExactLayerMask & 8u) {
		const float2 uv3 = TerrainExactAuthoredUv(materialPosition, LayerMaterial3.z, 71.0f, LayerHeightStrengths.w);
		layerBase3 = ResolveLayerBaseColor(TerrainLayerTexture3.Sample(TerrainSampler, uv3).rgb * TerrainMacroColorVariation(materialPosition, LayerMaterial3.z, 71.0f), LayerColor3, LayerMaterial3);
		layerNormal3 = ResolveLayerNormal(TerrainLayerNormal3.Sample(TerrainSampler, uv3).rgb, LayerExtra3.x, geomNormal, tangent, bitangent);
		orm3 = TerrainLayerOrm3.Sample(TerrainSampler, uv3);
	}
#else
	float2 uv0 = TerrainAntiTileUv(TerrainFlatUvXZ(materialPosition, LayerMaterial0.z), materialPosition, LayerMaterial0.z, 3.0f);
	float2 uv1 = TerrainAntiTileUv(TerrainFlatUvXZ(materialPosition, LayerMaterial1.z), materialPosition, LayerMaterial1.z, 17.0f);
	float2 uv2 = TerrainAntiTileUv(TerrainFlatUvXZ(materialPosition, LayerMaterial2.z), materialPosition, LayerMaterial2.z, 41.0f);
	float2 uv3 = TerrainAntiTileUv(TerrainFlatUvXZ(materialPosition, LayerMaterial3.z), materialPosition, LayerMaterial3.z, 71.0f);
	float3 tangent = SafeNormalize(float3(1.0f, 0.0f, 0.0f) - geomNormal * dot(geomNormal, float3(1.0f, 0.0f, 0.0f)), float3(1.0f, 0.0f, 0.0f));
	float3 bitangent = SafeNormalize(cross(geomNormal, tangent), float3(0.0f, 0.0f, 1.0f));
#if defined(TERRAIN_AUTHORED_PBR)
	// Typed sRGB SRVs decode albedo before filtering; no second gamma
	// transform. All three texture classes share the actual tile coordinates.
	// Normal and packed ORM stay linear. Neither changes terrain geometry.
	uv0.y *= LayerHeightStrengths.x;
	uv1.y *= LayerHeightStrengths.y;
	uv2.y *= LayerHeightStrengths.z;
	uv3.y *= LayerHeightStrengths.w;
#if defined(TERRAIN_STOCHASTIC_PASTURE)
	const TerrainPastureSample pasture = SampleTerrainPasture(materialPosition.xz, uv0, input.positionWS.xz, weights.x);
	const TerrainPastureSample exposedRock = SampleTerrainExposedRock(uv2, input.positionWS.xz, weights.z);
	const float3 pastureColor = pasture.color;
	const float3 exposedRockColor = exposedRock.color;
#else
	const float3 pastureColor = TerrainLayerTexture0.Sample(TerrainSampler, uv0).rgb;
	const float3 exposedRockColor = TerrainLayerTexture2.Sample(TerrainSampler, uv2).rgb;
#endif
	float3 layerBase0 = ResolveLayerBaseColor(pastureColor * TerrainMacroColorVariation(materialPosition, LayerMaterial0.z, 3.0f), LayerColor0, LayerMaterial0);
	float3 layerBase1 = ResolveLayerBaseColor(TerrainLayerTexture1.Sample(TerrainSampler, uv1).rgb * TerrainMacroColorVariation(materialPosition, LayerMaterial1.z, 17.0f), LayerColor1, LayerMaterial1);
	float3 layerBase2 = ResolveLayerBaseColor(exposedRockColor * TerrainMacroColorVariation(materialPosition, LayerMaterial2.z, 41.0f), LayerColor2, LayerMaterial2);
	float3 layerBase3 = ResolveLayerBaseColor(TerrainLayerTexture3.Sample(TerrainSampler, uv3).rgb * TerrainMacroColorVariation(materialPosition, LayerMaterial3.z, 71.0f), LayerColor3, LayerMaterial3);
#else
	uv0 = TerrainParallaxUvImpl(TerrainLayerHeight0, uv0, input.positionWS, geomNormal, viewDir, weights.x, LayerHeightStrengths.x);
	uv1 = TerrainParallaxUvImpl(TerrainLayerHeight1, uv1, input.positionWS, geomNormal, viewDir, weights.y, LayerHeightStrengths.y);
	uv2 = TerrainParallaxUvImpl(TerrainLayerHeight2, uv2, input.positionWS, geomNormal, viewDir, weights.z, LayerHeightStrengths.z);
	uv3 = TerrainParallaxUvImpl(TerrainLayerHeight3, uv3, input.positionWS, geomNormal, viewDir, weights.w, LayerHeightStrengths.w);
	const float slopeBlend = TerrainBaseSlopeBlend(geomNormal);
	float3 layerBase0 = ResolveLayerBaseColor(lerp(SampleTerrainTopBaseColor0(uv0, input.positionWS, LayerMaterial0.z), SampleTerrainBaseColor0(input.positionWS, geomNormal, LayerMaterial0.z), slopeBlend), LayerColor0, LayerMaterial0);
	float3 layerBase1 = ResolveLayerBaseColor(lerp(SampleTerrainTopBaseColor1(uv1, input.positionWS, LayerMaterial1.z), SampleTerrainBaseColor1(input.positionWS, geomNormal, LayerMaterial1.z), slopeBlend), LayerColor1, LayerMaterial1);
	float3 layerBase2 = ResolveLayerBaseColor(lerp(SampleTerrainTopBaseColor2(uv2, input.positionWS, LayerMaterial2.z), SampleTerrainBaseColor2(input.positionWS, geomNormal, LayerMaterial2.z), slopeBlend), LayerColor2, LayerMaterial2);
	float3 layerBase3 = ResolveLayerBaseColor(lerp(SampleTerrainTopBaseColor3(uv3, input.positionWS, LayerMaterial3.z), SampleTerrainBaseColor3(input.positionWS, geomNormal, LayerMaterial3.z), slopeBlend), LayerColor3, LayerMaterial3);
#endif
#endif
	float3 baseColor =
		layerBase0 * weights.x +
		layerBase1 * weights.y +
		layerBase2 * weights.z +
		layerBase3 * weights.w;

#if !defined(TERRAIN_EXACT_LAYER_MASK)
#if defined(TERRAIN_STOCHASTIC_PASTURE)
	float3 layerNormal0 = ResolveLayerNormal(pasture.encodedNormal, LayerExtra0.x, geomNormal, tangent, bitangent);
	float3 layerNormal2 = ResolveLayerNormal(exposedRock.encodedNormal, LayerExtra2.x, geomNormal, tangent, bitangent);
	float4 orm0 = pasture.orm;
	float4 orm2 = exposedRock.orm;
#else
	float3 layerNormal0 = ResolveLayerNormal(TerrainLayerNormal0.Sample(TerrainSampler, uv0).rgb, LayerExtra0.x, geomNormal, tangent, bitangent);
	float3 layerNormal2 = ResolveLayerNormal(TerrainLayerNormal2.Sample(TerrainSampler, uv2).rgb, LayerExtra2.x, geomNormal, tangent, bitangent);
	float4 orm0 = TerrainLayerOrm0.Sample(TerrainSampler, uv0);
	float4 orm2 = TerrainLayerOrm2.Sample(TerrainSampler, uv2);
#endif
	float3 layerNormal1 = ResolveLayerNormal(TerrainLayerNormal1.Sample(TerrainSampler, uv1).rgb, LayerExtra1.x, geomNormal, tangent, bitangent);
	float3 layerNormal3 = ResolveLayerNormal(TerrainLayerNormal3.Sample(TerrainSampler, uv3).rgb, LayerExtra3.x, geomNormal, tangent, bitangent);
#endif
	float3 normal = SafeNormalize(
		layerNormal0 * weights.x +
		layerNormal1 * weights.y +
		layerNormal2 * weights.z +
		layerNormal3 * weights.w,
		geomNormal);
#if !defined(TERRAIN_EXACT_LAYER_MASK)
	float4 orm1 = TerrainLayerOrm1.Sample(TerrainSampler, uv1);
	float4 orm3 = TerrainLayerOrm3.Sample(TerrainSampler, uv3);
#endif
	float metallic = saturate(
		ResolveLayerMetallic(orm0.b, LayerMaterial0, LayerExtra0) * weights.x +
		ResolveLayerMetallic(orm1.b, LayerMaterial1, LayerExtra1) * weights.y +
		ResolveLayerMetallic(orm2.b, LayerMaterial2, LayerExtra2) * weights.z +
		ResolveLayerMetallic(orm3.b, LayerMaterial3, LayerExtra3) * weights.w);
	float roughness = clamp(
		ResolveLayerRoughness(orm0.g, LayerMaterial0, LayerExtra0) * weights.x +
		ResolveLayerRoughness(orm1.g, LayerMaterial1, LayerExtra1) * weights.y +
		ResolveLayerRoughness(orm2.g, LayerMaterial2, LayerExtra2) * weights.z +
		ResolveLayerRoughness(orm3.g, LayerMaterial3, LayerExtra3) * weights.w,
		0.04f,
		1.0f);
	float ao = saturate(
		ResolveLayerAo(orm0.r, LayerExtra0) * weights.x +
		ResolveLayerAo(orm1.r, LayerExtra1) * weights.y +
		ResolveLayerAo(orm2.r, LayerExtra2) * weights.z +
		ResolveLayerAo(orm3.r, LayerExtra3) * weights.w);
#endif
	TerrainSurface surface;
	surface.positionWS = input.positionWS;
	surface.geometryNormal = geomNormal;
	surface.viewDirection = viewDir;
	surface.shadingNormal = normal;
	surface.baseColor = baseColor;
	surface.metallic = metallic;
	surface.roughness = roughness;
	surface.ao = ao;
	return surface;
}

ForwardLightingOutput ShadeTerrain(TerrainSurface surface, float3 shadowPositionDdx, float3 shadowPositionDdy) {
	const float3 positionWS = surface.positionWS;
	const float3 geomNormal = surface.geometryNormal;
	const float3 viewDir = surface.viewDirection;
	const float3 normal = surface.shadingNormal;
	const float3 baseColor = surface.baseColor;
	const float metallic = surface.metallic;
	const float roughness = surface.roughness;
	const float ao = surface.ao;
	float3 lightDir = SafeNormalize(ShadowLightDirection.xyz, float3(0.378f, 0.895f, -0.239f));
	float3 halfDir = SafeNormalize(lightDir + viewDir, lightDir);
	float3 reflectDir = BoxProjectReflectionDir(SafeNormalize(reflect(-viewDir, normal), normal), positionWS);
	float3 fresnel0 = lerp(float3(0.04f, 0.04f, 0.04f), baseColor, metallic);
	float nDotV = saturate(dot(normal, viewDir));
	float nDotL = saturate(dot(normal, lightDir));
	float hDotV = saturate(dot(halfDir, viewDir));
	float geomSunFacing = saturate(dot(geomNormal, lightDir));
	float terrainNormalBias = max(ShadowCascadeParams.z, 0.0f);
	float terrainReceiverBiasScale = max(ShadowCascadeParams.w, 1.0f);
	float normalOffset = terrainNormalBias > 0.0f
		? terrainNormalBias * lerp(1.35f, 0.42f, geomSunFacing)
		: lerp(0.014f, 0.004f, geomSunFacing);
	float rawShadow = geomSunFacing > 0.01f
		? SampleSunShadow(positionWS + geomNormal * normalOffset, shadowPositionDdx, shadowPositionDdy, terrainReceiverBiasScale)
		: 1.0f;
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
		float contactOcclusion = lerp(0.68f, 1.0f, ao);
		color += (diffuseColor + specularColor * TerrainSpecularVisibilityBoost) *
			TerrainSunColor * nDotL * TerrainSunIntensity * contactOcclusion * shadowFactor;
	}
	color += AccumulatePointLights(positionWS, normal, viewDir, baseColor, metallic, roughness, fresnel0, nDotV, ao);

	float3 ambientKs = FresnelRoughness(fresnel0, nDotV, roughness);
	float3 ambientKd = (float3(1.0f, 1.0f, 1.0f) - ambientKs) * (1.0f - metallic);
	float2 envScale = FixtureEnvironmentScale(positionWS, EnvironmentLightingParams.xy);
	float envDiffuseScale = envScale.x;
	float envSpecularScale = envScale.y;
	float envSpecularOcclusionStrength = saturate(EnvironmentLightingParams.z);
	float envShadowOcclusionStrength = saturate(EnvironmentLightingParams.w);
	float3 diffuseLight = DiffuseIrradianceCubeMap.Sample(TerrainSampler, normal).rgb;
	float3 ambientDiffuse = ambientKd * diffuseLight * baseColor * envDiffuseScale;
	float2 brdf = BRDFLUT.Sample(TerrainSampler, float2(nDotV, roughness)).rg;
	float3 prefilteredColor = PrefilteredColorCubeMap.SampleLevel(TerrainSampler, reflectDir, roughness * 4.0f).rgb;
	float specularOcclusion = ComputeSpecularOcclusion(ao, nDotV, roughness);
	float3 ambientSpecular = prefilteredColor * (fresnel0 * brdf.x + brdf.y) * envSpecularScale *
		lerp(1.0f, specularOcclusion, envSpecularOcclusionStrength);
	float ambientShadow = lerp(1.0f, max(0.30f, shadowFactor), shadowStrength * envShadowOcclusionStrength * SunAmbientProxyWeight(geomNormal, lightDir));
	color += (ambientDiffuse * ao + ambientSpecular) * TerrainAmbientIntensity * ambientShadow;
	float3 indirectDiffuse = ambientDiffuse * ao * TerrainAmbientIntensity * ambientShadow;
	float3 fixtureDiffuse = EvaluateFixtureBounce(positionWS, normal) *
		baseColor * (1.0f - metallic) * (0.96f / PI) * ao;
	color += fixtureDiffuse;
	indirectDiffuse += fixtureDiffuse;
	color = ApplyShadowCascadeDebug(color, positionWS);

	indirectDiffuse *= ForwardCascadeDebugIndirectScale(ShadowCascadeParams.y, ShadowParams.x);
	return MakeOpaqueSurfaceOutput(float4(color, 1.0f), indirectDiffuse, geomNormal, roughness);
}

ForwardLightingOutput main(TerrainPixelInput input) {
	const float3 positionDx = ddx(input.positionWS);
	const float3 positionDy = ddy(input.positionWS);
	return ShadeTerrain(EvaluateTerrainSurface(input, positionDx, positionDy), positionDx, positionDy);
}

// The four half-float targets plus the full-float world position target are
// shared with deferred glTF. Target 3.w is zero when empty, negative for glTF
// and positive for terrain; the two lighting passes never shade each other's pixels.
struct TerrainDeferredTargets {
	float4 baseMetallic : SV_Target0;
	float4 normalRoughness : SV_Target1;
	float4 geometryNormalAo : SV_Target2;
	float4 positionCoverage : SV_Target3;
	float4 receiverFacet : SV_Target4;
};

Texture2D<float4> DeferredBaseMetallic : register(t34);
Texture2D<float4> DeferredNormalRoughness : register(t35);
Texture2D<float4> DeferredGeometryNormalAo : register(t36);
Texture2D<float4> DeferredPositionCoverage : register(t37);
Texture2D<float4> DeferredReceiverFacet : register(t38);

TerrainDeferredTargets DeferredGeometry(TerrainPixelInput input) {
	const float3 positionDx = ddx(input.positionWS);
	const float3 positionDy = ddy(input.positionWS);
	const TerrainSurface surface = EvaluateTerrainSurface(input, positionDx, positionDy);
	const float3 facet = cross(positionDx, positionDy);
	const float facetLengthSquared = dot(facet, facet);
	const float3 facetNormal = facetLengthSquared > 1.0e-20f
		? facet * rsqrt(facetLengthSquared) : surface.geometryNormal;
	TerrainDeferredTargets result;
	result.baseMetallic = float4(surface.baseColor, surface.metallic);
	result.normalRoughness = float4(surface.shadingNormal, surface.roughness);
	result.geometryNormalAo = float4(surface.geometryNormal, surface.ao);
	result.positionCoverage = float4(surface.positionWS, 1.0f);
	result.receiverFacet = float4(facetNormal, 0.0f);
	return result;
}

float3 TerrainDeferredReceiverDelta(float3 cameraRay, float3 facetNormal, float3 rayStep, float pairSign) {
	const float3 signedRayStep = pairSign * rayStep;
	const float stepOnNormal = dot(signedRayStep, facetNormal);
	const float denominator = dot(cameraRay, facetNormal) + stepOnNormal;
	if (abs(denominator) <= 1.0e-6f) return 0.0f;
	// Intersect the paired pixel ray with this pixel's triangle plane even
	// at silhouette/object boundaries; never derive a slope from the other object.
	return pairSign * (signedRayStep - (cameraRay + signedRayStep) * (stepOnNormal / denominator));
}

ForwardLightingOutput DeferredLighting(float4 screenPosition : SV_POSITION) {
	const int3 texel = int3(int2(screenPosition.xy), 0);
	const float4 positionCoverage = DeferredPositionCoverage.Load(texel);
	if (positionCoverage.w <= 0.0f) discard;
	const float4 baseMetallic = DeferredBaseMetallic.Load(texel);
	const float4 normalRoughness = DeferredNormalRoughness.Load(texel);
	const float4 geometryNormalAo = DeferredGeometryNormalAo.Load(texel);
	const float3 facetNormal = DeferredReceiverFacet.Load(texel).xyz;
	TerrainSurface surface;
	surface.positionWS = positionCoverage.xyz;
	const float3 cameraRay = surface.positionWS - CameraPosition.xyz;
	surface.viewDirection = SafeNormalize(-cameraRay, float3(0.0f, 0.0f, -1.0f));
	surface.geometryNormal = SafeNormalize(geometryNormalAo.xyz, float3(0.0f, 1.0f, 0.0f));
	surface.shadingNormal = SafeNormalize(normalRoughness.xyz, surface.geometryNormal);
	surface.baseColor = baseMetallic.rgb;
	surface.metallic = baseMetallic.a;
	surface.roughness = normalRoughness.a;
	surface.ao = geometryNormalAo.a;
	float3 positionDx = 0.0f;
	float3 positionDy = 0.0f;
	if (ShadowParams.x >= 0.5f && abs(ProjectionMatrix[0][0] * ProjectionMatrix[1][1]) > 1.0e-6f) {
		uint width, height;
		DeferredPositionCoverage.GetDimensions(width, height);
		const float viewDepth = mul(ViewMatrix, float4(surface.positionWS, 1.0f)).z;
		const float2 pair = float2((texel.x & 1) == 0 ? 1.0f : -1.0f, (texel.y & 1) == 0 ? 1.0f : -1.0f);
		const float3 pixelX = ViewMatrix[0].xyz * (2.0f * viewDepth / (ProjectionMatrix[0][0] * width));
		const float3 pixelY = ViewMatrix[1].xyz * (-2.0f * viewDepth / (ProjectionMatrix[1][1] * height));
		positionDx = TerrainDeferredReceiverDelta(cameraRay, facetNormal, pixelX, pair.x);
		positionDy = TerrainDeferredReceiverDelta(cameraRay, facetNormal, pixelY, pair.y);
	}
	return ShadeTerrain(surface, positionDx, positionDy);
}
