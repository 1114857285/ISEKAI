/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
#include "forward_indirect_output.hlsli"
#include "material_specular.hlsli"
#include "pbr_environment_energy.hlsli"
#include "fixture_dxr_visibility.hlsli"
#include "shadow_receiver_plane.hlsli"
struct PSInput {
    float4 position : SV_POSITION;
    float4 texcoord : TEXCOORD0;
    float4 normal : NORMAL;
    float4 positionWS : TEXCOORD1;
    float3 tangent : TEXCOORD2;
    float3 binormal : TEXCOORD3;
    nointerpolation float3 instanceTint : TEXCOORD4;
};

cbuffer MaterialCB : register(b3) {
    float4 CameraPosition;
    float4 MaterialBaseColorFactor;
    float4 MaterialFactors;       // x=metallic, y=roughness, z=occlusion strength, w=alpha cutoff
    float4 MaterialEmissiveFactor; // rgb=emissive color/tint, a=HDR emissive strength
    float4 MaterialSpecularFactor; // xyz=specular factor, w=glossiness factor
    float4 MaterialFlags;          // x=workflow 0 MR / 1 SpecGloss, y=alpha 0 opaque / 1 mask / 2 blend, z=normal scale
    float4 TextureCoordSet0;       // x=base/diffuse, y=metallicRoughness, z=normal, w=occlusion
    float4 TextureCoordSet1;       // x=emissive, y=specularGlossiness
    float4x4 ShadowLightViewProjection[4];
    float4 ShadowLightDirection;
    float4 ShadowParams;
    float4 ShadowCascadeSplits;
    float4 ShadowCascadeParams;
    float4 ShadowViewParams;      // xyz=camera forward, w=reserved
    float4 Reserved[2275];
};

#define MaterialCharacterParams Reserved[0] // x=0 default / 1 hair / 2 skin / 3 eye, y=IBL spec scale, z=direct spec scale, w=min roughness
#define MaterialCharacterTint   Reserved[1] // rgb=scatter/spec/sclera tint, a=diffuse IBL scale
#define BaseColorUvTransform    Reserved[2] // xy=offset, zw=scale.
#define MetallicUvTransform     Reserved[3]
#define NormalUvTransform       Reserved[4]
#define OcclusionUvTransform    Reserved[5]
#define EmissiveUvTransform     Reserved[6]
#define SpecGlossUvTransform    Reserved[7]
#define CharacterSurfaceParams  Reserved[8] // hair: x=normal, y=scatter, z=rim transmission, w=anisotropy. skin: x=normal, y=subsurface, z=back scatter, w=wrap. eye: x=normal, y=wetness, z=iris depth, w=limbal.
#define EnvironmentLightingParams Reserved[9] // x=skylight diffuse, y=skylight specular, z=spec occlusion strength, w=shadow occlusion strength
#define ReflectionProbeCenter   Reserved[10] // xyz=center, w=intensity
#define ReflectionProbeExtents  Reserved[11] // xyz=box half extents, w=box projection enabled
#define CharacterAdvancedParams Reserved[12] // hair: x=secondary spec, y=spec shift, z=fiber visibility, w=lighting normal blend. skin: x=cavity, y=sheen, z=blood tint, w=lighting normal blend. eye: x=sclera whiten, y=cornea spec, z=pupil guard, w=lighting normal blend.
#define CharacterShadowParams   Reserved[13] // x=normal offset, y=extra receiver bias, z=shadow strength scale, w=PCF texel radius.
#define CharacterHairAlphaParams Reserved[14] // x=cutoff, y=softness, z=ordered dither strength, w=coverage boost.
#define BaseColorUvRotation     Reserved[15] // x=cos(rotation), y=sin(rotation). KHR_texture_transform uses T(offset) * R(rotation) * S(scale).
#define MetallicUvRotation      Reserved[16]
#define NormalUvRotation        Reserved[17]
#define OcclusionUvRotation     Reserved[18]
#define EmissiveUvRotation      Reserved[19]
#define SpecGlossUvRotation     Reserved[20]
#define AuthoredPbrParams       Reserved[25] // corrected MR, hardware sRGB, IOR F0, specular weight.
#define AuthoredSpecularColor   Reserved[26]
#define FixtureDxrLightSlot    Reserved[27].x
#define DirectionalKeyScale    Reserved[28].x
#define PointLightReservedBase  64
#define PointLightParams        Reserved[PointLightReservedBase + 32]
#define FixtureRoomMinIndex 97
#define FixtureRoomMaxIndex 113
#define FixtureBlockerMinIndex 160
#define FixtureBlockerMaxIndex 544
float4 GetFixtureRoomMin(uint i) {return Reserved[FixtureRoomMinIndex+i];}
float4 GetFixtureRoomMax(uint i) {return Reserved[FixtureRoomMaxIndex+i];}
float4 GetFixtureBlockerMin(uint i) {return Reserved[FixtureBlockerMinIndex+i];}
float4 GetFixtureBlockerMax(uint i) {return Reserved[FixtureBlockerMaxIndex+i];}
float4 GetFixtureBounce(uint i) {return Reserved[995+i];}
float4 GetFixtureReceiverMin(uint i) {return Reserved[1763+i];}
float4 GetFixtureReceiverMax(uint i) {return Reserved[2019+i];}
float4 GetFixtureShadowInfo(uint i) {return Reserved[976+i];}
float4 FixtureShadowProject(uint i,float3 p) {
    uint r=928+i*4;float4 v=float4(p,1);
    return mul(v,float4x4(Reserved[r],Reserved[r+1],Reserved[r+2],Reserved[r+3]));
}

TextureCube DiffuseIrradianceCubeMap : register(t0);
TextureCube PrefilteredColorCubeMap : register(t1);
Texture2D BRDFLUT : register(t2);
Texture2D AlbedoTexture : register(t3);
Texture2D AOTexture : register(t4);
Texture2D EmissiveTexture : register(t5);
Texture2D MetallicTexture : register(t6);
Texture2D NormalTexture : register(t7);
Texture2D RoughnessTexture : register(t8);
Texture2D SpecularGlossinessTexture : register(t9);
Texture2DArray ShadowMap : register(t15);
SamplerState samplerStateLC : register(s0);
SamplerState samplerStateLR : register(s1);
SamplerComparisonState ShadowSampler : register(s2);
#include "fixture_lighting.hlsli"
#include "diffuse_bounce.hlsli"

static const float PI = 3.14159265f;

float2 SelectUV(float4 texcoord, float texCoordSet) {
    return texCoordSet >= 0.5f ? texcoord.zw : texcoord.xy;
}

float2 ApplyTextureTransform(float2 uv, float4 transform, float4 rotation) {
    float2 scaledUv = uv * transform.zw;
    float c = rotation.x;
    float s = rotation.y;
    float2 rotatedUv = float2(
        scaledUv.x * c - scaledUv.y * s,
        scaledUv.x * s + scaledUv.y * c);
    return rotatedUv + transform.xy;
}

float2 SelectTransformedUV(float4 texcoord, float texCoordSet, float4 transform, float4 rotation) {
    return ApplyTextureTransform(SelectUV(texcoord, texCoordSet), transform, rotation);
}

float3 SRGBToLinear(float3 color) {
    return pow(saturate(color), float3(2.2f, 2.2f, 2.2f));
}

float3 SafeNormalize(float3 value, float3 fallback) {
    return dot(value, value) < 0.000001f ? fallback : normalize(value);
}

float OrderedDither4x4(float2 pixelPosition) {
    int2 p = int2(floor(pixelPosition));
    p.x = p.x & 3;
    p.y = p.y & 3;
    int index = p.x + p.y * 4;
    float value = 0.0f;
    if (index == 0) value = 0.0f;
    else if (index == 1) value = 8.0f;
    else if (index == 2) value = 2.0f;
    else if (index == 3) value = 10.0f;
    else if (index == 4) value = 12.0f;
    else if (index == 5) value = 4.0f;
    else if (index == 6) value = 14.0f;
    else if (index == 7) value = 6.0f;
    else if (index == 8) value = 3.0f;
    else if (index == 9) value = 11.0f;
    else if (index == 10) value = 1.0f;
    else if (index == 11) value = 9.0f;
    else if (index == 12) value = 15.0f;
    else if (index == 13) value = 7.0f;
    else if (index == 14) value = 13.0f;
    else value = 5.0f;
    return (value + 0.5f) / 16.0f;
}

float3 BuildWorldTangent(PSInput input, float3 n) {
    float3 t = input.tangent - n * dot(n, input.tangent);
    float3 fallbackT = abs(n.y) < 0.9f ? normalize(cross(float3(0.0f, 1.0f, 0.0f), n)) : normalize(cross(float3(1.0f, 0.0f, 0.0f), n));
    return SafeNormalize(t, fallbackT);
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

float ComputeHairStrandSpecular(float3 tangent, float3 halfVector, float exponent, float shift) {
    float3 bendAxis = SafeNormalize(cross(tangent, halfVector), float3(0.0f, 1.0f, 0.0f));
    float3 shiftedTangent = SafeNormalize(tangent + shift * bendAxis, tangent);
    float tDotH = dot(shiftedTangent, halfVector);
    float sinTH = sqrt(saturate(1.0f - tDotH * tDotH));
    return pow(sinTH, exponent);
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

float4 GetPointLightPositionRadius(uint index) {
    return Reserved[PointLightReservedBase + index];
}

float4 GetPointLightColorIntensity(uint index) {
    return Reserved[PointLightReservedBase + 16 + index];
}

struct GltfFresnelLobes {
    float3 specularF0;
    float specularF90;
    float3 dielectricF0;
    float dielectricF90;
};

float3 GltfDirectFresnel(float3 f0, float grazing, float cosTheta) {
    return lerp(f0, grazing.xxx, pow(1.0f - cosTheta, 5.0f));
}

float3 GltfDiffuseCoefficient(GltfFresnelLobes lobes, float3 legacyFresnel, float metallic, float cosTheta) {
    float3 diffuseFresnel = legacyFresnel;
    if (AuthoredPbrParams.x > 0.5f) {
        const float3 dielectric = GltfDirectFresnel(lobes.dielectricF0, lobes.dielectricF90, cosTheta);
        diffuseFresnel = max(dielectric.r, max(dielectric.g, dielectric.b)).xxx;
    }
    return (1.0f - diffuseFresnel) * (1.0f - metallic);
}

float3 DecodeGltfColor(float3 rgb) { return AuthoredPbrParams.y > 0.5f ? rgb : SRGBToLinear(rgb); }

float GltfFixtureVisibility(uint lightSlot, float3 p, float3 n, float3 geometricNormal, float3 light) {
#if defined(DXR_FIXTURE_VISIBILITY)
    if (lightSlot == (uint)FixtureDxrLightSlot) {
        if (!FixtureReceiverContains(lightSlot, p)) return 0.0f;
        float visibility;
        if (TryTraceFixtureDxrVisibility(p, geometricNormal, light, visibility)) return visibility;
    }
#endif
    return FixtureVisibility(lightSlot, p, n, light);
}

float3 AccumulatePointLights(float3 positionWS, float3 normal, float3 geometricNormal, float3 viewDir, float3 baseColor, float metallic, float roughness, GltfFresnelLobes lobes, float nDotV, float directSpecularScale) {
    if (PointLightParams.z < 0.5f) {
        return float3(0.0f, 0.0f, 0.0f);
    }
    uint lightCount = (uint)clamp(PointLightParams.x + 0.5f, 0.0f, 16.0f);
    float globalScale = max(PointLightParams.y, 0.0f);
    float3 result = float3(0.0f, 0.0f, 0.0f);
    [loop]
    for (uint i = 0u; i < lightCount; ++i) {
        float4 positionRadius = GetPointLightPositionRadius(i);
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
        float3 ks = GltfDirectFresnel(lobes.specularF0, lobes.specularF90, hDotV);
        float3 kd = GltfDiffuseCoefficient(lobes, ks, metallic, hDotV);
        float specular = AuthoredPbrParams.x > 0.5f
            ? MaterialDirectSpecularWeight(saturate(dot(normal, halfDir)), nDotL, nDotV, roughness)
            : NormalDistributionGGX(normal, halfDir, roughness) * GeometrySchlickGGX(nDotL, roughness)
                * GeometrySchlickGGX(nDotV, roughness) / max(4.0f * nDotL * nDotV, 0.0001f);
        float3 diffuseColor = kd * baseColor / PI;
        float3 specularColor = specular * ks * directSpecularScale;
        float range = saturate(1.0f - distanceSq / radiusSq);
        float rangeAttenuation = range * range;
        float inverseSquare = 1.0f / max(distanceSq, 0.25f);
        float4 colorIntensity = GetPointLightColorIntensity(i);
        float3 radiance = colorIntensity.rgb * colorIntensity.w * globalScale * rangeAttenuation * inverseSquare
            * GltfFixtureVisibility(i, positionWS, normal, geometricNormal, positionRadius.xyz);
        result += (diffuseColor + specularColor) * radiance * nDotL;
    }
    return result;
}

float3 GetNormal(PSInput input, out float3 sampledNormal) {
    float2 uv = SelectTransformedUV(input.texcoord, TextureCoordSet0.z, NormalUvTransform, NormalUvRotation);
    float3 normalTS = NormalTexture.Sample(samplerStateLR, uv).xyz * 2.0f - float3(1.0f, 1.0f, 1.0f);
    sampledNormal = normalTS;
    const float characterClass = MaterialCharacterParams.x;
    const bool isCharacterMaterial = characterClass > 0.5f && characterClass < 3.5f;
    const float characterNormalScale = isCharacterMaterial ? max(CharacterSurfaceParams.x, 0.0f) : 1.0f;
    normalTS.xy *= MaterialFlags.z * characterNormalScale;
    normalTS = SafeNormalize(normalTS, float3(0.0f, 0.0f, 1.0f));

    float3 n = SafeNormalize(input.normal.xyz, float3(0.0f, 1.0f, 0.0f));
    float3 t = BuildWorldTangent(input, n);
    float3 b = SafeNormalize(input.binormal, cross(n, t));
    float3x3 tangentToWorld = float3x3(t, b, n);
    return SafeNormalize(mul(normalTS, tangentToWorld), n);
}

uint ResolveShadowCascadeIndex(float3 positionWS) {
    float3 cameraForward = SafeNormalize(ShadowViewParams.xyz, float3(0.0f, 0.0f, 1.0f));
    float viewDistance = max(dot(positionWS - CameraPosition.xyz, cameraForward), 0.0f);
    uint cascadeCount = (uint)clamp(ShadowCascadeParams.x + 0.5f, 1.0f, 4.0f);
    uint cascadeIndex = 0;
    if (cascadeCount > 1u && viewDistance > ShadowCascadeSplits.x) cascadeIndex = 1u;
    if (cascadeCount > 2u && viewDistance > ShadowCascadeSplits.y) cascadeIndex = 2u;
    if (cascadeCount > 3u && viewDistance > ShadowCascadeSplits.z) cascadeIndex = 3u;
    return min(cascadeIndex, cascadeCount - 1u);
}

float SampleSunShadow(float3 positionWS, float3 positionDdx, float3 positionDdy, float extraReceiverBias, float pcfRadiusScale) {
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
        float compareDepth = ndc.z - (ShadowParams.y + max(extraReceiverBias, 0.0f));
        float2 receiverGradient = ShadowReceiverDepthGradient(lightClip,
            mul(ShadowLightViewProjection[sampleCascade], float4(positionDdx, 0.0f)),
            mul(ShadowLightViewProjection[sampleCascade], float4(positionDdy, 0.0f)));
        float texelSize = ShadowParams.z * max(pcfRadiusScale, 0.25f);
        uint mapWidth, mapHeight, mapSlices;
        ShadowMap.GetDimensions(mapWidth, mapHeight, mapSlices);
        uint2 mapSize = uint2(mapWidth, mapHeight);
        if (ShadowParams.w < 0.5f) {
            return ShadowReceiverBilinearPCF(ShadowMap, uv, sampleCascade, mapSize, compareDepth, receiverGradient);
        }
        [branch]
        if (ShadowParams.w > 1.5f) {
            return ShadowReceiverContactHardening(ShadowMap, uv, sampleCascade, mapSize,
                compareDepth, receiverGradient, ShadowLightViewProjection[sampleCascade], pcfRadiusScale);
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

#if defined(IVG_COLOR_VARIANT) && ((IVG_COLOR_VARIANT & 1) != 0)
// The geometry lane binds this only to verified opaque depth-writing
// materials. The alpha discard branches below are unreachable for them.
[earlydepthstencil]
#endif
ForwardLightingOutput main(PSInput input) {
    float3 shadowPositionDdx = ddx(input.positionWS.xyz);
    float3 shadowPositionDdy = ddy(input.positionWS.xyz);
#if defined(IVG_COLOR_VARIANT) && ((IVG_COLOR_VARIANT & 2) != 0)
    // The material factory proves the fixed-sampler bindings, mips and
    // source channels are identical and there is no specular or emission map.
    const bool useSpecGloss = false;
    const float alphaMode = 0.0f;
    const float specularAuxMode = 0.0f;
    const float characterClass = 0.0f;
    const float3 packedOrm = AOTexture.Sample(samplerStateLR,
        SelectTransformedUV(input.texcoord, TextureCoordSet0.w, OcclusionUvTransform, OcclusionUvRotation)).rgb;
#else
    const bool useSpecGloss = MaterialFlags.x >= 0.5f;
    const float alphaMode = MaterialFlags.y;
    const float specularAuxMode = MaterialFlags.w; // 0=none/specGloss, 1=KHR scalar specular, 2=KHR specularColor.
    const float characterClass = MaterialCharacterParams.x;
#endif
    const bool isHair = characterClass > 0.5f && characterClass < 1.5f;
    const bool isSkin = characterClass > 1.5f && characterClass < 2.5f;
    const bool isEye = characterClass > 2.5f && characterClass < 3.5f;
    const bool isCharacterMaterial = isHair || isSkin || isEye;

    float4 baseSample = AlbedoTexture.Sample(samplerStateLR, SelectTransformedUV(input.texcoord, TextureCoordSet0.x, BaseColorUvTransform, BaseColorUvRotation));
    float3 albedo = DecodeGltfColor(baseSample.rgb) * MaterialBaseColorFactor.rgb * input.instanceTint;
    float alpha = baseSample.a * MaterialBaseColorFactor.a;
    if (isHair) {
        float hairCutoff = saturate(CharacterHairAlphaParams.x);
        float hairSoftness = max(CharacterHairAlphaParams.y, 0.0001f);
        float boostedAlpha = saturate(alpha * max(CharacterHairAlphaParams.w, 0.01f));
        float hairCoverage = smoothstep(hairCutoff - hairSoftness, hairCutoff + hairSoftness, boostedAlpha);
        if (alphaMode >= 0.5f && alphaMode < 1.5f) {
            float threshold = lerp(0.28f, OrderedDither4x4(input.position.xy), saturate(CharacterHairAlphaParams.z));
            clip(hairCoverage - threshold);
            hairCoverage = saturate(hairCoverage * 1.18f);
        }
        alpha = hairCoverage;
    }
    else if (alphaMode >= 0.5f && alphaMode < 1.5f) {
        clip(alpha - MaterialFactors.w);
    }

    float3 f0 = float3(0.04f, 0.04f, 0.04f);
    float3 dielectricF0 = f0;
    float dielectricWeight = 1.0f;
    const bool useAuthoredPbr = AuthoredPbrParams.x > 0.5f;
    float metallic = 0.0f;
    float roughness = 1.0f;
    if (useSpecGloss) {
        float4 specGloss = SpecularGlossinessTexture.Sample(samplerStateLR, SelectTransformedUV(input.texcoord, TextureCoordSet1.y, SpecGlossUvTransform, SpecGlossUvRotation));
        f0 = saturate(DecodeGltfColor(specGloss.rgb) * MaterialSpecularFactor.rgb);
        float glossiness = saturate(specGloss.a * MaterialSpecularFactor.w);
        roughness = clamp(1.0f - glossiness, 0.04f, 1.0f);
    }
    else {
#if defined(IVG_COLOR_VARIANT) && ((IVG_COLOR_VARIANT & 2) != 0)
        metallic = saturate(packedOrm.b * MaterialFactors.x);
        roughness = packedOrm.g * MaterialFactors.y;
#else
        float2 metallicRoughnessUv = SelectTransformedUV(input.texcoord, TextureCoordSet0.y, MetallicUvTransform, MetallicUvRotation);
        metallic = saturate(MetallicTexture.Sample(samplerStateLR, metallicRoughnessUv).r * MaterialFactors.x);
        roughness = RoughnessTexture.Sample(samplerStateLR, metallicRoughnessUv).r * MaterialFactors.y;
#endif
        roughness = clamp(roughness, 0.04f, 1.0f);
        float4 specularSample = SpecularGlossinessTexture.Sample(samplerStateLR, SelectTransformedUV(input.texcoord, TextureCoordSet1.y, SpecGlossUvTransform, SpecGlossUvRotation));
        float3 specularMap = float3(1.0f, 1.0f, 1.0f);
        if (specularAuxMode > 1.5f) {
            specularMap = saturate(DecodeGltfColor(specularSample.rgb));
        }
        else if (specularAuxMode > 0.5f) {
            float scalarSpecular = specularSample.a < 0.999f
                ? specularSample.a
                : dot(saturate(specularSample.rgb), float3(0.2126f, 0.7152f, 0.0722f));
            if (useAuthoredPbr) dielectricWeight = saturate(specularSample.a);
            else specularMap = scalarSpecular.xxx;
        }
        if (useAuthoredPbr) {
            dielectricF0 = saturate(AuthoredPbrParams.z * AuthoredSpecularColor.rgb * specularMap);
            dielectricWeight *= saturate(AuthoredPbrParams.w);
        } else {
            dielectricF0 = saturate(MaterialSpecularFactor.rgb * specularMap);
        }
        f0 = lerp(dielectricF0 * dielectricWeight, albedo, metallic);
    }
    const float iblSpecularScale = isCharacterMaterial ? max(MaterialCharacterParams.y, 0.0f) : 1.0f;
    const float directSpecularScale = isCharacterMaterial ? max(MaterialCharacterParams.z, 0.0f) : 1.0f;
    const float characterDiffuseIblScale = isCharacterMaterial ? max(MaterialCharacterTint.a, 0.0f) : 1.0f;
    const float characterScatterStrength = isCharacterMaterial ? saturate(CharacterSurfaceParams.y) : 0.0f;
    const float characterBackOrRim = isCharacterMaterial ? saturate(CharacterSurfaceParams.z) : 0.0f;
    const float characterAnisoOrWrap = isCharacterMaterial ? saturate(CharacterSurfaceParams.w) : 0.0f;
    float eyeLuma = dot(albedo, float3(0.2126f, 0.7152f, 0.0722f));
    float eyeMax = max(albedo.r, max(albedo.g, albedo.b));
    float eyeMin = min(albedo.r, min(albedo.g, albedo.b));
    float eyeChroma = eyeMax - eyeMin;
    float eyeScleraMask = isEye ? smoothstep(0.36f, 0.78f, eyeLuma) * (1.0f - saturate(eyeChroma * 2.2f)) : 0.0f;
    float eyePupilMask = isEye ? saturate(1.0f - smoothstep(0.035f, 0.16f, eyeLuma)) : 0.0f;
    float eyeIrisMask = isEye ? saturate(1.0f - eyeScleraMask - eyePupilMask) : 0.0f;
    if (isEye) {
        float scleraWhiten = saturate(CharacterAdvancedParams.x);
        float pupilGuard = saturate(CharacterAdvancedParams.z);
        float3 scleraTarget = saturate(MaterialCharacterTint.rgb * 0.72f + float3(0.30f, 0.32f, 0.34f));
        albedo = lerp(albedo, saturate(albedo * 0.62f + scleraTarget), eyeScleraMask * scleraWhiten);
        albedo = lerp(albedo, saturate(albedo * (1.0f + characterBackOrRim * 0.24f)), eyeIrisMask * characterBackOrRim);
        albedo = lerp(albedo, albedo * 0.55f, eyePupilMask * pupilGuard);
    }
    if (isSkin) {
        const float skinCavity = saturate(CharacterAdvancedParams.x);
        const float skinBloodTint = saturate(CharacterAdvancedParams.z);
        const float skinLuma = dot(albedo, float3(0.2126f, 0.7152f, 0.0722f));
        const float3 skinLuma3 = float3(skinLuma, skinLuma, skinLuma);
        const float3 warmAlbedo = albedo * float3(1.035f, 0.955f, 0.905f);
        albedo = lerp(albedo, warmAlbedo, skinBloodTint * 0.45f);
        const float skinChromaContrast = 1.0f + skinCavity * 0.10f;
        const float skinLumaScale = lerp(0.995f, 0.955f, skinCavity * 0.35f);
        albedo = saturate((albedo - skinLuma3) * skinChromaContrast + skinLuma3 * skinLumaScale);
    }
    if (isCharacterMaterial) {
        metallic = 0.0f;
        roughness = max(roughness, clamp(MaterialCharacterParams.w, 0.04f, 1.0f));
        float3 warmF0 = isHair ? float3(0.030f, 0.025f, 0.019f) : (isEye ? float3(0.070f, 0.074f, 0.078f) : float3(0.032f, 0.025f, 0.022f));
        float f0Keep = isHair ? 0.42f : (isEye ? 0.35f : 0.58f);
        f0 = lerp(warmF0, min(f0, float3(0.075f, 0.075f, 0.075f)), f0Keep);
    }

#if defined(IVG_COLOR_VARIANT) && ((IVG_COLOR_VARIANT & 2) != 0)
    float aoSample = packedOrm.r;
#else
    float aoSample = AOTexture.Sample(samplerStateLR, SelectTransformedUV(input.texcoord, TextureCoordSet0.w, OcclusionUvTransform, OcclusionUvRotation)).r;
#endif
    float ao = lerp(1.0f, aoSample, saturate(MaterialFactors.z));
    if (isSkin) {
        const float skinCavity = saturate(CharacterAdvancedParams.x);
        ao = saturate(lerp(ao, ao * ao, skinCavity * 0.18f));
    }
#if defined(IVG_COLOR_VARIANT) && ((IVG_COLOR_VARIANT & 2) != 0)
    const float3 emissive = float3(0.0f, 0.0f, 0.0f);
#else
    float3 emissive = DecodeGltfColor(EmissiveTexture.Sample(samplerStateLR, SelectTransformedUV(input.texcoord, TextureCoordSet1.x, EmissiveUvTransform, EmissiveUvRotation)).rgb) *
        MaterialEmissiveFactor.rgb * max(MaterialEmissiveFactor.a, 0.0f);
#endif

    float3 sampledNormal;
    float3 n = GetNormal(input, sampledNormal);
    const float shadingRoughness = useAuthoredPbr
        ? FilterMaterialSpecularRoughness(roughness,
            MaterialGeometricNormalVariance(SafeNormalize(input.normal.xyz, float3(0,1,0))),
            length(sampledNormal), MaterialFlags.z)
        : roughness;
    if (isCharacterMaterial) {
        float3 geometryN = SafeNormalize(input.normal.xyz, n);
        n = SafeNormalize(lerp(n, geometryN, saturate(CharacterAdvancedParams.w)), geometryN);
    }
    float3 v = SafeNormalize(CameraPosition.xyz - input.positionWS.xyz, float3(0.0f, 0.0f, -1.0f));
    float3 l = SafeNormalize(ShadowLightDirection.xyz, float3(1.0f, 1.0f, -1.0f));
    float3 h = SafeNormalize(l + v, l);
    float3 r = BoxProjectReflectionDir(SafeNormalize(reflect(-v, n), n), input.positionWS.xyz);
    float nDotV = saturate(dot(n, v));
    float nDotL = saturate(dot(n, l));
    float hDotV = saturate(dot(h, v));
    float nDotLUnclamped = dot(n, l);
    float3 shadowSamplePositionWS = input.positionWS.xyz;
    float characterExtraReceiverBias = 0.0f;
    float characterShadowStrengthScale = 1.0f;
    float characterShadowPcfRadius = 1.0f;
    if (isCharacterMaterial) {
        float3 geometryN = SafeNormalize(input.normal.xyz, n);
        float normalOffset = max(CharacterShadowParams.x, 0.0f);
        // Normal-offset receiver bias is the first line of defense against curved-surface self-shadow acne.
        shadowSamplePositionWS += geometryN * normalOffset;
        characterExtraReceiverBias = max(CharacterShadowParams.y, 0.0f);
        characterShadowStrengthScale = saturate(CharacterShadowParams.z);
        characterShadowPcfRadius = max(CharacterShadowParams.w, 0.25f);
    }
    GltfFresnelLobes lobes;
    lobes.specularF0 = f0;
    lobes.specularF90 = lerp(dielectricWeight, 1.0f, metallic);
    lobes.dielectricF0 = dielectricF0 * dielectricWeight;
    lobes.dielectricF90 = dielectricWeight;
    float rawShadow = SampleSunShadow(shadowSamplePositionWS, shadowPositionDdx, shadowPositionDdy, characterExtraReceiverBias, characterShadowPcfRadius);
    float shadowStrength = saturate(ShadowLightDirection.w) * characterShadowStrengthScale;
    float shadowFactor = lerp(1.0f, rawShadow, shadowStrength);

    float3 finalColor = float3(0.0f, 0.0f, 0.0f);
    if (nDotL > 0.0f) {
        float3 ks = GltfDirectFresnel(lobes.specularF0, lobes.specularF90, hDotV);
        float3 kd = GltfDiffuseCoefficient(lobes, ks, metallic, hDotV);
        float d = NormalDistributionGGX(n, h, roughness);
        float g = GeometrySchlickGGX(nDotL, roughness) * GeometrySchlickGGX(nDotV, roughness);
        float3 diffuseColor = kd * albedo / PI;
        const float specular = useAuthoredPbr
            ? MaterialDirectSpecularWeight(saturate(dot(n, h)), nDotL, nDotV, shadingRoughness)
            : d * g / max(4.0f * nDotL * nDotV, 0.0001f);
        float3 specularColor = specular * ks * directSpecularScale;
        if (isHair) {
            specularColor *= 0.35f;
        }
        if (isSkin) {
            specularColor *= 0.72f;
        }
        if (isEye) {
            specularColor *= 0.62f;
        }
        finalColor += (diffuseColor + specularColor) * nDotL * (2.0f * DirectionalKeyScale) * shadowFactor * (1.0-FixturePresentationSuppression(input.positionWS.xyz));
    }
    float3 geometricNormal = SafeNormalize(input.normal.xyz, n);
    if (dot(geometricNormal, n) < 0.0f) geometricNormal = -geometricNormal;
    finalColor += AccumulatePointLights(input.positionWS.xyz, n, geometricNormal, v, albedo, metallic, shadingRoughness, lobes, nDotV, directSpecularScale);
    if (isSkin) {
        float wrap = characterAnisoOrWrap;
        float wrapped = saturate((nDotLUnclamped + wrap) / (1.0f + wrap));
        float skinFill = saturate(wrapped - nDotL) * characterScatterStrength;
        float backScatter = pow(saturate(dot(-l, v)), 2.0f) * characterBackOrRim * (1.0f - nDotL);
        float3 skinScatterColor = albedo * lerp(float3(1.0f, 0.72f, 0.56f), MaterialCharacterTint.rgb, 0.45f);
        finalColor += skinScatterColor * (skinFill * 1.25f + backScatter * 0.70f) * lerp(0.35f, 1.0f, shadowFactor);
    }
    else if (isHair) {
        float3 tangentWS = BuildWorldTangent(input, n);
        float shift = CharacterAdvancedParams.y;
        float hairAniso = max(characterAnisoOrWrap, 0.001f);
        float primaryExponent = lerp(24.0f, 112.0f, hairAniso) * saturate(1.15f - roughness);
        float secondaryExponent = lerp(8.0f, 52.0f, hairAniso) * saturate(1.10f - roughness * 0.65f);
        float primarySpec = ComputeHairStrandSpecular(tangentWS, h, max(primaryExponent, 4.0f), shift);
        float secondarySpec = ComputeHairStrandSpecular(tangentWS, h, max(secondaryExponent, 3.0f), -shift * 0.65f) * CharacterAdvancedParams.x;
        float fiberMask = lerp(0.45f, 1.0f, saturate(CharacterAdvancedParams.z));
        float3 hairSpecColor = lerp(float3(1.0f, 0.92f, 0.78f), saturate(albedo * 1.55f + MaterialCharacterTint.rgb * 0.18f), 0.46f);
        finalColor += hairSpecColor * (primarySpec + secondarySpec * 0.55f) * nDotL * shadowFactor * directSpecularScale * 0.34f * fiberMask;
        float rim = pow(1.0f - nDotV, 2.25f) * characterBackOrRim;
        finalColor += albedo * MaterialCharacterTint.rgb * rim * 0.16f * lerp(0.45f, 1.0f, shadowFactor);
    }
    else if (isEye) {
        float wetness = saturate(characterScatterStrength);
        float corneaSpecular = saturate(CharacterAdvancedParams.y);
        float corneaGlint = pow(saturate(dot(n, h)), lerp(64.0f, 260.0f, wetness)) * corneaSpecular;
        float irisCatch = pow(saturate(dot(reflect(-l, n), v)), 18.0f) * eyeIrisMask * characterBackOrRim;
        float eyeRim = pow(1.0f - nDotV, 4.0f) * wetness;
        finalColor += float3(1.0f, 0.96f, 0.88f) * (corneaGlint * 1.45f + irisCatch * 0.20f) * shadowFactor * directSpecularScale;
        finalColor += MaterialCharacterTint.rgb * eyeScleraMask * eyeRim * 0.035f * shadowFactor;
    }

    float2 brdf = BRDFLUT.Sample(samplerStateLC, float2(nDotV, shadingRoughness)).rg;
    float3 environmentReflectance = f0 * brdf.x + brdf.y;
    float3 ambientKs = FresnelRoughness(f0, nDotV, shadingRoughness);
    float3 ambientKd = (float3(1.0f, 1.0f, 1.0f) - ambientKs) * (1.0f - metallic);
    if (useAuthoredPbr) {
        const float3 dielectricReflectance = PbrEnvironmentReflectance(dielectricF0, brdf, 1.0f) * dielectricWeight;
        const float3 conductorReflectance = PbrEnvironmentReflectance(albedo, brdf, 1.0f);
        environmentReflectance = lerp(dielectricReflectance, conductorReflectance, metallic);
        ambientKd = (1.0f - max(dielectricReflectance.r, max(dielectricReflectance.g, dielectricReflectance.b))) * (1.0f - metallic);
    }
    float2 envScale = FixtureEnvironmentScale(input.positionWS.xyz, EnvironmentLightingParams.xy);
    float envDiffuseScale = envScale.x;
    float envSpecularScale = envScale.y;
    float envSpecularOcclusionStrength = saturate(EnvironmentLightingParams.z);
    float envShadowOcclusionStrength = saturate(EnvironmentLightingParams.w);
    float3 diffuseLight = DiffuseIrradianceCubeMap.Sample(samplerStateLC, n).rgb;
    float3 ambientDiffuse = ambientKd * diffuseLight * albedo * characterDiffuseIblScale * envDiffuseScale;
    if (isSkin) {
        ambientDiffuse *= lerp(float3(1.0f, 1.0f, 1.0f), float3(1.04f, 0.86f, 0.78f), saturate(CharacterAdvancedParams.z));
    }
    else if (isEye) {
        ambientDiffuse *= lerp(float3(1.0f, 1.0f, 1.0f), MaterialCharacterTint.rgb, eyeScleraMask * 0.22f);
    }
    float3 prefilteredColor = PrefilteredColorCubeMap.SampleLevel(samplerStateLC, r, shadingRoughness * 4.0f).rgb;
    float specularOcclusion = ComputeSpecularOcclusion(ao, nDotV, shadingRoughness);
    if (isSkin) {
        specularOcclusion *= lerp(1.0f, ao, saturate(CharacterAdvancedParams.x));
    }
    else if (isHair) {
        specularOcclusion *= lerp(0.92f, ao, 0.45f);
    }
    else if (isEye) {
        specularOcclusion *= lerp(0.88f, ao, eyeScleraMask * 0.45f + eyePupilMask * 0.20f);
    }
    float3 characterSpecularTint = isCharacterMaterial
        ? lerp(float3(1.0f, 1.0f, 1.0f), saturate(albedo * 1.6f + MaterialCharacterTint.rgb * 0.08f), isHair ? 0.42f : (isEye ? 0.10f : 0.24f))
        : float3(1.0f, 1.0f, 1.0f);
    float3 ambientSpecular = prefilteredColor * environmentReflectance * iblSpecularScale * envSpecularScale *
        lerp(1.0f, specularOcclusion, envSpecularOcclusionStrength) * characterSpecularTint;
    float ambientProxyWeight = SunAmbientProxyWeight(SafeNormalize(input.normal.xyz, n), l);
    float ambientShadow = useAuthoredPbr ? 1.0f : lerp(1.0f, max(0.30f, shadowFactor), shadowStrength * envShadowOcclusionStrength * ambientProxyWeight);
    finalColor += ambientDiffuse * ao * ambientShadow + ambientSpecular * ambientShadow;
    float3 indirectDiffuse = ambientDiffuse * ao * ambientShadow;
    float3 fixtureDiffuse = EvaluateFixtureBounce(input.positionWS.xyz, n) *
        albedo * (useAuthoredPbr ? ambientKd : (1.0f - metallic) * 0.96f) * (ao / PI);
    finalColor += fixtureDiffuse;
    indirectDiffuse += fixtureDiffuse;
    if (isSkin) {
        float sheen = saturate(CharacterAdvancedParams.y) * pow(1.0f - nDotV, 3.0f);
        finalColor += albedo * MaterialCharacterTint.rgb * (0.025f + 0.040f * (1.0f - nDotL)) * shadowFactor;
        finalColor += float3(1.0f, 0.72f, 0.62f) * sheen * 0.08f * shadowFactor;
    }
    else if (isHair) {
        finalColor += albedo * MaterialCharacterTint.rgb * 0.018f * (1.0f - nDotV);
    }
    else if (isEye) {
        float wetRim = pow(1.0f - nDotV, 5.0f) * saturate(characterScatterStrength);
        finalColor += float3(0.72f, 0.86f, 1.0f) * wetRim * 0.025f * lerp(0.45f, 1.0f, shadowFactor);
    }
    finalColor = ApplyShadowCascadeDebug(finalColor, input.positionWS.xyz);

    indirectDiffuse *= ForwardCascadeDebugIndirectScale(ShadowCascadeParams.y, ShadowParams.x);
    const float4 lit = float4(finalColor + emissive, alpha);
    if (alphaMode >= 1.5f) return MakeForwardLightingOutput(lit, indirectDiffuse);
    float3 surfaceNormal = input.normal.xyz;
    if (dot(surfaceNormal, n) < 0.0f) surfaceNormal = -surfaceNormal;
    return MakeOpaqueSurfaceOutput(lit, indirectDiffuse, surfaceNormal, roughness);
}
