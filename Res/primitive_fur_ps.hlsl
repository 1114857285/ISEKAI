#include "primitive_fur_common.hlsli"

// Reuse the real primitive lighting/shadow and actual-indirect MRT contract.
// Fur only supplies coverage, an adjusted tint and the grown world position.
#define main ShadeOpaquePrimitive
#include "primitive_ps.hlsl"
#undef main

float FurHash(float2 p) {
	float3 v = frac(float3(p.x, p.y, p.x) * 0.1031);
	v += dot(v, v.yzx + 33.33);
	return frac((v.x + v.y) * v.z);
}

float FurTuft(float2 uv) {
	float2 cell = floor(uv);
	float2 f = frac(uv);
	f = f * f * (3.0 - 2.0 * f);
	return lerp(lerp(FurHash(cell), FurHash(cell + float2(1.0, 0.0)), f.x),
		lerp(FurHash(cell + float2(0.0, 1.0)), FurHash(cell + 1.0), f.x), f.y);
}

ForwardLightingOutput main(FurPixelInput input) {
	bool fin = input.maskCoordinates.z < 0.0;
	float height = saturate(fin ? -1.0 - input.maskCoordinates.z : input.maskCoordinates.z);
	float2 root = input.maskCoordinates.xy;
	float tuft = FurTuft(root * (fin ? float2(49.0, 1.0) : float2(43.0, 33.0)));
	// Broader, overlapping roots form a velvet layer. Elongate the fine
	// fibers along the comb and group their lengths instead of a row of pins.
	float2 p = root * (fin ? float2(195.0, 1.0) : float2(185.0, 119.0));
	p.x += (tuft - 0.5) * 0.68;
	float2 cell = floor(p);
	float random = FurHash(cell);
	float random2 = FurHash(cell + float2(19.13, 37.79));
	float strandHeight = fin ? lerp(0.30, 0.76, tuft) + 0.12 * (random - 0.5) :
		lerp(0.53, 1.11, tuft) + 0.16 * (random - 0.5);
	float taper = sqrt(saturate(1.0 - height / strandHeight));
	float width = (fin ? 0.46 : 0.50) * lerp(0.22, 1.0, taper);
	float2 center = float2(lerp(0.36, 0.64, random2), lerp(0.40, 0.60, random));
	float2 delta = frac(p) - center;
	// This is object-rooted cutout (no screen-noise animation). Enlarge only
	// subpixel footprints to reduce shimmering in the lower shell LODs.
	width += min(0.08, max(fwidth(p.x), fwidth(p.y)) * 0.045);
	float radius = fin ? abs(delta.x) : length(delta);
	float density = input.profile.x * (fin ? lerp(0.55, 0.82, tuft) : 1.0);
	clip(min(width - radius, min(strandHeight - height, density - random2)));

	if (input.profile.z > 0.5 && input.profile.y > 0.5) {
		// Local +Z is the authored face. Keep the eye/brow/muzzle window and
		// the nose-tip plane readable; the surrounding cheek still grows fur.
		if (input.profile.y > 1.5) discard;
		float clearFace = max(abs(input.rootLocal.x) - 0.34, max(-0.47 - input.rootLocal.y, input.rootLocal.y - 0.35));
		clip(clearFace - 0.024 * height);
	}

	PrimitivePixelInput base = (PrimitivePixelInput)0;
	base.position = input.position;
	base.normalWS = normalize(input.normalWS);
	float3 reference = abs(base.normalWS.y) < 0.90 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
	base.tangentWS = float4(normalize(cross(reference, base.normalWS)), 1.0);
	base.positionWS = input.positionWS;
	base.localPosition = input.rootLocal;
	base.texcoord = input.maskCoordinates.xy;
	base.textureTransform = float4(1.0, 1.0, 0.0, 0.0);
	base.textureUvClampRect = float4(0.0, 0.0, 1.0, 1.0);
	base.material = float4(0.0, clamp(input.color.w, 0.69, 0.96), 1.0, input.profile.w);
	base.surfaceStain = input.stain;
	base.color = float4(input.color.rgb * lerp(0.90, 1.075, height) * lerp(0.975, 1.035, tuft), 1.0);
	return ShadeOpaquePrimitive(base);
}
