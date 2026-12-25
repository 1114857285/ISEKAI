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
	float4 LayerHeightStrengths;
	float4 MaterialFactors;
	float4 ParallaxParams;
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

float SRGBChannelToLinear(float value) {
	value=saturate(value);
	return value<=0.04045f ? value/12.92f : pow((value+0.055f)/1.055f,2.4f);
}
float3 SRGBToLinear(float3 color) {
	return float3(SRGBChannelToLinear(color.r),SRGBChannelToLinear(color.g),SRGBChannelToLinear(color.b));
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

float2 TerrainAntiTileUvFrame(float2 uv, float3 positionWS, float layerTiling, float channelSeed, out float rotation) {
	const float tileWorld = TerrainLayerTileWorldSize(layerTiling);
	const float macroWorld = clamp(tileWorld * 7.5f, 9.0f, 42.0f);
	float2 macroCoord = positionWS.xz / macroWorld;
	float n0 = TerrainValueNoise(macroCoord + float2(channelSeed, channelSeed * 1.37f));
	float n1 = TerrainValueNoise(macroCoord * 1.31f + float2(channelSeed * 2.11f + 13.7f, channelSeed * 0.73f + 5.3f));
	float strength = TerrainAntiTileStrength(layerTiling);
	float2 uvWarp = float2(n0 - 0.5f, n1 - 0.5f) * strength;
	rotation = (n1 - 0.5f) * strength * 0.34f;
	return TerrainRotateUv(uv, rotation) + uvWarp;
}
float2 TerrainAntiTileUv(float2 uv,float3 positionWS,float layerTiling,float seed) {
	float rotation;
	return TerrainAntiTileUvFrame(uv,positionWS,layerTiling,seed,rotation);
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

float2 TerrainParallaxUvImpl(Texture2D heightTexture, float2 uv, float3 positionWS, float3 geomNormal, float3 viewDir, float layerWeight, float layerHeightStrength, float layerTiling, float channelSeed) {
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
	float topRotation;
	TerrainAntiTileUvFrame(TerrainFlatUvXZ(positionWS,layerTiling),positionWS,layerTiling,channelSeed,topRotation);
	const float2 viewXY = TerrainRotateUv(viewDir.xz,topRotation);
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

struct TerrainMappedLayer {
    float3 color;
    float3 normal;
    float4 orm;
};
float3 TerrainMappedNormal(float3 encoded,float strength,float3 geomNormal,float3 uAxis,float3 vAxis,float rotation,float2 uv,float3 positionWS) {
    float3 n=encoded*2.0f-1.0f;
    float2 mappedXY=TerrainRotateUv(n.xy,-rotation)*min(max(strength,0.0f)*MaterialFactors.y,2.0f);
    float3 perturb=uAxis*mappedXY.x+vAxis*mappedXY.y;
    // Cotangent gradients include the actual UV rotation, warp, POM and signed
    // projection axes. The analytic axes above are only a degenerate fallback.
    float3 dp1=ddx(positionWS),dp2=ddy(positionWS);
    float2 duv1=ddx(uv),duv2=ddy(uv);
    float3 r1=cross(dp2,geomNormal),r2=cross(geomNormal,dp1);
    float det=dot(dp1,r1);
    if (abs(det)>1e-8f) {
        float3 t=(r1*duv1.x+r2*duv2.x)/det;
        float3 b=(r1*duv1.y+r2*duv2.y)/det;
        float maxLenSq=max(dot(t,t),dot(b,b));
        if (maxLenSq>1e-8f)
            perturb=(t*n.x+b*n.y)*rsqrt(maxLenSq)*min(max(strength,0.0f)*MaterialFactors.y,2.0f);
    }
    perturb-=geomNormal*dot(geomNormal,perturb);
    return SafeNormalize(geomNormal*max(n.z,0.001f)+perturb,geomNormal);
}
TerrainMappedLayer SampleTerrainMappedLayer(Texture2D colorTexture,Texture2D normalTexture,Texture2D ormTexture,
    float2 topUv,float3 positionWS,float3 geomNormal,float layerTiling,float strength,float seed) {
    TerrainMappedLayer sample=(TerrainMappedLayer)0;
    float scale=TerrainLayerUvScale(layerTiling),topRotation,xRotation,zRotation;
    TerrainAntiTileUvFrame(positionWS.xz*scale,positionWS,layerTiling,seed,topRotation);
    float2 uvX=TerrainAntiTileUvFrame(positionWS.zy*scale,positionWS,layerTiling,seed+5.0f,xRotation);
    float2 uvZ=TerrainAntiTileUvFrame(positionWS.xy*scale,positionWS,layerTiling,seed+11.0f,zRotation);
    // Every material channel shares the same projection, UV and slope weight.
    float3 topColor=SRGBToLinear(colorTexture.Sample(TerrainSampler,topUv).rgb);
    float3 topNormal=TerrainMappedNormal(normalTexture.Sample(TerrainSampler,topUv).rgb,strength,geomNormal,float3(1,0,0),float3(0,0,1),topRotation,topUv,positionWS);
    float4 topOrm=ormTexture.Sample(TerrainSampler,topUv);
    float slope=TerrainBaseSlopeBlend(geomNormal);
    // Keep derivative-based normal frames outside divergent early returns.
    float3 weights=TerrainTriplanarWeights(geomNormal);
    float3 xColor=SRGBToLinear(colorTexture.Sample(TerrainSampler,uvX).rgb);
    float3 zColor=SRGBToLinear(colorTexture.Sample(TerrainSampler,uvZ).rgb);
    float3 xNormal=TerrainMappedNormal(normalTexture.Sample(TerrainSampler,uvX).rgb,strength,geomNormal,float3(0,0,1),float3(0,1,0),xRotation,uvX,positionWS);
    float3 zNormal=TerrainMappedNormal(normalTexture.Sample(TerrainSampler,uvZ).rgb,strength,geomNormal,float3(1,0,0),float3(0,1,0),zRotation,uvZ,positionWS);
    float4 xOrm=ormTexture.Sample(TerrainSampler,uvX),zOrm=ormTexture.Sample(TerrainSampler,uvZ);
    sample.color=saturate(lerp(topColor,xColor*weights.x+topColor*weights.y+zColor*weights.z,slope)*TerrainMacroColorVariation(positionWS,layerTiling,seed));
    sample.normal=SafeNormalize(lerp(topNormal,xNormal*weights.x+topNormal*weights.y+zNormal*weights.z,slope),geomNormal);
    sample.orm=lerp(topOrm,xOrm*weights.x+topOrm*weights.y+zOrm*weights.z,slope);
    return sample;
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

ForwardLightingOutput main(TerrainPixelInput input) {
	float3 shadowPositionDdx = ddx(input.positionWS);
	float3 shadowPositionDdy = ddy(input.positionWS);
	float4 weights = max(input.layerWeights, 0.0f);
	weights /= max(dot(weights, float4(1.0f, 1.0f, 1.0f, 1.0f)), 0.0001f);
	float3 geomNormal = SafeNormalize(input.normalWS, float3(0.0f, 1.0f, 0.0f));
	float2 uv0 = TerrainAntiTileUv(TerrainFlatUvXZ(input.positionWS, LayerMaterial0.z), input.positionWS, LayerMaterial0.z, 3.0f);
	float2 uv1 = TerrainAntiTileUv(TerrainFlatUvXZ(input.positionWS, LayerMaterial1.z), input.positionWS, LayerMaterial1.z, 17.0f);
	float2 uv2 = TerrainAntiTileUv(TerrainFlatUvXZ(input.positionWS, LayerMaterial2.z), input.positionWS, LayerMaterial2.z, 41.0f);
	float2 uv3 = TerrainAntiTileUv(TerrainFlatUvXZ(input.positionWS, LayerMaterial3.z), input.positionWS, LayerMaterial3.z, 71.0f);
	float3 viewDir = SafeNormalize(CameraPosition.xyz - input.positionWS, float3(0.0f, 0.0f, -1.0f));
	uv0 = TerrainParallaxUvImpl(TerrainLayerHeight0, uv0, input.positionWS, geomNormal, viewDir, weights.x, LayerHeightStrengths.x, LayerMaterial0.z, 3.0f);
	uv1 = TerrainParallaxUvImpl(TerrainLayerHeight1, uv1, input.positionWS, geomNormal, viewDir, weights.y, LayerHeightStrengths.y, LayerMaterial1.z, 17.0f);
	uv2 = TerrainParallaxUvImpl(TerrainLayerHeight2, uv2, input.positionWS, geomNormal, viewDir, weights.z, LayerHeightStrengths.z, LayerMaterial2.z, 41.0f);
	uv3 = TerrainParallaxUvImpl(TerrainLayerHeight3, uv3, input.positionWS, geomNormal, viewDir, weights.w, LayerHeightStrengths.w, LayerMaterial3.z, 71.0f);
	TerrainMappedLayer mapped0=SampleTerrainMappedLayer(TerrainLayerTexture0,TerrainLayerNormal0,TerrainLayerOrm0,uv0,input.positionWS,geomNormal,LayerMaterial0.z,LayerExtra0.x,3.0f);
	float3 layerBase0=ResolveLayerBaseColor(mapped0.color,LayerColor0,LayerMaterial0);
	TerrainMappedLayer mapped1=SampleTerrainMappedLayer(TerrainLayerTexture1,TerrainLayerNormal1,TerrainLayerOrm1,uv1,input.positionWS,geomNormal,LayerMaterial1.z,LayerExtra1.x,17.0f);
	float3 layerBase1=ResolveLayerBaseColor(mapped1.color,LayerColor1,LayerMaterial1);
	TerrainMappedLayer mapped2=SampleTerrainMappedLayer(TerrainLayerTexture2,TerrainLayerNormal2,TerrainLayerOrm2,uv2,input.positionWS,geomNormal,LayerMaterial2.z,LayerExtra2.x,41.0f);
	float3 layerBase2=ResolveLayerBaseColor(mapped2.color,LayerColor2,LayerMaterial2);
	TerrainMappedLayer mapped3=SampleTerrainMappedLayer(TerrainLayerTexture3,TerrainLayerNormal3,TerrainLayerOrm3,uv3,input.positionWS,geomNormal,LayerMaterial3.z,LayerExtra3.x,71.0f);
	float3 layerBase3=ResolveLayerBaseColor(mapped3.color,LayerColor3,LayerMaterial3);
	float3 baseColor =
		layerBase0 * weights.x +
		layerBase1 * weights.y +
		layerBase2 * weights.z +
		layerBase3 * weights.w;

	float3 layerNormal0 = mapped0.normal;
	float3 layerNormal1 = mapped1.normal;
	float3 layerNormal2 = mapped2.normal;
	float3 layerNormal3 = mapped3.normal;
	float3 normal = SafeNormalize(
		layerNormal0 * weights.x +
		layerNormal1 * weights.y +
		layerNormal2 * weights.z +
		layerNormal3 * weights.w,
		geomNormal);
	float4 orm0 = mapped0.orm;
	float4 orm1 = mapped1.orm;
	float4 orm2 = mapped2.orm;
	float4 orm3 = mapped3.orm;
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
	float3 lightDir = SafeNormalize(ShadowLightDirection.xyz, float3(0.378f, 0.895f, -0.239f));
	float3 halfDir = SafeNormalize(lightDir + viewDir, lightDir);
	float3 reflectDir = BoxProjectReflectionDir(SafeNormalize(reflect(-viewDir, normal), normal), input.positionWS);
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
		? SampleSunShadow(input.positionWS + geomNormal * normalOffset, shadowPositionDdx, shadowPositionDdy, terrainReceiverBiasScale)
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
	color += AccumulatePointLights(input.positionWS, normal, viewDir, baseColor, metallic, roughness, fresnel0, nDotV, ao);

	float3 ambientKs = FresnelRoughness(fresnel0, nDotV, roughness);
	float3 ambientKd = (float3(1.0f, 1.0f, 1.0f) - ambientKs) * (1.0f - metallic);
	float envDiffuseScale = max(EnvironmentLightingParams.x, 0.0f);
	float envSpecularScale = max(EnvironmentLightingParams.y, 0.0f);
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
	float3 indirectDiffuse = ambientDiffuse * ao * TerrainAmbientIntensity * ambientShadow;
	color += (ambientDiffuse * ao + ambientSpecular) * TerrainAmbientIntensity * ambientShadow;
	float3 fixtureDiffuse = EvaluateFixtureBounce(input.positionWS, normal) *
		baseColor * (1.0f - metallic) * (0.96f / PI) * ao;
	color += fixtureDiffuse;
	indirectDiffuse += fixtureDiffuse;
	color = ApplyShadowCascadeDebug(color, input.positionWS);

	indirectDiffuse *= ForwardCascadeDebugIndirectScale(ShadowCascadeParams.y, ShadowParams.x);
	return MakeForwardLightingOutput(float4(color, 1.0f), indirectDiffuse);
}
