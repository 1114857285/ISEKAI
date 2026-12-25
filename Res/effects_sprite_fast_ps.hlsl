/*
Interview Review Notes / 面接レビュー注釈
JP: VFX shader は面接デモの見た目と AI VFX evidence の中心です。
EN: VFX shader is central to interview visuals and AI VFX evidence.
Focus: VFX/effects shader.
*/
#include "effects_material_textures.hlsli"
Texture2D<float> gSceneDepth : register(t61);
Texture2D gGBufferAlbedo : register(t62);
Texture2D gGBufferNormalRoughness : register(t63);
Texture2D gGBufferMaterial : register(t64);

struct EffectsPixelInput {
	float4 position : SV_POSITION;
	float2 uv : TEXCOORD0;
	float4 color : COLOR;
	float4 params : TEXCOORD1;
	float4 params2 : TEXCOORD2;
	float4 params3 : TEXCOORD3;
	float4 params4 : TEXCOORD4;
	float4 params5 : TEXCOORD5;
	float4 params6 : TEXCOORD6;
	float shapeU : TEXCOORD7;
};

cbuffer EffectsConstants : register(b0) {
	float4x4 ProjectionMatrix;
	float4x4 ViewMatrix;
	float4 ViewportParams;
	float4 GBufferParams;
};

float2 BuildAtlasUv(float2 localUv, float atlasIndex, float atlasColumns, float atlasRows) {
	atlasColumns = max(1.0f, atlasColumns);
	atlasRows = max(1.0f, atlasRows);
	float tileCount = atlasColumns * atlasRows;
	float safeIndex = fmod(max(0.0f, floor(atlasIndex + 0.5f)), tileCount);
	float tileX = fmod(safeIndex, atlasColumns);
	float tileY = floor(safeIndex / atlasColumns);
	return (float2(tileX, tileY) + localUv) / float2(atlasColumns, atlasRows);
}


float4 SampleAtlasFlipbook(float textureSlot, float2 localUv, float atlasIndex, float atlasNextIndex, float frameBlend, float atlasColumns, float atlasRows) {
	float4 tex0 = SampleEffectBaseTexture(textureSlot, BuildAtlasUv(localUv, atlasIndex, atlasColumns, atlasRows));
	frameBlend = saturate(frameBlend);
	if (frameBlend <= 0.001f) {
		return tex0;
	}
	float4 tex1 = SampleEffectBaseTexture(textureSlot, BuildAtlasUv(localUv, atlasNextIndex, atlasColumns, atlasRows));
	return lerp(tex0, tex1, frameBlend);
}

float3 DecodeGBufferNormal(float4 packedNormalRoughness) {
	float3 n = packedNormalRoughness.xyz * 2.0f - 1.0f;
	float lenSq = max(dot(n, n), 0.000001f);
	return n * rsqrt(lenSq);
}

float ComputeGBufferParticleLight(float4 screenPosition) {
	float strength = saturate(GBufferParams.w);
	if (GBufferParams.x < 0.5f || strength <= 0.001f) {
		return 1.0f;
	}
	float2 size = max(GBufferParams.yz, float2(1.0f, 1.0f));
	float2 screenUv = screenPosition.xy / size;
	if (screenUv.x < 0.0f || screenUv.y < 0.0f || screenUv.x > 1.0f || screenUv.y > 1.0f) {
		return 1.0f;
	}
	float4 material = gGBufferMaterial.SampleLevel(gEffectsSampler, screenUv, 0.0f);
	float valid = saturate(material.a);
	if (valid <= 0.001f) {
		return 1.0f;
	}
	float3 sceneAlbedo = gGBufferAlbedo.SampleLevel(gEffectsSampler, screenUv, 0.0f).rgb;
	float sceneLuma = saturate(dot(sceneAlbedo, float3(0.299f, 0.587f, 0.114f)));
	float3 sceneNormal = DecodeGBufferNormal(gGBufferNormalRoughness.SampleLevel(gEffectsSampler, screenUv, 0.0f));
	float upward = saturate(sceneNormal.y * 0.5f + 0.5f);
	float contactBoost = lerp(0.90f, 1.45f, upward) * lerp(0.96f, 1.14f, sceneLuma);
	return lerp(1.0f, contactBoost, saturate(valid * strength));
}

float TextureMaskFromLuminance(float luminance, float blendMode, float softness) {
	float threshold = blendMode > 0.5f ? 0.12f : 0.08f;
	return pow(saturate((luminance - threshold) / 0.88f), 1.05f / max(softness, 0.05f));
}

float4 main(EffectsPixelInput input) : SV_TARGET {
	float2 centered = float2(input.shapeU, input.uv.y) * 2.0f - 1.0f;
	float shape = input.params.x;
	float softness = max(input.params.y, 0.05f);
	float blendMode = input.params.z;
	float radius = length(centered);
	float alpha = 0.0f;
	float materialAge = saturate(input.params4.x);
	float materialTextureSlot = floor(input.params2.y + 0.5f);
	float materialNoiseSlot = floor(input.params3.x + 0.5f);
	float particlePhase = input.params5.z;
	float particlePulse = saturate(input.params5.w);
	bool solidVoxelDebris = input.params6.z > 0.5f;
	float pulseWave = 0.5f + 0.5f * sin(materialAge * 20.0f + particlePhase);
	float hdrPulse = 1.0f + particlePulse * (0.25f + 0.75f * pulseWave);

	if (shape < 0.5f) {
		float core = saturate(1.0f - dot(centered, centered));
		alpha = core * core;
	}
	else if (shape < 1.5f) {
		float longFalloff = saturate(1.0f - abs(centered.x));
		float narrowFalloff = saturate(1.0f - abs(centered.y) * 9.0f);
		float hotCore = saturate(1.0f - length(float2(centered.x * 1.8f, centered.y * 15.0f)));
		float shortTail = pow(longFalloff, 3.2f) * narrowFalloff;
		alpha = max(hotCore * hotCore, shortTail * 0.72f);
	}
	else if (shape < 2.5f) {
		float core = saturate(1.0f - radius);
		float edgeBreakup = 0.78f + 0.22f * sin(centered.x * 17.0f + centered.y * 11.0f);
		alpha = pow(core, 1.35f / softness) * edgeBreakup;
	}
	else if (shape < 3.5f) {
		float ring = 1.0f - saturate(abs(radius - 0.62f) / (0.12f * softness));
		float outerFade = saturate(1.0f - max(radius - 0.95f, 0.0f) * 8.0f);
		alpha = ring * ring * outerFade;
	}
	else if (shape < 4.5f) {
		float band = saturate(1.0f - abs(centered.y) * 3.2f);
		float taper = saturate(1.0f - abs(centered.x));
		float crescent = saturate((centered.x + 1.05f) * 0.55f);
		alpha = band * band * taper * crescent;
	}
	else if (shape < 5.5f) {
		float atlasIndex = floor(input.params.w + 0.5f);
		float atlasNextIndex = floor(input.params6.x + 0.5f);
		float atlasFrameBlend = ((uint)input.params3.w & 65536u) != 0u ? 0.0f : saturate(input.params6.y);
		float atlasColumns = input.params2.z > 0.5f ? floor(input.params2.z + 0.5f) : 4.0f;
		float atlasRows = input.params2.w > 0.5f ? floor(input.params2.w + 0.5f) : 4.0f;
		float2 animatedUv = EffectMaterialUv(input.uv, materialAge, input.params5.xy, input.params3.y, input.params3.z, input.params4.z);
		float4 tex = SampleAtlasFlipbook(materialTextureSlot, animatedUv, atlasIndex, atlasNextIndex, atlasFrameBlend, atlasColumns, atlasRows);
		float luminance = max(tex.a, dot(tex.rgb, float3(0.299f, 0.587f, 0.114f)));
		if (tex.a > 0.995f) {
			luminance = dot(tex.rgb, float3(0.299f, 0.587f, 0.114f));
		}
		alpha = TextureMaskFromLuminance(luminance, blendMode, softness);
		input.color.rgb *= lerp(float3(0.42f, 0.42f, 0.42f), max(tex.rgb, float3(0.08f, 0.08f, 0.08f)) * 1.65f, alpha);
	}
	else if (shape < 6.5f) {
		float band = saturate(1.0f - abs(centered.y) * 2.8f);
		float taper = saturate(1.0f - abs(centered.x));
		alpha = pow(band, 1.35f / softness) * pow(taper, 0.72f);
	}
	else {
		if (solidVoxelDebris) {
			alpha = 1.0f;
			input.color.rgb *= 0.92f;
		}
		else {
			float rim = pow(saturate(radius), 1.85f);
			float core = pow(saturate(1.0f - radius), 0.85f);
			float verticalFade = smoothstep(-0.96f, -0.12f, centered.y) * (1.0f - smoothstep(0.28f, 1.05f, centered.y));
			alpha = (core * 0.36f + rim * 0.74f) * verticalFade;
			input.color.rgb += rim * input.color.rgb * 0.42f;
		}
	}

	// Analytic shapes, linked strips and non-solid mesh proxies share their
	// material; ordinary undecorated combat particles do not pay for a lookup.
	bool atlasShape = shape >= 4.5f && shape < 5.5f;
	bool ribbonShape = shape >= 5.5f && shape < 6.5f;
	if (!atlasShape && !solidVoxelDebris && materialTextureSlot > 0.5f) {
		float2 materialUv = EffectMaterialUv(input.uv, materialAge, input.params5.xy, input.params3.y, input.params3.z, input.params4.z);
		float4 tex = SampleEffectBaseTexture(materialTextureSlot, materialUv);
		float luminance = max(tex.a, dot(tex.rgb, float3(0.299f, 0.587f, 0.114f)));
		if (tex.a > 0.995f) {
			luminance = dot(tex.rgb, float3(0.299f, 0.587f, 0.114f));
		}
		float materialMask = TextureMaskFromLuminance(saturate(luminance), blendMode, softness);
		if (materialNoiseSlot > 0.5f && input.params4.w <= 0.001f) {
			float3 noiseRgb = SampleEffectBaseTexture(materialNoiseSlot, materialUv * 1.7f + float2(materialAge * 0.13f, -materialAge * 0.09f)).rgb;
			float noise = dot(noiseRgb, float3(0.299f, 0.587f, 0.114f));
			materialMask *= lerp(0.58f, 1.0f, saturate(noise * 1.35f));
		}
		float edgeFade = smoothstep(0.01f, 0.10f, min(min(materialUv.x, 1.0f - materialUv.x), min(materialUv.y, 1.0f - materialUv.y)));
		// Repeating U on a strip is not an edge of the geometry.
		if (!ribbonShape) materialMask *= edgeFade;
		alpha *= materialMask;
		input.color.rgb *= lerp(float3(0.70f, 0.70f, 0.70f), max(tex.rgb, float3(0.08f, 0.08f, 0.08f)) * 1.65f, saturate(materialMask));
	}
	if (materialNoiseSlot > 0.5f && input.params4.w > 0.001f && !solidVoxelDebris) {
		float2 noiseUv = input.uv * max(0.01f, input.params4.y) + materialAge * (input.params5.xy + float2(0.23f, -0.17f));
		float noise = dot(SampleEffectBaseTexture(materialNoiseSlot, noiseUv).rgb, float3(0.299f, 0.587f, 0.114f));
		float edge = saturate(materialAge * 1.12f - 0.08f);
		alpha *= lerp(1.0f, smoothstep(edge - 0.16f, edge + 0.34f, noise + alpha * 0.28f), saturate(input.params4.w));
	}

	input.color.rgb *= hdrPulse;
	alpha *= input.color.a * lerp(1.0f, hdrPulse, 0.18f);
	if (ViewportParams.z > 0.5f) {
		int2 pixel = int2(clamp(input.position.xy, float2(0.0f, 0.0f), ViewportParams.xy - 1.0f));
		float sceneDepth = gSceneDepth.Load(int3(pixel, 0));
		float particleDepth = input.position.z;
		float depthFade = input.params2.x;
		float visibility = sceneDepth + 0.00008f >= particleDepth ? 1.0f : 0.0f;
		if (depthFade > 0.000001f) {
			visibility *= saturate((sceneDepth - particleDepth) / depthFade);
		}
		alpha *= visibility;
	}
	// Fully transparent billboard corners otherwise continue through the costly
	// GBuffer contact-light path and blending/ROP during dense explosions.
	// This threshold is below visible contribution even after the authored boost.
	clip(alpha - 0.002f);
	input.color.rgb *= ComputeGBufferParticleLight(input.position);
	return float4(input.color.rgb, alpha);
}
