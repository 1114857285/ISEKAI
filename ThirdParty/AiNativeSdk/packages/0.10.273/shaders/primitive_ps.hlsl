/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
#include "forward_indirect_output.hlsli"
#include "shadow_receiver_plane.hlsli"
struct PrimitivePixelInput {
	float4 position : SV_POSITION;
	float3 normalWS : NORMAL;
	float3 positionWS : TEXCOORD0;
	float2 texcoord : TEXCOORD1;
	float3 localPosition : TEXCOORD2;
	float4 material : TEXCOORD3;
	float4 textureTransform : TEXCOORD4;
	float4 tangentWS : TEXCOORD5;
	float4 textureUvClampRect : TEXCOORD6;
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
#include "fixture_lighting.hlsli"
#include "diffuse_bounce.hlsli"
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
	uint materialFlags = (uint)(input.material.w + 0.5f);
	float2 materialUv = input.texcoord * input.textureTransform.xy + input.textureTransform.zw;
	const bool clampMaterialUv = (materialFlags & 128u) != 0u;
	if (clampMaterialUv) {
		float2 uvMin = saturate(min(input.textureUvClampRect.xy, input.textureUvClampRect.zw));
		float2 uvMax = saturate(max(input.textureUvClampRect.xy, input.textureUvClampRect.zw));
		float2 uvSpan = max(uvMax - uvMin, float2(0.0005f, 0.0005f));
		float2 uvInset = min(uvSpan * 0.0015f, float2(0.0015f, 0.0015f));
		materialUv = clamp(materialUv, uvMin + uvInset, uvMax - uvInset);
	}
	if ((materialFlags & 2u) != 0u) {
		baseColor *= clampMaterialUv
			? BaseColorTexture.SampleLevel(BaseColorSampler, materialUv, 0.0f).rgb
			: BaseColorTexture.Sample(BaseColorSampler, materialUv).rgb;
	}
	if ((materialFlags & 4u) != 0u) {
		float3 tangent = SafeNormalize(input.tangentWS.xyz, float3(1.0f, 0.0f, 0.0f));
		float3 bitangent = SafeNormalize(cross(normal, tangent) * input.tangentWS.w, float3(0.0f, 0.0f, 1.0f));
		float3 normalTS = (clampMaterialUv
			? NormalTexture.SampleLevel(BaseColorSampler, materialUv, 0.0f).xyz
			: NormalTexture.Sample(BaseColorSampler, materialUv).xyz) * 2.0f - 1.0f;
		normal = SafeNormalize(normalTS.x * tangent + normalTS.y * bitangent + normalTS.z * normal, normal);
	}
	if ((materialFlags & 8u) != 0u) {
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
		color += (diffuseColor + specularColor) * nDotL * 2.0f * shadowFactor * (1.0-saturate(PointLightParams.w));
	}
	color += AccumulatePointLights(input.positionWS, normal, viewDir, baseColor, metallic, roughness, fresnel0, nDotV);

	float3 ambientKs = FresnelRoughness(fresnel0, nDotV, roughness);
	float3 ambientKd = (float3(1.0f, 1.0f, 1.0f) - ambientKs) * (1.0f - metallic);
	float envDiffuseScale = max(EnvironmentLightingParams.x, 0.0f);
	float envSpecularScale = max(EnvironmentLightingParams.y, 0.0f);
	float envSpecularOcclusionStrength = saturate(EnvironmentLightingParams.z);
	float envShadowOcclusionStrength = saturate(EnvironmentLightingParams.w);
	float ao = 1.0f;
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
	float specularOcclusion = ComputeSpecularOcclusion(ao, nDotV, roughness);
	float3 ambientSpecular = prefilteredColor * (fresnel0 * brdf.x + brdf.y) * envSpecularScale *
		lerp(1.0f, specularOcclusion, envSpecularOcclusionStrength);
	float ambientProxyWeight = SunAmbientProxyWeight(SafeNormalize(input.normalWS, normal), lightDir);
	float ambientShadow = lerp(1.0f, max(0.30f, shadowFactor), shadowStrength * envShadowOcclusionStrength * ambientProxyWeight);
	float3 indirectDiffuse = ambientDiffuse * ambientShadow;
	color += (ambientDiffuse + ambientSpecular) * ambientShadow;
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

	indirectDiffuse *= ForwardCascadeDebugIndirectScale(ShadowCascadeParams.y, ShadowParams.x);
	return MakeForwardLightingOutput(float4(color, alpha), indirectDiffuse);
}
