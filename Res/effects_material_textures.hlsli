#ifndef ISEKAI_EFFECT_MATERIAL_TEXTURES
#define ISEKAI_EFFECT_MATERIAL_TEXTURES
#define ISEKAI_EFFECT_TEXTURE(slot, name, path) Texture2D name : register(t##slot);
#include "effects_texture_catalog.inc"
#undef ISEKAI_EFFECT_TEXTURE
SamplerState gEffectsSampler : register(s0);

// SM5.0 cannot dynamically index a resource array. Explicit gradients keep
// per-particle selection from forcing speculative reads of unrelated textures.
float4 SampleEffectBaseTexture(float slotId, float2 uv) {
	float2 gradX = ddx(uv);
	float2 gradY = ddy(uv);
	float4 sampleValue = 0.0f;
	switch ((uint)round(slotId)) {
#define ISEKAI_EFFECT_TEXTURE(slot, name, path) case slot: sampleValue = name.SampleGrad(gEffectsSampler, uv, gradX, gradY); break;
#include "effects_texture_catalog.inc"
#undef ISEKAI_EFFECT_TEXTURE
	}
	return sampleValue;
}

float2 EffectMaterialVector(float slot, float2 uv) {
	float4 value = SampleEffectBaseTexture(slot, uv);
	// Typed null SRVs return transparent black; a missing vector map must not
	// accidentally turn into a constant (-1,-1) UV displacement.
	return any(value != 0.0f) ? value.rg * 2.0f - 1.0f : 0.0f;
}

float2 EffectMaterialUv(float2 uv, float age, float2 scroll, float flowSlot, float normalSlot, float strength) {
	float2 working = uv + age * scroll;
	if (strength > 0.001f) {
		if (flowSlot > 0.5f)
			working += EffectMaterialVector(flowSlot, uv * 1.35f + age * float2(0.10f, 0.06f)) * (0.022f * strength);
		if (normalSlot > 0.5f)
			working += EffectMaterialVector(normalSlot, uv * 1.85f + age * float2(-0.08f, 0.12f)) * (0.016f * strength);
	}
	return frac(working);
}
#endif
