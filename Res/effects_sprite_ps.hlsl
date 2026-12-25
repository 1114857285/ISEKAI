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


float3 SampleEffectNoise(float slot, float2 uv) {
	return SampleEffectBaseTexture(slot, uv).rgb;
}

float TextureMaskFromLuminance(float luminance, float blendMode, float slot, float softness) {
	float threshold = 0.08f;
	float scale = 0.92f;
	if (slot > 4.5f && slot < 5.5f) {
		threshold = 0.11f;
		scale = 0.58f;
	}
	else if (slot > 5.5f && slot < 6.5f) {
		threshold = 0.34f;
		scale = 0.46f;
	}
	else if (slot > 6.5f && slot < 8.5f) {
		threshold = 0.12f;
		scale = 0.66f;
	}
	else if (slot > 8.5f && slot < 9.5f) {
		threshold = 0.20f;
		scale = 0.72f;
	}
	else if (slot > 48.5f && slot < 60.5f) {
		threshold = 0.20f;
		scale = 0.64f;
	}
	else if (slot > 9.5f) {
		threshold = 0.18f;
		scale = 0.58f;
	}
	else if (slot > 0.5f && slot < 1.5f) {
		threshold = 0.10f;
		scale = 0.72f;
	}
	else if (slot > 2.5f && slot < 3.5f) {
		threshold = 0.18f;
		scale = 0.60f;
	}
	if (blendMode > 0.5f) {
		threshold += 0.04f;
	}
	return pow(saturate((luminance - threshold) / max(scale, 0.001f)), 1.05f / softness);
}

bool IsFilamentTextureSlot(float slot) {
	return (slot > 2.5f && slot < 4.5f) ||
		(slot > 13.5f && slot < 14.5f) ||
		(slot > 18.5f && slot < 20.5f) ||
		(slot > 23.5f && slot < 24.5f) ||
		(slot > 36.5f && slot < 39.5f);
}

bool IsDiffuseNoiseTextureSlot(float slot) {
	return (slot > 4.5f && slot < 6.5f) ||
		(slot > 8.5f && slot < 10.5f) ||
		(slot > 20.5f && slot < 24.5f) ||
		(slot > 30.5f && slot < 32.5f) ||
		(slot > 42.5f && slot < 48.5f) ||
		(slot > 48.5f && slot < 60.5f);
}

float2 BuildLayeredEffectUv(float2 uv, float age, float noiseScale, float2 uvScroll, float flowSlot, float normalSlot, float distortionStrength) {
	return EffectMaterialUv(uv, age, uvScroll, flowSlot, normalSlot, distortionStrength);
}

void ApplyProceduralMaterialLayer(
	inout float alpha,
	inout float3 color,
	float2 uv,
	float2 centered,
	float blendMode,
	float textureSlot,
	float noiseSlot,
	float flowSlot,
	float normalSlot,
	float age,
	float noiseScale,
	float distortionStrength,
	float dissolveStrength,
	float2 uvScroll,
	float softness) {
	if (textureSlot <= 0.5f) {
		return;
	}
	float2 workingUv = BuildLayeredEffectUv(uv, age, noiseScale, uvScroll, flowSlot, normalSlot, distortionStrength);
	float4 tex = SampleEffectBaseTexture(textureSlot, workingUv);
	float luminance = max(tex.a, dot(tex.rgb, float3(0.299f, 0.587f, 0.114f)));
	if (tex.a > 0.995f) {
		luminance = dot(tex.rgb, float3(0.299f, 0.587f, 0.114f));
	}
	float mask = TextureMaskFromLuminance(saturate(luminance), blendMode, textureSlot, softness);
	if (noiseSlot > 0.5f && dissolveStrength > 0.001f) {
		float2 animatedNoiseUv = uv * max(noiseScale, 0.01f) + age * (uvScroll + float2(0.23f, -0.17f));
		float noise = dot(SampleEffectNoise(noiseSlot, animatedNoiseUv), float3(0.299f, 0.587f, 0.114f));
		float dissolveEdge = saturate(age * 1.12f - 0.08f);
		float dissolveMask = smoothstep(dissolveEdge - 0.16f, dissolveEdge + 0.34f, noise + mask * 0.28f);
		mask *= lerp(1.0f, dissolveMask, dissolveStrength);
		float hotEdge = 1.0f - saturate(abs((noise + mask * 0.22f) - dissolveEdge) / 0.12f);
		color += hotEdge * dissolveStrength * color * 0.55f;
	}
	float edgeFade = smoothstep(0.01f, 0.10f, min(min(workingUv.x, 1.0f - workingUv.x), min(workingUv.y, 1.0f - workingUv.y)));
	float radialFade = saturate(1.0f - dot(centered, centered) * 0.55f);
	mask *= lerp(edgeFade, max(edgeFade, radialFade), 0.55f);
	alpha *= mask;
	color *= lerp(float3(0.70f, 0.70f, 0.70f), max(tex.rgb, float3(0.08f, 0.08f, 0.08f)) * 1.75f, saturate(mask));
}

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

float4 main(EffectsPixelInput input) : SV_TARGET {
	float2 centered = float2(input.shapeU, input.uv.y) * 2.0f - 1.0f;
	float shape = input.params.x;
	float softness = max(input.params.y, 0.05f);
	float blendMode = input.params.z;
	float radius = length(centered);
	float alpha = 0.0f;
	float materialTextureSlot = floor(input.params2.y + 0.5f);
	float materialNoiseSlot = floor(input.params3.x + 0.5f);
	float materialFlowSlot = floor(input.params3.y + 0.5f);
	float materialNormalSlot = floor(input.params3.z + 0.5f);
	float materialAge = saturate(input.params4.x);
	float materialNoiseScale = max(input.params4.y, 0.01f);
	float materialDistortionStrength = saturate(input.params4.z);
	float materialDissolveStrength = saturate(input.params4.w);
	float2 materialUvScroll = input.params5.xy;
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
		float textureSlot = floor(input.params2.y + 0.5f);
		float noiseSlot = floor(input.params3.x + 0.5f);
		float flowSlot = floor(input.params3.y + 0.5f);
		float normalSlot = floor(input.params3.z + 0.5f);
		float age = saturate(input.params4.x);
		float noiseScale = max(input.params4.y, 0.01f);
		float distortionStrength = saturate(input.params4.z);
		float dissolveStrength = saturate(input.params4.w);
		float2 uvScroll = input.params5.xy;
		float2 workingUv = EffectMaterialUv(input.uv, age, uvScroll, flowSlot, normalSlot, distortionStrength);
		float2 animatedNoiseUv = input.uv * noiseScale + age * (uvScroll + float2(0.23f, -0.17f));
		float4 tex = SampleAtlasFlipbook(textureSlot, workingUv, atlasIndex, atlasNextIndex, atlasFrameBlend, atlasColumns, atlasRows);
		float luminance = max(tex.a, dot(tex.rgb, float3(0.299f, 0.587f, 0.114f)));
		if (tex.a > 0.995f) {
			luminance = dot(tex.rgb, float3(0.299f, 0.587f, 0.114f));
		}
		float mask = TextureMaskFromLuminance(saturate(luminance), blendMode, textureSlot, softness);
		if (noiseSlot > 0.5f && dissolveStrength > 0.001f) {
			float noise = dot(SampleEffectNoise(noiseSlot, animatedNoiseUv), float3(0.299f, 0.587f, 0.114f));
			float dissolveEdge = saturate(age * 1.12f - 0.08f);
			float dissolveMask = smoothstep(dissolveEdge - 0.16f, dissolveEdge + 0.34f, noise + mask * 0.28f);
			mask *= lerp(1.0f, dissolveMask, dissolveStrength);
			float hotEdge = 1.0f - saturate(abs((noise + mask * 0.22f) - dissolveEdge) / 0.12f);
			input.color.rgb += hotEdge * dissolveStrength * input.color.rgb * 0.55f;
		}
		if (IsFilamentTextureSlot(textureSlot)) {
			float hotFilament = smoothstep(0.22f, 0.82f, luminance);
			float sparkThread = pow(saturate(1.0f - abs(centered.y) * 8.8f), 2.6f);
			float sparkTaper = pow(saturate(1.0f - abs(centered.x) * 0.96f), 1.35f);
			float tileEdgeFade = smoothstep(0.01f, 0.14f, min(min(workingUv.x, 1.0f - workingUv.x), min(workingUv.y, 1.0f - workingUv.y)));
			mask = max(mask * 0.18f, hotFilament * max(sparkThread * sparkTaper, 0.08f)) * tileEdgeFade;
		}
		else if (IsDiffuseNoiseTextureSlot(textureSlot) || textureSlot > 9.5f) {
			float radialFade = saturate(1.0f - dot(centered, centered) * 0.72f);
			float edgeFade = saturate(1.0f - max(abs(centered.x), abs(centered.y)) * 0.92f);
			mask *= lerp(0.45f, pow(radialFade, 1.15f) * pow(edgeFade, 0.45f), 0.82f);
		}
		if (blendMode > 0.5f) {
			float eroded = mask;
			float cutNoise = 0.92f + 0.08f * sin(centered.x * 23.0f + centered.y * 17.0f);
			alpha = pow(eroded, 1.15f / softness) * cutNoise;
			input.color.rgb *= lerp(float3(0.72f, 0.72f, 0.72f), float3(1.0f, 1.0f, 1.0f), eroded);
		}
		else {
			alpha = mask;
			input.color.rgb *= lerp(float3(0.42f, 0.42f, 0.42f), max(tex.rgb, float3(0.08f, 0.08f, 0.08f)) * 1.75f, mask);
		}
	}
else if (shape < 6.5f) {
		float2 workingUv = BuildLayeredEffectUv(
			input.uv,
			materialAge,
			materialNoiseScale,
			materialUvScroll,
			materialFlowSlot,
			materialNormalSlot,
			materialDistortionStrength);
		bool textured = materialTextureSlot > 0.5f;
		float4 tex = textured ? SampleEffectBaseTexture(materialTextureSlot, workingUv) : 1.0f;
		float luminance = max(tex.a, dot(tex.rgb, float3(0.299f, 0.587f, 0.114f)));
		if (tex.a > 0.995f) {
			luminance = dot(tex.rgb, float3(0.299f, 0.587f, 0.114f));
		}
		float materialMask = textured ? TextureMaskFromLuminance(saturate(luminance), blendMode, materialTextureSlot, softness) : 1.0f;
		float band = saturate(1.0f - abs(centered.y) * 2.8f);
		float taper = saturate(1.0f - abs(centered.x));
		float ribbonCore = pow(band, 1.35f / softness) * pow(taper, 0.72f);
		alpha = ribbonCore * materialMask;
		if (materialNoiseSlot > 0.5f && materialDissolveStrength > 0.001f) {
			float noise = dot(SampleEffectNoise(materialNoiseSlot, input.uv * materialNoiseScale + materialAge * (materialUvScroll + float2(0.23f, -0.17f))), float3(0.299f, 0.587f, 0.114f));
			float dissolveEdge = saturate(materialAge * 1.12f - 0.08f);
			float dissolveMask = smoothstep(dissolveEdge - 0.16f, dissolveEdge + 0.34f, noise + materialMask * 0.28f);
			alpha *= lerp(1.0f, dissolveMask, materialDissolveStrength);
			float hotEdge = 1.0f - saturate(abs((noise + materialMask * 0.22f) - dissolveEdge) / 0.12f);
			input.color.rgb += hotEdge * materialDissolveStrength * input.color.rgb * 0.55f;
		}
		if (textured) input.color.rgb *= lerp(float3(0.48f, 0.48f, 0.48f), max(tex.rgb, float3(0.08f, 0.08f, 0.08f)) * 1.85f, saturate(materialMask));
	}
	else {
		if (solidVoxelDebris) {
			alpha = 1.0f;
			input.color.rgb *= 0.92f;
		}
		else {
		float2 workingUv = BuildLayeredEffectUv(
			input.uv,
			materialAge,
			materialNoiseScale,
			materialUvScroll,
			materialFlowSlot,
			materialNormalSlot,
			materialDistortionStrength);
		float4 tex = SampleEffectBaseTexture(materialTextureSlot, workingUv);
		float rim = pow(saturate(radius), 1.85f);
		float core = pow(saturate(1.0f - radius), 0.85f);
		float verticalFade = smoothstep(-0.96f, -0.12f, centered.y) * (1.0f - smoothstep(0.28f, 1.05f, centered.y));
		float noise = dot(SampleEffectNoise(materialNoiseSlot, input.uv * materialNoiseScale + materialAge * (materialUvScroll + float2(0.17f, -0.11f))), float3(0.299f, 0.587f, 0.114f));
		float materialMask = TextureMaskFromLuminance(saturate(max(tex.a, dot(tex.rgb, float3(0.299f, 0.587f, 0.114f)))), blendMode, materialTextureSlot, softness);
		float breakup = lerp(0.62f, 1.0f, noise);
		alpha = (core * 0.36f + rim * 0.74f) * verticalFade * max(materialMask, 0.18f) * breakup;
		if (materialDissolveStrength > 0.001f) {
			float dissolveEdge = saturate(materialAge * 1.08f - 0.05f);
			float dissolveMask = smoothstep(dissolveEdge - 0.22f, dissolveEdge + 0.38f, noise + rim * 0.18f);
			alpha *= lerp(1.0f, dissolveMask, materialDissolveStrength);
		}
		input.color.rgb *= lerp(float3(0.55f, 0.55f, 0.55f), max(tex.rgb, float3(0.08f, 0.08f, 0.08f)) * 1.55f, saturate(materialMask));
		input.color.rgb += rim * input.color.rgb * 0.42f;
		}
	}

	if (shape < 4.5f) {
		float3 layeredColor = input.color.rgb;
		ApplyProceduralMaterialLayer(
			alpha,
			layeredColor,
			input.uv,
			centered,
			blendMode,
			materialTextureSlot,
			materialNoiseSlot,
			materialFlowSlot,
			materialNormalSlot,
			materialAge,
			materialNoiseScale,
			materialDistortionStrength,
			materialDissolveStrength,
			materialUvScroll,
			softness);
		input.color.rgb = layeredColor;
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
	input.color.rgb *= ComputeGBufferParticleLight(input.position);
	return float4(input.color.rgb, alpha);
}
